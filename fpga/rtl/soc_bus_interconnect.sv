// OBI Bus Interconnect for Tang Nano 20K FPGA SoC
//
// Memory Map:
//   0x0000_0000 - 0x0000_3FFF : IMEM (16 KiB, instruction fetch only)
//   0x2000_0000 - 0x2000_3FFF : DMEM (16 KiB, data R/W with byte enables)
//   0x1000_0000               : SYS_EXIT    (W: halt CPU, drain TX, send 1B exit code, return to bootloader)
//   0x1000_0004               : UART_TXDATA (W: push byte; stalls OBI grant if TX FIFO is full)
//   0x1000_0008               : UART_RXDATA (R: {valid, 23'd0, rx_byte})
//   0x1000_000C               : UART_STATUS (R: {27'd0, framing_err, rx_overrun, rx_valid, tx_full, tx_empty})
//   0x1000_0010               : GPIO_LED    (R/W: [5:0] 6 user LEDs, active-high)
//   0x1000_0014               : GPIO_BTN    (R: [0]=debounced S2 level)
module soc_bus_interconnect #(GPIO_LED
    parameter int unsigned IMEM_WORDS = 4096,
    parameter int unsigned DMEM_WORDS = 4096,
    parameter int unsigned IMEM_AW    = $clog2(IMEM_WORDS),
    parameter int unsigned DMEM_AW    = $clog2(DMEM_WORDS)
) (
    input  logic               clk_i,
    input  logic               rst_ni,

    // CPU Instruction OBI port
    input  logic               instr_req_i,
    output logic               instr_gnt_o,
    input  logic [31:0]        instr_addr_i,
    output logic               instr_rvalid_o,
    output logic [31:0]        instr_rdata_o,
    output logic               instr_err_o,

    // CPU Data OBI port
    input  logic               data_req_i,
    output logic               data_gnt_o,
    input  logic [31:0]        data_addr_i,
    input  logic [3:0]         data_be_i,
    input  logic [31:0]        data_wdata_i,
    input  logic               data_we_i,
    output logic               data_rvalid_o,
    output logic [31:0]        data_rdata_o,
    output logic               data_err_o,

    // IMEM port (CPU side)
    output logic               imem_en_o,
    output logic [IMEM_AW-1:0] imem_addr_o,
    input  logic [31:0]        imem_rdata_i,

    // DMEM port (CPU side)
    output logic               dmem_en_o,
    output logic               dmem_we_o,
    output logic [3:0]         dmem_be_o,
    output logic [DMEM_AW-1:0] dmem_addr_o,
    output logic [31:0]        dmem_wdata_o,
    input  logic [31:0]        dmem_rdata_i,

    // UART Console port (CPU side)
    output logic               uart_tx_valid_o,
    output logic [7:0]         uart_tx_data_o,
    input  logic               uart_tx_ready_i,
    input  logic               uart_tx_empty_i,
    input  logic               uart_tx_full_i,

    input  logic               uart_rx_valid_i,
    input  logic [7:0]         uart_rx_data_i,
    output logic               uart_rx_ready_o,
    input  logic               uart_rx_overrun_i,
    input  logic               uart_framing_err_i,

    // GPIO
    output logic [5:0]         gpio_led_o,
    input  logic               gpio_btn_clean_i,

    // SYS_EXIT event to bootloader
    output logic               cpu_exit_pulse_o,
    output logic [7:0]         cpu_exit_code_o
);
    localparam int unsigned IMEM_BYTES = IMEM_WORDS * 4;
    localparam int unsigned DMEM_BYTES = DMEM_WORDS * 4;
    localparam logic [31:0] DMEM_BASE   = 32'h2000_0000;
    localparam logic [31:0] DMEM_LIMIT  = DMEM_BASE + DMEM_BYTES;
    localparam logic [31:0] MMIO_BASE   = 32'h1000_0000;

    localparam logic [5:0] REG_SYS_EXIT    = 6'h00; // 0x1000_0000
    localparam logic [5:0] REG_UART_TXDATA = 6'h01; // 0x1000_0004
    localparam logic [5:0] REG_UART_RXDATA = 6'h02; // 0x1000_0008
    localparam logic [5:0] REG_UART_STATUS = 6'h03; // 0x1000_000C
    localparam logic [5:0] REG_GPIO_LED    = 6'h04; // 0x1000_0010
    localparam logic [5:0] REG_GPIO_BTN    = 6'h05; // 0x1000_0014

    logic instr_targets_imem;

    // Grant every fetch and enable IMEM only for an in-range address.
    assign instr_targets_imem = (instr_addr_i < IMEM_BYTES);    // check if fetch address is within IMEM range (0x0000_0000..IMEM_BYTES-1)
    assign instr_gnt_o        = instr_req_i;                    // IMEM never stalls, so grant immediately on request
    assign imem_en_o          = instr_gnt_o && instr_targets_imem; // only enable BRAM read if the address is valid
    assign imem_addr_o        = instr_addr_i[IMEM_AW+1:2];      // drop lower 2 bits to convert byte address to 32-bit word address

    // The response flags arrive on the same cycle as the synchronous IMEM data.
    // data comes with 1 cycle latency, so we need to register the valid and error flags to align with the data.
    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) begin
            instr_rvalid_o <= 1'b0;
            instr_err_o    <= 1'b0;
        end else begin
            instr_rvalid_o <= instr_gnt_o;                        // 1-cycle OBI response latency matches synchronous BRAM read
            instr_err_o    <= instr_gnt_o && !instr_targets_imem; // flag bus error if fetch targeted outside IMEM
        end
    end

    assign instr_rdata_o = instr_err_o ? 32'd0 : imem_rdata_i; // return 0 on bus error, otherwise BRAM instruction word

    logic        data_targets_dmem, data_targets_mmio;
    logic [5:0]  mmio_reg;
    logic        uart_tx_write, data_accepted, mmio_accepted;
    logic [31:0] mmio_read_data, mmio_read_data_q;
    logic        response_from_mmio_q;
    logic        led_write;
    logic [5:0]  led_q;

    // Decode the DMEM range and the 256-byte MMIO window once per request.
    assign data_targets_dmem = (data_addr_i >= DMEM_BASE) && (data_addr_i < DMEM_LIMIT); // 0x2000_0000..DMEM_LIMIT-1
    assign data_targets_mmio = (data_addr_i[31:8] == MMIO_BASE[31:8]);                   // 0x1000_0000..0x1000_00FF
    assign mmio_reg          = data_addr_i[7:2];                                         // word offset inside the 256-byte MMIO window

    // TX FIFO backpressure delays the grant for a UART TX write.
    assign uart_tx_write = data_targets_mmio && data_we_i && (mmio_reg == REG_UART_TXDATA);
    assign data_gnt_o    = data_req_i && (!uart_tx_write || uart_tx_ready_i); // stall CPU if writing UART_TXDATA while TX FIFO is full, otherwise gnt is always 1 if there is a req
    assign data_accepted = data_gnt_o;                                        // OBI address phase completes when req && gnt
    assign mmio_accepted = data_accepted && data_targets_mmio;                // accepted transaction targeting an MMIO register

    // Only an accepted DMEM request enables the BRAM port.
    assign dmem_en_o    = data_accepted && data_targets_dmem; // enable DMEM BRAM only for valid accepted DMEM accesses
    assign dmem_we_o    = data_we_i;
    assign dmem_be_o    = data_be_i;
    assign dmem_addr_o  = data_addr_i[DMEM_AW+1:2];           // drop lower 2 bits to convert byte address to word index
    assign dmem_wdata_o = data_wdata_i;

    // uart tx is handled here
    assign uart_tx_valid_o = data_accepted && uart_tx_write; // push byte into UART TX FIFO on accepted UART_TXDATA write
    assign uart_tx_data_o  = data_wdata_i[7:0];
    
    // cpu exit code is also handled here, when the CPU writes to SYS_EXIT register, we send a pulse to the bootloader to indicate that the CPU has exited and we also send the exit code to the bootloader
    assign cpu_exit_code_o = data_wdata_i[7:0];              // exit code passed to bootloader on SYS_EXIT write

    // Translate CPU load/store instructions (lw/sw) targeting 0x1000_00xx into peripheral actions.
    // For loads (data_we_i == 0), mmio_read_data is latched into mmio_read_data_q in the always_ff
    // below and driven onto data_rdata_o on the next cycle (before any RX FIFO pop takes effect).
    always_comb begin
        mmio_read_data   = 32'd0;
        uart_rx_ready_o  = 1'b0;
        cpu_exit_pulse_o = 1'b0;
        led_write        = 1'b0;

        if (mmio_accepted) begin
            unique case (mmio_reg)
                REG_SYS_EXIT: cpu_exit_pulse_o = data_we_i; // writing SYS_EXIT notifies bootloader to halt CPU

                // REG_UART_RXDATA is called when the CPU reads from the UART RX FIFO. The RX FIFO is popped only if a byte was actually present (uart_rx_valid_i).
                REG_UART_RXDATA: begin
                    if (!data_we_i) begin // let sw not consume fifo 
                        mmio_read_data  = {uart_rx_valid_i, 23'd0, uart_rx_data_i}; // bit[31]=valid flag, [7:0]=received byte
                        uart_rx_ready_o = uart_rx_valid_i;                          // pop RX FIFO only if a byte was actually present, consume the result
                    end
                end

                REG_UART_STATUS: begin
                    mmio_read_data = {27'd0, uart_framing_err_i, uart_rx_overrun_i, // pack UART status flags into low 5 bits
                                      uart_rx_valid_i, uart_tx_full_i, uart_tx_empty_i};
                end

                REG_GPIO_LED: begin
                    mmio_read_data = {26'd0, led_q}; // read back current 6-bit LED state
                    led_write      = data_we_i;      // update LED register on write, only for sw
                end

                REG_GPIO_BTN: mmio_read_data = {31'd0, gpio_btn_clean_i}; // bit[0]=debounced S2 user button state

                // Reserved registers and the write-only UART TX register return zero.
                default: begin
                end
            endcase
        end
    end

    // Register MMIO data and its source to align the response with DMEM latency.
    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) begin
            data_rvalid_o        <= 1'b0;
            data_err_o           <= 1'b0;
            response_from_mmio_q <= 1'b0;
            mmio_read_data_q     <= 32'd0;
            led_q                <= 6'd0;
        end else begin
            data_rvalid_o        <= data_accepted;                                           // response arrives 1 cycle after grant
            data_err_o           <= data_accepted && !data_targets_dmem && !data_targets_mmio; // bus error if address hit neither DMEM nor MMIO
            response_from_mmio_q <= data_targets_mmio;                                       // remember whether to mux MMIO or DMEM data next cycle, it also comes with 1 cycle latency
            mmio_read_data_q     <= mmio_read_data;                                          // delay MMIO read data by 1 cycle to match BRAM latency
            if (led_write) led_q <= data_wdata_i[5:0];                                     // latch new LED value on GPIO_LED write
        end
    end

    // Return 0 on error, otherwise pick registered MMIO data or synchronous DMEM read data.
    assign data_rdata_o = data_err_o ? 32'd0 : (response_from_mmio_q ? mmio_read_data_q : dmem_rdata_i);
    assign gpio_led_o   = led_q;
endmodule

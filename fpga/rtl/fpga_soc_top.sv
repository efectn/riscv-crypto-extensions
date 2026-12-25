// Top-level FPGA SoC for Sipeed Tang Nano 20K
// Integrates CV32E40X + RV32 Scalar Crypto Coprocessor + 16 KiB IMEM + 16 KiB DMEM + Hardware UART Bootloader + LEDs and buttons
module fpga_soc_top #(
`ifdef GOWIN_RPLL
    parameter int unsigned CLK_FREQ_HZ     = 33_750_000,
    parameter int unsigned BAUD_RATE       = 115_200,
    parameter int unsigned DEBOUNCE_CYCLES = 337_500,
`else
    parameter int unsigned CLK_FREQ_HZ     = 27_000_000,
    parameter int unsigned BAUD_RATE       = 115_200,
    parameter int unsigned DEBOUNCE_CYCLES = 270_000,
`endif
    parameter int unsigned IMEM_WORDS      = 4096,
    parameter int unsigned DMEM_WORDS      = 4096
) (
    input  logic       clk_i,      // 27 MHz crystal (Pin 4)
    input  logic       btn_rst_i,  // S1 hard reset -> bootloader mode (Pin 88, active-high)
    input  logic       btn_usr_i,  // S2 user button -> MMIO GPIO_BTN (Pin 87, active-high)
    input  logic       uart_rx_i,  // from BL616 TX (Pin 70)
    output logic       uart_tx_o,  // to BL616 RX (Pin 69)
    output logic [5:0] led_n_o     // 6 orange LEDs (Pins 15..20, active-low)
);
    localparam int unsigned IMEM_AW = $clog2(IMEM_WORDS);
    localparam int unsigned DMEM_AW = $clog2(DMEM_WORDS);

    // System clock and PLL lock (27 MHz crystal -> 33.75 MHz via GW2AR-18 rPLL in Gowin builds).
    logic sys_clk;
    logic pll_lock;

`ifdef GOWIN_RPLL
    logic rpll_clkoutp_unused;
    logic rpll_clkoutd_unused;
    logic rpll_clkoutd3_unused;

    // 27 MHz * (FBDIV_SEL + 1) / (IDIV_SEL + 1) = 27 * 5 / 4 = 33.75 MHz (f_VCO = 33.75 * 16 = 540 MHz).
    rPLL #(
        .FCLKIN           ("27"),
        .DYN_IDIV_SEL     ("false"),
        .IDIV_SEL         (3),
        .DYN_FBDIV_SEL    ("false"),
        .FBDIV_SEL        (4),
        .DYN_ODIV_SEL     ("false"),
        .ODIV_SEL         (16),
        .PSDA_SEL         ("0000"),
        .DYN_DA_EN        ("false"),
        .DUTYDA_SEL       ("1000"),
        .CLKOUT_FT_DIR    (1'b1),
        .CLKOUTP_FT_DIR   (1'b1),
        .CLKOUT_DLY_STEP  (0),
        .CLKOUTP_DLY_STEP (0),
        .CLKFB_SEL        ("internal"),
        .CLKOUT_BYPASS    ("false"),
        .CLKOUTP_BYPASS   ("false"),
        .CLKOUTD_BYPASS   ("false"),
        .DYN_SDIV_SEL     (2),
        .CLKOUTD_SRC      ("CLKOUT"),
        .CLKOUTD3_SRC     ("CLKOUT"),
        .DEVICE           ("GW2AR-18C")
    ) u_rpll (
        .CLKOUT   (sys_clk),
        .LOCK     (pll_lock),
        .CLKOUTP  (rpll_clkoutp_unused),
        .CLKOUTD  (rpll_clkoutd_unused),
        .CLKOUTD3 (rpll_clkoutd3_unused),
        .RESET    (1'b0),
        .RESET_P  (1'b0),
        .CLKIN    (clk_i),
        .CLKFB    (1'b0),
        .FBDSEL   (6'b0),
        .IDSEL    (6'b0),
        .ODSEL    (6'b0),
        .PSDA     (4'b0),
        .DUTYDA   (4'b0),
        .FDLY     (4'b0)
    );
`else
    assign sys_clk  = clk_i;
    assign pll_lock = 1'b1;
`endif

    // Hold reset until PLL locks and the power-on counter reaches its terminal count.
    /* verilator lint_off PROCASSINIT */
    logic [3:0] por_cnt_q = 4'd0;
    /* verilator lint_on PROCASSINIT */
    logic       por_rst_n;

    always_ff @(posedge sys_clk or negedge pll_lock) begin
        if (!pll_lock) begin
            por_cnt_q <= 4'd0;
        end else if (por_cnt_q != 4'hF) begin
            por_cnt_q <= por_cnt_q + 4'd1;
        end
    end
    assign por_rst_n = pll_lock && (por_cnt_q == 4'hF);

    // S1 resets the SoC and S2 is exposed through GPIO_BTN.
    logic s1_clean;
    logic s2_clean;

    /* verilator lint_off PINCONNECTEMPTY */
    // Debounce S1 (hard reset button) to drive active-low system reset (sys_rst_n).
    gpio_debounce #(
        .DEBOUNCE_CYCLES (DEBOUNCE_CYCLES),
        .RESET_VAL       (1'b0)
    ) u_deb_s1 (
        .clk_i   (sys_clk),
        .rst_ni  (por_rst_n), // from power-on reset
        .raw_i   (btn_rst_i), // from S1
        .clean_o (s1_clean),  // to system reset
        .rise_o  (),
        .fall_o  ()
    );

    logic sys_rst_n;
    assign sys_rst_n = por_rst_n && !s1_clean;

    // Debounce S2 (user button) so CPU firmware can read a clean level via MMIO GPIO_BTN.
    gpio_debounce #(
        .DEBOUNCE_CYCLES (DEBOUNCE_CYCLES),
        .RESET_VAL       (1'b0)
    ) u_deb_s2 (
        .clk_i   (sys_clk),
        .rst_ni  (sys_rst_n), // from system reset
        .raw_i   (btn_usr_i), // from S2
        .clean_o (s2_clean),  // to bus interconnect
        .rise_o  (),
        .fall_o  ()
    );
    /* verilator lint_on PINCONNECTEMPTY */

    // Shared UART Core
    logic       uart_tx_valid;
    logic [7:0] uart_tx_data;
    logic       uart_tx_ready;
    logic       uart_tx_empty;
    logic       uart_tx_full;
    logic       uart_tx_busy;

    logic       uart_rx_valid;
    logic [7:0] uart_rx_data;
    logic       uart_rx_ready;
    logic       uart_rx_clear;
    logic       uart_rx_overrun;
    logic       uart_framing_err;

    // Shared UART transceiver (115200 8N1) with 32-byte TX/RX FIFOs.
    // Muxed between bootloader (uart_to_cpu == 0) and CPU console (uart_to_cpu == 1).
    uart_core #(
        .CLK_FREQ_HZ (CLK_FREQ_HZ),
        .BAUD_RATE   (BAUD_RATE)
    ) u_uart (
        .clk_i         (sys_clk),
        .rst_ni        (sys_rst_n),       // from system reset
        .rx_i          (uart_rx_i),       // from BL616 TX
        .tx_o          (uart_tx_o),       // to BL616 RX
        .tx_valid_i    (uart_tx_valid),   // from UART mux
        .tx_data_i     (uart_tx_data),    // from UART mux
        .tx_ready_o    (uart_tx_ready),   // to bootloader and bus interconnect
        .rx_valid_o    (uart_rx_valid),   // to UART owners
        .rx_data_o     (uart_rx_data),    // to bootloader and bus interconnect
        .rx_ready_i    (uart_rx_ready),   // from UART mux
        .rx_clear_i    (uart_rx_clear),   // from UART mux
        .err_clear_i   (1'b0),            // sticky errors clear on system reset
        .tx_empty_o    (uart_tx_empty),   // to bus interconnect
        .tx_full_o     (uart_tx_full),    // to bus interconnect
        .tx_busy_o     (uart_tx_busy),    // to bootloader
        .rx_overrun_o  (uart_rx_overrun), // to bus interconnect
        .framing_err_o (uart_framing_err) // to bus interconnect
    );

    // Bootloader signals
    logic               cpu_run;
    logic               uart_to_cpu;
    logic               cpu_exit_pulse;
    logic [7:0]         cpu_exit_code;
    logic [5:0]         boot_leds;

    logic               bl_rx_ready;
    logic               bl_rx_clear;
    logic               bl_tx_valid;
    logic [7:0]         bl_tx_data;

    logic               bl_imem_en;
    logic               bl_imem_we;
    logic [3:0]         bl_imem_be;
    logic [IMEM_AW-1:0] bl_imem_addr;
    logic [31:0]        bl_imem_wdata;

    logic               bl_dmem_en;
    logic               bl_dmem_we;
    logic [3:0]         bl_dmem_be;
    logic [DMEM_AW-1:0] bl_dmem_addr;
    logic [31:0]        bl_dmem_wdata;

    logic [31:0]        imem_rdata;
    logic [31:0]        dmem_rdata;

    // Hardware UART bootloader FSM and CPU lifecycle controller.
    // Owns UART and BRAMs while cpu_run == 0 (erase/write/verify/finalize), releases CPU on CMD_RUN,
    // and halts CPU back into bootloader mode when firmware writes SYS_EXIT.
    uart_bootloader #(
        .CLK_FREQ_HZ (CLK_FREQ_HZ),
        .IMEM_WORDS  (IMEM_WORDS),
        .DMEM_WORDS  (DMEM_WORDS)
    ) u_bootloader (
        .clk_i            (sys_clk),
        .rst_ni           (sys_rst_n),                          // from system reset
        .rx_valid_i       (uart_to_cpu ? 1'b0 : uart_rx_valid), // from UART when bootloader owns it
        .rx_data_i        (uart_rx_data),                       // from UART
        .rx_ready_o       (bl_rx_ready),                        // to UART mux
        .rx_clear_o       (bl_rx_clear),                        // to UART mux
        .tx_valid_o       (bl_tx_valid),                        // to UART mux
        .tx_data_o        (bl_tx_data),                         // to UART mux
        .tx_ready_i       (uart_tx_ready),                      // from UART
        .uart_tx_busy_i   (uart_tx_busy),                       // from UART
        .imem_en_o        (bl_imem_en),                         // to IMEM mux
        .imem_we_o        (bl_imem_we),                         // to IMEM mux
        .imem_be_o        (bl_imem_be),                         // to IMEM mux
        .imem_addr_o      (bl_imem_addr),                       // to IMEM mux
        .imem_wdata_o     (bl_imem_wdata),                      // to IMEM mux
        .imem_rdata_i     (imem_rdata),                         // from IMEM
        .dmem_en_o        (bl_dmem_en),                         // to DMEM mux
        .dmem_we_o        (bl_dmem_we),                         // to DMEM mux
        .dmem_be_o        (bl_dmem_be),                         // to DMEM mux
        .dmem_addr_o      (bl_dmem_addr),                       // to DMEM mux
        .dmem_wdata_o     (bl_dmem_wdata),                      // to DMEM mux
        .dmem_rdata_i     (dmem_rdata),                         // from DMEM
        .cpu_run_o        (cpu_run),                            // to CPU reset and BRAM muxes
        .uart_to_cpu_o    (uart_to_cpu),                        // to UART mux
        .cpu_exit_pulse_i (cpu_exit_pulse),                     // from bus interconnect
        .cpu_exit_code_i  (cpu_exit_code),                      // from bus interconnect
        .boot_leds_o      (boot_leds)                           // to LED mux
    );

    // CPU + Bus Interconnect
    logic        cpu_rst_n;
    assign cpu_rst_n = sys_rst_n && cpu_run;

    logic        instr_req;
    logic        instr_gnt;
    logic [31:0] instr_addr;
    logic        instr_rvalid;
    logic [31:0] instr_rdata;
    logic        instr_err;

    logic        data_req;
    logic        data_gnt;
    logic [31:0] data_addr;
    logic [3:0]  data_be;
    logic [31:0] data_wdata;
    logic        data_we;
    logic        data_rvalid;
    logic [31:0] data_rdata;
    logic        data_err;

    logic               cpu_imem_en;
    logic [IMEM_AW-1:0] cpu_imem_addr;
    logic               cpu_dmem_en;
    logic               cpu_dmem_we;
    logic [3:0]         cpu_dmem_be;
    logic [DMEM_AW-1:0] cpu_dmem_addr;
    logic [31:0]        cpu_dmem_wdata;

    logic               cpu_tx_valid;
    logic [7:0]         cpu_tx_data;
    logic               cpu_rx_ready;
    logic [5:0]         cpu_leds;

    // CV32E40X core + RV32 Scalar Crypto Coprocessor (CV-X-IF); held in reset while cpu_run == 0.
    // Instantiate cv32e40x_top without parameter override so sv2v preserves CV-X-IF interface bindings.
    cv32e40x_top u_cpu (
        .clk_i          (sys_clk),
        .rst_ni         (cpu_rst_n),    // from CPU reset logic
        .data_req_o     (data_req),     // to bus interconnect
        .data_gnt_i     (data_gnt),     // from bus interconnect
        .data_addr_o    (data_addr),    // to bus interconnect
        .data_be_o      (data_be),      // to bus interconnect
        .data_wdata_o   (data_wdata),   // to bus interconnect
        .data_we_o      (data_we),      // to bus interconnect
        .data_rvalid_i  (data_rvalid),  // from bus interconnect
        .data_rdata_i   (data_rdata),   // from bus interconnect
        .data_err_i     (data_err),     // from bus interconnect
        .instr_req_o    (instr_req),    // to bus interconnect
        .instr_gnt_i    (instr_gnt),    // from bus interconnect
        .instr_addr_o   (instr_addr),   // to bus interconnect
        .instr_rvalid_i (instr_rvalid), // from bus interconnect
        .instr_rdata_i  (instr_rdata),  // from bus interconnect
        .instr_err_i    (instr_err)     // from bus interconnect
    );

    // OBI bus interconnect for CPU instruction/data ports (held in reset while cpu_run == 0).
    // Routes CPU requests to IMEM, DMEM, or MMIO (UART, GPIO LED/BTN, SYS_EXIT), applies UART TX
    // backpressure, and aligns all responses to 1-cycle latency. Bootloader bypasses this module.
    soc_bus_interconnect #(
        .IMEM_WORDS  (IMEM_WORDS),
        .DMEM_WORDS  (DMEM_WORDS)
    ) u_bus (
        .clk_i              (sys_clk),
        .rst_ni             (cpu_rst_n),                          // from CPU reset logic
        .instr_req_i        (instr_req),                          // from CPU
        .instr_gnt_o        (instr_gnt),                          // to CPU
        .instr_addr_i       (instr_addr),                         // from CPU
        .instr_rvalid_o     (instr_rvalid),                       // to CPU
        .instr_rdata_o      (instr_rdata),                        // to CPU
        .instr_err_o        (instr_err),                          // to CPU
        .data_req_i         (data_req),                           // from CPU
        .data_gnt_o         (data_gnt),                           // to CPU
        .data_addr_i        (data_addr),                          // from CPU
        .data_be_i          (data_be),                            // from CPU
        .data_wdata_i       (data_wdata),                         // from CPU
        .data_we_i          (data_we),                            // from CPU
        .data_rvalid_o      (data_rvalid),                        // to CPU
        .data_rdata_o       (data_rdata),                         // to CPU
        .data_err_o         (data_err),                           // to CPU
        .imem_en_o          (cpu_imem_en),                        // to IMEM mux
        .imem_addr_o        (cpu_imem_addr),                      // to IMEM mux
        .imem_rdata_i       (imem_rdata),                         // from IMEM
        .dmem_en_o          (cpu_dmem_en),                        // to DMEM mux
        .dmem_we_o          (cpu_dmem_we),                        // to DMEM mux
        .dmem_be_o          (cpu_dmem_be),                        // to DMEM mux
        .dmem_addr_o        (cpu_dmem_addr),                      // to DMEM mux
        .dmem_wdata_o       (cpu_dmem_wdata),                     // to DMEM mux
        .dmem_rdata_i       (dmem_rdata),                         // from DMEM
        .uart_tx_valid_o    (cpu_tx_valid),                       // to UART mux
        .uart_tx_data_o     (cpu_tx_data),                        // to UART mux
        .uart_tx_ready_i    (uart_tx_ready),                      // from UART
        .uart_tx_empty_i    (uart_tx_empty),                      // from UART
        .uart_tx_full_i     (uart_tx_full),                       // from UART
        .uart_rx_valid_i    (uart_to_cpu ? uart_rx_valid : 1'b0), // from UART when CPU owns it
        .uart_rx_data_i     (uart_rx_data),                       // from UART
        .uart_rx_ready_o    (cpu_rx_ready),                       // to UART mux
        .uart_rx_overrun_i  (uart_rx_overrun),                    // from UART
        .uart_framing_err_i (uart_framing_err),                   // from UART
        .gpio_led_o         (cpu_leds),                           // to LED mux
        .gpio_btn_clean_i   (s2_clean),                           // from S2 debouncer
        .cpu_exit_pulse_o   (cpu_exit_pulse),                     // to bootloader
        .cpu_exit_code_o    (cpu_exit_code)                       // to bootloader
    );

    // Select the UART owner for transmit data and receive handshakes.
    assign uart_tx_valid = uart_to_cpu ? cpu_tx_valid : bl_tx_valid;
    assign uart_tx_data  = uart_to_cpu ? cpu_tx_data  : bl_tx_data;
    assign uart_rx_ready = uart_to_cpu ? cpu_rx_ready : bl_rx_ready;
    assign uart_rx_clear = uart_to_cpu ? 1'b0         : bl_rx_clear;

    // 16 KiB single-port instruction BRAM (0x0000_0000): bootloader writes/verifies, CPU fetches read-only.
    bram_sp #(
        .WORDS (IMEM_WORDS)
    ) u_imem (
        .clk_i   (sys_clk),
        .en_i    (cpu_run ? cpu_imem_en   : bl_imem_en),    // from bus interconnect or bootloader
        .we_i    (cpu_run ? 1'b0          : bl_imem_we),    // from bootloader only
        .be_i    (cpu_run ? 4'b0000       : bl_imem_be),    // from bootloader only
        .addr_i  (cpu_run ? cpu_imem_addr : bl_imem_addr),  // from bus interconnect or bootloader
        .wdata_i (cpu_run ? 32'd0         : bl_imem_wdata), // from bootloader only
        .rdata_o (imem_rdata)                               // to bus interconnect and bootloader
    );

    // 16 KiB single-port data BRAM (0x2000_0000): R/W shared between bootloader (cpu_run == 0) and CPU (cpu_run == 1).
    bram_sp #(
        .WORDS (DMEM_WORDS)
    ) u_dmem (
        .clk_i   (sys_clk),
        .en_i    (cpu_run ? cpu_dmem_en    : bl_dmem_en),    // from bus interconnect or bootloader
        .we_i    (cpu_run ? cpu_dmem_we    : bl_dmem_we),    // from bus interconnect or bootloader
        .be_i    (cpu_run ? cpu_dmem_be    : bl_dmem_be),    // from bus interconnect or bootloader
        .addr_i  (cpu_run ? cpu_dmem_addr  : bl_dmem_addr),  // from bus interconnect or bootloader
        .wdata_i (cpu_run ? cpu_dmem_wdata : bl_dmem_wdata), // from bus interconnect or bootloader
        .rdata_o (dmem_rdata)                                // to bus interconnect and bootloader
    );

    // Tang Nano 20K LEDs are active-low
    assign led_n_o = ~(cpu_run ? cpu_leds : boot_leds);
endmodule

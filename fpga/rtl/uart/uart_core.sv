module uart_core #(
    parameter int unsigned CLK_FREQ_HZ = 27_000_000,
    parameter int unsigned BAUD_RATE   = 115_200
) (
    input  logic       clk_i,
    input  logic       rst_ni,

    // Serial pins
    input  logic       rx_i,
    output logic       tx_o,

    // TX FIFO push interface
    input  logic       tx_valid_i,
    input  logic [7:0] tx_data_i,
    output logic       tx_ready_o,

    // RX FIFO pop interface
    output logic       rx_valid_o,
    output logic [7:0] rx_data_o,
    input  logic       rx_ready_i,

    // Control & status
    input  logic       rx_clear_i,
    input  logic       err_clear_i,
    output logic       tx_empty_o,
    output logic       tx_full_o,
    output logic       tx_busy_o,
    output logic       rx_overrun_o,
    output logic       framing_err_o
);
    logic       tick_16x;

    logic [7:0] rx_byte;
    logic       rx_byte_valid;
    logic       rx_framing_err_pulse;
    logic       rx_fifo_empty;
    logic       rx_fifo_full;
    logic       rx_fifo_pop;

    logic [7:0] tx_fifo_rdata;
    logic       tx_fifo_empty;
    logic       tx_fifo_full;
    logic       tx_eng_ready;
    logic       tx_eng_busy;
    logic       tx_fifo_pop;

    uart_baud_gen #(
        .CLK_FREQ_HZ (CLK_FREQ_HZ),
        .BAUD_RATE   (BAUD_RATE)
    ) u_baud (
        .clk_i      (clk_i),
        .rst_ni     (rst_ni),
        .tick_16x_o (tick_16x)
    );

    uart_rx u_rx (
        .clk_i         (clk_i),
        .rst_ni        (rst_ni),
        .tick_16x_i    (tick_16x),
        .rx_i          (rx_i),
        .data_o        (rx_byte),
        .valid_o       (rx_byte_valid),
        .framing_err_o (rx_framing_err_pulse)
    );

    uart_fifo u_rx_fifo (
        .clk_i   (clk_i),
        .rst_ni  (rst_ni),
        .clear_i (rx_clear_i),
        .push_i  (rx_byte_valid),
        .wdata_i (rx_byte),
        .pop_i   (rx_fifo_pop),
        .rdata_o (rx_data_o),
        .empty_o (rx_fifo_empty),
        .full_o  (rx_fifo_full)
    );

    assign rx_valid_o = !rx_fifo_empty;
    assign rx_fifo_pop = rx_ready_i && rx_valid_o;

    uart_fifo u_tx_fifo (
        .clk_i   (clk_i),
        .rst_ni  (rst_ni),
        .clear_i (1'b0),
        .push_i  (tx_valid_i && tx_ready_o),
        .wdata_i (tx_data_i),
        .pop_i   (tx_fifo_pop),
        .rdata_o (tx_fifo_rdata),
        .empty_o (tx_fifo_empty),
        .full_o  (tx_fifo_full)
    );

    assign tx_fifo_pop = !tx_fifo_empty && tx_eng_ready;
    assign tx_ready_o  = !tx_fifo_full;
    assign tx_empty_o  = tx_fifo_empty;
    assign tx_full_o   = tx_fifo_full;
    assign tx_busy_o   = !tx_fifo_empty || tx_eng_busy;

    uart_tx u_tx (
        .clk_i      (clk_i),
        .rst_ni     (rst_ni),
        .tick_16x_i (tick_16x),
        .valid_i    (!tx_fifo_empty),
        .data_i     (tx_fifo_rdata),
        .ready_o    (tx_eng_ready),
        .busy_o     (tx_eng_busy),
        .tx_o       (tx_o)
    );

    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) begin
            rx_overrun_o  <= 1'b0;
            framing_err_o <= 1'b0;
        end else if (err_clear_i) begin
            rx_overrun_o  <= 1'b0;
            framing_err_o <= 1'b0;
        end else begin
            if (rx_byte_valid && rx_fifo_full && !rx_fifo_pop && !rx_clear_i) begin
                rx_overrun_o <= 1'b1;
            end
            if (rx_framing_err_pulse) begin
                framing_err_o <= 1'b1;
            end
        end
    end
endmodule

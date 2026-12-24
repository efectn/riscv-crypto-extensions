module uart_tx (
    input  logic       clk_i,
    input  logic       rst_ni,
    input  logic       tick_16x_i,
    input  logic       valid_i,
    input  logic [7:0] data_i,
    output logic       ready_o,
    output logic       busy_o,
    output logic       tx_o
);
    localparam logic [3:0] LAST_OVERSAMPLE_TICK = 4'd15;
    localparam logic [2:0] LAST_DATA_BIT        = 3'd7;

    typedef enum logic [2:0] {
        TX_IDLE,
        TX_WAIT_TICK,
        TX_START,
        TX_DATA,
        TX_STOP
    } tx_state_e;

    tx_state_e  state_q, state_d;
    logic [7:0] data_q, data_d;
    logic [2:0] bit_idx_q, bit_idx_d;
    logic [3:0] tick_cnt_q, tick_cnt_d;

    always_comb begin
        state_d    = state_q;
        data_d     = data_q;
        bit_idx_d  = bit_idx_q;
        tick_cnt_d = tick_cnt_q;

        ready_o = 1'b0;
        busy_o  = 1'b1;
        tx_o    = 1'b1;

        unique case (state_q)
            TX_IDLE: begin
                ready_o = 1'b1;
                busy_o  = 1'b0;
                tx_o    = 1'b1; // 1 means idle
                if (valid_i) begin
                    data_d     = data_i;
                    bit_idx_d  = 3'd0;
                    tick_cnt_d = 4'd0;
                    // if next cycle will be tick, then we can start transmitting immediately, otherwise we need to wait for next tick
                    state_d    = tick_16x_i ? TX_START : TX_WAIT_TICK;
                end
            end

            TX_WAIT_TICK: begin
                // wait for the tick
                if (tick_16x_i) begin
                    state_d = TX_START;
                end
            end

            TX_START: begin
                tx_o = 1'b0; // start bit is 0
                if (tick_16x_i) begin
                    if (tick_cnt_q == LAST_OVERSAMPLE_TICK) begin
                        tick_cnt_d = 4'd0;
                        state_d    = TX_DATA;
                    end else begin
                        tick_cnt_d = tick_cnt_q + 4'd1;
                    end
                end
            end

            TX_DATA: begin
                tx_o = data_q[bit_idx_q];
                if (tick_16x_i) begin
                    if (tick_cnt_q == LAST_OVERSAMPLE_TICK) begin
                        tick_cnt_d = 4'd0;
                        if (bit_idx_q == LAST_DATA_BIT) begin
                            state_d = TX_STOP;
                        end else begin
                            bit_idx_d = bit_idx_q + 3'd1;
                        end
                    end else begin
                        tick_cnt_d = tick_cnt_q + 4'd1;
                    end
                end
            end

            TX_STOP: begin
                tx_o = 1'b1; // stop bit is 1
                if (tick_16x_i) begin
                    if (tick_cnt_q == LAST_OVERSAMPLE_TICK) begin
                        tick_cnt_d = 4'd0;
                        state_d    = TX_IDLE;
                    end else begin
                        tick_cnt_d = tick_cnt_q + 4'd1;
                    end
                end
            end

            default: begin
                state_d = TX_IDLE;
            end
        endcase
    end

    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) begin
            state_q    <= TX_IDLE;
            data_q     <= 8'h00;
            bit_idx_q  <= 3'd0;
            tick_cnt_q <= 4'd0;
        end else begin
            state_q    <= state_d;
            data_q     <= data_d;
            bit_idx_q  <= bit_idx_d;
            tick_cnt_q <= tick_cnt_d;
        end
    end
endmodule

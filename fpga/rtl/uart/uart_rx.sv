module uart_rx (
    input  logic       clk_i,
    input  logic       rst_ni,
    input  logic       tick_16x_i,
    input  logic       rx_i,
    output logic [7:0] data_o,
    output logic       valid_o,
    output logic       framing_err_o
);
    localparam logic [3:0] START_SAMPLE_FIRST  = 4'd6;
    localparam logic [3:0] START_SAMPLE_SECOND = 4'd7;
    localparam logic [3:0] START_SAMPLE_VOTE   = 4'd8;
    localparam logic [3:0] BIT_SAMPLE_FIRST   = 4'd14;
    localparam logic [3:0] BIT_SAMPLE_SECOND  = 4'd15;
    localparam logic [3:0] BIT_SAMPLE_VOTE    = 4'd0;
    localparam logic [2:0] LAST_DATA_BIT      = 3'd7;

    typedef enum logic [2:0] {
        RX_WAIT_FOR_START,
        RX_CONFIRM_START,
        RX_RECEIVE_DATA,
        RX_CHECK_STOP,
        RX_WAIT_FOR_IDLE
    } rx_state_e;

    rx_state_e state_q, state_d;

    logic [1:0] rx_sync_q, rx_sync_d;
    logic [3:0] sample_cnt_q, sample_cnt_d;
    logic [2:0] bit_idx_q, bit_idx_d;
    logic [7:0] shift_q, shift_d;
    logic [1:0] vote_samples_q, vote_samples_d;
    logic [7:0] data_q, data_d;
    logic       valid_q, valid_d;
    logic       framing_err_q, framing_err_d;

    logic rx_sync, sampled_bit;
    assign rx_sync = rx_sync_q[1];
    assign sampled_bit = (vote_samples_q[0] & vote_samples_q[1]) |
                         (vote_samples_q[0] & rx_sync) |
                         (vote_samples_q[1] & rx_sync);

    assign data_o        = data_q;
    assign valid_o       = valid_q;
    assign framing_err_o = framing_err_q;

    always_comb begin
        // Synchronize the UART pin on every system clock, independently of the baud tick.
        rx_sync_d      = {rx_sync_q[0], rx_i};
        state_d        = state_q;
        sample_cnt_d   = sample_cnt_q;
        bit_idx_d      = bit_idx_q;
        shift_d        = shift_q;
        vote_samples_d = vote_samples_q;
        data_d         = data_q;
        valid_d        = 1'b0;
        framing_err_d  = 1'b0;

        unique case (state_q)
            RX_WAIT_FOR_START: begin
                // when we have 0 bit, check for that
                if (!rx_sync) begin
                    state_d        = RX_CONFIRM_START;
                    sample_cnt_d   = '0;
                    vote_samples_d = '1;
                end
            end

            RX_CONFIRM_START: begin
                if (tick_16x_i) begin
                    // voting for start bit, we need to sample 3 times, and if all 3 samples are 0, then we can confirm that it is a start bit
                    sample_cnt_d = sample_cnt_q + 4'd1;
                    unique case (sample_cnt_q)
                        START_SAMPLE_FIRST:  vote_samples_d[0] = rx_sync;
                        START_SAMPLE_SECOND: vote_samples_d[1] = rx_sync;
                        START_SAMPLE_VOTE: begin
                            if (sampled_bit) begin // if the sampled bit is 1, then it is not a start bit, so we need to go back to waiting for start bit
                                state_d      = RX_WAIT_FOR_START;
                                sample_cnt_d = '0;
                            end else begin // it is start bit, so we can move to receiving data
                                state_d      = RX_RECEIVE_DATA;
                                sample_cnt_d = BIT_SAMPLE_VOTE + 4'd1;
                                bit_idx_d    = '0;
                            end
                        end
                        default: begin
                        end
                    endcase
                end
            end

            RX_RECEIVE_DATA, RX_CHECK_STOP: begin
                if (tick_16x_i) begin
                    // Vote at the next bit center, 16 ticks after the previous vote.
                    // The two samples just before the vote are ticks 14 and 15.
                    sample_cnt_d = sample_cnt_q + 4'd1;
                    unique case (sample_cnt_q)
                        BIT_SAMPLE_FIRST:  vote_samples_d[0] = rx_sync;
                        BIT_SAMPLE_SECOND: vote_samples_d[1] = rx_sync;
                        BIT_SAMPLE_VOTE: begin
                            if (state_q == RX_RECEIVE_DATA) begin
                                shift_d = {sampled_bit, shift_q[7:1]};
                                // go for stop state after transmitting all data bits
                                if (bit_idx_q == LAST_DATA_BIT) begin
                                    state_d   = RX_CHECK_STOP;
                                    bit_idx_d = '0;
                                end else begin
                                    bit_idx_d = bit_idx_q + 3'd1;
                                end
                            end else begin // stop state
                                sample_cnt_d = '0;
                                if (sampled_bit) begin
                                    data_d  = shift_q;
                                    valid_d = 1'b1;
                                    state_d = RX_WAIT_FOR_START;
                                end else begin // stop bit is supposed to be 1, if it is 0, then it is a framing error, so we need to go back to waiting for start bit
                                    framing_err_d = 1'b1;
                                    state_d       = RX_WAIT_FOR_IDLE;
                                end
                            end
                        end
                        default: begin
                        end
                    endcase
                end
            end

            RX_WAIT_FOR_IDLE: begin
                // Re-arm after the line returns high so a break cannot start another frame.
                if (rx_sync) state_d = RX_WAIT_FOR_START;
            end

            default: state_d = RX_WAIT_FOR_START;
        endcase
    end

    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) begin
            rx_sync_q      <= '1;
            state_q        <= RX_WAIT_FOR_START;
            sample_cnt_q   <= '0;
            bit_idx_q      <= '0;
            shift_q        <= '0;
            vote_samples_q <= '1;
            data_q         <= '0;
            valid_q        <= 1'b0;
            framing_err_q  <= 1'b0;
        end else begin
            rx_sync_q      <= rx_sync_d;
            state_q        <= state_d;
            sample_cnt_q   <= sample_cnt_d;
            bit_idx_q      <= bit_idx_d;
            shift_q        <= shift_d;
            vote_samples_q <= vote_samples_d;
            data_q         <= data_d;
            valid_q        <= valid_d;
            framing_err_q  <= framing_err_d;
        end
    end
endmodule

// 2-FF input synchronizer + stability-counter debouncer for push buttons.
module gpio_debounce #(
    parameter int unsigned DEBOUNCE_CYCLES = 270_000, // 10 ms at 27 MHz
    parameter logic        RESET_VAL       = 1'b0
) (
    input  logic clk_i,
    input  logic rst_ni,
    input  logic raw_i,
    output logic clean_o,
    output logic rise_o,
    output logic fall_o
);
    localparam int unsigned CNT_W = (DEBOUNCE_CYCLES > 1) ? $clog2(DEBOUNCE_CYCLES) : 1;
    localparam logic [CNT_W-1:0] MAX_CNT = CNT_W'(DEBOUNCE_CYCLES - 1);

    logic [1:0]       sync_q;
    logic [CNT_W-1:0] cnt_q;
    logic             clean_q;
    logic             prev_q;

    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) begin
            sync_q  <= {2{RESET_VAL}};
            cnt_q   <= '0;
            clean_q <= RESET_VAL;
            prev_q  <= RESET_VAL;
        end else begin
            sync_q <= {sync_q[0], raw_i}; // 2-FF synchronizer
            prev_q <= clean_q;

            if (sync_q[1] == clean_q) begin // input is stable, so reset the counter
                cnt_q <= '0;
            end else if (cnt_q == MAX_CNT) begin // debounce time has passed, so we can change the output
                clean_q <= sync_q[1];
                cnt_q   <= '0;
            end else begin
                cnt_q <= cnt_q + 1'b1; // just incrrement the counter
            end
        end
    end

    assign clean_o = clean_q; // debounced output
    assign rise_o  = clean_q && !prev_q; // from prev = 0 to clean = 1
    assign fall_o  = !clean_q && prev_q; // from prev = 1 to clean = 0
endmodule

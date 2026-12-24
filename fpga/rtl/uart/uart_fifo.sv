module uart_fifo (
    input  logic       clk_i,
    input  logic       rst_ni,
    input  logic       clear_i,
    input  logic       push_i,
    input  logic [7:0] wdata_i,
    input  logic       pop_i,
    output logic [7:0] rdata_o,
    output logic       empty_o,
    output logic       full_o
);
    logic [7:0] mem_q [0:31];
    logic [4:0] wptr_q;
    logic [4:0] rptr_q;
    logic [5:0] count_q;

    logic push_ok;
    logic pop_ok;

    assign empty_o = (count_q == 6'd0);
    assign full_o  = (count_q == 6'd32);
    assign rdata_o = mem_q[rptr_q];

    // A pop frees the oldest slot at this edge, even when the FIFO starts full.
    assign push_ok = push_i && (!full_o || pop_ok);
    assign pop_ok  = pop_i && !empty_o;

    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) begin
            wptr_q  <= 5'd0;
            rptr_q  <= 5'd0;
            count_q <= 6'd0;
        end else if (clear_i) begin
            wptr_q  <= 5'd0;
            rptr_q  <= 5'd0;
            count_q <= 6'd0;
        end else begin
            if (push_ok) begin
                mem_q[wptr_q] <= wdata_i;
                wptr_q        <= wptr_q + 5'd1;
            end
            if (pop_ok) begin
                rptr_q <= rptr_q + 5'd1;
            end
            unique case ({push_ok, pop_ok})
                2'b10:   count_q <= count_q + 6'd1;
                2'b01:   count_q <= count_q - 6'd1;
                default: count_q <= count_q;
            endcase
        end
    end
endmodule

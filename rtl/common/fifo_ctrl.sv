// Circular FIFO slot control for payload and status registers owned by the caller.
// head_slot_o and tail_slot_o are one-hot even when the queue is empty or full.
module fifo_ctrl #(
    parameter int unsigned DEPTH = 4
) (
    input  logic             clk_i,
    input  logic             rst_ni,
    input  logic             push_i,
    input  logic             pop_i,
    output logic [DEPTH-1:0] head_slot_o,
    output logic [DEPTH-1:0] tail_slot_o,
    output logic [DEPTH-1:0] occupied_o,
    output logic             full_o,
    output logic             empty_o
);
    logic push;
    logic pop;

    assign full_o  = &occupied_o;
    assign empty_o = ~|occupied_o;
    assign pop     = pop_i && !empty_o;
    // A full FIFO can write the slot being popped on the same edge.
    assign push    = push_i && (!full_o || pop);

    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) begin
            head_slot_o <= DEPTH'(1);
            tail_slot_o <= DEPTH'(1);
            occupied_o  <= '0;
        end else begin
            if (pop)  head_slot_o <= (head_slot_o << 1) | DEPTH'(head_slot_o[DEPTH-1]);
            if (push) tail_slot_o <= (tail_slot_o << 1) | DEPTH'(tail_slot_o[DEPTH-1]);

            occupied_o <= (occupied_o & ~(pop ? head_slot_o : '0)) |
                          (push ? tail_slot_o : '0);
        end
    end
endmodule

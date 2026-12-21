module crypto_issue_queue #(
    parameter int unsigned X_ID_WIDTH  = 4,
    parameter int unsigned UNIT_NUM    = 7,
    parameter int unsigned QUEUE_DEPTH = 2
) (
    input  logic                 clk_i,
    input  logic                 rst_ni,

    input  logic                 push_i,
    input  logic [X_ID_WIDTH-1:0] issue_id_i,
    input  logic [4:0]           issue_rd_i,
    input  logic [UNIT_NUM-1:0]  issue_unit_sel_i,
    output logic                 full_o,

    input  logic                 commit_valid_i,
    input  logic [X_ID_WIDTH-1:0] commit_id_i,
    input  logic                 commit_kill_i,
    output logic [UNIT_NUM-1:0]  unit_flush_o,

    input  logic                 retire_i,
    output logic                 head_not_killed_o,
    output logic                 head_committed_o,
    output logic [X_ID_WIDTH-1:0] head_id_o,
    output logic [4:0]           head_rd_o,
    output logic [UNIT_NUM-1:0]  head_unit_sel_o
);
    typedef struct packed {
        logic [X_ID_WIDTH-1:0] id;
        logic [4:0]            rd;
        logic [UNIT_NUM-1:0]   unit_sel;
        logic                  committed;
        logic                  killed;
    } instruction_entry_t;

    instruction_entry_t [QUEUE_DEPTH-1:0] entries_q, entries_d;
    instruction_entry_t head_entry;

    logic [QUEUE_DEPTH-1:0] head_slot;
    logic [QUEUE_DEPTH-1:0] tail_slot;
    logic [QUEUE_DEPTH-1:0] occupied_slots;
    logic [QUEUE_DEPTH-1:0] slot_commit_match;
    logic queue_empty;

    // save the commit match for each slot to be used to save commit/kill status for next clock
    always_comb begin
        for (int slot = 0; slot < QUEUE_DEPTH; slot++) begin
            slot_commit_match[slot] = commit_valid_i && occupied_slots[slot] &&
                !entries_q[slot].committed && !entries_q[slot].killed &&
                (commit_id_i == entries_q[slot].id);
        end
    end

    // if there is a commit killl matching with the slot OR the unit_flush with unit_sel to flush the unit
    always_comb begin
        unit_flush_o = '0;
        for (int slot = 0; slot < QUEUE_DEPTH; slot++) begin
            unit_flush_o |= (commit_kill_i && slot_commit_match[slot]) ?
                            entries_q[slot].unit_sel : '0;
        end
    end

    // retrieve the head entry from the queue using the slot 
    always_comb begin
        head_entry = '0;
        for (int slot = 0; slot < QUEUE_DEPTH; slot++) begin
            head_entry |= head_slot[slot] ? entries_q[slot] : '0;
        end
    end

    assign head_not_killed_o = !queue_empty && !head_entry.killed;
    assign head_committed_o  = !queue_empty && head_entry.committed;
    assign head_id_o         = head_entry.id;
    assign head_rd_o         = head_entry.rd;
    assign head_unit_sel_o   = head_entry.unit_sel;

    // update metadata for each slot on push or commit/kill
    always_comb begin
        entries_d = entries_q;

        for (int slot = 0; slot < QUEUE_DEPTH; slot++) begin
            if (push_i && tail_slot[slot]) begin // check the first empty slot to push the new instruction
                entries_d[slot] = '{
                    id:        issue_id_i,
                    rd:        issue_rd_i,
                    unit_sel:  issue_unit_sel_i,
                    committed: commit_valid_i && (commit_id_i == issue_id_i),
                    killed:    1'b0
                };
            end else if (slot_commit_match[slot]) begin
                entries_d[slot].committed = !commit_kill_i;
                entries_d[slot].killed    = commit_kill_i;
            end
        end
    end

    // save entries to array
    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) entries_q <= '0;
        else         entries_q <= entries_d;
    end

    fifo_ctrl #(.DEPTH(QUEUE_DEPTH)) u_fifo (
        .clk_i(clk_i),
        .rst_ni(rst_ni),
        .push_i(push_i),
        .pop_i(retire_i || head_entry.killed || (commit_kill_i && |(head_slot & slot_commit_match))), // pop the result if result is ready to fired or killed or commit kill matching with the head entry and we can save a cycle by killing it directly
        .head_slot_o(head_slot),
        .tail_slot_o(tail_slot),
        .occupied_o(occupied_slots),
        .full_o(full_o),
        .empty_o(queue_empty)
    );
endmodule

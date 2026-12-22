module crypto_controller #(
  parameter int unsigned X_ID_WIDTH  = 4,
  parameter int unsigned UNIT_NUM    = 7,
  parameter int unsigned QUEUE_DEPTH = 2
) (
    input logic clk_i,
    input logic rst_ni,

    // XIF issue interface
    input  logic                  issue_valid_i,
    input  logic [X_ID_WIDTH-1:0] issue_id_i,
    input  logic [4:0]            issue_rd_i,
    input  logic [UNIT_NUM-1:0]   issue_unit_sel_i,
    input  logic                  decoder_illegal_i,

    output logic                  issue_ready_o,
    output logic                  issue_accept_o,

    // XIF commit interface
    input  logic                  commit_valid_i,
    input  logic [X_ID_WIDTH-1:0] commit_id_i,
    input  logic                  commit_kill_i,

    // XIF result interface
    input  logic                  result_ready_i,

    output logic                  result_valid_o,
    output logic [4:0]            result_rd_o,
    output logic                  result_we_o,
    output logic [X_ID_WIDTH-1:0] result_id_o,

    // Datapath interface
    input  logic                  result_valid_i,     // valid of retiring head unit from datapath
    input  logic [UNIT_NUM-1:0]   unit_ready_i,       // per-unit pipeline ready from datapath

    output logic [UNIT_NUM-1:0]   retire_unit_sel_o,  // one-hot unit of FIFO head
    output logic                  dispatch_o,         // to datapath
    output logic                  consumer_ready_o    // to datapath
);
    logic queue_full;
    logic head_valid;
    logic head_killed;
    logic head_committed;
    logic [X_ID_WIDTH-1:0] head_id;
    logic [4:0] head_rd;
    logic [UNIT_NUM-1:0] head_unit_sel;
    logic queue_pop;

    // Route retiring or draining head unit to datapath; expose XIF writeback only when not killed.
    assign retire_unit_sel_o = head_valid ? head_unit_sel : '0;
    assign result_we_o       = head_valid && !head_killed;
    assign result_id_o       = (head_valid && !head_killed) ? head_id : '0;
    assign result_rd_o       = (head_valid && !head_killed) ? head_rd : '0;
    assign result_valid_o    = head_committed && result_valid_i;

    // Consume from the head unit either on normal XIF retire or to lazily drain a killed entry.
    assign consumer_ready_o  = (head_committed && result_ready_i) || head_killed;
    assign queue_pop         = result_valid_i && consumer_ready_o;

    // Issue is ready when the instruction is illegal (rejected without a slot) or when the FIFO
    // has space (including a same-cycle pop) and the target unit can accept a new request.
    always_comb begin
        if (!rst_ni) begin
            issue_ready_o = 1'b0;
        end else if (decoder_illegal_i) begin
            // Let the core receive the rejection even when the FIFO is full.
            issue_ready_o = 1'b1;
        end else begin
            issue_ready_o = (!queue_full || queue_pop) && |(issue_unit_sel_i & unit_ready_i);
        end
    end

    // Reject the issue when the instruction is illegal or the queue/unit cannot accept it.
    assign issue_accept_o = issue_valid_i && issue_ready_o && !decoder_illegal_i;

    // If a matching commit_kill arrives on the issue cycle, do not dispatch or push.
    assign dispatch_o = issue_accept_o && !(commit_valid_i && commit_kill_i && (commit_id_i == issue_id_i));

    crypto_issue_queue #(
        .X_ID_WIDTH(X_ID_WIDTH),
        .UNIT_NUM(UNIT_NUM),
        .QUEUE_DEPTH(QUEUE_DEPTH)
    ) u_issue_queue (
        .clk_i(clk_i),
        .rst_ni(rst_ni),
        .push_i(dispatch_o),
        .issue_id_i(issue_id_i),
        .issue_rd_i(issue_rd_i),
        .issue_unit_sel_i(issue_unit_sel_i),
        .full_o(queue_full),
        .commit_valid_i(commit_valid_i),
        .commit_id_i(commit_id_i),
        .commit_kill_i(commit_kill_i),
        .pop_i(queue_pop),
        .head_valid_o(head_valid),
        .head_killed_o(head_killed),
        .head_committed_o(head_committed),
        .head_id_o(head_id),
        .head_rd_o(head_rd),
        .head_unit_sel_o(head_unit_sel)
    );
endmodule

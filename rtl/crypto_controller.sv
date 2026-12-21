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

    output logic [UNIT_NUM-1:0]   retire_unit_sel_o,  // one-hot unit of FIFO head
    output logic                  dispatch_o,         // to datapath
    output logic                  consumer_ready_o,   // to datapath
    output logic [UNIT_NUM-1:0]   unit_flush_o        // per-unit synchronous flush to datapath
);
    logic queue_full;
    logic head_not_killed;
    logic head_committed;
    logic [X_ID_WIDTH-1:0] head_id;
    logic [4:0] head_rd;
    logic [UNIT_NUM-1:0] head_unit_sel;
    logic [UNIT_NUM-1:0] unit_busy_q;
    logic retire_fire;

    // set several xif and datapath signals based on the head entry of the FIFO
    assign result_we_o       = head_not_killed;
    assign retire_unit_sel_o = head_not_killed ? head_unit_sel : '0;
    assign result_id_o       = head_not_killed ? head_id : '0;
    assign result_rd_o       = head_not_killed ? head_rd : '0;
    assign result_valid_o    = head_committed && result_valid_i; // valid_i comes from the datapath 
    assign consumer_ready_o  = head_committed && result_ready_i; // ready_i comes from xif
    assign retire_fire       = result_valid_o && result_ready_i; // the result is ready to go when the head is valid and the datapath is ready to accept it

    // set issue_ready_o when we have illegal instruction (to set accept_o 1 no matter what other stuff are) 
    // and when we can retire a result, check sel_i and busy matching except the head one which will already get retired on this edge
    // and when we wont retire a result, check if queue is not full and such unit is not busy
    always_comb begin
        if (!rst_ni) begin
            issue_ready_o = 1'b0;
        end else if (decoder_illegal_i) begin
            // Let the core receive the rejection even when the FIFO is full.
            issue_ready_o = 1'b1;
        end else if (retire_fire) begin
            issue_ready_o = (issue_unit_sel_i & unit_busy_q & ~head_unit_sel) == '0;
        end else begin
            issue_ready_o = !queue_full && ((issue_unit_sel_i & unit_busy_q) == '0);
        end
    end

    // only reject the issue when the instruction is illegal or the queue is full and the unit is busy
    assign issue_accept_o = issue_valid_i && issue_ready_o && !decoder_illegal_i;

    // if we get commit kill message of the same issue at the same cycle, do not dispatch the unit
    assign dispatch_o = issue_accept_o && !(commit_valid_i && commit_kill_i && (commit_id_i == issue_id_i));

    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) begin
            unit_busy_q <= '0;
        end else begin
            unit_busy_q <= (unit_busy_q 
                & ~(unit_flush_o | (retire_fire ? head_unit_sel : '0))) // clear the busy bit of the retiring unit or the flushed unit
                | (dispatch_o ? issue_unit_sel_i : '0); // mark dispatched unit as busy
        end
    end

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
        .unit_flush_o(unit_flush_o),
        .retire_i(retire_fire),
        .head_not_killed_o(head_not_killed), // head_not_killed is used to gate result transfer to the core
        .head_committed_o(head_committed),
        .head_id_o(head_id),
        .head_rd_o(head_rd),
        .head_unit_sel_o(head_unit_sel)
    );
endmodule

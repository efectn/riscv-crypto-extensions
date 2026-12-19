module crypto_controller import cv32e40x_pkg::*; import rv32_crypto_pkg::*; #(
  parameter int unsigned OP_WIDTH = 4,
  parameter int unsigned AUX_WIDTH = 5,
  parameter int unsigned X_ID_WIDTH = 4,
  parameter int unsigned UNIT_NUM = 7
) (
    input logic clk_i,
    input logic rst_ni,

    // XIF issue interface
    input  logic                  issue_valid_i,
    input  logic [X_ID_WIDTH-1:0] issue_id_i,
    input  logic [4:0]            issue_rd_i,
    input  logic                  decoder_illegal_i,

    output logic                  issue_ready_o,
    output logic                  issue_accept_o,
    output logic                  issue_writeback_o,

    // XIF commit interface
    input  logic                  commit_valid_i,
    input  logic [X_ID_WIDTH-1:0] commit_id_i,
    input  logic                  commit_kill_i,

    // XIF result interface
    input  logic                  result_ready_i,

    output logic                  result_valid_o,
    output logic [4:0]            result_rd_o,
    output logic                  result_we_o,

    // Datapath interface
    input  logic result_valid_i, // from datapath

    output logic dispatch_o,         // to datapath
    output logic consumer_ready_o,   // to datapath
    output logic flush_o             // to datapath
);
    controller_state_t state_q;
    controller_state_t state_d;

    logic committed_q;
    logic committed_d;

    logic [X_ID_WIDTH-1:0] issue_id_q;
    logic [4:0] result_rd_q;

    logic issue_commit_match;
    logic run_commit_match;
    logic run_commit_kill;
    logic run_commit_ok;

    assign issue_commit_match = commit_valid_i && (commit_id_i == issue_id_i);
    assign run_commit_match   = commit_valid_i && (commit_id_i == issue_id_q);
    assign run_commit_kill    = !committed_q && run_commit_match && commit_kill_i;
    assign run_commit_ok      = !committed_q && run_commit_match && !commit_kill_i;

    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) begin
            state_q     <= CONTROLLER_IDLE;
            committed_q <= 1'b0;
            result_rd_q <= 5'd0;
            issue_id_q  <= {X_ID_WIDTH{1'b0}};
        end else begin
            state_q     <= state_d;
            committed_q <= committed_d;

            if (dispatch_o) begin
                result_rd_q <= issue_rd_i;
                issue_id_q  <= issue_id_i;
            end
        end
    end

    always_comb begin
        state_d     = state_q;
        committed_d = committed_q;

        dispatch_o         = 1'b0;
        consumer_ready_o   = 1'b0;
        flush_o            = 1'b0;
        issue_accept_o     = 1'b0;
        issue_writeback_o  = 1'b0;
        result_valid_o     = 1'b0;
        result_we_o        = 1'b0;
        result_rd_o        = '0;

        case (state_q)
            CONTROLLER_IDLE: begin
                if (issue_valid_i && !decoder_illegal_i) begin
                    issue_accept_o    = 1'b1;
                    issue_writeback_o = 1'b1;

                    if (issue_commit_match && commit_kill_i) begin
                        state_d     = CONTROLLER_IDLE;
                        committed_d = 1'b0;
                    end else begin
                        state_d            = CONTROLLER_RUN;
                        dispatch_o         = 1'b1;
                        committed_d        = issue_commit_match;
                    end
                end
            end

            CONTROLLER_RUN: begin
                result_valid_o   = result_valid_i && committed_q;
                consumer_ready_o = result_ready_i && committed_q;
                result_rd_o      = result_rd_q;
                result_we_o      = 1'b1;

                // go back to IDLE step in case of commit kill
                if (run_commit_kill) begin
                    flush_o     = 1'b1;
                    state_d     = CONTROLLER_IDLE;
                    committed_d = 1'b0;
                end else begin
                    // let commited_q be 1 next cycle
                    if (run_commit_ok) begin
                        committed_d = 1'b1;
                    end

                    // consume the result
                    if (result_valid_o && result_ready_i) begin
                        state_d     = CONTROLLER_IDLE;
                        committed_d = 1'b0;

                        // accept a new issue if available
                        if (issue_valid_i && !decoder_illegal_i) begin
                            issue_accept_o    = 1'b1;
                            issue_writeback_o = 1'b1;

                            if (issue_commit_match && commit_kill_i) begin
                                state_d     = CONTROLLER_IDLE;
                                committed_d = 1'b0;
                            end else begin
                                state_d            = CONTROLLER_RUN;
                                dispatch_o         = 1'b1;
                                committed_d        = issue_commit_match;
                            end
                        end
                    end
                end
            end

            default: begin
                state_d     = CONTROLLER_IDLE;
                committed_d = 1'b0;
            end
        endcase
    end

    // Ready to accept a new issue when IDLE, or in RUN on the retiring edge of a committed result.
    assign issue_ready_o = rst_ni && ((state_q == CONTROLLER_IDLE) || ((state_q == CONTROLLER_RUN) && result_valid_i && committed_q && result_ready_i));
endmodule

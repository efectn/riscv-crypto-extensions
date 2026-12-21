module crypto_coprocessor import rv32_crypto_pkg::*; #(
  parameter int unsigned OP_WIDTH    = 4,
  parameter int unsigned AUX_WIDTH   = 5,
  parameter int unsigned X_ID_WIDTH  = 4,
  parameter int unsigned UNIT_NUM    = 7,
  parameter int unsigned QUEUE_DEPTH = 2
) (
    input logic clk_i,
    input logic rst_ni,

    // XIF Issue interface
    input  logic                  issue_valid_i,
    input  logic [X_ID_WIDTH-1:0] issue_id_i,
    input  logic [31:0]           issue_instr_i,
    input logic [31:0]            issue_rs1_i,
    input logic [31:0]            issue_rs2_i,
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
    output logic [X_ID_WIDTH-1:0] result_id_o,
    output logic [31:0]           result_data_o
);
    logic [4:0] rs2, rd;
    logic [AUX_WIDTH-1:0] aux;
    logic [OP_WIDTH-1:0] op;
    logic [UNIT_NUM-1:0] unit_sel;
    logic [UNIT_NUM-1:0] retire_unit_sel;
    logic [UNIT_NUM-1:0] unit_flush;
    logic decoder_illegal;
    logic is_rori; // rori is the only instruction using immediate during execution, so we only pass it as rs2 instead of another logic handling immediates
    logic datapath_result_valid;
    logic dispatch, consumer_ready;

    // Define the decoder
    crypto_decoder #(.UNIT_NUM(UNIT_NUM)) decoder_i (
        .instr_i(issue_instr_i),
        /* verilator lint_off PINCONNECTEMPTY */
        .rs1_o( ), // not used for now
        .rs2_o(rs2),
        .rd_o(rd),
        .aux_o(aux),
        .op_o(op),
        .unit_sel_o(unit_sel),
        .is_illegal_o(decoder_illegal),
        .is_rori_o(is_rori)
    );

    // Define the controller
    crypto_controller #(
        .X_ID_WIDTH(X_ID_WIDTH),
        .UNIT_NUM(UNIT_NUM),
        .QUEUE_DEPTH(QUEUE_DEPTH)
    ) controller_i (
        .clk_i(clk_i),
        .rst_ni(rst_ni),

        // XIF issue interface
        .issue_valid_i(issue_valid_i),
        .issue_id_i(issue_id_i),
        .issue_rd_i(rd),
        .issue_unit_sel_i(unit_sel),
        .issue_ready_o(issue_ready_o),
        .issue_accept_o(issue_accept_o),

        .decoder_illegal_i(decoder_illegal),

        // XIF commit interface
        .commit_valid_i(commit_valid_i),
        .commit_id_i(commit_id_i),
        .commit_kill_i(commit_kill_i),

        // XIF result interface
        .result_ready_i(result_ready_i),
        .result_valid_o(result_valid_o),
        .result_rd_o(result_rd_o),
        .result_we_o(result_we_o),
        .result_id_o(result_id_o),

        // datapath -> controller
        .result_valid_i(datapath_result_valid),

        // controller -> datapath
        .retire_unit_sel_o(retire_unit_sel),
        .dispatch_o(dispatch),
        .consumer_ready_o(consumer_ready),
        .unit_flush_o(unit_flush)
    );

    // Define the datapath
    crypto_datapath #(
        .OP_WIDTH(OP_WIDTH),
        .AUX_WIDTH(AUX_WIDTH),
        .UNIT_NUM(UNIT_NUM)
    ) datapath_i (
        .clk_i(clk_i),
        .rst_ni(rst_ni),

        .rs1_i(issue_rs1_i),
        .rs2_i(is_rori ? {27'b0, rs2} : issue_rs2_i), // rori is edge case
        .op_i(op),
        .aux_i(aux),
        .unit_sel_i(unit_sel),

        // controller -> datapath
        .dispatch_i(dispatch),
        .retire_unit_sel_i(retire_unit_sel),
        .consumer_ready_i(consumer_ready),
        .unit_flush_i(unit_flush),

        // datapath -> controller
        .result_valid_o(datapath_result_valid),

        // XIF result interface
        .result_o(result_data_o)
    );

    assign issue_writeback_o = issue_accept_o;
endmodule

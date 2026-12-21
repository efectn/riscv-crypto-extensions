module crypto_datapath import cv32e40x_pkg::*; #(
  parameter int unsigned OP_WIDTH = 4,
  parameter int unsigned AUX_WIDTH = 5,
  parameter int unsigned UNIT_NUM = 7
) (
    input logic clk_i,
    input logic rst_ni,

    input logic [31:0] rs1_i,
    input logic [31:0] rs2_i,
    input logic [OP_WIDTH-1:0] op_i,
    input logic [AUX_WIDTH-1:0] aux_i,
    input logic [UNIT_NUM-1:0] unit_sel_i,

    input logic dispatch_i,
    input logic [UNIT_NUM-1:0] retire_unit_sel_i,
    input logic consumer_ready_i,
    input logic [UNIT_NUM-1:0] unit_flush_i,

    output logic [31:0] result_o,
    output logic result_valid_o
);
    logic [31:0] unit_results [UNIT_NUM-1:0];
    logic [UNIT_NUM-1:0] unit_valids;

    // Stage operands for single-cycle units. The registered unit bit is its valid.
    // they are used to balance units and increase fmax, as the result will already be retired at 2 cycle even if we complete it in 1 cycle
    logic [UNIT_NUM-1:0]  reg_unit_sel_q;
    logic [31:0]          reg_rs1_q;
    logic [31:0]          reg_rs2_q;
    logic [OP_WIDTH-1:0]  reg_op_q;

    logic reg_dispatch;
    // 0: bitmap, 2: xperm, 5: nist_hash, 6: shangmi_hash
    assign reg_dispatch = dispatch_i && (unit_sel_i[0] || unit_sel_i[2] || unit_sel_i[5] || unit_sel_i[6]);

    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) begin
            reg_unit_sel_q <= {UNIT_NUM{1'b0}};
            reg_rs1_q      <= 32'd0;
            reg_rs2_q      <= 32'd0;
            reg_op_q       <= {OP_WIDTH{1'b0}};
        end else begin
            reg_unit_sel_q <= reg_dispatch ? unit_sel_i : {UNIT_NUM{1'b0}};
            if (reg_dispatch) begin
                reg_rs1_q <= rs1_i;
                reg_rs2_q <= rs2_i;
                reg_op_q  <= op_i;
            end
        end
    end

    // Retiring result belongs to the controller's FIFO head unit.
    logic [UNIT_NUM-1:0] unit_active;
    assign unit_active    = retire_unit_sel_i & unit_valids;
    assign result_valid_o = |unit_active; // is head entry valid?

    always_comb begin
        result_o = 32'd0;
        for (int i = 0; i < UNIT_NUM; i++) begin
            result_o |= {32{unit_active[i]}} & unit_results[i];
        end
    end

    // Functional units
    /* verilator lint_off PINCONNECTEMPTY */
    bitmap_unit #(
        .OP_WIDTH(OP_WIDTH),
        .AUX_WIDTH(AUX_WIDTH)
    ) bitmap_unit (
        .clk_i(clk_i),
        .rst_ni(rst_ni),
        .flush_i(unit_flush_i[0]),
        .valid_i(reg_unit_sel_q[0]),
        .ready_o(),
        .op_i(reg_op_q),
        .rs1_i(reg_rs1_q),
        .rs2_i(reg_rs2_q),
        .aux_i('0),
        .valid_o(unit_valids[0]),
        .ready_i(consumer_ready_i & retire_unit_sel_i[0]),
        .result_o(unit_results[0])
    );

    clmul_unit #(
        .OP_WIDTH(OP_WIDTH),
        .AUX_WIDTH(AUX_WIDTH)
    ) clmul_unit (
        .clk_i(clk_i),
        .rst_ni(rst_ni),
        .flush_i(unit_flush_i[1]),
        .valid_i(unit_sel_i[1] & dispatch_i),
        .ready_o(),
        .op_i(op_i),
        .rs1_i(rs1_i),
        .rs2_i(rs2_i),
        .aux_i(aux_i),
        .valid_o(unit_valids[1]),
        .ready_i(consumer_ready_i & retire_unit_sel_i[1]),
        .result_o(unit_results[1])
    );

    xperm_unit #(
        .OP_WIDTH(OP_WIDTH),
        .AUX_WIDTH(AUX_WIDTH)
    ) xperm_unit (
        .clk_i(clk_i),
        .rst_ni(rst_ni),
        .flush_i(unit_flush_i[2]),
        .valid_i(reg_unit_sel_q[2]),
        .ready_o(),
        .op_i(reg_op_q),
        .rs1_i(reg_rs1_q),
        .rs2_i(reg_rs2_q),
        .aux_i('0),
        .valid_o(unit_valids[2]),
        .ready_i(consumer_ready_i & retire_unit_sel_i[2]),
        .result_o(unit_results[2])
    );

    aes_crypto_unit #(
        .OP_WIDTH(OP_WIDTH),
        .AUX_WIDTH(AUX_WIDTH)
    ) aes_crypto_unit (
        .clk_i(clk_i),
        .rst_ni(rst_ni),
        .flush_i(unit_flush_i[3]),
        .valid_i(unit_sel_i[3] & dispatch_i),
        .ready_o(),
        .op_i(op_i),
        .rs1_i(rs1_i),
        .rs2_i(rs2_i),
        .aux_i(aux_i),
        .valid_o(unit_valids[3]),
        .ready_i(consumer_ready_i & retire_unit_sel_i[3]),
        .result_o(unit_results[3])
    );

    shangmi_crypto_unit #(
        .OP_WIDTH(OP_WIDTH),
        .AUX_WIDTH(AUX_WIDTH)
    ) shangmi_crypto_unit (
        .clk_i(clk_i),
        .rst_ni(rst_ni),
        .flush_i(unit_flush_i[4]),
        .valid_i(unit_sel_i[4] & dispatch_i),
        .ready_o(),
        .op_i(op_i),
        .rs1_i(rs1_i),
        .rs2_i(rs2_i),
        .aux_i(aux_i),
        .valid_o(unit_valids[4]),
        .ready_i(consumer_ready_i & retire_unit_sel_i[4]),
        .result_o(unit_results[4])
    );

    nist_hash_unit #(
        .OP_WIDTH(OP_WIDTH),
        .AUX_WIDTH(AUX_WIDTH)
    ) nist_hash_unit (
        .clk_i(clk_i),
        .rst_ni(rst_ni),
        .flush_i(unit_flush_i[5]),
        .valid_i(reg_unit_sel_q[5]),
        .ready_o(),
        .op_i(reg_op_q),
        .rs1_i(reg_rs1_q),
        .rs2_i(reg_rs2_q),
        .aux_i('0),
        .valid_o(unit_valids[5]),
        .ready_i(consumer_ready_i & retire_unit_sel_i[5]),
        .result_o(unit_results[5])
    );

    shangmi_hash_unit #(
        .OP_WIDTH(OP_WIDTH),
        .AUX_WIDTH(AUX_WIDTH)
    ) shangmi_hash_unit (
        .clk_i(clk_i),
        .rst_ni(rst_ni),
        .flush_i(unit_flush_i[6]),
        .valid_i(reg_unit_sel_q[6]),
        .ready_o(),
        .op_i(reg_op_q),
        .rs1_i(reg_rs1_q),
        .rs2_i(reg_rs2_q),
        .aux_i('0),
        .valid_o(unit_valids[6]),
        .ready_i(consumer_ready_i & retire_unit_sel_i[6]),
        .result_o(unit_results[6])
    );
    /* verilator lint_on PINCONNECTEMPTY */
endmodule

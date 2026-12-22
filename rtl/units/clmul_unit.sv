module clmul_unit #(
  parameter int unsigned OP_WIDTH = 4,
  parameter int unsigned AUX_WIDTH = 5
) (
  input  logic                 clk_i,
  input  logic                 rst_ni,

  input  logic                 valid_i, // valid_i indicates that the request is valid and the unit should sample the inputs
  output logic                 ready_o, // ready_o indicates that the unit can accept new request
  input  logic [OP_WIDTH-1:0]  op_i, // op_i[0]=0 for clmul, op_i[0]=1 for clmulh
  input  logic [31:0]          rs1_i, // rs1_i is the first source operand
  input  logic [31:0]          rs2_i, // rs2_i is the second source operand
  input  logic [AUX_WIDTH-1:0] aux_i, // unused
  output logic                 valid_o, // valid_o indicates that the unit has a valid result to be consumed
  input  logic                 ready_i, // ready_i indicates that the consumer is ready to accept the result
  output logic [31:0]          result_o // result_o is the output of the unit, which is the result of the operation
);

  import rv32_crypto_pkg::*;

  logic              op_q;
  clmul_fsm_stages_e state_q;

  logic        output_ready;
  logic [31:0] core_word;

  assign output_ready = !valid_o || ready_i;
  assign ready_o      = (state_q == IDLE) || output_ready;

  // Select the 2-cycle CLMUL core at compile time (see rtl/units/misc/clmul_cores.sv).
`ifdef CLMUL_IMPL_REVERSE
  clmul_core_reverse u_clmul_core (
    .clk_i  (clk_i),
    .rst_ni (rst_ni),
    .en_i   (ready_o && valid_i),
    .op_i   (op_i[0]),
    .op_q   (op_q),
    .rs1_i  (rs1_i),
    .rs2_i  (rs2_i),
    .word_o (core_word)
  );
`elsif CLMUL_IMPL_BASELINE
  clmul_core_baseline u_clmul_core (
    .clk_i  (clk_i),
    .rst_ni (rst_ni),
    .en_i   (ready_o && valid_i),
    .op_q   (op_q),
    .rs1_i  (rs1_i),
    .rs2_i  (rs2_i),
    .word_o (core_word)
  );
`else
  clmul_core_karatsuba u_clmul_core (
    .clk_i  (clk_i),
    .rst_ni (rst_ni),
    .en_i   (ready_o && valid_i),
    .op_q   (op_q),
    .rs1_i  (rs1_i),
    .rs2_i  (rs2_i),
    .word_o (core_word)
  );
`endif

  always_ff @(posedge clk_i or negedge rst_ni) begin
    if (!rst_ni) begin
      valid_o  <= 1'b0;
      result_o <= '0;
      state_q  <= IDLE;
      op_q     <= 1'b0;
    end else begin
      if (state_q == STAGE1 && output_ready) begin
        valid_o  <= 1'b1;
        result_o <= core_word;
      end else if (valid_o && ready_i) begin
        valid_o  <= 1'b0;
      end

      if (ready_o && valid_i) begin
        op_q    <= op_i[0];
        state_q <= STAGE1;
      end else if (state_q == STAGE1 && output_ready) begin
        state_q <= IDLE;
      end
    end
  end
endmodule

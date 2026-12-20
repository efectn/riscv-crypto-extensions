// RV32 SM4 unit (sm4ed, sm4ks), 2-cycle IDLE -> STAGE1 pipeline.
// 1. Stage 0: select byte from rs2_i via aux_i[1:0], feed the active SM4 core on accept.
// 2. Stage 1: take the 32-bit core word, rotate by bs*8, XOR with rs1_q, and latch result_o.
// SM4_IMPL modes: bram_tbox (default), lut_case, lut_tbox, canright.

module shangmi_crypto_unit #(
  parameter int unsigned OP_WIDTH = 4,
  parameter int unsigned AUX_WIDTH = 5
) (
  input  logic                 clk_i,
  input  logic                 rst_ni,
  input  logic                 flush_i, // flush_i clears in-flight state and pending output

  input  logic                 valid_i, // valid_i indicates that the request is valid and the unit should sample the inputs
  output logic                 ready_o, // ready_o indicates that the unit can accept new request
  input  logic [OP_WIDTH-1:0]  op_i, // op_i is used to differentiate the operations in the unit
  input  logic [31:0]          rs1_i, // rs1_i is the first source operand
  input  logic [31:0]          rs2_i, // rs2_i is the second source operand or the immediate
  input  logic [AUX_WIDTH-1:0] aux_i, // aux_i is the auxiliary input (aux_i[1:0] selects the byte index)
  output logic                 valid_o, // valid_o indicates that the unit has a valid result to be consumed
  input  logic                 ready_i, // ready_i indicates that the consumer is ready to accept the result
  output logic [31:0]          result_o // result_o is the output of the unit, which is the result of the operation
);

  import rv32_utils_pkg::*;
  import rv32_crypto_pkg::*;

  /* verilator lint_off UNUSEDSIGNAL */
  logic [OP_WIDTH-1:0]  op_q;
  /* verilator lint_on UNUSEDSIGNAL */
  logic [31:0]          rs1_q;
  logic [AUX_WIDTH-1:0] aux_q;
  clmul_fsm_stages_e    state_q;

  logic [4:0]  shamt_i, shamt_q;
  logic [7:0]  sbox_in;
  logic        accept_req;
  logic [31:0] core_word;
  logic [31:0] result_d;

  assign shamt_i    = {aux_i[1:0], 3'd0};
  assign shamt_q    = {aux_q[1:0], 3'd0};
  assign sbox_in    = rs2_i[shamt_i +: 8];
  assign ready_o    = !valid_o || ready_i;
  assign accept_req = ready_o && valid_i;

  // Select the 2-cycle SM4 round core at compile time (see rtl/units/misc/sm4_cores.sv).
`ifdef SM4_IMPL_LUT_CASE
  sm4_core_lut_case #(.OP_WIDTH(OP_WIDTH)) u_sm4_core (
    .clk_i     (clk_i),
    .rst_ni    (rst_ni),
    .en_i      (accept_req),
    .in_byte_i (sbox_in),
    .op_q      (op_q),
    .word_o    (core_word)
  );
`elsif SM4_IMPL_LUT_TBOX
  sm4_core_lut_tbox #(.OP_WIDTH(OP_WIDTH)) u_sm4_core (
    .clk_i     (clk_i),
    .rst_ni    (rst_ni),
    .en_i      (accept_req),
    .in_byte_i (sbox_in),
    .op_q      (op_q),
    .word_o    (core_word)
  );
`elsif SM4_IMPL_CANRIGHT
  sm4_core_canright #(.OP_WIDTH(OP_WIDTH)) u_sm4_core (
    .clk_i     (clk_i),
    .rst_ni    (rst_ni),
    .en_i      (accept_req),
    .in_byte_i (sbox_in),
    .op_q      (op_q),
    .word_o    (core_word)
  );
`else
  sm4_core_bram_tbox #(.OP_WIDTH(OP_WIDTH)) u_sm4_core (
    .clk_i     (clk_i),
    .en_i      (accept_req),
    .in_byte_i (sbox_in),
    .op_i      (op_i),
    .word_o    (core_word)
  );
`endif

  assign result_d = rol(core_word, $unsigned(shamt_q)) ^ rs1_q;

  always_ff @(posedge clk_i or negedge rst_ni) begin
    if (!rst_ni) begin
      valid_o  <= 1'b0;
      result_o <= '0;
      state_q  <= IDLE;
      rs1_q    <= 32'd0;
      aux_q    <= {AUX_WIDTH{1'b0}};
      op_q     <= {OP_WIDTH{1'b0}};
    end else if (flush_i) begin
      valid_o  <= 1'b0;
      state_q  <= IDLE;
    end else begin
      if (valid_o && ready_i)
        valid_o <= 1'b0;

      case (state_q)
        IDLE: begin
          if (accept_req) begin
            op_q    <= op_i;
            rs1_q   <= rs1_i;
            aux_q   <= aux_i;
            state_q <= STAGE1;
          end
        end
        STAGE1: begin
          if (ready_o) begin
            valid_o  <= 1'b1;
            result_o <= result_d;

            if (valid_i) begin
              op_q    <= op_i;
              rs1_q   <= rs1_i;
              aux_q   <= aux_i;
              state_q <= STAGE1;
            end else begin
              state_q <= IDLE;
            end
          end
        end
        default: state_q <= IDLE;
      endcase
    end
  end
endmodule

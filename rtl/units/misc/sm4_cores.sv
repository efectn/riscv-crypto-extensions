// 2-cycle SM4 round cores for shangmi_crypto_unit (Stage 0 -> pipeline register -> Stage 1).
// Each core outputs the 32-bit pre-rotate word: L(S(x)) for sm4ed or L'(S(x)) for sm4ks.
// 1. sm4_core_lut_case  : 256x8 combinational S-box in Stage 0, L/L' linear layer in Stage 1.
// 2. sm4_core_lut_tbox  : register input byte in Stage 0, 512x32 combinational T-box in Stage 1.
// 3. sm4_core_canright  : split Canright S-box across Stage 0/1, L/L' linear layer in Stage 1.
// 4. sm4_core_bram_tbox : synchronous 512x32 BRAM T-box loaded via $readmemh.

/* verilator lint_off DECLFILENAME */

module sm4_core_lut_case #(
  parameter int unsigned OP_WIDTH = 4
) (
  input  logic                clk_i,
  input  logic                rst_ni,
  input  logic                en_i,
  input  logic [7:0]          in_byte_i,
  input  logic [OP_WIDTH-1:0] op_q,
  output logic [31:0]         word_o
);
  import rv32_crypto_pkg::*;

  logic [7:0]  sbox_out_d, sbox_out_q;
  logic [31:0] sbox_word;

  sm4_sbox sbox_inst (
    .in_byte  (in_byte_i),
    .out_byte (sbox_out_d)
  );

  always_ff @(posedge clk_i or negedge rst_ni) begin
    if (!rst_ni) begin
      sbox_out_q <= 8'd0;
    end else if (en_i) begin
      sbox_out_q <= sbox_out_d;
    end
  end

  assign sbox_word = {24'd0, sbox_out_q};

  always_comb begin
    case (op_q)
      SM4ED:   word_o = sbox_word ^ (sbox_word << 8) ^ (sbox_word << 2) ^ (sbox_word << 18) ^ ((sbox_word & 32'h0000003F) << 26) ^ ((sbox_word & 32'h000000C0) << 10);
      SM4KS:   word_o = sbox_word ^ ((sbox_word & 32'h00000007) << 29) ^ ((sbox_word & 32'h000000FE) << 7) ^ ((sbox_word & 32'h00000001) << 23) ^ ((sbox_word & 32'h000000F8) << 13);
      default: word_o = 32'd0;
    endcase
  end
endmodule

module sm4_core_lut_tbox #(
  parameter int unsigned OP_WIDTH = 4
) (
  input  logic                clk_i,
  input  logic                rst_ni,
  input  logic                en_i,
  input  logic [7:0]          in_byte_i,
  input  logic [OP_WIDTH-1:0] op_q,
  output logic [31:0]         word_o
);
  import rv32_crypto_pkg::*;

  logic [7:0] in_byte_q;

  // Stage 0: latch input byte to decouple the combinational T-box from core EX / decoder.
  always_ff @(posedge clk_i or negedge rst_ni) begin
    if (!rst_ni) begin
      in_byte_q <= 8'd0;
    end else if (en_i) begin
      in_byte_q <= in_byte_i;
    end
  end

  // Stage 1: direct 512x32 T-box lookup (includes L for sm4ed and L' for sm4ks).
  sm4_tbox tbox_inst (
    .in_byte  (in_byte_q),
    .ks_i     (op_q == SM4KS),
    .out_word (word_o)
  );
endmodule

module sm4_core_canright #(
  parameter int unsigned OP_WIDTH = 4
) (
  input  logic                clk_i,
  input  logic                rst_ni,
  input  logic                en_i,
  input  logic [7:0]          in_byte_i,
  input  logic [OP_WIDTH-1:0] op_q,
  output logic [31:0]         word_o
);
  import rv32_crypto_pkg::*;

  logic [7:0]  u_d, u_q;
  logic [3:0]  d_d, d_q;
  logic [7:0]  sbox_out;
  logic [31:0] sbox_word;

  // Stage 0: Canright front half -> 12-bit midpoint register {u_q, d_q}.
  sm4_sbox_canright_stage0 canright_s0_inst (
    .in_byte (in_byte_i),
    .u_o     (u_d),
    .d_o     (d_d)
  );

  always_ff @(posedge clk_i or negedge rst_ni) begin
    if (!rst_ni) begin
      u_q <= 8'd0;
      d_q <= 4'd0;
    end else if (en_i) begin
      u_q <= u_d;
      d_q <= d_d;
    end
  end

  // Stage 1: Canright back half + L/L' linear layer.
  sm4_sbox_canright_stage1 canright_s1_inst (
    .u_i      (u_q),
    .d_i      (d_q),
    .out_byte (sbox_out)
  );

  assign sbox_word = {24'd0, sbox_out};

  always_comb begin
    case (op_q)
      SM4ED:   word_o = sbox_word ^ (sbox_word << 8) ^ (sbox_word << 2) ^ (sbox_word << 18) ^ ((sbox_word & 32'h0000003F) << 26) ^ ((sbox_word & 32'h000000C0) << 10);
      SM4KS:   word_o = sbox_word ^ ((sbox_word & 32'h00000007) << 29) ^ ((sbox_word & 32'h000000FE) << 7) ^ ((sbox_word & 32'h00000001) << 23) ^ ((sbox_word & 32'h000000F8) << 13);
      default: word_o = 32'd0;
    endcase
  end
endmodule

`ifndef SM4_IMPL_LUT_CASE
`ifndef SM4_IMPL_LUT_TBOX
`ifndef SM4_IMPL_CANRIGHT
module sm4_core_bram_tbox #(
  parameter int unsigned OP_WIDTH = 4
) (
  input  logic                clk_i,
  input  logic                en_i,
  input  logic [7:0]          in_byte_i,
  input  logic [OP_WIDTH-1:0] op_i,
  output logic [31:0]         word_o
);
  import rv32_crypto_pkg::*;

  // Stage 0 -> Stage 1: synchronous BRAM read replaces both S-box and L/L' linear layer.
  sm4_tbox_bram tbox_bram_inst (
    .clk_i    (clk_i),
    .en_i     (en_i),
    .in_byte  (in_byte_i),
    .ks_i     (op_i == SM4KS),
    .out_word (word_o)
  );
endmodule
`endif
`endif
`endif

/* verilator lint_on DECLFILENAME */

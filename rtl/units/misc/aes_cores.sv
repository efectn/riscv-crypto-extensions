// 2-cycle AES round cores for aes_crypto_unit (Stage 0 -> pipeline register -> Stage 1).
// Each core outputs the 32-bit pre-rotate word (MixCol(S), S, InvMixCol(InvS), or InvS).
// 1. aes_core_lut_case  : 512x8 combinational S-box in Stage 0, MixColumn in Stage 1.
// 2. aes_core_lut_tbox  : register input byte in Stage 0, 512x32 combinational T-box in Stage 1.
// 3. aes_core_canright  : split Canright S-box across Stage 0/1, MixColumn in Stage 1.
// 4. aes_core_bram_tbox : synchronous 512x32 BRAM T-box loaded via $readmemh.

/* verilator lint_off DECLFILENAME */

module aes_core_lut_case #(
  parameter int unsigned OP_WIDTH = 4
) (
  input  logic                clk_i,
  input  logic                rst_ni,
  input  logic                en_i,
  input  logic [7:0]          in_byte_i,
  input  logic [OP_WIDTH-1:0] op_i,
  input  logic [OP_WIDTH-1:0] op_q,
  output logic [31:0]         word_o
);
  import rv32_crypto_pkg::*;

  logic [7:0]  sbox_out_d, sbox_out_q;
  logic [31:0] mixcolumn_result;

  aes_sbox sbox_inst (
    .in_byte  (in_byte_i),
    .inv_i    (op_i == AES32DSMI || op_i == AES32DSI),
    .out_byte (sbox_out_d)
  );

  always_ff @(posedge clk_i or negedge rst_ni) begin
    if (!rst_ni) begin
      sbox_out_q <= 8'd0;
    end else if (en_i) begin
      sbox_out_q <= sbox_out_d;
    end
  end

  aes_mixcolumn mixcolumn_inst (
    .in_byte  (sbox_out_q),
    .inv_i    (op_q == AES32DSMI),
    .out_word (mixcolumn_result)
  );

  always_comb begin
    case (op_q)
      AES32DSMI, AES32ESMI: word_o = mixcolumn_result;
      default:              word_o = {24'd0, sbox_out_q};
    endcase
  end
endmodule

module aes_core_lut_tbox #(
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

  logic [7:0]  in_byte_q;
  logic [31:0] tbox_word;
  logic [7:0]  dsi_sbox_byte;

  // Stage 0: latch input byte to decouple the combinational T-box from decoder/controller.
  always_ff @(posedge clk_i or negedge rst_ni) begin
    if (!rst_ni) begin
      in_byte_q <= 8'd0;
    end else if (en_i) begin
      in_byte_q <= in_byte_i;
    end
  end

  // Stage 1: lookup 512x32 T-box; XOR of all 4 InvMixColumn bytes recovers InvSBox (14^9^13^11 == 1).
  aes_tbox tbox_inst (
    .in_byte  (in_byte_q),
    .inv_i    (op_q == AES32DSMI || op_q == AES32DSI),
    .out_word (tbox_word)
  );

  always_comb begin
    dsi_sbox_byte = tbox_word[31:24] ^ tbox_word[23:16] ^ tbox_word[15:8] ^ tbox_word[7:0];
    case (op_q)
      AES32DSMI, AES32ESMI: word_o = tbox_word;
      AES32ESI:             word_o = {24'd0, tbox_word[15:8]};
      default:              word_o = {24'd0, dsi_sbox_byte};
    endcase
  end
endmodule

module aes_core_canright #(
  parameter int unsigned OP_WIDTH = 4
) (
  input  logic                clk_i,
  input  logic                rst_ni,
  input  logic                en_i,
  input  logic [7:0]          in_byte_i,
  input  logic [OP_WIDTH-1:0] op_i,
  input  logic [OP_WIDTH-1:0] op_q,
  output logic [31:0]         word_o
);
  import rv32_crypto_pkg::*;

  logic [7:0]  u_d, u_q;
  logic [3:0]  d_d, d_q;
  logic [7:0]  sbox_out;
  logic [31:0] mixcolumn_result;

  // Stage 0: Canright front half -> 12-bit midpoint register {u_q, d_q}.
  aes_sbox_canright_stage0 canright_s0_inst (
    .in_byte (in_byte_i),
    .inv_i   (op_i == AES32DSMI || op_i == AES32DSI),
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

  // Stage 1: Canright back half + MixColumn.
  aes_sbox_canright_stage1 canright_s1_inst (
    .u_i      (u_q),
    .d_i      (d_q),
    .inv_i    (op_q == AES32DSMI || op_q == AES32DSI),
    .out_byte (sbox_out)
  );

  aes_mixcolumn mixcolumn_inst (
    .in_byte  (sbox_out),
    .inv_i    (op_q == AES32DSMI),
    .out_word (mixcolumn_result)
  );

  always_comb begin
    case (op_q)
      AES32DSMI, AES32ESMI: word_o = mixcolumn_result;
      default:              word_o = {24'd0, sbox_out};
    endcase
  end
endmodule

`ifndef AES_IMPL_LUT_CASE
`ifndef AES_IMPL_LUT_TBOX
`ifndef AES_IMPL_CANRIGHT
module aes_core_bram_tbox #(
  parameter int unsigned OP_WIDTH = 4
) (
  input  logic                clk_i,
  input  logic                en_i,
  input  logic [7:0]          in_byte_i,
  input  logic [OP_WIDTH-1:0] op_i,
  input  logic [OP_WIDTH-1:0] op_q,
  output logic [31:0]         word_o
);
  import rv32_crypto_pkg::*;

  logic [31:0] tbox_word;
  logic [7:0]  dsi_sbox_byte;

  // Stage 0 -> Stage 1: synchronous BRAM read replaces both S-box and MixColumn.
  aes_tbox_bram tbox_bram_inst (
    .clk_i    (clk_i),
    .en_i     (en_i),
    .in_byte  (in_byte_i),
    .inv_i    (op_i == AES32DSMI || op_i == AES32DSI),
    .out_word (tbox_word)
  );

  always_comb begin
    dsi_sbox_byte = tbox_word[31:24] ^ tbox_word[23:16] ^ tbox_word[15:8] ^ tbox_word[7:0];
    case (op_q)
      AES32DSMI, AES32ESMI: word_o = tbox_word;
      AES32ESI:             word_o = {24'd0, tbox_word[15:8]};
      default:              word_o = {24'd0, dsi_sbox_byte};
    endcase
  end
endmodule
`endif
`endif
`endif

/* verilator lint_on DECLFILENAME */

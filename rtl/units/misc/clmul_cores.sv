// 2-cycle RV32 CLMUL cores for clmul_unit (Stage 0 -> pipeline register -> Stage 1).
// Each core outputs the 32-bit clmul (op_q=0) or clmulh (op_q=1) result.
// 1. clmul_core_karatsuba : 16-bit leaf parallel Karatsuba (Stage 0: L/H/M, Stage 1: XOR combine).
// 2. clmul_core_reverse   : bit-reversed narrow half-multiplier (computes only lower 32 bits).
// 3. clmul_core_baseline  : classical 32x16 (Stage 0) + 32x16 (Stage 1).

/* verilator lint_off DECLFILENAME */

module clmul_core_karatsuba (
  input  logic        clk_i,
  input  logic        rst_ni,
  input  logic        en_i,
  input  logic        op_q,
  input  logic [31:0] rs1_i,
  input  logic [31:0] rs2_i,
  output logic [31:0] word_o
);

  function automatic logic [31:0] clmul16(input logic [15:0] a, input logic [15:0] b);
    logic [31:0] prod;
    prod = 32'd0;
    for (int i = 0; i < 16; i++) begin
      if (b[i]) prod = prod ^ ({16'd0, a} << i);
    end
    return prod;
  endfunction

  logic [31:0] p_lo_d, p_hi_d, p_mid_d;
  logic [31:0] p_lo_q, p_hi_q, p_mid_q;
  logic [31:0] mid_term;
  logic [63:0] full_prod;

  // Stage 0: compute the three 16x16 Karatsuba sub-products in parallel.
  always_comb begin
    p_lo_d  = clmul16(rs1_i[15:0], rs2_i[15:0]);
    p_hi_d  = clmul16(rs1_i[31:16], rs2_i[31:16]);
    p_mid_d = clmul16(rs1_i[15:0] ^ rs1_i[31:16], rs2_i[15:0] ^ rs2_i[31:16]);
  end

  always_ff @(posedge clk_i or negedge rst_ni) begin
    if (!rst_ni) begin
      p_lo_q  <= 32'd0;
      p_hi_q  <= 32'd0;
      p_mid_q <= 32'd0;
    end else if (en_i) begin
      p_lo_q  <= p_lo_d;
      p_hi_q  <= p_hi_d;
      p_mid_q <= p_mid_d;
    end
  end

  // Stage 1: recombine L, H, and M into the 64-bit product and select clmul/clmulh.
  always_comb begin
    mid_term  = p_mid_q ^ p_lo_q ^ p_hi_q;
    full_prod = {p_hi_q, p_lo_q} ^ {16'd0, mid_term, 16'd0};
    word_o    = op_q ? full_prod[63:32] : full_prod[31:0];
  end

endmodule

module clmul_core_reverse (
  input  logic        clk_i,
  input  logic        rst_ni,
  input  logic        en_i,
  input  logic        op_i,
  input  logic        op_q,
  input  logic [31:0] rs1_i,
  input  logic [31:0] rs2_i,
  output logic [31:0] word_o
);

  function automatic logic [31:0] bitrev32(input logic [31:0] x);
    logic [31:0] y;
    for (int i = 0; i < 32; i++) y[i] = x[31 - i];
    return y;
  endfunction

  logic [31:0] a_in, b_in;
  logic [31:0] stage0_d, stage0_q;
  logic [15:0] a_lo_q, b_hi_q;
  logic [31:0] stage1_d, prod_lo, prod_rev;

  // For clmulh, bit-reverse operands so only the lower 32 bits of the product are needed.
  assign a_in = op_i ? bitrev32(rs1_i) : rs1_i;
  assign b_in = op_i ? bitrev32(rs2_i) : rs2_i;

  // Stage 0: multiply by the lower 16 bits of b_in (keeping only lower 32 product bits).
  always_comb begin
    stage0_d = 32'd0;
    for (int i = 0; i < 16; i++) begin
      if (b_in[i]) stage0_d = stage0_d ^ (a_in << i);
    end
  end

  always_ff @(posedge clk_i or negedge rst_ni) begin
    if (!rst_ni) begin
      a_lo_q   <= 16'd0;
      b_hi_q   <= 16'd0;
      stage0_q <= 32'd0;
    end else if (en_i) begin
      a_lo_q   <= a_in[15:0];
      b_hi_q   <= b_in[31:16];
      stage0_q <= stage0_d;
    end
  end

  // Stage 1: accumulate upper 16 bits (only a_lo_q contributes to bits [31:16]), then un-reverse clmulh.
  always_comb begin
    stage1_d = 32'd0;
    for (int i = 0; i < 16; i++) begin
      if (b_hi_q[i]) stage1_d = stage1_d ^ ({16'd0, a_lo_q} << (i + 16));
    end

    prod_lo  = stage0_q ^ stage1_d;
    prod_rev = bitrev32(prod_lo);
    word_o   = op_q ? {1'b0, prod_rev[31:1]} : prod_lo;
  end

endmodule

module clmul_core_baseline (
  input  logic        clk_i,
  input  logic        rst_ni,
  input  logic        en_i,
  input  logic        op_q,
  input  logic [31:0] rs1_i,
  input  logic [31:0] rs2_i,
  output logic [31:0] word_o
);

  logic [31:0] rs1_q;
  logic [15:0] rs2_q;
  logic [63:0] stage0_d, stage0_q;
  logic [63:0] stage1_d, result_full;

  // Stage 0: multiply by the lower 16 bits of rs2_i.
  always_comb begin
    stage0_d = 64'd0;
    for (int i = 0; i < 16; i++) begin
      if (rs2_i[i]) stage0_d = stage0_d ^ ({32'd0, rs1_i} << i);
    end
  end

  always_ff @(posedge clk_i or negedge rst_ni) begin
    if (!rst_ni) begin
      rs1_q    <= 32'd0;
      rs2_q    <= 16'd0;
      stage0_q <= 64'd0;
    end else if (en_i) begin
      rs1_q    <= rs1_i;
      rs2_q    <= rs2_i[31:16];
      stage0_q <= stage0_d;
    end
  end

  // Stage 1: multiply by the upper 16 bits and combine into the 64-bit product.
  always_comb begin
    stage1_d = 64'd0;
    for (int i = 0; i < 16; i++) begin
      if (rs2_q[i]) stage1_d = stage1_d ^ ({32'd0, rs1_q} << i);
    end
    result_full = stage0_q ^ (stage1_d << 16);
    word_o      = op_q ? result_full[63:32] : result_full[31:0];
  end

endmodule

/* verilator lint_on DECLFILENAME */

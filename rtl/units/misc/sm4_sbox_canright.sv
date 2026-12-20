// Canright-style SM4 S-box in GF(((2^2)^2)^2), split for 2-cycle balance:
// 1. stage0: SM4 affine + isomorphism to Canright normal basis -> GF(2^4) sq_scale ^ mul -> {u_o, d_o}
// 2. stage1: GF(2^4) inverse of d_i -> multiply by g0/g1 -> inverse isomorphism + SM4 affine -> out_byte

/* verilator lint_off DECLFILENAME */

module sm4_sbox_canright_stage0 (
  input  logic [7:0] in_byte,
  output logic [7:0] u_o,
  output logic [3:0] d_o
);

  // Combined SM4 input affine + GF(2^8, 0x1F5) -> Canright normal basis isomorphism.
  function automatic logic [7:0] map_sm4_to_canright(input logic [7:0] x);
    logic [7:0] y;
    y[7] = x[5] ^ x[3] ^ x[1] ^ x[0];
    y[6] = x[7] ^ x[6] ^ x[4] ^ x[3] ^ x[2] ^ x[0];
    y[5] = x[6] ^ x[2];
    y[4] = x[6] ^ x[2] ^ x[1];
    y[3] = x[5] ^ x[4] ^ x[3] ^ x[2] ^ 1'b1;
    y[2] = x[7] ^ x[3] ^ x[1];
    y[1] = x[7] ^ x[5] ^ x[3] ^ 1'b1;
    y[0] = x[7] ^ x[4] ^ x[2] ^ x[0] ^ 1'b1;
    return y;
  endfunction

  function automatic logic [1:0] gf2p2_mul(input logic [1:0] g, input logic [1:0] d);
    logic common_term;
    logic [1:0] res;
    common_term = (g[1] ^ g[0]) & (d[1] ^ d[0]);
    res[1]      = (g[1] & d[1]) ^ common_term;
    res[0]      = (g[0] & d[0]) ^ common_term;
    return res;
  endfunction

  function automatic logic [3:0] gf2p4_mul(input logic [3:0] g, input logic [3:0] d);
    logic [1:0] g_hi, g_lo, d_hi, d_lo;
    logic [1:0] cross_mul, cross_scaled;
    logic [3:0] res;
    g_hi         = g[3:2];
    g_lo         = g[1:0];
    d_hi         = d[3:2];
    d_lo         = d[1:0];
    cross_mul    = gf2p2_mul(g_hi ^ g_lo, d_hi ^ d_lo);
    cross_scaled = {cross_mul[0], cross_mul[1] ^ cross_mul[0]};
    res[3:2]     = gf2p2_mul(g_hi, d_hi) ^ cross_scaled;
    res[1:0]     = gf2p2_mul(g_lo, d_lo) ^ cross_scaled;
    return res;
  endfunction

  function automatic logic [3:0] gf2p4_sq_scale(input logic [3:0] a);
    return {a[0] ^ a[2], a[1] ^ a[3], a[0] ^ a[1], a[0]};
  endfunction

  logic [3:0] g_hi, g_lo;
  logic [3:0] sq_term, mul_term;

  always_comb begin
    u_o      = map_sm4_to_canright(in_byte);
    g_hi     = u_o[7:4];
    g_lo     = u_o[3:0];
    sq_term  = gf2p4_sq_scale(g_hi ^ g_lo);
    mul_term = gf2p4_mul(g_hi, g_lo);
    d_o      = sq_term ^ mul_term;
  end

endmodule

module sm4_sbox_canright_stage1 (
  input  logic [7:0] u_i,
  input  logic [3:0] d_i,
  output logic [7:0] out_byte
);

  // Combined Canright normal basis -> GF(2^8, 0x1F5) + SM4 output affine.
  function automatic logic [7:0] map_canright_to_sm4(input logic [7:0] x);
    logic [7:0] y;
    y[7] = x[1] ^ 1'b1;
    y[6] = x[6] ^ x[5] ^ x[4] ^ x[3] ^ x[2] ^ x[1] ^ x[0] ^ 1'b1;
    y[5] = x[7] ^ x[3] ^ x[1] ^ x[0];
    y[4] = x[7] ^ x[5] ^ x[4] ^ x[3] ^ 1'b1;
    y[3] = x[2];
    y[2] = x[5] ^ x[3] ^ x[1] ^ x[0];
    y[1] = x[7] ^ x[5] ^ x[4] ^ x[3] ^ x[2] ^ x[1] ^ x[0] ^ 1'b1;
    y[0] = x[7] ^ x[4] ^ x[3] ^ 1'b1;
    return y;
  endfunction

  function automatic logic [1:0] gf2p2_mul(input logic [1:0] g, input logic [1:0] d);
    logic common_term;
    logic [1:0] res;
    common_term = (g[1] ^ g[0]) & (d[1] ^ d[0]);
    res[1]      = (g[1] & d[1]) ^ common_term;
    res[0]      = (g[0] & d[0]) ^ common_term;
    return res;
  endfunction

  function automatic logic [1:0] gf2p2_sq_scale(input logic [1:0] g);
    return {g[1], g[1] ^ g[0]};
  endfunction

  function automatic logic [3:0] gf2p4_mul(input logic [3:0] g, input logic [3:0] d);
    logic [1:0] g_hi, g_lo, d_hi, d_lo;
    logic [1:0] cross_mul, cross_scaled;
    logic [3:0] res;
    g_hi         = g[3:2];
    g_lo         = g[1:0];
    d_hi         = d[3:2];
    d_lo         = d[1:0];
    cross_mul    = gf2p2_mul(g_hi ^ g_lo, d_hi ^ d_lo);
    cross_scaled = {cross_mul[0], cross_mul[1] ^ cross_mul[0]};
    res[3:2]     = gf2p2_mul(g_hi, d_hi) ^ cross_scaled;
    res[1:0]     = gf2p2_mul(g_lo, d_lo) ^ cross_scaled;
    return res;
  endfunction

  function automatic logic [3:0] gf2p4_inv(input logic [3:0] g);
    logic [1:0] g_hi, g_lo;
    logic [1:0] a, b, c_inv;
    g_hi  = g[3:2];
    g_lo  = g[1:0];
    a     = gf2p2_sq_scale(g_hi ^ g_lo);
    b     = gf2p2_mul(g_hi, g_lo);
    c_inv = {a[0] ^ b[0], a[1] ^ b[1]};
    return {gf2p2_mul(g_lo, c_inv), gf2p2_mul(g_hi, c_inv)};
  endfunction

  logic [3:0] g_hi, g_lo;
  logic [3:0] d_inv;
  logic [7:0] y_inv;

  always_comb begin
    g_hi     = u_i[7:4];
    g_lo     = u_i[3:0];
    d_inv    = gf2p4_inv(d_i);
    y_inv    = {gf2p4_mul(g_lo, d_inv), gf2p4_mul(g_hi, d_inv)};
    out_byte = map_canright_to_sm4(y_inv);
  end

endmodule

/* verilator lint_on DECLFILENAME */

// Canright (CHES 2005) combined AES S-box in GF(((2^2)^2)^2), split for 2-cycle balance:
// 1. stage0: input isomorphism (A2X / S2X) -> GF(2^4) sq_scale(g1^g0) ^ mul(g1, g0) -> {u_o, d_o}
// 2. stage1: GF(2^4) inverse of d_i -> multiply by g0/g1 -> output isomorphism (X2S / X2A) -> out_byte

/* verilator lint_off DECLFILENAME */
module aes_sbox_canright_stage0 (
  input  logic [7:0] in_byte,
  input  logic       inv_i,
  output logic [7:0] u_o,
  output logic [3:0] d_o
);

  // Isomorphic map from AES polynomial basis GF(2^8) to Canright normal basis GF((2^4)^2).
  function automatic logic [7:0] map_a2x(input logic [7:0] x);
    logic [7:0] y;
    y[7] = x[7] ^ x[6] ^ x[5] ^ x[2] ^ x[1] ^ x[0];
    y[6] = x[6] ^ x[5] ^ x[4] ^ x[0];
    y[5] = x[6] ^ x[5] ^ x[1] ^ x[0];
    y[4] = x[7] ^ x[6] ^ x[5] ^ x[0];
    y[3] = x[7] ^ x[4] ^ x[3] ^ x[1] ^ x[0];
    y[2] = x[0];
    y[1] = x[6] ^ x[5] ^ x[0];
    y[0] = x[6] ^ x[3] ^ x[2] ^ x[1] ^ x[0];
    return y;
  endfunction

  // Combined inverse-affine + isomorphic map (A2X * A^-1) for decryption.
  function automatic logic [7:0] map_s2x(input logic [7:0] x);
    logic [7:0] y;
    y[7] = x[7] ^ x[4];
    y[6] = x[6] ^ x[4] ^ x[1] ^ x[0];
    y[5] = x[6] ^ x[4];
    y[4] = x[6] ^ x[3] ^ x[1] ^ x[0];
    y[3] = x[7] ^ x[6] ^ x[4];
    y[2] = x[7] ^ x[5] ^ x[2];
    y[1] = x[4] ^ x[3] ^ x[0];
    y[0] = x[6] ^ x[5] ^ x[4] ^ x[1] ^ x[0];
    return y;
  endfunction

  // Multiplication in GF(2^2) normal basis.
  function automatic logic [1:0] gf2p2_mul(input logic [1:0] g, input logic [1:0] d);
    logic common_term;
    logic [1:0] res;
    common_term = (g[1] ^ g[0]) & (d[1] ^ d[0]);
    res[1]      = (g[1] & d[1]) ^ common_term;
    res[0]      = (g[0] & d[0]) ^ common_term;
    return res;
  endfunction

  // Multiplication in GF(2^4) normal basis using GF(2^2) sub-operations.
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

  // Combined square-and-scale in GF(2^4) normal basis (only 3 XORs).
  function automatic logic [3:0] gf2p4_sq_scale(input logic [3:0] a);
    return {a[0] ^ a[2], a[1] ^ a[3], a[0] ^ a[1], a[0]};
  endfunction

  logic [3:0] g_hi, g_lo;
  logic [3:0] sq_term, mul_term;

  always_comb begin
    // For decryption, strip the AES affine constant (0x63) before inverse-affine + A2X.
    if (inv_i) begin
      u_o = map_s2x(in_byte ^ 8'h63);
    end else begin
      u_o = map_a2x(in_byte);
    end

    g_hi     = u_o[7:4];
    g_lo     = u_o[3:0];
    sq_term  = gf2p4_sq_scale(g_hi ^ g_lo);
    mul_term = gf2p4_mul(g_hi, g_lo);
    d_o      = sq_term ^ mul_term;
  end

endmodule

module aes_sbox_canright_stage1 (
  input  logic [7:0] u_i,
  input  logic [3:0] d_i,
  input  logic       inv_i,
  output logic [7:0] out_byte
);

  // Inverse isomorphic map from Canright normal basis back to GF(2^8) (used by decryption).
  function automatic logic [7:0] map_x2a(input logic [7:0] x);
    logic [7:0] y;
    y[7] = x[4] ^ x[1];
    y[6] = x[7] ^ x[6] ^ x[5] ^ x[3] ^ x[1] ^ x[0];
    y[5] = x[7] ^ x[6] ^ x[5] ^ x[3] ^ x[2] ^ x[0];
    y[4] = x[6] ^ x[1];
    y[3] = x[6] ^ x[5] ^ x[4] ^ x[3] ^ x[2] ^ x[1];
    y[2] = x[7] ^ x[5] ^ x[4] ^ x[1];
    y[1] = x[5] ^ x[1];
    y[0] = x[2];
    return y;
  endfunction

  // Combined inverse-isomorphic + forward-affine map (A * X2A) for encryption.
  function automatic logic [7:0] map_x2s(input logic [7:0] x);
    logic [7:0] y;
    y[7] = x[5] ^ x[3];
    y[6] = x[7] ^ x[3];
    y[5] = x[6] ^ x[0];
    y[4] = x[7] ^ x[5] ^ x[3];
    y[3] = x[7] ^ x[6] ^ x[5] ^ x[4] ^ x[3];
    y[2] = x[6] ^ x[5] ^ x[3] ^ x[2] ^ x[0];
    y[1] = x[5] ^ x[4] ^ x[1];
    y[0] = x[6] ^ x[4] ^ x[1];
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

  // Multiplicative inverse in GF(2^4) normal basis.
  function automatic logic [3:0] gf2p4_inv(input logic [3:0] g);
    logic [1:0] g_hi, g_lo;
    logic [1:0] a, b, c_inv;
    g_hi  = g[3:2];
    g_lo  = g[1:0];
    a     = gf2p2_sq_scale(g_hi ^ g_lo);
    b     = gf2p2_mul(g_hi, g_lo);
    // In GF(2^2) normal basis, multiplicative inverse is simply a bit swap.
    c_inv = {a[0] ^ b[0], a[1] ^ b[1]};
    return {gf2p2_mul(g_lo, c_inv), gf2p2_mul(g_hi, c_inv)};
  endfunction

  logic [3:0] g_hi, g_lo;
  logic [3:0] d_inv;
  logic [7:0] y_inv;

  always_comb begin
    g_hi  = u_i[7:4];
    g_lo  = u_i[3:0];
    d_inv = gf2p4_inv(d_i);
    y_inv = {gf2p4_mul(g_lo, d_inv), gf2p4_mul(g_hi, d_inv)};

    if (inv_i) begin
      out_byte = map_x2a(y_inv);
    end else begin
      out_byte = map_x2s(y_inv) ^ 8'h63;
    end
  end

endmodule
/* verilator lint_on DECLFILENAME */

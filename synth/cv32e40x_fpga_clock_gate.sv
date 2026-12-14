// FPGA synthesis bypass for cv32e40x_clock_gate (WFI sleep clock gating unused).
module cv32e40x_clock_gate #(
    parameter int LIB = 0
) (
    input  logic clk_i,
    input  logic en_i,
    input  logic scan_cg_en_i,
    output logic clk_o
);
    assign clk_o = clk_i;
endmodule

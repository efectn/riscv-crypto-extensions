module uart_baud_gen #(
    parameter int unsigned CLK_FREQ_HZ = 27_000_000,
    parameter int unsigned BAUD_RATE   = 115_200,
    parameter int unsigned ACC_WIDTH   = 20
) (
    input  logic clk_i,
    input  logic rst_ni,
    output logic tick_16x_o // tick_16x_o is asserted for one clk_i cycle every 1/(16*BAUD_RATE) seconds, so it is simply one of the 16x oversampling ticks for one bit
);
    localparam longint unsigned NUM = (64'd16 * longint'(BAUD_RATE)) << ACC_WIDTH;
    localparam longint unsigned INC_FULL = (NUM + (longint'(CLK_FREQ_HZ) / 64'd2)) / longint'(CLK_FREQ_HZ);
    localparam logic [ACC_WIDTH:0] INC = INC_FULL[ACC_WIDTH:0];

    logic [ACC_WIDTH-1:0] acc_q;
    logic [ACC_WIDTH:0]   acc_next;

    assign acc_next   = {1'b0, acc_q} + INC;
    assign tick_16x_o = acc_next[ACC_WIDTH];

    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) begin
            acc_q <= '0;
        end else begin
            acc_q <= acc_next[ACC_WIDTH-1:0];
        end
    end
endmodule

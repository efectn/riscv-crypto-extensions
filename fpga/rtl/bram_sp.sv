// Synchronous 1-cycle-read single-port Block RAM with 4-bit byte enables.
// Organized as 4 byte lanes for clean BSRAM inference (default 16 KiB = 4096 x 32).
module bram_sp #(
    parameter int unsigned WORDS      = 4096,
    parameter int unsigned ADDR_WIDTH = $clog2(WORDS)
) (
    input  logic                  clk_i,
    input  logic                  en_i,
    input  logic                  we_i,
    input  logic [3:0]            be_i,
    input  logic [ADDR_WIDTH-1:0] addr_i,
    input  logic [31:0]           wdata_i,
    output logic [31:0]           rdata_o
);
    logic [7:0] mem_b0 [0:WORDS-1];
    logic [7:0] mem_b1 [0:WORDS-1];
    logic [7:0] mem_b2 [0:WORDS-1];
    logic [7:0] mem_b3 [0:WORDS-1];

    always_ff @(posedge clk_i) begin
        if (en_i) begin
            if (we_i) begin
                if (be_i[0]) mem_b0[addr_i] <= wdata_i[7:0];
                if (be_i[1]) mem_b1[addr_i] <= wdata_i[15:8];
                if (be_i[2]) mem_b2[addr_i] <= wdata_i[23:16];
                if (be_i[3]) mem_b3[addr_i] <= wdata_i[31:24];
            end
            rdata_o <= {mem_b3[addr_i], mem_b2[addr_i], mem_b1[addr_i], mem_b0[addr_i]};
        end
    end
endmodule

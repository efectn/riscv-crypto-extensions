// IEEE 802.3 CRC-32 module, compatible with zlib.crc32
module crc32 (
    input  logic        clk_i,
    input  logic        rst_ni,
    input  logic        clear_i,
    input  logic        valid_i,
    input  logic [7:0]  data_i,
    output logic [31:0] crc_o
);
    localparam logic [31:0] CRC_INIT = 32'hFFFF_FFFF;
    localparam logic [31:0] CRC_POLY = 32'hEDB8_8320;

    logic [31:0] crc_q, crc_d;

    always_comb begin
        crc_d = crc_q;
        if (clear_i) begin
            crc_d = CRC_INIT;
        end else if (valid_i) begin
            crc_d = crc_q ^ {24'd0, data_i};
            for (int bit_index = 0; bit_index < 8; bit_index++) begin
                if (crc_d[0]) begin
                    crc_d = (crc_d >> 1) ^ CRC_POLY;
                end else begin
                    crc_d = crc_d >> 1;
                end
            end
        end
    end

    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) crc_q <= CRC_INIT;
        else         crc_q <= crc_d;
    end

    assign crc_o = ~crc_q;
endmodule

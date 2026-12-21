module crypto_decoder import rv32_crypto_pkg::*; #(
  parameter int unsigned OP_WIDTH = 4,
  parameter int unsigned AUX_WIDTH = 5,
  parameter int unsigned UNIT_NUM = 7
) (
    input  logic [31:0]              instr_i,
    output logic [4:0]               rs1_o,
    output logic [4:0]               rs2_o,
    output logic [4:0]               rd_o,
    output logic [AUX_WIDTH-1:0]     aux_o,
    output logic [OP_WIDTH-1:0]      op_o,
    output logic [UNIT_NUM-1:0]      unit_sel_o,
    output logic                     is_illegal_o,
    output logic                     is_rori_o
);

    logic [6:0] opcode;
    logic [2:0] funct3;
    logic [6:0] funct7;
    logic [1:0] bs;
    logic       is_crypto_op;
    logic       is_rtype;

    assign {funct7, rs2_o, rs1_o, funct3, rd_o, opcode} = instr_i;
    assign bs           = funct7[6:5];
    assign is_crypto_op = !opcode[6] && (opcode[4:0] == 5'b10011);
    assign is_rtype     = opcode[5];

    always_comb begin
        unit_sel_o   = '0;
        op_o         = '0;
        aux_o        = '0;
        is_rori_o    = 1'b0;
        is_illegal_o = 1'b1;

        if (is_crypto_op) begin
            is_illegal_o = 1'b0;
            
            casez ({is_rtype, funct3, funct7, rs2_o})
                // AES (Zknd / Zkne)
                16'b1_000_??10101_?????: begin
                    unit_sel_o[AES_CRYPTO] = 1'b1;
                    op_o = AES32DSI;
                    aux_o      = {3'b000, bs};
                end
                16'b1_000_??10111_?????: begin
                    unit_sel_o[AES_CRYPTO] = 1'b1;
                    op_o = AES32DSMI;
                    aux_o      = {3'b000, bs};
                end
                16'b1_000_??10001_?????: begin
                    unit_sel_o[AES_CRYPTO] = 1'b1;
                    op_o = AES32ESI;
                    aux_o      = {3'b000, bs};
                end
                16'b1_000_??10011_?????: begin
                    unit_sel_o[AES_CRYPTO] = 1'b1;
                    op_o = AES32ESMI;
                    aux_o      = {3'b000, bs};
                end

                // SM4 (Zksed)
                16'b1_000_??11010_?????: begin
                    unit_sel_o[SHANGMI_CRYPTO] = 1'b1;
                    op_o = SM4KS;
                    aux_o      = {3'b000, bs};
                end
                16'b1_000_??11000_?????: begin
                    unit_sel_o[SHANGMI_CRYPTO] = 1'b1;
                    op_o = SM4ED;
                    aux_o      = {3'b000, bs};
                end

                // SHA-512 (Zknh)
                16'b1_000_0101110_?????: begin
                    unit_sel_o[NIST_HASH] = 1'b1;
                    op_o = SHA512_SIGMA0H;
                end
                16'b1_000_0101010_?????: begin
                    unit_sel_o[NIST_HASH] = 1'b1;
                    op_o = SHA512_SIGMA0L;
                end
                16'b1_000_0101111_?????: begin
                    unit_sel_o[NIST_HASH] = 1'b1;
                    op_o = SHA512_SIGMA1H;
                end
                16'b1_000_0101011_?????: begin
                    unit_sel_o[NIST_HASH] = 1'b1;
                    op_o = SHA512_SIGMA1L;
                end
                16'b1_000_0101000_?????: begin
                    unit_sel_o[NIST_HASH] = 1'b1;
                    op_o = SHA512_SUM0;
                end
                16'b1_000_0101001_?????: begin
                    unit_sel_o[NIST_HASH] = 1'b1;
                    op_o = SHA512_SUM1;
                end

                // SHA-256 (Zknh) & SM3 (Zksh)
                16'b0_001_0001000_00010: begin
                    unit_sel_o[NIST_HASH] = 1'b1;
                    op_o = SHA256_SIGMA0;
                end
                16'b0_001_0001000_00011: begin
                    unit_sel_o[NIST_HASH] = 1'b1;
                    op_o = SHA256_SIGMA1;
                end
                16'b0_001_0001000_00000: begin
                    unit_sel_o[NIST_HASH] = 1'b1;
                    op_o = SHA256_SUM0;
                end
                16'b0_001_0001000_00001: begin
                    unit_sel_o[NIST_HASH] = 1'b1;
                    op_o = SHA256_SUM1;
                end
                16'b0_001_0001000_01000: begin
                    unit_sel_o[SHANGMI_HASH] = 1'b1;
                    op_o = SM3P0;
                end
                16'b0_001_0001000_01001: begin
                    unit_sel_o[SHANGMI_HASH] = 1'b1;
                    op_o = SM3P1;
                end

                // XPERM (Zbkx)
                16'b1_010_0010100_?????: begin
                    unit_sel_o[XPERM] = 1'b1;
                    op_o = XPERM4;
                end
                16'b1_100_0010100_?????: begin
                    unit_sel_o[XPERM] = 1'b1;
                    op_o = XPERM8;
                end

                // CLMUL (Zbkc)
                16'b1_001_0000101_?????: begin
                    unit_sel_o[CLMUL] = 1'b1;
                    op_o = 4'd0;
                end
                16'b1_011_0000101_?????: begin
                    unit_sel_o[CLMUL] = 1'b1;
                    op_o = 4'd1;
                end

                // BITMAP R-type (Zbkb)
                16'b1_001_0110000_?????: begin
                    unit_sel_o[BITMAP] = 1'b1;
                    op_o = ROL;
                end
                16'b1_101_0110000_?????: begin
                    unit_sel_o[BITMAP] = 1'b1;
                    op_o = ROR;
                end
                16'b1_111_0100000_?????: begin
                    unit_sel_o[BITMAP] = 1'b1;
                    op_o = ANDN;
                end
                16'b1_110_0100000_?????: begin
                    unit_sel_o[BITMAP] = 1'b1;
                    op_o = ORN;
                end
                16'b1_100_0100000_?????: begin
                    unit_sel_o[BITMAP] = 1'b1;
                    op_o = XNOR;
                end
                16'b1_100_0000100_?????: begin
                    unit_sel_o[BITMAP] = 1'b1;
                    op_o = PACK;
                end
                16'b1_111_0000100_?????: begin
                    unit_sel_o[BITMAP] = 1'b1;
                    op_o = PACKH;
                end

                // BITMAP I-type (Zbkb)
                16'b0_101_0110100_00111: begin
                    unit_sel_o[BITMAP] = 1'b1;
                    op_o = BREV8;
                end
                16'b0_101_0110100_11000: begin
                    unit_sel_o[BITMAP] = 1'b1;
                    op_o = REV8;
                end
                16'b0_001_0000100_01111: begin
                    unit_sel_o[BITMAP] = 1'b1;
                    op_o = ZIP;
                end
                16'b0_101_0000100_01111: begin
                    unit_sel_o[BITMAP] = 1'b1;
                    op_o = UNZIP;
                end
                16'b0_101_0110000_?????: begin
                    unit_sel_o[BITMAP] = 1'b1;
                    op_o = RORI;
                    is_rori_o  = 1'b1;
                end

                default: begin
                    is_illegal_o = 1'b1; // set is_illegal_o to 1 for any unrecognized crypto instruction
                end
            endcase
        end
    end
endmodule

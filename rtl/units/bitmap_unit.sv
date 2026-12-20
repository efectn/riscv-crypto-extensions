module bitmap_unit #(
  parameter int unsigned OP_WIDTH = 4,
  parameter int unsigned AUX_WIDTH = 5
) (
  input  logic                 clk_i,
  input  logic                 rst_ni,
  input  logic                 flush_i, // flush_i clears in-flight state and pending output

  input  logic                 valid_i, // valid_i indicates that the request is valid and the unit should sample the inputs
  output logic                 ready_o, // ready_o indicates that the unit can accept new request
  input  logic [OP_WIDTH-1:0]  op_i, // op_is is used to differentiate the operations in the unit
  input  logic [31:0]          rs1_i, // rs1_i is the first source operand
  input  logic [31:0]          rs2_i, // rs2_i is the second source operand or the immediate
  input  logic [AUX_WIDTH-1:0] aux_i, // aux_i is the auxiliary input, which can be used to pass shamt, enable bits etc.
  output logic                 valid_o, // valid_o indicates that the unit has a valid result to be consumed
  input  logic                 ready_i, // ready_i indicates that the consumer is ready to accept the result
  output logic [31:0]          result_o // result_o is the output of the unit, which is the result of the operation
);

  import rv32_crypto_pkg::*;

  logic [31:0] result_d;

  logic [4:0]  shamt;
  logic [4:0]  rot_shamt;
  logic [31:0] rot_out;

  assign shamt = rs2_i[4:0];
  // Share one right-rotator across ROL, ROR, and RORI using rol(x, k) == ror(x, -k mod 32).
  assign rot_shamt = (op_i == ROL) ? (5'd0 - shamt) : shamt;
  assign rot_out   = 32'({rs1_i, rs1_i} >> rot_shamt);

  // The ready_o signal is only asserted high when valid_o is low, which means we have no valid result or the pipeline is ready to consume the result, which makes ready_i high
  assign ready_o = !valid_o || ready_i;

  always_comb begin
    result_d = 32'd0;

    case (op_i[3:0])
      ROL, ROR, RORI: begin
        result_d = rot_out;
      end
      ANDN: begin
        result_d = rs1_i & ~rs2_i;
      end
      ORN: begin
        result_d = rs1_i | ~rs2_i;
      end
      XNOR: begin
        result_d = ~(rs1_i ^ rs2_i);
      end
      PACK: begin
        result_d = {rs2_i[15:0], rs1_i[15:0]};
      end
      PACKH: begin
        result_d = {16'd0, rs2_i[7:0], rs1_i[7:0]};
      end
      BREV8: begin
        for (int i = 0; i < 4; i++ ) begin
          for (int j = 0; j < 8; j++) begin
            result_d[i*8+j] = rs1_i[i*8 + (7-j)]; 
          end
        end
      end
      REV8: begin
        result_d = {rs1_i[7:0], rs1_i[15:8], rs1_i[23:16], rs1_i[31:24]};
      end
      ZIP: begin
        for (int i = 0; i < 16; i++) begin
          result_d[2*i +: 2] = {rs1_i[i+16], rs1_i[i]};
        end
      end
      UNZIP: begin
        for (int i = 0; i < 16; i++) begin
          result_d[i] = rs1_i[i*2];
          result_d[i+16] = rs1_i[2*i+1];
        end
      end
      default: result_d = 32'd0;
    endcase
  end

  always_ff @(posedge clk_i or negedge rst_ni) begin
    if (!rst_ni) begin
      valid_o  <= 1'b0;
      result_o <= '0;
    end else if (flush_i) begin
      valid_o  <= 1'b0;
    end else if (ready_o) begin
      // Retiring an old result and accepting a new request share this edge.
      valid_o <= valid_i;
      if (valid_i) begin
        result_o <= result_d;
      end
    end
  end
endmodule

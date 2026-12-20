// Synchronous 512x32 BRAM AES T-box (AES_IMPL=bram_tbox; note BRAM CPA/DPA side-channel risk):
// 1. Loads 512x32 forward+inverse T-box from aes_tbox.hex via $readmemh.
// 2. On posedge clk_i when en_i=1, outputs rom[{inv_i, in_byte}] (infers 1x BSRAM / RAMB18E1).

`ifndef AES_IMPL_LUT_CASE
`ifndef AES_IMPL_LUT_TBOX
`ifndef AES_IMPL_CANRIGHT

`ifndef AES_TBOX_HEX
`define AES_TBOX_HEX "rtl/units/misc/aes_tbox.hex"
`endif

module aes_tbox_bram (
  input  logic        clk_i,
  input  logic        en_i,
  input  logic [7:0]  in_byte,
  input  logic        inv_i,
  output logic [31:0] out_word
);

  (* rom_style = "block" *) logic [31:0] rom [0:511];

  initial begin
    $readmemh(`AES_TBOX_HEX, rom);
  end

  logic [8:0] rom_addr;
  assign rom_addr = {inv_i, in_byte};

  // No async reset on out_word so synthesis maps this directly to a synchronous BRAM.
  always_ff @(posedge clk_i) begin
    if (en_i) begin
      out_word <= rom[rom_addr];
    end
  end

endmodule

`endif
`endif
`endif

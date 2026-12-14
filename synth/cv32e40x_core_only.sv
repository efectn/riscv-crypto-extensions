// Standalone CV32E40X baseline wrapper for FPGA synthesis (same config as cv32e40x_top only X_EXT=0).
module cv32e40x_core_only import cv32e40x_pkg::*; (
    input  logic        clk_i,
    input  logic        rst_ni,

    // Data memory ports
    output logic        data_req_o,
    input  logic        data_gnt_i,
    output logic [31:0] data_addr_o,
    output logic [3:0]  data_be_o,
    output logic [31:0] data_wdata_o,
    output logic        data_we_o,
    input  logic        data_rvalid_i,
    input  logic [31:0] data_rdata_i,
    input  logic        data_err_i,

    // Instruction memory ports
    output logic        instr_req_o,
    input  logic        instr_gnt_i,
    output logic [31:0] instr_addr_o,
    input  logic        instr_rvalid_i,
    input  logic [31:0] instr_rdata_i,
    input  logic        instr_err_i
);
    cv32e40x_if_xif #(
        .X_NUM_RS    (2),
        .X_ID_WIDTH  (4),
        .X_MEM_WIDTH (32),
        .X_RFR_WIDTH (32),
        .X_RFW_WIDTH (32)
    ) xif();

    cv32e40x_core #(
        .A_EXT            (A_NONE),
        .B_EXT            (B_NONE),
        .M_EXT            (M),
        .X_EXT            (0),
        .DEBUG            (0),
        .DBG_NUM_TRIGGERS (0),
        .NUM_MHPMCOUNTERS (1),
        .PMA_NUM_REGIONS  (0),
        .CLIC             (0)
    ) u_core (
        .clk_i                    (clk_i),
        .rst_ni                   (rst_ni),
        .scan_cg_en_i             (1'b0),

        .boot_addr_i              (32'h0000_0100),
        .mtvec_addr_i             (32'h0000_0000),
        .dm_halt_addr_i           (32'd0),
        .dm_exception_addr_i      (32'd0),
        .mhartid_i                (32'd0),
        .mimpid_patch_i           (4'd0),

        .instr_req_o              (instr_req_o),
        .instr_gnt_i              (instr_gnt_i),
        .instr_addr_o             (instr_addr_o),
        .instr_memtype_o          (),
        .instr_prot_o             (),
        .instr_dbg_o              (),
        .instr_rvalid_i           (instr_rvalid_i),
        .instr_rdata_i            (instr_rdata_i),
        .instr_err_i              (instr_err_i),

        .data_req_o               (data_req_o),
        .data_gnt_i               (data_gnt_i),
        .data_addr_o              (data_addr_o),
        .data_atop_o              (),
        .data_be_o                (data_be_o),
        .data_memtype_o           (),
        .data_prot_o              (),
        .data_dbg_o               (),
        .data_wdata_o             (data_wdata_o),
        .data_we_o                (data_we_o),
        .data_rvalid_i            (data_rvalid_i),
        .data_rdata_i             (data_rdata_i),
        .data_err_i               (data_err_i),
        .data_exokay_i            (1'b0),

        .mcycle_o                 (),
        .time_i                   (64'd0),

        .xif_compressed_if        (xif.cpu_compressed),
        .xif_issue_if             (xif.cpu_issue),
        .xif_commit_if            (xif.cpu_commit),
        .xif_mem_if               (xif.cpu_mem),
        .xif_mem_result_if        (xif.cpu_mem_result),
        .xif_result_if            (xif.cpu_result),

        .irq_i                    (32'b0),
        .clic_irq_i               (1'b0),
        .clic_irq_id_i            (5'b0),
        .clic_irq_level_i         (8'b0),
        .clic_irq_priv_i          (2'b0),
        .clic_irq_shv_i           (1'b0),

        .fencei_flush_req_o       (),
        .fencei_flush_ack_i       (1'b1),

        .debug_req_i              (1'b0),
        .debug_havereset_o        (),
        .debug_running_o          (),
        .debug_halted_o           (),
        .debug_pc_valid_o         (),
        .debug_pc_o               (),

        .fetch_enable_i           (1'b1),
        .core_sleep_o             (),
        .wu_wfe_i                 (1'b0)
    );

    assign xif.compressed_ready = 1'b0;
    assign xif.compressed_resp  = '0;
    assign xif.issue_ready      = 1'b0;
    assign xif.issue_resp       = '0;
    assign xif.mem_valid        = 1'b0;
    assign xif.mem_req          = '0;
    assign xif.result_valid     = 1'b0;
    assign xif.result           = '0;
endmodule

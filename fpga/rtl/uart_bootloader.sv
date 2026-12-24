// Hardware UART Bootloader FSM + CPU Run/Exit lifecycle controller.
//
// Request frame:
//   [0xAA] [0x55] [CMD:1B] [FLAGS:1B] [ADDR:4B LE] [LEN:4B LE] [WRITE PAYLOAD:LEN B] [CRC32:4B LE]
//   CRC32 covers CMD..PAYLOAD.
//
// Response frame:
//   [0x55] [0xAA] [STATUS:1B] [LEN:2B LE] [DATA:LEN B] [CRC32:4B LE]
//   CRC32 covers STATUS..DATA.
module uart_bootloader #(
    parameter int unsigned CLK_FREQ_HZ = 27_000_000,
    parameter int unsigned IMEM_WORDS  = 4096,
    parameter int unsigned DMEM_WORDS  = 4096,
    parameter int unsigned IMEM_AW     = $clog2(IMEM_WORDS),
    parameter int unsigned DMEM_AW     = $clog2(DMEM_WORDS),
    parameter int unsigned RX_TIMEOUT_CYCLES = (CLK_FREQ_HZ + 3) / 4
) (
    input  logic               clk_i,
    input  logic               rst_ni,

    // UART interface (bootloader side)
    input  logic               rx_valid_i,
    input  logic [7:0]         rx_data_i,
    output logic               rx_ready_o,
    output logic               rx_clear_o,

    output logic               tx_valid_o,
    output logic [7:0]         tx_data_o,
    input  logic               tx_ready_i,
    input  logic               uart_tx_busy_i,

    // Bootloader BRAM access ports (active when !cpu_run_o)
    output logic               imem_en_o,
    output logic               imem_we_o,
    output logic [3:0]         imem_be_o,
    output logic [IMEM_AW-1:0] imem_addr_o,
    output logic [31:0]        imem_wdata_o,
    input  logic [31:0]        imem_rdata_i,

    output logic               dmem_en_o,
    output logic               dmem_we_o,
    output logic [3:0]         dmem_be_o,
    output logic [DMEM_AW-1:0] dmem_addr_o,
    output logic [31:0]        dmem_wdata_o,
    input  logic [31:0]        dmem_rdata_i,

    // CPU lifecycle control & SYS_EXIT notification
    output logic               cpu_run_o,
    output logic               uart_to_cpu_o,
    input  logic               cpu_exit_pulse_i,
    input  logic [7:0]         cpu_exit_code_i,

    // Bootloader status LEDs (active-high)
    output logic [5:0]         boot_leds_o
);
    localparam int unsigned IMEM_BYTES = IMEM_WORDS * 4;
    localparam int unsigned DMEM_BYTES = DMEM_WORDS * 4;
    localparam int unsigned MEM_AW     = (IMEM_AW >= DMEM_AW) ? IMEM_AW : DMEM_AW;

    localparam logic [7:0] REQ_SYNC0 = 8'hAA;
    localparam logic [7:0] REQ_SYNC1 = 8'h55;
    localparam logic [7:0] RSP_SYNC0 = 8'h55;
    localparam logic [7:0] RSP_SYNC1 = 8'hAA;

    localparam logic [7:0] CMD_PING   = 8'h01;
    localparam logic [7:0] CMD_STATUS = 8'h02;
    localparam logic [7:0] CMD_ERASE  = 8'h03;
    localparam logic [7:0] CMD_WRITE  = 8'h04;
    localparam logic [7:0] CMD_VERIFY = 8'h06;
    localparam logic [7:0] CMD_RUN    = 8'h07;
    localparam logic [7:0] CMD_FINALIZE = 8'h08;

    localparam logic [7:0] STATUS_OK       = 8'h00;
    localparam logic [7:0] STATUS_CRC_ERR  = 8'h01;
    localparam logic [7:0] STATUS_BAD_CMD  = 8'h02;
    localparam logic [7:0] STATUS_BAD_ADDR = 8'h03;
    localparam logic [7:0] STATUS_NO_PROG  = 8'h04;
    localparam logic [7:0] STATUS_BAD_LEN  = 8'h05;

    localparam logic [3:0] REQ_HEADER_LAST = 4'd9;
    localparam logic [3:0] RSP_HEADER_LAST = 4'd4;
    localparam logic [3:0] RSP_STATUS_BYTE = 4'd2;
    localparam logic [3:0] CRC_LAST        = 4'd3;

    localparam int unsigned ERASE_IMEM_BIT = 0;
    localparam int unsigned ERASE_DMEM_BIT = 1;
    localparam int unsigned RX_TIMEOUT_W  = (RX_TIMEOUT_CYCLES > 1) ? $clog2(RX_TIMEOUT_CYCLES) : 1;

    typedef enum logic [4:0] {
        ST_SYNC0,
        ST_SYNC1,
        ST_RX_REQUEST_HEADER,
        ST_RX_PAYLOAD,
        ST_RX_CRC,
        ST_EXEC_CHECK,
        ST_ERASE_LOOP,
        ST_VERIFY_ISSUE,
        ST_VERIFY_FEED,
        ST_RSP_PREP,
        ST_RSP_HEADER,
        ST_RSP_DATA_BUF,
        ST_RSP_CRC,
        ST_RUN_DRAIN,
        ST_RUNNING,
        ST_EXIT_DRAIN,
        ST_EXIT_TX,
        ST_EXIT_TX_WAIT
    } state_e;

    state_e state_q, state_d;

    // Each direction reuses its byte index across phases. Payloads count down in rem_q.
    logic [3:0]              rx_cnt_q, rx_cnt_d;
    logic [3:0]              tx_cnt_q, tx_cnt_d;
    logic [RX_TIMEOUT_W-1:0] rx_idle_cycles_q, rx_idle_cycles_d;

    // Parsed request and BRAM operation.
    logic [7:0]  cmd_q, cmd_d;
    logic [7:0]  flags_q, flags_d;
    logic [31:0] addr_q, addr_d;
    logic [31:0] len_q, len_d;
    logic [31:0] rx_crc_q, rx_crc_d;
    logic        addr_ok_q, addr_ok_d;
    logic [31:0] cur_addr_q, cur_addr_d;
    logic [31:0] rem_q, rem_d;
    logic [1:0]  erase_mask_q, erase_mask_d;
    logic [31:0] erase_word_q, erase_word_d;

    // Response contents and program status.
    logic [7:0]   rsp_status_q, rsp_status_d;
    logic [15:0]  rsp_len_q, rsp_len_d;
    logic [127:0] rsp_data_q, rsp_data_d;
    logic         enter_run_after_rsp_q, enter_run_after_rsp_d;
    logic         imem_valid_q, imem_valid_d;
    logic         dmem_valid_q, dmem_valid_d;
    logic         image_finalized_q, image_finalized_d;
    logic         exit_valid_q, exit_valid_d;
    logic [7:0]   last_exit_code_q, last_exit_code_d;
    logic         last_err_q, last_err_d;

    // Flag fields have different meanings depending on the command.
    logic target_is_dmem, finalize_requires_dmem;
    logic erase_imem_requested, erase_dmem_requested;
    logic erase_imem_pending, erase_dmem_pending;

    assign target_is_dmem          = flags_q[0]; // WRITE, VERIFY
    assign finalize_requires_dmem = flags_q[0]; // FINALIZE
    assign erase_imem_requested    = flags_q[ERASE_IMEM_BIT];
    assign erase_dmem_requested    = flags_q[ERASE_DMEM_BIT];
    assign erase_imem_pending      = erase_mask_q[ERASE_IMEM_BIT];
    assign erase_dmem_pending      = erase_mask_q[ERASE_DMEM_BIT];

    // Single CRC engine for request validation, VERIFY, and responses.
    logic        crc_clear, crc_valid;
    logic [7:0]  crc_data;
    logic [31:0] crc_o;

    crc32 u_crc (
        .clk_i   (clk_i),
        .rst_ni  (rst_ni),
        .clear_i (crc_clear),
        .valid_i (crc_valid),
        .data_i  (crc_data),
        .crc_o   (crc_o)
    );

    logic [31:0] header_len, target_mem_bytes;
    logic [31:0] cur_mem_word;
    logic [7:0]  cur_mem_byte;

    assign header_len       = {rx_data_i, len_q[23:0]};
    assign target_mem_bytes = target_is_dmem ? DMEM_BYTES[31:0] : IMEM_BYTES[31:0];
    assign cur_mem_word     = target_is_dmem ? dmem_rdata_i : imem_rdata_i;
    assign cur_mem_byte     = cur_mem_word[cur_addr_q[1:0] * 8 +: 8];

    logic              mem_en, mem_we, mem_sel_dmem;
    logic [3:0]        mem_be;
    logic [MEM_AW-1:0] mem_addr;
    logic [31:0]       mem_wdata;
    logic              waiting_for_rx, boot_busy;

    assign boot_leds_o   = {exit_valid_q, last_err_q, boot_busy, dmem_valid_q, imem_valid_q, !cpu_run_o};

    assign imem_en_o    = mem_en && !mem_sel_dmem;
    assign imem_we_o    = mem_we;
    assign imem_be_o    = mem_be;
    assign imem_addr_o  = mem_addr[IMEM_AW-1:0];
    assign imem_wdata_o = mem_wdata;

    assign dmem_en_o    = mem_en && mem_sel_dmem;
    assign dmem_we_o    = mem_we;
    assign dmem_be_o    = mem_be;
    assign dmem_addr_o  = mem_addr[DMEM_AW-1:0];
    assign dmem_wdata_o = mem_wdata;

    always_comb begin
        state_d               = state_q;
        rx_cnt_d              = rx_cnt_q;
        tx_cnt_d              = tx_cnt_q;
        rx_idle_cycles_d      = '0;
        cmd_d                 = cmd_q;
        flags_d               = flags_q;
        addr_d                = addr_q;
        len_d                 = len_q;
        rx_crc_d              = rx_crc_q;
        addr_ok_d             = addr_ok_q;
        cur_addr_d            = cur_addr_q;
        rem_d                 = rem_q;
        erase_mask_d          = erase_mask_q;
        erase_word_d          = erase_word_q;
        rsp_status_d          = rsp_status_q;
        rsp_len_d             = rsp_len_q;
        rsp_data_d            = rsp_data_q;
        enter_run_after_rsp_d = enter_run_after_rsp_q;
        imem_valid_d          = imem_valid_q;
        dmem_valid_d          = dmem_valid_q;
        image_finalized_d     = image_finalized_q;
        exit_valid_d          = exit_valid_q;
        last_exit_code_d      = last_exit_code_q;
        last_err_d            = last_err_q;

        rx_ready_o     = 1'b0; // set 1 when we have valid input and pop it next cycle
        rx_clear_o     = 1'b0;
        tx_valid_o     = 1'b0;
        tx_data_o      = 8'd0;
        crc_clear      = 1'b0;
        crc_valid      = 1'b0;
        crc_data       = 8'd0;
        mem_en         = 1'b0;
        mem_we         = 1'b0;
        mem_be         = 4'b0000;
        mem_addr       = '0;
        mem_wdata      = 32'd0;
        mem_sel_dmem   = target_is_dmem;
        waiting_for_rx = 1'b0; // set 1 when we are waiting for a new byte from the UART
        cpu_run_o      = 1'b0;
        uart_to_cpu_o  = 1'b0;
        boot_busy      = 1'b1; // default to busy unless we explicitly clear it

        unique case (state_q)
            // Acquire the request preamble. A repeated AA can start a new preamble.
            ST_SYNC0: begin
                boot_busy  = 1'b0;
                rx_ready_o = rx_valid_i;
                if (rx_valid_i && (rx_data_i == REQ_SYNC0)) state_d = ST_SYNC1; 
                // if we get 0xAA then we can move to next state, otherwise we stay in this state
            end

            ST_SYNC1: begin
                boot_busy      = 1'b0;
                rx_ready_o     = rx_valid_i;
                waiting_for_rx = 1'b1;
                if (rx_valid_i) begin
                    // if we get 0x55 then we can move to next state, otherwise we go back to ST_SYNC0
                    if (rx_data_i == REQ_SYNC1) begin
                        rx_cnt_d  = '0;
                        crc_clear = 1'b1;
                        state_d   = ST_RX_REQUEST_HEADER;
                    end else if (rx_data_i != REQ_SYNC0) begin
                        state_d = ST_SYNC0;
                    end
                end
            end

            // Parse CMD, FLAGS, ADDR, LEN and feed those same bytes to CRC32.
            ST_RX_REQUEST_HEADER: begin
                rx_ready_o     = rx_valid_i;
                waiting_for_rx = 1'b1;
                if (rx_valid_i) begin
                    crc_valid = 1'b1;
                    crc_data  = rx_data_i; // feed crc with header bytes
                    rx_cnt_d  = rx_cnt_q + 4'd1;

                    // parse request header bytes into cmd, flags, addr, len
                    unique case (rx_cnt_q)
                        4'd0: cmd_d         = rx_data_i;
                        4'd1: flags_d       = rx_data_i;
                        4'd2: addr_d[7:0]   = rx_data_i;
                        4'd3: addr_d[15:8]  = rx_data_i;
                        4'd4: addr_d[23:16] = rx_data_i;
                        4'd5: addr_d[31:24] = rx_data_i;
                        4'd6: len_d[7:0]    = rx_data_i;
                        4'd7: len_d[15:8]   = rx_data_i;
                        4'd8: len_d[23:16]  = rx_data_i;
                        REQ_HEADER_LAST: begin
                            len_d      = header_len;
                            // check if the address and length are within the target memory range
                            addr_ok_d  = (addr_q <= target_mem_bytes) &&
                                         (header_len <= (target_mem_bytes - addr_q));
                            cur_addr_d = addr_q;
                            rem_d      = header_len; // set rem to the length of the payload
                            rx_cnt_d   = '0;
                            // if the cmd is write skip to ST_RX_PAYLOAD, otherwise go to ST_RX_CRC
                            state_d    = ((cmd_q == CMD_WRITE) && (header_len != 32'd0))
                                         ? ST_RX_PAYLOAD : ST_RX_CRC;
                        end
                        default: begin
                        end
                    endcase
                end
            end

            // Consume the declared length even for an out-of-range WRITE.
            ST_RX_PAYLOAD: begin
                rx_ready_o     = rx_valid_i;
                waiting_for_rx = 1'b1;
                if (rx_valid_i) begin
                    crc_valid = 1'b1;
                    crc_data  = rx_data_i; // keep feeding crc with payload bytes

                    // if the address is ok and the command is write, then write the data to the memory
                    if (addr_ok_q && (cmd_q == CMD_WRITE)) begin
                        mem_en    = 1'b1;
                        mem_we    = 1'b1;
                        mem_be    = 4'b0001 << cur_addr_q[1:0];
                        mem_addr  = cur_addr_q[MEM_AW+1:2];
                        mem_wdata = {4{rx_data_i}};

                        image_finalized_d = 1'b0; // writing to memory invalidates the image
                        if (target_is_dmem) dmem_valid_d = 1'b0;
                        else                imem_valid_d = 1'b0;
                    end
                    cur_addr_d = cur_addr_q + 32'd1;
                    rem_d      = rem_q - 32'd1; // decrement the remaining bytes to receive
                    if (rem_q == 32'd1) begin // we are at lasy byte, so next state is crc rx
                        rx_cnt_d = '0;
                        state_d  = ST_RX_CRC;
                    end
                end
            end

            ST_RX_CRC: begin
                rx_ready_o     = rx_valid_i;
                waiting_for_rx = 1'b1;
                if (rx_valid_i) begin
                    rx_crc_d[rx_cnt_q[1:0] * 8 +: 8] = rx_data_i; // store the received 4 crc bytes
                    if (rx_cnt_q == CRC_LAST) begin
                        rx_cnt_d = '0;
                        state_d  = ST_EXEC_CHECK;
                    end else begin
                        rx_cnt_d = rx_cnt_q + 4'd1;
                    end
                end
            end

            // Most commands return immediately. ERASE and nonempty VERIFY start BRAM operations.
            ST_EXEC_CHECK: begin
                state_d               = ST_RSP_PREP;
                rsp_status_d          = STATUS_OK;
                rsp_len_d             = 16'd0;
                enter_run_after_rsp_d = 1'b0;
                if (cmd_q == CMD_VERIFY) crc_clear = 1'b1; // cmd_verify looks for the CRC of the memory range, so we need to clear the CRC engine before we start feeding it with memory bytes

                if (rx_crc_q != crc_o) begin // check if the received crc matches the computed crc
                    rsp_status_d = STATUS_CRC_ERR;
                end else begin
                    unique case (cmd_q)
                        CMD_PING: begin
                            rsp_len_d  = 16'd16;
                            rsp_data_d = {CLK_FREQ_HZ[31:0], DMEM_BYTES[31:0], IMEM_BYTES[31:0],
                                          32'h5243_5652}; // "RVCR", little-endian
                        end

                        CMD_STATUS: begin
                            rsp_len_d        = 16'd4;
                            rsp_data_d[31:0] = {16'd0, last_exit_code_q, 4'd0, image_finalized_q,
                                                exit_valid_q, dmem_valid_q, imem_valid_q};
                        end

                        CMD_ERASE: begin
                            erase_mask_d = {erase_dmem_requested, erase_imem_requested}; // get flag masks
                            erase_word_d = 32'd0;
                            if (erase_imem_requested) imem_valid_d = 1'b0; // if we are erasing imem, then set imem_valid to 0
                            if (erase_dmem_requested) dmem_valid_d = 1'b0; // if we are erasing dmem, then set dmem_valid to 0
                            if (erase_imem_requested || erase_dmem_requested) begin
                                image_finalized_d = 1'b0;
                                state_d           = ST_ERASE_LOOP;
                            end
                        end

                        CMD_WRITE: begin
                            // len is used to check size of the payload ands verificatiob
                            if (len_q == 32'd0) begin
                                rsp_status_d = STATUS_BAD_LEN; // if the length is 0, then we return bad length error
                            end else if (!addr_ok_q) begin
                                rsp_status_d = STATUS_BAD_ADDR; // if the address is not ok, then we return bad address error
                            end else begin
                                if (target_is_dmem) dmem_valid_d = 1'b1; // if we are writing to dmem, then set dmem_valid to 1
                                else                imem_valid_d = 1'b1; // if we are writing to imem, then set imem_valid to 1
                            end
                        end

                        CMD_VERIFY: begin
                            if (!addr_ok_q) begin
                                rsp_status_d = STATUS_BAD_ADDR;
                            end else if (len_q == 32'd0) begin
                                rsp_len_d        = 16'd4;
                                rsp_data_d[31:0] = 32'd0; // CRC32 of the empty range
                            end else begin
                                rsp_status_d = rsp_status_q;
                                cur_addr_d   = addr_q;
                                rem_d        = len_q; // Unlike CMD_WRITE, len is used to store the number of bytes need to be read from memory for verification, so we set rem to len
                                state_d      = ST_VERIFY_ISSUE;
                            end
                        end

                        CMD_FINALIZE: begin
                            // if the image is valid, then we can finalize it, otherwise we return no program error
                            if (imem_valid_q && (!finalize_requires_dmem || dmem_valid_q))
                                image_finalized_d = 1'b1;
                            else
                                rsp_status_d = STATUS_NO_PROG;
                        end

                        CMD_RUN: begin
                            if (image_finalized_q) enter_run_after_rsp_d = 1'b1; // if the image is finalized, then we can run the CPU after sending the response
                            else                   rsp_status_d = STATUS_NO_PROG;
                        end

                        default: rsp_status_d = STATUS_BAD_CMD;
                    endcase
                end
                last_err_d = (rsp_status_d != STATUS_OK) && (state_d != ST_VERIFY_ISSUE);
            end

            // Clear one word per cycle, visiting IMEM before DMEM when both were selected.
            ST_ERASE_LOOP: begin
                mem_en       = erase_imem_pending || erase_dmem_pending;
                mem_we       = 1'b1;
                mem_be       = 4'b1111;
                mem_addr     = erase_word_q[MEM_AW-1:0];
                mem_sel_dmem = !erase_imem_pending;

                if (erase_imem_pending) begin
                    if (erase_word_q == IMEM_WORDS - 1) begin // last word of imem, so clear the imem bit and move to next state if dmem is not pending
                        erase_mask_d[ERASE_IMEM_BIT] = 1'b0;
                        erase_word_d = 32'd0;
                        if (!erase_dmem_pending) state_d = ST_RSP_PREP; // if dmem is not pending, then we can move to the response state
                    end else begin
                        erase_word_d = erase_word_q + 32'd1;
                    end
                end else if (erase_dmem_pending) begin
                    if (erase_word_q == DMEM_WORDS - 1) begin // last word
                        erase_mask_d[ERASE_DMEM_BIT] = 1'b0;
                        erase_word_d = 32'd0;
                        state_d      = ST_RSP_PREP; // if we are done with dmem, then we can move to the response state
                    end else begin
                        erase_word_d = erase_word_q + 32'd1;
                    end
                end else begin
                    state_d = ST_RSP_PREP;
                end
            end

            // The synchronous BRAM returns the requested word on the following cycle.
            ST_VERIFY_ISSUE: begin
                mem_en   = 1'b1;
                mem_addr = cur_addr_q[MEM_AW+1:2]; // get requested word address
                state_d  = ST_VERIFY_FEED;
            end

            ST_VERIFY_FEED: begin
                crc_valid  = 1'b1;
                crc_data   = cur_mem_byte; // feed the CRC with the current byte of the requested word
                cur_addr_d = cur_addr_q + 32'd1; // for the next ST_VERIFY_ISSUE cycle, we will request the next byte of the requested range
                rem_d      = rem_q - 32'd1; 
                if (rem_q == 32'd1) begin // during the last byte of the requested range, we can prepare the response with the computed CRC32
                    rsp_status_d = STATUS_OK;
                    rsp_len_d    = 16'd4;
                    state_d      = ST_RSP_PREP;
                end else begin
                    state_d = ST_VERIFY_ISSUE; // go back to ST_VERIFY_ISSUE to request the next word from memory
                end
            end

            ST_RSP_PREP: begin
                // Capture the VERIFY result on the same edge that resets the CRC engine for TX.
                if ((cmd_q == CMD_VERIFY) && (rsp_status_q == STATUS_OK) && (len_q != 32'd0))
                    rsp_data_d[31:0] = crc_o; // store the computed CRC32 of the requested range in the response data
                crc_clear = 1'b1; // reset the CRC engine for TX
                tx_cnt_d  = '0;
                state_d   = ST_RSP_HEADER;
            end

            ST_RSP_HEADER: begin
                tx_valid_o = 1'b1;
                unique case (tx_cnt_q)
                    4'd0:            tx_data_o = RSP_SYNC0;
                    4'd1:            tx_data_o = RSP_SYNC1;
                    RSP_STATUS_BYTE: tx_data_o = rsp_status_q;
                    4'd3:            tx_data_o = rsp_len_q[7:0];
                    default:         tx_data_o = rsp_len_q[15:8];
                endcase

                if (tx_ready_i) begin
                    if (tx_cnt_q >= RSP_STATUS_BYTE) begin // if we are sending the status or length bytes, then feed those bytes to the CRC engine
                        crc_valid = 1'b1;
                        crc_data  = tx_data_o;
                    end
                    if (tx_cnt_q == RSP_HEADER_LAST) begin
                        tx_cnt_d = '0;
                        state_d  = (rsp_len_q == 16'd0) ? ST_RSP_CRC : ST_RSP_DATA_BUF; // if the response length is 0, then we can move to the CRC state, otherwise we need to send the response data and crc them too
                    end else begin
                        tx_cnt_d = tx_cnt_q + 4'd1; // if tx is ready increment the tx counter to send the next byte
                    end
                end
            end

            ST_RSP_DATA_BUF: begin
                tx_valid_o = 1'b1;
                tx_data_o  = rsp_data_q[tx_cnt_q * 8 +: 8]; // send the response data bytes and feed them to the CRC engine
                if (tx_ready_i) begin
                    crc_valid = 1'b1;
                    crc_data  = tx_data_o;
                    if ({12'd0, tx_cnt_q} == (rsp_len_q - 16'd1)) begin
                        tx_cnt_d = '0;
                        state_d  = ST_RSP_CRC;
                    end else begin
                        tx_cnt_d = tx_cnt_q + 4'd1;
                    end
                end
            end

            ST_RSP_CRC: begin
                tx_valid_o = 1'b1;
                tx_data_o  = crc_o[tx_cnt_q[1:0] * 8 +: 8]; // send crc bytes in little-endian order
                if (tx_ready_i) begin
                    if (tx_cnt_q == CRC_LAST) state_d = enter_run_after_rsp_q ? ST_RUN_DRAIN : ST_SYNC0; // if we are done sending the crc bytes, then we can move to the next state, only enter ST_RUN_DRAIN if we are going to run the CPU after the response, otherwise go back to ST_SYNC0
                    else                     tx_cnt_d = tx_cnt_q + 4'd1; // if tx is ready increment the tx counter to send the next byte
                end
            end

            ST_RUN_DRAIN: begin
                if (!uart_tx_busy_i) state_d = ST_RUNNING; // if we keep sending or receiving bytes, we will stay in this state until the UART is idle
            end

            ST_RUNNING: begin
                cpu_run_o     = 1'b1; // let the CPU run and wait for it to exit, we will stay in this state until the CPU exits
                uart_to_cpu_o = 1'b1;
                boot_busy     = 1'b0;
                if (cpu_exit_pulse_i) begin // cpu_exit_pulse_i comes from soc_bus_interconnect and triggered when the exit return codes occurs
                    last_exit_code_d = cpu_exit_code_i;
                    exit_valid_d     = 1'b1;
                    state_d          = ST_EXIT_DRAIN;
                end
            end

            ST_EXIT_DRAIN: begin // reset cpu and make cpu_run 0
                uart_to_cpu_o = 1'b1; // there might be some bytes in the UART TX FIFO, so we need to wait for them to be sent before sending the exit code to the host
                boot_busy     = 1'b0; // we are waiting for the last bytes to be sent before sending the exit code to the host
                if (!uart_tx_busy_i) state_d = ST_EXIT_TX; // wait for last uart bytes to be sent before sending the exit code to the host
            end

            ST_EXIT_TX: begin
                tx_valid_o = 1'b1; // send the last exit code to the host
                tx_data_o  = last_exit_code_q;
                if (tx_ready_i) state_d = ST_EXIT_TX_WAIT;
            end

            ST_EXIT_TX_WAIT: begin
                if (!uart_tx_busy_i) begin // wait until all tx bytes are sent before going back to ST_SYNC0
                    rx_clear_o = 1'b1;
                    state_d    = ST_SYNC0;
                end
            end

            default: state_d = ST_SYNC0;
        endcase

        // The idle timer restarts with each received byte during a partial request.
        if (waiting_for_rx && !rx_valid_i) begin
            if (rx_idle_cycles_q == RX_TIMEOUT_W'(RX_TIMEOUT_CYCLES - 1)) begin
                state_d    = ST_SYNC0;
                rx_cnt_d   = '0;
                crc_clear  = 1'b1;
                last_err_d = 1'b1; // indicate that a timeout error has occurred
            end else begin
                rx_idle_cycles_d = rx_idle_cycles_q + 1'b1;
            end
        end
    end

    always_ff @(posedge clk_i or negedge rst_ni) begin
        if (!rst_ni) begin
            state_q               <= ST_SYNC0;
            rx_cnt_q              <= '0;
            tx_cnt_q              <= '0;
            rx_idle_cycles_q      <= '0;
            cmd_q                 <= 8'd0;
            flags_q               <= 8'd0;
            addr_q                <= 32'd0;
            len_q                 <= 32'd0;
            rx_crc_q              <= 32'd0;
            addr_ok_q             <= 1'b0;
            cur_addr_q            <= 32'd0;
            rem_q                 <= 32'd0;
            erase_mask_q          <= 2'b00;
            erase_word_q          <= 32'd0;
            rsp_status_q          <= STATUS_OK;
            rsp_len_q             <= 16'd0;
            rsp_data_q            <= '0;
            enter_run_after_rsp_q <= 1'b0;
            imem_valid_q          <= 1'b0;
            dmem_valid_q          <= 1'b0;
            image_finalized_q     <= 1'b0;
            exit_valid_q          <= 1'b0;
            last_exit_code_q      <= 8'd0;
            last_err_q            <= 1'b0;
        end else begin
            state_q               <= state_d;
            rx_cnt_q              <= rx_cnt_d;
            tx_cnt_q              <= tx_cnt_d;
            rx_idle_cycles_q      <= rx_idle_cycles_d;
            cmd_q                 <= cmd_d;
            flags_q               <= flags_d;
            addr_q                <= addr_d;
            len_q                 <= len_d;
            rx_crc_q              <= rx_crc_d;
            addr_ok_q             <= addr_ok_d;
            cur_addr_q            <= cur_addr_d;
            rem_q                 <= rem_d;
            erase_mask_q          <= erase_mask_d;
            erase_word_q          <= erase_word_d;
            rsp_status_q          <= rsp_status_d;
            rsp_len_q             <= rsp_len_d;
            rsp_data_q            <= rsp_data_d;
            enter_run_after_rsp_q <= enter_run_after_rsp_d;
            imem_valid_q          <= imem_valid_d;
            dmem_valid_q          <= dmem_valid_d;
            image_finalized_q     <= image_finalized_d;
            exit_valid_q          <= exit_valid_d;
            last_exit_code_q      <= last_exit_code_d;
            last_err_q            <= last_err_d;
        end
    end
endmodule

import cocotb

from cocotb.clock import Clock
from cocotb.triggers import Timer, RisingEdge, FallingEdge, ClockCycles


async def reset_values(dut):
    dut.rst_ni.value = 0
    dut.issue_valid_i.value = 0
    dut.issue_id_i.value = 0
    dut.issue_instr_i.value = 0
    dut.issue_rs1_i.value = 0
    dut.issue_rs2_i.value = 0
    dut.commit_valid_i.value = 0
    dut.commit_id_i.value = 0
    dut.commit_kill_i.value = 0
    dut.result_ready_i.value = 0

    await ClockCycles(dut.clk_i, 3)
    await FallingEdge(dut.clk_i)
    dut.rst_ni.value = 1
    await Timer(1, unit="ns")


@cocotb.test()
async def test_coprocessor_xperm_delayed_commit(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # Issue XPERM4 without commit
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 5
    dut.issue_instr_i.value = 0x2820A533  # xperm4 x10, x1, x2
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x87654321
    await Timer(1, unit="ns")

    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1
    assert dut.issue_writeback_o.value == 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    # Same unit (XPERM) is busy
    assert dut.issue_ready_o.value == 0
    assert dut.result_valid_o.value == 0

    # Wrong commit ID must not commit or kill the instruction
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 6
    dut.commit_kill_i.value = 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0

    # Another instruction on the SAME unit (XPERM) must stall while XPERM is busy
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.commit_valid_i.value = 0
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 6
    dut.issue_instr_i.value = 0x2820A5B3  # xperm4 x11, x1, x2
    dut.issue_rs1_i.value = 0xFFFFFFFF
    dut.issue_rs2_i.value = 0xFFFFFFFF
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 0
    assert dut.issue_accept_o.value == 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0

    # Commit the original XPERM4 instruction
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 5
    dut.commit_kill_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_we_o.value == 1
    assert dut.result_id_o.value == 5
    assert dut.result_rd_o.value == 10
    assert dut.result_data_o.value == 0x01234567

    # Consume the result
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.commit_valid_i.value = 0
    dut.result_ready_i.value = 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.result_valid_o.value == 0


@cocotb.test()
async def test_coprocessor_xperm_same_cycle(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # Issue and commit XPERM4 in the same cycle
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 3
    dut.issue_instr_i.value = 0x2820A633  # xperm4 x12, x1, x2
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x87654321
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 3
    dut.commit_kill_i.value = 0
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")

    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1
    assert dut.issue_writeback_o.value == 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 0  # same instruction still presented on issue_instr_i
    assert dut.result_valid_o.value == 0

    # XPERM4 completes on the second cycle
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.result_valid_o.value == 1
    assert dut.result_we_o.value == 1
    assert dut.result_id_o.value == 3
    assert dut.result_rd_o.value == 12
    assert dut.result_data_o.value == 0x01234567

    # Result handshake happens at the next rising edge
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.result_valid_o.value == 0


@cocotb.test()
async def test_coprocessor_clmul_same_cycle(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # Issue and commit CLMUL in the same cycle
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 4
    dut.issue_instr_i.value = 0x0A209733  # clmul x14, x1, x2
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x87654321
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 4
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 0
    assert dut.result_valid_o.value == 0

    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.result_valid_o.value == 1
    assert dut.result_we_o.value == 1
    assert dut.result_id_o.value == 4
    assert dut.result_rd_o.value == 14
    assert dut.result_data_o.value == 0x2B421178

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.result_valid_o.value == 0


@cocotb.test()
async def test_coprocessor_issue_commit_kill_same_cycle(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 7
    dut.issue_instr_i.value = 0x2820A7B3  # xperm4 x15, x1, x2
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x87654321
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 7
    dut.commit_kill_i.value = 1
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1
    assert dut.issue_writeback_o.value == 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.result_valid_o.value == 0

    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    dut.commit_kill_i.value = 0
    for _ in range(3):
        await RisingEdge(dut.clk_i)
        await Timer(1, unit="ns")
        assert dut.issue_ready_o.value == 1
        assert dut.result_valid_o.value == 0


@cocotb.test()
async def test_coprocessor_delayed_commit_kill(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 8
    dut.issue_instr_i.value = 0x0A209833  # clmul x16, x1, x2
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x87654321
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 0
    assert dut.result_valid_o.value == 0

    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 8
    dut.commit_kill_i.value = 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.result_valid_o.value == 0

    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.commit_valid_i.value = 0
    dut.commit_kill_i.value = 0
    for _ in range(4):
        await RisingEdge(dut.clk_i)
        await Timer(1, unit="ns")
        assert dut.issue_ready_o.value == 1
        assert dut.result_valid_o.value == 0


@cocotb.test()
async def test_coprocessor_same_unit_busy_and_backpressure(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # Start CLMUL with result backpressure enabled
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 9
    dut.issue_instr_i.value = 0x0A2098B3  # clmul x17, x1, x2
    dut.issue_rs1_i.value = 0x13579BDF
    dut.issue_rs2_i.value = 0x2468ACE0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 9
    dut.result_ready_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 0
    assert dut.result_valid_o.value == 0

    # Try another CLMUL while CLMUL is still running (same-unit structural hazard)
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 10
    dut.issue_instr_i.value = 0x0A209933  # clmul x18, x1, x2
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x87654321
    dut.commit_valid_i.value = 0
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 0
    assert dut.issue_accept_o.value == 0
    assert dut.issue_writeback_o.value == 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 0
    assert dut.result_valid_o.value == 1
    assert dut.result_we_o.value == 1
    assert dut.result_id_o.value == 9
    assert dut.result_rd_o.value == 17
    assert dut.result_data_o.value == 0x062587A0

    # Hold the result for multiple cycles
    for _ in range(3):
        await RisingEdge(dut.clk_i)
        await Timer(1, unit="ns")
        assert dut.issue_ready_o.value == 0
        assert dut.issue_accept_o.value == 0
        assert dut.result_valid_o.value == 1
        assert dut.result_id_o.value == 9
        assert dut.result_rd_o.value == 17
        assert dut.result_data_o.value == 0x062587A0

    # Consume CLMUL #1 and accept uncommitted CLMUL #2 on the same edge
    await FallingEdge(dut.clk_i)
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1
    assert dut.result_id_o.value == 9
    assert dut.result_rd_o.value == 17
    assert dut.result_data_o.value == 0x062587A0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 0
    assert dut.result_valid_o.value == 0

    # Commit CLMUL #2 using operands latched at issue
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.issue_rs1_i.value = 0
    dut.issue_rs2_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 10
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 10
    assert dut.result_rd_o.value == 18
    assert dut.result_data_o.value == 0x2B421178

    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.commit_valid_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.result_valid_o.value == 0


@cocotb.test()
async def test_coprocessor_multi_unit_concurrent_pipeline(dut):
    """Issue 3 distinct units on 3 consecutive cycles and verify in-order retirement."""
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    # T0: Issue CLMUL (ID 1, rd 20)
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 1
    dut.issue_instr_i.value = 0x0A209A33  # clmul x20, x1, x2
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x87654321
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 1
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1
    await RisingEdge(dut.clk_i)

    # T1: Immediately issue XPERM4 (ID 2, rd 21) while CLMUL is still in STAGE1
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 2
    dut.issue_instr_i.value = 0x2820AAB3  # xperm4 x21, x1, x2
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x87654321
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 2
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # T2: CLMUL (ID 1) result is ready; simultaneously issue RORI (BITMAP, ID 3, rd 22)
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 1
    assert dut.result_rd_o.value == 20
    assert dut.result_data_o.value == 0x2B421178

    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 3
    dut.issue_instr_i.value = 0x6050DB13  # rori x22, x1, 5
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x0000000F
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 3
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # T3: XPERM4 (ID 2) retires on the very next cycle! (1 result/cycle throughput)
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 2
    assert dut.result_rd_o.value == 21
    assert dut.result_data_o.value == 0x01234567

    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # T4: RORI (ID 3) retires on the very next cycle!
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 3
    assert dut.result_rd_o.value == 22
    assert dut.result_data_o.value == 0xC091A2B3

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0


@cocotb.test()
async def test_coprocessor_multi_unit_selective_kill(dut):
    """Kill a speculative second unit while the first committed unit completes intact."""
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    # T0: Issue committed CLMUL (ID 1, rd 10)
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 1
    dut.issue_instr_i.value = 0x0A209533  # clmul x10, x1, x2
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x87654321
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 1
    dut.result_ready_i.value = 0  # hold backpressure so both are in flight
    await RisingEdge(dut.clk_i)

    # T1: Issue speculative XPERM4 (ID 2, rd 11)
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 2
    dut.issue_instr_i.value = 0x2820A5B3  # xperm4 x11, x1, x2
    dut.issue_rs1_i.value = 0x89ABCDEF
    dut.issue_rs2_i.value = 0x01234567
    dut.commit_valid_i.value = 0
    await RisingEdge(dut.clk_i)

    # T2: Kill XPERM4 (ID 2) while CLMUL (ID 1) is ready and retiring
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 2
    dut.commit_kill_i.value = 1
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 1
    assert dut.result_rd_o.value == 10
    assert dut.result_data_o.value == 0x2B421178
    await RisingEdge(dut.clk_i)

    # T3..T5: Killed XPERM4 must never produce a result
    await FallingEdge(dut.clk_i)
    dut.commit_valid_i.value = 0
    dut.commit_kill_i.value = 0
    for _ in range(3):
        await RisingEdge(dut.clk_i)
        await Timer(1, unit="ns")
        assert dut.result_valid_o.value == 0


@cocotb.test()
async def test_coprocessor_two_sequential_same_unit(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # First XPERM4 instruction
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 11
    dut.issue_instr_i.value = 0x2820AB33  # xperm4 x22, x1, x2
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x87654321
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 11
    dut.result_ready_i.value = 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0

    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 11
    assert dut.result_rd_o.value == 22
    assert dut.result_data_o.value == 0x01234567

    # Retire the first XPERM4 while dispatching the second to the same unit
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 12
    dut.issue_instr_i.value = 0x2820ABB3  # xperm4 x23, x1, x2
    dut.issue_rs1_i.value = 0x89ABCDEF
    dut.issue_rs2_i.value = 0x01234567
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 12
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 11
    assert dut.result_rd_o.value == 22
    assert dut.result_data_o.value == 0x01234567
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 0
    assert dut.result_valid_o.value == 0

    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 12
    assert dut.result_rd_o.value == 23
    assert dut.result_data_o.value == 0xFEDCBA98

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.result_valid_o.value == 0


@cocotb.test()
async def test_coprocessor_rori_immediate(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 13
    dut.issue_instr_i.value = 0x6050DC13  # rori x24, x1, 5
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x0000000F
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 13
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")
    assert dut.issue_accept_o.value == 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0

    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_we_o.value == 1
    assert dut.result_id_o.value == 13
    assert dut.result_rd_o.value == 24
    assert dut.result_data_o.value == 0xC091A2B3

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.result_valid_o.value == 0


@cocotb.test()
async def test_coprocessor_illegal_instruction(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)
    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 14
    dut.issue_instr_i.value = 0xFFFFFFFF
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x87654321
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 14
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 0
    assert dut.issue_writeback_o.value == 0

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.result_valid_o.value == 0

    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    for _ in range(2):
        await RisingEdge(dut.clk_i)
        await Timer(1, unit="ns")
        assert dut.issue_ready_o.value == 1
        assert dut.result_valid_o.value == 0


@cocotb.test()
async def test_coprocessor_speculative_clmul_and_kill_recovery(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    # 1. Speculative 2-cycle CLMUL: commit arrives during STAGE1 -> zero extra latency
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 1
    dut.issue_instr_i.value = 0x0A209733  # clmul x14, x1, x2
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x87654321
    dut.result_ready_i.value = 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 0
    assert dut.result_valid_o.value == 0

    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 1
    dut.commit_kill_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 1
    assert dut.result_rd_o.value == 14
    assert dut.result_data_o.value == 0x2B421178
    assert dut.issue_ready_o.value == 1

    # Retire CLMUL and speculatively issue XPERM4 (different unit!) on the same edge
    await FallingEdge(dut.clk_i)
    dut.commit_valid_i.value = 0
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 2
    dut.issue_instr_i.value = 0x2820A533  # xperm4 x10, x1, x2
    dut.issue_rs1_i.value = 0x12345678
    dut.issue_rs2_i.value = 0x87654321
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0
    assert dut.issue_ready_o.value == 0

    # 2. Kill completed speculative XPERM4 -> flushed cleanly
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 2
    dut.commit_kill_i.value = 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0
    assert dut.issue_ready_o.value == 1

    # 3. Immediate new instruction executes cleanly after flush
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 3
    dut.issue_instr_i.value = 0x2820A633  # xperm4 x12, x1, x2
    dut.issue_rs1_i.value = 0x89ABCDEF
    dut.issue_rs2_i.value = 0x01234567
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 3
    dut.commit_kill_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0

    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 3
    assert dut.result_rd_o.value == 12
    assert dut.result_data_o.value == 0xFEDCBA98

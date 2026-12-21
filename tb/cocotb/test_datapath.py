import cocotb

from cocotb.clock import Clock
from cocotb.triggers import (
    Timer,
    RisingEdge,
    FallingEdge,
    ClockCycles,
)

UNIT_BITMAP = 1 << 0
UNIT_CLMUL  = 1 << 1
UNIT_XPERM  = 1 << 2
UNIT_AES    = 1 << 3
UNIT_SM4    = 1 << 4
UNIT_NIST   = 1 << 5
UNIT_SM3    = 1 << 6


async def reset_values(dut):
    dut.rst_ni.value = 0
    dut.op_i.value = 0
    dut.rs1_i.value = 0
    dut.rs2_i.value = 0
    dut.aux_i.value = 0
    dut.unit_sel_i.value = 0
    dut.dispatch_i.value = 0
    dut.retire_unit_sel_i.value = 0
    dut.consumer_ready_i.value = 0
    dut.unit_flush_i.value = 0

    await ClockCycles(dut.clk_i, 3)
    await FallingEdge(dut.clk_i)

    dut.rst_ni.value = 1
    await Timer(1, unit="ns")


@cocotb.test()
async def datapath_test_single_cycle_unit(dut):
    Clock(dut.clk_i, 10, unit="ns").start()
    await reset_values(dut)

    await FallingEdge(dut.clk_i)
    dut.rs1_i.value = 0x12345678
    dut.rs2_i.value = 0x87654321
    dut.op_i.value = 0
    dut.aux_i.value = 0
    dut.unit_sel_i.value = UNIT_XPERM
    dut.retire_unit_sel_i.value = UNIT_XPERM
    dut.dispatch_i.value = 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0

    await FallingEdge(dut.clk_i)
    dut.dispatch_i.value = 0

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_o.value == 0x01234567

    await FallingEdge(dut.clk_i)
    dut.consumer_ready_i.value = 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0
    assert dut.result_o.value == 0


@cocotb.test()
async def datapath_test_two_cycle_unit(dut):
    Clock(dut.clk_i, 10, unit="ns").start()
    await reset_values(dut)

    await FallingEdge(dut.clk_i)
    dut.rs1_i.value = 0x12345678
    dut.rs2_i.value = 0x87654321
    dut.op_i.value = 0
    dut.aux_i.value = 0
    dut.unit_sel_i.value = UNIT_CLMUL
    dut.retire_unit_sel_i.value = UNIT_CLMUL
    dut.dispatch_i.value = 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0
    assert dut.result_o.value == 0

    await FallingEdge(dut.clk_i)
    dut.dispatch_i.value = 0

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_o.value == 0x2B421178

    await FallingEdge(dut.clk_i)
    dut.consumer_ready_i.value = 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0
    assert dut.result_o.value == 0


@cocotb.test()
async def datapath_test_concurrent_multi_units(dut):
    Clock(dut.clk_i, 10, unit="ns").start()
    await reset_values(dut)

    # T0: Dispatch CLMUL
    await FallingEdge(dut.clk_i)
    dut.rs1_i.value = 0x12345678
    dut.rs2_i.value = 0x87654321
    dut.op_i.value = 0
    dut.unit_sel_i.value = UNIT_CLMUL
    dut.retire_unit_sel_i.value = UNIT_CLMUL
    dut.dispatch_i.value = 1
    await RisingEdge(dut.clk_i)

    # T1: Dispatch XPERM while CLMUL is in STAGE1
    await FallingEdge(dut.clk_i)
    dut.rs1_i.value = 0x12345678
    dut.rs2_i.value = 0x87654321
    dut.op_i.value = 0
    dut.unit_sel_i.value = UNIT_XPERM
    dut.dispatch_i.value = 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # CLMUL finishes at T2 while XPERM moves from reg_*_q into xperm_unit
    assert dut.result_valid_o.value == 1
    assert dut.result_o.value == 0x2B421178

    # T2: Retire CLMUL and simultaneously dispatch BITMAP (REV8, op=9) into reg_*_q
    await FallingEdge(dut.clk_i)
    dut.consumer_ready_i.value = 1
    dut.rs1_i.value = 0x11223344
    dut.rs2_i.value = 0
    dut.op_i.value = 9  # REV8
    dut.unit_sel_i.value = UNIT_BITMAP
    dut.dispatch_i.value = 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # T3: XPERM is ready now; point retire_unit_sel_i to XPERM
    await FallingEdge(dut.clk_i)
    dut.dispatch_i.value = 0
    dut.retire_unit_sel_i.value = UNIT_XPERM
    dut.consumer_ready_i.value = 1
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_o.value == 0x01234567

    await RisingEdge(dut.clk_i)
    await FallingEdge(dut.clk_i)
    dut.retire_unit_sel_i.value = UNIT_BITMAP
    dut.consumer_ready_i.value = 1
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_o.value == 0x44332211

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0


@cocotb.test()
async def datapath_test_selective_per_unit_flush(dut):
    Clock(dut.clk_i, 10, unit="ns").start()
    await reset_values(dut)

    # T0: Dispatch CLMUL
    await FallingEdge(dut.clk_i)
    dut.rs1_i.value = 0x12345678
    dut.rs2_i.value = 0x87654321
    dut.op_i.value = 0
    dut.unit_sel_i.value = UNIT_CLMUL
    dut.retire_unit_sel_i.value = UNIT_CLMUL
    dut.dispatch_i.value = 1
    await RisingEdge(dut.clk_i)

    # T1: Dispatch XPERM while CLMUL is in STAGE1
    await FallingEdge(dut.clk_i)
    dut.rs1_i.value = 0x12345678
    dut.rs2_i.value = 0x87654321
    dut.op_i.value = 0
    dut.unit_sel_i.value = UNIT_XPERM
    dut.dispatch_i.value = 1
    await RisingEdge(dut.clk_i)

    # T2: Flush ONLY XPERM while CLMUL completes and holds its valid result
    await FallingEdge(dut.clk_i)
    dut.dispatch_i.value = 0
    dut.unit_flush_i.value = UNIT_XPERM
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert dut.unit_valids.value == UNIT_CLMUL
    assert dut.result_valid_o.value == 1
    assert dut.result_o.value == 0x2B421178

    # Retire CLMUL
    await FallingEdge(dut.clk_i)
    dut.unit_flush_i.value = 0
    dut.consumer_ready_i.value = 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.unit_valids.value == 0
    assert dut.result_valid_o.value == 0


@cocotb.test()
async def datapath_test_reset_while_busy(dut):
    Clock(dut.clk_i, 10, unit="ns").start()
    await reset_values(dut)

    await FallingEdge(dut.clk_i)
    dut.rs1_i.value = 0x12345678
    dut.rs2_i.value = 0x87654321
    dut.op_i.value = 0
    dut.unit_sel_i.value = UNIT_CLMUL
    dut.retire_unit_sel_i.value = UNIT_CLMUL
    dut.dispatch_i.value = 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0

    # Reset during STAGE1, before the second computation edge; no flush.
    await FallingEdge(dut.clk_i)
    dut.dispatch_i.value = 0
    dut.rst_ni.value = 0
    await Timer(1, unit="ns")
    assert dut.unit_valids.value == 0
    await RisingEdge(dut.clk_i)
    await FallingEdge(dut.clk_i)
    dut.rst_ni.value = 1

    # No pre-reset result may reappear
    for _ in range(3):
        await RisingEdge(dut.clk_i)
        await Timer(1, unit="ns")
        assert dut.unit_valids.value == 0
        assert dut.result_valid_o.value == 0

    # Reuse CLMUL with different operands to detect stale state.
    await FallingEdge(dut.clk_i)
    dut.rs1_i.value = 0x80000001
    dut.rs2_i.value = 3
    dut.dispatch_i.value = 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0
    await FallingEdge(dut.clk_i)
    dut.dispatch_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_o.value == 0x80000003

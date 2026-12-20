import cocotb

from cocotb.clock import Clock
from cocotb.triggers import (
    Timer,
    RisingEdge,
    FallingEdge,
    ClockCycles,
)

async def reset_values(dut):
    dut.rst_ni.value = 0
    dut.op_i.value = 0
    dut.rs1_i.value = 0
    dut.rs2_i.value = 0
    dut.aux_i.value = 0
    dut.x_id_i.value = 0
    dut.unit_sel_i.value = 0
    dut.dispatch_i.value = 0
    dut.consumer_ready_i.value = 0
    dut.flush_i.value = 0

    await ClockCycles(dut.clk_i, 3)
    await FallingEdge(dut.clk_i)

    dut.rst_ni.value = 1
    await Timer(1, unit="ns")

@cocotb.test()
async def datapath_test_id_and_unit_sel_loading(dut):
    Clock(dut.clk_i, 10, unit="ns").start()
    await reset_values(dut)

    await FallingEdge(dut.clk_i)
    dut.x_id_i.value = 0x1
    dut.unit_sel_i.value = 0x4
    dut.dispatch_i.value = 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.x_id_q.value == 0x1
    assert dut.unit_sel_q.value == 0x4

    await FallingEdge(dut.clk_i)
    dut.dispatch_i.value = 0
    dut.x_id_i.value = 0x0
    dut.unit_sel_i.value = 0x0

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.x_id_q.value == 0x1
    assert dut.unit_sel_q.value == 0x4

@cocotb.test()
async def datapath_test_single_cycle_unit(dut):
    Clock(dut.clk_i, 10, unit="ns").start()
    await reset_values(dut)

    await FallingEdge(dut.clk_i)
    dut.rs1_i.value = 0x12345678
    dut.rs2_i.value = 0x87654321
    dut.op_i.value = 0
    dut.aux_i.value = 0
    dut.x_id_i.value = 0x1
    dut.unit_sel_i.value = 0x4 # xperm unit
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
    assert dut.x_id_o.value == 0x1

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
    dut.x_id_i.value = 0x1
    dut.unit_sel_i.value = 0x2 # clmul unit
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
    assert dut.x_id_o.value == 0x1

    await FallingEdge(dut.clk_i)
    dut.consumer_ready_i.value = 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0
    assert dut.result_o.value == 0

@cocotb.test()
async def datapath_test_sequential_instructions(dut):
    Clock(dut.clk_i, 10, unit="ns").start()
    await reset_values(dut)

    # Start CLMUL
    await FallingEdge(dut.clk_i)
    dut.rs1_i.value = 0x12345678
    dut.rs2_i.value = 0x87654321
    dut.op_i.value = 0
    dut.x_id_i.value = 0x1
    dut.unit_sel_i.value = 0x2
    dut.dispatch_i.value = 1

    await RisingEdge(dut.clk_i)
    await FallingEdge(dut.clk_i)
    dut.dispatch_i.value = 0

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_o.value == 0x2B421178
    assert dut.x_id_o.value == 0x1

    # Retire CLMUL while starting XPERM on the same edge
    await FallingEdge(dut.clk_i)
    dut.consumer_ready_i.value = 1
    dut.rs1_i.value = 0x12345678
    dut.rs2_i.value = 0x87654321
    dut.op_i.value = 0
    dut.x_id_i.value = 0x2
    dut.unit_sel_i.value = 0x4
    dut.dispatch_i.value = 1
    await Timer(1, unit="ns")

    assert dut.result_valid_o.value == 1
    assert dut.result_o.value == 0x2B421178
    assert dut.x_id_o.value == 0x1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.unit_valids.value == 0x0
    assert dut.result_valid_o.value == 0

    await FallingEdge(dut.clk_i)
    dut.dispatch_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.unit_valids.value == 0x4
    assert dut.result_valid_o.value == 1
    assert dut.result_o.value == 0x01234567
    assert dut.x_id_o.value == 0x2

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0
    assert dut.result_o.value == 0

@cocotb.test()
async def datapath_test_reset_while_busy(dut):
    Clock(dut.clk_i, 10, unit="ns").start()
    await reset_values(dut)

    await FallingEdge(dut.clk_i)
    dut.rs1_i.value = 0x12345678
    dut.rs2_i.value = 0x87654321
    dut.op_i.value = 0
    dut.x_id_i.value = 5
    dut.unit_sel_i.value = 0x2  # CLMUL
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
    assert dut.x_id_o.value == 0
    assert dut.unit_sel_q.value == 0
    await RisingEdge(dut.clk_i)
    await FallingEdge(dut.clk_i)
    dut.rst_ni.value = 1

    # No pre-reset result may reappear, including inside an unselected unit.
    for _ in range(3):
        await RisingEdge(dut.clk_i)
        await Timer(1, unit="ns")
        assert dut.unit_valids.value == 0
        assert dut.result_valid_o.value == 0

    # Reuse CLMUL with different operands and ID to detect stale state.
    await FallingEdge(dut.clk_i)
    dut.rs1_i.value = 0x80000001
    dut.rs2_i.value = 3
    dut.x_id_i.value = 6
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
    assert dut.x_id_o.value == 6

@cocotb.test()
async def datapath_test_flush_and_reset(dut):
    Clock(dut.clk_i, 10, unit="ns").start()
    await reset_values(dut)

    # Start CLMUL and flush it in STAGE1
    await FallingEdge(dut.clk_i)
    dut.rs1_i.value = 0x12345678
    dut.rs2_i.value = 0x87654321
    dut.op_i.value = 0
    dut.x_id_i.value = 0x5
    dut.unit_sel_i.value = 0x2
    dut.dispatch_i.value = 1

    await RisingEdge(dut.clk_i)
    await FallingEdge(dut.clk_i)
    dut.dispatch_i.value = 0
    dut.flush_i.value = 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0

    await FallingEdge(dut.clk_i)
    dut.flush_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0

    # Reset clears pending state and allows subsequent operation
    await FallingEdge(dut.clk_i)
    dut.rst_ni.value = 0
    await Timer(1, unit="ns")
    assert dut.x_id_q.value == 0
    assert dut.unit_sel_q.value == 0
    assert dut.result_valid_o.value == 0

    await ClockCycles(dut.clk_i, 1)
    await FallingEdge(dut.clk_i)
    dut.rst_ni.value = 1
    dut.rs1_i.value = 0x12345678
    dut.rs2_i.value = 0x87654321
    dut.op_i.value = 0
    dut.x_id_i.value = 0x6
    dut.unit_sel_i.value = 0x4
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
    assert dut.x_id_o.value == 0x6

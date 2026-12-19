from enum import Enum

import cocotb

from cocotb.clock import Clock
from cocotb.triggers import (
    Timer,
    RisingEdge,
    FallingEdge,
    ClockCycles,
    ReadOnly,
)

class States(Enum):
    IDLE = 0
    RUN = 1

async def reset_values(dut):
    dut.rst_ni.value = 0 # Reset the DUT
    dut.issue_valid_i.value = 0
    dut.issue_id_i.value = 0
    dut.issue_rd_i.value = 0
    dut.decoder_illegal_i.value = 0
    dut.commit_valid_i.value = 0
    dut.commit_id_i.value = 0
    dut.commit_kill_i.value = 0
    dut.result_ready_i.value = 0
    dut.result_valid_i.value = 0

    await ClockCycles(dut.clk_i, 3)
    await FallingEdge(dut.clk_i)

    dut.rst_ni.value = 1 # Release reset

    await Timer(1, unit="ns") # wait a bit

@cocotb.test()
async def test_controller_speculative_delayed_commit(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert dut.state_q.value == States.IDLE.value
    assert dut.committed_q.value == 0

    # Speculative issue (no commit yet): starts unit immediately and enters RUN with committed_q=0
    dut.issue_valid_i.value = 1
    dut.issue_rd_i.value = 10
    dut.issue_id_i.value = 5
    dut.decoder_illegal_i.value = 0
    await ReadOnly()

    assert dut.state_d.value == States.RUN.value
    assert dut.committed_d.value == 0
    assert dut.dispatch_o.value == 1
    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1
    assert dut.issue_writeback_o.value == 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert dut.state_q.value == States.RUN.value
    assert dut.committed_q.value == 0

    # Unit finishes early while still uncommitted: result_valid_o, consumer_ready_o, issue_ready_o must stay 0
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.result_valid_i.value = 1
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")

    assert dut.result_valid_o.value == 0
    assert dut.consumer_ready_o.value == 0
    assert dut.issue_ready_o.value == 0
    assert dut.flush_o.value == 0
    assert dut.state_d.value == States.RUN.value

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.state_q.value == States.RUN.value
    assert dut.committed_q.value == 0

    # Delayed commit arrives: latches committed_q=1 (no combinational bypass to result_valid_o)
    await FallingEdge(dut.clk_i)
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 5
    dut.commit_kill_i.value = 0
    await Timer(1, unit="ns")

    assert dut.committed_d.value == 1
    assert dut.result_valid_o.value == 0
    assert dut.consumer_ready_o.value == 0
    assert dut.flush_o.value == 0

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # Now committed_q=1 and result_valid_i=1, so result retires
    assert dut.state_q.value == States.RUN.value
    assert dut.committed_q.value == 1
    assert dut.result_valid_o.value == 1
    assert dut.consumer_ready_o.value == 1
    assert dut.result_rd_o.value == 10
    assert dut.result_we_o.value == 1
    assert dut.issue_ready_o.value == 1
    assert dut.state_d.value == States.IDLE.value

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.state_q.value == States.IDLE.value
    assert dut.committed_q.value == 0

@cocotb.test()
async def test_controller_issue_valid_sametime(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # Same-cycle issue + non-kill commit
    dut.issue_valid_i.value = 1
    dut.issue_rd_i.value = 10
    dut.issue_id_i.value = 5
    dut.decoder_illegal_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 5
    dut.commit_kill_i.value = 0
    await ReadOnly()

    assert dut.state_d.value == States.RUN.value
    assert dut.committed_d.value == 1
    assert dut.dispatch_o.value == 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert dut.state_q.value == States.RUN.value
    assert dut.committed_q.value == 1
    assert dut.dispatch_o.value == 0
    assert dut.result_valid_o.value == 0
    assert dut.consumer_ready_o.value == 0
    assert dut.result_rd_o.value == 10
    assert dut.result_we_o.value == 1

    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    dut.result_valid_i.value = 1
    dut.result_ready_i.value = 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert dut.state_q.value == States.IDLE.value
    assert dut.committed_q.value == 0

    # Same-cycle issue + commit kill
    await FallingEdge(dut.clk_i)
    dut.result_valid_i.value = 0
    dut.issue_valid_i.value = 1
    dut.issue_rd_i.value = 20
    dut.issue_id_i.value = 6
    dut.decoder_illegal_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 6
    dut.commit_kill_i.value = 1
    await Timer(1, unit="ns")

    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1
    assert dut.issue_writeback_o.value == 1
    assert dut.dispatch_o.value == 0
    assert dut.flush_o.value == 0

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.state_q.value == States.IDLE.value
    assert dut.committed_q.value == 0

@cocotb.test()
async def test_controller_commit_kill_in_run(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    # Speculative issue
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_rd_i.value = 10
    dut.issue_id_i.value = 5
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert dut.state_q.value == States.RUN.value
    assert dut.committed_q.value == 0

    # Delayed commit_kill arrives while running: assert flush_o and return to IDLE
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 5
    dut.commit_kill_i.value = 1
    dut.result_valid_i.value = 1
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")

    assert dut.flush_o.value == 1
    assert dut.result_valid_o.value == 0
    assert dut.consumer_ready_o.value == 0
    assert dut.issue_ready_o.value == 0
    assert dut.state_d.value == States.IDLE.value

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert dut.state_q.value == States.IDLE.value
    assert dut.committed_q.value == 0
    assert dut.flush_o.value == 0
    assert dut.issue_ready_o.value == 1

@cocotb.test()
async def test_controller_result_backpressure(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    # Issue and commit at the same cycle
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 5
    dut.issue_rd_i.value = 10
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 5
    dut.commit_kill_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.state_q.value == States.RUN.value
    assert dut.committed_q.value == 1

    # Result is valid but core is not ready
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    dut.result_valid_i.value = 1
    dut.result_ready_i.value = 0
    await Timer(1, unit="ns")

    for _ in range(3):
        assert dut.state_q.value == States.RUN.value
        assert dut.state_d.value == States.RUN.value
        assert dut.result_valid_o.value == 1
        assert dut.result_we_o.value == 1
        assert dut.result_rd_o.value == 10
        assert dut.consumer_ready_o.value == 0

        await RisingEdge(dut.clk_i)
        await Timer(1, unit="ns")
        assert dut.state_q.value == States.RUN.value
        await FallingEdge(dut.clk_i)

    # Core becomes ready and consumes the result
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")

    assert dut.consumer_ready_o.value == 1
    assert dut.result_valid_o.value == 1
    assert dut.state_d.value == States.IDLE.value

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert dut.state_q.value == States.IDLE.value
    assert dut.committed_q.value == 0
    assert dut.result_valid_o.value == 0
    assert dut.consumer_ready_o.value == 0
    assert dut.issue_ready_o.value == 1

@cocotb.test()
async def test_controller_illegal_instruction(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 5
    dut.issue_rd_i.value = 10
    dut.decoder_illegal_i.value = 1
    await Timer(1, unit="ns")

    assert dut.issue_accept_o.value == 0
    assert dut.dispatch_o.value == 0
    assert dut.state_d.value == States.IDLE.value

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.state_q.value == States.IDLE.value

@cocotb.test()
async def test_controller_commit_id_mismatch_and_busy(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    # Speculative issue of ID 5
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 5
    dut.issue_rd_i.value = 10
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.state_q.value == States.RUN.value
    assert dut.committed_q.value == 0

    # Wrong commit IDs (both commit and kill) and busy issue must be ignored
    for commit_valid, commit_id, commit_kill in [(1, 6, 0), (1, 6, 1), (0, 5, 1), (0, 5, 0)]:
        await FallingEdge(dut.clk_i)
        dut.issue_valid_i.value = 1
        dut.issue_id_i.value = 6
        dut.issue_rd_i.value = 20
        dut.commit_valid_i.value = commit_valid
        dut.commit_id_i.value = commit_id
        dut.commit_kill_i.value = commit_kill
        await Timer(1, unit="ns")

        assert dut.issue_ready_o.value == 0
        assert dut.issue_accept_o.value == 0
        assert dut.dispatch_o.value == 0
        assert dut.flush_o.value == 0
        assert dut.committed_d.value == 0

        await RisingEdge(dut.clk_i)
        await Timer(1, unit="ns")
        assert dut.state_q.value == States.RUN.value
        assert dut.committed_q.value == 0
        assert dut.issue_id_q.value == 5
        assert dut.result_rd_q.value == 10

@cocotb.test()
async def test_controller_back_to_back_issue_resets_committed(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    # Issue and commit ID 5
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 5
    dut.issue_rd_i.value = 10
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 5
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert dut.state_q.value == States.RUN.value
    assert dut.committed_q.value == 1

    # Retire ID 5 and accept uncommitted ID 7 on the same edge
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 7
    dut.issue_rd_i.value = 21
    dut.commit_valid_i.value = 0
    dut.result_valid_i.value = 1
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")

    assert dut.result_valid_o.value == 1
    assert dut.consumer_ready_o.value == 1
    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1
    assert dut.dispatch_o.value == 1
    assert dut.state_d.value == States.RUN.value
    assert dut.committed_d.value == 0

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert dut.state_q.value == States.RUN.value
    assert dut.committed_q.value == 0
    assert dut.issue_id_q.value == 7
    assert dut.result_rd_q.value == 21
    assert dut.issue_ready_o.value == 0
    assert dut.result_valid_o.value == 0
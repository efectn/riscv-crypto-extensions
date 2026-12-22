import cocotb

from cocotb.clock import Clock
from cocotb.triggers import (
    Timer,
    RisingEdge,
    FallingEdge,
    ClockCycles,
    ReadOnly,
)

UNIT_BITMAP = 1 << 0
UNIT_CLMUL  = 1 << 1
UNIT_XPERM  = 1 << 2
UNIT_AES    = 1 << 3
UNIT_SM4    = 1 << 4
UNIT_NIST   = 1 << 5
UNIT_SM3    = 1 << 6


ALL_UNITS_READY = 0x7F


def queue_count(dut):
    return int(dut.u_issue_queue.occupied_slots.value).bit_count()


async def reset_values(dut):
    dut.rst_ni.value = 0
    dut.issue_valid_i.value = 0
    dut.issue_id_i.value = 0
    dut.issue_rd_i.value = 0
    dut.issue_unit_sel_i.value = 0
    dut.decoder_illegal_i.value = 0
    dut.commit_valid_i.value = 0
    dut.commit_id_i.value = 0
    dut.commit_kill_i.value = 0
    dut.result_ready_i.value = 0
    dut.result_valid_i.value = 0
    dut.unit_ready_i.value = ALL_UNITS_READY

    await ClockCycles(dut.clk_i, 3)
    await FallingEdge(dut.clk_i)

    dut.rst_ni.value = 1
    await Timer(1, unit="ns")


@cocotb.test()
async def test_controller_speculative_delayed_commit(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    await FallingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert queue_count(dut) == 0

    # Speculative issue (no commit yet): starts unit immediately with committed=0
    dut.issue_valid_i.value = 1
    dut.issue_rd_i.value = 10
    dut.issue_id_i.value = 5
    dut.issue_unit_sel_i.value = UNIT_AES
    dut.decoder_illegal_i.value = 0
    await ReadOnly()

    assert dut.dispatch_o.value == 1
    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert queue_count(dut) == 1
    assert dut.retire_unit_sel_o.value == UNIT_AES

    # Unit finishes early while still uncommitted: result_valid_o and consumer_ready_o must stay 0
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.result_valid_i.value = 1
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")

    assert dut.result_valid_o.value == 0
    assert dut.consumer_ready_o.value == 0
    # Same unit can be pipelined when unit_ready_i[AES] is 1, and stalls when 0
    dut.issue_unit_sel_i.value = UNIT_AES
    dut.unit_ready_i.value = ALL_UNITS_READY
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    dut.unit_ready_i.value = ALL_UNITS_READY & ~UNIT_AES
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 0
    dut.unit_ready_i.value = ALL_UNITS_READY

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert queue_count(dut) == 1

    # Delayed commit arrives: latches committed=1 (no combinational bypass to result_valid_o)
    await FallingEdge(dut.clk_i)
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 5
    dut.commit_kill_i.value = 0
    await Timer(1, unit="ns")

    assert dut.result_valid_o.value == 0
    assert dut.consumer_ready_o.value == 0

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # Now committed=1 and result_valid_i=1, so result retires
    assert dut.result_valid_o.value == 1
    assert dut.consumer_ready_o.value == 1
    assert dut.result_rd_o.value == 10
    assert dut.result_id_o.value == 5
    assert dut.result_we_o.value == 1
    assert dut.issue_ready_o.value == 1  # retiring edge allows same-unit reuse

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert queue_count(dut) == 0
    assert dut.issue_ready_o.value == 1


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
    dut.issue_unit_sel_i.value = UNIT_CLMUL
    dut.decoder_illegal_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 5
    dut.commit_kill_i.value = 0
    await ReadOnly()

    assert dut.dispatch_o.value == 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert queue_count(dut) == 1
    assert dut.dispatch_o.value == 1  # Phase 2 allows pipelining while unit_ready_i is high
    assert dut.result_valid_o.value == 0
    assert dut.consumer_ready_o.value == 0
    assert dut.result_rd_o.value == 10
    assert dut.result_id_o.value == 5
    assert dut.result_we_o.value == 1

    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    dut.result_valid_i.value = 1
    dut.result_ready_i.value = 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert queue_count(dut) == 0

    # Same-cycle issue + commit kill
    await FallingEdge(dut.clk_i)
    dut.result_valid_i.value = 0
    dut.issue_valid_i.value = 1
    dut.issue_rd_i.value = 20
    dut.issue_id_i.value = 6
    dut.issue_unit_sel_i.value = UNIT_XPERM
    dut.decoder_illegal_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 6
    dut.commit_kill_i.value = 1
    await Timer(1, unit="ns")

    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1
    assert dut.dispatch_o.value == 0

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert queue_count(dut) == 0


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
    dut.issue_unit_sel_i.value = UNIT_AES
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert queue_count(dut) == 1

    # Delayed commit_kill marks the head slot killed (registered); no XIF writeback.
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 5
    dut.commit_kill_i.value = 1
    dut.result_valid_i.value = 1
    dut.result_ready_i.value = 0
    await Timer(1, unit="ns")

    assert dut.result_valid_o.value == 0
    assert dut.consumer_ready_o.value == 0

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # On the next cycle, head_killed drains the unit output silently without XIF writeback.
    assert queue_count(dut) == 1
    assert dut.result_valid_o.value == 0
    assert dut.result_we_o.value == 0
    assert dut.retire_unit_sel_o.value == UNIT_AES
    assert dut.consumer_ready_o.value == 1

    await FallingEdge(dut.clk_i)
    dut.commit_valid_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert queue_count(dut) == 0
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
    dut.issue_unit_sel_i.value = UNIT_SM4
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 5
    dut.commit_kill_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert queue_count(dut) == 1

    # Result is valid but core is not ready
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    dut.result_valid_i.value = 1
    dut.result_ready_i.value = 0
    await Timer(1, unit="ns")

    for _ in range(3):
        assert queue_count(dut) == 1
        assert dut.result_valid_o.value == 1
        assert dut.result_we_o.value == 1
        assert dut.result_rd_o.value == 10
        assert dut.result_id_o.value == 5
        assert dut.consumer_ready_o.value == 0

        await RisingEdge(dut.clk_i)
        await Timer(1, unit="ns")
        assert queue_count(dut) == 1
        await FallingEdge(dut.clk_i)

    # Core becomes ready and consumes the result
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")

    assert dut.consumer_ready_o.value == 1
    assert dut.result_valid_o.value == 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert queue_count(dut) == 0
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
    dut.issue_unit_sel_i.value = 0
    dut.decoder_illegal_i.value = 1
    await Timer(1, unit="ns")

    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 0
    assert dut.dispatch_o.value == 0

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert queue_count(dut) == 0


@cocotb.test()
async def test_controller_commit_id_mismatch_and_same_unit_busy(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    # Speculative issue of ID 5 on CLMUL
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 5
    dut.issue_rd_i.value = 10
    dut.issue_unit_sel_i.value = UNIT_CLMUL
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert queue_count(dut) == 1

    # Wrong commit IDs and unready target unit must be ignored
    for commit_valid, commit_id, commit_kill in [(1, 6, 0), (1, 6, 1), (0, 5, 1), (0, 5, 0)]:
        await FallingEdge(dut.clk_i)
        dut.issue_valid_i.value = 1
        dut.issue_id_i.value = 6
        dut.issue_rd_i.value = 20
        dut.issue_unit_sel_i.value = UNIT_CLMUL
        dut.unit_ready_i.value = ALL_UNITS_READY & ~UNIT_CLMUL
        dut.commit_valid_i.value = commit_valid
        dut.commit_id_i.value = commit_id
        dut.commit_kill_i.value = commit_kill
        await Timer(1, unit="ns")

        assert dut.issue_ready_o.value == 0
        assert dut.issue_accept_o.value == 0
        assert dut.dispatch_o.value == 0

        await RisingEdge(dut.clk_i)
        await Timer(1, unit="ns")
        assert queue_count(dut) == 1
        assert dut.result_id_o.value == 5
        assert dut.result_rd_o.value == 10


@cocotb.test()
async def test_controller_back_to_back_same_unit_retire_reuse(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    # Issue and commit ID 5 on XPERM
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 5
    dut.issue_rd_i.value = 10
    dut.issue_unit_sel_i.value = UNIT_XPERM
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 5
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert queue_count(dut) == 1

    # Retire ID 5 and accept uncommitted ID 7 on the SAME unit (XPERM) on the same edge
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 7
    dut.issue_rd_i.value = 21
    dut.issue_unit_sel_i.value = UNIT_XPERM
    dut.commit_valid_i.value = 0
    dut.result_valid_i.value = 1
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")

    assert dut.result_valid_o.value == 1
    assert dut.consumer_ready_o.value == 1
    assert dut.issue_ready_o.value == 1
    assert dut.issue_accept_o.value == 1
    assert dut.dispatch_o.value == 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    assert queue_count(dut) == 1
    assert dut.result_id_o.value == 7
    assert dut.result_rd_o.value == 21
    assert dut.issue_ready_o.value == 1  # Phase 2 allows same-unit pipelining while unit_ready_i is high
    assert dut.result_valid_o.value == 0


@cocotb.test()
async def test_controller_multi_unit_concurrent_and_selective_kill(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    # Cycle 0: Issue AES (ID 1, rd 10) committed
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 1
    dut.issue_rd_i.value = 10
    dut.issue_unit_sel_i.value = UNIT_AES
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 1
    dut.commit_kill_i.value = 0
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.dispatch_o.value == 1
    await RisingEdge(dut.clk_i)

    # Cycle 1: Issue BITMAP (ID 2, rd 11) speculative while AES is still in flight
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 2
    dut.issue_rd_i.value = 11
    dut.issue_unit_sel_i.value = UNIT_BITMAP
    dut.commit_valid_i.value = 0
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.dispatch_o.value == 1
    await RisingEdge(dut.clk_i)

    # Cycle 2: Issue speculative NIST_HASH as AES retires and BITMAP is killed.
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 3
    dut.issue_rd_i.value = 12
    dut.issue_unit_sel_i.value = UNIT_NIST
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 2
    dut.commit_kill_i.value = 1
    dut.result_valid_i.value = 1
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 1
    assert dut.dispatch_o.value == 1
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 1
    assert dut.result_rd_o.value == 10
    assert dut.consumer_ready_o.value == 1
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # Cycle 3: Lazily drain the killed BITMAP (consumer_ready_o=1, result_valid_o=0) and commit NIST_HASH.
    assert queue_count(dut) == 2
    assert dut.result_valid_o.value == 0
    assert dut.result_we_o.value == 0
    assert dut.consumer_ready_o.value == 1
    assert dut.retire_unit_sel_o.value == UNIT_BITMAP

    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_id_i.value = 3
    dut.commit_kill_i.value = 0
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")

    # Cycle 4: NIST_HASH (ID 3) is now at head and retires in order.
    assert queue_count(dut) == 1
    assert dut.retire_unit_sel_o.value == UNIT_NIST
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 3
    assert dut.result_rd_o.value == 12
    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert queue_count(dut) == 0


@cocotb.test()
async def test_controller_fifo_full_and_simultaneous_pop_push(dut):
    clk = Clock(dut.clk_i, 10, unit="ns")
    clk.start()
    await reset_values(dut)

    units = [UNIT_BITMAP, UNIT_CLMUL, UNIT_XPERM, UNIT_AES, UNIT_SM4, UNIT_NIST, UNIT_SM3]
    depth = len(dut.u_issue_queue.occupied_slots)
    entries = [(idx + 1, idx + 10, unit) for idx, unit in enumerate(units[:depth])]

    # Fill the FIFO with instructions on distinct units.
    for issue_id, rd, unit in entries:
        await FallingEdge(dut.clk_i)
        dut.issue_valid_i.value = 1
        dut.issue_id_i.value = issue_id
        dut.issue_rd_i.value = rd
        dut.issue_unit_sel_i.value = unit
        dut.commit_valid_i.value = 1
        dut.commit_id_i.value = issue_id
        await Timer(1, unit="ns")
        assert dut.dispatch_o.value == 1
        await RisingEdge(dut.clk_i)

    await Timer(1, unit="ns")
    assert queue_count(dut) == depth

    # The next issue stalls until the head retires.
    next_id, next_rd, next_unit = depth + 1, depth + 10, units[depth % len(units)]
    await FallingEdge(dut.clk_i)
    dut.issue_id_i.value = next_id
    dut.issue_rd_i.value = next_rd
    dut.issue_unit_sel_i.value = next_unit
    dut.commit_id_i.value = next_id
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")
    assert dut.issue_ready_o.value == 0
    assert dut.dispatch_o.value == 0

    # This edge must pop the old head and write the new entry into the same slot.
    dut.result_valid_i.value = 1
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == entries[0][0]
    assert dut.dispatch_o.value == 1

    await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert queue_count(dut) == depth

    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    for issue_id, rd, unit in entries[1:] + [(next_id, next_rd, next_unit)]:
        await Timer(1, unit="ns")
        assert dut.retire_unit_sel_o.value == unit
        assert dut.result_valid_o.value == 1
        assert dut.result_id_o.value == issue_id
        assert dut.result_rd_o.value == rd
        await RisingEdge(dut.clk_i)

    await Timer(1, unit="ns")
    assert queue_count(dut) == 0


@cocotb.test()
async def test_controller_reuses_id_while_killed_slot_is_queued(dut):
    Clock(dut.clk_i, 10, unit="ns").start()
    await reset_values(dut)

    # Keep a committed head stalled so the killed entry stays behind it.
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_id_i.value = 1
    dut.issue_unit_sel_i.value = UNIT_AES
    dut.commit_valid_i.value = 1
    dut.commit_id_i.value = 1
    await RisingEdge(dut.clk_i)

    await FallingEdge(dut.clk_i)
    dut.issue_id_i.value = 2
    dut.issue_rd_i.value = 10
    dut.issue_unit_sel_i.value = UNIT_CLMUL
    dut.commit_valid_i.value = 0
    await RisingEdge(dut.clk_i)

    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 1
    dut.commit_kill_i.value = 1
    dut.commit_id_i.value = 2
    await Timer(1, unit="ns")
    await RisingEdge(dut.clk_i)

    # Retire the head and reissue the freed ID while the killed slot is still queued.
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 1
    dut.issue_rd_i.value = 21
    dut.commit_kill_i.value = 0
    dut.result_valid_i.value = 1
    dut.result_ready_i.value = 1
    await Timer(1, unit="ns")
    assert dut.dispatch_o.value == 1
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 1
    await RisingEdge(dut.clk_i)

    # Lazily drain the killed CLMUL slot, then retire only the replacement.
    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0
    assert dut.result_we_o.value == 0
    assert dut.consumer_ready_o.value == 1
    assert dut.retire_unit_sel_o.value == UNIT_CLMUL
    await FallingEdge(dut.clk_i)
    dut.issue_valid_i.value = 0
    dut.commit_valid_i.value = 0
    await RisingEdge(dut.clk_i)

    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 1
    assert dut.result_id_o.value == 2
    assert dut.result_rd_o.value == 21
    assert dut.retire_unit_sel_o.value == UNIT_CLMUL
    await RisingEdge(dut.clk_i)

    await Timer(1, unit="ns")
    assert dut.result_valid_o.value == 0
    assert dut.retire_unit_sel_o.value == 0

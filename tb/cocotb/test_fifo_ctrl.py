import cocotb
from cocotb.triggers import Timer


async def tick(dut, *, push=0, pop=0):
    dut.clk_i.value = 0
    dut.push_i.value = push
    dut.pop_i.value = pop
    await Timer(5, unit="ns")
    dut.clk_i.value = 1
    await Timer(5, unit="ns")


async def reset(dut):
    dut.rst_ni.value = 0
    await tick(dut)
    dut.rst_ni.value = 1


def check_slots(dut, *, head, tail, occupied):
    depth = len(dut.occupied_o)
    assert int(dut.head_slot_o.value) == 1 << head
    assert int(dut.tail_slot_o.value) == 1 << tail
    assert int(dut.occupied_o.value) == occupied
    assert int(dut.empty_o.value) == (occupied == 0)
    assert int(dut.full_o.value) == (occupied == (1 << depth) - 1)


@cocotb.test()
async def test_empty_pop_and_reset(dut):
    await reset(dut)
    depth = len(dut.occupied_o)
    next_slot = 1 % depth
    check_slots(dut, head=0, tail=0, occupied=0)

    # Simultaneous requests on empty enqueue the new slot without consuming it.
    await tick(dut, push=1, pop=1)
    check_slots(dut, head=0, tail=next_slot, occupied=1)

    await tick(dut, pop=1)
    await tick(dut, pop=1)
    check_slots(dut, head=next_slot, tail=next_slot, occupied=0)

    # Reset with a live slot while the clock remains high.
    await tick(dut, push=1)
    check_slots(dut, head=next_slot, tail=2 % depth, occupied=1 << next_slot)
    dut.rst_ni.value = 0
    await Timer(1, unit="ns")
    check_slots(dut, head=0, tail=0, occupied=0)


@cocotb.test()
async def test_full_reuse_and_pointer_wrap(dut):
    await reset(dut)
    depth = len(dut.occupied_o)
    full = (1 << depth) - 1

    for count in range(1, depth + 1):
        await tick(dut, push=1)
        check_slots(dut, head=0, tail=count % depth, occupied=(1 << count) - 1)

    await tick(dut, push=1)
    check_slots(dut, head=0, tail=0, occupied=full)

    # When full, the head and tail point at the same slot. Replacing it keeps every slot occupied.
    for transfer in range(1, depth + 2):
        await tick(dut, push=1, pop=1)
        slot = transfer % depth
        check_slots(dut, head=slot, tail=slot, occupied=full)

    # Drain from the rotated head to check which physical slot each pop frees.
    tail = 1 % depth
    occupied = full
    for index in range(depth):
        slot = (tail + index) % depth
        await tick(dut, pop=1)
        occupied &= ~(1 << slot)
        check_slots(dut, head=(slot + 1) % depth, tail=tail, occupied=occupied)

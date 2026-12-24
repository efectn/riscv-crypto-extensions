import cocotb
from cocotb.clock import Clock
from cocotb.triggers import RisingEdge


# Testbench runs with DEBOUNCE_CYCLES=5 via runner parameter.
@cocotb.test()
async def test_gpio_debounce_glitch_and_edges(dut):
    cocotb.start_soon(Clock(dut.clk_i, 10, unit="ns").start())

    dut.rst_ni.value = 0
    dut.raw_i.value = 0
    for _ in range(3):
        await RisingEdge(dut.clk_i)
    dut.rst_ni.value = 1
    await RisingEdge(dut.clk_i)

    assert int(dut.clean_o.value) == 0
    assert int(dut.rise_o.value) == 0
    assert int(dut.fall_o.value) == 0

    # Short bounce pulses (< 5 cycles) must be rejected
    for _ in range(3):
        dut.raw_i.value = 1
        for _ in range(3):
            await RisingEdge(dut.clk_i)
            assert int(dut.clean_o.value) == 0
        dut.raw_i.value = 0
        for _ in range(2):
            await RisingEdge(dut.clk_i)
            assert int(dut.clean_o.value) == 0

    # Hold HIGH long enough to pass 2-FF sync + 5 debounce cycles
    dut.raw_i.value = 1
    rise_seen = 0
    for _ in range(12):
        await RisingEdge(dut.clk_i)
        rise_seen += int(dut.rise_o.value)
    assert int(dut.clean_o.value) == 1
    assert rise_seen == 1, f"Expected exactly 1 rise pulse, saw {rise_seen}"

    # Short drop bounce while pressed must not release
    dut.raw_i.value = 0
    for _ in range(3):
        await RisingEdge(dut.clk_i)
    dut.raw_i.value = 1
    for _ in range(5):
        await RisingEdge(dut.clk_i)
    assert int(dut.clean_o.value) == 1

    # Stable release
    dut.raw_i.value = 0
    fall_seen = 0
    for _ in range(12):
        await RisingEdge(dut.clk_i)
        fall_seen += int(dut.fall_o.value)
    assert int(dut.clean_o.value) == 0
    assert fall_seen == 1, f"Expected exactly 1 fall pulse, saw {fall_seen}"

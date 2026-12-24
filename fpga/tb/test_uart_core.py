import os
import random

import cocotb
from cocotb.clock import Clock
from cocotb.triggers import FallingEdge, RisingEdge, Timer

BIT_CLKS = float(os.environ.get("UART_BIT_CLKS", "16"))


async def reset_dut(dut):
    dut.rst_ni.value = 0
    dut.rx_i.value = 1
    dut.tx_valid_i.value = 0
    dut.tx_data_i.value = 0
    dut.rx_ready_i.value = 0
    dut.rx_clear_i.value = 0
    dut.err_clear_i.value = 0
    for _ in range(4):
        await RisingEdge(dut.clk_i)
    dut.rst_ni.value = 1
    await RisingEdge(dut.clk_i)


async def send_uart_frame(dut, byte: int, *, bit_clks: float = BIT_CLKS, stop_bit: int = 1, glitch_mid_bit: int | None = None):
    """Bit-bang an 8N1 frame onto dut.rx_i with optional baud drift or single-clock noise spike."""
    bits = [0] + [(byte >> i) & 1 for i in range(8)] + [stop_bit]
    acc = 0.0
    for idx, bit in enumerate(bits):
        acc += bit_clks
        n_clks = int(round(acc))
        acc -= n_clks
        for c in range(n_clks):
            val = bit
            if glitch_mid_bit == idx and c == n_clks // 2:
                val = 1 - bit
            dut.rx_i.value = val
            await RisingEdge(dut.clk_i)
    dut.rx_i.value = 1


async def pop_rx_byte(dut, timeout_clks: int | None = None) -> int:
    limit = timeout_clks if timeout_clks is not None else int(BIT_CLKS * 30)
    for _ in range(limit):
        await Timer(1, unit="ns")
        if int(dut.rx_valid_o.value):
            val = int(dut.rx_data_o.value)
            dut.rx_ready_i.value = 1
            await RisingEdge(dut.clk_i)
            dut.rx_ready_i.value = 0
            return val
        await RisingEdge(dut.clk_i)
    raise AssertionError("Timed out waiting for UART RX byte")


@cocotb.test()
async def test_uart_tx_rx_loopback_and_busy_drain(dut):
    cocotb.start_soon(Clock(dut.clk_i, 10, unit="ns").start())
    await reset_dut(dut)

    async def loopback():
        while True:
            await RisingEdge(dut.clk_i)
            dut.rx_i.value = int(dut.tx_o.value)

    lb_task = cocotb.start_soon(loopback())

    rng = random.Random(12345)
    # Keep 27 MHz / 115200 run snappy while still testing full TX FIFO wrap (>32 bytes) on fast clock
    extra = 6 if BIT_CLKS > 50 else 36
    payload = [0x00, 0xFF, 0x55, 0xAA, 0x01, 0x80] + [rng.randrange(256) for _ in range(extra)]

    for b in payload:
        await Timer(1, unit="ns")
        while not int(dut.tx_ready_o.value):
            await RisingEdge(dut.clk_i)
            await Timer(1, unit="ns")
        dut.tx_valid_i.value = 1
        dut.tx_data_i.value = b
        await RisingEdge(dut.clk_i)
    dut.tx_valid_i.value = 0

    received = [await pop_rx_byte(dut, timeout_clks=int(BIT_CLKS * 60)) for _ in payload]
    assert received == payload, f"Loopback mismatch: {received} != {payload}"

    for _ in range(int(BIT_CLKS * 4)):
        if not int(dut.tx_busy_o.value):
            break
        await RisingEdge(dut.clk_i)
    assert int(dut.tx_empty_o.value) == 1
    assert int(dut.tx_busy_o.value) == 0
    assert int(dut.tx_o.value) == 1
    assert int(dut.framing_err_o.value) == 0
    assert int(dut.rx_overrun_o.value) == 0

    lb_task.cancel()


@cocotb.test()
async def test_uart_rx_glitch_drift_and_errors(dut):
    cocotb.start_soon(Clock(dut.clk_i, 10, unit="ns").start())
    await reset_dut(dut)

    # 1. Short start-bit glitch (< half bit) must be rejected
    dut.rx_i.value = 0
    for _ in range(max(2, int(BIT_CLKS * 0.25))):
        await RisingEdge(dut.clk_i)
    dut.rx_i.value = 1
    for _ in range(int(BIT_CLKS * 2)):
        await RisingEdge(dut.clk_i)
    assert int(dut.rx_valid_o.value) == 0, "Short start glitch produced false byte"

    # 2. Single-clock mid-bit noise spike must be filtered by 3-sample majority vote
    await send_uart_frame(dut, 0xA5, glitch_mid_bit=3)
    assert await pop_rx_byte(dut) == 0xA5

    # 3. +/- 3% baud rate drift tolerance across back-to-back bytes
    for drift in (0.97, 1.03):
        test_seq = [0x55, 0xAA, 0x3C, 0xC3]
        for b in test_seq:
            await send_uart_frame(dut, b, bit_clks=BIT_CLKS * drift)
        got = [await pop_rx_byte(dut) for _ in test_seq]
        assert got == test_seq, f"Drift {drift} mismatch: {got} != {test_seq}"

    # 4. Framing error (stop bit = 0) sets framing_err_o and drops corrupt byte
    await send_uart_frame(dut, 0xDE, stop_bit=0)
    for _ in range(int(BIT_CLKS)):
        await RisingEdge(dut.clk_i)
    assert int(dut.framing_err_o.value) == 1
    assert int(dut.rx_valid_o.value) == 0

    dut.err_clear_i.value = 1
    await RisingEdge(dut.clk_i)
    dut.err_clear_i.value = 0
    await RisingEdge(dut.clk_i)
    assert int(dut.framing_err_o.value) == 0

    # 5. RX FIFO overrun (depth=32, send 34 bytes without popping)
    if BIT_CLKS <= 50:
        for i in range(34):
            await send_uart_frame(dut, i)
        for _ in range(int(BIT_CLKS)):
            await RisingEdge(dut.clk_i)
        assert int(dut.rx_overrun_o.value) == 1

        dut.rx_clear_i.value = 1
        dut.err_clear_i.value = 1
        await RisingEdge(dut.clk_i)
        dut.rx_clear_i.value = 0
        dut.err_clear_i.value = 0
        await RisingEdge(dut.clk_i)
        assert int(dut.rx_valid_o.value) == 0
        assert int(dut.rx_overrun_o.value) == 0


@cocotb.test()
async def test_uart_rx_recovers_after_break(dut):
    cocotb.start_soon(Clock(dut.clk_i, 10, unit="ns").start())
    await reset_dut(dut)

    # Release the line after the first bad stop, partway through a phantom frame
    # that a receiver which immediately re-arms on a low line would decode.
    dut.rx_i.value = 0
    for _ in range(round(BIT_CLKS * 13)):
        await RisingEdge(dut.clk_i)
    assert int(dut.framing_err_o.value) == 1
    dut.rx_i.value = 1
    for _ in range(round(BIT_CLKS * 12)):
        await RisingEdge(dut.clk_i)
    assert int(dut.rx_valid_o.value) == 0, "Break release produced a byte"

    await send_uart_frame(dut, 0xA5)
    assert await pop_rx_byte(dut) == 0xA5


@cocotb.test()
async def test_uart_full_rx_fifo_reuses_popped_slot(dut):
    cocotb.start_soon(Clock(dut.clk_i, 10, unit="ns").start())
    await reset_dut(dut)

    payload = list(range(32))  # Fixed 32-byte RX FIFO depth.
    for value in payload:
        await send_uart_frame(dut, value)

    assert int(dut.rx_fifo_full.value) == 1
    incoming = cocotb.start_soon(send_uart_frame(dut, 0xA5))

    # Pop on the exact edge that enqueues the decoded byte.
    for _ in range(round(BIT_CLKS * 12)):
        await FallingEdge(dut.clk_i)
        if int(dut.rx_byte_valid.value):
            assert int(dut.rx_data_o.value) == payload[0]
            dut.rx_ready_i.value = 1
            await RisingEdge(dut.clk_i)
            await Timer(1, unit="ns")
            dut.rx_ready_i.value = 0
            break
    else:
        raise AssertionError("RX decoder did not present the incoming byte")

    await incoming
    assert int(dut.rx_overrun_o.value) == 0
    assert int(dut.rx_fifo_full.value) == 1
    received = [await pop_rx_byte(dut) for _ in payload]
    assert received == payload[1:] + [0xA5]

import random
import zlib

import cocotb
from cocotb.clock import Clock
from cocotb.triggers import RisingEdge


async def reset_dut(dut):
    dut.rst_ni.value = 0
    dut.clear_i.value = 0
    dut.valid_i.value = 0
    dut.data_i.value = 0
    for _ in range(3):
        await RisingEdge(dut.clk_i)
    dut.rst_ni.value = 1
    await RisingEdge(dut.clk_i)


async def feed_bytes(dut, payload: bytes) -> int:
    dut.clear_i.value = 1
    dut.valid_i.value = 0
    await RisingEdge(dut.clk_i)
    dut.clear_i.value = 0

    for b in payload:
        dut.valid_i.value = 1
        dut.data_i.value = b
        await RisingEdge(dut.clk_i)

    dut.valid_i.value = 0
    await RisingEdge(dut.clk_i)
    return int(dut.crc_o.value)


@cocotb.test()
async def test_crc32_known_vectors(dut):
    cocotb.start_soon(Clock(dut.clk_i, 10, unit="ns").start())
    await reset_dut(dut)

    # Empty message -> 0x00000000
    assert int(dut.crc_o.value) == (zlib.crc32(b"") & 0xFFFF_FFFF)

    vectors = [
        b"",
        b"123456789",  # Standard IEEE 802.3 check value: 0xCBF43926
        b"\x00",
        b"\xff",
        b"\x00\x00\x00\x00",
        b"\xff\xff\xff\xff",
        b"RISC-V Scalar Crypto Tang Nano 20K!",
    ]

    for vec in vectors:
        got = await feed_bytes(dut, vec)
        exp = zlib.crc32(vec) & 0xFFFF_FFFF
        assert got == exp, f"CRC mismatch for {vec!r}: got=0x{got:08x} exp=0x{exp:08x}"


@cocotb.test()
async def test_crc32_random_and_idle_gaps(dut):
    cocotb.start_soon(Clock(dut.clk_i, 10, unit="ns").start())
    await reset_dut(dut)

    rng = random.Random(20260422)
    for trial in range(25):
        length = rng.randint(1, 128)
        payload = bytes(rng.randrange(256) for _ in range(length))

        # Clear synchronously
        dut.clear_i.value = 1
        dut.valid_i.value = 0
        await RisingEdge(dut.clk_i)
        dut.clear_i.value = 0

        # Feed with random idle cycles between bytes
        for b in payload:
            for _ in range(rng.randint(0, 2)):
                dut.valid_i.value = 0
                dut.data_i.value = rng.randrange(256)
                await RisingEdge(dut.clk_i)
            dut.valid_i.value = 1
            dut.data_i.value = b
            await RisingEdge(dut.clk_i)

        dut.valid_i.value = 0
        await RisingEdge(dut.clk_i)

        got = int(dut.crc_o.value)
        exp = zlib.crc32(payload) & 0xFFFF_FFFF
        assert got == exp, f"Trial {trial}: got=0x{got:08x} exp=0x{exp:08x}"

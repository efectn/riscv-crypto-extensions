import random

import cocotb
from cocotb.clock import Clock
from cocotb.triggers import RisingEdge


@cocotb.test()
async def test_bram_byte_enable_and_random(dut):
    cocotb.start_soon(Clock(dut.clk_i, 10, unit="ns").start())

    words = 4096
    model = bytearray(words * 4)

    dut.en_i.value = 0
    dut.we_i.value = 0
    dut.be_i.value = 0
    dut.addr_i.value = 0
    dut.wdata_i.value = 0
    await RisingEdge(dut.clk_i)

    async def write_word(addr: int, data: int, be: int = 0xF, en: int = 1):
        dut.en_i.value = en
        dut.we_i.value = 1
        dut.be_i.value = be
        dut.addr_i.value = addr
        dut.wdata_i.value = data
        await RisingEdge(dut.clk_i)
        if en:
            for lane in range(4):
                if (be >> lane) & 1:
                    model[addr * 4 + lane] = (data >> (8 * lane)) & 0xFF
        dut.we_i.value = 0

    async def read_word(addr: int) -> int:
        dut.en_i.value = 1
        dut.we_i.value = 0
        dut.addr_i.value = addr
        await RisingEdge(dut.clk_i)
        # 1-cycle synchronous read
        dut.en_i.value = 0
        await RisingEdge(dut.clk_i)
        return int(dut.rdata_o.value)

    # Full word writes at boundaries
    await write_word(0, 0x1122_3344, be=0xF)
    await write_word(words - 1, 0xDEAD_BEEF, be=0xF)
    assert await read_word(0) == 0x1122_3344
    assert await read_word(words - 1) == 0xDEAD_BEEF

    # Partial byte-enable updates
    await write_word(0, 0x0000_00AA, be=0x1)
    await write_word(0, 0x00BB_0000, be=0x4)
    assert await read_word(0) == 0x11BB_33AA

    # Write with en_i=0 must not modify memory
    await write_word(0, 0x5555_5555, be=0xF, en=0)
    assert await read_word(0) == 0x11BB_33AA

    # Random read/write stress across address space
    rng = random.Random(2026)
    touched = {0, words - 1}
    for _ in range(300):
        addr = rng.randrange(words)
        data = rng.randrange(1 << 32)
        be = rng.randrange(1, 16)
        await write_word(addr, data, be=be)
        touched.add(addr)

    for addr in sorted(touched):
        exp = int.from_bytes(model[addr * 4 : addr * 4 + 4], "little")
        got = await read_word(addr)
        assert got == exp, f"BRAM mismatch at word {addr}: got=0x{got:08x} exp=0x{exp:08x}"

import pathlib
import random
import struct
import sys
import zlib

import cocotb
from cocotb.clock import Clock
from cocotb.triggers import RisingEdge, Timer

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "fpga" / "tools"))

from uart_loader import (  # noqa: E402
    CMD_ERASE,
    CMD_FINALIZE,
    CMD_PING,
    CMD_RUN,
    CMD_STATUS,
    CMD_VERIFY,
    CMD_WRITE,
    RSP_SYNC,
    STATUS_BAD_ADDR,
    STATUS_BAD_LEN,
    STATUS_CRC_ERR,
    STATUS_NO_PROG,
    STATUS_OK,
    build_req,
    verify_rsp,
)


class FakeBram:
    def __init__(self, words: int):
        self.mem = bytearray(words * 4)

    def step(self, en: int, we: int, be: int, addr: int, wdata: int) -> int | None:
        if not en:
            return None
        base = addr * 4
        if we:
            for lane in range(4):
                if (be >> lane) & 1:
                    self.mem[base + lane] = (wdata >> (8 * lane)) & 0xFF
        return int.from_bytes(self.mem[base : base + 4], "little")


async def run_bram_models(dut, imem: FakeBram, dmem: FakeBram):
    while True:
        await RisingEdge(dut.clk_i)
        r_i = imem.step(
            int(dut.imem_en_o.value),
            int(dut.imem_we_o.value),
            int(dut.imem_be_o.value),
            int(dut.imem_addr_o.value),
            int(dut.imem_wdata_o.value),
        )
        if r_i is not None:
            dut.imem_rdata_i.value = r_i
        r_d = dmem.step(
            int(dut.dmem_en_o.value),
            int(dut.dmem_we_o.value),
            int(dut.dmem_be_o.value),
            int(dut.dmem_addr_o.value),
            int(dut.dmem_wdata_o.value),
        )
        if r_d is not None:
            dut.dmem_rdata_i.value = r_d


async def reset_dut(dut):
    dut.rst_ni.value = 0
    dut.rx_valid_i.value = 0
    dut.rx_data_i.value = 0
    dut.tx_ready_i.value = 1
    dut.uart_tx_busy_i.value = 0
    dut.imem_rdata_i.value = 0
    dut.dmem_rdata_i.value = 0
    dut.cpu_exit_pulse_i.value = 0
    dut.cpu_exit_code_i.value = 0
    for _ in range(4):
        await RisingEdge(dut.clk_i)
    dut.rst_ni.value = 1
    await RisingEdge(dut.clk_i)


async def send_bytes(dut, data: bytes):
    for b in data:
        dut.rx_valid_i.value = 1
        dut.rx_data_i.value = b
        while True:
            await Timer(1, unit="ns")
            ready = int(dut.rx_ready_o.value)
            await RisingEdge(dut.clk_i)
            if ready:
                break
    dut.rx_valid_i.value = 0


async def recv_bytes(dut, count: int, *, stall_rng: random.Random | None = None, timeout: int = 50000) -> bytes:
    out = bytearray()
    for _ in range(timeout):
        if stall_rng is not None:
            dut.tx_ready_i.value = 0 if stall_rng.randrange(3) == 0 else 1
        await Timer(1, unit="ns")
        if int(dut.tx_valid_o.value) and int(dut.tx_ready_i.value):
            out.append(int(dut.tx_data_o.value))
            await RisingEdge(dut.clk_i)
            if len(out) == count:
                dut.tx_ready_i.value = 1
                return bytes(out)
        else:
            await RisingEdge(dut.clk_i)
    raise AssertionError(f"Timed out receiving {count} bytes, got {len(out)}: {out!r}")


async def recv_response(dut, *, stall_rng: random.Random | None = None) -> tuple[int, bytes]:
    hdr = await recv_bytes(dut, 5, stall_rng=stall_rng)
    assert hdr[:2] == RSP_SYNC, f"Bad response sync: {hdr[:2]!r}"
    length = struct.unpack("<H", hdr[3:5])[0]
    data = await recv_bytes(dut, length, stall_rng=stall_rng) if length else b""
    crc_raw = await recv_bytes(dut, 4, stall_rng=stall_rng)
    status = verify_rsp(hdr[2:5], data, crc_raw)
    return status, data


async def transact(dut, cmd, **kwargs):
    await send_bytes(dut, build_req(cmd, **kwargs))
    return await recv_response(dut)


@cocotb.test()
async def test_incomplete_frame_timeout(dut):
    cocotb.start_soon(Clock(dut.clk_i, 10, unit="ns").start())
    imem = FakeBram(256)
    bram_task = cocotb.start_soon(run_bram_models(dut, imem, FakeBram(256)))
    await reset_dut(dut)

    assert (await transact(dut, CMD_WRITE, payload=b"old!"))[0] == STATUS_OK
    assert (await transact(dut, CMD_FINALIZE))[0] == STATUS_OK

    # Exercise a timeout in sync, header, payload, and CRC reception.
    write = build_req(CMD_WRITE, payload=b"new!")
    for prefix_len, expected_flags in ((1, 0x09), (5, 0x09), (14, 0x00), (17, 0x00)):
        await send_bytes(dut, write[:prefix_len])
        for _ in range(66):  # Runner sets RX_TIMEOUT_CYCLES=64.
            await RisingEdge(dut.clk_i)
        assert (await transact(dut, CMD_PING))[0] == STATUS_OK
        assert (await transact(dut, CMD_STATUS))[1][0] == expected_flags
        if prefix_len == 14:
            assert bytes(imem.mem[:4]) == b"ned!"

    assert (await transact(dut, CMD_RUN))[0] == STATUS_NO_PROG
    bram_task.cancel()


@cocotb.test()
async def test_bootloader_commands_and_lifecycle(dut):
    cocotb.start_soon(Clock(dut.clk_i, 10, unit="ns").start())
    imem = FakeBram(256)
    dmem = FakeBram(256)
    bram_task = cocotb.start_soon(run_bram_models(dut, imem, dmem))

    await reset_dut(dut)
    stall_rng = random.Random(9001)

    # 1. PING under random TX backpressure stalls
    await send_bytes(dut, build_req(CMD_PING))
    status, data = await recv_response(dut, stall_rng=stall_rng)
    assert status == STATUS_OK
    assert struct.unpack("<4sIII", data) == (b"RVCR", 1024, 1024, 27_000_000)

    # 2. STATUS before loading program
    await send_bytes(dut, build_req(CMD_STATUS))
    status, data = await recv_response(dut)
    assert status == STATUS_OK and struct.unpack("<BBH", data) == (0x00, 0x00, 0)

    # 3. RUN without program -> STATUS_NO_PROG
    await send_bytes(dut, build_req(CMD_RUN))
    status, _ = await recv_response(dut)
    assert status == STATUS_NO_PROG and int(dut.cpu_run_o.value) == 0
    assert (await transact(dut, CMD_WRITE))[0] == STATUS_BAD_LEN
    assert (await transact(dut, CMD_FINALIZE))[0] == STATUS_NO_PROG

    # 4. WRITE IMEM & DMEM (unaligned offset)
    imem_payload = bytes((i * 13 + 7) & 0xFF for i in range(64))
    dmem_payload = b"Hello Tang Nano 20K Crypto DMEM!"
    await send_bytes(dut, build_req(CMD_WRITE, flags=0, addr=0x10, payload=imem_payload))
    assert (await recv_response(dut))[0] == STATUS_OK
    assert bytes(imem.mem[0x10 : 0x10 + len(imem_payload)]) == imem_payload
    assert (await transact(dut, CMD_RUN, flags=1))[0] == STATUS_NO_PROG
    assert (await transact(dut, CMD_FINALIZE, flags=1))[0] == STATUS_NO_PROG

    await send_bytes(dut, build_req(CMD_WRITE, flags=1, addr=0x03, payload=dmem_payload))
    assert (await recv_response(dut))[0] == STATUS_OK
    assert bytes(dmem.mem[0x03 : 0x03 + len(dmem_payload)]) == dmem_payload
    assert (await transact(dut, CMD_FINALIZE, flags=1))[0] == STATUS_OK

    # 5. VERIFY CRC32 on unaligned slice under random TX stalls
    await send_bytes(dut, build_req(CMD_VERIFY, flags=1, addr=0x05, length=19))
    status, data = await recv_response(dut, stall_rng=stall_rng)
    assert status == STATUS_OK
    assert struct.unpack("<I", data)[0] == (zlib.crc32(dmem_payload[2:21]) & 0xFFFF_FFFF)

    # 6. STATUS reports both valid
    await send_bytes(dut, build_req(CMD_STATUS))
    status, data = await recv_response(dut)
    assert status == STATUS_OK and data[0] == 0x0B

    # 7. Bad CRC on WRITE invalidates DMEM and returns STATUS_CRC_ERR
    await send_bytes(dut, build_req(CMD_WRITE, flags=1, addr=0x00, payload=b"BAD!", bad_crc=True))
    assert (await recv_response(dut))[0] == STATUS_CRC_ERR

    await send_bytes(dut, build_req(CMD_STATUS))
    _, data = await recv_response(dut)
    assert data[0] == 0x01
    assert (await transact(dut, CMD_RUN))[0] == STATUS_NO_PROG
    assert (await transact(dut, CMD_FINALIZE, flags=1))[0] == STATUS_NO_PROG
    assert (await transact(dut, CMD_WRITE, flags=1, addr=0x03, payload=dmem_payload))[0] == STATUS_OK
    assert (await transact(dut, CMD_FINALIZE, flags=1))[0] == STATUS_OK

    # 8. Out-of-range address returns STATUS_BAD_ADDR
    await send_bytes(dut, build_req(CMD_VERIFY, flags=0, addr=2000, length=16))
    assert (await recv_response(dut))[0] == STATUS_BAD_ADDR

    # 9. RUN waits for uart_tx_busy_i to drop before asserting cpu_run_o
    dut.uart_tx_busy_i.value = 1
    await send_bytes(dut, build_req(CMD_RUN))
    assert (await recv_response(dut))[0] == STATUS_OK
    for _ in range(10):
        await RisingEdge(dut.clk_i)
        assert int(dut.cpu_run_o.value) == 0

    dut.uart_tx_busy_i.value = 0
    for _ in range(4):
        await RisingEdge(dut.clk_i)
    assert int(dut.cpu_run_o.value) == 1 and int(dut.uart_to_cpu_o.value) == 1

    # 10. SYS_EXIT drains console TX, sends 1-byte exit code 0x2A, and returns to bootloader
    dut.uart_tx_busy_i.value = 1
    dut.cpu_exit_pulse_i.value = 1
    dut.cpu_exit_code_i.value = 0x2A
    await RisingEdge(dut.clk_i)
    dut.cpu_exit_pulse_i.value = 0

    for _ in range(8):
        await RisingEdge(dut.clk_i)
        assert int(dut.cpu_run_o.value) == 0 and int(dut.tx_valid_o.value) == 0

    dut.uart_tx_busy_i.value = 0
    exit_byte = await recv_bytes(dut, 1, stall_rng=stall_rng)
    assert exit_byte == b"\x2A"

    await send_bytes(dut, build_req(CMD_STATUS))
    _, data = await recv_response(dut)
    assert (data[0] & 0x04) == 0x04 and data[1] == 0x2A

    # 11. ERASE IMEM+DMEM zeroes memory and clears valid bits
    await send_bytes(dut, build_req(CMD_ERASE, flags=0x03))
    assert (await recv_response(dut))[0] == STATUS_OK
    assert all(b == 0 for b in imem.mem) and all(b == 0 for b in dmem.mem)

    await send_bytes(dut, build_req(CMD_STATUS))
    _, data = await recv_response(dut)
    assert (data[0] & 0x0B) == 0x00
    assert (await transact(dut, CMD_RUN))[0] == STATUS_NO_PROG

    bram_task.cancel()

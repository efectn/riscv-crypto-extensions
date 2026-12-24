import pathlib
import struct
import sys
import zlib

import cocotb
from cocotb.clock import Clock
from cocotb.triggers import RisingEdge, Timer

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "fpga" / "tools"))

from uart_loader import (  # noqa: E402
    CMD_FINALIZE,
    CMD_PING,
    CMD_RUN,
    CMD_STATUS,
    CMD_VERIFY,
    CMD_WRITE,
    RSP_SYNC,
    STATUS_NO_PROG,
    build_req,
    split_elf_for_soc,
    verify_rsp,
)

# Runner sets CLK_FREQ_HZ=1_600_000, BAUD_RATE=100_000 -> 16 clocks per UART bit
BIT_CLKS = 16


async def uart_send_byte(dut, byte: int):
    bits = [0] + [(byte >> i) & 1 for i in range(8)] + [1]
    for b in bits:
        dut.uart_rx_i.value = b
        for _ in range(BIT_CLKS):
            await RisingEdge(dut.clk_i)
    dut.uart_rx_i.value = 1


async def uart_send_bytes(dut, data: bytes):
    for b in data:
        await uart_send_byte(dut, b)


async def uart_recv_byte(dut, timeout_clks: int = 200_000) -> int:
    # Wait for start bit (falling edge to 0)
    for _ in range(timeout_clks):
        await Timer(1, unit="ns")
        if int(dut.uart_tx_o.value) == 0:
            break
        await RisingEdge(dut.clk_i)
    else:
        raise AssertionError("Timed out waiting for UART TX start bit")

    # Move to middle of start bit
    for _ in range(BIT_CLKS // 2):
        await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert int(dut.uart_tx_o.value) == 0, "False start bit on uart_tx_o"

    val = 0
    for i in range(8):
        for _ in range(BIT_CLKS):
            await RisingEdge(dut.clk_i)
        await Timer(1, unit="ns")
        val |= int(dut.uart_tx_o.value) << i

    # Stop bit
    for _ in range(BIT_CLKS):
        await RisingEdge(dut.clk_i)
    await Timer(1, unit="ns")
    assert int(dut.uart_tx_o.value) == 1, "Framing error on uart_tx_o stop bit"

    # Let stop bit finish past center
    for _ in range(BIT_CLKS // 4):
        await RisingEdge(dut.clk_i)
    return val


async def uart_recv_exact(dut, n: int, timeout_clks: int = 200_000) -> bytes:
    out = bytearray()
    for _ in range(n):
        out.append(await uart_recv_byte(dut, timeout_clks=timeout_clks))
    return bytes(out)


async def uart_transact(dut, cmd: int, flags: int = 0, addr: int = 0, length: int = 0, payload: bytes = b"") -> tuple[int, bytes]:
    req = build_req(cmd, flags=flags, addr=addr, length=length, payload=payload)
    # Start receiver concurrently? No, bootloader only responds after full request CRC arrives.
    await uart_send_bytes(dut, req)
    hdr = await uart_recv_exact(dut, 5)
    assert hdr[:2] == RSP_SYNC, f"Bad response sync: {hdr[:2]!r}"
    rsp_len = struct.unpack("<H", hdr[3:5])[0]
    data = await uart_recv_exact(dut, rsp_len) if rsp_len else b""
    status = verify_rsp(hdr[2:5], data, await uart_recv_exact(dut, 4))
    return status, data


async def uart_recv_until(dut, marker: bytes, max_bytes: int = 256) -> bytes:
    buf = bytearray()
    for _ in range(max_bytes):
        buf.append(await uart_recv_byte(dut, timeout_clks=200_000))
        if buf.endswith(marker):
            return bytes(buf)
    raise AssertionError(f"Did not see {marker!r} in UART console output: {bytes(buf)!r}")


@cocotb.test()
async def test_fpga_soc_uart_boot_crypto_and_rerun(dut):
    elf_path = ROOT / "build" / "fpga_fw" / "fpga_demo.elf"
    assert elf_path.is_file(), f"Missing {elf_path}; compile fpga_demo.elf first"

    cocotb.start_soon(Clock(dut.clk_i, 10, unit="ns").start())
    dut.btn_rst_i.value = 0
    dut.btn_usr_i.value = 0
    dut.uart_rx_i.value = 1

    # Wait for internal 16-cycle POR + debouncer settle
    for _ in range(40):
        await RisingEdge(dut.clk_i)

    # 1. PING
    st, data = await uart_transact(dut, CMD_PING)
    assert st == 0
    magic, imem_sz, dmem_sz, _clk_hz = struct.unpack("<4sIII", data)
    assert magic == b"RVCR"
    assert imem_sz == 16384 and dmem_sz == 16384

    # 2. Flash real compiled RV32 crypto ELF (IMEM + DMEM rodata + DINIT)
    imem_chunks, dmem_chunks = split_elf_for_soc(elf_path)
    assert len(imem_chunks) >= 1 and len(dmem_chunks) >= 1

    for addr, payload in imem_chunks:
        st, _ = await uart_transact(dut, CMD_WRITE, flags=0, addr=addr, payload=payload)
        assert st == 0
        st, vdata = await uart_transact(dut, CMD_VERIFY, flags=0, addr=addr, length=len(payload))
        assert st == 0
        assert struct.unpack("<I", vdata)[0] == (zlib.crc32(payload) & 0xFFFF_FFFF)

    for addr, payload in dmem_chunks:
        st, _ = await uart_transact(dut, CMD_WRITE, flags=1, addr=addr, payload=payload)
        assert st == 0
        st, vdata = await uart_transact(dut, CMD_VERIFY, flags=1, addr=addr, length=len(payload))
        assert st == 0
        assert struct.unpack("<I", vdata)[0] == (zlib.crc32(payload) & 0xFFFF_FFFF)

    assert (await uart_transact(dut, CMD_RUN))[0] == STATUS_NO_PROG
    assert (await uart_transact(dut, CMD_FINALIZE, flags=1))[0] == 0

    # 3. Run #1 (S2 = 0): verify crypto, .data, LED, UART console drain, and 1-byte exit code 0x00
    st, _ = await uart_transact(dut, CMD_RUN)
    assert st == 0
    console1 = await uart_recv_until(dut, b"\r\n\x00")
    assert console1 == b"CRYPTO_OK BTN=0 LED=0000002A DATA=RESTORED TX_STALL_CHECK\r\n\x00", (
        f"Unexpected Run #1 output: {console1!r}"
    )

    # Verify bootloader automatically returned and latched exit_code=0
    st, sdata = await uart_transact(dut, CMD_STATUS)
    assert st == 0
    assert sdata[0] == 0x0F  # IMEM, DMEM, exit, and image finalization
    assert sdata[1] == 0x00

    # 4. Run #2 (S2 = 1, NO re-flash!): proves S2 debouncer MMIO + .data restoration via DINIT
    dut.btn_usr_i.value = 1
    for _ in range(20):
        await RisingEdge(dut.clk_i)

    st, _ = await uart_transact(dut, CMD_RUN)
    assert st == 0
    console2 = await uart_recv_until(dut, b"\r\n\x00")
    assert console2 == b"CRYPTO_OK BTN=1 LED=00000035 DATA=RESTORED TX_STALL_CHECK\r\n\x00", (
        f"Unexpected Run #2 output: {console2!r}"
    )

    dut.btn_usr_i.value = 0

    # 5. S1 Hard Reset -> cleanly resets SoC into Bootloader mode
    dut.btn_rst_i.value = 1
    for _ in range(20):
        await RisingEdge(dut.clk_i)
    dut.btn_rst_i.value = 0
    for _ in range(20):
        await RisingEdge(dut.clk_i)

    st, sdata = await uart_transact(dut, CMD_STATUS)
    assert st == 0
    assert sdata[0] == 0x00, f"Expected cleared status after S1 hard reset, got 0x{sdata[0]:02x}"

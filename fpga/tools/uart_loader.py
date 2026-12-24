#!/usr/bin/env python3
from __future__ import annotations

import argparse
import pathlib
import struct
import sys
import time
import zlib
from collections.abc import Callable

REQ_SYNC = b"\xAA\x55"
RSP_SYNC = b"\x55\xAA"

CMD_PING, CMD_STATUS, CMD_ERASE, CMD_WRITE = 0x01, 0x02, 0x03, 0x04
CMD_VERIFY, CMD_RUN, CMD_FINALIZE = 0x06, 0x07, 0x08

STATUS_OK, STATUS_CRC_ERR, STATUS_BAD_CMD = 0x00, 0x01, 0x02
STATUS_BAD_ADDR, STATUS_NO_PROG, STATUS_BAD_LEN = 0x03, 0x04, 0x05

STATUS_NAMES = {
    STATUS_OK: "OK",
    STATUS_CRC_ERR: "CRC_ERR",
    STATUS_BAD_CMD: "BAD_CMD",
    STATUS_BAD_ADDR: "BAD_ADDR",
    STATUS_NO_PROG: "NO_PROG",
    STATUS_BAD_LEN: "BAD_LEN",
}

IMEM_BASE = 0x0000_0000
DMEM_BASE = 0x2000_0000


class BootloaderError(RuntimeError):
    pass


def build_req(
    cmd: int, flags: int = 0, addr: int = 0, length: int = 0, payload: bytes = b"", *, bad_crc: bool = False
) -> bytes:
    body = struct.pack("<BBII", cmd, flags, addr, len(payload) if payload else length) + payload
    crc = (zlib.crc32(body) & 0xFFFF_FFFF) ^ int(bad_crc)
    return REQ_SYNC + body + struct.pack("<I", crc)


def verify_rsp(header: bytes, data: bytes, crc_raw: bytes) -> int:
    got = struct.unpack("<I", crc_raw)[0]
    exp = zlib.crc32(header + data) & 0xFFFF_FFFF
    if got != exp:
        raise RuntimeError(f"Response CRC mismatch: got=0x{got:08x} exp=0x{exp:08x}")
    return header[0]


def parse_elf32_segments(elf_path: pathlib.Path) -> list[tuple[int, bytes]]:
    raw = elf_path.read_bytes()
    if raw[:4] != b"\x7fELF" or raw[4:6] != b"\x01\x01":
        raise ValueError(f"{elf_path} is not a 32-bit little-endian ELF file")

    phoff = struct.unpack_from("<I", raw, 28)[0]
    phentsize, phnum = struct.unpack_from("<HH", raw, 42)
    segments: list[tuple[int, bytes]] = []
    for i in range(phnum):
        ptype, offset, _, paddr, filesz = struct.unpack_from("<IIIII", raw, phoff + i * phentsize)
        if ptype == 1 and filesz > 0:
            segments.append((paddr, raw[offset : offset + filesz]))
    return segments


def split_elf_for_soc(
    elf_path: pathlib.Path, imem_size: int = 16384, dmem_size: int = 16384
) -> tuple[list[tuple[int, bytes]], list[tuple[int, bytes]]]:
    imem, dmem = [], []
    for paddr, data in parse_elf32_segments(elf_path):
        end = paddr + len(data)
        if IMEM_BASE <= paddr and end <= IMEM_BASE + imem_size:
            imem.append((paddr - IMEM_BASE, data))
        elif DMEM_BASE <= paddr and end <= DMEM_BASE + dmem_size:
            dmem.append((paddr - DMEM_BASE, data))
        else:
            raise ValueError(f"ELF segment at 0x{paddr:08x} (size {len(data)}) does not fit in IMEM or DMEM")
    return imem, dmem


class SerialBootloader:
    def __init__(self, port: str, baud: int = 115200, timeout: float = 2.0):
        import serial  # type: ignore

        self.ser = serial.Serial(port=port, baudrate=baud, timeout=timeout)
        self.response_timeout = timeout

    def __enter__(self) -> SerialBootloader:
        return self

    def __exit__(self, *_: object) -> None:
        self.close()

    def close(self) -> None:
        self.ser.close()

    def _read_exact(self, n: int) -> bytes:
        buf = bytearray()
        while len(buf) < n:
            chunk = self.ser.read(n - len(buf))
            if not chunk:
                raise TimeoutError(f"UART timeout waiting for {n} bytes (got {len(buf)})")
            buf.extend(chunk)
        return bytes(buf)

    def transact(self, cmd: int, flags: int = 0, addr: int = 0, length: int = 0, payload: bytes = b"") -> tuple[int, bytes]:
        self.ser.reset_input_buffer()
        self.ser.write(build_req(cmd, flags=flags, addr=addr, length=length, payload=payload))
        self.ser.flush()

        sync = b""
        deadline = time.monotonic() + self.response_timeout
        while sync != RSP_SYNC:
            if time.monotonic() >= deadline:
                raise TimeoutError("UART timeout waiting for bootloader response sync")
            sync = (sync + self._read_exact(1))[-2:]

        header = self._read_exact(3)
        rsp_len = struct.unpack("<H", header[1:3])[0]
        data = self._read_exact(rsp_len) if rsp_len else b""
        return verify_rsp(header, data, self._read_exact(4)), data

    def _cmd(self, cmd: int, op: str, *, flags: int = 0, addr: int = 0, length: int = 0, payload: bytes = b"") -> bytes:
        status, data = self.transact(cmd, flags=flags, addr=addr, length=length, payload=payload)
        if status != STATUS_OK:
            raise BootloaderError(f"{op} failed: {STATUS_NAMES.get(status, f'0x{status:02x}')}")
        return data

    def ping(self) -> tuple[bytes, int, int, int]:
        return struct.unpack("<4sIII", self._cmd(CMD_PING, "PING"))

    def status(self) -> tuple[int, int]:
        flags, exit_code, _ = struct.unpack("<BBH", self._cmd(CMD_STATUS, "STATUS"))
        return flags, exit_code

    def erase(self, mask: int) -> None:
        self._cmd(CMD_ERASE, "ERASE", flags=mask)

    def verify(self, target: int, addr: int, length: int) -> int:
        return struct.unpack("<I", self._cmd(CMD_VERIFY, "VERIFY", flags=target, addr=addr, length=length))[0]

    def finalize(self, *, require_dmem: bool = False) -> None:
        self._cmd(CMD_FINALIZE, "FINALIZE", flags=int(require_dmem))

    def start_cpu(self) -> None:
        self._cmd(CMD_RUN, "RUN")

    def upload(
        self,
        imem_chunks: list[tuple[int, bytes]],
        dmem_chunks: list[tuple[int, bytes]],
        report: Callable[[str], None],
        *,
        finalize_image: bool = True,
    ) -> None:
        banks = ((0, "IMEM", imem_chunks), (1, "DMEM", dmem_chunks))
        for _, name, chunks in banks:
            if any(not payload for _, payload in chunks):
                raise BootloaderError(f"{name} upload contains an empty binary")

        for target, name, chunks in banks:
            for addr, payload in chunks:
                self._cmd(CMD_WRITE, f"WRITE {name}@0x{addr:x}", flags=target, addr=addr, payload=payload)
                expected = zlib.crc32(payload) & 0xFFFF_FFFF
                report(f"Wrote {name} @ 0x{addr:04X}: {len(payload)} bytes (CRC32=0x{expected:08X})")
                actual = self.verify(target, addr, len(payload))
                if actual != expected:
                    raise BootloaderError(f"VERIFY {name}@0x{addr:x}: got=0x{actual:08X} exp=0x{expected:08X}")
                report(f"Verified {name} @ 0x{addr:04X}: OK")

        if imem_chunks and finalize_image:
            self.finalize(require_dmem=bool(dmem_chunks))
            report("Image finalized.")

    def run_cpu(self, *, attach_console: bool = False) -> None:
        self.start_cpu()
        print("CPU started.")
        if attach_console:
            self.console()

    def console(self) -> None:
        print("--- UART Console (Ctrl+C to exit) ---")
        try:
            while True:
                if chunk := self.ser.read(64):
                    sys.stdout.write(chunk.decode("utf-8", errors="replace"))
                    sys.stdout.flush()
        except KeyboardInterrupt:
            print("\n--- Console closed ---")


def main() -> int:
    auto_int = lambda s: int(s, 0)
    parser = argparse.ArgumentParser(description="Tang Nano 20K RV32 Crypto UART Bootloader CLI")
    parser.add_argument("-p", "--port", required=True, help="Serial port (e.g. /dev/ttyUSB1)")
    parser.add_argument("-b", "--baud", type=int, default=115200, help="Baud rate (default: 115200)")
    sub = parser.add_subparsers(dest="cmd", required=True)

    sub.add_parser("ping", help="Query board magic, memory sizes, and clock frequency")
    sub.add_parser("status", help="Query memory validity, finalization, and last exit code")

    p_erase = sub.add_parser("erase", help="Zero-fill IMEM and/or DMEM")
    p_erase.add_argument("--imem", action="store_true")
    p_erase.add_argument("--dmem", action="store_true")
    p_erase.add_argument("--all", action="store_true")

    p_flash = sub.add_parser("flash", help="Upload ELF or raw IMEM/DMEM binaries")
    p_flash.add_argument("elf", nargs="?", type=pathlib.Path, help="RV32 ELF file")
    p_flash.add_argument("--imem-bin", type=pathlib.Path)
    p_flash.add_argument("--dmem-bin", type=pathlib.Path)
    p_flash.add_argument("--imem-addr", type=auto_int, default=0)
    p_flash.add_argument("--dmem-addr", type=auto_int, default=0)
    p_flash.add_argument("--verify", action="store_true", help="Compatibility option (flash always verifies)")
    p_flash.add_argument("--run", action="store_true", help="Start CPU after flashing")
    p_flash.add_argument("--console", action="store_true", help="Open console after starting CPU")

    p_verify = sub.add_parser("verify", help="Compute hardware CRC32 over BRAM range")
    p_verify.add_argument("--target", choices=("imem", "dmem"), required=True)
    p_verify.add_argument("--addr", type=auto_int, default=0)
    p_verify.add_argument("--len", type=auto_int, required=True)

    p_fin = sub.add_parser("finalize", help="Mark a separately verified image ready to run")
    p_fin.add_argument("--require-dmem", action="store_true")

    p_run = sub.add_parser("run", help="Start a finalized program")
    p_run.add_argument("--console", action="store_true")

    sub.add_parser("console", help="Attach serial console")

    args = parser.parse_args()
    try:
        with SerialBootloader(args.port, args.baud) as bl:
            match args.cmd:
                case "ping":
                    magic, imem_sz, dmem_sz, clk_hz = bl.ping()
                    print(f"Magic={magic.decode()} IMEM={imem_sz}B DMEM={dmem_sz}B CLK={clk_hz}Hz")
                case "status":
                    flags, code = bl.status()
                    print(f"IMEM valid={bool(flags & 1)} DMEM valid={bool(flags & 2)}")
                    print(f"Image finalized={bool(flags & 8)}")
                    print(f"EXIT valid={bool(flags & 4)} code=0x{code:02X} ({code})")
                case "erase":
                    mask = ((args.imem or args.all) * 1) | ((args.dmem or args.all) * 2) or 3
                    bl.erase(mask)
                    print(f"Erased mask=0x{mask:x}")
                case "flash":
                    imem_c, dmem_c = split_elf_for_soc(args.elf) if args.elf else ([], [])
                    if args.imem_bin:
                        imem_c.append((args.imem_addr, args.imem_bin.read_bytes()))
                    if args.dmem_bin:
                        dmem_c.append((args.dmem_addr, args.dmem_bin.read_bytes()))
                    if not imem_c and not dmem_c:
                        raise SystemExit("Specify an ELF file or --imem-bin / --dmem-bin")
                    if args.run and not imem_c:
                        raise SystemExit("--run requires an IMEM upload; finalize separately staged images before running")
                    bl.upload(imem_c, dmem_c, print)
                    if args.run:
                        bl.run_cpu(attach_console=args.console)
                case "verify":
                    print(f"CRC32 = 0x{bl.verify(0 if args.target == 'imem' else 1, args.addr, args.len):08X}")
                case "finalize":
                    bl.finalize(require_dmem=args.require_dmem)
                    print("Image finalized.")
                case "run":
                    bl.run_cpu(attach_console=args.console)
                case "console":
                    bl.console()
    except BootloaderError as exc:
        raise SystemExit(str(exc)) from exc
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

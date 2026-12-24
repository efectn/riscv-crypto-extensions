#!/usr/bin/env python3
from __future__ import annotations

import argparse
import codecs
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import threading
from collections.abc import Callable

from rich.text import Text
from serial.tools import list_ports
from textual import work
from textual.app import App, ComposeResult
from textual.containers import Horizontal, Vertical
from textual.screen import ModalScreen
from textual.widgets import Footer, Input, OptionList, RichLog, Static
from textual.widgets.option_list import Option

from uart_loader import SerialBootloader, split_elf_for_soc

ROOT = pathlib.Path(__file__).resolve().parents[2]
BOARD = "tangnano20k"
DEFAULT_ELF = ROOT / "build/fpga_fw/fpga_demo.elf"
CONSOLE_CONTROL = re.compile(r"[\x00-\x08\x0b-\x1f\x7f]")

MENU_ITEMS: list[tuple[str, str] | None] = [
    ("upload-run", "Upload & Run ELF    [dim][u][/dim]"),
    ("upload",     "Upload ELF"),
    ("run",        "Run CPU & Console   [dim][r][/dim]"),
    ("console",    "UART Console        [dim][c][/dim]"),
    ("ping",       "Ping Board          [dim][p][/dim]"),
    ("status",     "Board Status        [dim][s][/dim]"),
    None,
    ("verify",     "Verify CRC32"),
    ("write-raw",  "Write Raw BIN"),
    ("finalize",   "Finalize Image"),
    ("erase",      "Erase Memory"),
    None,
    ("build",      "Build Bitstream     [dim][b][/dim]"),
    ("prog-sram",  "Program SRAM        [dim][f][/dim]"),
    ("prog-flash", "Program SPI Flash"),
    ("timing",     "Open Timing Report"),
    None,
    ("set-port",   "Select Port / Baud"),
    ("set-elf",    "Select ELF Path"),
    ("set-fs",     "Select Bitstream"),
]


def latest_bitstream() -> pathlib.Path | None:
    return max(
        (p for p in ROOT.glob("build/gowin/run-*/impl/pnr/fpga_soc_top.fs") if p.is_file() and p.stat().st_size),
        key=lambda p: p.stat().st_mtime_ns,
        default=None,
    )


def flash_command(bitstream: pathlib.Path, persistent: bool) -> list[str]:
    return ["openFPGALoader", "-b", BOARD, "-f" if persistent else "-m", str(bitstream)]


def short_path(path: pathlib.Path | None) -> str:
    if path is None:
        return "none"
    try:
        return str(path.relative_to(ROOT))
    except ValueError:
        return str(path)


def require_file(path: pathlib.Path | None, label: str, suffix: str = "") -> pathlib.Path:
    if path is None:
        raise ValueError(f"Select a {label} file first.")
    resolved = path.expanduser().resolve()
    if not resolved.is_file():
        raise ValueError(f"{label} not found: {resolved}")
    if suffix and resolved.suffix.lower() != suffix:
        raise ValueError(f"{label} must be a {suffix} file.")
    return resolved


def parse_u32(text: str, label: str) -> int:
    val = int(text, 0)
    if not 0 <= val <= 0xFFFF_FFFF:
        raise ValueError(f"{label} must fit in unsigned 32-bit.")
    return val


class PromptModal(ModalScreen[str | None]):
    BINDINGS = [("escape", "dismiss(None)", "Cancel")]

    def __init__(self, title: str, *, default: str = "", choices: list[tuple[str, str]] | None = None):
        super().__init__()
        self.title_text, self.default, self.choices = title, default, choices

    def compose(self) -> ComposeResult:
        with Vertical(id="modal"):
            yield Static(self.title_text, id="modal-title")
            if self.choices is not None:
                yield OptionList(*(Option(lbl, id=val) for val, lbl in self.choices), id="modal-list")
            else:
                yield Input(value=self.default, id="modal-input")
            yield Static("[dim]Enter: confirm  ·  Esc: cancel[/dim]", id="modal-hint")

    def on_mount(self) -> None:
        if self.choices is not None:
            self.query_one("#modal-list", OptionList).focus()
        else:
            inp = self.query_one("#modal-input", Input)
            inp.focus()
            inp.cursor_position = len(inp.value)

    def on_input_submitted(self, event: Input.Submitted) -> None:
        self.dismiss(event.value.strip())

    def on_option_list_option_selected(self, event: OptionList.OptionSelected) -> None:
        self.dismiss(event.option.id)


class LoaderTUI(App):
    TITLE = "Tang Nano 20K"
    ENABLE_COMMAND_PALETTE = False
    CSS = """
    Screen { layout: vertical; background: $background; }
    #header { height: auto; padding: 0 1; border: round $foreground 28%; }
    #body { height: 1fr; }
    #menu { width: 32; height: 1fr; border: round $foreground 28%; background: transparent; }
    #menu:focus { border: round #5ea8ff; }
    #log { width: 1fr; height: 1fr; border: round $foreground 28%; padding: 0 1; background: transparent; }
    #log:focus { border: round #5ea8ff; }
    OptionList > .option-list--option-highlighted { background: #5ea8ff 22%; color: #5ea8ff; text-style: bold; }
    #status { height: 1; padding: 0 1; background: $surface; color: $foreground 80%; }
    Footer, FooterKey { background: transparent; }
    FooterKey .footer-key--key { color: #5ea8ff; background: transparent; text-style: bold; }
    FooterKey .footer-key--description { color: $foreground 70%; background: transparent; }
    PromptModal { align: center middle; }
    #modal { width: 68; max-width: 92%; height: auto; max-height: 80%; border: round #5ea8ff; padding: 1 2; background: $surface; }
    #modal-title { text-style: bold; color: #5ea8ff; margin-bottom: 1; }
    #modal-list { height: auto; max-height: 14; margin-bottom: 1; background: transparent; border: none; }
    #modal-input { margin-bottom: 1; border: tall $foreground 30%; }
    #modal-input:focus { border: tall #5ea8ff; }
    #modal-hint { height: 1; }
    """
    BINDINGS = [
        ("u", "run_action('upload-run')", "Upload&Run"),
        ("r", "run_action('run')", "Run"),
        ("c", "run_action('console')", "Console"),
        ("p", "run_action('ping')", "Ping"),
        ("s", "run_action('status')", "Status"),
        ("b", "run_action('build')", "Build"),
        ("f", "run_action('prog-sram')", "Flash SRAM"),
        ("l", "clear_log", "Clear"),
        ("escape", "stop_console", "Stop Console"),
        ("q", "quit_app", "Quit"),
    ]

    def __init__(self, port: str = "", baud: int = 115200):
        super().__init__()
        self.port, self.baud = port, baud
        self.elf: pathlib.Path | None = DEFAULT_ELF
        self.bitstream: pathlib.Path | None = latest_bitstream()
        self.board_info = self.image_info = self.console_buf = ""
        self.job: str | None = None
        self.console_stop = threading.Event()

    def compose(self) -> ComposeResult:
        yield Static(id="header")
        with Horizontal(id="body"):
            menu = OptionList(*(Option(lbl, id=aid) if item else None for item in MENU_ITEMS for aid, lbl in ([item] if item else [("", "")])), id="menu")
            menu.border_title = "Actions"
            yield menu
            log = RichLog(id="log", markup=True, wrap=True, max_lines=2000)
            log.border_title = "Output / UART Console"
            yield log
        yield Static("● Ready", id="status")
        yield Footer()

    def on_mount(self) -> None:
        if not self.port:
            ports = sorted(list_ports.comports())
            if len(ports) == 1:
                self.port = ports[0].device
        self.refresh_header()
        self.query_one("#menu", OptionList).focus()

    def refresh_header(self) -> None:
        port_s = f"[#5ea8ff]{self.port}[/#5ea8ff] @ {self.baud}" if self.port else "[dim]not selected[/dim]"
        line1 = f"[bold #5ea8ff]Tang Nano 20K[/bold #5ea8ff]  │  [bold]Port:[/bold] {port_s}  │  [bold]ELF:[/bold] {short_path(self.elf)}  │  [bold]FS:[/bold] {short_path(self.bitstream)}"
        extras = [x for x in (self.board_info, self.image_info) if x]
        self.query_one("#header", Static).update(line1 + ("\n[dim]" + "  │  ".join(extras) + "[/dim]" if extras else ""))

    def log_msg(self, text: str, markup: bool = True) -> None:
        self.query_one("#log", RichLog).write(text if markup else Text(text))

    def set_status(self, text: str) -> None:
        self.query_one("#status", Static).update(text)

    def action_clear_log(self) -> None:
        self.query_one("#log", RichLog).clear()

    def action_stop_console(self) -> None:
        if self.job:
            self.console_stop.set()

    def action_quit_app(self) -> None:
        if self.job:
            self.notify("Stop console (Esc) or wait for the current job first.", severity="warning")
        else:
            self.exit()

    def on_option_list_option_selected(self, event: OptionList.OptionSelected) -> None:
        if event.option_list.id == "menu" and event.option.id:
            self.action_run_action(event.option.id)

    async def ask(self, title: str, *, default: str = "", choices: list[tuple[str, str]] | None = None) -> str | None:
        return await self.push_screen_wait(PromptModal(title, default=default, choices=choices))

    @work
    async def action_run_action(self, action: str) -> None:
        if self.job:
            self.notify("Operation in progress (press Esc to leave console).", severity="warning")
            return
        try:
            match action:
                case "ping" | "status" | "upload" | "upload-run" | "run" | "console":
                    elf = require_file(self.elf, "ELF", ".elf") if action in {"upload", "upload-run"} else None
                    self.run_job(action.replace("-", " ").title(), lambda: self.uart_op(action, elf))
                case "verify":
                    if not (bank_s := await self.ask("Verify which bank?", choices=[("0", "IMEM"), ("1", "DMEM")])):
                        return
                    if not (spec := await self.ask("Address and Length (e.g. 0x0 0x100):", default="0x0 0x100")):
                        return
                    parts = spec.split()
                    bank, addr = int(bank_s), parse_u32(parts[0], "Address")
                    length = parse_u32(parts[1], "Length") if len(parts) > 1 else 0x100
                    name = "IMEM" if bank == 0 else "DMEM"
                    self.run_job("Verify CRC", lambda: self.with_bl(lambda d: self.call_from_thread(self.log_msg, f"[#5ea8ff]{name} CRC32 = 0x{d.verify(bank, addr, length):08X}[/#5ea8ff]")))
                case "write-raw":
                    if not (bank_s := await self.ask("Write raw BIN to which bank?", choices=[("0", "IMEM"), ("1", "DMEM")])):
                        return
                    if not (spec := await self.ask("Address and BIN path (e.g. 0x0 path/to/file.bin):")):
                        return
                    addr_s, raw_s = spec.split(None, 1)
                    addr, data = parse_u32(addr_s, "Address"), require_file(pathlib.Path(raw_s), "Raw BIN").read_bytes()
                    chunks = ([(addr, data)], []) if int(bank_s) == 0 else ([], [(addr, data)])
                    self.run_job("Write Raw BIN", lambda: self.with_bl(lambda d: d.upload(*chunks, lambda m: self.call_from_thread(self.log_msg, m, False), finalize_image=False)))
                case "finalize":
                    if (v := await self.ask("Finalize image?", choices=[("0", "IMEM only"), ("1", "Require valid DMEM")])) is not None:
                        self.run_job("Finalize", lambda: self.with_bl(lambda d: (d.finalize(require_dmem=v == "1"), self.call_from_thread(self.log_msg, "[#5ea8ff]Image finalized.[/#5ea8ff]"))))
                case "erase":
                    if v := await self.ask("Erase memory on board?", choices=[("1", "Erase IMEM"), ("2", "Erase DMEM"), ("3", "Erase IMEM + DMEM")]):
                        self.run_job("Erase", lambda: self.with_bl(lambda d: (d.erase(int(v)), self.call_from_thread(self.log_msg, "[#5ea8ff]Memory erased.[/#5ea8ff]"))))
                case "build":
                    self.run_job("Gowin build", lambda: self.run_cmd([sys.executable, str(ROOT / "fpga/tools/build_gowin.py")]))
                case "prog-sram" | "prog-flash":
                    bs = require_file(self.bitstream, "Bitstream", ".fs")
                    if not shutil.which("openFPGALoader"):
                        raise ValueError("openFPGALoader not found in PATH.")
                    persistent = action == "prog-flash"
                    if persistent and await self.ask(f"Overwrite SPI Flash with {bs.name}?", choices=[("yes", "Yes, write SPI Flash"), ("no", "Cancel")]) != "yes":
                        return
                    self.run_job("Program SPI Flash" if persistent else "Program SRAM", lambda: self.program_fpga(bs, persistent))
                case "timing":
                    report = require_file(self.bitstream, "Bitstream", ".fs").with_suffix(".tr.html")
                    if not report.is_file():
                        raise ValueError(f"Timing report not found: {report}")
                    self.open_url(report.as_uri())
                    self.log_msg(f"[#5ea8ff]Opened timing report:[/#5ea8ff] {report}")
                case "set-port":
                    ports = sorted(list_ports.comports())
                    choices = [(p.device, f"{p.device}  ({p.description})") for p in ports] + [
                        ("__manual__", "Enter port manually..."),
                        ("__baud__", f"Change baud rate ({self.baud})"),
                    ]
                    if not (val := await self.ask("Select serial port:", choices=choices)):
                        return
                    if val == "__baud__":
                        if raw := await self.ask("Baud rate:", default=str(self.baud)):
                            baud = parse_u32(raw, "Baud")
                            if baud <= 0:
                                raise ValueError("Baud must be positive.")
                            self.baud = baud
                    else:
                        port = await self.ask("Serial device path:", default=self.port) if val == "__manual__" else val
                        if port:
                            self.port, self.board_info, self.image_info = port, "", ""
                    self.refresh_header()
                case "set-elf":
                    if val := await self.ask("ELF file path:", default=str(self.elf or DEFAULT_ELF)):
                        self.elf = pathlib.Path(val).expanduser()
                        self.refresh_header()
                case "set-fs":
                    if val := await self.ask("Bitstream (.fs) path:", default=str(self.bitstream or ROOT)):
                        self.bitstream = pathlib.Path(val).expanduser()
                        self.refresh_header()
        except (OSError, ValueError) as exc:
            self.log_msg(f"[bold]Error:[/bold] {exc}")

    def with_bl(self, fn: Callable[[SerialBootloader], None]) -> None:
        if not self.port:
            raise ValueError("Select a serial port first.")
        with SerialBootloader(self.port, self.baud) as device:
            fn(device)

    def uart_op(self, action: str, elf: pathlib.Path | None) -> None:
        def op(device: SerialBootloader) -> None:
            match action:
                case "ping":
                    magic, imem, dmem, clk = device.ping()
                    self.board_info = f"{magic.decode(errors='replace')} · IMEM {imem}B · DMEM {dmem}B · {clk / 1e6:g}MHz"
                    self.call_from_thread(self.refresh_header)
                    self.call_from_thread(self.log_msg, f"[#5ea8ff]PING:[/#5ea8ff] {self.board_info}")
                case "status":
                    flags, code = device.status()
                    self.image_info = f"IMEM {'ok' if flags & 1 else 'empty'} · DMEM {'ok' if flags & 2 else 'empty'} · {'finalized' if flags & 8 else 'open'} · {f'EXIT={code}' if flags & 4 else 'no exit'}"
                    self.call_from_thread(self.refresh_header)
                    self.call_from_thread(self.log_msg, f"[#5ea8ff]STATUS:[/#5ea8ff] {self.image_info}")
                case "upload" | "upload-run":
                    assert elf is not None
                    imem_c, dmem_c = split_elf_for_soc(elf)
                    if not imem_c:
                        raise ValueError("ELF must contain an IMEM segment.")
                    self.image_info = ""
                    self.call_from_thread(self.refresh_header)
                    device.upload(imem_c, dmem_c, lambda m: self.call_from_thread(self.log_msg, m, False))
                    if action == "upload-run":
                        device.start_cpu()
                        self.call_from_thread(self.log_msg, "[#5ea8ff]CPU started.[/#5ea8ff]")
                        self.stream_console(device)
                case "run":
                    device.start_cpu()
                    self.call_from_thread(self.log_msg, "[#5ea8ff]CPU started.[/#5ea8ff]")
                    self.stream_console(device)
                case "console":
                    self.stream_console(device)

        self.with_bl(op)

    def program_fpga(self, bitstream: pathlib.Path, persistent: bool) -> None:
        self.run_cmd(flash_command(bitstream, persistent))
        self.board_info, self.image_info = "FPGA programmed (run Ping)", ""
        self.call_from_thread(self.refresh_header)

    def run_cmd(self, cmd: list[str]) -> None:
        self.call_from_thread(self.log_msg, f"[dim]$ {' '.join(cmd)}[/dim]")
        with subprocess.Popen(cmd, cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace") as proc:
            assert proc.stdout is not None
            for line in proc.stdout:
                if clean := line.rstrip():
                    self.call_from_thread(self.log_msg, clean, False)
                if line.startswith("Bitstream: "):
                    self.bitstream = pathlib.Path(line.removeprefix("Bitstream: ").strip())
                    self.call_from_thread(self.refresh_header)
            if proc.wait():
                raise RuntimeError(f"{pathlib.Path(cmd[0]).name} exited with status {proc.returncode}.")

    def stream_console(self, device: SerialBootloader) -> None:
        self.call_from_thread(self.set_status, "● UART Console active — press Esc to stop")
        self.call_from_thread(self.log_msg, "[bold #5ea8ff]── UART Console (Esc to stop) ──[/bold #5ea8ff]")
        decoder = codecs.getincrementaldecoder("utf-8")(errors="replace")
        device.ser.timeout = 0.1
        while not self.console_stop.is_set():
            if chunk := device.ser.read(min(4096, max(1, device.ser.in_waiting))):
                if text := CONSOLE_CONTROL.sub("", decoder.decode(chunk)):
                    self.call_from_thread(self.append_console, text)
        self.call_from_thread(self.flush_console)
        self.call_from_thread(self.log_msg, "[dim]── Console closed ──[/dim]")

    def append_console(self, text: str) -> None:
        *lines, self.console_buf = (self.console_buf + text).split("\n")
        for line in lines:
            self.log_msg(line, markup=False)
        self.console_buf = self.console_buf[-4096:]

    def flush_console(self) -> None:
        if self.console_buf:
            self.log_msg(self.console_buf, markup=False)
            self.console_buf = ""

    @work(thread=True)
    def run_job(self, name: str, operation: Callable[[], None]) -> None:
        self.job = name
        self.console_stop.clear()
        self.call_from_thread(self.set_status, f"● {name}…")
        try:
            operation()
            error = None
        except (OSError, RuntimeError, ValueError, struct.error) as exc:
            error = str(exc)
        self.call_from_thread(self.finish_job, name, error)

    def finish_job(self, name: str, error: str | None) -> None:
        self.job = None
        self.flush_console()
        if error:
            self.set_status(f"✖ {name} failed")
            self.log_msg(f"[bold]{name} failed:[/bold] {error}")
        else:
            self.set_status(f"✔ {name} done")


def main() -> None:
    parser = argparse.ArgumentParser(description="Tang Nano 20K FPGA & UART Bootloader TUI")
    parser.add_argument("-p", "--port", default="", help="Preselect a serial port")
    parser.add_argument("-b", "--baud", type=int, default=115200, help="Preselect a baud rate")
    args = parser.parse_args()
    LoaderTUI(args.port, args.baud).run()


if __name__ == "__main__":
    main()

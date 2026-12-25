# AGENTS.md — RISC-V Scalar Cryptography Extension (RV32)

Repository context and working rules for coding agents. Run commands from the repository root unless stated otherwise.

## Project Goal and Current Scope

Implement the **RISC-V Scalar Cryptography Extension (RV32)** in SystemVerilog as a coprocessor to **CV32E40X**, connected through **CV-X-IF**. Verify instruction semantics with Cocotb and ACT4 tests against Sail, then evaluate algorithms and application workloads on the integrated Verilator model.

- Current architecture: RV32, seven functional units, multi-outstanding across distinct and same functional units (same-unit pipelining, configurable in-order metadata/commit queue, default `QUEUE_DEPTH=2`, up to 2 in-flight instructions per unit with 1 instr/cycle sustained throughput), plus a standalone **Tang Nano 20K FPGA SoC** (`fpga/`) with BRAMs, OBI interconnect, MMIO, and hardware UART bootloader.
- Existing workloads: instruction stream microbenchmarks, standalone algorithms (AES, SHA-256, SHA-512, SM3, SM4, ChaCha20), **BearSSL**, **Mbed TLS 4.3 / TF-PSA-Crypto**, **wolfSSL / wolfCrypt**, **wolfBoot**, and **MCUboot**, sharing common RV32 `Zkn` (`tb/benchmarks/common/rv32_zkn/`) and `Zks` (`tb/benchmarks/common/rv32_zks/`) cores.
- Future work includes `Zkr`, CVA6, and RV64. Do not assume these features exist.
- Treat executable RTL, Makefile recipes, and runner scripts as the source of truth for current behavior. README roadmap items and command descriptions can lag behind implementation.

## Working Rules and Change Boundaries

- **Write RTL that a human can review.** Treat readability as a requirement in new and modified RTL. Follow the naming and FSM conventions below so a reviewer can trace the hardware directly from the source.
- Inspect affected RTL, tests, and build recipes before editing. Preserve unrelated local changes, including staged changes and untracked project files.
- Keep changes focused on the requested behavior; do not bundle unrelated refactors or dependency updates.
- Git submodules: CV32E40X (`rtl/cv32e40x`), ACT4 (`tb/integration/act4/riscv-arch-tests`), BearSSL (`tb/benchmarks/bearssl/bearssl`), Mbed TLS (`tb/benchmarks/mbedtls/mbedtls`, including nested `tf-psa-crypto` and `framework`), wolfSSL (`tb/benchmarks/wolfssl/wolfssl`), wolfBoot (`tb/benchmarks/wolfboot/wolfboot`), and MCUboot (`tb/benchmarks/mcuboot/mcuboot`). Prefer changes in local wrappers, configuration, adapters, and harnesses; modify upstream submodules only when required and explain why.
- **Reuse the shared RV32 `Zkn` & `Zks` cores (`tb/benchmarks/common/rv32_zkn/`, `rv32_zks/`):** Keep all library-independent RV32 scalar crypto math and RISC-V intrinsics there. Library adapters (`bearssl/crypto/`, `mbedtls/crypto/`, `wolfssl/crypto/`, and future integrations) must stay thin API/vtable/callback wrappers with no duplicated crypto math.
- **Keep `AGENTS.md` updated:** Whenever a task introduces significant architectural changes, new submodules/workloads, new Make targets, shared libraries, protocol/memory-layout updates, or changed verification workflows, update the relevant sections in the same change with verified, concrete facts.
- Keep generated ELF, VMEM, maps, logs, and simulator builds under `build/`. Cocotb waveforms go under `waves/`. The standalone simulator defaults to `waveform.vcd` in its working directory. Do not commit generated outputs.
- Preserve benchmark attribution and licenses (`tb/benchmarks/README.md`, `tb/benchmarks/LICENSE`).
- When changing commands, instructions, memory layout, or output protocols, update corresponding docs and consumers in the same change.
- Report what changed, which checks actually ran, and any failures or missing dependencies. Distinguish builds, smoke tests, ACT4, and application tests accurately.

## Repository Map

| Path | Purpose |
| --- | --- |
| `rtl/common/rv32_crypto_pkg.sv` | Operation enums, unit indices, widths, and FSM definitions |
| `rtl/common/rv32_utils_pkg.sv` | Shared RTL helper functions |
| `rtl/common/fifo_ctrl.sv` | Circular synchronous FIFO slot control with one-hot head/tail and per-slot occupancy |
| `rtl/units/` | Seven functional units; AES/SM4/CLMUL backends & helpers in `misc/` |
| `rtl/crypto_decoder.sv` | Instruction legality, operation, operand fields, auxiliary values, and unit selection |
| `rtl/crypto_issue_queue.sv` | In-order instruction metadata and commit/kill tracking |
| `rtl/crypto_controller.sv` | Issue, dispatch, lazy-kill drain, and result handshakes |
| `rtl/crypto_datapath.sv` | Operand staging, dispatch, unit wiring, and result selection |
| `rtl/crypto_coprocessor.sv` | Decoder/controller/datapath integration |
| `rtl/cv32e40x_top.sv` | Core configuration and CV-X-IF integration |
| `sim_model/` | C++ simulator (`main.cpp`), bare-metal startup (`crt0.S`), and linker script (`linker.ld`) |
| `tb/examples/` | Small firmware examples, including `add.c` and `crypto_smoke.c` |
| `tb/cocotb/` | Unit and coprocessor tests with Python reference models and `run.py` |
| `tb/integration/act4/` | ACT4 runner (`run.py`) and its separate runtime/linker configuration under `config/` |
| `tb/benchmarks/common/` | Shared runner (`runner_common.py`), `benchmark_cases.json`, KAT vectors, TLS ring buffer, and shared `rv32_zkn/` + `rv32_zks/` cores |
| `tb/benchmarks/algorithms/` | Standalone algorithm implementations, vectors, runner, and shared `common/bench.{c,h}` |
| `tb/benchmarks/instructions/` | RV32 assembly instruction streams and bare-metal performance harness |
| `tb/benchmarks/bearssl/` | BearSSL `crypto/` thin vtable adapters, `harness/` tests/benchmarks/TLS 1.2 + RSA-1024 fixtures |
| `tb/benchmarks/mbedtls/` | Mbed TLS 4.3 `config/`, `crypto/` thin builtin adapters, `harness/` tests/benchmarks/TLS 1.2 & 1.3 |
| `tb/benchmarks/wolfssl/` | wolfSSL `config/`, `crypto/` (`wolfcrypt_rv32_cb.c`, local SM3/SM4), `harness/` tests/benchmarks/TLS/DTLS |
| `tb/benchmarks/wolfboot/` | wolfBoot `config/`, `hal/` (`.bss` flash HAL), `harness/` (`gen_boot_images.py`, security tests, OTA benchmarks) |
| `tb/benchmarks/mcuboot/` | MCUboot `config/` (incl. PSA `aes_kw.h`), `hal/` (`.bss` flash + power-fail HAL), `harness/` (`gen_mcuboot_images.py`, tests, benchmarks) |
| `.github/` | Composite env action (`setup-rv32-env`), `ci-tests.yml`, `ci-benchmarks.yml`, and CI/Pages scripts (`.github/scripts/`) |
| `docs/dashboard/` | Static HTML/JS template for the GitHub Pages benchmark dashboard |
| `fpga/` | Tang Nano 20K SoC RTL (`rtl/`, `rtl/uart/`), Gowin constraints (`gowin/`), firmware (`firmware/`), Cocotb tests (`tb/`), and host tools (`tools/build_gowin.py`, `uart_loader.py`, `uart_loader_tui.py`) |
| `synth/` | `run_yosys.py` (`sv2v` + Yosys FPGA synthesis/timing) and FPGA core/clock-gate wrappers |
| `Makefile` | Test, simulator, firmware, compliance, synthesis, and benchmark entry points |

## Implemented ISA Extensions

All instructions are decoded in `rtl/crypto_decoder.sv`.

| Extension | Instructions | Unit |
| --- | --- | --- |
| `Zbkb` | `rol`, `ror`, `rori`, `andn`, `orn`, `xnor`, `pack`, `packh`, `brev8`, `rev8`, `zip`, `unzip` | `bitmap_unit.sv` |
| `Zbkc` | `clmul`, `clmulh` | `clmul_unit.sv` |
| `Zbkx` | `xperm4`, `xperm8` | `xperm_unit.sv` |
| `Zknd` / `Zkne` | `aes32dsi`, `aes32dsmi`, `aes32esi`, `aes32esmi` | `aes_crypto_unit.sv` |
| `Zknh` | `sha256sig0/1`, `sha256sum0/1`, `sha512sig0h/l`, `sha512sig1h/l`, `sha512sum0r/1r` | `nist_hash_unit.sv` |
| `Zksed` | `sm4ed`, `sm4ks` | `shangmi_crypto_unit.sv` |
| `Zksh` | `sm3p0`, `sm3p1` | `shangmi_hash_unit.sv` |

`Zkr` is planned for later FPGA work. Functional tests alone do not establish `Zkt` compliance; preserve operand-independent execution timing when optimizing crypto units.

## Architecture and Protocol Contracts

### Core and controller

- `rtl/cv32e40x_top.sv` instantiates `cv32e40x_core` with `M_EXT=M`, `A_EXT=A_NONE`, `B_EXT=B_NONE`, `X_EXT=1`, and `NUM_MHPMCOUNTERS=1` (exposing `CRYPTO_QUEUE_DEPTH`, default `2`); boot address is `0x100`, initial trap-vector address is `0x0`.
- `crypto_issue_queue` tracks in-flight instructions in a parameterizable in-order metadata/commit FIFO (`QUEUE_DEPTH`, default `2`). Each entry stores `(x_id, rd, unit_sel, committed, killed)`, with per-slot occupancy tracked by `fifo_ctrl`. A legal issue not immediately killed dispatches speculatively to the selected unit and pushes an entry (`committed` is set on same-cycle or delayed associative non-kill commit).
- **Multi-outstanding with same-unit pipelining:** Multiple instructions targeting distinct or identical units may execute concurrently (up to 2 in-flight per unit, 1 instr/cycle sustained throughput). `crypto_datapath` exposes per-unit backpressure (`unit_ready_o`) from the 2-cycle units' elastic `ready_o = (state_q == IDLE) || output_ready` and the backpressure-aware shared staging register (`reg_stage_ready`) feeding the 4 single-cycle units. With reset released, `issue_ready_o` is high when the instruction is illegal (rejected without allocating a slot) or when the FIFO has space (including a same-cycle pop) and the target unit's `unit_ready_i` is high.
- Results retire strictly in issue order from the FIFO head (`retire_unit_sel_o` selects the head unit directly without an output data FIFO). AES, SM4, and CLMUL use a two-state elastic pipeline (`IDLE`, `STAGE1`, plus output register); the four single-cycle units share a backpressure-aware 1-cycle input latch (`reg_*_q` with `reg_unit_sel_q` and `reg_stage_ready`) in `crypto_datapath.sv` for 2-cycle aligned latency, 2-deep same-unit pipelining, and `fmax`.

### CV-X-IF and unit handshakes

Preserve these invariants when changing controller, datapath, or unit timing:

- Accept issue only on `issue_valid_i && issue_ready_o` with legal decode. Unsupported encodings must not dispatch a unit or produce a writeback.
- Retain `x_id`, `rd`, and `unit_sel` in the in-order FIFO until the instruction retires or is killed by `commit_kill_i`.
- A matching non-killed commit authorizes retirement (`entries_q[slot].committed`). `result_valid_o` and `consumer_ready_o` are gated by the registered head commit bit. Unmatched commit IDs leave all in-flight entries untouched.
- A matching `commit_kill_i` on the issue cycle discards that instruction without dispatching or pushing. A matching `commit_kill_i` for an uncommitted in-flight entry marks that slot `killed` (lazy kill, without flushing the unit); when a killed entry reaches the FIFO head, `result_valid_o` and `result_we_o` stay deasserted while `consumer_ready_o` drains and discards its result as soon as `result_valid_i` asserts, preserving older/younger in-flight instructions in the same unit. A killed slot cannot match a later commit, so its ID can be reused while draining.
- `dispatch_o` / `dispatch_i` starts the selected unit on the issue edge. Result selection and consumption use `retire_unit_sel_o` (FIFO head's unit) even when a new instruction dispatches on the retiring edge.
- Unit requests transfer on `valid_i && ready_o`; unit results on `valid_o && ready_i`; XIF results on `result_valid_o && result_ready_i`.
- While a valid head result is stalled, keep `result_data_o`, `result_rd_o`, `result_id_o`, and `result_we_o` stable. Other units may finish and hold their `result_o` until reaching the FIFO head.
- Active-low reset clears pending work and result validity; pre-reset results must not appear afterward.
- The decoder drives one-hot `unit_sel` directly (all zeros on illegal decode). Keep package unit indices and datapath ordering consistent.
- `rori` takes its shift amount from the encoded `rs2` field, not the register operand. AES32/SM4 use `aux[1:0]` for byte selection; rotation amounts require five bits.

### FPGA SoC (Tang Nano 20K)

- **Top-level (`fpga/rtl/fpga_soc_top.sv`):** Integrates `cv32e40x_top` (instantiated without parameter overrides so `sv2v` preserves CV-X-IF bindings), `soc_bus_interconnect`, `uart_core`, `uart_bootloader`, two 16 KiB `bram_sp` banks, and two `gpio_debounce` blocks (`S1` hard reset -> `sys_rst_n`, `S2` -> MMIO `GPIO_BTN`). With `-DGOWIN_RPLL` (set by `build_gowin.py`), instantiates GW2AR-18 `rPLL` (`27 MHz -> 33.75 MHz`, `CLK_FREQ_HZ=33_750_000`) and gates `por_rst_n` on `pll_lock`. `cpu_rst_n = sys_rst_n && cpu_run` holds the CPU and OBI interconnect in reset whenever `cpu_run == 0`. `cpu_run` muxes IMEM/DMEM and the 6 active-low LEDs; `uart_to_cpu` muxes UART separately so `ST_EXIT_DRAIN` can finish flushing CPU TX bytes after `cpu_run` drops.
- **Memories & OBI interconnect (`fpga/rtl/bram_sp.sv`, `fpga/rtl/soc_bus_interconnect.sv`):** Separate 16 KiB single-port synchronous BRAMs (`4096 × 32`, 4 byte lanes) for **IMEM** (`0x0000_0000`, CPU fetch-only) and **DMEM** (`0x2000_0000`, top 2 KiB `0x2000_3800` `DINIT` reserved by `fpga/firmware/fpga_linker.ld` to restore `.data` across re-runs). `soc_bus_interconnect` routes CPU OBI `instr`/`data` requests to IMEM, DMEM, or a 256 B MMIO window at `0x1000_0000` (`0x00` `SYS_EXIT`, `0x04` `UART_TXDATA` with TX FIFO `data_gnt` stall, `0x08` `UART_RXDATA` pop-on-read `{valid, 23'd0, byte}`, `0x0C` `UART_STATUS` with sticky overrun/framing bits `[3:4]`, `0x10` `GPIO_LED`, `0x14` `GPIO_BTN`), flagging out-of-range bus errors and registering MMIO read data/source (`mmio_read_data_q`, `response_from_mmio_q`) to align with 1-cycle BRAM latency. While `cpu_run == 0`, the bootloader bypasses `soc_bus_interconnect` and drives IMEM/DMEM directly.
- **UART & hardware bootloader (`fpga/rtl/uart/`, `fpga/rtl/crc32.sv`, `fpga/rtl/uart_bootloader.sv`):** 115200 8N1 UART with fractional `16×` baud generator, 3-sample majority RX voting (waits for line high after bad stop bit), and 32 B FWFT TX/RX FIFOs (full RX FIFO accepts a new byte on same-edge pop). The 18-state bootloader FSM uses IEEE 802.3 CRC-32 framing (`AA 55` req / `55 AA` rsp), 250 ms partial-frame RX timeout (`RX_TIMEOUT_CYCLES`), and commands `PING`, `STATUS`, `ERASE`, `WRITE`, `VERIFY`, `FINALIZE`, `RUN`. A nonempty `WRITE` streams bytes straight to BRAM while clearing finalization and bank validity, restoring validity only on a matching request CRC; an empty `WRITE` returns `BAD_LEN` (`0x05`). `FINALIZE` (`0x08`) requires valid IMEM (and valid DMEM if flag bit 0 is set) and survives `SYS_EXIT` until cleared by writes, erase, or reset; `RUN` requires finalization (`STATUS` bit 3).

### RTL and test conventions

- Use names that explain what a signal or state does. For example, `ST_RX_REQUEST_HEADER` says which direction and frame phase are active. Name protocol offsets, field boundaries, and terminal counts with `localparam` constants such as `REQ_HEADER_LAST` and `CRC_LAST`. Give overloaded fields command-specific aliases such as `target_is_dmem` and `erase_imem_requested`. Use separate counters for independent roles such as RX and TX.
- For new or substantially rewritten protocol FSMs, use the two-process structure in `fpga/rtl/uart_bootloader.sv`. In one `always_comb`, default each next-value register to its current value and give outputs explicit defaults. Keep each state's outputs, register updates, and transitions together in its `case` branch. Use `_q` for current values and `_d` for next values. The `always_ff` handles reset and copies `_d` into `_q`; state decoding belongs in the combinational block.
- Follow surrounding SystemVerilog style: `logic`, `always_ff`, `always_comb`, nonblocking sequential assignments, explicit combinational defaults; avoid inferred latches, accidental signed arithmetic, or width truncation.
- Keep scope RV32 unless explicitly extending it; existing width parameters do not imply RV64 support.
- Model 32-bit wrapping explicitly in Python references (`u32()` from `tb/cocotb/utils.py` or equivalent masking).
- Use independent reference calculations and KAT vectors; never change expected values merely to match RTL output.
- For behavioral fixes, add a focused regression (edge operands, illegal encodings, reset, stalls). Keep random tests reproducible with recorded seeds.

## Environment and Setup

| Workflow | Dependencies |
| --- | --- |
| Cocotb tests | GNU Make, Python 3, Cocotb (`cocotb-config`), Verilator, host C++ toolchain |
| Integrated simulator | GNU Make, Verilator, host C++ toolchain, initialized `rtl/cv32e40x` submodule |
| Firmware / benchmarks | Integrated simulator + RV32-capable bare-metal GCC/binutils (benchmarks also need target libc and libgcc) |
| ACT4 | Integrated simulator, cross toolchain, `riscv-arch-tests` submodule, Sail 0.16 (auto-install needs GitHub access and `tar`) |
| Library / bootloader suites | Firmware/benchmark tools + initialized recursive submodules (`bearssl`, `mbedtls` + `tf-psa-crypto`/`framework`, `wolfssl`, `wolfboot`, `mcuboot`) and Python 3 |
| FPGA synthesis | `sv2v`, Yosys, Python 3 |
| Waveforms | GTKWave (optional) |

- Reference environment: **Verilator 5.054**, **Cocotb 2.0.0** (tests use Cocotb 2 APIs such as `Timer(..., unit="ns")`), **riscv64-elf-gcc 16.2.0**.
- Initialize submodules with `git submodule update --init --recursive`; list Make targets with `make help`.
- Default cross-tool prefix: `riscv64-elf-` (`-mabi=ilp32`). To override for both Make and Python runners, **export** `CROSS_COMPILE` (e.g., `export CROSS_COMPILE=riscv32-unknown-elf-`).
- ACT4 resolves `SAIL`, `sail_riscv_sim` on `PATH`, or `build/tools/sail/bin/sail_riscv_sim` in that order, and auto-downloads Sail 0.16 on Linux x86-64 into `build/tools/sail` if missing.
- `VERILATOR_JOBS` controls parallel jobs for `cv32e40x-build`.

## Firmware and Simulation

### Build flags

Algorithm benchmark builds use:

```text
Reference: -march=rv32im_zicsr
Crypto:    -march=rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh_zksed_zksh
Common:    -mabi=ilp32 -mstrict-align -O2 -ffreestanding -fno-pic -fno-pie
           -msmall-data-limit=0 -ffunction-sections -fdata-sections
Link:      -nostdlib -nostartfiles -static -Wl,--gc-sections ... -lc -lgcc
```

- ChaCha20 uses `rv32im_zicsr_zbkb`; BearSSL, Mbed TLS, wolfBoot, and MCUboot crypto variants use `Zkn` (`rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh`); wolfSSL uses full `Zkn`+`Zks`. Inspect each runner for exact flags.
- `_zicsr` is required for benchmark CSR instructions; firmware builds omit the compressed `c` extension.
- `<riscv_crypto.h>` and `<riscv_bitmanip.h>` intrinsics come from the toolchain; verify emitted instructions with `objdump` when changing toolchains or flags.
- Generic `make firmware` uses its own `FW_ARCH` / `FW_FLAGS` (omits `_zicsr`, `-mstrict-align`, and `-lc -lgcc`); override `FW_ARCH` for CSR-using examples.
- Convert ELF to word-oriented VMEM with `objcopy -O verilog --verilog-data-width=4` (`@` addresses are word indices, not byte addresses).

### Runtime and memory model

- Simulator: `build/cv32e40x/Vcv32e40x_top <trace_enable> <program.vmem> <mem_size> <max_cycle> [trace_file]`. Run from the repository root so default AES/SM4 BRAM T-box `.hex` paths resolve.
- Numeric CLI args use `atoi`: pass `MEM_SIZE` and `MAX_CYCLE` in **decimal**.
- Ideal memory model: grants always asserted, zero errors, 1-cycle response latency (not an FPGA memory/cache model).
- Memory helpers align addresses down to 4 bytes (stores use byte enables); this is not general unaligned C access support—keep accesses aligned and preserve `-mstrict-align`.
- MMIO: writing `0x10000000` exits with `wdata & 0xFF`; writing `0x10000004` prints `wdata & 0xFF` to stdout.
- `sim_model/crt0.S` sets `gp`/`sp`, clears `.bss`, calls `main`, and writes its return value to exit MMIO. Unexpected traps exit with status **100**.
- `sim_model/linker.ld` places `.vectors` at `0x0` and `.text` at `0x100`. RAM size comes from `-Wl,--defsym=__memory_size=<bytes>` (Makefile default: **65536**). Stack reservation is **4 KiB** at top of RAM (linker checks static-data overlap only, not runtime stack overflow—keep large buffers/contexts static, avoid VLAs and deep recursion).
- Linker and simulator RAM sizes must match. Benchmark runners set their own sizes; Makefile `MEM_SIZE` does not override Python constants.
- ACT4 uses its own linker/runtime under `tb/integration/act4/config/`.

### Useful commands

```sh
make cv32e40x-build
make firmware-run APP=tb/examples/add.c
make firmware-run APP=tb/examples/crypto_smoke.c MAX_CYCLE=100000
make cv32e40x-run VMEM=build/firmware/crypto_smoke.vmem MEM_SIZE=65536 MAX_CYCLE=100000 TRACE=1
```

`APP` accepts `.c`, `.S`, or `.s`. `make firmware` only builds ELF/VMEM; `firmware-run` also builds/runs the simulator. `TRACE=1` writes `waveform.vcd` in the working directory.

## Verification Workflow

### Select checks by change

Start with the narrowest relevant check, then run integration checks below. Re-run after fixes. Doc-only changes only require checking commands and paths.

| Changed area | Required relevant verification |
| --- | --- |
| Functional unit or helper | Its Cocotb test, `datapath`, `coprocessor`; ACT4 for changed semantics; affected algorithm workloads |
| Shared packages or op/unit encoding | Affected units + `decoder`, `datapath`, `controller`, `coprocessor`; ACT4 for decode/semantics changes |
| Decoder or instruction encoding | `decoder`, `coprocessor`, ACT4, `crypto_smoke.c` |
| Controller or CV-X-IF timing | `controller`, `datapath`, `coprocessor`, `crypto_smoke.c`, ACT4; benchmark comparison for perf changes |
| Datapath or coprocessor wiring | `datapath`, `coprocessor`, relevant unit tests, `crypto_smoke.c`, ACT4 |
| Core wrapper, simulator, startup, linker | Rebuild simulator, `add.c`, `crypto_smoke.c`, ACT4, affected workloads |
| FPGA SoC RTL, firmware, or loader (`fpga/`) | `make test-fpga` (and `make synth SYNTH_TOP=fpga_soc_top FPGA_TARGET=gw2a` / `build_gowin.py` for synthesis/bitstream changes) |
| Shared RV32 `Zkn` core (`rv32_zkn/`) | `test-bearssl`, `test-mbedtls`, `test-wolfssl`, `test-wolfboot`, `test-mcuboot`, and affected benchmarks |
| Shared RV32 `Zks` core (`rv32_zks/`) | `test-wolfssl`, `benchmark-wolfssl`, `benchmark-wolfssl-tls` |
| Algorithm implementation or vectors | `benchmark-algorithms` (reference + crypto correctness and perf) |
| Shared benchmark infra (`bench.{c,h}`, `runner_common.py`, `benchmark_cases.json`) | Consuming runners, `python3 .github/scripts/test_benchmarks.py`, Pages build for affected suites |
| Benchmark workflow or dashboard | `python3 .github/scripts/test_benchmarks.py`, `node --test .github/scripts/test_dashboard.js`, Pages build from artifacts |
| BearSSL adapter or harness | `test-bearssl`, `benchmark-bearssl`, `benchmark-bearssl-tls` when TLS paths are affected |
| Mbed TLS adapter, config, or harness | `test-mbedtls`, `benchmark-mbedtls`, `benchmark-mbedtls-tls`, and `test-mcuboot` for shared TF-PSA-Crypto adapters |
| wolfSSL adapter, config, SM3/SM4, or harness | `test-wolfssl`, `benchmark-wolfssl`, `benchmark-wolfssl-tls`, `benchmark-wolfssl-dtls`, and `test-wolfboot` when `wolfcrypt_rv32_cb.c` changes |
| wolfBoot / MCUboot HAL, config, fixtures, or harness | `test-wolfboot` + `benchmark-wolfboot` / `test-mcuboot` + `benchmark-mcuboot` |
| Build recipes/source lists | Build and run affected targets (both reference and crypto variants if flags/sources change) |

There is no algorithm filter in `tb/benchmarks/algorithms/run.py`. If missing dependencies block a check, run independent checks and state what remains unverified.

### Cocotb tests and waveforms

Driven by `tb/cocotb/run.py` (`cocotb_tools.runner` + Verilator), wrapped by `make test` and `make test-all`:

```sh
make test TEST=coprocessor
make test TEST=coprocessor WAVES=1
make test-all
make wave TEST=coprocessor
```

Supported `TEST` values (`make test` defaults to `bitmap_unit`):

```text
bitmap_unit nist_hash_unit shangmi_hash_unit aes_crypto_unit
shangmi_crypto_unit clmul_unit xperm_unit fifo_ctrl decoder datapath controller coprocessor
```

- `tb/cocotb/run.py` also supports multiple test names, `all`/`--all`, `--list`, `--testcase`, `--test-filter`, `--seed`, `--waves`, `--clean`, `--aes-impl`, `--sm4-impl`, `--clmul-impl`, and `--queue-depth` (forwarded from Make's `CRYPTO_QUEUE_DEPTH`, default `2`).
- `fifo_ctrl` tests slot occupancy, empty/full request handling, same-edge reuse, pointer wrap, and reset directly.
- Builds: `build/sim_<TEST>` (suffixed for non-default impls, `_qd<N>`, and/or `_waves`). Results: `build/results_<TEST>.xml` (shared between wave/non-wave runs—avoid concurrent runs of the same test). FST traces: `waves/<TEST>.fst`.
- Protocol regressions should exercise same-cycle/delayed commit, matching kill, unrelated commit IDs, busy issue, backpressure, sequential/pipelined instructions, illegal decode, and reset, checking both values and transaction identity/count.

### ACT4 against Sail

```sh
make act4
```

- Runner: `tb/integration/act4/run.py` (rebuilds simulator first). Runs `tests/rv32i/{Zbkb,Zbkc,Zbkx,Zknd,Zkne,Zknh,Zksed,Zksh}/*.S`.
- Flow per test: compile signature ELF -> run Sail -> process golden signature -> compile self-checking ELF -> convert to VMEM -> run RTL.
- Pass criteria: nonempty signature; Sail log contains `SUCCESS` and `RVCP-SUMMARY: TEST SIGRUN`; RTL log exits 0 and contains `RVCP-SUMMARY: TEST PASSED`.
- Artifacts: `build/act4/<extension>/<test>/` and `build/act4/simulator-build.log`. Constants: **33554432** B RAM, **2000000** Sail instruction limit and RTL cycle limit.

### Yosys FPGA synthesis and timing

```sh
make synth SYNTH_TOP=aes_crypto_unit
make synth-2cycle
make synth-units
make synth-top
make synth-all
make synth SYNTH_TOP=aes_crypto_unit FPGA_TARGET=xc7
```

- Runner: `synth/run_yosys.py`; converts crypto RTL with `sv2v` into `build/synth/<target>/crypto.v` (and `cv32e40x_core_only`/`cv32e40x_top` into `cv32e40x_top.src.v`, or `fpga_soc_top` into `fpga_soc_top.src.v`, via `synth/cv32e40x_fpga_clock_gate.sv`, `synth/cv32e40x_core_only.sv`, and a staged IF/LSU split of `cv32e40x_mpu` without modifying the submodule), then runs target-specific Yosys synthesis (`stat`, ABC9 delay/Fmax, `ltp @comb` excluding technology FFs).
- `FPGA_TARGET` (default `gowin`): `gowin`, `gw2a`, `xc7`, `xcu`, `xcup`, `ecp5`, `ice40_hx`, `ice40_up`.
- FPGA SoC tests & firmware: `make test-fpga` (also run in CI via the `fpga-tests` job in `.github/workflows/ci-tests.yml`) builds `build/fpga_fw/fpga_demo.elf` and runs `fpga/tb/run.py --all` (`crc32`, `uart_core`, `uart_core_27m`, `bram_sp`, `gpio_debounce`, `uart_bootloader`, `fpga_soc_e2e`). Build custom FPGA firmware with `make fpga-firmware FPGA_APP=<src>`.
- Tang Nano 20K bitstream: `python3 fpga/tools/build_gowin.py` reuses `run_sv2v_top(..., include_soc=True, extra_defines=("-DGOWIN_RPLL",))`, flattens hierarchical OBI references with Yosys (`+/gowin/cells_sim.v` blackbox for `rPLL`), and runs Gowin EDA (`gw_sh fpga/gowin/build.tcl`, timing-driven `place_option 1`/`route_option 1`, headless `QT_QPA_PLATFORM=offscreen` with `DISPLAY`/`WAYLAND_DISPLAY` unset) for `GW2AR-LV18QN88C8/I7` (27 MHz oscillator → 33.75 MHz `rPLL`). Outputs `.fs` and timing report under `build/gowin/run-*/impl/pnr/`.
- Tang Nano 20K TUI & CLI: `python3 fpga/tools/uart_loader_tui.py` (`textual`, `fpga/tools/requirements-tui.txt`) wraps `build_gowin.py`, `openFPGALoader` (SRAM or confirmed SPI Flash), and `SerialBootloader` from `fpga/tools/uart_loader.py` (exclusive serial port ownership per transaction or console stream).
- Keep bootloader state actions, outputs, and transitions together in the combinational state case (`_q`/`_d` pairs, single reset/copy block, separate RX/TX byte counters).
- Compile-time 2-cycle backend selectors across `make test`, `cv32e40x-build`, and `synth/run_yosys.py` (all preserve the 2-cycle handshake): `AES_IMPL` and `SM4_IMPL` (default `bram_tbox`; options: `bram_tbox`, `lut_case`, `lut_tbox`, `canright`), `CLMUL_IMPL` (default `karatsuba`; options: `karatsuba`, `reverse`, `baseline`), and `CRYPTO_QUEUE_DEPTH` (default `2`).
- Artifacts: `build/synth/<target>/`. Setting `BENCHMARK_RESULTS` (or `--json`) emits a schema v1 `synthesis` artifact for `.github/scripts/build_pages.py` and the `FPGA Synthesis` dashboard tab. Update `measurement_method` in `synth/run_yosys.py` if synthesis commands or metrics change.

## Benchmarks and Application Verification

All benchmark/test Make targets below build the simulator first; direct Python runner invocation requires an existing `build/cv32e40x/Vcv32e40x_top`.

### Counter and reporting contract

Use `tb/benchmarks/algorithms/common/bench.{h,c}`:

- Call `bench_init()` first (`csrci mcountinhibit, 5` + emits `overhead` row). Preserve 64-bit high/low/high rollover-safe CSR reads on RV32.
- Counts are raw (runners do not subtract `overhead`). Keep verification and UART output outside measured intervals, and keep intervals/byte counts equivalent across variants.
- Protocol: `BENCH <test> <bytes_hex> <cycles_hex> <instr_hex> <PASS|FAIL>\n` (16-digit lowercase hex). Counters must be nonzero to pass; 0 bytes is valid for overhead/setup/handshakes.
- Runners validate exact `(name, bytes)` pairs against `tb/benchmarks/common/benchmark_cases.json`; update the manifest alongside workload changes.
- `BENCHMARK_RESULTS=<path.json>` emits validated counters, ELF section sizes (`size`), simulator identity, and metadata for CI/Pages comparison. CI builds Verilator from `.github/actions/setup-rv32-env/verilator-version`.

### Shared RV32 `Zkn` & `Zks` cores

- `tb/benchmarks/common/rv32_zkn/`: AES (`keysched_enc/dec`, `encrypt/decrypt_block`, `cbc`, `ctr_blocks`, `ctr32_crypt`), one-shot AEAD (`aes_gcm`, `aes_ccm`), GHASH (`rv32_ghash_update`, `rv32_gcm_j0` via `clmul`/`clmulh`/`brev8`), SHA-256/512 (`init`, `update`, `compress`, `finish`), ChaCha20 (`rv32_chacha20_crypt`), and endian/XOR helpers in `rv32_zkn.h`.
- `tb/benchmarks/common/rv32_zks/`: SM3 (`sm3p0`/`sm3p1`/`rol`/`rev8`) and SM4 ECB/CBC/CTR/GCM (`sm4ks`/`sm4ed` + `rv32_ghash_update`).

### Instruction stream & standalone algorithm benchmarks

- **`make benchmark-instructions`** (`tb/benchmarks/instructions/run.py`): builds manual assembly streams (`baseline.S`, `back_to_back.S`, `multi_unit.S`, `alu_overlap.S`, `lsu_overlap.S`) + `main.c` (27 cases + `overhead`, 256 iterations each, checking final registers and retired instruction counts). Verify stream-shape changes with `objdump`. Artifacts: `build/benchmarks/instructions/` (`TRACE=1` writes `waveform.vcd` there). RAM: **65536** B, cycles: **10000000**.
- **`make benchmark-algorithms`** (`tb/benchmarks/algorithms/run.py`): runs separate `reference` (`rv32im_zicsr`) and `crypto` ELFs for AES, SHA-256, SHA-512, SM3, SM4, ChaCha20; verifies disassembly for expected instruction families and validates against `benchmark_cases.json`. Artifacts: `build/benchmarks/<algorithm>_<variant>/`. RAM: **65536** B, cycles: **10000000**.

### BearSSL

- Targets: `make test-bearssl`, `make benchmark-bearssl`, `make benchmark-bearssl-tls` (`tb/benchmarks/bearssl/run.py`, modes `test`, `bench`, `tls`).
- Thin vtable adapters in `crypto/` over `rv32_zkn/`; `tls` runs TLS 1.2 RSA-1024 loopback using existing fixtures in `harness/tls_rsa1024.h` (`gen_tls_rsa1024.sh` regenerates only when needed).
- Builds: `build/benchmarks/bearssl/`. RAM / cycles: **262144** B / **100000000** (`test`, `bench`), **524288** B / **500000000** (`tls`).

### Mbed TLS (4.3 / TF-PSA-Crypto)

- Targets: `make test-mbedtls`, `make benchmark-mbedtls`, `make benchmark-mbedtls-tls` (`tb/benchmarks/mbedtls/run.py`, modes `test`, `bench`, `tls`).
- Out-of-tree integration: `crypto` builds swap upstream `{aes.c, gcm.c, sha256.c, sha512.c, chacha20.c}` for thin adapters in `tb/benchmarks/mbedtls/crypto/` over `rv32_zkn/`. PSA driver wrappers and config checks are auto-generated into `build/benchmarks/mbedtls/gen/`.
- `harness/mbedtls_baremetal.h` provides static buffer allocator (`MBEDTLS_MEMORY_BUFFER_ALLOC_C`), deterministic RNG, and `_exit` -> exit MMIO. `tls` benchmarks TLS 1.2/1.3 PSK loopback.
- Builds: `build/benchmarks/mbedtls/`. RAM / cycles: **524288** B / **100000000** (`test`, `bench`), **786432** B / **200000000** (`tls`).

### wolfSSL / wolfCrypt

- Targets: `make test-wolfssl`, `make benchmark-wolfssl`, `make benchmark-wolfssl-tls`, `make benchmark-wolfssl-dtls` (`tb/benchmarks/wolfssl/run.py`, modes `test`, `bench`, `tls`, `tls-ecdsa`, `dtls`).
- Out-of-tree integration: `crypto/wolfcrypt_rv32_cb.c` registers a `WOLF_CRYPTO_CB` device (`RV32_CRYPTO_DEVID`, with `WOLF_CRYPTO_CB_SETKEY`, `WOLF_CRYPTO_CB_FIND`, `WC_AES_DIRECT_CRYPTO_CB`) delegating AES/SHA/ChaCha20-Poly1305/SM3/SM4 to `rv32_zkn/` and `rv32_zks/`. Local `include/wolfssl/wolfcrypt/{sm3,sm4}.h` and `crypto/{sm3,sm4}_wolfcrypt.c` provide SM3/SM4 without modifying the submodule.
- Crypto uses full `Zkn`+`Zks`; reference uses `rv32im_zicsr` with `WC_NO_CACHE_RESISTANT` and `GCM_TABLE_4BIT`. `tls` includes `TLS_SM4_GCM_SM3`; `tls-ecdsa` adds ECDHE/ECDSA-P256; `dtls` runs DTLS 1.3 PSK loopback.
- Builds: `build/benchmarks/wolfssl/`. RAM / cycles: **524288** B / **100000000** (`test`, `bench`), **1572864** B / **500000000** (`tls`, `tls-ecdsa`, `dtls`).

### wolfBoot

- Targets: `make test-wolfboot`, `make benchmark-wolfboot` (`tb/benchmarks/wolfboot/run.py`, modes `test`, `bench`).
- Reuses `tb/benchmarks/wolfssl/wolfssl/` (no nested `lib/wolfssl` init) and `wolfcrypt_rv32_cb.c` over `rv32_zkn/`. Profiles: `ed25519_sha256_aes128`, `ecc256_sha384_aes256`, `ed25519_sha256_chacha`.
- `harness/gen_boot_images.py` builds host `keygen`/`sign` into `build/benchmarks/wolfboot/host_tools/` and generates 16/64 KiB signed & encrypted fixtures into `gen/`. `hal/hal_rv32_sim.c` emulates internal + external flash in static `.bss` (`4096 B` sectors, `81920 B` partitions).
- Builds: `build/benchmarks/wolfboot/`. RAM / cycles: **1048576** B / **200000000**.

### MCUboot

- Targets: `make test-mcuboot`, `make benchmark-mcuboot` (`tb/benchmarks/mcuboot/run.py`, modes `test`, `bench`; parallelizes profiles/variants via `ThreadPoolExecutor`).
- Uses `MCUBOOT_USE_PSA_CRYPTO` over `tb/benchmarks/mbedtls/mbedtls/tf-psa-crypto` (swapping in `mbedtls/crypto/` + `rv32_zkn/` for crypto builds) plus local `config/bootutil/crypto/aes_kw.h` (RFC 3394 AES-KW over `PSA_ALG_ECB_NO_PADDING`). Profiles: `rsa2048_sha256_kw_swap`, `rsa2048_sha256_kw_overwrite`, `ecdsa384_sha384_kw256_swap`, `ecdsa256_sha256_ecies_swap`.
- `harness/gen_mcuboot_images.py` invokes `scripts/imgtool.py` (optional `cbor2` stub) into `build/benchmarks/mcuboot/gen/`. `hal/hal_flash_sim.c` emulates Primary (80 KiB), Secondary (80 KiB), Scratch (4 KiB) in `.bss` with write-fault injection for power-fail recovery tests.
- Builds: `build/benchmarks/mcuboot/`. RAM / cycles: **1572864** B / **400000000**.

### Performance changes

- Compare before/after with identical toolchain, flags, inputs, memory model, and measurement interval; verify correctness before interpreting speedup.
- Inspect disassembly for intended acceleration and baseline contamination; prevent constant folding / DCE in microbenchmarks.
- Account for the 2-in-flight-per-unit pipeline limit (`QUEUE_DEPTH`, default `2`) and 2-cycle aligned unit latency when scheduling kernels; unit latency and end-to-end throughput differ.
- Report workload size, cycles/instructions, speedup, and area/code-size tradeoffs, attributed to the ideal-memory simulator model.

## Adding or Extending an Instruction

1. Confirm RV32 encoding and semantics against the RISC-V spec (operand order, immediates, reserved bits, byte/bit ordering).
2. Update op/selection definitions in `rtl/common/rv32_crypto_pkg.sv` and affected width assumptions.
3. Extend `rtl/crypto_decoder.sv`, rejecting neighboring illegal encodings.
4. Implement unit behavior preserving handshakes and operand-independent timing; update `rtl/crypto_datapath.sv` if selection changes.
5. Verify operand routing, auxiliary bits, and ID/destination retention (new units also affect `UNIT_NUM`, one-hot widths, and enum/index mapping).
6. Update `Makefile`, `tb/cocotb/run.py`, and `synth/run_yosys.py` source/module lists and test registries (keep packages before importing modules).
7. Add semantic edge cases and decode/protocol regressions; run the verification matrix, ACT4, and integrated firmware coverage.
8. Update the ISA table and affected docs/benchmarks only after implementation and verification pass.

## Failure Triage and Completion

| Symptom | First checks |
| --- | --- |
| Missing submodule sources/headers | `git submodule update --init --recursive` and submodule revisions |
| Missing `cocotb-config` or Python API error | Active Python env, Cocotb 2 version, `PATH` |
| Assembler rejects CSR/crypto instructions | `-march`, `_zicsr`, toolchain support, selected variant |
| Compile/link failure | First error, include/source lists, target libc/libgcc, linker map, RAM/stack assertion |
| Firmware exit status 100 | Unexpected trap: emitted instructions, ISA, alignment, memory accesses |
| Simulator timeout | Issue/commit/result handshakes, backpressure, exit MMIO, legitimate workload length before raising limits |
| Zero counters or failed overhead row | `bench_init()`, `mcountinhibit`, CSR reads, core counters |
| ACT4 mismatch | Per-test compile/Sail/RTL logs, signature, decode fields, operand order, `act4/config/` runtime |
| Missing/duplicate benchmark rows or variant mismatch | UART protocol, early trap/timeout, `benchmark_cases.json` names/sizes |

- Reproduce with the narrowest target; capture waveforms when timing matters. Do not mask failures by weakening checks or blindly raising timeouts.
- Clean only affected outputs when debugging stale builds. `make distclean` deletes all of `build/` (including `build/tools/sail`) and `waves/`; it is not a routine step.
- Before finishing, check `git diff` for unrelated edits or generated files, update `AGENTS.md` if architecture/workloads/workflows changed, and report exact validation results and limitations.

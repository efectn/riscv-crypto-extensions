# AGENTS.md — RISC-V Scalar Cryptography Extension (RV32)

Repository context and working rules for coding agents. Run commands from the repository root unless stated otherwise.

## Project Goal and Current Scope

Implement the **RISC-V Scalar Cryptography Extension (RV32)** in SystemVerilog as a coprocessor to **CV32E40X**, connected through **CV-X-IF**. Verify instruction semantics with Cocotb and ACT4 tests against Sail, then evaluate algorithms and application workloads on the integrated Verilator model.

- Current architecture: RV32, seven functional units, multi-outstanding across distinct and same functional units (Phase 2 same-unit pipelining, configurable in-order metadata/commit queue, default `QUEUE_DEPTH=2`, up to 2 in-flight instructions per unit with 1 instr/cycle sustained throughput).
- Existing workloads: standalone algorithms (AES, SHA-256, SHA-512, SM3, SM4, ChaCha20), **BearSSL** (functional tests, primitive benchmarks, TLS 1.2 RSA-1024 loopback), **Mbed TLS 4.3 / TF-PSA-Crypto** (functional tests, primitive benchmarks, TLS 1.2 & TLS 1.3 PSK loopback), **wolfSSL / wolfCrypt** (functional tests, primitive benchmarks including SM3/SM4/CCM/PBKDF2/DRBG/Ed25519, TLS 1.2/1.3 loopback including `TLS_SM4_GCM_SM3`, and DTLS 1.3 loopback), **wolfBoot** (secure boot integrity/authenticity security tests and encrypted external-flash OTA benchmarks), and **MCUboot** (end-to-end `boot_go` security/anti-rollback/revert/power-fail tests and Swap-Using-Move vs Overwrite-Only benchmarks with AES-KW/ECIES-P256), sharing common RV32 `Zkn` (`tb/benchmarks/common/rv32_zkn/`) and `Zks` (`tb/benchmarks/common/rv32_zks/`) cores.
- Future work includes `Zkr`, FPGA implementation, CVA6, and RV64. Do not assume these features exist.
- Treat executable RTL, Makefile recipes, and runner scripts as the source of truth for current behavior. README roadmap items and command descriptions can lag behind implementation.

## Working Rules and Change Boundaries

- Inspect affected RTL, tests, and build recipes before editing. Preserve unrelated local changes, including staged changes and untracked project files.
- Keep changes focused on the requested behavior. Do not bundle unrelated refactors or dependency updates.
- CV32E40X (`rtl/cv32e40x`), ACT4 tests (`tb/integration/act4/riscv-arch-tests`), BearSSL (`tb/benchmarks/bearssl/bearssl`), Mbed TLS (`tb/benchmarks/mbedtls/mbedtls`, including its nested `tf-psa-crypto` and `framework` submodules), wolfSSL (`tb/benchmarks/wolfssl/wolfssl`), wolfBoot (`tb/benchmarks/wolfboot/wolfboot`), and MCUboot (`tb/benchmarks/mcuboot/mcuboot`) are Git submodules. Prefer changes in local wrappers, configuration, adapters, and harnesses. Modify upstream sources or submodule revisions only when needed for the task, and explain why.
- **Reuse the shared RV32 `Zkn` core (`tb/benchmarks/common/rv32_zkn/`):** Put all library-independent RV32 scalar crypto implementations (AES key schedule/block/CBC/CTR, GHASH, SHA-256/512 init/update/compress/finish, ChaCha20) in `tb/benchmarks/common/rv32_zkn/`. Keep library-specific adapters (`tb/benchmarks/bearssl/crypto/`, `tb/benchmarks/mbedtls/crypto/`, and any future library integrations) as thin API/vtable wrappers with no duplicated crypto math or RISC-V intrinsics.
- **Keep `AGENTS.md` dynamically updated:** Whenever a task introduces significant architectural changes, new submodules or workloads, new Make targets, shared libraries, protocol/memory-layout updates, or changed verification workflows, update the relevant sections of `AGENTS.md` in the same change. Record only verified, concrete facts and keep entries concise.
- Keep generated ELF, VMEM, maps, logs, and simulator builds under `build/`. Cocotb waveforms go under `waves/`. The standalone simulator defaults to `waveform.vcd` in its working directory. Do not commit generated outputs.
- Preserve benchmark attribution and licenses; see `tb/benchmarks/README.md` and `tb/benchmarks/LICENSE`.
- When changing commands, instructions, memory layout, or output protocols, update corresponding documentation and consumers in the same change.
- Report what changed, which checks actually ran, and any failures or missing dependencies. A build, smoke test, ACT4 run, and application tests establish different levels of confidence; describe them accurately.

## Repository Map

| Path | Purpose |
| --- | --- |
| `rtl/common/rv32_crypto_pkg.sv` | Operation enums, unit indices, widths, and FSM definitions |
| `rtl/common/rv32_utils_pkg.sv` | Shared RTL helper functions |
| `rtl/common/fifo_ctrl.sv` | Circular synchronous FIFO slot control with one-hot head/tail and per-slot occupancy |
| `rtl/units/` | Seven functional units; AES/SM4 helpers in `misc/` |
| `rtl/crypto_decoder.sv` | Instruction legality, operation, operand fields, auxiliary values, and unit selection |
| `rtl/crypto_issue_queue.sv` | In-order instruction metadata and commit/kill tracking |
| `rtl/crypto_controller.sv` | Issue, dispatch, lazy-kill drain, and result handshakes |
| `rtl/crypto_datapath.sv` | Operand staging, dispatch, unit wiring, and result selection |
| `rtl/crypto_coprocessor.sv` | Decoder/controller/datapath integration |
| `rtl/cv32e40x_top.sv` | Core configuration and CV-X-IF integration |
| `sim_model/` | C++ simulator, bare-metal startup, and firmware linker script |
| `tb/examples/` | Small firmware examples, including `crypto_smoke.c` |
| `tb/cocotb/` | Unit and coprocessor tests with Python reference models |
| `tb/integration/act4/` | ACT4 runner and its separate runtime/linker configuration |
| `tb/benchmarks/common/` | Shared build and runner logic, expected benchmark cases (`benchmark_cases.json`), common KAT vectors, and the TLS loopback byte ring buffer |
| `tb/benchmarks/common/rv32_zkn/` | Shared library-independent RV32 `Zkn` crypto primitives (AES, AES-GCM/CCM, GHASH, SHA-256/512, ChaCha20) |
| `tb/benchmarks/common/rv32_zks/` | Shared library-independent RV32 `Zks` crypto primitives (SM3, SM4-ECB/CBC/CTR/GCM) |
| `tb/benchmarks/algorithms/` | Algorithm implementations, vectors, runner, and shared `common/bench.{c,h}` |
| `tb/benchmarks/instructions/` | RV32 assembly instruction streams and a bare-metal performance harness |
| `tb/benchmarks/bearssl/crypto/` | Thin BearSSL vtable adapters over `tb/benchmarks/common/rv32_zkn/` |
| `tb/benchmarks/bearssl/harness/` | BearSSL tests, benchmarks, TLS 1.2 workload, and RSA-1024 fixtures/generator |
| `tb/benchmarks/mbedtls/config/` | Bare-metal Mbed TLS 4.3 / TF-PSA-Crypto configuration headers |
| `tb/benchmarks/mbedtls/crypto/` | Thin Mbed TLS builtin adapters over `tb/benchmarks/common/rv32_zkn/` |
| `tb/benchmarks/mbedtls/harness/` | Mbed TLS bare-metal runtime, functional tests, primitive and TLS 1.2/1.3 benchmarks |
| `tb/benchmarks/wolfssl/config/` | Bare-metal wolfSSL / wolfCrypt `user_settings.h` configuration |
| `tb/benchmarks/wolfssl/crypto/` | Thin `WOLF_CRYPTO_CB` adapter (`wolfcrypt_rv32_cb.c`) over `rv32_zkn`/`rv32_zks` plus SM3/SM4 providers |
| `tb/benchmarks/wolfssl/harness/` | wolfSSL bare-metal runtime, wolfCrypt tests/benchmarks, TLS 1.2/1.3 and DTLS 1.3 loopback benchmarks |
| `tb/benchmarks/wolfboot/config/` | Bare-metal wolfBoot virtual flash map (`target.h`) and wolfCrypt `user_settings.h` |
| `tb/benchmarks/wolfboot/hal/` | Static `.bss` RAM-backed internal + external flash HAL and runtime keystore (`hal_rv32_sim.{c,h}`) |
| `tb/benchmarks/wolfboot/harness/` | Host fixture generator (`gen_boot_images.py`), security tests (`test_wolfboot.c`), and Secure Boot / OTA benchmarks (`bench_wolfboot.c`) |
| `tb/benchmarks/mcuboot/config/` | Bare-metal MCUboot configuration (`mcuboot_config.h`, `sysflash.h`, `mcuboot_psa_config.h`) and RFC 3394 PSA AES-KW override (`bootutil/crypto/aes_kw.h`) |
| `tb/benchmarks/mcuboot/hal/` | Static `.bss` RAM-backed flash map backend with write-fault power-fail injection (`hal_flash_sim.c`) and key/security-counter HAL (`hal_keys_sim.c`) |
| `tb/benchmarks/mcuboot/harness/` | `imgtool.py` fixture generator (`gen_mcuboot_images.py`), security/rollback/power-fail tests (`test_mcuboot.c`), and end-to-end `boot_go`/crypto-phase benchmarks (`bench_mcuboot.c`) |
| `.github/` | GitHub Actions composite environment setup (`setup-rv32-env`), test (`ci-tests.yml`) and benchmark (`ci-benchmarks.yml`) workflows, and CI/Pages scripts (`.github/scripts/`) |
| `docs/dashboard/` | Static HTML/JS template for the GitHub Pages benchmark dashboard |
| `synth/run_yosys.py` | Compact `sv2v` + Yosys FPGA synthesis and timing report runner |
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

`Zkr` is planned for later FPGA work. Functional tests alone do not establish compliance with all `Zkt` timing requirements; preserve operand-independent execution timing when optimizing crypto units.

## Architecture and Protocol Contracts

### Core and controller

- `rtl/cv32e40x_top.sv` instantiates `cv32e40x_core` with `M_EXT=M`, `A_EXT=A_NONE`, `B_EXT=B_NONE`, `X_EXT=1`, and `NUM_MHPMCOUNTERS=1` (exposing `CRYPTO_QUEUE_DEPTH`, default `2`); boot address is `0x100`, initial trap-vector address is `0x0`.
- `crypto_issue_queue` tracks in-flight instructions in a parameterizable in-order metadata/commit FIFO (`QUEUE_DEPTH`, default `2`). Each entry stores `(x_id, rd, unit_sel, committed, killed)`, and the FIFO tracks which slots are occupied. A legal issue that is not immediately killed dispatches speculatively to the selected functional unit and pushes an entry into the FIFO (`committed` is set on same-cycle or delayed associative non-kill commit).
- **Multi-outstanding with same-unit pipelining (Phase 2):** Multiple instructions targeting either distinct units or the same functional unit may execute concurrently (up to 2 in-flight per unit for 1 instr/cycle sustained throughput). `fifo_ctrl` advances one-hot head and tail pointers for the issue queue. `crypto_datapath` exposes per-unit pipeline backpressure (`unit_ready_o`) directly from the 2-cycle units' elastic `ready_o = (state_q == IDLE) || output_ready` and the backpressure-aware shared staging register (`reg_stage_ready`) feeding the 4 single-cycle units. With reset released, issue is ready when the instruction is illegal (rejected without allocating a slot) or when the FIFO has space (including a same-cycle pop) and the target unit's `unit_ready_i` is high.
- Results retire strictly in issue order from the FIFO head (`retire_unit_sel_o` selects the head unit directly without an output data FIFO). AES, SM4, and CLMUL use a two-state elastic pipeline (`IDLE`, `STAGE1`, plus output register), and the four single-cycle units share a backpressure-aware 1-cycle input latch (`reg_*_q` with `reg_unit_sel_q` and `reg_stage_ready`) in `crypto_datapath.sv` for 2-cycle aligned latency, 2-deep same-unit pipelining, and `fmax`.

### CV-X-IF and unit handshakes

Preserve these behaviors when changing controller, datapath, or unit timing:

- Accept issue only through the issue valid/ready handshake and legal decode. Unsupported encodings must not dispatch a unit or produce a writeback.
- Preserve destination register, unit selection, and instruction ID for each accepted instruction in the controller's in-order FIFO until its result retires or it is killed by `commit_kill_i`.
- A matching non-killed commit authorizes result retirement (`entries_q[slot].committed`). `result_valid_o` and `consumer_ready_o` are gated by the registered commit bit of the head entry. An unmatched commit ID must leave all in-flight entries untouched.
- A matching `commit_kill_i` on the issue cycle discards that instruction without dispatching or pushing to the FIFO. A matching `commit_kill_i` for an uncommitted in-flight FIFO entry marks that slot `killed` (lazy kill, without flushing the unit); when a killed entry reaches the FIFO head, `result_valid_o` and `result_we_o` stay deasserted while `consumer_ready_o` drains and discards its result from the head unit as soon as `result_valid_i` asserts, preserving any older or younger in-flight instructions in the same unit. A killed slot cannot match a later commit, so its ID can be reused while it waits to drain.
- A single controller `dispatch_o` / datapath `dispatch_i` signal starts the selected unit on the issue edge. Result selection and consumption use `retire_unit_sel_o` (the FIFO head's unit) even when a new instruction dispatches on the retiring edge.
- Unit requests transfer on `valid_i && ready_o`; unit results transfer on `valid_o && ready_i`. XIF results transfer on `result_valid_o && result_ready_i`.
- While a valid head result is stalled, keep data, destination register, ID, and write-enable stable. Other units may continue executing and hold their own `result_o` until they reach the FIFO head.
- Active-low reset must clear pending work and result validity. A result from before reset must not appear afterward.
- The decoder drives the one-hot unit select directly. Keep the package unit indices and datapath ordering consistent. Illegal decode clears every unit-select bit.
- `rori` takes its shift amount from the encoded `rs2` field, not the register operand. AES32/SM4 use `aux[1:0]` for byte selection; rotation amounts require five bits.

### RTL and test conventions

- Follow surrounding SystemVerilog style: `logic`, `always_ff`, `always_comb`, nonblocking sequential assignments, and explicit combinational defaults. Avoid inferred latches and accidental signed arithmetic or width truncation.
- Keep scope RV32 unless the task explicitly extends it. Existing width parameters do not imply RV64 support.
- Python reference arithmetic must model 32-bit wrapping explicitly; use `u32()` from `tb/cocotb/utils.py` or equivalent masking where needed.
- Use independent reference calculations and known-answer vectors. Do not change expected values merely to match RTL output.
- For behavioral fixes, add a focused regression for the failure. Cover relevant edge operands, illegal encodings, reset, and stalls rather than duplicating the implementation in a test.
- Keep random tests reproducible; record the seed and failing operands when adding random coverage.

## Environment and Setup

| Workflow | Dependencies |
| --- | --- |
| Cocotb tests | GNU Make, Python 3, Cocotb with `cocotb-config`, Verilator, host C++ build tools |
| Integrated simulator | GNU Make, Verilator, host C++ build tools, initialized CV32E40X submodule |
| Firmware/benchmarks | Integrated simulator and RV32-capable bare-metal GCC/binutils; benchmark builds also need target libc and libgcc |
| ACT4 | Integrated simulator, cross toolchain, architecture-test submodule, Sail RISC-V simulator (automatic installation needs GitHub access and `tar`) |
| BearSSL | Firmware/benchmark tools and initialized BearSSL submodule |
| Mbed TLS | Firmware/benchmark tools, initialized Mbed TLS recursive submodules (`tf-psa-crypto`, `framework`), and Python 3 |
| Waveform viewer | GTKWave, optional |

Environment observed while updating this document: **Verilator 5.054**, **Cocotb 2.0.0**, and **riscv64-elf-gcc 16.2.0**. These are reference versions, not enforced minimums. Existing tests use Cocotb 2-style APIs such as `Timer(..., unit="ns")`.

Initialize dependencies and inspect the environment as needed:

```sh
git submodule update --init --recursive
verilator --version
python3 --version
cocotb-config --version
riscv64-elf-gcc --version
make help
```

- Default cross-tool prefix: `riscv64-elf-`; firmware ABI: `-mabi=ilp32`.
- For another toolchain, **export** `CROSS_COMPILE` so Python runners receive it too: `export CROSS_COMPILE=riscv32-unknown-elf-`. This is an example prefix; the selected toolchain must support the required ISA, intrinsics, and libraries.
- ACT4 uses Sail 0.16. Before building, it resolves `SAIL`, `sail_riscv_sim` on `PATH`, or `build/tools/sail/bin/sail_riscv_sim` in that order. If Sail is missing on Linux x86-64, it downloads and verifies the official release, then installs it under `build/tools/sail`.
- `VERILATOR_JOBS` controls parallel jobs for `cv32e40x-build`; reduce it on memory-constrained hosts.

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

- ChaCha20's crypto variant uses only `rv32im_zicsr_zbkb`. BearSSL and Mbed TLS crypto variants use `rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh`; inspect each runner for exact flags.
- `_zicsr` is needed for benchmark CSR instructions. Firmware builds deliberately omit the compressed `c` extension.
- The toolchain provides `<riscv_crypto.h>` and `<riscv_bitmanip.h>` intrinsics used here. Confirm emitted instructions with `objdump`, especially after changing toolchains or optimization flags.
- Generic `make firmware` has its own `FW_FLAGS` and `FW_ARCH`: the default architecture omits `_zicsr`, it does not add `-mstrict-align`, and it does not automatically link `-lc -lgcc`. Do not assume it uses benchmark flags/libraries. Override `FW_ARCH` for CSR-using examples.
- Convert ELF to word-oriented VMEM with `objcopy -O verilog --verilog-data-width=4`. VMEM `@` addresses are word indices, not byte addresses.

### Runtime and memory model

- Simulator: `build/cv32e40x/Vcv32e40x_top <trace_enable> <program.vmem> <mem_size> <max_cycle> [trace_file]`. Run from the repository root so the default AES and SM4 BRAM T-box paths resolve.
- Numeric arguments use `atoi`: pass memory sizes and cycle limits in **decimal**, including through Makefile `MEM_SIZE` and `MAX_CYCLE`.
- Instruction/data grants are always asserted, errors are zero, and responses have one-cycle latency. Performance results describe this ideal memory model, not an FPGA memory system or cache hierarchy.
- Memory helpers align addresses down to four bytes; stores use byte enables. This does not establish general support for unaligned C accesses. Keep accesses suitably aligned and preserve benchmark `-mstrict-align`.
- Writing `0x10000000` exits with `wdata & 0xFF`; writing `0x10000004` immediately prints `wdata & 0xFF` to stdout.
- `sim_model/crt0.S` sets `gp`/`sp`, clears `.bss`, calls `main`, and writes its return value to exit MMIO. Unexpected traps report status **100**.
- `sim_model/linker.ld` places `.vectors` at `0x0` and `.text` at `0x100`. RAM size comes from `-Wl,--defsym=__memory_size=<bytes>`; Makefile default: **65536** bytes.
- Stack reservation is **4 KiB**, aligned at the top of RAM, with a linker assertion against static-data overlap. The assertion does not detect runtime stack overflow. Put large arrays/contexts in static storage; avoid large automatic buffers, VLAs, and deep recursion.
- Linker RAM size and simulator RAM size must agree. Benchmark runners set these themselves; Makefile `MEM_SIZE` does not override Python constants.
- ACT4 uses its own configuration/linker/runtime under `tb/integration/act4/config/`; check those files before applying generic startup assumptions.

### Useful commands

```sh
make cv32e40x-build
make firmware-run APP=tb/examples/add.c
make firmware-run APP=tb/examples/crypto_smoke.c MAX_CYCLE=100000
make cv32e40x-run VMEM=build/firmware/crypto_smoke.vmem MEM_SIZE=65536 MAX_CYCLE=100000 TRACE=1
```

`APP` accepts `.c`, `.S`, or `.s`. `make firmware` only builds ELF/VMEM; `firmware-run` also builds/runs the simulator. `TRACE=1` produces `waveform.vcd` in the working directory.

## Verification Workflow

### Select checks by change

Start with the narrowest relevant check, then run the integration checks below. Re-run checks after fixes affecting their results. Documentation-only changes require checking commands and paths, not a hardware regression.

| Changed area | Required relevant verification |
| --- | --- |
| Functional unit or helper | Its Cocotb test, `datapath`, and `coprocessor`; ACT4 for changed instruction semantics; affected algorithm workloads |
| Shared packages or operation/unit encoding | All affected units plus `decoder`, `datapath`, `controller`, `coprocessor`; ACT4 for decode/semantics changes |
| Decoder or instruction encoding | `decoder`, `coprocessor`, ACT4, integrated crypto smoke |
| Controller or CV-X-IF timing | `controller`, `datapath`, `coprocessor`, crypto smoke, ACT4; benchmark comparison for performance changes |
| Datapath or coprocessor wiring | `datapath`, `coprocessor`, relevant unit tests, crypto smoke, ACT4 |
| Core wrapper, simulator memory/MMIO, startup, linker | Rebuild simulator, run `add.c` and crypto smoke, then ACT4 and affected algorithm/library/bootloader workloads |
| Shared RV32 `Zkn` core (`tb/benchmarks/common/rv32_zkn/`) | `test-bearssl`, `test-mbedtls`, `test-wolfssl`, `test-wolfboot`, `test-mcuboot`, and affected benchmarks across all consuming libraries |
| Shared RV32 `Zks` core (`tb/benchmarks/common/rv32_zks/`) | `test-wolfssl`, `benchmark-wolfssl`, and `benchmark-wolfssl-tls` |
| Algorithm implementation or vectors | Algorithm runner, checking reference and crypto correctness; compare performance when relevant |
| Shared benchmark counters/output, `runner_common.py`, or `benchmark_cases.json` | All consuming runners, host checks with `python3 .github/scripts/test_benchmarks.py`, and Pages generation for the affected suites |
| Benchmark workflow or dashboard | Host checks with `python3 .github/scripts/test_benchmarks.py` and `node --test .github/scripts/test_dashboard.js`, plus a Pages build from runner artifacts |
| BearSSL adapter or harness | `test-bearssl`, relevant primitive benchmarks, TLS benchmark when affected algorithms/TLS paths are used |
| Mbed TLS adapter, config, or harness | `test-mbedtls`, `benchmark-mbedtls`, `benchmark-mbedtls-tls` when TLS paths are affected, and `test-mcuboot` for shared TF-PSA-Crypto adapters |
| wolfSSL adapter, config, SM3/SM4 provider, or harness | `test-wolfssl`, `benchmark-wolfssl`, `benchmark-wolfssl-tls`, `benchmark-wolfssl-dtls`, and `test-wolfboot` when shared `wolfcrypt_rv32_cb.c` changes |
| wolfBoot HAL, config, fixtures, or harness | `test-wolfboot` and `benchmark-wolfboot` |
| MCUboot HAL, config, fixtures, or harness | `test-mcuboot` and `benchmark-mcuboot` |
| Build recipes/source lists | Build and run affected targets; check baseline and crypto variants if flags/source selection change |

There is no top-level `test-all` target or algorithm filter in the current algorithm runner. Do not document imaginary options. If dependencies prevent required checks, run independent checks and state exactly what remains unverified.

### Cocotb tests and waveforms

The `fifo_ctrl` target tests slot occupancy, empty and full request handling, same-edge reuse, pointer wrap, and reset directly.

```sh
make test TEST=aes_crypto_unit
make test TEST=decoder
make test TEST=fifo_ctrl
make test TEST=controller
make test TEST=datapath
make test TEST=coprocessor
make test TEST=coprocessor WAVES=1
make wave TEST=coprocessor
```

Supported `TEST` values:

```text
bitmap_unit nist_hash_unit shangmi_hash_unit aes_crypto_unit
shangmi_crypto_unit clmul_unit xperm_unit fifo_ctrl decoder datapath controller coprocessor
```

For a full Cocotb regression, use a fail-fast shell loop:

```sh
for test_name in bitmap_unit nist_hash_unit shangmi_hash_unit aes_crypto_unit \
    shangmi_crypto_unit clmul_unit xperm_unit fifo_ctrl decoder datapath controller coprocessor
do
    make test TEST="$test_name" || exit 1
done
```

- Default `make test` runs only `bitmap_unit`.
- Builds: `build/sim_<TEST>` or `build/sim_<TEST>_waves`. Results: `build/results_<TEST>.xml`. FST traces: `waves/<TEST>.fst`.
- Result XML is shared between wave/non-wave runs of the same test. Avoid concurrent runs of the same target that overwrite results or builds.
- Protocol regressions should exercise same-cycle/delayed commit, matching kill, unrelated commit IDs, busy issue, backpressure, sequential instructions, illegal decode, and reset as applicable. Check result values and transaction identity/count.

### ACT4 against Sail

```sh
make act4
```

- Runner: `tb/integration/act4/run.py`; rebuilds the integrated simulator before testing.
- Current selection: `tests/rv32i/{Zbkb,Zbkc,Zbkx,Zknd,Zkne,Zknh,Zksed,Zksh}/*.S` in the submodule.
- For each test: compile signature ELF, run Sail, process golden signature, compile self-checking ELF, convert to VMEM, execute on RTL.
- Sail logs must contain `SUCCESS` and `RVCP-SUMMARY: TEST SIGRUN`; RTL logs must contain return status zero and `RVCP-SUMMARY: TEST PASSED`. A nonempty signature is required.
- Logs/artifacts: `build/act4/<extension>/<test>/`; simulator build log: `build/act4/simulator-build.log`.
- Current constants: **33554432** bytes RAM, **2000000** Sail instruction limit and RTL cycle limit. Instructions and cycles are different measurements.
- Passing establishes coverage of selected tests at the checked-out revision, not unselected extensions or full certification.

### Yosys FPGA synthesis and timing

```sh
make synth SYNTH_TOP=aes_crypto_unit
make synth-2cycle
make synth-units
make synth-top
make synth-all
make synth SYNTH_TOP=aes_crypto_unit FPGA_TARGET=xc7
```

- Runner: `synth/run_yosys.py`; converts crypto RTL with `sv2v` into `build/synth/<target>/crypto.v` (and full `cv32e40x_core_only` / `cv32e40x_top` into `cv32e40x_top.src.v` using `synth/cv32e40x_fpga_clock_gate.sv`, `synth/cv32e40x_core_only.sv`, and a staged IF/LSU split of `cv32e40x_mpu` without modifying the submodule), runs target-specific Yosys synthesis (`stat`, ABC9 delay/Fmax, and `ltp @comb` excluding technology FFs), and prints formatted reports and summary tables.
- `FPGA_TARGET` is set at the top of `Makefile` (`gowin`, `xc7`, `xcu`, `xcup`, `ecp5`, `ice40_hx`, `ice40_up`).
- `AES_IMPL` and `SM4_IMPL` (default `bram_tbox`; supported: `bram_tbox`, `lut_case`, `lut_tbox`, `canright`) and `CLMUL_IMPL` (default `karatsuba`; supported: `karatsuba`, `reverse`, `baseline`) select the compile-time 2-cycle backends in `rtl/units/aes_crypto_unit.sv` (`aes_cores.sv`), `rtl/units/shangmi_crypto_unit.sv` (`sm4_cores.sv`), and `rtl/units/clmul_unit.sv` (`clmul_cores.sv`) across `make test`, `cv32e40x-build`, and `synth/run_yosys.py`. All backends preserve the 2-cycle handshake.
- Artifacts: `build/synth/<target>/` (`crypto.v`, `cv32e40x_top.src.v`, `<module>.log`, `<module>.v`). Setting `BENCHMARK_RESULTS` (or `--json`) also emits a schema v1 `synthesis` artifact consumed by `.github/scripts/build_pages.py` and the `FPGA Synthesis` tab in `docs/dashboard/` (wired into `.github/workflows/ci-benchmarks.yml`).
- Pages compares synthesis runs using the FPGA target, tool versions, configuration and measurement method. Update `measurement_method` in `synth/run_yosys.py` when synthesis commands or existing metrics change. Older runs with unreported BRAM counts have gaps in the BRAM trend.

## Benchmarks and Application Verification

### Instruction stream benchmarks

- Run `make benchmark-instructions` on the integrated model. `tb/benchmarks/instructions/run.py` builds the firmware from plain manual assembly files (`baseline.S`, `back_to_back.S`, `multi_unit.S`, `alu_overlap.S`, `lsu_overlap.S`) and `main.c`, and validates `BENCH` output with `runner_common.py`. The 27 cases (plus `overhead`) cover `xor` baselines, chained/independent streams for representative 1-cycle (`sha256sig0`, `rol`) and 2-cycle (`aes32esmi`, `clmul`) units, grouped/interleaved multi-unit streams (`aes`/`clmul` and `aes`/`sha`), crypto+`add` overlap/feedback schedules, an `aes32esmi` independent-`add` spacing sweep (`gap2`–`gap4`), and LSU (`lw`/`sw`) overlap with `aes32esmi`.
- Each kernel times 256 iterations with `mcycle` and `minstret`. The harness checks final register values and each kernel's expected retired instruction count, and reports total crypto ops directly to `report_status`. Verify changes to stream shape with cross-toolchain `objdump` and run the target on the integrated model.
- Artifacts and raw `BENCH` output go under `build/benchmarks/instructions/`. `TRACE=1` adds `waveform.vcd` there. Preserve stream order, inputs, and measurement boundaries for comparisons across core or controller revisions.

### Algorithm benchmarks

```sh
make benchmark-algorithms
```

- Runner: `tb/benchmarks/algorithms/run.py`; rebuilds the simulator and runs AES, SHA-256, SHA-512, SM3, SM4, and ChaCha20.
- Each algorithm has separate `reference` and `crypto` ELFs. Build reference for `rv32im_zicsr` so GCC cannot silently optimize it with crypto/bitmanip instructions.
- Runner checks disassembly for selected algorithm-specific instruction families and checks both variants against the exact case keys in `tb/benchmarks/common/benchmark_cases.json`. Inspect disassembly when changing flags/backend selection.
- Artifacts: `build/benchmarks/<algorithm>_<variant>/main.{elf,vmem}`. Current RAM: **65536** bytes; cycle limit: **10000000**.

### Counter and reporting contract

Use shared `tb/benchmarks/algorithms/common/bench.h` and `bench.c`:

- Call `bench_init()` before measuring. It executes `csrci mcountinhibit, 5` to enable cycle/retired-instruction counters and emits an `overhead` row.
- CSR reads use 64-bit high/low/high reads with retry across rollover. Preserve this behavior on RV32.
- Measurements are raw counts including counter-read overhead; runners do not automatically subtract the overhead row.
- Keep correctness checks and UART reporting outside the measured interval unless deliberately measuring them. Keep intervals and processed-byte definitions comparable between variants.
- Output: `BENCH <test> <bytes_hex> <cycles_hex> <instr_hex> <PASS|FAIL>\n`. Numbers are 16-digit lowercase hexadecimal. Preserve the protocol or update every parser.
- Counters must be nonzero for a passing row. Byte count zero is valid for overhead and non-byte workloads such as setup/handshake.
- Tables report cycles, instructions, CPI, cycles/byte, bytes/cycle, and reference-cycles/crypto-cycles speedup. Byte-normalized metrics are omitted for zero-byte workloads.
- Benchmark runners validate exact `(name, bytes)` pairs for each mode and profile using `benchmark_cases.json`. Update the manifest together with any workload additions, removals, or size changes.
- Set `BENCHMARK_RESULTS` to a JSON output path to emit validated counters, ELF section sizes, simulator identity, and comparison inputs. GitHub Actions publishes the JSON and raw log for each selected suite. The dashboard compares runs only when their selected workload keys and measurement metadata match.
- CI builds Verilator from the release pinned in `.github/actions/setup-rv32-env/verilator-version`. The integrated simulator cache includes the CV32E40X gitlink and the setup action inputs.

### Shared RV32 `Zkn` & `Zks` cores (`tb/benchmarks/common/rv32_zkn/`, `rv32_zks/`)

- Library-independent RV32 scalar crypto implementations shared by BearSSL, Mbed TLS, wolfSSL/wolfCrypt, and future application benchmarks.
- `rv32_zkn/` provides: AES (`keysched_enc/dec`, `encrypt/decrypt_block`, `cbc_encrypt/decrypt`, `ctr_blocks`, `ctr32_crypt`), one-shot AEAD (`rv32_aes_gcm_{encrypt,decrypt}`, `rv32_aes_ccm_{encrypt,decrypt}`), GHASH (`rv32_ghash_update`, `rv32_gcm_j0` via `clmul`/`clmulh`/`brev8`), SHA-256 and SHA-512 (`init`, `update`, `compress`, `finish`), ChaCha20 (`rv32_chacha20_crypt`), and endian/block-XOR helpers in `rv32_zkn.h`.
- `rv32_zks/` provides: SM3 (`rv32_sm3_{init,compress,update,finish}` via `sm3p0`/`sm3p1`/`rol`/`rev8`) and SM4 (`rv32_sm4_{keysched_enc/dec,crypt_block,ecb_crypt,cbc_encrypt/decrypt,ctr_crypt,gcm_encrypt/decrypt}` via `sm4ks`/`sm4ed` + `rv32_ghash_update`).
- Keep all algorithm math and RISC-V intrinsics in these common cores; library adapters should only translate context layouts, callbacks/vtables, and API error codes.

### BearSSL

```sh
make test-bearssl
make benchmark-bearssl
make benchmark-bearssl-tls
```

- All three Make targets build the simulator first. Runner: `tb/benchmarks/bearssl/run.py`, modes `test`, `bench`, `tls`. Direct Python invocation requires an existing simulator binary.
- Local adapters live in `crypto/` as thin vtable wrappers over `tb/benchmarks/common/rv32_zkn/`, outside the upstream submodule. Preserve BearSSL API/context compatibility when editing them.
- `test` runs functional comparisons/known-answer checks and emits `TEST <name> <PASS|FAIL>` rows. Review reported cases as well as process status when changing the test harness.
- `bench` compares software and crypto primitive workloads. `tls` compares TLS 1.2 RSA-1024 client/server loopback workloads in simulation, without a network service.
- Benchmark modes reuse `BENCH` and print ELF section sizes using cross-toolchain `size`. Preserve separate reference/crypto architectures and equivalent workloads.
- Builds: `build/benchmarks/bearssl/{test,bench_reference,bench_crypto,tls_reference,tls_crypto}/`.
- Functional/primitive runs: **262144** bytes RAM, **100000000** cycles. TLS: **524288** bytes, **500000000** cycles. Increasing RAM does not increase the common runtime's 4 KiB stack.
- TLS fixtures (`tls_rsa1024.h`) and generator (`gen_tls_rsa1024.sh`) are in `harness/`. Regenerate fixtures only when required; ordinary runs use existing fixtures.

### Mbed TLS (4.3 / TF-PSA-Crypto)

```sh
make test-mbedtls
make benchmark-mbedtls
make benchmark-mbedtls-tls
```

- All three Make targets build the simulator first. Runner: `tb/benchmarks/mbedtls/run.py`, modes `test`, `bench`, `tls`. Direct Python invocation requires an existing simulator binary.
- Out-of-tree integration: in `crypto` builds, the runner swaps upstream builtin `{aes.c, gcm.c, sha256.c, sha512.c, chacha20.c}` for thin adapters in `tb/benchmarks/mbedtls/crypto/` backed by `tb/benchmarks/common/rv32_zkn/`. Upstream submodules remain clean and unmodified.
- Required PSA driver wrappers and config-check headers are generated automatically into `build/benchmarks/mbedtls/gen/` by `run.py` using Mbed TLS's own Python generator scripts.
- Bare-metal runtime (`harness/mbedtls_baremetal.h`) provides a static buffer allocator (`MBEDTLS_MEMORY_BUFFER_ALLOC_C`), deterministic test RNG (`mbedtls_psa_external_get_random`), and `_exit` to exit MMIO (`0x10000000`).
- `test` runs PSA/crypto KATs (`TEST <name> <PASS|FAIL>`). `bench` compares software vs crypto primitives (AES-CBC/CTR/GCM/CMAC, SHA-256/512, HMAC, HKDF-SHA256, ChaCha20, ChaCha20-Poly1305). `tls` compares TLS 1.2 AES-GCM, TLS 1.3 AES-GCM, and TLS 1.3 ChaCha20-Poly1305 PSK loopback handshakes and records.
- Builds: `build/benchmarks/mbedtls/{gen,test,bench_reference,bench_crypto,tls_reference,tls_crypto}/`.
- Functional/primitive runs: **524288** bytes RAM, **100000000** cycles. TLS: **786432** bytes RAM, **200000000** cycles.

### wolfSSL / wolfCrypt

```sh
make test-wolfssl
make benchmark-wolfssl
make benchmark-wolfssl-tls
make benchmark-wolfssl-dtls
```

- All four Make targets build the simulator first. Runner: `tb/benchmarks/wolfssl/run.py`, modes `test`, `bench`, `tls`, `tls-ecdsa`, `dtls`. Direct Python invocation requires an existing simulator binary.
- Out-of-tree integration: `crypto/wolfcrypt_rv32_cb.c` registers a `WOLF_CRYPTO_CB` device (`RV32_CRYPTO_DEVID`) with `WOLF_CRYPTO_CB_SETKEY`, `WOLF_CRYPTO_CB_FIND`, and `WC_AES_DIRECT_CRYPTO_CB`, delegating AES (ECB/CBC/CTR/GCM/CCM), SHA-224/256/384/512, ChaCha20-Poly1305, SM3, and SM4 (ECB/CBC/CTR/GCM) to `tb/benchmarks/common/rv32_zkn/` and `tb/benchmarks/common/rv32_zks/`. Local `include/wolfssl/wolfcrypt/{sm3,sm4}.h` and `crypto/{sm3,sm4}_wolfcrypt.c` provide wolfCrypt SM3/SM4 APIs without modifying the upstream `wolfssl` submodule.
- Crypto builds use `-march=rv32im_zicsr_zbkb_zbkc_zbkx_zknd_zkne_zknh_zksed_zksh`; reference builds use `-march=rv32im_zicsr` with `WC_NO_CACHE_RESISTANT` and `GCM_TABLE_4BIT`.
- `test` runs KATs and SW-vs-HW cross-checks (`TEST <name> <PASS|FAIL>`). `bench` compares primitives (AES-CBC/CTR/GCM/CCM/ECB/CMAC, SHA-256/512, HMAC, HKDF, PBKDF2-SHA256, Hash_DRBG, ChaCha20/Poly1305, SM3, HMAC-SM3, SM4-CBC/CTR/GCM, Ed25519). `tls` compares TLS 1.2 AES-GCM, TLS 1.3 AES-GCM, TLS 1.3 ChaCha20-Poly1305, and TLS 1.3 `TLS_SM4_GCM_SM3` PSK loopback (`tls-ecdsa` adds certified ECDHE-P256 + ECDSA-P256). `dtls` compares DTLS 1.3 AES-GCM and ChaCha20-Poly1305 PSK loopback.
- Builds: `build/benchmarks/wolfssl/{test,bench_reference,bench_crypto,tls_reference,tls_crypto,dtls_reference,dtls_crypto}/`.
- Functional/primitive runs: **524288** bytes RAM, **100000000** cycles. TLS/DTLS: **1572864** bytes RAM, **500000000** cycles.

### wolfBoot

```sh
make test-wolfboot
make benchmark-wolfboot
```

- Both Make targets build the simulator first. Runner: `tb/benchmarks/wolfboot/run.py`, modes `test` and `bench`. Direct Python invocation requires an existing simulator binary.
- Reuses `tb/benchmarks/wolfssl/wolfssl/` (no nested `lib/wolfssl` init required) and `tb/benchmarks/wolfssl/crypto/wolfcrypt_rv32_cb.c` (`WOLF_CRYPTO_CB` + `WOLF_CRYPTO_CB_FIND` + `WC_AES_DIRECT_CRYPTO_CB`) backed by `tb/benchmarks/common/rv32_zkn/`. Upstream `wolfboot` submodule remains unmodified.
- Three compile-time bootloader profiles are built and verified: `ed25519_sha256_aes128`, `ecc256_sha384_aes256`, and `ed25519_sha256_chacha`.
- `harness/gen_boot_images.py` builds wolfBoot's official host `keygen` and `sign` tools under `build/benchmarks/wolfboot/host_tools/` and generates 16 KiB / 64 KiB signed & encrypted firmware fixtures into `build/benchmarks/wolfboot/gen/`.
- `hal/hal_rv32_sim.c` emulates internal (`PART_BOOT`) and external (`PART_UPDATE`, `PART_SWAP`, `EXT_ENCRYPTED`) flash in static `.bss` (`WOLFBOOT_SECTOR_SIZE=4096`, `WOLFBOOT_PARTITION_SIZE=81920`).
- `test` runs 8 functional and negative security tests (`boot-integrity-sha256-{valid,tamper}`, `boot-auth-ed25519-{valid,badsig}`, `boot-auth-ecc256-{valid,badsig}`, `ota-decrypt-{aes128,chacha20}`). `bench` compares `reference` (`rv32im_zicsr`) vs `crypto` for cold-boot integrity (`boot-sha256/384-{16k,64k}`), authenticity (`boot-auth-{ed25519,ecc256}`), encrypted OTA decrypt (`ota-{aes128,aes256,chacha20}-{16k,64k}`), and ELF section sizes.
- Builds: `build/benchmarks/wolfboot/{host_tools,gen,test_*,bench_*_{ref,crypto}}/`. RAM: **1048576** bytes; cycle limit: **200000000**.

### MCUboot

```sh
make test-mcuboot
make benchmark-mcuboot
```

- Both Make targets build the simulator first. Runner: `tb/benchmarks/mcuboot/run.py`, modes `test` and `bench`, executing profiles and variants in parallel across host CPU cores via `ThreadPoolExecutor`. Direct Python invocation requires an existing simulator binary.
- Zero-duplication crypto integration: uses `MCUBOOT_USE_PSA_CRYPTO` backed by the existing `tb/benchmarks/mbedtls/mbedtls/tf-psa-crypto` submodule; `crypto` builds swap upstream builtin `{aes.c, gcm.c, sha256.c, sha512.c, chacha20.c}` for `tb/benchmarks/mbedtls/crypto/` + `tb/benchmarks/common/rv32_zkn/`. A local `config/bootutil/crypto/aes_kw.h` implements RFC 3394 AES-KW unwrap over `PSA_ALG_ECB_NO_PADDING` (exercising `Zknd` `aes32dsmi`/`aes32dsi` in crypto builds). Upstream `mcuboot` submodule remains unmodified.
- Four compile-time bootloader profiles are verified: `rsa2048_sha256_kw_swap` (`SWAP_USING_MOVE` + `HW_ROLLBACK_PROT`), `rsa2048_sha256_kw_overwrite` (`OVERWRITE_ONLY`), `ecdsa384_sha384_kw256_swap`, and `ecdsa256_sha256_ecies_swap`.
- `harness/gen_mcuboot_images.py` invokes MCUboot's official `scripts/imgtool.py` (with an optional `cbor2` stub when `--boot-record` is unused) to generate 16 KiB / 64 KiB signed, encrypted, and security-counter-protected C fixtures into `build/benchmarks/mcuboot/gen/`.
- `hal/hal_flash_sim.c` emulates Primary (80 KiB), Secondary (80 KiB), and Scratch (4 KiB) flash areas in static `.bss` (`4096 B` sectors, `4 B` align, `0xFF` erased) with a write-fault injection hook for mid-swap power-fail recovery testing.
- `test` runs 15 functional, security, anti-rollback, revert, and power-fail recovery tests (`TEST <name> <PASS|FAIL>`). `bench` compares `reference` (`rv32im_zicsr`) vs `crypto` across isolated MCUboot crypto phases (`boot-hash-sha256/384`, `boot-kw128/256-unwrap`, `boot-aes128/256-ctr`, `boot-ecies-p256-unwrap`), end-to-end `boot_go()` cold-boot, encrypted Swap-Using-Move vs Overwrite-Only OTA, encrypted revert, and ELF section sizes.
- Builds: `build/benchmarks/mcuboot/{gen,tf_psa_gen,test_*,bench_*_{ref,crypto}}/`. RAM: **1572864** bytes; cycle limit: **400000000**.

### Performance changes

- Establish before/after results with the same toolchain, flags, inputs, memory model, and measurement interval. Keep baseline/candidate artifacts and results distinct under `build/` when needed.
- Verify outputs against known vectors or independent implementations before interpreting speedup. Preserve reference coverage; do not weaken tests or change sizes to improve a ratio.
- Inspect emitted instructions for intended acceleration and baseline contamination. Prevent constant folding/dead-code elimination in new microbenchmarks.
- Account for the one-in-flight-per-unit limit and multi-cycle units when scheduling kernels. Unit computation latency and end-to-end throughput are different measurements.
- Report workload size, cycles/instructions, speedup, and tradeoffs such as code size or added hardware. Attribute simulated results to the current model.

## Adding or Extending an Instruction

1. Confirm RV32 encoding and semantics against the relevant RISC-V specification: operand order, immediates, reserved encodings, byte/bit ordering.
2. Update operation/selection definitions in `rtl/common/rv32_crypto_pkg.sv` and affected width assumptions.
3. Extend `crypto_decoder.sv`, including rejection of neighboring illegal encodings.
4. Implement unit behavior while preserving handshakes and operand-independent timing; update datapath wiring if selection changes.
5. Check operand routing, auxiliary bits, and result ID/destination retention. New units also affect `UNIT_NUM`, one-hot widths, and enum/index mapping.
6. Update Makefile source lists, helper dependencies, and supported tests. Keep packages before importing modules.
7. Add independent semantic edge cases and decode/protocol regressions. Run the verification matrix, ACT4 where available, and integrated firmware coverage.
8. Update the instruction inventory and affected documentation/benchmarks. Do not claim extension support until the required instruction set and integration are implemented and checked.

## Failure Triage and Completion

| Symptom | First checks |
| --- | --- |
| Missing core, tests, BearSSL, or Mbed TLS headers | Recursive submodule initialization (`git submodule update --init --recursive`) and revisions |
| Missing `cocotb-config` or unsupported Python API | Active Python environment, Cocotb version, executable `PATH` |
| Assembler rejects CSR/crypto instructions | `-march`, `_zicsr`, toolchain capabilities, selected variant |
| Compile/link failure | First compiler error, include/source lists, target libc/libgcc, linker map, RAM/stack assertion |
| Firmware exit status 100 | Unexpected trap: emitted instructions, supported ISA, alignment, memory accesses |
| Simulator timeout | Issue/commit/result handshakes, backpressure, exit MMIO, legitimate workload length before raising limits |
| Zero counters or failed overhead row | `bench_init()`, `mcountinhibit`, CSR reads, core counters |
| ACT4 mismatch | Per-test compile/Sail/RTL logs, signature, decode fields, operand order, runtime configuration |
| Missing/duplicate benchmark rows or variant mismatch | UART protocol, early trap/timeout, case names/sizes, parser expectations |

- Reproduce with the narrowest target; generate waveforms when timing matters. Do not hide failures by weakening checks, swallowing exit codes, or blindly raising timeouts.
- Clean only affected build outputs when investigating stale artifacts. `make distclean` removes the entire build tree, including tools installed under `build/`, waves, and other simulation outputs; it is not a routine prerequisite.
- Before finishing, review the final diff for unrelated edits/generated files, and update `AGENTS.md` if the change alters architecture, shared libraries, workloads, or verification workflows. Summarize validation and remaining limitations, including checks that could not run.

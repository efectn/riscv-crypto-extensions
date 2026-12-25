# RTL Implementation of RISC-V Scalar Cryptography Extension

This project aims to implement the RISC-V Scalar Cryptography Extension (Zks) in RTL. The extension provides a set of instructions for performing cryptographic operations efficiently on RISC-V processors. RV32 instructions are the targetted subset and the implementation is done in SystemVerilog using CV32340X scalar core.

* All discrete units are tested using CocoTB tests located in [tb/cocotb](./tb/cocotb/) and more detailed instruction integration tests will eventually be added by comparing Spike and RTL simulation results after CV32E40X core integration.

* Zkn, Zks and Zkr subsets are currently planned to get implemented. All subsets will also get implemented according to the timing rules given in [Zkt extension specification](https://docs.riscv.org/reference/isa/v20260120/unpriv/scalar-crypto.html#crypto_scalar_zkt) section.

* It is planned to implement some PQC algorithms in the future after finalizing the Zks extension implementation.

## Project Structure

```
├── .github/                  # CI workflows, setup action, and Pages scripts
├── docs/dashboard/           # Static GitHub Pages benchmark dashboard template
├── fpga/                     # Tang Nano 20K SoC RTL, UART bootloader, firmware, tests & loader CLI
├── rtl/                      # SystemVerilog sources
│   ├── common/               # Shared packages and helper functions
│   ├── units/                # 7 scalar-crypto functional units & S-box helpers
│   ├── cv32e40x/             # CV32E40X core submodule
│   ├── crypto_decoder.sv     # RV32 scalar-crypto instruction decoder
│   ├── crypto_controller.sv  # CV-X-IF issue/commit/result FSM controller
│   ├── crypto_datapath.sv    # Operand buffering, unit dispatch, and result mux
│   ├── crypto_coprocessor.sv # Coprocessor top-level integration
│   └── cv32e40x_top.sv       # CV32E40X + coprocessor CV-X-IF integration
├── sim_model/                # Verilator C++ simulator, crt0.S, and linker script
├── tb/
│   ├── cocotb/               # Cocotb unit, controller, datapath, and coprocessor tests
│   ├── examples/             # Bare-metal smoke firmware (add.c, crypto_smoke.c)
│   ├── integration/act4/     # ACT4 compliance runner against Sail
│   └── benchmarks/
│       ├── common/           # Shared RV32 Zkn/Zks cores, runner helpers, and KATs
│       ├── instructions/     # Manual RV32 assembly CV-X-IF microbenchmarks
│       ├── algorithms/       # Standalone AES, SHA-256/512, SM3, SM4, ChaCha20
│       ├── bearssl/          # BearSSL tests, primitive & TLS 1.2 benchmarks
│       ├── mbedtls/          # Mbed TLS 4.3 tests, primitive & TLS 1.2/1.3 benchmarks
│       ├── wolfssl/          # wolfSSL/wolfCrypt tests, TLS 1.2/1.3 & DTLS 1.3
│       ├── wolfboot/         # wolfBoot secure boot & encrypted OTA benchmarks
│       └── mcuboot/          # MCUboot boot_go tests & Swap/Overwrite OTA benchmarks
├── synth/                    # Yosys/sv2v FPGA synthesis & timing scripts
├── Makefile                  # Build, test, compliance, and benchmark targets
├── LICENSE
└── README.md
```

## Configurable Unit Implementations (`AES_IMPL`, `SM4_IMPL`, `CLMUL_IMPL`)

`aes_crypto_unit`, `shangmi_crypto_unit`, and `clmul_unit` support compile-time 2-cycle backends selected via `AES_IMPL`, `SM4_IMPL`, and `CLMUL_IMPL` (passed to `make test`, `make cv32e40x-build`, and `make synth`):

- **AES & SM4 (`AES_IMPL`, `SM4_IMPL`):**
  - `bram_tbox` *(default)*: 512×32 synchronous BRAM T-box loaded via `$readmemh` (`aes_tbox.hex` / `sm4_tbox.hex`; note BRAM CPA/DPA side-channel leakage).
  - `lut_case`: combinational S-box in Stage 0 (`aes_sbox.sv` / `sm4_sbox.sv`), linear layer (`MixColumn` / `L`,`L'`) in Stage 1.
  - `lut_tbox`: input byte latched in Stage 0, 512×32 combinational T-box in Stage 1.
  - `canright`: Canright composite-field S-box in GF(((2^2)^2)^2) split across Stage 0 and Stage 1 (0 BRAM, algebraic).
- **CLMUL (`CLMUL_IMPL`):**
  - `karatsuba` *(default)*: 16-bit leaf parallel Karatsuba (Stage 0: `L`, `H`, `M` 16×16 sub-products; Stage 1: XOR combine).
  - `reverse`: bit-reversed narrow half-multiplier (computes only lower 32 product bits).
  - `baseline`: classical 32×16 (Stage 0) + 32×16 (Stage 1).

### Gowin Synthesis Comparison (Yosys / ABC9 pre-P&R)

**AES (`AES_IMPL`, with `SM4_IMPL=lut_case`):**

| `AES_IMPL` | AES LUT | AES FF | BRAM | AES Fmax (MHz) | `crypto_coprocessor` Fmax (MHz) | `cv32e40x_top` Fmax (MHz) |
|---|---:|---:|---:|---:|---:|---:|
| `bram_tbox` *(default)* | 353 | 72 | 1 (`SPX9`) | 129.9 | 70.9 | 36.3 |
| `lut_case` | 638 | 80 | 0 | 80.1 | 71.9 | 35.1 |
| `lut_tbox` | 1307 | 80 | 0 | 85.9 | 69.8 | 36.8 |
| `canright` | 657 | 84 | 0 | 76.3 | 70.1 | 36.0 |

**SM4 (`SM4_IMPL`, with `AES_IMPL=bram_tbox`):**

| `SM4_IMPL` | SM4 LUT | SM4 FF | BRAM | SM4 Fmax (MHz) | `crypto_coprocessor` Fmax (MHz) | `cv32e40x_top` Fmax (MHz) |
|---|---:|---:|---:|---:|---:|---:|
| `bram_tbox` *(default)* | 144 | 68 | 1 (`SPX9`) | 154.5 | 68.9 | 35.1 |
| `lut_case` | 361 | 80 | 0 | 83.6 | 72.1 | 37.0 |
| `lut_tbox` | 592 | 80 | 0 | 106.0 | 71.3 | 35.8 |
| `canright` | 561 | 84 | 0 | 86.3 | 68.8 | 36.9 |

**CLMUL (`CLMUL_IMPL`, with `AES_IMPL=bram_tbox`, `SM4_IMPL=bram_tbox`):**

| `CLMUL_IMPL` | CLMUL LUT | CLMUL FF | CLMUL Fmax (MHz) | `crypto_coprocessor` LUT | `crypto_coprocessor` Fmax (MHz) |
|---|---:|---:|---:|---:|---:|
| `karatsuba` *(default)* | 849 | 128 | 161.1 | 3460 | 79.1 |
| `reverse` | 492 | 99 | 114.3 | 4657 | 80.8 |
| `baseline` | 797 | 130 | 110.2 | 3915 | 79.0 |

```sh
make synth SYNTH_TOP=aes_crypto_unit FPGA_TARGET=gowin AES_IMPL=bram_tbox
make synth SYNTH_TOP=shangmi_crypto_unit FPGA_TARGET=gowin SM4_IMPL=bram_tbox
make synth SYNTH_TOP=clmul_unit FPGA_TARGET=gowin CLMUL_IMPL=karatsuba
```

## FPGA SoC (Tang Nano 20K)

The `fpga/` directory packages `cv32e40x_top` (CV32E40X + RV32 Scalar Crypto Coprocessor) into a standalone SoC for the **Sipeed Tang Nano 20K** (`GW2AR-LV18QN88C8/I7`, 27 MHz crystal → **33.75 MHz** via `rPLL` in Gowin bitstream builds):

- **Memory:** Separate 16 KiB single-port BRAMs for **IMEM** (`0x0000_0000`) and **DMEM** (`0x2000_0000`, top 2 KiB reserved for `.data` init).
- **OBI Bus & MMIO (`0x1000_0000`):** `SYS_EXIT` (`0x00`), `UART_TXDATA` (`0x04`), `UART_RXDATA` (`0x08`), `UART_STATUS` (`0x0C`), `GPIO_LED` (`0x10`, 6 LEDs), and `GPIO_BTN` (`0x14`, debounced `S2`).
- **UART & Hardware Bootloader:** 115200 8N1 UART (`16×` oversampling, 32B TX/RX FIFOs) and a CRC-32 framed hardware bootloader FSM (`PING`, `STATUS`, `ERASE`, `WRITE`, `VERIFY`, `FINALIZE`, `RUN`). Pressing `S1` resets the SoC back into bootloader mode.

### Tang Nano 20K Post-P&R Results (Gowin EDA)

Measured on the full `fpga_soc_top` bitstream built with Gowin EDA `V1.9.11.03 Education` (`GW2AR-LV18QN88C8/I7`), using the on-chip `rPLL` to run at **33.75 MHz** from the 27 MHz onboard oscillator (`Fmax = 33.762 MHz`, `0` setup/hold violations):

| Resource | Used | Utilization |
| --- | ---: | ---: |
| Logic (`10,688 LUT` + `505 ALU`) | 11,193 | 54% |
| Registers (`FF`) | 3,753 | 24% |
| CLS | 7,226 | 70% |
| BSRAM (`16 SP` IMEM/DMEM + `2 pROM` AES/SM4) | 18 | 40% |
| DSP (`1 × MULT36X36`) | 2 | 9% |
| rPLL | 1 | 50% |
| I/O Ports | 11 | 17% |

### Tests, Synthesis & Bitstream

```sh
# Build fpga_demo.elf and run all FPGA Cocotb unit + end-to-end SoC tests
make test-fpga

# Build custom FPGA firmware (outputs to build/fpga_fw/<name>.elf)
make fpga-firmware FPGA_APP=fpga/firmware/fpga_demo.c

# Pre-P&R Yosys synthesis for the full SoC
make synth SYNTH_TOP=fpga_soc_top FPGA_TARGET=gw2a

# Generate Tang Nano 20K bitstream (.fs) via sv2v + Yosys flatten + Gowin EDA (gw_sh)
python3 fpga/tools/build_gowin.py
```

### Firmware Loading (CLI & TUI)

Host CLI (`fpga/tools/uart_loader.py`, requires `pyserial`):

```sh
python3 fpga/tools/uart_loader.py -p /dev/ttyUSB1 ping
python3 fpga/tools/uart_loader.py -p /dev/ttyUSB1 flash build/fpga_fw/fpga_demo.elf --run --console
```

Interactive TUI (`fpga/tools/uart_loader_tui.py`, supports Gowin build, `openFPGALoader` SRAM/Flash programming, ELF upload, memory commands, and live UART console):

```sh
python3 -m pip install -r fpga/tools/requirements-tui.txt
python3 fpga/tools/uart_loader_tui.py
```

## To-do List:

- [x] Implement crypto units
    - [x] AES unit
    - [x] SHA unit
    - [x] Shangmi hash unit
    - [x] Shangmi crypto unit
    - [x] Xperm unit
    - [x] Clmul unit
    - [x] Bitmap unit
- [x] Implement unit tests for each crypto unit
    - [x] AES unit
    - [x] SHA unit
    - [x] Shangmi hash unit
    - [x] Shangmi crypto unit
    - [x] Xperm unit
    - [x] Clmul unit
    - [x] Bitmap unit
- [x] Scalar core integration
    - [x] Clone CV32E40X core and make it executable under Verilator with simple memory model
    - [x] Investigate XIF interface and implement it with simple dummy interface
    - [x] Create decoder unit for crypto co-processor
        - [x] Create tests including both valid and invalid instructions for the decoder unit
    - [x] Create datapath including all the subunits
        - [x] Test datapath with mock signals.
    - [x] Implement controller unit for crypto co-processor
        - [x] Imlement it as simple FSM like IDLE -> WAIT_COMMIT -> DISPATCH -> RUN states with only one outstanding instruction at a time
        - [x] Test controller with mock signals
    - [x] Integrate decoder, datapath and controller units to create a complete crypto co-processor
        - [x] Test crypto co-processor with mock signals.
        - [x] Connect it to real XIF interface and test it with real signals using the CV32E40X core
    - [ ] Improve XIF connection to core and memory model
- [x] Integration tests and benchmarks
    - [x] Testing
        - [x] Check https://github.com/riscv/riscv-crypto/blob/main/tests/compliance/test-plan-scalar.adoc plan and implement the tests for crypto co-processor
        - [x] Derive crypto tests from https://github.com/riscv/riscv-arch-test/tree/act4/tests/rv32i and run Verilator model aganist the golden-reference Spike simulator
        - [x] Implement cryptology algorithms in C using crypto instructions and run aganist test vectors
    - [x] Benchmarking
        - [x] [Instruction stream benchmarks](tb/benchmarks/README.md#instruction-stream-benchmarks) with `make benchmark-instructions`
            - [x] Measure chained and independent CPI and cycles per crypto instruction for all 34 implemented RV32 crypto instructions
            - [x] Compare grouped and interleaved AES/CLMUL, vary native add scheduling for AES and ROL, and measure an AES/add feedback chain
        - [x] Add algorithm benchmarks from https://github.com/riscv/riscv-crypto/tree/main/benchmarks
        - [x] Real-world benchmarks
            - [x] MBed TLS
            - [x] wolfSSL/wolfCrypt/wolfBoot and other wolf applications
                - [x] wolfSSL
                - [x] wolfCrypt
                - [x] wolfBoot
            - [x] BearSSL
            - [x] MCUboot
- [x] Performance Optimizations
    - [x] Improve controller and datapath to support multiple outstanding instructions by adding FIFO, scoreboard etc.
    - [x] Add pipelining to crypto units to improve throughput
    - [x] Allow speculative execution of crypto instructions to reduce latency and improve throughput
    - [x] Remove one-cycle IDLE bubble when new instruction can be issued while the other one is being retired
    - [x] Reduce one stage in 2-cycle modules by eliminating extra state and directly calculate first step during IDLE step instead of just loading the operands
    - [x] FPGA synthesis and optimizations
        - [x] Check critical paths and timing constraints for crypto co-processor and improve them if necessary
            - [x] Add alternative implementations for AES and choose T-BOX BRAM as default, since it is the fastest and smallest implementation for FPGA
            - [x] Add alternative implementations for ShangMi crypto unit
            - [x] Add alternative implementations for CLMUL unit
- [x] FPGA SoC integration and UART bootloader
    - [x] Integrate CV32E40X core and crypto co-processor into a standalone SoC targeting Sipeed Tang Nano 20K
    - [x] Implement UART bootloader with CRC-32 framing and FSM
    - [x] Implement UART loader CLI and TUI for firmware upload, run, and console access

## Future Todo:

- [ ] CVA6 core support
    - [ ] Add support for CVA6 core as RV32 and test it with sim_model
    - [ ] Check 64 bits configuration
        - [ ] Add XLEN parameter to existing units and test them with 64 bits configuration
        - [ ] Add support for 64 bits crypto instructions
    - [ ] Check CVA6 FPGA synthesis for both RV32 and RV64 configurations
- [ ] Add Zkr unit and implement it in FPGA using ring oscillator and other primitives
- [ ] Let crypto units be opt-in to reduce area and power consumption for applications that do not require them
- [ ] Research what PQC algorithms can be implemented on top of crypto coprocessor

FPGA_TARGET        ?= gowin
SYNTH_TOP          ?= aes_crypto_unit
AES_IMPL           ?= bram_tbox
SM4_IMPL           ?= bram_tbox
CLMUL_IMPL         ?= karatsuba
CRYPTO_QUEUE_DEPTH ?= 2

AES_IMPLS   := bram_tbox lut_case lut_tbox canright
SM4_IMPLS   := bram_tbox lut_case lut_tbox canright
CLMUL_IMPLS := karatsuba reverse baseline

ifeq ($(filter $(AES_IMPL),$(AES_IMPLS)),)
$(error Unknown AES_IMPL: $(AES_IMPL) (supported: $(AES_IMPLS)))
endif
ifeq ($(filter $(SM4_IMPL),$(SM4_IMPLS)),)
$(error Unknown SM4_IMPL: $(SM4_IMPL) (supported: $(SM4_IMPLS)))
endif
ifeq ($(filter $(CLMUL_IMPL),$(CLMUL_IMPLS)),)
$(error Unknown CLMUL_IMPL: $(CLMUL_IMPL) (supported: $(CLMUL_IMPLS)))
endif

AES_DEF_lut_case    := -DAES_IMPL_LUT_CASE
AES_DEF_lut_tbox    := -DAES_IMPL_LUT_TBOX
AES_DEF_canright    := -DAES_IMPL_CANRIGHT
SM4_DEF_lut_case    := -DSM4_IMPL_LUT_CASE
SM4_DEF_lut_tbox    := -DSM4_IMPL_LUT_TBOX
SM4_DEF_canright    := -DSM4_IMPL_CANRIGHT
CLMUL_DEF_reverse   := -DCLMUL_IMPL_REVERSE
CLMUL_DEF_baseline  := -DCLMUL_IMPL_BASELINE
IMPL_DEFINES        := $(AES_DEF_$(AES_IMPL)) $(SM4_DEF_$(SM4_IMPL)) $(CLMUL_DEF_$(CLMUL_IMPL))

PWD       := $(CURDIR)
RTL_DIR   := $(PWD)/rtl
BUILD_DIR := $(PWD)/build
WAVE_DIR  := $(PWD)/waves
SIM       := verilator

TEST  ?= bitmap_unit
WAVES ?= 0

CV32_DIR        := $(RTL_DIR)/cv32e40x
CV32_BUILD      := $(BUILD_DIR)/cv32e40x
CV32_BIN        := $(CV32_BUILD)/Vcv32e40x_top
CV32_CFG        := aes=$(AES_IMPL) sm4=$(SM4_IMPL) clmul=$(CLMUL_IMPL) qd=$(CRYPTO_QUEUE_DEPTH)
CV32_CFG_STAMP  := $(CV32_BUILD)/.build_config
VERILATOR_JOBS  ?= $(shell nproc)
CV32_INTERFACES := $(CV32_DIR)/rtl/cv32e40x_if_c_obi.sv $(CV32_DIR)/rtl/cv32e40x_if_xif.sv
CV32_SOURCES    := $(CV32_DIR)/rtl/include/cv32e40x_pkg.sv $(CV32_INTERFACES) \
	$(filter-out $(CV32_INTERFACES),$(wildcard $(CV32_DIR)/rtl/*.sv)) \
	$(CV32_DIR)/bhv/cv32e40x_sim_clock_gate.sv
CRYPTO_SOURCES  := $(RTL_DIR)/common/rv32_crypto_pkg.sv $(RTL_DIR)/common/rv32_utils_pkg.sv \
	$(wildcard $(RTL_DIR)/units/misc/*.sv) $(wildcard $(RTL_DIR)/units/*.sv) \
	$(RTL_DIR)/common/fifo_ctrl.sv $(RTL_DIR)/crypto_issue_queue.sv \
	$(RTL_DIR)/crypto_decoder.sv $(RTL_DIR)/crypto_controller.sv \
	$(RTL_DIR)/crypto_datapath.sv $(RTL_DIR)/crypto_coprocessor.sv

VMEM      ?=
MEM_SIZE  ?= 65536
MAX_CYCLE ?= 10000
TRACE     ?= 0

CROSS_COMPILE ?= riscv64-elf-
FW_CC         := $(CROSS_COMPILE)gcc
FW_OBJCOPY    := $(CROSS_COMPILE)objcopy
APP           ?= tb/examples/add.c
FW_BUILD      := $(BUILD_DIR)/firmware
FW_NAME       := $(basename $(notdir $(APP)))
FW_ELF        := $(FW_BUILD)/$(FW_NAME).elf
FW_VMEM       := $(FW_BUILD)/$(FW_NAME).vmem
FW_ARCH       ?= rv32im_zbkb_zbkc_zbkx_zknd_zkne_zknh_zksed_zksh
FW_FLAGS      := -march=$(FW_ARCH) -mabi=ilp32 -O2 -g -ffreestanding -fno-builtin \
	-fno-pic -fno-pie -fno-stack-protector -msmall-data-limit=0 \
	-ffunction-sections -fdata-sections -Wall -Wextra

COCOTB_FLAGS := --aes-impl $(AES_IMPL) --sm4-impl $(SM4_IMPL) --clmul-impl $(CLMUL_IMPL) \
	--queue-depth $(CRYPTO_QUEUE_DEPTH) $(if $(filter 1,$(WAVES)),--waves)
SYNTH_FLAGS  := --target $(FPGA_TARGET) --aes-impl $(AES_IMPL) --sm4-impl $(SM4_IMPL) \
	--clmul-impl $(CLMUL_IMPL) --queue-depth $(CRYPTO_QUEUE_DEPTH)
WAVE_FILE    := $(WAVE_DIR)/$(TEST).fst

.PHONY: all test test-all wave cv32e40x-build cv32e40x-run firmware firmware-run \
	act4 benchmark-algorithms benchmark-instructions \
	test-bearssl benchmark-bearssl benchmark-bearssl-tls \
	test-mbedtls benchmark-mbedtls benchmark-mbedtls-tls \
	test-wolfssl benchmark-wolfssl benchmark-wolfssl-tls benchmark-wolfssl-dtls \
	test-wolfboot benchmark-wolfboot test-mcuboot benchmark-mcuboot \
	synth synth-2cycle synth-units synth-top synth-all \
	fpga-firmware test-fpga \
	list help distclean FORCE

all: test

test:
	python3 tb/cocotb/run.py $(TEST) $(COCOTB_FLAGS)

test-all:
	python3 tb/cocotb/run.py --all $(COCOTB_FLAGS)

wave:
	@if [ -f "$(WAVE_FILE)" ]; then gtkwave "$(WAVE_FILE)"; else echo "$(WAVE_FILE) not found. Run: make test TEST=$(TEST) WAVES=1"; fi

$(CV32_CFG_STAMP): FORCE
	@mkdir -p "$(CV32_BUILD)"
	@printf '%s\n' '$(CV32_CFG)' | cmp -s - $@ || printf '%s\n' '$(CV32_CFG)' > $@

$(CV32_BIN): $(wildcard $(CV32_SOURCES)) $(CRYPTO_SOURCES) $(RTL_DIR)/cv32e40x_top.sv $(PWD)/sim_model/main.cpp $(CV32_CFG_STAMP)
	@test -f $(CV32_DIR)/rtl/include/cv32e40x_pkg.sv || { echo "CV32E40X sources missing; run: git submodule update --init --recursive"; exit 1; }
	@mkdir -p "$(CV32_BUILD)"
	$(SIM) --cc --exe --build -j $(VERILATOR_JOBS) --trace -Wno-fatal \
		--top-module cv32e40x_top --Mdir "$(CV32_BUILD)" \
		-GCRYPTO_QUEUE_DEPTH=$(CRYPTO_QUEUE_DEPTH) $(IMPL_DEFINES) \
		$(CV32_SOURCES) $(CRYPTO_SOURCES) $(RTL_DIR)/cv32e40x_top.sv $(PWD)/sim_model/main.cpp

cv32e40x-build: $(CV32_BIN)

cv32e40x-run: $(CV32_BIN)
	@test -n "$(VMEM)" || { echo "Specify a program: make cv32e40x-run VMEM=path/to/program.vmem"; exit 1; }
	$(CV32_BIN) $(TRACE) "$(VMEM)" $(MEM_SIZE) $(MAX_CYCLE)

# APP accepts C, preprocessed assembly (.S), or plain assembly (.s).
firmware: $(FW_VMEM)

$(FW_ELF): $(APP) sim_model/crt0.S sim_model/linker.ld FORCE
	@mkdir -p $(FW_BUILD)
	$(FW_CC) $(FW_FLAGS) -nostdlib -nostartfiles -static \
		-Wl,--defsym=__memory_size=$(MEM_SIZE) -T sim_model/linker.ld \
		-Wl,--gc-sections,-Map,$(FW_BUILD)/$(FW_NAME).map \
		sim_model/crt0.S $(APP) -o $@

$(FW_VMEM): $(FW_ELF)
	$(FW_OBJCOPY) -O verilog --verilog-data-width=4 $< $@

firmware-run: MAX_CYCLE = 20000
firmware-run: firmware $(CV32_BIN)
	$(CV32_BIN) $(TRACE) "$(FW_VMEM)" $(MEM_SIZE) $(MAX_CYCLE)

act4:
	python3 tb/integration/act4/run.py

benchmark-algorithms:
	python3 tb/benchmarks/algorithms/run.py

benchmark-instructions: cv32e40x-build
	CROSS_COMPILE="$(CROSS_COMPILE)" TRACE="$(TRACE)" python3 tb/benchmarks/instructions/run.py

test-bearssl: cv32e40x-build
	python3 tb/benchmarks/bearssl/run.py test

benchmark-bearssl: cv32e40x-build
	python3 tb/benchmarks/bearssl/run.py bench

benchmark-bearssl-tls: cv32e40x-build
	python3 tb/benchmarks/bearssl/run.py tls

test-mbedtls: cv32e40x-build
	python3 tb/benchmarks/mbedtls/run.py test

benchmark-mbedtls: cv32e40x-build
	python3 tb/benchmarks/mbedtls/run.py bench

benchmark-mbedtls-tls: cv32e40x-build
	python3 tb/benchmarks/mbedtls/run.py tls

test-wolfssl: cv32e40x-build
	python3 tb/benchmarks/wolfssl/run.py test

benchmark-wolfssl: cv32e40x-build
	python3 tb/benchmarks/wolfssl/run.py bench

benchmark-wolfssl-tls: cv32e40x-build
	python3 tb/benchmarks/wolfssl/run.py tls

benchmark-wolfssl-dtls: cv32e40x-build
	python3 tb/benchmarks/wolfssl/run.py dtls

test-wolfboot: cv32e40x-build
	python3 tb/benchmarks/wolfboot/run.py test

benchmark-wolfboot: cv32e40x-build
	python3 tb/benchmarks/wolfboot/run.py bench

test-mcuboot: cv32e40x-build
	python3 tb/benchmarks/mcuboot/run.py test

benchmark-mcuboot: cv32e40x-build
	python3 tb/benchmarks/mcuboot/run.py bench

synth:
	python3 synth/run_yosys.py $(SYNTH_FLAGS) $(SYNTH_TOP)

synth-2cycle:
	python3 synth/run_yosys.py $(SYNTH_FLAGS) 2cycle

synth-units:
	python3 synth/run_yosys.py $(SYNTH_FLAGS) --summary-only units

synth-top:
	python3 synth/run_yosys.py $(SYNTH_FLAGS) cv32e40x_top

synth-all:
	python3 synth/run_yosys.py $(SYNTH_FLAGS) --summary-only all

FPGA_APP      ?= fpga/firmware/fpga_demo.c
FPGA_FW_BUILD := $(BUILD_DIR)/fpga_fw
FPGA_FW_NAME  := $(basename $(notdir $(FPGA_APP)))
FPGA_FW_ELF   := $(FPGA_FW_BUILD)/$(FPGA_FW_NAME).elf
FPGA_FW_FLAGS := -march=$(FW_ARCH) -mabi=ilp32 -mstrict-align -O2 -ffreestanding \
	-fno-pic -fno-pie -msmall-data-limit=0 -ffunction-sections -fdata-sections \
	-nostdlib -nostartfiles -static -Wl,--gc-sections -Ifpga/firmware

fpga-firmware:
	@mkdir -p $(FPGA_FW_BUILD)
	$(FW_CC) $(FPGA_FW_FLAGS) -T fpga/firmware/fpga_linker.ld \
		fpga/firmware/fpga_crt0.S $(FPGA_APP) -o $(FPGA_FW_ELF)

$(FPGA_FW_BUILD)/fpga_demo.elf: fpga/firmware/fpga_linker.ld fpga/firmware/fpga_crt0.S fpga/firmware/fpga_mmio.h fpga/firmware/fpga_demo.c
	@mkdir -p $(FPGA_FW_BUILD)
	$(FW_CC) $(FPGA_FW_FLAGS) -T fpga/firmware/fpga_linker.ld \
		fpga/firmware/fpga_crt0.S fpga/firmware/fpga_demo.c -o $@

test-fpga: $(FPGA_FW_BUILD)/fpga_demo.elf
	python3 fpga/tb/run.py --all $(if $(filter 1,$(WAVES)),--waves)

list:
	@echo "Cocotb RTL tests:"
	@echo "  make test [TEST=$(TEST)] [WAVES=1] [CRYPTO_QUEUE_DEPTH=$(CRYPTO_QUEUE_DEPTH)]"
	@echo "  make test-all [WAVES=1]              # run all Cocotb unit & coprocessor tests"
	@echo "  make test-fpga [WAVES=1]             # build fpga_demo.elf and run all FPGA SoC Cocotb tests"
	@echo "  make fpga-firmware [FPGA_APP=fpga/firmware/fpga_demo.c]"
	@echo "  make wave [TEST=$(TEST)]             # open waves/<TEST>.fst in GTKWave"
	@echo ""
	@echo "Simulator & firmware:"
	@echo "  make cv32e40x-build                  # build the CV32E40X Verilator simulator"
	@echo "  make cv32e40x-run VMEM=prog.vmem [TRACE=1] [MEM_SIZE=65536] [MAX_CYCLE=10000]"
	@echo "  make firmware [APP=tb/examples/add.c] [CROSS_COMPILE=riscv64-elf-]"
	@echo "  make firmware-run [APP=path/to/prog.c|.S|.s] [MAX_CYCLE=20000]"
	@echo ""
	@echo "Compliance & benchmarks:"
	@echo "  make act4                            # RV32 scalar crypto compliance tests vs Sail"
	@echo "  make benchmark-algorithms            # standalone crypto algorithm benchmarks"
	@echo "  make benchmark-instructions [TRACE=1]# RV32 crypto instruction stream benchmarks"
	@echo "  make test-{bearssl,mbedtls,wolfssl,wolfboot,mcuboot}"
	@echo "  make benchmark-{bearssl,mbedtls,wolfssl,wolfboot,mcuboot}"
	@echo "  make benchmark-{bearssl-tls,mbedtls-tls,wolfssl-tls,wolfssl-dtls}"
	@echo ""
	@echo "FPGA synthesis (FPGA_TARGET=$(FPGA_TARGET), AES_IMPL=$(AES_IMPL), SM4_IMPL=$(SM4_IMPL), CLMUL_IMPL=$(CLMUL_IMPL)):"
	@echo "  make synth [SYNTH_TOP=$(SYNTH_TOP)]  # synthesize a single module"
	@echo "  make synth-2cycle                    # synthesize 2-cycle units (AES, CLMUL, SM4)"
	@echo "  make synth-units                     # synthesize all 7 functional units"
	@echo "  make synth-top                       # synthesize full cv32e40x_top"
	@echo "  make synth-all                       # synthesize all units + coprocessor + top"
	@echo ""
	@echo "Cleanup:"
	@echo "  make distclean                       # remove build/, waves/, and generated artifacts"

help: list

distclean:
	rm -rf $(BUILD_DIR) $(WAVE_DIR) sim_build __pycache__ tb/cocotb/__pycache__
	rm -f results.xml dump.vcd *.vcd *.fst

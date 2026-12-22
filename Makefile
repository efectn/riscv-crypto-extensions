# Yosys FPGA synthesis target (supported: gowin, xc7, xcu, xcup, ecp5, ice40_hx, ice40_up)
FPGA_TARGET ?= gowin
SYNTH_TOP ?= aes_crypto_unit
# AES / SM4 / CLMUL implementations
AES_IMPL ?= bram_tbox
AES_IMPLS := bram_tbox lut_case lut_tbox canright
SM4_IMPL ?= bram_tbox
SM4_IMPLS := bram_tbox lut_case lut_tbox canright
CLMUL_IMPL ?= karatsuba
CLMUL_IMPLS := karatsuba reverse baseline
CRYPTO_QUEUE_DEPTH ?= 2

ifeq ($(filter $(AES_IMPL),$(AES_IMPLS)),)
$(error Unknown AES_IMPL: $(AES_IMPL) (supported: $(AES_IMPLS)))
endif
ifeq ($(filter $(SM4_IMPL),$(SM4_IMPLS)),)
$(error Unknown SM4_IMPL: $(SM4_IMPL) (supported: $(SM4_IMPLS)))
endif
ifeq ($(filter $(CLMUL_IMPL),$(CLMUL_IMPLS)),)
$(error Unknown CLMUL_IMPL: $(CLMUL_IMPL) (supported: $(CLMUL_IMPLS)))
endif

SIM := verilator
TOPLEVEL_LANG := verilog

PWD := $(shell pwd)
RTL_DIR := $(PWD)/rtl
TB_DIR := $(PWD)/tb/cocotb
BUILD_DIR := $(PWD)/build
WAVE_DIR := $(PWD)/waves

TEST ?= bitmap_unit
# Enable an FST waveform for supported simulators with `make test WAVES=1`.
WAVES ?= 0

CV32_DIR := $(RTL_DIR)/cv32e40x
CV32_BUILD := $(BUILD_DIR)/cv32e40x
VERILATOR_JOBS ?= $(shell nproc)
CV32_INTERFACES := $(CV32_DIR)/rtl/cv32e40x_if_c_obi.sv $(CV32_DIR)/rtl/cv32e40x_if_xif.sv
CV32_SOURCES := $(CV32_DIR)/rtl/include/cv32e40x_pkg.sv $(CV32_INTERFACES) \
	$(filter-out $(CV32_INTERFACES),$(wildcard $(CV32_DIR)/rtl/*.sv)) \
	$(CV32_DIR)/bhv/cv32e40x_sim_clock_gate.sv
CRYPTO_SOURCES := $(RTL_DIR)/common/rv32_crypto_pkg.sv $(RTL_DIR)/common/rv32_utils_pkg.sv \
	$(wildcard $(RTL_DIR)/units/misc/*.sv) $(wildcard $(RTL_DIR)/units/*.sv) \
	$(RTL_DIR)/common/fifo_ctrl.sv $(RTL_DIR)/crypto_issue_queue.sv \
	$(RTL_DIR)/crypto_decoder.sv $(RTL_DIR)/crypto_controller.sv \
	$(RTL_DIR)/crypto_datapath.sv $(RTL_DIR)/crypto_coprocessor.sv
VMEM ?=
MEM_SIZE ?= 65536
MAX_CYCLE ?= 10000
TRACE ?= 0

CROSS_COMPILE ?= riscv64-elf-
FW_CC := $(CROSS_COMPILE)gcc
FW_OBJCOPY := $(CROSS_COMPILE)objcopy
APP ?= tb/examples/add.c
FW_BUILD := $(BUILD_DIR)/firmware
FW_NAME := $(basename $(notdir $(APP)))
FW_ELF := $(FW_BUILD)/$(FW_NAME).elf
FW_VMEM := $(FW_BUILD)/$(FW_NAME).vmem
FW_ARCH ?= rv32im_zbkb_zbkc_zbkx_zknd_zkne_zknh_zksed_zksh
FW_FLAGS := -march=$(FW_ARCH) -mabi=ilp32 -O2 -g -ffreestanding -fno-builtin \
	-fno-pic -fno-pie -fno-stack-protector -msmall-data-limit=0 \
	-ffunction-sections -fdata-sections -Wall -Wextra

TESTS := bitmap_unit nist_hash_unit shangmi_hash_unit aes_crypto_unit \
         shangmi_crypto_unit clmul_unit xperm_unit fifo_ctrl decoder datapath controller coprocessor

ifeq ($(filter $(TEST),$(TESTS)),)
$(error Unknown test: $(TEST))
endif

TOPLEVEL := $(TEST)
MODULE := test_$(TEST)

ifeq ($(TEST),fifo_ctrl)
VERILOG_SOURCES := $(RTL_DIR)/common/fifo_ctrl.sv
else ifeq ($(TEST),datapath)
TOPLEVEL := crypto_datapath
VERILOG_SOURCES := $(CV32_DIR)/rtl/include/cv32e40x_pkg.sv \
    $(RTL_DIR)/common/rv32_crypto_pkg.sv $(RTL_DIR)/common/rv32_utils_pkg.sv \
    $(wildcard $(RTL_DIR)/units/misc/*.sv) $(wildcard $(RTL_DIR)/units/*.sv) \
    $(RTL_DIR)/crypto_datapath.sv
else ifeq ($(TEST),controller)
TOPLEVEL := crypto_controller
VERILOG_SOURCES := $(RTL_DIR)/common/fifo_ctrl.sv \
    $(RTL_DIR)/crypto_issue_queue.sv \
    $(RTL_DIR)/crypto_controller.sv
else ifeq ($(TEST),coprocessor)
TOPLEVEL := crypto_coprocessor
VERILOG_SOURCES := $(CV32_DIR)/rtl/include/cv32e40x_pkg.sv \
    $(RTL_DIR)/common/rv32_crypto_pkg.sv \
    $(RTL_DIR)/common/rv32_utils_pkg.sv \
    $(RTL_DIR)/common/fifo_ctrl.sv \
    $(wildcard $(RTL_DIR)/units/misc/*.sv) \
    $(wildcard $(RTL_DIR)/units/*.sv) \
    $(RTL_DIR)/crypto_decoder.sv \
    $(RTL_DIR)/crypto_issue_queue.sv \
    $(RTL_DIR)/crypto_controller.sv \
    $(RTL_DIR)/crypto_datapath.sv \
    $(RTL_DIR)/crypto_coprocessor.sv
else
EXTRA_SOURCES_clmul_unit := units/misc/clmul_cores.sv
EXTRA_SOURCES_aes_crypto_unit := units/misc/aes_mixcolumn.sv units/misc/aes_sbox.sv \
    units/misc/aes_sbox_canright.sv units/misc/aes_tbox.sv units/misc/aes_tbox_bram.sv \
    units/misc/aes_cores.sv
EXTRA_SOURCES_shangmi_crypto_unit := units/misc/sm4_sbox.sv \
    units/misc/sm4_sbox_canright.sv units/misc/sm4_tbox.sv units/misc/sm4_tbox_bram.sv \
    units/misc/sm4_cores.sv
ifeq ($(TEST),decoder)
TOPLEVEL := crypto_decoder
UNIT_SOURCE := crypto_decoder.sv
else
UNIT_SOURCE := units/$(TEST).sv
endif

# Packages always appear before the unit that imports them.
VERILOG_SOURCES := $(addprefix $(RTL_DIR)/, \
    common/rv32_crypto_pkg.sv common/rv32_utils_pkg.sv \
    $(EXTRA_SOURCES_$(TEST)) $(UNIT_SOURCE))
endif

AES_DEFINES :=
ifeq ($(AES_IMPL),lut_case)
AES_DEFINES += -DAES_IMPL_LUT_CASE
else ifeq ($(AES_IMPL),lut_tbox)
AES_DEFINES += -DAES_IMPL_LUT_TBOX
else ifeq ($(AES_IMPL),canright)
AES_DEFINES += -DAES_IMPL_CANRIGHT
endif

SM4_DEFINES :=
ifeq ($(SM4_IMPL),lut_case)
SM4_DEFINES += -DSM4_IMPL_LUT_CASE
else ifeq ($(SM4_IMPL),lut_tbox)
SM4_DEFINES += -DSM4_IMPL_LUT_TBOX
else ifeq ($(SM4_IMPL),canright)
SM4_DEFINES += -DSM4_IMPL_CANRIGHT
endif

CLMUL_DEFINES :=
ifeq ($(CLMUL_IMPL),reverse)
CLMUL_DEFINES += -DCLMUL_IMPL_REVERSE
else ifeq ($(CLMUL_IMPL),baseline)
CLMUL_DEFINES += -DCLMUL_IMPL_BASELINE
endif

SIM_BUILD := $(BUILD_DIR)/sim_$(TEST)$(if $(filter-out bram_tbox,$(AES_IMPL)),_aes_$(AES_IMPL))$(if $(filter-out bram_tbox,$(SM4_IMPL)),_sm4_$(SM4_IMPL))$(if $(filter-out karatsuba,$(CLMUL_IMPL)),_clmul_$(CLMUL_IMPL))$(if $(filter 1,$(WAVES)),_waves)
COCOTB_RESULTS_FILE := $(BUILD_DIR)/results_$(TEST).xml
WAVE_FILE := $(WAVE_DIR)/$(TEST).fst
export PYTHONPATH := $(TB_DIR):$(PYTHONPATH)
export COCOTB_RESOLVE_X := ZEROS

EXTRA_ARGS := -Wall -Wno-UNUSEDPARAM --timescale 1ns/1ps
EXTRA_ARGS += -I$(RTL_DIR)/common -I$(RTL_DIR)/units $(AES_DEFINES) $(SM4_DEFINES) $(CLMUL_DEFINES)
ifneq ($(filter $(TEST),controller coprocessor),)
EXTRA_ARGS += -GQUEUE_DEPTH=$(CRYPTO_QUEUE_DEPTH)
endif

ifeq ($(WAVES),1)
EXTRA_ARGS += --trace --trace-fst --trace-structs
SIM_ARGS += --trace --trace-file $(WAVE_FILE)
endif

.PHONY: all test bitmap nist-hash sm3-hash clmul xperm wave list distclean help cv32e40x-build cv32e40x-run
.PHONY: firmware firmware-run act4 benchmark-algorithms test-bearssl benchmark-bearssl benchmark-bearssl-tls test-mbedtls benchmark-mbedtls benchmark-mbedtls-tls test-wolfssl benchmark-wolfssl benchmark-wolfssl-tls benchmark-wolfssl-dtls test-wolfboot benchmark-wolfboot test-mcuboot benchmark-mcuboot FORCE
.PHONY: benchmark-instructions synth synth-2cycle synth-units synth-top synth-all
all: test

test:
	@mkdir -p $(BUILD_DIR) $(WAVE_DIR) $(SIM_BUILD)
	$(MAKE) sim SIM=$(SIM) TOPLEVEL_LANG=$(TOPLEVEL_LANG) TOPLEVEL=$(TOPLEVEL) COCOTB_TEST_MODULES=$(MODULE) VERILOG_SOURCES="$(VERILOG_SOURCES)" SIM_BUILD=$(SIM_BUILD) COCOTB_RESULTS_FILE=$(COCOTB_RESULTS_FILE) EXTRA_ARGS="$(EXTRA_ARGS)" SIM_ARGS="$(SIM_ARGS)"

cv32e40x-build:
	@test -f $(CV32_DIR)/rtl/include/cv32e40x_pkg.sv || { echo "CV32E40X sources missing; run: git submodule update --init --recursive"; exit 1; }
	@mkdir -p "$(CV32_BUILD)"
	$(SIM) --cc --exe --build -j $(VERILATOR_JOBS) --trace -Wno-fatal \
		--top-module cv32e40x_top --Mdir "$(CV32_BUILD)" -GCRYPTO_QUEUE_DEPTH=$(CRYPTO_QUEUE_DEPTH) $(AES_DEFINES) $(SM4_DEFINES) $(CLMUL_DEFINES) \
		$(CV32_SOURCES) $(CRYPTO_SOURCES) $(RTL_DIR)/cv32e40x_top.sv $(PWD)/sim_model/main.cpp

cv32e40x-run:
	@test -n "$(VMEM)" || { echo "Specify a program: make cv32e40x-run VMEM=path/to/program.vmem"; exit 1; }
	$(MAKE) cv32e40x-build
	$(CV32_BUILD)/Vcv32e40x_top $(TRACE) "$(VMEM)" $(MEM_SIZE) $(MAX_CYCLE)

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
firmware-run: firmware
	$(MAKE) cv32e40x-run VMEM=$(FW_VMEM) MAX_CYCLE=$(MAX_CYCLE)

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
	python3 synth/run_yosys.py --target $(FPGA_TARGET) --aes-impl $(AES_IMPL) --sm4-impl $(SM4_IMPL) --clmul-impl $(CLMUL_IMPL) --queue-depth $(CRYPTO_QUEUE_DEPTH) $(SYNTH_TOP)

synth-2cycle:
	python3 synth/run_yosys.py --target $(FPGA_TARGET) --aes-impl $(AES_IMPL) --sm4-impl $(SM4_IMPL) --clmul-impl $(CLMUL_IMPL) 2cycle

synth-units:
	python3 synth/run_yosys.py --target $(FPGA_TARGET) --aes-impl $(AES_IMPL) --sm4-impl $(SM4_IMPL) --clmul-impl $(CLMUL_IMPL) --summary-only units

synth-top:
	python3 synth/run_yosys.py --target $(FPGA_TARGET) --aes-impl $(AES_IMPL) --sm4-impl $(SM4_IMPL) --clmul-impl $(CLMUL_IMPL) --queue-depth $(CRYPTO_QUEUE_DEPTH) cv32e40x_top

synth-all:
	python3 synth/run_yosys.py --target $(FPGA_TARGET) --aes-impl $(AES_IMPL) --sm4-impl $(SM4_IMPL) --clmul-impl $(CLMUL_IMPL) --queue-depth $(CRYPTO_QUEUE_DEPTH) --summary-only all

wave:
	@if [ -f $(WAVE_FILE) ]; then gtkwave $(WAVE_FILE); else echo "$(WAVE_FILE) not found. Run: make test TEST=$(TEST) WAVES=1"; fi

list:
	@echo "  make test TEST=fifo_ctrl  # run the cocotb FIFO slot-control tests"
	@echo "  make test TEST=datapath  # run the cocotb datapath test"
	@echo "  make test TEST=controller  # run the cocotb controller test"
	@echo "  make test TEST=bitmap_unit WAVES=1  # generate an FST waveform"
	@echo "  make cv32e40x-build  # build the CV32E40X C++ simulator"
	@echo "  make cv32e40x-run VMEM=program.vmem [TRACE=1] [MEM_SIZE=65536] [MAX_CYCLE=1000]"
	@echo "  make firmware [APP=tb/examples/add.c] [CROSS_COMPILE=riscv64-elf-]"
	@echo "  make firmware-run [APP=path/to/program.c|.S|.s] [MAX_CYCLE=20000]"
	@echo "  make act4  # run RV32 scalar crypto integration tests against Sail"
	@echo "  make benchmark-algorithms  # run the crypto algorithm benchmarks"
	@echo "  make benchmark-instructions [TRACE=1]  # run the RV32 crypto instruction streams"
	@echo "  make test-bearssl  # run BearSSL RV32 Zkn functional tests"
	@echo "  make benchmark-bearssl  # run BearSSL RV32 Zkn benchmarks"
	@echo "  make benchmark-bearssl-tls  # run BearSSL TLS 1.2 loopback benchmark"
	@echo "  make test-mbedtls  # run Mbed TLS 4.x RV32 Zkn functional tests"
	@echo "  make benchmark-mbedtls  # run Mbed TLS 4.x RV32 Zkn benchmarks"
	@echo "  make benchmark-mbedtls-tls  # run Mbed TLS 4.x TLS 1.2/1.3 loopback benchmark"
	@echo "  make test-wolfssl  # run wolfCrypt RV32 Zkn+Zks functional tests"
	@echo "  make benchmark-wolfssl  # run wolfCrypt RV32 Zkn+Zks benchmarks"
	@echo "  make benchmark-wolfssl-tls  # run wolfSSL TLS 1.2/1.3 loopback benchmark"
	@echo "  make benchmark-wolfssl-dtls  # run wolfSSL DTLS 1.3 loopback benchmark"
	@echo "  make test-wolfboot  # run wolfBoot RV32 Zkn security tests"
	@echo "  make benchmark-wolfboot  # run wolfBoot Secure Boot & OTA benchmarks"
	@echo "  make test-mcuboot  # run MCUboot RV32 Zkn security & power-fail tests"
	@echo "  make benchmark-mcuboot  # run MCUboot Secure Boot & OTA benchmarks"
	@echo "  make synth [SYNTH_TOP=aes_crypto_unit] [FPGA_TARGET=$(FPGA_TARGET)] [AES_IMPL=$(AES_IMPL)] [SM4_IMPL=$(SM4_IMPL)] [CLMUL_IMPL=$(CLMUL_IMPL)]  # sv2v + Yosys FPGA synthesis & timing"
	@echo "  make synth-2cycle [FPGA_TARGET=$(FPGA_TARGET)]  # synthesize 2-cycle units (AES, CLMUL, SM4)"
	@echo "  make synth-units [FPGA_TARGET=$(FPGA_TARGET)]  # synthesize all 7 functional units"
	@echo "  make synth-top [FPGA_TARGET=$(FPGA_TARGET)]  # synthesize full cv32e40x_top (core + coprocessor)"
	@echo "  make synth-all [FPGA_TARGET=$(FPGA_TARGET)]  # synthesize all units + decoder/controller/datapath/coprocessor + cv32e40x_top"

distclean:
	rm -rf $(BUILD_DIR) $(WAVE_DIR) sim_build __pycache__ tb/cocotb/__pycache__
	rm -f results.xml dump.vcd *.vcd *.fst

help: list

# The standalone C++ simulator does not require cocotb.
ifneq ($(strip $(MAKECMDGOALS)),)
ifeq ($(strip $(filter-out cv32e40x-build cv32e40x-run firmware firmware-run act4 benchmark-algorithms benchmark-instructions test-bearssl benchmark-bearssl benchmark-bearssl-tls test-mbedtls benchmark-mbedtls benchmark-mbedtls-tls test-wolfssl benchmark-wolfssl benchmark-wolfssl-tls benchmark-wolfssl-dtls test-wolfboot benchmark-wolfboot test-mcuboot benchmark-mcuboot synth synth-2cycle synth-units synth-top synth-all help list,$(MAKECMDGOALS))),)
SKIP_COCOTB := 1
endif
endif
ifneq ($(SKIP_COCOTB),1)
include $(shell cocotb-config --makefiles)/Makefile.sim
endif

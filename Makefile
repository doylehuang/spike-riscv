# ==============================================================================
# RISC-V 64-bit Bare-Metal & FreeRTOS SoC Demo + Spike MMIO Plugins Makefile
# ==============================================================================

BUILD_DIR   := build

# Target RISC-V 64-bit bare-metal toolchain
RISCV_PREFIX ?= riscv64-unknown-elf-
CC           := $(RISCV_PREFIX)gcc
OBJDUMP      := $(RISCV_PREFIX)objdump
OBJCOPY      := $(RISCV_PREFIX)objcopy
SIZE         := $(RISCV_PREFIX)size

# Host C++ toolchain for Spike MMIO plugins
HOST_CXX     := g++
SPIKE        := spike

# RISC-V compiler & linker flags (RV64IMAC bare-metal, medany memory model)
ARCH_FLAGS   := -march=rv64imac_zicsr_zifencei -mabi=lp64 -mcmodel=medany
CFLAGS       := $(ARCH_FLAGS) -O2 -g -Wall -Wextra -Werror \
                -ffreestanding -fno-builtin -fno-common -nostdlib \
                -Ifirmware
ASFLAGS      := $(ARCH_FLAGS) -g -Ifirmware
LDFLAGS      := $(ARCH_FLAGS) -T linker.ld -nostdlib -Wl,--gc-sections -Wl,-Map=$(BUILD_DIR)/soc_demo.map

# Spike plugin C++ flags (uses installed Spike headers & libriscv)
SPIKE_CFLAGS  := $(shell pkg-config --cflags riscv-riscv 2>/dev/null || echo -I/usr/local/include)
SPIKE_LIBS    := $(shell pkg-config --libs riscv-riscv 2>/dev/null || echo -L/usr/local/lib -Wl,-rpath,/usr/local/lib -lriscv)
HOST_CXXFLAGS := -std=c++17 -O2 -fPIC -shared -Wall -Wextra $(SPIKE_CFLAGS)

# Shared peripheral drivers & freestanding libs
COMMON_DRV_SRCS := firmware/drivers/htif.c \
                   firmware/drivers/uart.c \
                   firmware/drivers/clint.c \
                   firmware/drivers/plic.c \
                   firmware/drivers/i2c.c \
                   firmware/drivers/mailbox.c \
                   firmware/drivers/gpio.c \
                   firmware/lib/string.c \
                   firmware/lib/printf.c

# ------------------------------------------------------------------------------
# 1. Bare-Metal Demo Target
# ------------------------------------------------------------------------------
ASM_SRCS := firmware/arch/start.S
C_SRCS   := firmware/arch/trap.c $(COMMON_DRV_SRCS) firmware/main.c

OBJS := $(patsubst %.S,$(BUILD_DIR)/%.o,$(ASM_SRCS)) \
        $(patsubst %.c,$(BUILD_DIR)/%.o,$(C_SRCS))

ELF  := $(BUILD_DIR)/soc_demo.elf
BIN  := $(BUILD_DIR)/soc_demo.bin
DUMP := $(BUILD_DIR)/soc_demo.dump

# ------------------------------------------------------------------------------
# 2. FreeRTOS RV64 Target (Official FreeRTOS-Kernel + Spike Peripherals)
# ------------------------------------------------------------------------------
FREERTOS_DIR      := third_party/FreeRTOS-Kernel
FREERTOS_PORT_DIR := $(FREERTOS_DIR)/portable/GCC/RISC-V
FREERTOS_EXT_DIR  := $(FREERTOS_PORT_DIR)/chip_specific_extensions/RISCV_MTIME_CLINT_no_extensions

FREERTOS_INC := -Ifreertos \
                -Ifreertos/compat \
                -Ifirmware \
                -Ifirmware/lib \
                -I$(FREERTOS_DIR)/include \
                -I$(FREERTOS_PORT_DIR) \
                -I$(FREERTOS_EXT_DIR)

FREERTOS_CFLAGS  := $(ARCH_FLAGS) -O2 -g -Wall -Wextra \
                    -ffreestanding -fno-builtin -fno-common -nostdlib \
                    $(FREERTOS_INC)
FREERTOS_ASFLAGS := $(ARCH_FLAGS) -g $(FREERTOS_INC)
FREERTOS_LDFLAGS := $(ARCH_FLAGS) -T freertos/freertos_linker.ld -nostdlib \
                    -Wl,--gc-sections -Wl,-Map=$(BUILD_DIR)/freertos_demo.map

FREERTOS_ASM_SRCS := freertos/start_freertos.S \
                     $(FREERTOS_PORT_DIR)/portASM.S

FREERTOS_C_SRCS   := $(FREERTOS_DIR)/tasks.c \
                     $(FREERTOS_DIR)/queue.c \
                     $(FREERTOS_DIR)/list.c \
                     $(FREERTOS_DIR)/timers.c \
                     $(FREERTOS_DIR)/event_groups.c \
                     $(FREERTOS_DIR)/stream_buffer.c \
                     $(FREERTOS_DIR)/portable/MemMang/heap_4.c \
                     $(FREERTOS_PORT_DIR)/port.c \
                     $(COMMON_DRV_SRCS) \
                     freertos/port_platform.c \
                     freertos/main_freertos.c

FREERTOS_OBJS := $(patsubst %.S,$(BUILD_DIR)/freertos/%.o,$(FREERTOS_ASM_SRCS)) \
                 $(patsubst %.c,$(BUILD_DIR)/freertos/%.o,$(FREERTOS_C_SRCS))

FREERTOS_ELF  := $(BUILD_DIR)/freertos_demo.elf
FREERTOS_BIN  := $(BUILD_DIR)/freertos_demo.bin
FREERTOS_DUMP := $(BUILD_DIR)/freertos_demo.dump

# ------------------------------------------------------------------------------
# 3. Spike MMIO Peripheral Plugins (shared by Bare-Metal & FreeRTOS)
# ------------------------------------------------------------------------------
PLUGIN_SRCS := plugins/i2c_device.cc \
               plugins/mailbox_device.cc \
               plugins/gpio_device.cc
PLUGIN_SO   := $(BUILD_DIR)/libperipherals.so

SPIKE_PLUGINS := --extlib=$(CURDIR)/$(PLUGIN_SO) \
                 --device=i2c_ctrl \
                 --device=mailbox \
                 --device=gpio_ctrl

SPIKE_FLAGS := -p2 --isa=rv64imafdc $(SPIKE_PLUGINS)

.PHONY: all baremetal freertos run run-single run-freertos dts dump dump-freertos debug debug-freertos clean

all: baremetal freertos

baremetal: $(ELF) $(BIN) $(PLUGIN_SO)

freertos: $(FREERTOS_ELF) $(FREERTOS_BIN) $(PLUGIN_SO)

# Bare-metal build rules
$(BUILD_DIR)/%.o: %.S
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(ELF): $(OBJS) linker.ld
	$(CC) $(LDFLAGS) $(OBJS) -lgcc -o $@
	$(SIZE) $@

$(BIN): $(ELF)
	$(OBJCOPY) -O binary $< $@

$(DUMP): $(ELF)
	$(OBJDUMP) -D -S $< > $@

# FreeRTOS build rules
$(BUILD_DIR)/freertos/%.o: %.S
	@mkdir -p $(dir $@)
	$(CC) $(FREERTOS_ASFLAGS) -c $< -o $@

$(BUILD_DIR)/freertos/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(FREERTOS_CFLAGS) -c $< -o $@

$(FREERTOS_ELF): $(FREERTOS_OBJS) freertos/freertos_linker.ld
	$(CC) $(FREERTOS_LDFLAGS) $(FREERTOS_OBJS) -lgcc -o $@
	$(SIZE) $@

$(FREERTOS_BIN): $(FREERTOS_ELF)
	$(OBJCOPY) -O binary $< $@

$(FREERTOS_DUMP): $(FREERTOS_ELF)
	$(OBJDUMP) -D -S $< > $@

# Spike MMIO plugin build rule
$(PLUGIN_SO): $(PLUGIN_SRCS)
	@mkdir -p $(BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) $(PLUGIN_SRCS) $(SPIKE_LIBS) -o $@

# Run Bare-Metal dual-hart (-p2) SoC simulation on Spike
run: baremetal
	$(SPIKE) $(SPIKE_FLAGS) $(ELF)

# Run Bare-Metal single-hart (-p1) simulation on Spike
run-single: baremetal
	$(SPIKE) -p1 --isa=rv64imafdc $(SPIKE_PLUGINS) $(ELF)

# Run FreeRTOS RV64 system on Spike
run-freertos: freertos
	$(SPIKE) -p1 --isa=rv64imafdc $(SPIKE_PLUGINS) $(FREERTOS_ELF)

# Dump generated Device Tree Source
dts: baremetal
	$(SPIKE) $(SPIKE_FLAGS) --dump-dts $(ELF)

dump: $(DUMP)
	@echo "Disassembly written to $(DUMP)"

dump-freertos: $(FREERTOS_DUMP)
	@echo "FreeRTOS disassembly written to $(FREERTOS_DUMP)"

debug: baremetal
	$(SPIKE) -d $(SPIKE_FLAGS) $(ELF)

debug-freertos: freertos
	$(SPIKE) -d -p1 --isa=rv64imafdc $(SPIKE_PLUGINS) $(FREERTOS_ELF)

clean:
	rm -rf $(BUILD_DIR)

# ==============================================================================
# RISC-V 64-bit Bare-Metal SoC Demo + Spike MMIO Peripheral Plugins Makefile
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
SPIKE_CFLAGS := $(shell pkg-config --cflags riscv-riscv 2>/dev/null || echo -I/usr/local/include)
SPIKE_LIBS   := $(shell pkg-config --libs riscv-riscv 2>/dev/null || echo -L/usr/local/lib -Wl,-rpath,/usr/local/lib -lriscv)
HOST_CXXFLAGS := -std=c++17 -O2 -fPIC -shared -Wall -Wextra $(SPIKE_CFLAGS)

# Firmware sources
ASM_SRCS := firmware/arch/start.S
C_SRCS   := firmware/arch/trap.c \
            firmware/drivers/htif.c \
            firmware/drivers/uart.c \
            firmware/drivers/clint.c \
            firmware/drivers/plic.c \
            firmware/drivers/i2c.c \
            firmware/drivers/mailbox.c \
            firmware/drivers/gpio.c \
            firmware/lib/string.c \
            firmware/lib/printf.c \
            firmware/main.c

OBJS := $(patsubst %.S,$(BUILD_DIR)/%.o,$(ASM_SRCS)) \
        $(patsubst %.c,$(BUILD_DIR)/%.o,$(C_SRCS))

# Spike MMIO plugin sources
PLUGIN_SRCS := plugins/i2c_device.cc \
               plugins/mailbox_device.cc \
               plugins/gpio_device.cc

ELF         := $(BUILD_DIR)/soc_demo.elf
BIN         := $(BUILD_DIR)/soc_demo.bin
DUMP        := $(BUILD_DIR)/soc_demo.dump
PLUGIN_SO   := $(BUILD_DIR)/libperipherals.so

# Spike invocation flags (2 harts + custom MMIO devices)
SPIKE_FLAGS := -p2 --isa=rv64imafdc \
               --extlib=$(CURDIR)/$(PLUGIN_SO) \
               --device=i2c_ctrl \
               --device=mailbox \
               --device=gpio_ctrl

.PHONY: all run run-single dts dump debug clean

all: $(ELF) $(BIN) $(PLUGIN_SO)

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

$(PLUGIN_SO): $(PLUGIN_SRCS)
	@mkdir -p $(BUILD_DIR)
	$(HOST_CXX) $(HOST_CXXFLAGS) $(PLUGIN_SRCS) $(SPIKE_LIBS) -o $@

# Run dual-hart (-p2) SoC simulation on Spike
run: all
	$(SPIKE) $(SPIKE_FLAGS) $(ELF)

# Run single-hart (-p1) simulation on Spike
run-single: all
	$(SPIKE) -p1 --isa=rv64imafdc \
		--extlib=$(CURDIR)/$(PLUGIN_SO) \
		--device=i2c_ctrl --device=mailbox --device=gpio_ctrl \
		$(ELF)

# Dump generated Device Tree Source (showing UART, CLINT, PLIC, I2C, Mailbox, GPIO)
dts: all
	$(SPIKE) $(SPIKE_FLAGS) --dump-dts $(ELF)

# Generate disassembly
dump: $(DUMP)
	@echo "Disassembly written to $(DUMP)"

# Launch Spike interactive debugger
debug: all
	$(SPIKE) -d $(SPIKE_FLAGS) $(ELF)

clean:
	rm -rf $(BUILD_DIR)

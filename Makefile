# =============================================================================
#  Bare-metal Cortex-M3 firmware for QEMU -M mps2-an385
#
#  Targets
#      make            build build/firmware.elf (+ .bin/.hex, disassembly, map)
#      make run        build and run it under QEMU (Ctrl-C / Ctrl-A X to quit)
#      make size       section sizes
#      make clean
#
#  Toolchain discovery, in order of precedence:
#      1. TOOLCHAIN=/path/to/arm-none-eabi-  (a prefix, so it must end in '-')
#      2. the in-repo portable install under .tools/ (Windows, see tools/)
#      3. arm-none-eabi- from PATH (Linux, macOS, WSL)
# =============================================================================

TARGET      := firmware
BUILD_DIR   := build
SRC_DIR     := src
LINKER_SCRIPT := linker/mps2_an385.ld

# ---- toolchain --------------------------------------------------------------
# On Windows a bare 'arm-none-eabi-' is not enough: we need the full path.
ifeq ($(TOOLCHAIN),)
  ifneq ($(wildcard .tools/gcc/bin/arm-none-eabi-gcc.exe),)
    TOOLCHAIN := $(abspath .tools/gcc/bin/arm-none-eabi-)
  else
    TOOLCHAIN := arm-none-eabi-
  endif
endif

CC      := $(TOOLCHAIN)gcc
OBJCOPY := $(TOOLCHAIN)objcopy
OBJDUMP := $(TOOLCHAIN)objdump
SIZE    := $(TOOLCHAIN)size
GDB     := $(TOOLCHAIN)gdb

# ---- QEMU -------------------------------------------------------------------
ifeq ($(QEMU),)
  ifneq ($(wildcard .tools/qemu/qemu-system-arm.exe),)
    QEMU := $(abspath .tools/qemu/qemu-system-arm.exe)
  else
    QEMU := qemu-system-arm
  endif
endif

QEMU_MACHINE := mps2-an385
QEMU_FLAGS   := -M $(QEMU_MACHINE) \
                -cpu cortex-m3 \
                -nographic \
                -serial mon:stdio \
                -semihosting-config enable=off \
                -no-reboot

# ---- compiler / linker flags ------------------------------------------------
CPU_FLAGS := -mcpu=cortex-m3 -mthumb -mfloat-abi=soft
OPT       := -Os

CFLAGS := $(CPU_FLAGS) $(OPT) -g3 \
          -std=c11 -Wall -Wextra -Wshadow -Wdouble-promotion \
          -ffreestanding -fno-builtin -fno-common \
          -fstack-usage \
          -I$(SRC_DIR) \
          -MMD -MP

ASFLAGS := $(CPU_FLAGS) -g3 -x assembler-with-cpp -I$(SRC_DIR)

# -nostdlib keeps newlib (and its semihosting stubs) out of the image; -lgcc is
# only there for the bare compiler helpers (e.g. __aeabi_*)
LDFLAGS := $(CPU_FLAGS) -nostdlib -nostartfiles \
           -T$(LINKER_SCRIPT) \
           -Wl,--build-id=none \
           -Wl,-Map=$(BUILD_DIR)/$(TARGET).map \
           -Wl,--gc-sections \
           -Wl,--print-memory-usage

LDLIBS  := -lgcc

# ---- sources ----------------------------------------------------------------
C_SOURCES   := $(wildcard $(SRC_DIR)/*.c)
ASM_SOURCES := $(wildcard $(SRC_DIR)/*.s)

OBJECTS := $(addprefix $(BUILD_DIR)/,$(notdir $(C_SOURCES:.c=.o)))
OBJECTS += $(addprefix $(BUILD_DIR)/,$(notdir $(ASM_SOURCES:.s=.o)))

DEPS := $(OBJECTS:.o=.d)

# =============================================================================
.PHONY: all run run-capture build size clean disasm help demo debug gdb

all: $(BUILD_DIR)/$(TARGET).elf $(BUILD_DIR)/$(TARGET).bin $(BUILD_DIR)/$(TARGET).hex disasm size

build: all

$(BUILD_DIR):
	@mkdir -p $@

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_DIR)
	@echo "  CC      $<"
	@$(CC) -c $(CFLAGS) $< -o $@

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.s | $(BUILD_DIR)
	@echo "  AS      $<"
	@$(CC) -c $(ASFLAGS) $< -o $@

$(BUILD_DIR)/$(TARGET).elf: $(OBJECTS) $(LINKER_SCRIPT) | $(BUILD_DIR)
	@echo "  LD      $@"
	@$(CC) $(OBJECTS) $(LDFLAGS) $(LDLIBS) -o $@
	@echo "  built   $@"

$(BUILD_DIR)/$(TARGET).bin: $(BUILD_DIR)/$(TARGET).elf
	@$(OBJCOPY) -O binary $< $@

$(BUILD_DIR)/$(TARGET).hex: $(BUILD_DIR)/$(TARGET).elf
	@$(OBJCOPY) -O ihex $< $@

disasm: $(BUILD_DIR)/$(TARGET).elf
	@$(OBJDUMP) -d -S $< > $(BUILD_DIR)/$(TARGET).dis 2>/dev/null || true

size: $(BUILD_DIR)/$(TARGET).elf
	@echo ""
	@$(SIZE) $(BUILD_DIR)/$(TARGET).elf
	@echo ""

# ---- run -------------------------------------------------------------------
# 'make run' builds the ELF and boots it. QEMU keeps running (the firmware
# parks the core); leave with Ctrl-A X, or Ctrl-C.
run: $(BUILD_DIR)/$(TARGET).elf
	@echo "  RUN     $(QEMU) $(QEMU_FLAGS)"
	@$(QEMU) $(QEMU_FLAGS) -kernel $(BUILD_DIR)/$(TARGET).elf

# Boot it once, capture the console to a file and exit: used by the demo
# recorder and by CI.
run-capture: $(BUILD_DIR)/$(TARGET).elf
	@$(QEMU) -M $(QEMU_MACHINE) -cpu cortex-m3 -nographic \
	         -serial file:$(BUILD_DIR)/console.log \
	         -semihosting-config enable=off \
	         -kernel $(BUILD_DIR)/$(TARGET).elf & \
	 PID=$$!; sleep 3; kill $$PID 2>/dev/null || true

debug: $(BUILD_DIR)/$(TARGET).elf
	@$(QEMU) -M $(QEMU_MACHINE) -cpu cortex-m3 -nographic \
	         -semihosting-config enable=off -s -S \
	         -kernel $(BUILD_DIR)/$(TARGET).elf

gdb: $(BUILD_DIR)/$(TARGET).elf
	@$(GDB) $< -ex "target remote :1234"

# Re-record docs/images/demo.gif from a real run of the firmware.
demo: $(BUILD_DIR)/$(TARGET).elf
	@python3 tools/record_demo.py --keep-log || python tools/record_demo.py --keep-log

clean:
	@rm -rf $(BUILD_DIR)
	@echo "  cleaned"

help:
	@echo "make | make run | make size | make clean"

-include $(DEPS)

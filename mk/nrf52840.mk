# mk/nrf52840.mk — nRF52840 (Arm Cortex-M4F @ 64 MHz, 1 MB flash, 256 KB RAM)
#
# Board: nRF52840-DK (PCA10056), also on FIT IoT-LAB.  Bare metal: vector
# table at 0x0, no SoftDevice or bootloader.  UART0 115200 on P0.06 (the
# DK's J-Link virtual COM port).
#
# Toolchain: arm-none-eabi (ARM_PREFIX), newlib-nano, soft-float ABI (the
# CryptoCell-310 library used by the CTIDH CC310 experiments is linked in
# its soft-float build).  This overrides the RISC-V PREFIX of mk/config.mk.
#
# ── Quick reference ──────────────────────────────────────────────────────────
# Build:   make PLATFORM=nrf52840 SCHEME=ctidh-511 test      (CTIDH: C back end)
# .hex:    make PLATFORM=nrf52840 SCHEME=ctidh-511 hex-test
# Flash:   copy the .hex to the DK's JLINK drive, or
#          make PLATFORM=nrf52840 SCHEME=ctidh-511 flash-test   (openocd + J-Link)
# Serial:  /dev/ttyACM0, 115200
# Only the portable-C schemes build here: the RV32 assembly does not.
# ─────────────────────────────────────────────────────────────────────────────

PLATFORM_NAME := nrf52840

ARM_PREFIX ?= arm-none-eabi
CC       := $(ARM_PREFIX)-gcc
AR       := $(ARM_PREFIX)-ar
OBJCOPY  := $(ARM_PREFIX)-objcopy
OBJDUMP  := $(ARM_PREFIX)-objdump
GDB      := $(ARM_PREFIX)-gdb
SIZE     := $(ARM_PREFIX)-size

ARCH_FLAGS := -mcpu=cortex-m4 -mthumb -mfloat-abi=soft

LDSCRIPT := common/nrf52840/nrf52840.ld

PLATFORM_CFLAGS := \
    --specs=nano.specs     \
    --specs=nosys.specs    \
    $(ARCH_FLAGS)          \
    -Icommon               \
    -Icommon/nrf52840      \
    -DNRF52840             \
    $(if $(filter 1,$(NRF_QEMU)),-DNRF52840_QEMU)

PLATFORM_LDFLAGS := \
    -nostartfiles                   \
    -Wl,--wrap=_sbrk                \
    -ffreestanding                  \
    $(ARCH_FLAGS)                   \
    -T$(LDSCRIPT)

STARTUP_SOURCE := common/nrf52840/startup_nrf52840.c

COMMON_SOURCES := \
    common/hal-nrf52840.c   \
    common/randombytes.c    \
    common/fips202.c        \
    common/sha2.c           \
    common/aes.c            \
    common/nistrng.c

# ── images and flashing ──────────────────────────────────────────────────────
OPENOCD ?= openocd

define elf2bin
	@echo "  BIN   $(1:.elf=.bin)"
	$(Q)$(OBJCOPY) -O binary $(1) $(1:.elf=.bin)
	$(Q)$(OBJCOPY) -O ihex $(1) $(1:.elf=.hex)
endef

define flash_bin
	@echo "  FLASH $(1:.bin=.hex)"
	$(Q)$(OPENOCD) -f interface/jlink.cfg -c "transport select swd" -f target/nrf52.cfg \
	    -c "program $(1:.bin=.hex) verify reset exit"
endef

# NRF_QEMU=1: smoke test on QEMU mps2-an386 (Cortex-M4); run-* targets work
ifeq ($(NRF_QEMU),1)
RUN_IMAGE := elf
qemu_run = qemu-system-arm -M mps2-an386 -nographic -semihosting-config enable=off \
    -kernel $(1) -monitor none -serial stdio
else
RUN_IMAGE := hex
qemu_run = @echo "  SKIP  run (hardware target): flash $(1) and read the serial port"
endif

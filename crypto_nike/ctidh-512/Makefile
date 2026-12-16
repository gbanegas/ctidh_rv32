# Makefile — CTIDH-512 (shared sources in crypto_nike/ctidh/)
#
# CTIDH_ASM=1 (default) takes the GF(p) arithmetic from the RV32 assembly
# (crypto_nike/ctidh/fp_rv32_p512.S); CTIDH_ASM=0 builds the portable C reference.
# Changing it needs `make clean`.

CTIDH_DIR = crypto_nike/ctidh
# (default 0 on PLATFORM=nrf52840: the assembly is RV32)
CTIDH_ASM ?= $(if $(filter nrf52840,$(PLATFORM)),0,1)

# CTIDH_STEPS picks the sqrt-Velu step table crypto_nike/ctidh/steps_<x>512.c:
# tunemults (upstream, multiplication count), costrv32 (generated assembly,
# instruction cost) or costc3hw (ESP32-C3 RSA accelerator, cycle cost); see
# ctidh-paper/validation/tune/.  The table only changes speed, not results.
CTIDH_STEPS ?= tunemults

SCHEME_SOURCES_EXT = $(addprefix $(CTIDH_DIR)/, \
    uintbig.c fp.c fp_inv_p512.c fp_sqrt_p512.c \
    primes512.c steps.c steps_$(CTIDH_STEPS)512.c \
    poly.c mont.c elligator.c skgen.c validate.c csidh.c \
    random.c int32_sort.c ctidh_ct.c ctidh_assert.c api.c)

SCHEME_SOURCES =

SCHEME_CFLAGS = \
    -I$(CTIDH_DIR)            \
    -Icrypto_nike/ctidh-512   \
    -DBITS=512                \
    -fwrapv

ifeq ($(CTIDH_ASM),1)
SCHEME_SOURCES_EXT += $(CTIDH_DIR)/fp_rv32_p512.S
SCHEME_CFLAGS      += -DCTIDH_ASM_FP
endif

# CTIDH_HWMUL=1 (ESP32-C3/C6 only): fp_mul3/fp_sq2 on the RSA accelerator
# (crypto_nike/ctidh/fp_esp32c3_rsa.c); needs CTIDH_ASM=1.  Default: on for
# PLATFORM=esp32c3/esp32c6 with the assembly back end, off elsewhere;
# CTIDH_HWMUL=0 gives the pure-assembly build there.
CTIDH_HWMUL ?= $(if $(and $(filter esp32c3 esp32c6,$(PLATFORM)),$(filter 1,$(CTIDH_ASM))),1,0)
ifeq ($(CTIDH_HWMUL),1)
ifneq ($(CTIDH_ASM),1)
$(error CTIDH_HWMUL=1 needs CTIDH_ASM=1)
endif
SCHEME_SOURCES_EXT += $(CTIDH_DIR)/fp_esp32c3_rsa.c
SCHEME_CFLAGS      += -DCTIDH_HW_FPMUL
endif

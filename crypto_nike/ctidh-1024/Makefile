# Makefile — CTIDH-1024 (shared sources in crypto_nike/ctidh/)
#
# CTIDH_ASM=1 (default) takes the GF(p) arithmetic from the RV32 assembly
# (crypto_nike/ctidh/fp_rv32_p1024.S); CTIDH_ASM=0 builds the portable C reference.
# Changing it needs `make clean`.
#
# CTIDH_FP_KERNEL picks the multiplication and squaring kernels of the assembly:
# opcache (fp_rv32_p1024.S: operand caching, three limbs of z per sweep, larger
# code) or fios (fp_rv32_p1024_fios.S: one limb per sweep, smaller code).
# Default: fios on PLATFORM=dabao, which executes from RRAM through an
# instruction cache, where the larger kernels make an action slower;
# opcache elsewhere.  Both files come from gen_fp_rv32.py (--mul=fios
# --sqred=pairs for the fios file).

CTIDH_DIR = crypto_nike/ctidh
# (default 0 on PLATFORM=nrf52840: the assembly is RV32)
CTIDH_ASM ?= $(if $(filter nrf52840,$(PLATFORM)),0,1)
CTIDH_FP_KERNEL ?= $(if $(filter dabao,$(PLATFORM)),fios,opcache)

# CTIDH_STEPS picks the sqrt-Velu step table crypto_nike/ctidh/steps_<x>1024.c:
# tunemults (upstream, multiplication count), costrv32 (generated assembly,
# instruction cost) or costc3hw (ESP32-C3 RSA accelerator, cycle cost); see
# ctidh-paper/validation/tune/.  The table only changes speed, not results.
CTIDH_STEPS ?= tunemults

SCHEME_SOURCES_EXT = $(addprefix $(CTIDH_DIR)/, \
    uintbig.c fp.c fp_inv_p1024.c fp_sqrt_p1024.c \
    primes1024.c steps.c steps_$(CTIDH_STEPS)1024.c \
    poly.c mont.c elligator.c skgen.c validate.c csidh.c \
    random.c int32_sort.c ctidh_ct.c ctidh_assert.c api.c)

SCHEME_SOURCES =

SCHEME_CFLAGS = \
    -I$(CTIDH_DIR)            \
    -Icrypto_nike/ctidh-1024   \
    -DBITS=1024                \
    -fwrapv

ifeq ($(CTIDH_ASM),1)
SCHEME_SOURCES_EXT += $(CTIDH_DIR)/fp_rv32_p1024$(if $(filter fios,$(CTIDH_FP_KERNEL)),_fios).S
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

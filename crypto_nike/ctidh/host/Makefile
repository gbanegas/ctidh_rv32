# crypto_nike/ctidh/host/Makefile — host-side constant-time check (x86-64/arm64 Linux)
#
#   make -C crypto_nike/ctidh/host timecop                 # 511 and 512
#   make -C crypto_nike/ctidh/host timecop SIZES="1024"    # any of 511 512 1024 2048
#
# Builds the portable C code (same sources as the RV32 build minus the
# assembly) with -DTIMECOP and runs high-ctidh's checkct under valgrind:
# secret keys and all RNG output are marked undefined, so memcheck reports
# any branch or memory index that depends on them.  Statically linked,
# because valgrind cannot start against a stripped dynamic loader.
# Under valgrind 1024 takes a few minutes and 2048 tens of minutes.
#
# This checks the C sources; the RV32 assembly is constant time by
# construction (straight-line code + one public loop), see ../README.md.

HOSTCC   ?= gcc
OPT      ?= -O2
VALGRIND ?= valgrind
SIZES    ?= 511 512
SRC      := ..
COMMON   := uintbig fp steps poly mont elligator skgen validate csidh random \
            int32_sort ctidh_ct
COMMON_C := $(addprefix $(SRC)/,$(addsuffix .c,$(COMMON)))

prime_of = $(if $(filter 511 512,$(1)),p512,p$(1))

.PHONY: timecop
timecop: $(addprefix checkct,$(SIZES))
	@set -e; for b in $(SIZES); do \
	    $(VALGRIND) --error-exitcode=1 -q ./checkct$$b; \
	    echo "TIMECOP CTIDH-$$b: OK"; \
	done

checkct511 checkct512 checkct1024 checkct2048: checkct%: checkct.c rng_host.c $(COMMON_C)
	$(HOSTCC) -static $(OPT) -g -fwrapv -DTIMECOP -DBITS=$* -I$(SRC) -o $@ \
	    checkct.c rng_host.c $(COMMON_C) \
	    $(SRC)/primes$*.c $(SRC)/steps_tunemults$*.c \
	    $(SRC)/fp_inv_$(call prime_of,$*).c $(SRC)/fp_sqrt_$(call prime_of,$*).c

.PHONY: clean
clean:
	rm -f checkct511 checkct512 checkct1024 checkct2048

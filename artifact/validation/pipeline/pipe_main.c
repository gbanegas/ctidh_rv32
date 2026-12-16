/* pipe_main.c — runs the pipeline micro-kernels and prints cycles per
 * instruction (x100) for each.  Build/flash with pipeline/run_pipe.sh. */
#include <stdint.h>
#include <stdio.h>
#include "hal.h"

typedef uint32_t (*kern_t)(uint32_t *, uint32_t);
#define K(n) extern uint32_t n(uint32_t *, uint32_t);
K(k_add_indep) K(k_add_dep) K(k_mul_indep) K(k_mulhu_indep) K(k_mul_dep)
K(k_mul_use0) K(k_mul_mulhu) K(k_lw_indep) K(k_lw_use0) K(k_lw_use2) K(k_sw)
K(k_sltu) K(k_limb_step) K(k_limb_step2)

static uint32_t buf[64];
static char line[96];

static void run(const char *name, kern_t k, uint32_t body)
{
    const uint32_t iters = 1000;
    uint32_t c = k(buf, iters);              /* warm up */
    c = k(buf, iters);
    /* per-iteration cycles x100, and per body instruction x100
       (each iteration also runs 2 loop instructions) */
    uint32_t per_iter100 = (uint32_t)((uint64_t)c * 100u / iters);
    snprintf(line, sizeof line, "PIPE %-14s cycles/iter=%u.%02u  per-insn=%u.%02u",
             name, (unsigned)(per_iter100 / 100), (unsigned)(per_iter100 % 100),
             (unsigned)(per_iter100 / (body + 2) / 100),
             (unsigned)(per_iter100 / (body + 2) % 100));
    hal_send_str(line);
}

int main(void)
{
    hal_setup(CLOCK_BENCHMARK);
    for (int i = 0; i < 64; i++) buf[i] = 0x9e3779b9u * (uint32_t)i;
    hal_send_str("PIPE_START (body insns + 2 loop insns per iteration)");
    run("add_indep",   k_add_indep,   16);
    run("add_dep",     k_add_dep,     16);
    run("mul_indep",   k_mul_indep,   16);
    run("mulhu_indep", k_mulhu_indep, 16);
    run("mul_dep",     k_mul_dep,     16);
    run("mul_use0",    k_mul_use0,    16);
    run("mul_mulhu",   k_mul_mulhu,   16);
    run("lw_indep",    k_lw_indep,    16);
    run("lw_use0",     k_lw_use0,     16);
    run("lw_use2",     k_lw_use2,     16);
    run("sw",          k_sw,          16);
    run("sltu",        k_sltu,        16);
    run("limb_step",   k_limb_step,   16);
    run("limb_step2",  k_limb_step2,  18);
    hal_send_str("PIPE_DONE");
    return 0;
}

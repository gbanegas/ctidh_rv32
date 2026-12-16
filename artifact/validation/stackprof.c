/* stackprof.c — stack profiler for one CTIDH group action on QEMU (see 06_stack_profile.sh). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "hal.h"
#include "csidh.h"

#define DEPTH 64
static uintptr_t shadow_fn[DEPTH], shadow_sp[DEPTH];
static int depth;
static uintptr_t min_sp = ~(uintptr_t)0;
static uintptr_t peak_fn[DEPTH], peak_sp[DEPTH];
static int peak_depth;
static int active;

__attribute__((no_instrument_function))
static inline uintptr_t get_sp(void) { uintptr_t s; __asm__ volatile("mv %0, sp" : "=r"(s)); return s; }

__attribute__((no_instrument_function))
void __cyg_profile_func_enter(void *fn, void *site)
{
  (void)site;
  if (!active) return;
  uintptr_t sp = get_sp();
  if (depth < DEPTH) { shadow_fn[depth] = (uintptr_t)fn; shadow_sp[depth] = sp; }
  depth++;
  if (sp < min_sp) {
    min_sp = sp;
    peak_depth = depth < DEPTH ? depth : DEPTH;
    memcpy(peak_fn, shadow_fn, sizeof(uintptr_t) * peak_depth);
    memcpy(peak_sp, shadow_sp, sizeof(uintptr_t) * peak_depth);
  }
}

__attribute__((no_instrument_function))
void __cyg_profile_func_exit(void *fn, void *site) { (void)fn; (void)site; if (active) depth--; }

static char buf[128];
int main(void)
{
  static private_key priv; static public_key pub;
  hal_setup(CLOCK_BENCHMARK);
  csidh_private(&priv);
  uintptr_t top = get_sp();
  active = 1;
  action(&pub, &base, &priv);
  active = 0;
  snprintf(buf, sizeof buf, "PEAK %lu bytes below main", (unsigned long)(top - min_sp)); hal_send_str(buf);
  for (int i = 0; i < peak_depth; i++) {
    snprintf(buf, sizeof buf, "FRAME %d fn=%08lx sp_at_entry_below_main=%lu", i, (unsigned long)peak_fn[i], (unsigned long)(top - peak_sp[i]));
    hal_send_str(buf);
  }
  hal_send_str("PROF_DONE");
  return 0;
}

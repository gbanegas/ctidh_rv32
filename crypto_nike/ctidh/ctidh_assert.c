/*
 * Bare-metal assert handler for the CTIDH library.
 *
 * high-ctidh keeps its sanity assert()s on (they only test public data).
 * newlib/picolibc's __assert_func writes to stderr, which the bare-metal
 * HALs do not provide; this one reports over the HAL UART and halts.
 * Being in libscheme.a, it is linked in place of the libc version.
 */

#include <stdio.h>
#include "hal.h"

void __assert_func(const char *file, int line, const char *func, const char *expr)
{
  char buf[160];
  snprintf(buf, sizeof buf, "ASSERT FAILED: %s:%d %s: %s", file, line, func ? func : "", expr);
  hal_send_str(buf);
  for (;;) { }
}

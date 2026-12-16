/* common/hal-nrf52840.c — HAL for the nRF52840 (Cortex-M4F, 64 MHz).
 *
 *  - clock: the CPU always runs at 64 MHz; hal_setup starts the crystal
 *    oscillator (HFXO) for an accurate UART baud rate and enables the
 *    flash instruction cache (NVMC ICACHECNF), without which every fetch
 *    from flash adds wait states;
 *  - UART: legacy UART0, 115200 8N1, TX on P0.06 (the nRF52840-DK's
 *    J-Link virtual COM port, as used by FIT IoT-LAB), blocking writes;
 *  - time: DWT->CYCCNT (32 bits, wraps after 67 s) extended to 64 bits
 *    with TIMER0 in 32-bit mode at 16 MHz / 2^9 = 31.25 kHz, i.e. exactly
 *    2048 CPU cycles per tick: hal_get_time() = estimate from TIMER0 with
 *    the low 32 bits taken from CYCCNT (exact, as long as the estimate is
 *    within 2^31 cycles, which a 2048-cycle tick easily is).
 * Register addresses: nRF52840 Product Specification v1.7.
 *
 * -DNRF52840_QEMU (make ... NRF_QEMU=1): smoke-test build for QEMU's
 * mps2-an386 (Cortex-M4, same flash/RAM layout): output on its CMSDK
 * UART0, no nRF peripherals touched, hal_get_time() returns 0.
 */
#include <hal.h>
#include <stdint.h>
#include <sys/stat.h>
#include <errno.h>

#define REG32(a) (*(volatile uint32_t *)(a))

/* CLOCK */
#define CLOCK_TASKS_HFCLKSTART   0x40000000UL
#define CLOCK_EVENTS_HFCLKSTARTED 0x40000100UL
/* NVMC */
#define NVMC_ICACHECNF           0x4001E540UL
/* GPIO P0 */
#define P0_OUTSET                0x50000508UL
#define P0_PIN_CNF(n)            (0x50000700UL + 4u * (n))
/* UART0 (legacy, non-DMA) */
#define UART0_TASKS_STARTTX      0x40002008UL
#define UART0_EVENTS_TXDRDY      0x4000211CUL
#define UART0_ENABLE             0x40002500UL
#define UART0_PSEL_TXD           0x4000250CUL
#define UART0_PSEL_RXD           0x40002514UL
#define UART0_TXD                0x4000251CUL
#define UART0_BAUDRATE           0x40002524UL
#define UART0_CONFIG             0x4000256CUL
#define UART_TX_PIN              6u
#define UART_BAUD_115200         0x01D7E000UL
/* TIMER0 */
#define TIMER0_TASKS_START       0x40008000UL
#define TIMER0_TASKS_CLEAR       0x4000800CUL
#define TIMER0_TASKS_CAPTURE0    0x40008040UL
#define TIMER0_MODE              0x40008504UL
#define TIMER0_BITMODE           0x40008508UL
#define TIMER0_PRESCALER         0x40008510UL
#define TIMER0_CC0               0x40008540UL
/* Cortex-M4 debug: DWT cycle counter */
#define DEMCR                    0xE000EDFCUL
#define DWT_CTRL                 0xE0001000UL
#define DWT_CYCCNT               0xE0001004UL
/* SCB fault status, for hal_fault */
#define SCB_CFSR                 0xE000ED28UL
#define SCB_HFSR                 0xE000ED2CUL
#define SCB_BFAR                 0xE000ED38UL
/* power / reset */
#define POWER_RESETREAS          0x40000400UL

static int uart_ready;

static void uart_init(void)
{
    REG32(P0_OUTSET) = 1u << UART_TX_PIN;            /* idle high */
    REG32(P0_PIN_CNF(UART_TX_PIN)) = 1u;             /* output */
    REG32(UART0_PSEL_TXD) = UART_TX_PIN;             /* P0.06, CONNECT = 0 */
    REG32(UART0_PSEL_RXD) = 0xFFFFFFFFu;             /* disconnected */
    REG32(UART0_BAUDRATE) = UART_BAUD_115200;
    REG32(UART0_CONFIG) = 0;                         /* 8N1, no flow control */
    REG32(UART0_ENABLE) = 4;
    REG32(UART0_TASKS_STARTTX) = 1;
    uart_ready = 1;
}

#ifdef NRF52840_QEMU
#define CMSDK_UART0 0x40004000UL
static void uart_putc(char c)
{
    if (!uart_ready) { REG32(CMSDK_UART0 + 0x8) = 1u; uart_ready = 1; }   /* TX enable */
    while (REG32(CMSDK_UART0 + 0x4) & 1u) { }                            /* TX full */
    REG32(CMSDK_UART0) = (uint8_t)c;
}
#else
static void uart_putc(char c)
{
    if (!uart_ready) uart_init();
    REG32(UART0_EVENTS_TXDRDY) = 0;
    REG32(UART0_TXD) = (uint8_t)c;
    while (REG32(UART0_EVENTS_TXDRDY) == 0) { }
}
#endif

void hal_send_str(const char *s)
{
    while (*s) {
        if (*s == '\n')
            uart_putc('\r');
        uart_putc(*s++);
    }
    uart_putc('\r');
    uart_putc('\n');
}

/* ---- time ------------------------------------------------------------------- */
static uint32_t tb_tick0, tb_cyc0;
static int tb_ready;

static inline uint32_t cyc32(void) { return REG32(DWT_CYCCNT); }

static inline uint32_t timer_now(void)
{
    REG32(TIMER0_TASKS_CAPTURE0) = 1;
    return REG32(TIMER0_CC0);
}

static void timebase_init(void)
{
    REG32(DEMCR) |= (1u << 24);                       /* TRCENA */
    REG32(DWT_CYCCNT) = 0;
    REG32(DWT_CTRL) |= 1u;                            /* CYCCNTENA */
    REG32(TIMER0_MODE) = 0;                           /* timer */
    REG32(TIMER0_BITMODE) = 3;                        /* 32 bit */
    REG32(TIMER0_PRESCALER) = 9;                      /* 16 MHz / 512 */
    REG32(TIMER0_TASKS_CLEAR) = 1;
    REG32(TIMER0_TASKS_START) = 1;
    /* align the two counters once */
    tb_tick0 = timer_now();
    tb_cyc0 = cyc32();
    tb_ready = 1;
}

uint64_t hal_get_time(void)
{
#ifdef NRF52840_QEMU
    return 0;
#endif
    uint32_t c = cyc32();
    if (!tb_ready)
        return c;
    uint32_t t = timer_now();
    uint64_t est = (uint64_t)tb_cyc0 + ((uint64_t)(uint32_t)(t - tb_tick0) << 11);  /* x2048 */
    return est + (uint64_t)(int64_t)(int32_t)(c - (uint32_t)est);
}

static void put_dec(char **p, uint32_t v)
{
    char tmp[11]; int n = 0;
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *(*p)++ = tmp[--n];
}

void hal_setup(const enum clock_mode clock)
{
    (void)clock;
#ifdef NRF52840_QEMU
    hal_send_str("cpu: qemu mps2-an386 (no timing)");
    return;
#endif
    REG32(CLOCK_EVENTS_HFCLKSTARTED) = 0;
    REG32(CLOCK_TASKS_HFCLKSTART) = 1;                /* HFXO for the UART */
    for (uint32_t i = 0; i < 2000000u && REG32(CLOCK_EVENTS_HFCLKSTARTED) == 0; i++) { }
    REG32(NVMC_ICACHECNF) = 1u;                       /* CACHEEN */
    uart_init();
    timebase_init();
    /* "cpu: 64 MHz (hfxo 1, icache 1)": the clock is fixed; report what
     * was enabled, so the logs say what was measured */
    char line[48], *p = line;
    const char *s = "cpu: 64 MHz (hfxo ";
    while (*s) *p++ = *s++;
    put_dec(&p, REG32(CLOCK_EVENTS_HFCLKSTARTED) ? 1u : 0u);
    s = ", icache ";
    while (*s) *p++ = *s++;
    put_dec(&p, REG32(NVMC_ICACHECNF) & 1u);
    *p++ = ')';
    *p = '\0';
    hal_send_str(line);
}

/* ---- faults ------------------------------------------------------------------ */
static void put_hex(char **p, uint32_t v)
{
    for (int i = 28; i >= 0; i -= 4) {
        uint32_t d = (v >> i) & 0xFu;
        *(*p)++ = (char)(d < 10 ? '0' + d : 'a' + d - 10);
    }
}

void hal_fault(uint32_t *frame, uint32_t exc_return)
{
    char line[96], *p = line;
    const char *s = "!FAULT pc=";
    (void)exc_return;
    while (*s) *p++ = *s++;
    put_hex(&p, frame[6]);
    s = " cfsr=";
    while (*s) *p++ = *s++;
    put_hex(&p, REG32(SCB_CFSR));
    s = " hfsr=";
    while (*s) *p++ = *s++;
    put_hex(&p, REG32(SCB_HFSR));
    s = " bfar=";
    while (*s) *p++ = *s++;
    put_hex(&p, REG32(SCB_BFAR));
    *p = '\0';
    hal_send_str(line);
    for (;;) { }
}

/* ---- stack / heap -------------------------------------------------------------- */
extern char end;
static char *heap_end = 0;

size_t hal_get_stack_size(void)
{
    register char *sp;
    __asm__ volatile ("mov %0, sp" : "=r"(sp));
    if (!heap_end) heap_end = &end;
    return (size_t)(sp - heap_end);
}

void *__wrap__sbrk(intptr_t incr)
{
    if (!heap_end) heap_end = &end;
    char *prev = heap_end;
    heap_end += incr;
    return (void *)prev;
}

/* ---- newlib syscalls ------------------------------------------------------------ */
int _write(int fd, const char *buf, int len)
{
    (void)fd;
    for (int i = 0; i < len; i++) {
        if (buf[i] == '\n')
            uart_putc('\r');
        uart_putc(buf[i]);
    }
    return len;
}

int _read(int fd, char *buf, int len) { (void)fd; (void)buf; (void)len; errno = ENOSYS; return -1; }
int _close(int fd) { (void)fd; errno = ENOSYS; return -1; }
int _lseek(int fd, int offset, int whence) { (void)fd; (void)offset; (void)whence; errno = ENOSYS; return -1; }
int _fstat(int fd, struct stat *st) { (void)fd; st->st_mode = S_IFCHR; return 0; }
int _isatty(int fd) { return (fd == 1 || fd == 2) ? 1 : 0; }
int _getpid(void) { return 1; }
int _kill(int pid, int sig) { (void)pid; (void)sig; errno = ENOSYS; return -1; }

/* Print the result banner and stop.  No reset: on a testbed the program
 * would otherwise run again and again. */
void _exit(int status)
{
    hal_send_str(status == 0
        ? "\n========== [PASS] =========="
        : "\n========== [FAIL] ==========");
    for (;;) { __asm__ volatile ("wfe"); }
}

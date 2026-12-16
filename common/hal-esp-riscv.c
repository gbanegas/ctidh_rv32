/* common/hal-esp-riscv.c
 * Hardware Abstraction Layer for ESP32 RISC-V variants (ESP32-C3, ESP32-C6).
 *
 * ASSUMPTIONS
 * -----------
 * The ROM first-stage bootloader runs before our code and leaves behind:
 *   • UART0 @ 115200 baud, 8-N-1, TX on the default GPIO pin
 *   • CPU on the crystal (C3: XTAL/2 = 20 MHz, C6: 40 MHz); hal_setup
 *     (CLOCK_BENCHMARK) switches to 160 MHz from the PLL
 *   • Flash cache enabled (our code was already loaded from flash to IRAM)
 *
 * We therefore only need to implement:
 *   • hal_send_str  — write to UART0 TX FIFO
 *   • hal_get_time  — read mcycle (32-bit machine cycle counter, M-mode CSR)
 *   • hal_setup     — optional clock switch to 160 MHz for benchmarking
 *   • newlib stubs  — _write, _sbrk, _exit, etc.
 *
 * UART REGISTERS (0x60000000, same layout on C3 and C6)
 * -----------------------------------------------------
 * UART_FIFO_REG    @ 0x60000000 + 0x00  bits[7:0] = TX/RX data byte
 * UART_STATUS_REG  @ 0x60000000 + 0x1C
 *   bits[9:0]   RXFIFO_CNT  — bytes currently in RX FIFO
 *   bits[25:16] TXFIFO_CNT  — bytes currently in TX FIFO (depth = 128)
 *
 * TIMING
 * ------
 * hal_get_time() returns the 32-bit mcycle counter zero-extended to uint64_t.
 * Translate to microseconds: us = cycles / (MHz * 1).
 *
 * Default clock:   80 MHz  →  1 cycle = 12.5 ns
 * After hal_setup(CLOCK_BENCHMARK) on C3: 160 MHz → 1 cycle = 6.25 ns
 *
 * CLOCK SWITCHING: see c3_xtal_to_pll160 / c6_xtal_to_pll160
 * -----------------------------------------
 * ESP32-C3 SYSTEM_CPU_CLKDIV_REG @ 0x600C0000:
 *   bits[1:0]  CPUPERIOD_SEL:  0b00 = 80 MHz,  0b01 = 160 MHz
 *   bit[30]    CPU_CLK_EN      (read/preserve, do not clear)
 *
 * Reference: ESP32-C3 Technical Reference Manual, Chapter 7 (System).
 */

#include <hal.h>
#include <stdint.h>
#include <sys/stat.h>
#include <errno.h>

/* -------------------------------------------------------------------------
 * UART0 — 0x60000000
 * ------------------------------------------------------------------------- */
#define UART0_BASE         0x60000000UL
#define UART_FIFO          (*(volatile uint32_t *)(UART0_BASE + 0x00))
#define UART_STATUS        (*(volatile uint32_t *)(UART0_BASE + 0x1C))

/* TXFIFO_CNT lives at bits [25:16].  FIFO depth is 128 bytes. */
#define TXFIFO_CNT(s)      (((s) >> 16) & 0x3FFu)
#define UART_FIFO_DEPTH    128u

static inline void uart_putc(char c)
{
    /* Wait until the TX FIFO has at least one free slot. */
    while (TXFIFO_CNT(UART_STATUS) >= UART_FIFO_DEPTH)
        ;
    UART_FIFO = (uint8_t)c;
}

void hal_send_str(const char *s)
{
    while (*s) {
        if (*s == '\n')
            uart_putc('\r');
        uart_putc(*s++);
    }
    uart_putc('\n');   /* always terminate with a newline on the wire */
}

/* -------------------------------------------------------------------------
/* -------------------------------------------------------------------------
 * disable_wdts — kill all hardware watchdogs the ROM left running.
 *
 * Register addresses verified against esp32c3.peripherals.ld and
 * esp32c6.peripherals.ld from esp-idf (PROVIDE statements).
 *
 * ESP32-C3 (esp-idf v6.0.2 soc/esp32c3/register/soc/rtc_cntl_reg.h):
 *   TIMERG0 @ 0x6001F000, TIMERG1 @ 0x60020000
 *   RTC_CNTL @ 0x60008000:
 *     RWDT CONFIG0 +0x90, RWDT WPROTECT +0xA8   key 0x50D83AA1
 *     SWD  CONF    +0xAC, SWD  WPROTECT +0xB0   key 0x8F1D312A
 *     SWD AUTO_FEED_EN = bit 31 of SWD_CONF
 *   (The former +0x74/+0x8C are other RTC registers: zeroing them stopped
 *    the UART and the RWDT, still armed, reset the chip.)
 *
 * ESP32-C6:
 *   TIMERG0 @ 0x60008000, TIMERG1 @ 0x60009000
 *   LP_WDT base @ 0x600B1C00:
 *     RWDT CONFIG0 +0x00, RWDT WPROTECT +0x18
 *     SWD  CONFIG  +0x1C, SWD  WPROTECT +0x20  (own protect register!)
 *     SWD AUTO_FEED_EN = bit 18 of SWD_CONFIG (not bit 31)
 *
 * TIMG offsets (identical on C3 and C6):
 *   WDTCONFIG0 @ base + 0x48
 *   WDTWPROTECT @ base + 0x64   key = 0x50D83AA1
 * ------------------------------------------------------------------------- */
static void disable_wdts(void)
{
#define MWDT_KEY 0x50D83AA1U
#define TIMG_WPROTECT(b) (*(volatile uint32_t *)((b) + 0x64UL))
#define TIMG_CONFIG0(b)  (*(volatile uint32_t *)((b) + 0x48UL))
/* wdt_conf_update_en = bit22 MUST be set when writing CONFIG0, otherwise
 * the hardware ignores the write entirely (config update latch).
 * wdt_en = bit31; clearing it with bit22=1 disables the WDT. */
#define TIMG_DIS(b) do { \
    TIMG_WPROTECT(b) = MWDT_KEY;     \
    TIMG_CONFIG0(b)  = (1u << 22);   \
    TIMG_WPROTECT(b) = 0U;           \
} while(0)

#if defined(ESP32C3)
    TIMG_DIS(0x6001F000UL);   /* TIMERG0 */
    TIMG_DIS(0x60020000UL);   /* TIMERG1 */
    /* RTC_CNTL RWDT: WPROTECT @ +0xA8, CONFIG0 @ +0x90 */
    *(volatile uint32_t *)0x600080A8UL = MWDT_KEY;
    *(volatile uint32_t *)0x60008090UL = 0U;
    *(volatile uint32_t *)0x600080A8UL = 0U;
    /* Super-WDT: own key, WPROTECT @ +0xB0, CONF @ +0xAC, AUTO_FEED_EN = bit31 */
    *(volatile uint32_t *)0x600080B0UL = 0x8F1D312AU;
    *(volatile uint32_t *)0x600080ACUL |= (1u << 31);
    *(volatile uint32_t *)0x600080B0UL = 0U;

#elif defined(ESP32C6)
    TIMG_DIS(0x60008000UL);   /* TIMERG0 — the one that was firing */
    TIMG_DIS(0x60009000UL);   /* TIMERG1 */
    /* LP_WDT (RWDT): CONFIG0 @ base+0x00, WPROTECT @ base+0x18 */
#define LPWDT 0x600B1C00UL
    *(volatile uint32_t *)(LPWDT + 0x18UL) = MWDT_KEY;   /* unlock RWDT */
    *(volatile uint32_t *)(LPWDT + 0x00UL) = 0U;          /* clear all stages */
    *(volatile uint32_t *)(LPWDT + 0x18UL) = 0U;          /* lock */
    /* Super-WDT: own WPROTECT @ base+0x20, CONFIG @ base+0x1C, AUTO_FEED_EN = bit18 */
    *(volatile uint32_t *)(LPWDT + 0x20UL) = MWDT_KEY;   /* unlock SWD */
    *(volatile uint32_t *)(LPWDT + 0x1CUL) |= (1u << 18); /* AUTO_FEED_EN */
    *(volatile uint32_t *)(LPWDT + 0x20UL) = 0U;          /* lock */
#undef LPWDT
#endif

#undef MWDT_KEY
#undef TIMG_WPROTECT
#undef TIMG_CONFIG0
#undef TIMG_DIS
}

/* --- ESP-RISC-V custom performance counter (C3/C6) -------------------------
 * 0x7E0  MPCER  event select   (bit0 = count CPU cycles)
 * 0x7E1  MPCMR  mode           (bit0 = enable)
 * 0x7E2  MPCCR  32-bit count
 * The standard mcycle/cycle CSRs are NOT implemented on this core.
 */
static inline void perfcounter_init(void)
{
    unsigned int one = 1;
    __asm__ volatile ("csrw 0x7E0, %0" :: "r"(one));  /* select: CPU cycles */
    __asm__ volatile ("csrw 0x7E1, %0" :: "r"(one));  /* enable             */
    __asm__ volatile ("csrw 0x7E2, zero");            /* clear the counter  */
}

 /* hal_setup — optional CPU clock configuration.
 *
 * CLOCK_FAST      : leave ROM-configured clock as-is (safe default)
 * CLOCK_BENCHMARK : switch to 160 MHz for accurate cycle counts
 *
 * Only ESP32-C3 clock switching is implemented.  ESP32-C6 uses a
 * different PCR peripheral; for now it falls through to a no-op.
 * ------------------------------------------------------------------------- */
/* --- 64-bit cycle time base ------------------------------------------------
 * The cycle counter (0x7E2) is only 32 bits: it wraps after 2^32 cycles
 * (27 s at 160 MHz), less than one CTIDH-1024 operation.  SYSTIMER unit 0
 * is 52 bits at a fixed 16 MHz (XTAL 40 MHz / 2.5) on both C3 and C6, with
 * the same register offsets (esp-idf v6.0.2 systimer_reg.h).
 * hal_setup calibrates cycles per SYSTIMER tick over 10 ms; hal_get_time
 * then takes the high part of the cycle count from SYSTIMER and the low
 * 32 bits from the exact counter.  The estimate only has to be within
 * 2^31 cycles, so the result is exact and does not wrap.
 */
#if defined(ESP32C3)
#define SYSTIMER_BASE 0x60023000UL
#elif defined(ESP32C6)
#define SYSTIMER_BASE 0x6000A000UL
#endif
#define SYSTIMER_CONF      (*(volatile uint32_t *)(SYSTIMER_BASE + 0x00UL))
#define SYSTIMER_UNIT0_OP  (*(volatile uint32_t *)(SYSTIMER_BASE + 0x04UL))
#define SYSTIMER_UNIT0_HI  (*(volatile uint32_t *)(SYSTIMER_BASE + 0x40UL))
#define SYSTIMER_UNIT0_LO  (*(volatile uint32_t *)(SYSTIMER_BASE + 0x44UL))
#define SYSTIMER_UNIT0_WORK_EN  (1u << 30)   /* in CONF */
#define SYSTIMER_UNIT0_UPDATE   (1u << 30)   /* in UNIT0_OP */
#define SYSTIMER_UNIT0_VALID    (1u << 29)   /* in UNIT0_OP */

static uint64_t tb_cyc, tb_sys;     /* calibration point */
static uint32_t tb_ratio_q16;       /* CPU cycles per SYSTIMER tick, Q16 */
static int      tb_ready;

static inline uint32_t cyc32(void)
{
    uint32_t c;
    __asm__ volatile ("csrr %0, 0x7E2" : "=r"(c));
    return c;
}

/* 0 if the timer does not answer (then hal_get_time stays 32-bit) */
static int systimer_read(uint64_t *t)
{
    SYSTIMER_UNIT0_OP = SYSTIMER_UNIT0_UPDATE;
    for (int i = 0; i < 1000; i++) {
        if (SYSTIMER_UNIT0_OP & SYSTIMER_UNIT0_VALID) {
            *t = ((uint64_t)(SYSTIMER_UNIT0_HI & 0xFFFFFu) << 32) | SYSTIMER_UNIT0_LO;
            return 1;
        }
    }
    return 0;
}

static void timebase_init(void)
{
    uint64_t s0, s1;
#if defined(ESP32C6)
    *(volatile uint32_t *)0x60096054UL |= 1u;          /* PCR_SYSTIMER_CONF: CLK_EN */
    *(volatile uint32_t *)0x60096058UL |= (1u << 22);  /* PCR_SYSTIMER_FUNC_CLK_CONF: FUNC_CLK_EN */
#endif
    SYSTIMER_CONF |= SYSTIMER_UNIT0_WORK_EN;
    if (!systimer_read(&s0)) return;
    uint32_t c0 = cyc32();
    do { if (!systimer_read(&s1)) return; } while (s1 - s0 < 160000u);   /* 10 ms */
    uint32_t c1 = cyc32();
    tb_ratio_q16 = (uint32_t)((((uint64_t)(c1 - c0)) << 16) / (s1 - s0));
    tb_sys = s1;
    tb_cyc = c1;
    tb_ready = 1;
}

static void put_dec(char **p, uint32_t v)
{
    char tmp[11]; int n = 0;
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *(*p)++ = tmp[--n];
}

/* one line, e.g. "cpu: 160 MHz (clk src 1)", so logs say what was measured */
static void report_clock(uint32_t src)
{
    char line[48], *p = line;
    const char *s = "cpu: ";
    while (*s) *p++ = *s++;
    if (tb_ready) put_dec(&p, (uint32_t)(((uint64_t)tb_ratio_q16 * 16u + 32768u) >> 16));
    else { *p++ = '?'; }
    s = " MHz (clk src ";
    while (*s) *p++ = *s++;
    put_dec(&p, src);
    *p++ = ')';
    *p = '\0';
    hal_send_str(line);
}

#if defined(ESP32C3)
/* --- ESP32-C3: XTAL -> BBPLL 480 MHz -> CPU 160 MHz -------------------------
 * The ROM leaves the CPU on XTAL/2 = 20 MHz.  This is esp-idf v6.0.2's
 * sequence (rtc_clk_init + rtc_clk_cpu_freq_set_config, 40 MHz XTAL),
 * with the register addresses and values of
 *   soc/esp32c3: rtc_cntl_reg.h, system_reg.h, regi2c_bbpll.h,
 *   hal/esp32c3: regi2c_ctrl_ll.h, esp_hal_clock clk_tree_ll.h,
 * and the ROM analog-I2C helpers (esp32c3.rom.ld).  APB becomes 80 MHz,
 * so a UART clocked from APB gets its divider scaled.
 */
typedef void (*rom_i2c_write_t)(uint8_t block, uint8_t host, uint8_t reg, uint8_t data);
typedef void (*rom_i2c_write_mask_t)(uint8_t block, uint8_t host, uint8_t reg,
                                     uint8_t msb, uint8_t lsb, uint8_t data);
#define ROM_I2C_WRITE      ((rom_i2c_write_t)0x4000195cUL)
#define ROM_I2C_WRITE_MASK ((rom_i2c_write_mask_t)0x40001960UL)
#define REG32(a)           (*(volatile uint32_t *)(a))
#define I2C_BBPLL          0x66
#define I2C_BBPLL_HOSTID   0

static void c3_xtal_to_pll160(void)
{
    /* wait until the UART has sent everything: APB is about to change */
    while ((UART_STATUS >> 16) & 0x3FFu) { }                      /* TXFIFO_CNT */
    while ((REG32(0x6000006CUL) >> 4) & 0xFu) { }                  /* FSM ST_UTX_OUT */

    /* analog I2C bus: reset all blocks, enable BBPLL (rtc_clk_init) */
    REG32(0x6000E044UL) |= (0x3FFu << 8);                          /* ANA_CONFIG_M */
    REG32(0x6000E044UL) &= ~(1u << 17);                            /* ANA_I2C_BBPLL_M */
    /* power up BBPLL: clear BB_I2C, BBPLL_I2C, BBPLL force-PD */
    REG32(0x60008000UL) &= ~((1u << 6) | (1u << 8) | (1u << 10));  /* RTC_CNTL_OPTIONS0 */
    /* digital part: PLL 480 MHz */
    REG32(0x600C0008UL) |= (1u << 2);                              /* PLL_FREQ_SEL */
    /* calibration start */
    REG32(0x6000E040UL) &= ~(1u << 2);                             /* BBPLL_STOP_FORCE_HIGH */
    REG32(0x6000E040UL) |=  (1u << 3);                             /* BBPLL_STOP_FORCE_LOW */
    /* analog part: 480 MHz from 40 MHz XTAL (clk_ll_bbpll_set_config) */
    ROM_I2C_WRITE(I2C_BBPLL, I2C_BBPLL_HOSTID, 4, 0x6B);                   /* MODE_HF */
    ROM_I2C_WRITE(I2C_BBPLL, I2C_BBPLL_HOSTID, 2, (5u << 4) | 0u);         /* DCHGP=5, REF_DIV=0 */
    ROM_I2C_WRITE(I2C_BBPLL, I2C_BBPLL_HOSTID, 3, 8);                      /* DIV_7_0 */
    ROM_I2C_WRITE_MASK(I2C_BBPLL, I2C_BBPLL_HOSTID, 5, 2, 0, 0);           /* DR1 */
    ROM_I2C_WRITE_MASK(I2C_BBPLL, I2C_BBPLL_HOSTID, 5, 6, 4, 0);           /* DR3 */
    ROM_I2C_WRITE(I2C_BBPLL, I2C_BBPLL_HOSTID, 6, (2u << 6) | (1u << 4) | 3u); /* DCUR */
    ROM_I2C_WRITE_MASK(I2C_BBPLL, I2C_BBPLL_HOSTID, 9, 1, 0, 2);           /* VCO_DBIAS */
    ROM_I2C_WRITE_MASK(I2C_BBPLL, I2C_BBPLL_HOSTID, 6, 5, 4, 2);           /* DHREF_SEL */
    ROM_I2C_WRITE_MASK(I2C_BBPLL, I2C_BBPLL_HOSTID, 6, 7, 6, 1);           /* DLREF_SEL */
    for (volatile int i = 0; i < 2000; i++) { }                    /* let it lock (~0.1 ms) */

    /* UART clocked from APB: scale its baud divider by 80 MHz / old APB */
    uint32_t old_apb_mhz = 40u / ((REG32(0x600C0058UL) & 0x3FFu) + 1u); /* XTAL / (PRE_DIV+1) */
    uint32_t uart_sclk = (REG32(0x60000078UL) >> 20) & 0x3u;       /* 1 = APB */

    /* CPU: 160 MHz from PLL, divider 1, source PLL (rtc_clk_cpu_freq_to_pll_mhz) */
    REG32(0x600C0008UL) = (REG32(0x600C0008UL) & ~0x3u) | 0x1u;    /* CPUPERIOD_SEL = 1 */
    REG32(0x600C0058UL) &= ~0x3FFu;                                /* PRE_DIV_CNT = 0 */
    REG32(0x600C0058UL) = (REG32(0x600C0058UL) & ~(0x3u << 10)) | (1u << 10); /* SOC_CLK_SEL = PLL */

    if (uart_sclk == 1u && old_apb_mhz) {
        uint32_t d = REG32(0x60000014UL);                          /* UART_CLKDIV */
        uint32_t div16 = ((d & 0xFFFu) << 4) | ((d >> 20) & 0xFu);
        div16 = div16 * 80u / old_apb_mhz;
        REG32(0x60000014UL) = (d & ~((0xFu << 20) | 0xFFFu)) | ((div16 & 0xFu) << 20) | (div16 >> 4);
    }
}
#endif

#if defined(ESP32C6)
/* --- ESP32-C6: XTAL -> BBPLL 480 MHz -> CPU 160 MHz -------------------------
 * The ROM leaves the CPU on the 40 MHz XTAL.  This follows esp-idf v6.x
 * (esp_hw_support/port/esp32c6/rtc_clk_init.c, rtc_clk.c; esp_hal_clock
 * esp32c6 clk_tree_ll.h; esp_hal_regi2c/esp32c6/regi2c_impl.c), with the
 * register addresses of soc/esp32c6/register/soc/{pcr,pmu,i2c_ana_mst,
 * modem_lpcon,modem_syscon}_reg.h:
 *   1. modem clock-gating map for HP_ACTIVE (analog I2C master clocked),
 *   2. HP regulator bias to esp-idf's default for PLL operation (25),
 *   3. MSPI fast divider 6 (flash clock 80 MHz after the switch),
 *   4. BBPLL power-up and its analog configuration over the analog I2C
 *      master (the C6 ROM has no rom_i2c_writeReg),
 *   5. CPU HS divider 3 (160 MHz), SOC_CLK_SEL = PLL.
 * The UART is clocked from the XTAL (PCR UART0 SCLK_SEL default) and
 * keeps its baud rate; AHB/APB use their HS dividers (40 MHz).
 */
#define REG32(a)            (*(volatile uint32_t *)(a))
#define PCR_BASE            0x60096000UL
#define PCR_MSPI_CLK_CONF   (PCR_BASE + 0x01CUL)
#define PCR_SYSCLK_CONF     (PCR_BASE + 0x110UL)
#define PCR_CPU_FREQ_CONF   (PCR_BASE + 0x118UL)
#define PMU_BASE            0x600B0000UL
#define PMU_HP_ACTIVE_ICG_MODEM   (PMU_BASE + 0x00CUL)
#define PMU_HP_ACTIVE_HP_REG0     (PMU_BASE + 0x028UL)
#define PMU_IMM_HP_CK_POWER       (PMU_BASE + 0x0CCUL)
#define PMU_IMM_SLEEP_SYSCLK      (PMU_BASE + 0x0D0UL)
#define PMU_IMM_MODEM_ICG         (PMU_BASE + 0x0DCUL)
#define MODEM_SYSCON_POWER_ST     (0x600A9800UL + 0x0CUL)
#define MODEM_LPCON_CLK_CONF      (0x600AF000UL + 0x018UL)
#define MODEM_LPCON_POWER_ST      (0x600AF000UL + 0x020UL)
#define I2C_ANA_MST               0x600AF800UL
#define I2C_ANA_MST_CONF0         (I2C_ANA_MST + 0x18UL)
#define I2C_ANA_MST_CONF1         (I2C_ANA_MST + 0x1CUL)
#define I2C_ANA_MST_CONF2         (I2C_ANA_MST + 0x20UL)
#define I2C_BBPLL                 0x66u

static void setfield(uint32_t reg, uint32_t shift, uint32_t mask, uint32_t v)
{
    REG32(reg) = (REG32(reg) & ~(mask << shift)) | ((v & mask) << shift);
}

/* analog I2C master, BBPLL slave (regi2c_impl.c: regi2c_enable_block) */
static volatile uint32_t *bbpll_i2c(void)
{
    uint32_t sel = (REG32(I2C_ANA_MST_CONF2) >> 9) & 1u;        /* BBPLL_MST_SEL */
    REG32(I2C_ANA_MST_CONF1) = ~(1u << 7) & 0xFFFFFFu;          /* BBPLL_RD_MASK */
    return (volatile uint32_t *)(I2C_ANA_MST + 4u * (sel ? 0u : 1u));
}

static uint8_t bbpll_read(uint8_t reg)
{
    volatile uint32_t *c = bbpll_i2c();
    while (*c & (1u << 25)) { }                                  /* busy */
    *c = I2C_BBPLL | ((uint32_t)reg << 8);
    while (*c & (1u << 25)) { }
    return (uint8_t)(*c >> 16);
}

static void bbpll_write(uint8_t reg, uint8_t data)
{
    volatile uint32_t *c = bbpll_i2c();
    while (*c & (1u << 25)) { }
    *c = I2C_BBPLL | ((uint32_t)reg << 8) | (1u << 24) | ((uint32_t)data << 16);
    while (*c & (1u << 25)) { }
}

static void bbpll_write_mask(uint8_t reg, uint8_t msb, uint8_t lsb, uint8_t data)
{
    uint8_t m = (uint8_t)(((1u << (msb - lsb + 1)) - 1u) << lsb);
    bbpll_write(reg, (uint8_t)((bbpll_read(reg) & ~m) | ((data << lsb) & m)));
}

static void c6_xtal_to_pll160(void)
{
    while ((UART_STATUS >> 16) & 0x3FFu) { }                    /* TX FIFO empty */
    while ((REG32(0x60000070UL) >> 4) & 0xFu) { }                /* FSM ST_UTX_OUT */

    /* 1. modem ICG map: HP_ACTIVE code 2, ungate MODEM_APB, I2C_MST, LP_APB */
    setfield(PMU_HP_ACTIVE_ICG_MODEM, 30, 0x3u, 2u);
    setfield(MODEM_SYSCON_POWER_ST, 28, 0xFu, 1u << 2);
    setfield(MODEM_LPCON_POWER_ST, 24, 0xFu, 1u << 2);
    setfield(MODEM_LPCON_POWER_ST, 28, 0xFu, 1u << 2);
    REG32(PMU_IMM_MODEM_ICG) |= (1u << 31);                      /* UPDATE_DIG_ICG_MODEM_EN */
    REG32(PMU_IMM_SLEEP_SYSCLK) |= (1u << 28);                   /* UPDATE_DIG_ICG_SWITCH */
    REG32(MODEM_LPCON_CLK_CONF) |= (1u << 2);                    /* CLK_I2C_MST_EN */

    /* 2. HP regulator: at least esp-idf's default bias for the PLL */
    if (((REG32(PMU_HP_ACTIVE_HP_REG0) >> 27) & 0x1Fu) < 25u)
        setfield(PMU_HP_ACTIVE_HP_REG0, 27, 0x1Fu, 25u);

    /* 3. flash clock divider for the HS root (480/6 = 80 MHz) */
    setfield(PCR_MSPI_CLK_CONF, 8, 0xFFu, 5u);

    /* 4. BBPLL: power up, calibrate, 480 MHz from 40 MHz XTAL */
    REG32(PMU_IMM_HP_CK_POWER) |= (1u << 28) | (1u << 29) | (1u << 30);  /* XPD_BB_I2C, _BBPLL_I2C, _BBPLL */
    REG32(PMU_IMM_HP_CK_POWER) |= (1u << 25);                    /* GLOBAL_BBPLL_ICG */
    REG32(I2C_ANA_MST_CONF0) &= ~(1u << 2);                      /* STOP_FORCE_HIGH */
    REG32(I2C_ANA_MST_CONF0) |=  (1u << 3);                      /* STOP_FORCE_LOW */
    bbpll_write(2, (5u << 4) | 0u);                              /* DCHGP=5, REF_DIV=0 */
    bbpll_write(3, 8);                                           /* DIV_7_0 */
    bbpll_write_mask(5, 2, 0, 0);                                /* DR1 */
    bbpll_write_mask(5, 6, 4, 0);                                /* DR3 */
    bbpll_write(6, (1u << 6) | (3u << 4) | 3u);                  /* DLREF, DHREF, DCUR */
    bbpll_write_mask(9, 1, 0, 2);                                /* VCO_DBIAS */
    for (uint32_t i = 0; i < 4000000u && !(REG32(I2C_ANA_MST_CONF0) & (1u << 24)); i++) { }  /* CAL_DONE */
    for (volatile int i = 0; i < 400; i++) { }                   /* ~10 us at 40 MHz */
    REG32(I2C_ANA_MST_CONF0) &= ~(1u << 3);
    REG32(I2C_ANA_MST_CONF0) |=  (1u << 2);

    /* 5. CPU: HS divider 3 (PCR_CPU_HS_DIV_NUM = 0, no 120 MHz force), source PLL */
    REG32(PCR_CPU_FREQ_CONF) &= ~((0xFFu << 8) | (1u << 16));
    setfield(PCR_SYSCLK_CONF, 16, 0x3u, 1u);
}
#endif

void hal_setup(const enum clock_mode clock)
{
    uint32_t clk_src = 0;

    /* Kill watchdogs the ROM left running — must happen before any long operation */
    disable_wdts();
    perfcounter_init();

    if (clock != CLOCK_BENCHMARK)
        goto calibrate;

#if defined(ESP32C3)
    /*
     * 160 MHz if the ROM left the CPU on the PLL: SYSTEM_SYSCLK_CONF_REG
     * (0x600C0058) SOC_CLK_SEL [11:10] = 1, then SYSTEM_CPU_PER_CONF_REG
     * (0x600C0008) CPUPERIOD_SEL [1:0] = 1, as esp-idf's
     * clk_ll_cpu_set_freq_mhz_from_pll does.  APB (and the UART) stay at
     * 80 MHz.  On the XTAL the clock is kept: enabling the PLL needs its
     * analog configuration.  (The previous code wrote 0x600C0000, which is
     * SYSTEM_CPU_PERI_CLK_EN_REG on the C3.)
     */
    {
        volatile uint32_t *sysclk  = (volatile uint32_t *)0x600C0058UL;
        volatile uint32_t *cpu_per = (volatile uint32_t *)0x600C0008UL;
        clk_src = (*sysclk >> 10) & 0x3u;              /* 0 XTAL, 1 PLL, 2 RC_FAST */
        if (clk_src == 0u)
            c3_xtal_to_pll160();                       /* ROM default: XTAL/2 = 20 MHz */
        else if (clk_src == 1u)
            *cpu_per = (*cpu_per & ~0x3u) | 0x1u;
        clk_src = (*sysclk >> 10) & 0x3u;
    }
#elif defined(ESP32C6)
    {
        clk_src = (REG32(PCR_SYSCLK_CONF) >> 16) & 0x3u;  /* 0 XTAL, 1 PLL, 2 RC_FAST */
        if (clk_src != 1u)
            c6_xtal_to_pll160();
        else                                               /* on the PLL: CPU = 480/3 */
            REG32(PCR_CPU_FREQ_CONF) &= ~((0xFFu << 8) | (1u << 16));
        clk_src = (REG32(PCR_SYSCLK_CONF) >> 16) & 0x3u;
    }
#endif

calibrate:
    timebase_init();
    report_clock(clk_src);
}


uint64_t hal_get_time(void)
{
    uint64_t s;
    uint32_t c = cyc32();
    if (!tb_ready || !systimer_read(&s))
        return (uint64_t)c;
    uint64_t est = tb_cyc + (((s - tb_sys) * tb_ratio_q16) >> 16);
    return est + (uint64_t)(int64_t)(int32_t)(c - (uint32_t)est);
}


/* -------------------------------------------------------------------------
 * hal_get_time — 32-bit machine cycle counter, zero-extended to uint64_t.
 *
 * ESP32-C3 and ESP32-C6 only implement a 32-bit mcycle CSR (no mcycleh).
 * Accessing mcycleh causes an Illegal Instruction trap on these chips.
 * Espressif's own IDF reads only 32-bit mcycle (esp_cpu_cycle_count_t
 * is typedef'd to uint32_t in esp_cpu.h).
 *
 * Overflow period at 160 MHz: 2^32 / 160e6 ≈ 26.8 s — more than enough
 * for any single KEM operation.  The API returns uint64_t for portability
 * (callers that compute differences still work correctly for durations
 * shorter than the overflow period).
 * ------------------------------------------------------------------------- */
/*
uint64_t hal_get_time(void)
{
    uint32_t lo;
    __asm__ volatile ("csrr %0, mcycle" : "=r"(lo));
    return (uint64_t)lo;
}*/

/* -------------------------------------------------------------------------
 * hal_get_stack_size — distance from current SP down to the heap ceiling.
 * Useful for stack-usage reporting in bench output.
 * ------------------------------------------------------------------------- */
extern char end;           /* linker-defined symbol: top of BSS = heap base */
static char *heap_end = NULL;

size_t hal_get_stack_size(void)
{
    register char *sp;
    __asm__ volatile ("mv %0, sp" : "=r"(sp));
    if (!heap_end) heap_end = &end;
    return (size_t)(sp - heap_end);
}

/* -------------------------------------------------------------------------
 * __wrap__sbrk — simple bump-pointer heap allocator.
 *
 * Linked via -Wl,--wrap=_sbrk so newlib's malloc calls us.
 * Heap grows upward from the &end linker symbol.
 * ------------------------------------------------------------------------- */
void *__wrap__sbrk(intptr_t incr)
{
    if (!heap_end) heap_end = &end;
    char *prev = heap_end;
    heap_end += incr;
    return (void *)prev;
}

/* =========================================================================
 * Newlib / nosys.specs syscall stubs
 * ========================================================================= */

/* _write — redirect stdout/stderr to UART0 so printf works */
int _write(int fd, const char *buf, int len)
{
    int i;
    (void)fd;
    for (i = 0; i < len; i++) {
        if (buf[i] == '\n')
            uart_putc('\r');
        uart_putc(buf[i]);
    }
    return len;
}

int _read(int fd, char *buf, int len)
{
    (void)fd; (void)buf; (void)len;
    errno = ENOSYS;
    return -1;
}

int _close(int fd)
{
    (void)fd;
    errno = ENOSYS;
    return -1;
}

int _lseek(int fd, int offset, int whence)
{
    (void)fd; (void)offset; (void)whence;
    errno = ENOSYS;
    return -1;
}

int _fstat(int fd, struct stat *st)
{
    (void)fd;
    st->st_mode = S_IFCHR;   /* character device — makes newlib flush eagerly */
    return 0;
}

int _isatty(int fd)
{
    return (fd == 1 || fd == 2) ? 1 : 0;
}

int _getpid(void) { return 1; }

int _kill(int pid, int sig)
{
    (void)pid; (void)sig;
    errno = ENOSYS;
    return -1;
}

/* _exit — print result banner, optionally trigger chip reset, then spin.
 *
 * The test/bench harness calls _exit(0) on PASS, _exit(1) on FAIL.
 * The banner is readable in any serial terminal.
 */
void _exit(int status)
{
    hal_send_str(status == 0
        ? "\r\n========== [PASS] ==========\r\n"
        : "\r\n========== [FAIL] ==========\r\n");

    /* Flush UART TX FIFO before resetting */
    while (TXFIFO_CNT(UART_STATUS) != 0)
        ;

#if defined(ESP32C3)
    /*
     * Trigger a software system reset via RTC_CNTL_OPTIONS0_REG.
     * RTC_CNTL base: 0x60008000
     * OPTIONS0 (offset 0x0), bit 31: SW_SYS_RST
     * Writing 1 causes an immediate chip reset so esptool can re-flash
     * without pressing the RESET button.
     */
    volatile uint32_t *rtc_options0 = (volatile uint32_t *)0x60008000UL;
    *rtc_options0 |= (1u << 31);
#elif defined(ESP32C6)
    /*
     * ESP32-C6 reset via LP_AON_CFG0 or via WDT.
     * TODO: add C6-specific reset.  For now just spin — press RESET manually.
     */
#endif

    /* Should never reach here; spin in case reset doesn't fire */
    while (1) { }
}

#include <stdint.h>
#include <stddef.h>

#include "arch/csr.h"
#include "arch/trap.h"
#include "drivers/platform.h"
#include "drivers/htif.h"
#include "drivers/uart.h"
#include "drivers/clint.h"
#include "drivers/plic.h"
#include "drivers/i2c.h"
#include "drivers/mailbox.h"
#include "drivers/gpio.h"
#include "lib/printf.h"
#include "lib/string.h"

/* =========================================================================
 * Shared Volatile IRQ Counters & Multi-Hart Sync State
 * ========================================================================= */
static volatile uint32_t g_timer_irq_count    = 0;
static volatile uint32_t g_i2c_irq_count      = 0;
static volatile uint32_t g_i2c_last_isr       = 0;
static volatile uint32_t g_mbox_ch0_irq_count = 0;
static volatile uint32_t g_mbox_ch1_irq_count = 0;
static volatile uint32_t g_mbox_ch2_irq_count = 0;
static volatile uint32_t g_gpio_irq_count     = 0;
static volatile uint32_t g_gpio_irq_pins      = 0;

static volatile uint32_t g_hart1_ready        = 0;
static volatile uint32_t g_hart1_ipi_count    = 0;
static volatile uint32_t g_hart1_done         = 0;

#define TIMER_PERIOD_TICKS 5000UL
#define HART1_CMD_SQUARE   0x1001U
#define HART1_CMD_SHUTDOWN 0xFFFFU

/* =========================================================================
 * Interrupt Callbacks
 * ========================================================================= */
static void on_timer_irq(uint64_t hartid, uint32_t irq_id) {
    (void)irq_id;
    if (hartid == 0) {
        g_timer_irq_count++;
        if (g_timer_irq_count < 3) {
            clint_timer_set_delta(0, TIMER_PERIOD_TICKS);
        }
    }
}

static void on_soft_irq(uint64_t hartid, uint32_t irq_id) {
    (void)irq_id;
    if (hartid == 1) {
        g_hart1_ipi_count++;
    }
}

static void on_i2c_irq(uint64_t hartid, uint32_t irq_id) {
    (void)hartid;
    (void)irq_id;
    uint32_t isr = i2c_read_isr();
    g_i2c_last_isr = isr;
    g_i2c_irq_count++;
    i2c_clear_isr(isr);
}

static void on_mbox_ch0_irq(uint64_t hartid, uint32_t irq_id) {
    (void)hartid;
    (void)irq_id;
    uint32_t st = mbox_read_irq_stat(MBOX_CH_H0_TO_H1);
    mbox_clear_irq_stat(MBOX_CH_H0_TO_H1, st);
    g_mbox_ch0_irq_count++;
}

static void on_mbox_ch1_irq(uint64_t hartid, uint32_t irq_id) {
    (void)hartid;
    (void)irq_id;
    uint32_t st = mbox_read_irq_stat(MBOX_CH_H1_TO_H0);
    mbox_clear_irq_stat(MBOX_CH_H1_TO_H0, st);
    g_mbox_ch1_irq_count++;
}

static void on_mbox_ch2_irq(uint64_t hartid, uint32_t irq_id) {
    (void)hartid;
    (void)irq_id;
    uint32_t st = mbox_read_irq_stat(MBOX_CH_COPROC_RPC);
    mbox_clear_irq_stat(MBOX_CH_COPROC_RPC, st);
    g_mbox_ch2_irq_count++;
}

static void on_gpio_irq(uint64_t hartid, uint32_t irq_id) {
    (void)hartid;
    (void)irq_id;
    uint32_t st = gpio_read_irq_stat();
    g_gpio_irq_pins |= st;
    g_gpio_irq_count++;
    gpio_clear_irq_stat(st);
}

/* Software IEEE 802.3 CRC32 reference for verifying Mailbox Coprocessor RPC */
static uint32_t sw_crc32_word(uint32_t data) {
    uint32_t crc = 0xFFFFFFFFU;
    for (int i = 0; i < 4; ++i) {
        uint8_t b = (uint8_t)((data >> (i * 8)) & 0xFFU);
        crc ^= b;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
        }
    }
    return crc ^ 0xFFFFFFFFU;
}

/* =========================================================================
 * Individual Peripheral Test Suites (executed on Hart 0)
 * ========================================================================= */
static int test_uart(uint64_t dtb_addr) {
    kprintf("\n[TEST 1/6] UART (NS16550A @ 0x%lx)\n", UART0_BASE);
    kprintf("  Hart 0 booted, DTB @ 0x%lx, mstatus=0x%lx\n",
            dtb_addr, csr_read(mstatus));
    if (uart_self_test_loopback() != 0) {
        kprintf("  [FAIL] NS16550A scratch register check failed!\n");
        return -1;
    }
    kprintf("  [PASS] NS16550A TX + register integrity verified.\n");
    return 0;
}

static int test_clint_timer(void) {
    kprintf("\n[TEST 2/6] CLINT Machine Timer (@ 0x%lx)\n", CLINT_BASE);
    uint64_t t0 = clint_get_mtime();
    g_timer_irq_count = 0;

    clint_timer_set_delta(0, TIMER_PERIOD_TICKS);
    while (g_timer_irq_count < 3) {
        cpu_wfi();
    }
    uint64_t t1 = clint_get_mtime();
    kprintf("  Received %u timer IRQs, elapsed mtime = %lu ticks\n",
            g_timer_irq_count, (t1 - t0));

    if (g_timer_irq_count != 3 || t1 <= t0) {
        kprintf("  [FAIL] Unexpected timer count or mtime.\n");
        return -1;
    }
    kprintf("  [PASS] CLINT timer interrupts verified.\n");
    return 0;
}

static int test_i2c(void) {
    kprintf("\n[TEST 3/6] I2C Master Controller (@ 0x%lx, PLIC IRQ %u)\n",
            I2C0_BASE, IRQ_I2C0);

    g_i2c_irq_count = 0;
    i2c_init(100, 1);  /* 100kHz divider, IRQ enabled */

    /* 1. Full 7-bit I2C bus scan */
    uint8_t found[8];
    int found_cnt = 0;
    kprintf("  Scanning I2C bus (0x08..0x77): ");
    for (uint8_t addr = 0x08; addr <= 0x77; ++addr) {
        if (i2c_probe(addr) == I2C_OK) {
            if (found_cnt < 8) found[found_cnt++] = addr;
            kprintf("0x%02x ", addr);
        }
    }
    kprintf("(%d devices found)\n", found_cnt);
    if (found_cnt != 3 ||
        found[0] != I2C_ADDR_TMP102 ||
        found[1] != I2C_ADDR_EEPROM ||
        found[2] != I2C_ADDR_IMU) {
        kprintf("  [FAIL] Expected 3 virtual I2C devices (0x48, 0x50, 0x68).\n");
        return -1;
    }

    /* Verify NACK on unpopulated address */
    if (i2c_probe(0x55) != I2C_ERR_NACK) {
        kprintf("  [FAIL] Expected NACK for absent slave 0x55.\n");
        return -1;
    }

    /* 2. TMP102 Temperature Sensor (0x48) */
    uint8_t id_buf[2];
    int32_t temp_mc = 0;
    if (i2c_read_reg(I2C_ADDR_TMP102, 0x0F, id_buf, 2) != I2C_OK ||
        i2c_tmp102_read_temp_mc(&temp_mc) != I2C_OK) {
        kprintf("  [FAIL] Failed reading TMP102 sensor.\n");
        return -1;
    }
    uint16_t tmp_id = ((uint16_t)id_buf[0] << 8) | id_buf[1];
    kprintf("  TMP102 (0x48): DeviceID=0x%04x, Temp=%d.%03d C\n",
            tmp_id, temp_mc / 1000, (temp_mc >= 0 ? temp_mc : -temp_mc) % 1000);
    if (tmp_id != 0x0102 || temp_mc != 25500) {
        kprintf("  [FAIL] Unexpected TMP102 values.\n");
        return -1;
    }

    /* 3. AT24C02 EEPROM (0x50): read factory header, write & verify payload */
    char hdr[16];
    if (i2c_read_reg(I2C_ADDR_EEPROM, 0x00, (uint8_t *)hdr, 16) != I2C_OK) {
        kprintf("  [FAIL] Failed reading EEPROM header.\n");
        return -1;
    }
    hdr[15] = '\0';
    kprintf("  EEPROM (0x50): Factory header = \"%s\"\n", hdr);

    const char *msg = "HELLO_RISCV_I2C!";
    char rbuf[17];
    memset(rbuf, 0, sizeof(rbuf));
    if (i2c_write_reg(I2C_ADDR_EEPROM, 0x20, (const uint8_t *)msg, 16) != I2C_OK ||
        i2c_read_reg(I2C_ADDR_EEPROM, 0x20, (uint8_t *)rbuf, 16) != I2C_OK) {
        kprintf("  [FAIL] EEPROM R/W transaction error.\n");
        return -1;
    }
    kprintf("  EEPROM (0x50): Write/Readback @ 0x20 = \"%s\"\n", rbuf);
    if (memcmp(msg, rbuf, 16) != 0) {
        kprintf("  [FAIL] EEPROM readback mismatch!\n");
        return -1;
    }

    /* 4. IMU / RTC Sensor (0x68) */
    uint8_t whoami = 0;
    uint8_t accel[6];
    if (i2c_read_reg(I2C_ADDR_IMU, 0x75, &whoami, 1) != I2C_OK ||
        i2c_read_reg(I2C_ADDR_IMU, 0x3B, accel, 6) != I2C_OK) {
        kprintf("  [FAIL] IMU read error.\n");
        return -1;
    }
    int16_t ax = (int16_t)(((uint16_t)accel[0] << 8) | accel[1]);
    int16_t ay = (int16_t)(((uint16_t)accel[2] << 8) | accel[3]);
    int16_t az = (int16_t)(((uint16_t)accel[4] << 8) | accel[5]);
    kprintf("  IMU    (0x68): WHO_AM_I=0x%02x, Accel=(%d, %d, %d)\n",
            whoami, ax, ay, az);
    if (whoami != 0x68) {
        kprintf("  [FAIL] IMU WHO_AM_I mismatch.\n");
        return -1;
    }

    /* Wait for pending I2C completion IRQ to be serviced */
    while (g_i2c_irq_count == 0) {
        cpu_wfi();
    }

    kprintf("  I2C PLIC IRQs handled: %u\n", g_i2c_irq_count);
    if (g_i2c_irq_count == 0) {
        kprintf("  [FAIL] Expected PLIC IRQ from I2C controller.\n");
        return -1;
    }

    kprintf("  [PASS] I2C scan, TMP102, EEPROM R/W, IMU, and IRQ verified.\n");
    return 0;
}

static int rpc_call_irq_driven(uint16_t cmd, uint16_t tag, uint32_t payload,
                               uint16_t *out_status, uint32_t *out_result) {
    uint32_t before = g_mbox_ch2_irq_count;
    int rc = mbox_rpc_call(cmd, tag, payload, out_status, out_result);
    if (rc != 0) return rc;
    while (g_mbox_ch2_irq_count == before) {
        cpu_wfi();
    }
    return 0;
}

static int test_mailbox_coproc_rpc(void) {
    kprintf("\n[TEST 4/6] Hardware Mailbox Coprocessor RPC (Ch 2 @ 0x%lx, IRQ %u)\n",
            MBOX_BASE + 0x80UL, IRQ_MBOX_CH2);

    g_mbox_ch2_irq_count = 0;
    mbox_enable_irq(MBOX_CH_COPROC_RPC, 1);

    uint16_t st = 0;
    uint32_t res = 0;

    /* 1. VERSION */
    if (rpc_call_irq_driven(MBOX_RPC_VERSION, 0x0001, 0, &st, &res) != 0 ||
        st != 0 || res != 0x52563634U) {
        kprintf("  [FAIL] RPC_VERSION failed (st=%u, res=0x%08x)\n", st, res);
        return -1;
    }
    kprintf("  RPC_VERSION : 0x%08x (\"RV64\")\n", res);

    /* 2. ECHO */
    if (rpc_call_irq_driven(MBOX_RPC_ECHO, 0x0002, 0xDEADBEEFU, &st, &res) != 0 ||
        st != 0 || res != 0xDEADBEEFU) {
        kprintf("  [FAIL] RPC_ECHO failed\n");
        return -1;
    }
    kprintf("  RPC_ECHO    : 0x%08x\n", res);

    /* 3. ADD16 */
    uint32_t operands = (1234U << 16) | 5678U;
    if (rpc_call_irq_driven(MBOX_RPC_ADD16, 0x0003, operands, &st, &res) != 0 ||
        st != 0 || res != 6912U) {
        kprintf("  [FAIL] RPC_ADD16 failed (res=%u)\n", res);
        return -1;
    }
    kprintf("  RPC_ADD16   : 1234 + 5678 = %u\n", res);

    /* 4. Hardware CRC32 */
    const uint32_t test_word = 0x12345678U;
    const uint32_t expected_crc = sw_crc32_word(test_word);
    if (rpc_call_irq_driven(MBOX_RPC_CRC32, 0x0004, test_word, &st, &res) != 0 ||
        st != 0 || res != expected_crc) {
        kprintf("  [FAIL] RPC_CRC32 mismatch (hw=0x%08x, sw=0x%08x)\n",
                res, expected_crc);
        return -1;
    }
    kprintf("  RPC_CRC32   : CRC32(0x%08x) = 0x%08x (matches SW ref)\n",
            test_word, res);
    kprintf("  Mailbox Ch2 PLIC IRQs handled: %u\n", g_mbox_ch2_irq_count);

    if (g_mbox_ch2_irq_count < 4) {
        kprintf("  [FAIL] Expected at least 4 PLIC IRQs on Ch 2.\n");
        return -1;
    }

    kprintf("  [PASS] Mailbox Coprocessor RPC verified.\n");
    return 0;
}

static int test_mailbox_dual_hart_ipc(void) {
    kprintf("\n[TEST 5/6] Hardware Mailbox Dual-Hart IPC + CLINT IPI (Ch 0/1, IRQs %u/%u)\n",
            IRQ_MBOX_CH0, IRQ_MBOX_CH1);

    /* Wait briefly to see if Spike was launched with -p2 (Hart 1 online) */
    for (volatile uint32_t spin = 0; spin < 200000 && !g_hart1_ready; ++spin) {
        mb();
    }

    if (!g_hart1_ready) {
        kprintf("  [INFO] Single-hart mode detected (launch Spike with -p2 for SMP IPC).\n");
        kprintf("  Running single-hart Mailbox Ch 1 FIFO + IRQ loopback test...\n");
        g_mbox_ch1_irq_count = 0;
        mbox_enable_irq(MBOX_CH_H1_TO_H0, 1);
        mbox_send(MBOX_CH_H1_TO_H0, 0x11112222U, 0x33334444U);
        while (g_mbox_ch1_irq_count == 0) {
            cpu_wfi();
        }
        mbox_msg_t m;
        if (mbox_recv(MBOX_CH_H1_TO_H0, &m) != 0 ||
            m.lo != 0x11112222U || m.hi != 0x33334444U ||
            g_mbox_ch1_irq_count == 0) {
            kprintf("  [FAIL] Single-hart Mailbox loopback failed.\n");
            return -1;
        }
        kprintf("  [PASS] Mailbox Ch 1 FIFO + PLIC IRQ verified (irqs=%u).\n",
                g_mbox_ch1_irq_count);
        return 0;
    }

    /* Dual-Hart Mode (-p2) */
    /* 1. Send CLINT Software Interrupt (IPI) to Hart 1 */
    clint_send_ipi(1);
    while (g_hart1_ipi_count == 0) {
        mb();
    }
    kprintf("  CLINT IPI   : Hart 0 -> Hart 1 acknowledged (count=%u)\n",
            g_hart1_ipi_count);

    /* 2. Exchange 4 work-item packets via Mailbox Ch 0 (H0->H1) & Ch 1 (H1->H0) */
    g_mbox_ch1_irq_count = 0;
    mbox_enable_irq(MBOX_CH_H1_TO_H0, 1);

    for (uint32_t i = 1; i <= 4; ++i) {
        uint32_t input_x = i * 10U;
        uint32_t req_lo  = (i << 16) | HART1_CMD_SQUARE;
        if (mbox_send(MBOX_CH_H0_TO_H1, req_lo, input_x) != 0) {
            kprintf("  [FAIL] Failed sending IPC packet %u to Hart 1.\n", i);
            return -1;
        }

        while (mbox_is_empty(MBOX_CH_H1_TO_H0)) {
            mb();
        }
        mbox_msg_t resp;
        mbox_recv(MBOX_CH_H1_TO_H0, &resp);

        uint32_t expected = input_x * input_x + 1U;
        kprintf("  IPC Job #%u  : Hart 0 sent x=%u -> Hart 1 replied x^2+1=%u (tag=%u)\n",
                i, input_x, resp.hi, resp.lo >> 16);
        if ((resp.lo >> 16) != i || resp.hi != expected) {
            kprintf("  [FAIL] IPC reply mismatch (expected %u, got %u)\n",
                    expected, resp.hi);
            return -1;
        }
    }

    /* Shut down Hart 1 worker cleanly */
    mbox_send(MBOX_CH_H0_TO_H1, HART1_CMD_SHUTDOWN, 0);
    while (!g_hart1_done) {
        mb();
    }
    kprintf("  Mailbox IPC IRQs: Ch0(Hart1)=%u, Ch1(Hart0)=%u\n",
            g_mbox_ch0_irq_count, g_mbox_ch1_irq_count);

    if (g_mbox_ch0_irq_count < 4 || g_mbox_ch1_irq_count < 4) {
        kprintf("  [FAIL] Missing Mailbox IPC PLIC interrupts.\n");
        return -1;
    }
    kprintf("  [PASS] Dual-Hart Mailbox IPC & CLINT IPI verified.\n");
    return 0;
}

static int test_gpio(void) {
    kprintf("\n[TEST 6/6] GPIO Controller (@ 0x%lx, PLIC IRQ %u)\n",
            GPIO0_BASE, IRQ_GPIO0);

    g_gpio_irq_count = 0;
    g_gpio_irq_pins  = 0;

    /* Lower 16 pins = output, Upper 16 pins = input, enable loopback */
    gpio_set_dir(0x0000FFFFU);
    gpio_write(0x00000000U);
    gpio_set_loopback(1);
    gpio_clear_irq_stat(0xFFFFFFFFU);

    /* Enable rising-edge IRQ on input pin 20 (looped back from output pin 4) */
    gpio_enable_irq(1U << 20);

    /* Drive pattern with bit 4 = 1 (0xA55A has bit 4 set: 0x5A = 0101_1010) */
    gpio_write(0x0000A55AU);
    while (g_gpio_irq_count == 0) {
        cpu_wfi();
    }
    uint32_t readback = gpio_read();
    uint16_t upper = (uint16_t)(readback >> 16);

    kprintf("  GPIO Out=0x0000A55A -> Loopback In=0x%08x (upper=0x%04x)\n",
            readback, upper);
    kprintf("  GPIO Rising-Edge IRQ count=%u, latched_pins=0x%08x\n",
            g_gpio_irq_count, g_gpio_irq_pins);

    if (upper != 0xA55AU || g_gpio_irq_count == 0 || (g_gpio_irq_pins & (1U << 20)) == 0) {
        kprintf("  [FAIL] GPIO loopback or rising-edge IRQ failed.\n");
        return -1;
    }

    kprintf("  [PASS] GPIO I/O loopback and edge interrupt verified.\n");
    return 0;
}

/* =========================================================================
 * Hart 1 Secondary Worker Entry (Mailbox Ch 0 consumer -> Ch 1 producer)
 * ========================================================================= */
static void hart1_worker(void) {
    /* Configure PLIC M-mode context for Hart 1 (only Mailbox Ch 0 IRQ) */
    plic_init_hart(1);
    plic_set_priority(IRQ_MBOX_CH0, 2);
    plic_enable_irq(1, IRQ_MBOX_CH0);
    mbox_enable_irq(MBOX_CH_H0_TO_H1, 1);

    /* Enable Machine Software (IPI) + External (PLIC) interrupts on Hart 1 */
    csr_set(mie, MIE_MSIE | MIE_MEIE);
    cpu_enable_irq();

    mb();
    g_hart1_ready = 1;
    mb();

    while (1) {
        if (!mbox_is_empty(MBOX_CH_H0_TO_H1)) {
            mbox_msg_t req;
            if (mbox_recv(MBOX_CH_H0_TO_H1, &req) == 0) {
                uint16_t cmd = (uint16_t)(req.lo & 0xFFFFU);
                uint16_t tag = (uint16_t)((req.lo >> 16) & 0xFFFFU);
                if (cmd == HART1_CMD_SHUTDOWN) {
                    g_hart1_done = 1;
                    mb();
                    break;
                }
                if (cmd == HART1_CMD_SQUARE) {
                    uint32_t ans = req.hi * req.hi + 1U;
                    uint32_t resp_lo = ((uint32_t)tag << 16) | 0U;
                    mbox_send(MBOX_CH_H1_TO_H0, resp_lo, ans);
                }
            }
        } else {
            cpu_wfi();
        }
    }

    cpu_disable_irq();
    while (1) {
        cpu_wfi();
    }
}

/* =========================================================================
 * C Entry Point called by start.S for every hart
 * ========================================================================= */
void hart_main(uint64_t hartid, uint64_t dtb_addr) {
    if (hartid == 1) {
        hart1_worker();
    }
    if (hartid > 1) {
        while (1) cpu_wfi();
    }

    /* Hart 0: Primary SoC Master */
    uart_init();

    kprintf("\n============================================================\n");
    kprintf("  RISC-V 64-bit Bare-Metal SoC Demo on Spike Simulator\n");
    kprintf("  Peripherals: UART | CLINT | PLIC | I2C | Mailbox | GPIO\n");
    kprintf("============================================================\n");

    /* Register trap callbacks */
    trap_register_timer_cb(on_timer_irq);
    trap_register_soft_cb(on_soft_irq);
    trap_register_ext_cb(IRQ_I2C0,     on_i2c_irq);
    trap_register_ext_cb(IRQ_MBOX_CH0, on_mbox_ch0_irq);
    trap_register_ext_cb(IRQ_MBOX_CH1, on_mbox_ch1_irq);
    trap_register_ext_cb(IRQ_MBOX_CH2, on_mbox_ch2_irq);
    trap_register_ext_cb(IRQ_GPIO0,    on_gpio_irq);

    /* Configure PLIC for Hart 0 */
    plic_init_hart(0);
    plic_set_priority(IRQ_I2C0,     1);
    plic_set_priority(IRQ_MBOX_CH1, 2);
    plic_set_priority(IRQ_MBOX_CH2, 2);
    plic_set_priority(IRQ_GPIO0,    1);

    plic_enable_irq(0, IRQ_I2C0);
    plic_enable_irq(0, IRQ_MBOX_CH1);
    plic_enable_irq(0, IRQ_MBOX_CH2);
    plic_enable_irq(0, IRQ_GPIO0);

    /* Enable Machine Timer + External interrupts on Hart 0 */
    csr_set(mie, MIE_MTIE | MIE_MEIE);
    cpu_enable_irq();

    int failures = 0;
    failures += (test_uart(dtb_addr) != 0);
    failures += (test_clint_timer() != 0);
    failures += (test_i2c() != 0);
    failures += (test_mailbox_coproc_rpc() != 0);
    failures += (test_mailbox_dual_hart_ipc() != 0);
    failures += (test_gpio() != 0);

    kprintf("\n============================================================\n");
    if (failures == 0) {
        kprintf("  SUMMARY: ALL 6/6 PERIPHERAL & SMP TESTS PASSED!\n");
    } else {
        kprintf("  SUMMARY: %d TEST(S) FAILED!\n", failures);
    }
    kprintf("============================================================\n\n");

    htif_exit((uint64_t)failures);
}

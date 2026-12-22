#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "timers.h"
#include "event_groups.h"

#include "port_platform.h"
#include "drivers/platform.h"
#include "drivers/htif.h"
#include "drivers/uart.h"
#include "drivers/i2c.h"
#include "drivers/mailbox.h"
#include "drivers/gpio.h"
#include "lib/printf.h"
#include "lib/string.h"

/* =========================================================================
 * System Event Group Bits
 * ========================================================================= */
#define EVT_I2C_DONE    ( 1UL << 0 )
#define EVT_MBOX_DONE   ( 1UL << 1 )
#define EVT_GPIO_DONE   ( 1UL << 2 )
#define EVT_TIMER_DONE  ( 1UL << 3 )
#define EVT_ALL_DONE    ( EVT_I2C_DONE | EVT_MBOX_DONE | EVT_GPIO_DONE | EVT_TIMER_DONE )

#define NUM_SENSOR_SAMPLES  3U
#define NUM_GPIO_PULSES     3U

/* =========================================================================
 * Inter-Task Message Structs
 * ========================================================================= */
typedef struct {
    uint32_t seq;
    int32_t  temp_mc;
    int16_t  ax;
    int16_t  ay;
    int16_t  az;
    uint8_t  eeprom_ok;
} sensor_sample_t;

typedef struct {
    uint32_t seq;
    int32_t  temp_mc;
    uint32_t packed_word;
    uint32_t hw_crc32;
    uint8_t  crc_ok;
    uint8_t  eeprom_ok;
} telemetry_report_t;

/* =========================================================================
 * FreeRTOS Kernel Handles & ISR Counters
 * ========================================================================= */
static SemaphoreHandle_t  xUartMutex     = NULL;
static SemaphoreHandle_t  xI2cMutex      = NULL;
static SemaphoreHandle_t  xI2cDoneSem    = NULL;
static QueueHandle_t      xSensorQueue   = NULL;
static QueueHandle_t      xReportQueue   = NULL;
static EventGroupHandle_t xSystemEvents  = NULL;
static TimerHandle_t      xPulseTimer    = NULL;

static TaskHandle_t       xI2cTaskHandle     = NULL;
static TaskHandle_t       xMboxTaskHandle    = NULL;
static TaskHandle_t       xGpioTaskHandle    = NULL;
static TaskHandle_t       xMonitorTaskHandle = NULL;

static volatile uint32_t  g_i2c_isr_cnt      = 0;
static volatile uint32_t  g_mbox_isr_cnt     = 0;
static volatile uint32_t  g_gpio_isr_cnt     = 0;
static volatile uint32_t  g_timer_cb_cnt     = 0;
static volatile uint32_t  g_failures         = 0;

/* =========================================================================
 * Mutex-Protected UART Logging Helper
 * ========================================================================= */
#define LOG_LOCK()    do { if (xUartMutex) xSemaphoreTake(xUartMutex, portMAX_DELAY); } while (0)
#define LOG_UNLOCK()  do { if (xUartMutex) xSemaphoreGive(xUartMutex); } while (0)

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
 * PLIC External Interrupt Handlers (ISR -> FreeRTOS Synchronization)
 * ========================================================================= */
static void isr_i2c_handler(uint32_t irq_id, BaseType_t *pxHigherPriorityTaskWoken) {
    (void)irq_id;
    uint32_t isr = i2c_read_isr();
    i2c_clear_isr(isr);
    g_i2c_isr_cnt++;
    if (xI2cDoneSem != NULL) {
        xSemaphoreGiveFromISR(xI2cDoneSem, pxHigherPriorityTaskWoken);
    }
}

static void isr_mbox_ch2_handler(uint32_t irq_id, BaseType_t *pxHigherPriorityTaskWoken) {
    (void)irq_id;
    uint32_t st = mbox_read_irq_stat(MBOX_CH_COPROC_RPC);
    mbox_clear_irq_stat(MBOX_CH_COPROC_RPC, st);
    g_mbox_isr_cnt++;
    if (xMboxTaskHandle != NULL) {
        vTaskNotifyGiveFromISR(xMboxTaskHandle, pxHigherPriorityTaskWoken);
    }
}

static void isr_gpio_handler(uint32_t irq_id, BaseType_t *pxHigherPriorityTaskWoken) {
    (void)irq_id;
    uint32_t pins = gpio_read_irq_stat();
    gpio_clear_irq_stat(pins);
    g_gpio_isr_cnt++;
    if (xGpioTaskHandle != NULL && pins != 0U) {
        xTaskNotifyFromISR(xGpioTaskHandle, pins, eSetBits, pxHigherPriorityTaskWoken);
    }
}

/* =========================================================================
 * Task 1: Periodic I2C Sensor & EEPROM Task (Mutex + Binary Semaphore ISR)
 * ========================================================================= */
static void vI2cSensorTask(void *pvParameters) {
    (void)pvParameters;

    /* Initial bus scan with polling mode */
    xSemaphoreTake(xI2cMutex, portMAX_DELAY);
    i2c_init(100, 0);

    int dev_count = 0;
    uint8_t found[4] = { 0 };
    for (uint8_t addr = 0x08; addr <= 0x77; ++addr) {
        if (i2c_probe(addr) == I2C_OK) {
            if (dev_count < 4) found[dev_count] = addr;
            dev_count++;
        }
    }

    LOG_LOCK();
    kprintf("[Tick %4lu][I2C_Task ] Bus scan found %d devices: 0x%02x 0x%02x 0x%02x\n",
            (unsigned long)xTaskGetTickCount(), dev_count,
            found[0], found[1], found[2]);
    LOG_UNLOCK();

    if (dev_count != 3) {
        g_failures++;
    }

    /* Switch I2C controller to interrupt-driven mode */
    i2c_init(100, 1);
    xSemaphoreGive(xI2cMutex);

    TickType_t xLastWakeTime = xTaskGetTickCount();

    for (uint32_t seq = 1; seq <= NUM_SENSOR_SAMPLES; ++seq) {
        sensor_sample_t sample;
        memset(&sample, 0, sizeof(sample));
        sample.seq = seq;

        xSemaphoreTake(xI2cMutex, portMAX_DELAY);

        /* Drain any stale semaphore token before interrupt-driven I2C read */
        (void)xSemaphoreTake(xI2cDoneSem, 0);

        /* Read TMP102 temperature */
        if (i2c_tmp102_read_temp_mc(&sample.temp_mc) != I2C_OK) {
            g_failures++;
        }
        /* Wait for PLIC IRQ 2 completion semaphore */
        if (xSemaphoreTake(xI2cDoneSem, pdMS_TO_TICKS(50)) != pdTRUE) {
            g_failures++;
        }

        /* Read IMU 3-axis accelerometer */
        uint8_t accel[6] = { 0 };
        (void)xSemaphoreTake(xI2cDoneSem, 0);
        if (i2c_read_reg(I2C_ADDR_IMU, 0x3B, accel, 6) == I2C_OK) {
            sample.ax = (int16_t)(((uint16_t)accel[0] << 8) | accel[1]);
            sample.ay = (int16_t)(((uint16_t)accel[2] << 8) | accel[3]);
            sample.az = (int16_t)(((uint16_t)accel[4] << 8) | accel[5]);
        } else {
            g_failures++;
        }
        (void)xSemaphoreTake(xI2cDoneSem, pdMS_TO_TICKS(50));

        /* Write & verify a 4-byte log tag in AT24C02 EEPROM */
        uint8_t wtag[4] = { 'R', 'T', 'O', (uint8_t)('0' + seq) };
        uint8_t rtag[4] = { 0 };
        uint8_t ee_off  = (uint8_t)(0x40U + (seq - 1U) * 4U);
        (void)xSemaphoreTake(xI2cDoneSem, 0);
        int wrc = i2c_write_reg(I2C_ADDR_EEPROM, ee_off, wtag, 4);
        (void)xSemaphoreTake(xI2cDoneSem, pdMS_TO_TICKS(50));

        (void)xSemaphoreTake(xI2cDoneSem, 0);
        int rrc = i2c_read_reg(I2C_ADDR_EEPROM, ee_off, rtag, 4);
        (void)xSemaphoreTake(xI2cDoneSem, pdMS_TO_TICKS(50));

        sample.eeprom_ok = (wrc == I2C_OK && rrc == I2C_OK && memcmp(wtag, rtag, 4) == 0) ? 1U : 0U;
        if (!sample.eeprom_ok) {
            g_failures++;
        }

        xSemaphoreGive(xI2cMutex);

        LOG_LOCK();
        kprintf("[Tick %4lu][I2C_Task ] Sample #%u: Temp=%d.%03d C, Accel=(%d,%d,%d), EEPROM=%s\n",
                (unsigned long)xTaskGetTickCount(), sample.seq,
                sample.temp_mc / 1000, sample.temp_mc % 1000,
                sample.ax, sample.ay, sample.az,
                sample.eeprom_ok ? "OK" : "ERR");
        LOG_UNLOCK();

        xQueueSend(xSensorQueue, &sample, portMAX_DELAY);

        if (seq < NUM_SENSOR_SAMPLES) {
            vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(15));
        }
    }

    xEventGroupSetBits(xSystemEvents, EVT_I2C_DONE);
    vTaskSuspend(NULL);
}

/* =========================================================================
 * Task 2: Mailbox Hardware Coprocessor RPC Task (Queue + Task Notification)
 * ========================================================================= */
static int rtos_mbox_rpc(uint16_t cmd, uint16_t tag, uint32_t payload,
                         uint16_t *out_status, uint32_t *out_result) {
    /* Clear any pending notification count */
    (void)ulTaskNotifyTake(pdTRUE, 0);

    uint32_t req_lo = ((uint32_t)tag << 16) | (uint32_t)cmd;
    if (mbox_send(MBOX_CH_COPROC_RPC, req_lo, payload) != 0) {
        return -1;
    }

    /* Block until PLIC IRQ 5 wakes this task via vTaskNotifyGiveFromISR */
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50)) == 0) {
        return -2;
    }

    mbox_msg_t resp;
    if (mbox_recv(MBOX_CH_COPROC_RPC, &resp) != 0) {
        return -3;
    }
    if (((resp.lo >> 16) & 0xFFFFU) != tag) {
        return -4;
    }
    if (out_status) *out_status = (uint16_t)(resp.lo & 0xFFFFU);
    if (out_result) *out_result = resp.hi;
    return 0;
}

static void vMailboxRpcTask(void *pvParameters) {
    (void)pvParameters;
    mbox_enable_irq(MBOX_CH_COPROC_RPC, 1);

    /* Query Coprocessor Version on startup */
    uint16_t st = 0;
    uint32_t ver = 0;
    if (rtos_mbox_rpc(MBOX_RPC_VERSION, 0x00A0, 0, &st, &ver) != 0 ||
        st != 0 || ver != 0x52563634U) {
        g_failures++;
    } else {
        LOG_LOCK();
        kprintf("[Tick %4lu][MBOX_Task] Coprocessor online: VERSION=0x%08x (\"RV64\")\n",
                (unsigned long)xTaskGetTickCount(), ver);
        LOG_UNLOCK();
    }

    /* Process sensor samples from xSensorQueue and compute HW CRC32 */
    for (uint32_t i = 0; i < NUM_SENSOR_SAMPLES; ++i) {
        sensor_sample_t s;
        if (xQueueReceive(xSensorQueue, &s, portMAX_DELAY) == pdTRUE) {
            uint32_t packed = ((s.seq & 0xFFU) << 24)
                            | (((uint32_t)s.temp_mc & 0xFFFFU) << 8)
                            | ((uint32_t)((uint16_t)s.az >> 8) & 0xFFU);
            uint32_t hw_crc = 0;
            uint32_t sw_crc = sw_crc32_word(packed);

            int rc = rtos_mbox_rpc(MBOX_RPC_CRC32, (uint16_t)(0x0100U + s.seq),
                                   packed, &st, &hw_crc);

            telemetry_report_t rep;
            rep.seq         = s.seq;
            rep.temp_mc     = s.temp_mc;
            rep.packed_word = packed;
            rep.hw_crc32    = hw_crc;
            rep.crc_ok      = (rc == 0 && st == 0 && hw_crc == sw_crc) ? 1U : 0U;
            rep.eeprom_ok   = s.eeprom_ok;

            if (!rep.crc_ok) {
                g_failures++;
            }

            xQueueSend(xReportQueue, &rep, portMAX_DELAY);
        }
    }

    xEventGroupSetBits(xSystemEvents, EVT_MBOX_DONE);
    vTaskSuspend(NULL);
}

/* =========================================================================
 * Task 3: High-Priority GPIO Event Task (Preempted from PLIC IRQ 6)
 * ========================================================================= */
static void vGpioEventTask(void *pvParameters) {
    (void)pvParameters;

    /* Configure pins [15:0] as output, [31:16] as input, loopback enabled */
    gpio_set_dir(0x0000FFFFU);
    gpio_write(0x00000000U);
    gpio_set_loopback(1);
    gpio_clear_irq_stat(0xFFFFFFFFU);
    gpio_enable_irq(0x00070000U);  /* Rising-edge IRQ on input pins 16, 17, 18 */

    uint32_t handled = 0;
    while (handled < NUM_GPIO_PULSES) {
        uint32_t notified_pins = 0;
        xTaskNotifyWait(0, 0xFFFFFFFFUL, &notified_pins, portMAX_DELAY);

        uint32_t expected_bit = (1U << (16U + handled));
        handled++;

        LOG_LOCK();
        kprintf("[Tick %4lu][GPIO_Task] Preempted by IRQ 6! Event #%u, pins=0x%08x (expected 0x%08x)\n",
                (unsigned long)xTaskGetTickCount(), handled, notified_pins, expected_bit);
        LOG_UNLOCK();

        if ((notified_pins & expected_bit) == 0U) {
            g_failures++;
        }
    }

    xEventGroupSetBits(xSystemEvents, EVT_GPIO_DONE);
    vTaskSuspend(NULL);
}

/* =========================================================================
 * Software Timer Callback (Runs in FreeRTOS Timer Daemon "Tmr Svc")
 * ========================================================================= */
static void vGpioPulseTimerCb(TimerHandle_t xTimer) {
    uint32_t idx = g_timer_cb_cnt;
    if (idx < NUM_GPIO_PULSES) {
        /* Drive rising edge on output pin idx -> looped back to input pin (16 + idx) */
        gpio_write(1U << idx);
        g_timer_cb_cnt++;
    }
    if (g_timer_cb_cnt >= NUM_GPIO_PULSES) {
        xTimerStop(xTimer, 0);
        xEventGroupSetBits(xSystemEvents, EVT_TIMER_DONE);
    }
}

/* =========================================================================
 * Task 4: System Monitor & Diagnostics Reporter
 * ========================================================================= */
static void vSystemMonitorTask(void *pvParameters) {
    (void)pvParameters;

    /* Receive and log all verified telemetry reports */
    for (uint32_t i = 0; i < NUM_SENSOR_SAMPLES; ++i) {
        telemetry_report_t rep;
        if (xQueueReceive(xReportQueue, &rep, pdMS_TO_TICKS(500)) == pdTRUE) {
            LOG_LOCK();
            kprintf("[Tick %4lu][Monitor  ] Telemetry #%u: word=0x%08x, HW_CRC32=0x%08x [%s]\n",
                    (unsigned long)xTaskGetTickCount(),
                    rep.seq, rep.packed_word, rep.hw_crc32,
                    rep.crc_ok ? "VERIFIED" : "MISMATCH");
            LOG_UNLOCK();
        } else {
            g_failures++;
        }
    }

    /* Wait until all subsystems signal completion */
    EventBits_t bits = xEventGroupWaitBits(xSystemEvents, EVT_ALL_DONE,
                                           pdFALSE, pdTRUE, pdMS_TO_TICKS(500));
    if ((bits & EVT_ALL_DONE) != EVT_ALL_DONE) {
        g_failures++;
    }

    /* Print Kernel Diagnostics & Stack High-Water Marks */
    LOG_LOCK();
    kprintf("\n------------------------------------------------------------\n");
    kprintf("  FreeRTOS System Diagnostics (Kernel %s)\n", tskKERNEL_VERSION_NUMBER);
    kprintf("------------------------------------------------------------\n");
    kprintf("  Total OS Ticks       : %lu (1000 Hz CLINT tick)\n",
            (unsigned long)xTaskGetTickCount());
    kprintf("  EventGroup Bits      : 0x%02lx (expected 0x%02lx)\n",
            (unsigned long)bits, (unsigned long)EVT_ALL_DONE);
    kprintf("  PLIC ISRs Serviced   : I2C=%u, Mailbox=%u, GPIO=%u\n",
            g_i2c_isr_cnt, g_mbox_isr_cnt, g_gpio_isr_cnt);
    kprintf("  Heap Free / Min Ever : %lu / %lu bytes (total %lu)\n",
            (unsigned long)xPortGetFreeHeapSize(),
            (unsigned long)xPortGetMinimumEverFreeHeapSize(),
            (unsigned long)configTOTAL_HEAP_SIZE);
    kprintf("  Stack High-Water (words free):\n");
    kprintf("    I2C_Sensor  : %lu\n", (unsigned long)uxTaskGetStackHighWaterMark(xI2cTaskHandle));
    kprintf("    Mailbox_RPC : %lu\n", (unsigned long)uxTaskGetStackHighWaterMark(xMboxTaskHandle));
    kprintf("    GPIO_Event  : %lu\n", (unsigned long)uxTaskGetStackHighWaterMark(xGpioTaskHandle));
    kprintf("    Sys_Monitor : %lu\n", (unsigned long)uxTaskGetStackHighWaterMark(xMonitorTaskHandle));
    kprintf("============================================================\n");
    if (g_failures == 0) {
        kprintf("  SUMMARY: FREERTOS RV64 SYSTEM ALL CHECKS PASSED!\n");
    } else {
        kprintf("  SUMMARY: FREERTOS SYSTEM DETECTED %u FAILURE(S)!\n", g_failures);
    }
    kprintf("============================================================\n\n");
    LOG_UNLOCK();

    htif_exit((uint64_t)g_failures);
}

/* =========================================================================
 * FreeRTOS Entry Point
 * ========================================================================= */
int main(void) {
    uart_init();

    kprintf("\n============================================================\n");
    kprintf("  FreeRTOS %s on RISC-V 64-bit Spike Simulator\n", tskKERNEL_VERSION_NUMBER);
    kprintf("  CLINT Tick + PLIC IRQs + UART / I2C / Mailbox / GPIO\n");
    kprintf("============================================================\n\n");

    /* Initialize PLIC and register FreeRTOS-aware ISRs */
    freertos_plic_init();
    freertos_plic_register_isr(IRQ_I2C0,     1, isr_i2c_handler);
    freertos_plic_register_isr(IRQ_MBOX_CH2, 2, isr_mbox_ch2_handler);
    freertos_plic_register_isr(IRQ_GPIO0,    3, isr_gpio_handler);

    /* Create RTOS synchronization primitives */
    xUartMutex    = xSemaphoreCreateMutex();
    xI2cMutex     = xSemaphoreCreateMutex();
    xI2cDoneSem   = xSemaphoreCreateBinary();
    xSensorQueue  = xQueueCreate(8, sizeof(sensor_sample_t));
    xReportQueue  = xQueueCreate(8, sizeof(telemetry_report_t));
    xSystemEvents = xEventGroupCreate();

    configASSERT(xUartMutex && xI2cMutex && xI2cDoneSem &&
                 xSensorQueue && xReportQueue && xSystemEvents);

    /* Create Software Timer (drives GPIO loopback pulses every 10 ticks) */
    xPulseTimer = xTimerCreate("GpioPulse", pdMS_TO_TICKS(10), pdTRUE, NULL, vGpioPulseTimerCb);
    configASSERT(xPulseTimer != NULL);
    xTimerStart(xPulseTimer, 0);

    /* Create Application Tasks */
    BaseType_t ok = pdPASS;
    ok &= xTaskCreate(vI2cSensorTask,     "I2C_Sensor",  512, NULL, 3, &xI2cTaskHandle);
    ok &= xTaskCreate(vMailboxRpcTask,    "Mailbox_RPC", 512, NULL, 3, &xMboxTaskHandle);
    ok &= xTaskCreate(vGpioEventTask,     "GPIO_Event",  512, NULL, 4, &xGpioTaskHandle);
    ok &= xTaskCreate(vSystemMonitorTask, "Sys_Monitor", 768, NULL, 2, &xMonitorTaskHandle);
    configASSERT(ok == pdPASS);

    /* Start the FreeRTOS preemptive scheduler (never returns) */
    vTaskStartScheduler();

    kprintf("[FATAL] vTaskStartScheduler() returned unexpectedly!\n");
    htif_exit(95);
    return 0;
}

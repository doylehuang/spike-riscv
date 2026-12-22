# spike-riscv — RISC-V 64-bit Bare-Metal & FreeRTOS SoC Demo (Spike + Custom MMIO Peripherals)

本專案提供可在 **WSL + Spike + `riscv64-unknown-elf-gcc`** 環境下完整編譯與執行的兩套 RISC-V 64-bit 系統範例：
1. **Bare-Metal 雙核 SMP SoC 範例 (`build/soc_demo.elf`)**：涵蓋 UART / CLINT / PLIC / I2C / Mailbox (雙核 IPC + 協處理器 RPC) / GPIO。
2. **FreeRTOS RV64 即時作業系統 (`build/freertos_demo.elf`)**：採用官方 **FreeRTOS-Kernel (`portable/GCC/RISC-V`)** + `heap_4` + 1000 Hz CLINT Tick + PLIC 中斷喚醒機制，整合多任務排程、Queue、Mutex、Binary Semaphore、Task Notification、Software Timer 與 Event Group。

透過 Spike 的 `--extlib` / `--device` 機制，本專案也實作了 Host 端硬體 **MMIO 外設外掛 (`build/libperipherals.so`)**，讓 Bare-Metal 與 FreeRTOS 皆可驅動真實的 MMIO 暫存器與 PLIC 外部中斷。

---

## 系統記憶體映射 (Memory Map) 與中斷配置

| 外設 | 基底位址 (Base) | 大小 | PLIC IRQ | 來源 |
| :--- | :--- | :--- | :--- | :--- |
| **CLINT** (Timer + Soft IPI) | `0x0200_0000` | `0x0000_C000` | M-Timer (7) / M-Soft (3) | Spike 內建 |
| **PLIC** (中斷控制器) | `0x0C00_0000` | `0x0100_0000` | M-Ext (11) | Spike 內建 |
| **UART0** (NS16550A) | `0x1000_0000` | `0x0000_0100` | IRQ 1 | Spike 內建 |
| **I2C0** (Master + 虛擬 Slave) | `0x4000_0000` | `0x0000_1000` | IRQ 2 | Spike Plugin (`plugins/i2c_device.cc`) |
| **Mailbox** (3-Channel IPC/RPC) | `0x4000_1000` | `0x0000_1000` | IRQ 3, 4, 5 | Spike Plugin (`plugins/mailbox_device.cc`) |
| **GPIO0** (32-bit + Loopback) | `0x4000_2000` | `0x0000_1000` | IRQ 6 | Spike Plugin (`plugins/gpio_device.cc`) |
| **DRAM** (Firmware & Stacks) | `0x8000_0000` | `64 MiB` | — | Spike 內建 |

### 虛擬 I2C 匯流排上的裝置 (`i2c_ctrl`)
- **`0x48` TMP102 溫度感測器**：提供 12-bit 溫度暫存器 (`0x00` = `25.500 °C`)、Config (`0x01`) 與 Device ID (`0x0F` = `0x0102`)。
- **`0x50` AT24C02 256-byte EEPROM**：內建出廠字串 `"RISCV-EEPROM-v1"`，支援任意位址連續讀寫。
- **`0x68` IMU / RTC 感測器**：提供 `WHO_AM_I` (`0x75` = `0x68`)、模擬 RTC 秒數 (`0x00`) 與三軸加速度計暫存器 (`0x3B..0x40`)。

### 硬體 Mailbox 通道規劃 (`mailbox`)
- **Channel 0 (`0x4000_1000`, IRQ 3)**：Hart 0 → Hart 1 工作派發 FIFO (深度 8 × 64-bit)。
- **Channel 1 (`0x4000_1040`, IRQ 4)**：Hart 1 → Hart 0 運算結果回傳 FIFO。
- **Channel 2 (`0x4000_1080`, IRQ 5)**：Firmware ↔ 模擬硬體協處理器 RPC (`VERSION`, `ECHO`, `ADD16`, `CRC32`)。

---

## FreeRTOS 系統任務架構 (`freertos/`)

| 任務 / 元件 | 優先權 | RTOS 同步機制 | 功能說明 |
| :--- | :--- | :--- | :--- |
| **`GPIO_Event`** | 4 (高) | `xTaskNotifyFromISR(eSetBits)` | 由 PLIC IRQ 6 立即搶佔喚醒，驗證 GPIO Loopback 上升緣事件 |
| **`I2C_Sensor`** | 3 | `vTaskDelayUntil` + `xI2cMutex` + `xI2cDoneSem` (ISR) | 週期性讀取 TMP102 / IMU、讀寫 EEPROM，將取樣送入 `xSensorQueue` |
| **`Mailbox_RPC`** | 3 | `xSensorQueue` + `vTaskNotifyGiveFromISR` | 接收感測資料，透過 Mailbox Ch2 協處理器計算硬體 CRC32 並回傳 `xReportQueue` |
| **`Sys_Monitor`** | 2 | `xReportQueue` + `xUartMutex` + `xSystemEvents` | 彙整遙測報告、列印 Heap / Stack High-Water Mark 與 ISR 統計並結束模擬 |
| **`GpioPulse` Timer** | `Tmr Svc` | FreeRTOS Software Timer (`xTimerCreate`) | 每 10 ticks 週期性觸發 GPIO 輸出脈衝 |
| **`IDLE` Hook** | 0 | `vApplicationIdleHook()` (`wfi`) | 無任務執行時進入 `wfi`，讓 Spike 高效推進 CLINT tick |

---

## 目錄結構

```text
.
├── Makefile
├── linker.ld                        # Bare-Metal RV64 連結腳本
├── third_party/
│   └── FreeRTOS-Kernel/             # 官方 FreeRTOS-Kernel (git submodule)
├── plugins/                         # Host 端 Spike MMIO 外設模擬外掛 (C++)
│   ├── i2c_device.cc
│   ├── mailbox_device.cc
│   └── gpio_device.cc
├── firmware/                        # 共用外設驅動 + Bare-Metal 雙核示範程式
│   ├── arch/                        # start.S, csr.h, trap.c
│   ├── drivers/                     # htif, uart, clint, plic, i2c, mailbox, gpio
│   ├── lib/                         # spinlock, string, printf
│   └── main.c
└── freertos/                        # FreeRTOS RV64 整合與多任務系統
    ├── FreeRTOSConfig.h             # CLINT 1000 Hz tick, heap_4, hooks 設定
    ├── freertos_linker.ld           # 含 __freertos_irq_stack_top 的連結腳本
    ├── start_freertos.S             # 安裝 freertos_risc_v_trap_handler
    ├── port_platform.h / .c         # PLIC 外部中斷轉接至 FreeRTOS ISR + Kernel Hooks
    └── main_freertos.c              # 4 任務 + Software Timer + ISR 整合系統
```

---

## 快速建置與執行

```bash
# 若首次 clone 本 repo，請記得拉取 FreeRTOS-Kernel submodule：
git submodule update --init --recursive

# 1. 編譯全部 (Bare-Metal + FreeRTOS + Spike Plugins)
make

# 2. 執行 FreeRTOS RV64 系統
make run-freertos

# 3. 執行 Bare-Metal 雙核 (-p2) SoC 測試
make run

# 其他指令
make run-single      # Bare-Metal 單核 (-p1) 模式
make dump-freertos   # 產生 FreeRTOS 反組譯檔 build/freertos_demo.dump
make debug-freertos  # 進入 Spike 互動除錯器除錯 FreeRTOS
make clean           # 清除建置產物
```

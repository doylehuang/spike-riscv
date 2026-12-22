# spike-riscv — RISC-V 64-bit Bare-Metal SoC Demo (Spike + Custom MMIO Peripherals)

本專案提供一個可在 **WSL + Spike + `riscv64-unknown-elf-gcc`** 環境下完整編譯與執行的 **RISC-V 64-bit Bare-Metal SoC 範例程式**。

除了 Spike 內建的 **NS16550A UART / CLINT / PLIC / HTIF** 外，本專案也透過 Spike 的 `--extlib` / `--device` 機制實作了真正的硬體 **MMIO 外設外掛 (`libperipherals.so`)**，包含 **I2C Master 控制器（掛載 3 顆虛擬 I2C Slave）**、**3 通道硬體 Mailbox（支援雙核 Hart0↔Hart1 IPC 與硬體協處理器 RPC）** 以及 **32-bit GPIO 控制器**，且所有外設皆完整串接至 **PLIC 外部中斷**。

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

## 目錄結構

```text
.
├── Makefile
├── linker.ld                    # RV64 裸機連結腳本 (含 .tohost 與多核 Stack)
├── plugins/                     # Host 端 Spike MMIO 外設模擬外掛 (C++)
│   ├── i2c_device.cc            # I2C Master + TMP102 / EEPROM / IMU 虛擬裝置
│   ├── mailbox_device.cc        # 3 通道硬體 Mailbox + 協處理器 RPC 服務
│   └── gpio_device.cc           # 32-bit GPIO + Loopback + 上升緣中斷
└── firmware/                    # Target 端 RV64 裸機韌體 (C + Assembly)
    ├── arch/
    │   ├── start.S              # 多核開機、BSS 清除、每核獨立 Stack、Trap Vector
    │   ├── csr.h                # M-mode CSR 操作與位元定義
    │   └── trap.h / trap.c      # CLINT Timer/IPI 與 PLIC 外部中斷分派器
    ├── drivers/
    │   ├── platform.h           # 記憶體映射與 MMIO 存取函式
    │   ├── htif.h / htif.c      # Spike HTIF 結束機制 (tohost/fromhost)
    │   ├── uart.h / uart.c      # NS16550A UART 驅動
    │   ├── clint.h / clint.c    # CLINT 計時器與核間軟體中斷 (IPI)
    │   ├── plic.h / plic.c      # 多核 PLIC 外部中斷控制器驅動
    │   ├── i2c.h / i2c.c        # I2C Master 驅動 (Scan / Read / Write / TMP102)
    │   ├── mailbox.h / mailbox.c# Mailbox IPC 與協處理器 RPC 驅動
    │   └── gpio.h / gpio.c      # GPIO 方向、讀寫、Loopback 與中斷驅動
    ├── lib/
    │   ├── spinlock.h           # RISC-V `amoswap.w` 原子自旋鎖
    │   ├── string.h / string.c  # Freestanding 記憶體與字串函式
    │   └── printf.h / printf.c  # 執行緒安全的 UART `kprintf`
    └── main.c                   # 完整 6 大項外設與雙核 SMP 整合測試程式
```

---

## 快速建置與執行

```bash
# 1. 編譯 Spike 外設外掛 (.so) 與 RISC-V 64-bit 裸機韌體 (.elf / .bin)
make

# 2. 啟動雙核 (-p2) Spike 模擬並執行所有外設測試 (UART/CLINT/I2C/Mailbox/GPIO)
make run

# 其他常用指令
make run-single   # 單核 (-p1) 模式執行
make dts          # 檢視包含自訂外設的完整 Device Tree Source
make dump         # 產生反組譯檔 build/soc_demo.dump
make debug        # 進入 Spike 互動式除錯模式 (-d)
make clean        # 清除建置產物
```

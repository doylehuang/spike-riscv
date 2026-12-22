// Spike MMIO Plugin: I2C Master Controller with Virtual I2C Slaves
// Base Address: 0x40000000 (Size: 0x1000), PLIC IRQ: 2
//
// Attached virtual I2C slave devices:
//   0x48 - TMP102 Digital Temperature Sensor
//   0x50 - AT24C02 256-byte EEPROM
//   0x68 - IMU / RTC Sensor (WHO_AM_I = 0x68)

#include <riscv/abstract_device.h>
#include <riscv/abstract_interrupt_controller.h>
#include <riscv/devices.h>
#include <riscv/dts.h>
#include <riscv/sim.h>
#include <fdt/libfdt.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <deque>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr reg_t    I2C_DEFAULT_BASE = 0x40000000;
constexpr reg_t    I2C_SIZE         = 0x1000;
constexpr uint32_t I2C_DEFAULT_IRQ  = 2;
constexpr size_t   I2C_FIFO_DEPTH   = 64;

// Register offsets
constexpr reg_t REG_CTRL       = 0x00;
constexpr reg_t REG_STATUS     = 0x04;
constexpr reg_t REG_CLKDIV     = 0x08;
constexpr reg_t REG_SLAVE_ADDR = 0x0C;
constexpr reg_t REG_REG_ADDR   = 0x10;
constexpr reg_t REG_XFER_LEN   = 0x14;
constexpr reg_t REG_TX_DATA    = 0x18;
constexpr reg_t REG_RX_DATA    = 0x1C;
constexpr reg_t REG_CMD        = 0x20;
constexpr reg_t REG_ISR        = 0x24;

// CTRL bits
constexpr uint32_t CTRL_EN       = (1u << 0);
constexpr uint32_t CTRL_IRQ_EN   = (1u << 1);
constexpr uint32_t CTRL_SOFT_RST = (1u << 2);

// STATUS bits
constexpr uint32_t STAT_BUSY     = (1u << 0);
constexpr uint32_t STAT_DONE     = (1u << 1);
constexpr uint32_t STAT_NACK     = (1u << 2);
constexpr uint32_t STAT_TX_EMPTY = (1u << 3);
constexpr uint32_t STAT_TX_FULL  = (1u << 4);
constexpr uint32_t STAT_RX_EMPTY = (1u << 5);
constexpr uint32_t STAT_RX_FULL  = (1u << 6);

// CMD values
constexpr uint32_t CMD_PROBE    = 0x1;
constexpr uint32_t CMD_WRITE    = 0x2;
constexpr uint32_t CMD_READ     = 0x3;
constexpr uint32_t CMD_RAW_READ = 0x4;

// ISR bits
constexpr uint32_t ISR_XFER_DONE = (1u << 0);
constexpr uint32_t ISR_NACK_ERR  = (1u << 1);

// Virtual I2C Slave Addresses
constexpr uint8_t SLAVE_TMP102 = 0x48;
constexpr uint8_t SLAVE_EEPROM = 0x50;
constexpr uint8_t SLAVE_IMU    = 0x68;

}  // namespace

class i2c_ctrl_t : public abstract_device_t {
 public:
  i2c_ctrl_t(abstract_interrupt_controller_t* intctrl, uint32_t irq_id)
      : intctrl_(intctrl), irq_id_(irq_id) {
    reset_controller();
    init_slaves();
  }

  reg_t size() override { return I2C_SIZE; }

  bool load(reg_t addr, size_t len, uint8_t* bytes) override {
    if (addr + len > I2C_SIZE || len > 4) return false;
    uint32_t val = 0;
    const reg_t reg = addr & ~reg_t(3);

    switch (reg) {
      case REG_CTRL:
        val = ctrl_;
        break;
      case REG_STATUS:
        val = compute_status();
        break;
      case REG_CLKDIV:
        val = clkdiv_;
        break;
      case REG_SLAVE_ADDR:
        val = slave_addr_;
        break;
      case REG_REG_ADDR:
        val = reg_addr_;
        break;
      case REG_XFER_LEN:
        val = xfer_len_;
        break;
      case REG_RX_DATA:
        if (!rx_fifo_.empty()) {
          val = rx_fifo_.front();
          rx_fifo_.pop_front();
        }
        break;
      case REG_ISR:
        val = isr_;
        break;
      default:
        val = 0;
        break;
    }

    read_little_endian_reg(val, addr, len, bytes);
    return true;
  }

  bool store(reg_t addr, size_t len, const uint8_t* bytes) override {
    if (addr + len > I2C_SIZE || len > 4) return false;
    uint32_t val = 0;
    write_little_endian_reg(&val, addr, len, bytes);
    const reg_t reg = addr & ~reg_t(3);

    switch (reg) {
      case REG_CTRL:
        if (val & CTRL_SOFT_RST) {
          reset_controller();
        } else {
          ctrl_ = val & (CTRL_EN | CTRL_IRQ_EN);
          update_irq();
        }
        break;
      case REG_CLKDIV:
        clkdiv_ = val;
        break;
      case REG_SLAVE_ADDR:
        slave_addr_ = val & 0x7Fu;
        break;
      case REG_REG_ADDR:
        reg_addr_ = val & 0xFFu;
        break;
      case REG_XFER_LEN:
        xfer_len_ = val & 0xFFu;
        break;
      case REG_TX_DATA:
        if (tx_fifo_.size() < I2C_FIFO_DEPTH) {
          tx_fifo_.push_back(static_cast<uint8_t>(val & 0xFFu));
        }
        break;
      case REG_CMD:
        execute_cmd(val);
        break;
      case REG_ISR:
        // Write-1-to-clear
        isr_ &= ~val;
        update_irq();
        break;
      default:
        break;
    }
    return true;
  }

 private:
  void reset_controller() {
    ctrl_       = 0;
    clkdiv_     = 100;  // Default 100kHz divider
    slave_addr_ = 0;
    reg_addr_   = 0;
    xfer_len_   = 0;
    done_       = false;
    nack_       = false;
    isr_        = 0;
    tx_fifo_.clear();
    rx_fifo_.clear();
    update_irq();
  }

  void init_slaves() {
    // 1. AT24C02 256-byte EEPROM
    eeprom_.fill(0xFF);
    const char* magic = "RISCV-EEPROM-v1";
    std::memcpy(eeprom_.data(), magic, std::strlen(magic) + 1);

    // 2. TMP102 Temperature Sensor: 25.50 C => 25.5 / 0.0625 = 408 = 0x198 -> << 4 = 0x1980
    tmp102_temp_raw_ = 0x1980;
    tmp102_cfg_      = 0x60A0;
    tmp102_tlow_     = 0x4B00;  // 75.0 C
    tmp102_thigh_    = 0x5000;  // 80.0 C

    // 3. IMU / RTC sensor
    imu_scratch_ = 0xA5;
    rtc_sec_     = 0;
  }

  uint32_t compute_status() const {
    uint32_t s = 0;
    if (done_) s |= STAT_DONE;
    if (nack_) s |= STAT_NACK;
    if (tx_fifo_.empty()) s |= STAT_TX_EMPTY;
    if (tx_fifo_.size() >= I2C_FIFO_DEPTH) s |= STAT_TX_FULL;
    if (rx_fifo_.empty()) s |= STAT_RX_EMPTY;
    if (rx_fifo_.size() >= I2C_FIFO_DEPTH) s |= STAT_RX_FULL;
    s |= (static_cast<uint32_t>(rx_fifo_.size()) & 0xFFu) << 8;
    s |= (static_cast<uint32_t>(tx_fifo_.size()) & 0xFFu) << 16;
    return s;
  }

  void update_irq() {
    if (!intctrl_) return;
    const bool active = ((ctrl_ & CTRL_IRQ_EN) != 0) && (isr_ != 0);
    intctrl_->set_interrupt_level(irq_id_, active ? 1 : 0);
  }

  bool slave_exists(uint8_t addr) const {
    return addr == SLAVE_TMP102 || addr == SLAVE_EEPROM || addr == SLAVE_IMU;
  }

  bool slave_write(uint8_t addr, uint8_t reg, const std::vector<uint8_t>& data) {
    if (addr == SLAVE_EEPROM) {
      for (size_t i = 0; i < data.size(); ++i) {
        eeprom_[(reg + i) & 0xFFu] = data[i];
      }
      return true;
    }
    if (addr == SLAVE_TMP102) {
      uint16_t v = 0;
      if (data.size() >= 2) {
        v = static_cast<uint16_t>((data[0] << 8) | data[1]);
      } else if (data.size() == 1) {
        v = static_cast<uint16_t>(data[0] << 8);
      }
      if (reg == 0x01) tmp102_cfg_ = v;
      else if (reg == 0x02) tmp102_tlow_ = v;
      else if (reg == 0x03) tmp102_thigh_ = v;
      return true;
    }
    if (addr == SLAVE_IMU) {
      if (reg == 0x10 && !data.empty()) {
        imu_scratch_ = data[0];
      }
      return true;
    }
    return false;
  }

  bool slave_read(uint8_t addr, uint8_t reg, size_t len, std::vector<uint8_t>& out) {
    out.clear();
    if (addr == SLAVE_EEPROM) {
      for (size_t i = 0; i < len; ++i) {
        out.push_back(eeprom_[(reg + i) & 0xFFu]);
      }
      return true;
    }
    if (addr == SLAVE_TMP102) {
      uint16_t v = 0;
      switch (reg) {
        case 0x00: v = tmp102_temp_raw_; break;
        case 0x01: v = tmp102_cfg_; break;
        case 0x02: v = tmp102_tlow_; break;
        case 0x03: v = tmp102_thigh_; break;
        case 0x0F: v = 0x0102; break;  // Device ID
        default:   v = 0x0000; break;
      }
      for (size_t i = 0; i < len; ++i) {
        out.push_back((i % 2 == 0) ? static_cast<uint8_t>(v >> 8)
                                   : static_cast<uint8_t>(v & 0xFFu));
      }
      return true;
    }
    if (addr == SLAVE_IMU) {
      for (size_t i = 0; i < len; ++i) {
        uint8_t r = static_cast<uint8_t>(reg + i);
        switch (r) {
          case 0x75: out.push_back(0x68); break;        // WHO_AM_I
          case 0x10: out.push_back(imu_scratch_); break;
          case 0x00: out.push_back(rtc_sec_++); break;  // RTC seconds
          case 0x3B: out.push_back(0x01); break;        // ACCEL_X_H
          case 0x3C: out.push_back(0x00); break;        // ACCEL_X_L
          case 0x3D: out.push_back(0xFF); break;        // ACCEL_Y_H
          case 0x3E: out.push_back(0x80); break;        // ACCEL_Y_L
          case 0x3F: out.push_back(0x40); break;        // ACCEL_Z_H (1g)
          case 0x40: out.push_back(0x00); break;        // ACCEL_Z_L
          default:   out.push_back(0x00); break;
        }
      }
      return true;
    }
    return false;
  }

  void execute_cmd(uint32_t cmd) {
    if ((ctrl_ & CTRL_EN) == 0) return;

    done_ = false;
    nack_ = false;
    const uint8_t saddr = static_cast<uint8_t>(slave_addr_ & 0x7Fu);

    if (!slave_exists(saddr)) {
      nack_ = true;
      done_ = true;
      tx_fifo_.clear();
      isr_ |= (ISR_XFER_DONE | ISR_NACK_ERR);
      update_irq();
      return;
    }

    if (cmd == CMD_PROBE) {
      done_ = true;
      isr_ |= ISR_XFER_DONE;
    } else if (cmd == CMD_WRITE) {
      std::vector<uint8_t> payload;
      const size_t n = std::min<size_t>(xfer_len_, tx_fifo_.size());
      payload.reserve(n);
      for (size_t i = 0; i < n; ++i) {
        payload.push_back(tx_fifo_.front());
        tx_fifo_.pop_front();
      }
      bool ok = slave_write(saddr, static_cast<uint8_t>(reg_addr_), payload);
      nack_ = !ok;
      done_ = true;
      isr_ |= ISR_XFER_DONE | (ok ? 0u : ISR_NACK_ERR);
    } else if (cmd == CMD_READ || cmd == CMD_RAW_READ) {
      std::vector<uint8_t> out;
      const uint8_t start_reg = (cmd == CMD_READ) ? static_cast<uint8_t>(reg_addr_) : 0;
      const size_t n = std::min<size_t>(xfer_len_, I2C_FIFO_DEPTH);
      bool ok = slave_read(saddr, start_reg, n, out);
      if (ok) {
        rx_fifo_.clear();
        for (uint8_t b : out) {
          rx_fifo_.push_back(b);
        }
      }
      nack_ = !ok;
      done_ = true;
      isr_ |= ISR_XFER_DONE | (ok ? 0u : ISR_NACK_ERR);
    }

    update_irq();
  }

  abstract_interrupt_controller_t* intctrl_;
  uint32_t irq_id_;

  uint32_t ctrl_;
  uint32_t clkdiv_;
  uint32_t slave_addr_;
  uint32_t reg_addr_;
  uint32_t xfer_len_;
  bool done_;
  bool nack_;
  uint32_t isr_;

  std::deque<uint8_t> tx_fifo_;
  std::deque<uint8_t> rx_fifo_;

  // Virtual slave states
  std::array<uint8_t, 256> eeprom_;
  uint16_t tmp102_temp_raw_;
  uint16_t tmp102_cfg_;
  uint16_t tmp102_tlow_;
  uint16_t tmp102_thigh_;
  uint8_t imu_scratch_;
  uint8_t rtc_sec_;
};

static std::string i2c_ctrl_generate_dts(const sim_t* sim,
                                         const std::vector<std::string>& sargs) {
  (void)sim;
  (void)sargs;
  std::stringstream s;
  s << std::hex
    << "    i2c_ctrl@" << I2C_DEFAULT_BASE << " {\n"
    << "      compatible = \"demo,i2c-ctrl\";\n"
    << "      reg = <0x0 0x" << I2C_DEFAULT_BASE << " 0x0 0x" << I2C_SIZE << ">;\n"
    << "      interrupt-parent = <&PLIC>;\n"
    << "      interrupts = <0x" << I2C_DEFAULT_IRQ << ">;\n"
    << "    };\n";
  return s.str();
}

static i2c_ctrl_t* i2c_ctrl_parse_from_fdt(const void* fdt, const sim_t* sim,
                                           reg_t* base,
                                           const std::vector<std::string>& sargs) {
  (void)sargs;
  *base = I2C_DEFAULT_BASE;
  if (fdt) {
    int node = fdt_node_offset_by_compatible(fdt, -1, "demo,i2c-ctrl");
    if (node >= 0) {
      unsigned long sz = 0;
      fdt_get_node_addr_size(fdt, node, base, &sz, "reg");
    }
  }
  return new i2c_ctrl_t(sim->get_intctrl(), I2C_DEFAULT_IRQ);
}

REGISTER_DEVICE(i2c_ctrl, i2c_ctrl_parse_from_fdt, i2c_ctrl_generate_dts)

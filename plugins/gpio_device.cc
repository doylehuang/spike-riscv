// Spike MMIO Plugin: 32-bit GPIO Controller with Loopback & Edge IRQ
// Base Address: 0x40002000 (Size: 0x1000), PLIC IRQ: 6

#include <riscv/abstract_device.h>
#include <riscv/abstract_interrupt_controller.h>
#include <riscv/devices.h>
#include <riscv/dts.h>
#include <riscv/sim.h>
#include <fdt/libfdt.h>

#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr reg_t    GPIO_DEFAULT_BASE = 0x40002000;
constexpr reg_t    GPIO_SIZE         = 0x1000;
constexpr uint32_t GPIO_DEFAULT_IRQ  = 6;

constexpr reg_t REG_DIR      = 0x00;
constexpr reg_t REG_DATA_OUT = 0x04;
constexpr reg_t REG_DATA_IN  = 0x08;
constexpr reg_t REG_EXT_IN   = 0x0C;
constexpr reg_t REG_CTRL     = 0x10;
constexpr reg_t REG_IRQ_EN   = 0x14;
constexpr reg_t REG_IRQ_STAT = 0x18;

constexpr uint32_t CTRL_LOOPBACK_EN = (1u << 0);

}  // namespace

class gpio_ctrl_t : public abstract_device_t {
 public:
  gpio_ctrl_t(abstract_interrupt_controller_t* intctrl, uint32_t irq_id)
      : intctrl_(intctrl), irq_id_(irq_id) {}

  reg_t size() override { return GPIO_SIZE; }

  bool load(reg_t addr, size_t len, uint8_t* bytes) override {
    if (addr + len > GPIO_SIZE || len > 4) return false;
    uint32_t val = 0;
    const reg_t reg = addr & ~reg_t(3);

    switch (reg) {
      case REG_DIR:      val = dir_; break;
      case REG_DATA_OUT: val = data_out_; break;
      case REG_DATA_IN:  val = current_in(); break;
      case REG_EXT_IN:   val = ext_in_; break;
      case REG_CTRL:     val = ctrl_; break;
      case REG_IRQ_EN:   val = irq_en_; break;
      case REG_IRQ_STAT: val = irq_stat_; break;
      default:           val = 0; break;
    }

    read_little_endian_reg(val, addr, len, bytes);
    return true;
  }

  bool store(reg_t addr, size_t len, const uint8_t* bytes) override {
    if (addr + len > GPIO_SIZE || len > 4) return false;
    uint32_t val = 0;
    write_little_endian_reg(&val, addr, len, bytes);
    const reg_t reg = addr & ~reg_t(3);

    const uint32_t prev_in = current_in();

    switch (reg) {
      case REG_DIR:      dir_ = val; break;
      case REG_DATA_OUT: data_out_ = val; break;
      case REG_EXT_IN:   ext_in_ = val; break;
      case REG_CTRL:     ctrl_ = val & CTRL_LOOPBACK_EN; break;
      case REG_IRQ_EN:   irq_en_ = val; break;
      case REG_IRQ_STAT: irq_stat_ &= ~val; break;
      default:           break;
    }

    const uint32_t new_in = current_in();
    // Detect rising edges on input pins (where dir bit == 0)
    const uint32_t rising = (~prev_in) & new_in & (~dir_);
    irq_stat_ |= rising;
    update_irq();
    return true;
  }

 private:
  uint32_t current_in() const {
    uint32_t ext = ext_in_;
    if (ctrl_ & CTRL_LOOPBACK_EN) {
      // Loop back lower 16 output pins into upper 16 input pins
      ext = (ext & 0x0000FFFFu) | ((data_out_ & 0x0000FFFFu) << 16);
    }
    return (data_out_ & dir_) | (ext & ~dir_);
  }

  void update_irq() {
    if (!intctrl_) return;
    const bool active = ((irq_en_ & irq_stat_) != 0);
    intctrl_->set_interrupt_level(irq_id_, active ? 1 : 0);
  }

  abstract_interrupt_controller_t* intctrl_;
  uint32_t irq_id_;

  uint32_t dir_      = 0;
  uint32_t data_out_ = 0;
  uint32_t ext_in_   = 0;
  uint32_t ctrl_     = 0;
  uint32_t irq_en_   = 0;
  uint32_t irq_stat_ = 0;
};

static std::string gpio_ctrl_generate_dts(const sim_t* sim,
                                          const std::vector<std::string>& sargs) {
  (void)sim;
  (void)sargs;
  std::stringstream s;
  s << std::hex
    << "    gpio_ctrl@" << GPIO_DEFAULT_BASE << " {\n"
    << "      compatible = \"demo,gpio-ctrl\";\n"
    << "      reg = <0x0 0x" << GPIO_DEFAULT_BASE << " 0x0 0x" << GPIO_SIZE << ">;\n"
    << "      interrupt-parent = <&PLIC>;\n"
    << "      interrupts = <0x" << GPIO_DEFAULT_IRQ << ">;\n"
    << "    };\n";
  return s.str();
}

static gpio_ctrl_t* gpio_ctrl_parse_from_fdt(const void* fdt, const sim_t* sim,
                                             reg_t* base,
                                             const std::vector<std::string>& sargs) {
  (void)sargs;
  *base = GPIO_DEFAULT_BASE;
  if (fdt) {
    int node = fdt_node_offset_by_compatible(fdt, -1, "demo,gpio-ctrl");
    if (node >= 0) {
      unsigned long sz = 0;
      fdt_get_node_addr_size(fdt, node, base, &sz, "reg");
    }
  }
  return new gpio_ctrl_t(sim->get_intctrl(), GPIO_DEFAULT_IRQ);
}

REGISTER_DEVICE(gpio_ctrl, gpio_ctrl_parse_from_fdt, gpio_ctrl_generate_dts)

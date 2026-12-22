// Spike MMIO Plugin: Multi-Channel Hardware Mailbox (IPC + Coprocessor RPC)
// Base Address: 0x40001000 (Size: 0x1000), PLIC IRQs: 3, 4, 5
//
// Channels (stride 0x40):
//   Ch 0 (0x40001000, IRQ 3): Hart 0 -> Hart 1 IPC FIFO (depth 8 x 64-bit)
//   Ch 1 (0x40001040, IRQ 4): Hart 1 -> Hart 0 IPC FIFO (depth 8 x 64-bit)
//   Ch 2 (0x40001080, IRQ 5): Firmware <-> Hardware Coprocessor RPC Service
//       Sending a 64-bit request (LO=cmd|tag, HI=payload) triggers immediate
//       coprocessor execution and pushes the 64-bit response into Ch 2 RX FIFO.

#include <riscv/abstract_device.h>
#include <riscv/abstract_interrupt_controller.h>
#include <riscv/devices.h>
#include <riscv/dts.h>
#include <riscv/sim.h>
#include <fdt/libfdt.h>

#include <array>
#include <cstdint>
#include <deque>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr reg_t    MBOX_DEFAULT_BASE = 0x40001000;
constexpr reg_t    MBOX_SIZE         = 0x1000;
constexpr uint32_t MBOX_IRQ_BASE     = 3;  // IRQs 3, 4, 5
constexpr size_t   MBOX_NUM_CHANNELS = 3;
constexpr reg_t    MBOX_CH_STRIDE    = 0x40;
constexpr size_t   MBOX_FIFO_DEPTH   = 8;

// Per-channel register offsets
constexpr reg_t OFF_TX_LO    = 0x00;
constexpr reg_t OFF_TX_HI    = 0x04;
constexpr reg_t OFF_DOORBELL = 0x08;
constexpr reg_t OFF_RX_LO    = 0x0C;
constexpr reg_t OFF_RX_HI    = 0x10;
constexpr reg_t OFF_RX_POP   = 0x14;
constexpr reg_t OFF_STATUS   = 0x18;
constexpr reg_t OFF_INT_EN   = 0x1C;
constexpr reg_t OFF_INT_STAT = 0x20;

// STATUS bits
constexpr uint32_t MBOX_STAT_RX_NOT_EMPTY = (1u << 0);
constexpr uint32_t MBOX_STAT_TX_FULL      = (1u << 1);

// INT bits
constexpr uint32_t MBOX_IRQ_RX = (1u << 0);

// Channel 2 Coprocessor RPC command IDs (in LO[15:0], tag in LO[31:16])
constexpr uint16_t RPC_CMD_ECHO    = 0x0001;
constexpr uint16_t RPC_CMD_ADD16   = 0x0002;  // HI = (a << 16) | b -> returns a + b
constexpr uint16_t RPC_CMD_CRC32   = 0x0003;  // HI = 32-bit word -> IEEE CRC32
constexpr uint16_t RPC_CMD_VERSION = 0x0004;  // returns 0x52563634 ("RV64")

uint32_t ieee_crc32_word(uint32_t data) {
  uint32_t crc = 0xFFFFFFFFu;
  for (int byte_idx = 0; byte_idx < 4; ++byte_idx) {
    uint8_t b = static_cast<uint8_t>((data >> (byte_idx * 8)) & 0xFFu);
    crc ^= b;
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
    }
  }
  return crc ^ 0xFFFFFFFFu;
}

struct mbox_msg_t {
  uint32_t lo;
  uint32_t hi;
};

struct mbox_channel_t {
  uint32_t tx_lo = 0;
  uint32_t tx_hi = 0;
  uint32_t int_en = 0;
  uint32_t int_stat = 0;
  std::deque<mbox_msg_t> fifo;
};

}  // namespace

class mailbox_t : public abstract_device_t {
 public:
  mailbox_t(abstract_interrupt_controller_t* intctrl, uint32_t irq_base)
      : intctrl_(intctrl), irq_base_(irq_base) {}

  reg_t size() override { return MBOX_SIZE; }

  bool load(reg_t addr, size_t len, uint8_t* bytes) override {
    if (addr + len > MBOX_SIZE || len > 4) return false;
    const size_t ch_idx = static_cast<size_t>(addr / MBOX_CH_STRIDE);
    const reg_t  off    = (addr % MBOX_CH_STRIDE) & ~reg_t(3);
    uint32_t val = 0;

    if (ch_idx < MBOX_NUM_CHANNELS) {
      const auto& ch = channels_[ch_idx];
      switch (off) {
        case OFF_TX_LO:
          val = ch.tx_lo;
          break;
        case OFF_TX_HI:
          val = ch.tx_hi;
          break;
        case OFF_RX_LO:
          val = ch.fifo.empty() ? 0 : ch.fifo.front().lo;
          break;
        case OFF_RX_HI:
          val = ch.fifo.empty() ? 0 : ch.fifo.front().hi;
          break;
        case OFF_STATUS:
          if (!ch.fifo.empty()) val |= MBOX_STAT_RX_NOT_EMPTY;
          if (ch.fifo.size() >= MBOX_FIFO_DEPTH) val |= MBOX_STAT_TX_FULL;
          val |= (static_cast<uint32_t>(ch.fifo.size()) & 0xFu) << 4;
          break;
        case OFF_INT_EN:
          val = ch.int_en;
          break;
        case OFF_INT_STAT:
          val = ch.int_stat;
          break;
        default:
          val = 0;
          break;
      }
    }

    read_little_endian_reg(val, addr, len, bytes);
    return true;
  }

  bool store(reg_t addr, size_t len, const uint8_t* bytes) override {
    if (addr + len > MBOX_SIZE || len > 4) return false;
    uint32_t val = 0;
    write_little_endian_reg(&val, addr, len, bytes);

    const size_t ch_idx = static_cast<size_t>(addr / MBOX_CH_STRIDE);
    const reg_t  off    = (addr % MBOX_CH_STRIDE) & ~reg_t(3);
    if (ch_idx >= MBOX_NUM_CHANNELS) return true;

    auto& ch = channels_[ch_idx];
    switch (off) {
      case OFF_TX_LO:
        ch.tx_lo = val;
        break;
      case OFF_TX_HI:
        ch.tx_hi = val;
        break;
      case OFF_DOORBELL:
        if (val != 0) {
          handle_doorbell(ch_idx);
        }
        break;
      case OFF_RX_POP:
        if ((val & 1u) && !ch.fifo.empty()) {
          ch.fifo.pop_front();
        }
        break;
      case OFF_INT_EN:
        ch.int_en = val & MBOX_IRQ_RX;
        update_irq(ch_idx);
        break;
      case OFF_INT_STAT:
        ch.int_stat &= ~val;
        update_irq(ch_idx);
        break;
      default:
        break;
    }
    return true;
  }

 private:
  void handle_doorbell(size_t ch_idx) {
    auto& ch = channels_[ch_idx];
    if (ch.fifo.size() >= MBOX_FIFO_DEPTH) return;

    if (ch_idx == 2) {
      // Hardware Coprocessor RPC channel: execute command and enqueue response
      const uint16_t cmd = static_cast<uint16_t>(ch.tx_lo & 0xFFFFu);
      const uint16_t tag = static_cast<uint16_t>((ch.tx_lo >> 16) & 0xFFFFu);
      uint32_t resp_hi = 0;
      uint16_t status  = 0;  // 0 = OK, 0xFFFF = UNKNOWN_CMD

      switch (cmd) {
        case RPC_CMD_ECHO:
          resp_hi = ch.tx_hi;
          break;
        case RPC_CMD_ADD16: {
          uint32_t a = (ch.tx_hi >> 16) & 0xFFFFu;
          uint32_t b = ch.tx_hi & 0xFFFFu;
          resp_hi = a + b;
          break;
        }
        case RPC_CMD_CRC32:
          resp_hi = ieee_crc32_word(ch.tx_hi);
          break;
        case RPC_CMD_VERSION:
          resp_hi = 0x52563634u;  // "RV64"
          break;
        default:
          status  = 0xFFFFu;
          resp_hi = 0;
          break;
      }

      uint32_t resp_lo = (static_cast<uint32_t>(tag) << 16) | status;
      ch.fifo.push_back({resp_lo, resp_hi});
    } else {
      // Standard inter-hart FIFO push
      ch.fifo.push_back({ch.tx_lo, ch.tx_hi});
    }

    ch.int_stat |= MBOX_IRQ_RX;
    update_irq(ch_idx);
  }

  void update_irq(size_t ch_idx) {
    if (!intctrl_) return;
    const auto& ch = channels_[ch_idx];
    const bool active = ((ch.int_en & ch.int_stat) != 0);
    intctrl_->set_interrupt_level(irq_base_ + static_cast<uint32_t>(ch_idx),
                                  active ? 1 : 0);
  }

  abstract_interrupt_controller_t* intctrl_;
  uint32_t irq_base_;
  std::array<mbox_channel_t, MBOX_NUM_CHANNELS> channels_;
};

static std::string mailbox_generate_dts(const sim_t* sim,
                                        const std::vector<std::string>& sargs) {
  (void)sim;
  (void)sargs;
  std::stringstream s;
  s << std::hex
    << "    mailbox@" << MBOX_DEFAULT_BASE << " {\n"
    << "      compatible = \"demo,mailbox\";\n"
    << "      reg = <0x0 0x" << MBOX_DEFAULT_BASE << " 0x0 0x" << MBOX_SIZE << ">;\n"
    << "      interrupt-parent = <&PLIC>;\n"
    << "      interrupts = <0x" << MBOX_IRQ_BASE << " 0x" << (MBOX_IRQ_BASE + 1)
    << " 0x" << (MBOX_IRQ_BASE + 2) << ">;\n"
    << "    };\n";
  return s.str();
}

static mailbox_t* mailbox_parse_from_fdt(const void* fdt, const sim_t* sim,
                                         reg_t* base,
                                         const std::vector<std::string>& sargs) {
  (void)sargs;
  *base = MBOX_DEFAULT_BASE;
  if (fdt) {
    int node = fdt_node_offset_by_compatible(fdt, -1, "demo,mailbox");
    if (node >= 0) {
      unsigned long sz = 0;
      fdt_get_node_addr_size(fdt, node, base, &sz, "reg");
    }
  }
  return new mailbox_t(sim->get_intctrl(), MBOX_IRQ_BASE);
}

REGISTER_DEVICE(mailbox, mailbox_parse_from_fdt, mailbox_generate_dts)

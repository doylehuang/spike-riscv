#include "drivers/mailbox.h"
#include "drivers/platform.h"

#define MBOX_CH_STRIDE   0x40UL

#define OFF_TX_LO        0x00UL
#define OFF_TX_HI        0x04UL
#define OFF_DOORBELL     0x08UL
#define OFF_RX_LO        0x0CUL
#define OFF_RX_HI        0x10UL
#define OFF_RX_POP       0x14UL
#define OFF_STATUS       0x18UL
#define OFF_INT_EN       0x1CUL
#define OFF_INT_STAT     0x20UL

#define STAT_RX_NOT_EMPTY (1U << 0)
#define STAT_TX_FULL      (1U << 1)
#define IRQ_RX_BIT        (1U << 0)

static inline uintptr_t mbox_ch_base(uint32_t ch) {
    return MBOX_BASE + (uintptr_t)ch * MBOX_CH_STRIDE;
}

void mbox_enable_irq(uint32_t ch, int enable) {
    mmio_write32(mbox_ch_base(ch) + OFF_INT_EN, enable ? IRQ_RX_BIT : 0U);
}

uint32_t mbox_read_irq_stat(uint32_t ch) {
    return mmio_read32(mbox_ch_base(ch) + OFF_INT_STAT);
}

void mbox_clear_irq_stat(uint32_t ch, uint32_t mask) {
    mmio_write32(mbox_ch_base(ch) + OFF_INT_STAT, mask);
}

int mbox_is_empty(uint32_t ch) {
    return (mmio_read32(mbox_ch_base(ch) + OFF_STATUS) & STAT_RX_NOT_EMPTY) == 0U;
}

int mbox_is_full(uint32_t ch) {
    return (mmio_read32(mbox_ch_base(ch) + OFF_STATUS) & STAT_TX_FULL) != 0U;
}

uint32_t mbox_fifo_count(uint32_t ch) {
    return (mmio_read32(mbox_ch_base(ch) + OFF_STATUS) >> 4) & 0xFU;
}

int mbox_send(uint32_t ch, uint32_t lo, uint32_t hi) {
    if (mbox_is_full(ch)) {
        return -1;
    }
    uintptr_t base = mbox_ch_base(ch);
    mmio_write32(base + OFF_TX_LO, lo);
    mmio_write32(base + OFF_TX_HI, hi);
    mmio_write32(base + OFF_DOORBELL, 1U);
    return 0;
}

int mbox_recv(uint32_t ch, mbox_msg_t *msg) {
    if (mbox_is_empty(ch)) {
        return -1;
    }
    uintptr_t base = mbox_ch_base(ch);
    if (msg) {
        msg->lo = mmio_read32(base + OFF_RX_LO);
        msg->hi = mmio_read32(base + OFF_RX_HI);
    }
    mmio_write32(base + OFF_RX_POP, 1U);
    return 0;
}

int mbox_rpc_call(uint16_t cmd, uint16_t tag, uint32_t payload,
                  uint16_t *out_status, uint32_t *out_result) {
    uint32_t req_lo = ((uint32_t)tag << 16) | (uint32_t)cmd;
    if (mbox_send(MBOX_CH_COPROC_RPC, req_lo, payload) != 0) {
        return -1;
    }
    /* Wait for hardware coprocessor response */
    while (mbox_is_empty(MBOX_CH_COPROC_RPC)) {
    }
    mbox_msg_t resp;
    if (mbox_recv(MBOX_CH_COPROC_RPC, &resp) != 0) {
        return -1;
    }
    uint16_t resp_tag = (uint16_t)((resp.lo >> 16) & 0xFFFFU);
    if (resp_tag != tag) {
        return -2;
    }
    if (out_status) *out_status = (uint16_t)(resp.lo & 0xFFFFU);
    if (out_result) *out_result = resp.hi;
    return 0;
}

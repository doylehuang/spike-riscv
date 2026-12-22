#ifndef DRIVERS_MAILBOX_H
#define DRIVERS_MAILBOX_H

#include <stdint.h>

/* Mailbox Channels */
#define MBOX_CH_H0_TO_H1    0U   /* Hart 0 -> Hart 1 IPC (IRQ 3) */
#define MBOX_CH_H1_TO_H0    1U   /* Hart 1 -> Hart 0 IPC (IRQ 4) */
#define MBOX_CH_COPROC_RPC  2U   /* Firmware <-> Hardware Coprocessor RPC (IRQ 5) */

/* Hardware Coprocessor RPC Commands (on Channel 2) */
#define MBOX_RPC_ECHO       0x0001U
#define MBOX_RPC_ADD16      0x0002U
#define MBOX_RPC_CRC32      0x0003U
#define MBOX_RPC_VERSION    0x0004U

typedef struct {
    uint32_t lo;
    uint32_t hi;
} mbox_msg_t;

void     mbox_enable_irq(uint32_t ch, int enable);
uint32_t mbox_read_irq_stat(uint32_t ch);
void     mbox_clear_irq_stat(uint32_t ch, uint32_t mask);

int      mbox_is_empty(uint32_t ch);
int      mbox_is_full(uint32_t ch);
uint32_t mbox_fifo_count(uint32_t ch);

int      mbox_send(uint32_t ch, uint32_t lo, uint32_t hi);
int      mbox_recv(uint32_t ch, mbox_msg_t *msg);

/* Helper for Coprocessor RPC over Channel 2 */
int      mbox_rpc_call(uint16_t cmd, uint16_t tag, uint32_t payload,
                       uint16_t *out_status, uint32_t *out_result);

#endif /* DRIVERS_MAILBOX_H */

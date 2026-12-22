#include "drivers/i2c.h"
#include "drivers/platform.h"

#define I2C_REG_CTRL       0x00UL
#define I2C_REG_STATUS     0x04UL
#define I2C_REG_CLKDIV     0x08UL
#define I2C_REG_SLAVE_ADDR 0x0CUL
#define I2C_REG_REG_ADDR   0x10UL
#define I2C_REG_XFER_LEN   0x14UL
#define I2C_REG_TX_DATA    0x18UL
#define I2C_REG_RX_DATA    0x1CUL
#define I2C_REG_CMD        0x20UL
#define I2C_REG_ISR        0x24UL

#define I2C_CTRL_EN        (1U << 0)
#define I2C_CTRL_IRQ_EN    (1U << 1)
#define I2C_CTRL_SOFT_RST  (1U << 2)

#define I2C_STAT_BUSY      (1U << 0)
#define I2C_STAT_DONE      (1U << 1)
#define I2C_STAT_NACK      (1U << 2)

#define I2C_CMD_PROBE      1U
#define I2C_CMD_WRITE      2U
#define I2C_CMD_READ       3U

void i2c_init(uint32_t clkdiv, int enable_irq) {
    mmio_write32(I2C0_BASE + I2C_REG_CTRL, I2C_CTRL_SOFT_RST);
    mmio_write32(I2C0_BASE + I2C_REG_CLKDIV, clkdiv);
    uint32_t ctrl = I2C_CTRL_EN | (enable_irq ? I2C_CTRL_IRQ_EN : 0U);
    mmio_write32(I2C0_BASE + I2C_REG_CTRL, ctrl);
}

uint32_t i2c_read_isr(void) {
    return mmio_read32(I2C0_BASE + I2C_REG_ISR);
}

void i2c_clear_isr(uint32_t mask) {
    mmio_write32(I2C0_BASE + I2C_REG_ISR, mask);
}

static int i2c_wait_done(void) {
    uint32_t st;
    do {
        st = mmio_read32(I2C0_BASE + I2C_REG_STATUS);
    } while ((st & I2C_STAT_DONE) == 0U);
    return (st & I2C_STAT_NACK) ? I2C_ERR_NACK : I2C_OK;
}

int i2c_probe(uint8_t slave_addr) {
    mmio_write32(I2C0_BASE + I2C_REG_SLAVE_ADDR, slave_addr & 0x7FU);
    mmio_write32(I2C0_BASE + I2C_REG_XFER_LEN, 0U);
    mmio_write32(I2C0_BASE + I2C_REG_CMD, I2C_CMD_PROBE);
    return i2c_wait_done();
}

int i2c_write_reg(uint8_t slave_addr, uint8_t reg_addr, const uint8_t *buf, size_t len) {
    if (!buf || len == 0 || len > 64) {
        return I2C_ERR_ARG;
    }
    mmio_write32(I2C0_BASE + I2C_REG_SLAVE_ADDR, slave_addr & 0x7FU);
    mmio_write32(I2C0_BASE + I2C_REG_REG_ADDR, reg_addr);
    mmio_write32(I2C0_BASE + I2C_REG_XFER_LEN, (uint32_t)len);
    for (size_t i = 0; i < len; ++i) {
        mmio_write32(I2C0_BASE + I2C_REG_TX_DATA, buf[i]);
    }
    mmio_write32(I2C0_BASE + I2C_REG_CMD, I2C_CMD_WRITE);
    return i2c_wait_done();
}

int i2c_read_reg(uint8_t slave_addr, uint8_t reg_addr, uint8_t *buf, size_t len) {
    if (!buf || len == 0 || len > 64) {
        return I2C_ERR_ARG;
    }
    mmio_write32(I2C0_BASE + I2C_REG_SLAVE_ADDR, slave_addr & 0x7FU);
    mmio_write32(I2C0_BASE + I2C_REG_REG_ADDR, reg_addr);
    mmio_write32(I2C0_BASE + I2C_REG_XFER_LEN, (uint32_t)len);
    mmio_write32(I2C0_BASE + I2C_REG_CMD, I2C_CMD_READ);

    int rc = i2c_wait_done();
    if (rc != I2C_OK) {
        return rc;
    }
    for (size_t i = 0; i < len; ++i) {
        buf[i] = (uint8_t)(mmio_read32(I2C0_BASE + I2C_REG_RX_DATA) & 0xFFU);
    }
    return I2C_OK;
}

int i2c_tmp102_read_temp_mc(int32_t *temp_milli_c) {
    uint8_t raw[2];
    int rc = i2c_read_reg(I2C_ADDR_TMP102, 0x00, raw, 2);
    if (rc != I2C_OK) {
        return rc;
    }
    /* TMP102 12-bit signed value in bits [15:4], resolution 0.0625 C (62.5 mC) */
    int16_t raw16 = (int16_t)(((uint16_t)raw[0] << 8) | raw[1]);
    int32_t counts = raw16 >> 4;
    *temp_milli_c = (counts * 625) / 10;
    return I2C_OK;
}

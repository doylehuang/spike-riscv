#ifndef DRIVERS_I2C_H
#define DRIVERS_I2C_H

#include <stdint.h>
#include <stddef.h>

/* Return codes */
#define I2C_OK       0
#define I2C_ERR_NACK (-1)
#define I2C_ERR_ARG  (-2)

/* Known virtual slave addresses on the demo board */
#define I2C_ADDR_TMP102  0x48U
#define I2C_ADDR_EEPROM  0x50U
#define I2C_ADDR_IMU     0x68U

/* I2C Master Driver API */
void     i2c_init(uint32_t clkdiv, int enable_irq);
uint32_t i2c_read_isr(void);
void     i2c_clear_isr(uint32_t mask);

int i2c_probe(uint8_t slave_addr);
int i2c_write_reg(uint8_t slave_addr, uint8_t reg_addr, const uint8_t *buf, size_t len);
int i2c_read_reg(uint8_t slave_addr, uint8_t reg_addr, uint8_t *buf, size_t len);

/* High-level sensor/EEPROM helpers */
int i2c_tmp102_read_temp_mc(int32_t *temp_milli_c);

#endif /* DRIVERS_I2C_H */

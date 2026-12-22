#ifndef FREERTOS_PORT_PLATFORM_H
#define FREERTOS_PORT_PLATFORM_H

#include <stdint.h>
#include "FreeRTOS.h"

typedef void (*freertos_plic_isr_t)(uint32_t irq_id, BaseType_t *pxHigherPriorityTaskWoken);

void freertos_plic_init(void);
void freertos_plic_register_isr(uint32_t irq_id, uint32_t priority, freertos_plic_isr_t handler);

#endif /* FREERTOS_PORT_PLATFORM_H */

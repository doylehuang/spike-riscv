#ifndef DRIVERS_HTIF_H
#define DRIVERS_HTIF_H

#include <stdint.h>

/* Terminate Spike simulation with exit status (0 = PASS, non-zero = FAIL) */
void htif_exit(uint64_t code) __attribute__((noreturn));

#endif /* DRIVERS_HTIF_H */

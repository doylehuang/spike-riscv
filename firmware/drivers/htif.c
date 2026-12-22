#include "drivers/htif.h"

volatile uint64_t tohost   __attribute__((section(".tohost"), aligned(64))) = 0;
volatile uint64_t fromhost __attribute__((section(".tohost"), aligned(64))) = 0;

void htif_exit(uint64_t code) {
    /* Spike HTIF exit encoding: LSB = 1, upper bits = exit code */
    uint64_t val = (code << 1) | 1ULL;
    while (1) {
        tohost = val;
        __asm__ volatile("fence rw, rw" ::: "memory");
    }
}

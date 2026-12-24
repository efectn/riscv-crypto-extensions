#ifndef FPGA_MMIO_H
#define FPGA_MMIO_H

#include <stdint.h>

#define MMIO_REG32(addr) (*(volatile uint32_t *)(uintptr_t)(addr))

#define REG_SYS_EXIT     MMIO_REG32(0x10000000u)
#define REG_UART_TXDATA  MMIO_REG32(0x10000004u)
#define REG_UART_RXDATA  MMIO_REG32(0x10000008u)
#define REG_UART_STATUS  MMIO_REG32(0x1000000Cu)
#define REG_GPIO_LED     MMIO_REG32(0x10000010u)
#define REG_GPIO_BTN     MMIO_REG32(0x10000014u)

#define UART_STATUS_TX_EMPTY    (1u << 0)
#define UART_STATUS_TX_FULL     (1u << 1)
#define UART_STATUS_RX_VALID    (1u << 2)
#define UART_STATUS_RX_OVERRUN  (1u << 3)
#define UART_STATUS_FRAMING_ERR (1u << 4)
#define GPIO_BTN_LEVEL          (1u << 0)

static inline void uart_putc(char c) {
    REG_UART_TXDATA = (uint32_t)(uint8_t)c;
}

static inline void uart_puts(const char *s) {
    while (*s) {
        uart_putc(*s++);
    }
}

static inline void uart_puthex32(uint32_t v) {
    static const char hex[] = "0123456789ABCDEF";
    for (int shift = 28; shift >= 0; shift -= 4) {
        uart_putc(hex[(v >> shift) & 0xFu]);
    }
}

#endif // FPGA_MMIO_H

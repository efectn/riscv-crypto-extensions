#include <stdint.h>
#include "fpga_mmio.h"

// Initialized .data variable: must be restored to 0x12345678 on every CMD_RUN!
static volatile uint32_t g_data_sentinel = 0x12345678u;

// Zero-initialized .bss variable
static volatile uint32_t g_bss_check;

static inline uint32_t rv_aes32esi(uint32_t rs1, uint32_t rs2) {
    uint32_t rd;
    __asm__ volatile ("aes32esi %0, %1, %2, 0" : "=r"(rd) : "r"(rs1), "r"(rs2));
    return rd;
}

static inline uint32_t rv_sha256sig0(uint32_t rs1) {
    uint32_t rd;
    __asm__ volatile ("sha256sig0 %0, %1" : "=r"(rd) : "r"(rs1));
    return rd;
}

static inline uint32_t rv_clmul(uint32_t rs1, uint32_t rs2) {
    uint32_t rd;
    __asm__ volatile ("clmul %0, %1, %2" : "=r"(rd) : "r"(rs1), "r"(rs2));
    return rd;
}

int main(void) {
    // 1. Verify .data was properly initialized/restored and .bss is zero
    if (g_data_sentinel != 0x12345678u || g_bss_check != 0u) {
        REG_GPIO_LED = 0x3Fu;
        uart_puts("DATA_ERR\r\n");
        return 1;
    }
    // Mutate .data and .bss to prove a second CMD_RUN restores both cleanly
    g_data_sentinel = 0xDEAD0001u;
    g_bss_check = 0xBEEF0002u;

    // 2. Exercise RV32 Scalar Crypto Coprocessor instructions
    uint32_t aes_out = rv_aes32esi(0x00000000u, 0x00000000u); // SBox[0] = 0x63
    uint32_t sha_out = rv_sha256sig0(0x00000001u);            // ROR(1,7)^ROR(1,18)^0 = 0x02004000
    uint32_t clm_out = rv_clmul(0x00000005u, 0x00000003u);    // (x^2+1)*(x+1) = x^3+x^2+x+1 = 0xF

    if (aes_out != 0x00000063u || sha_out != 0x02004000u || clm_out != 0x0000000Fu) {
        REG_GPIO_LED = 0x3Eu;
        uart_puts("CRYPTO_ERR\r\n");
        return 2;
    }

    // 3. Read User Button (S2) via MMIO and reflect status on LEDs
    uint32_t btn = REG_GPIO_BTN & GPIO_BTN_LEVEL;
    uint32_t led_val = btn ? 0x35u : 0x2Au;
    REG_GPIO_LED = led_val;

    // 4. Print >32 bytes to exercise OBI TX FIFO backpressure stall + SYS_EXIT TX drain
    uart_puts("CRYPTO_OK BTN=");
    uart_putc(btn ? '1' : '0');
    uart_puts(" LED=");
    uart_puthex32(led_val);
    uart_puts(" DATA=RESTORED TX_STALL_CHECK\r\n");
    return 0;
}

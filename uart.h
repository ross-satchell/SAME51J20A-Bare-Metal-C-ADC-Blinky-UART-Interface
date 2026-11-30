/**
 * @file uart.h
 * @brief SERCOM3 USART, 115200 8N1. TX = PA22 (DEBUG_TX), RX = PA23 (DEBUG_RX).
 */
#ifndef UART_H
#define UART_H

#include <stdbool.h>
#include <stdint.h>

#define UART_BAUD   115200UL

void uart_init(void);

void uart_putc(char c);
void uart_puts(const char *s);
void uart_put_u32(uint32_t value);
void uart_flush(void);

bool uart_getc(char *c);

#endif /* UART_H */

/* serial.h - Serial port driver interface
 *
 * Base  : kacchiOS
 * Change: 2203150 - added serial_has_data(), serial_enable_rx_irq()
 */
#ifndef SERIAL_H
#define SERIAL_H

#include "types.h"

void serial_init(void);
void serial_putc(char c);
void serial_puts(const char* str);
char serial_getc(void);
int  serial_has_data(void);
void serial_enable_rx_irq(void);

#endif
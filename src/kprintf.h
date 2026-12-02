/* kprintf.h - Minimal formatted output for the kernel
 *
 * Owner : 2203136
 *
 * Supported: %d %i %u %x %X %p %s %c %%
 * Flags    : '-' (left align), '0' (zero pad), width (e.g. %5d, %08x)
 *
 * The whole line is formatted into a buffer first and then written to the
 * serial port with interrupts disabled, so output from different processes
 * never gets mixed in the middle of a line.
 */
#ifndef KPRINTF_H
#define KPRINTF_H

#include "types.h"

typedef __builtin_va_list va_list;
#define va_start(v, l) __builtin_va_start(v, l)
#define va_end(v)      __builtin_va_end(v)
#define va_arg(v, t)   __builtin_va_arg(v, t)

int kprintf(const char* fmt, ...);
int ksnprintf(char* buf, size_t size, const char* fmt, ...);
int kvsnprintf(char* buf, size_t size, const char* fmt, va_list ap);

#endif

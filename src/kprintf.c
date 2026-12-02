/* kprintf.c - Minimal formatted output for the kernel
 *
 * Owner : 2203136
 */
#include "kprintf.h"
#include "serial.h"
#include "interrupts.h"

#define KPRINTF_BUF 256

/* Small output cursor that never writes past the end of the buffer */
typedef struct {
    char*  buf;
    size_t size;
    size_t pos;
} out_t;

static void out_char(out_t* o, char c) {
    if (o->pos + 1 < o->size) {
        o->buf[o->pos] = c;
    }
    o->pos++;
}

static void out_padded(out_t* o, const char* s, int len, int width,
                       int left, char pad) {
    int i;
    if (!left) {
        for (i = len; i < width; i++) out_char(o, pad);
    }
    for (i = 0; i < len; i++) out_char(o, s[i]);
    if (left) {
        for (i = len; i < width; i++) out_char(o, ' ');
    }
}

/* Convert an unsigned number to text in the given base. Returns length. */
static int utoa(uint32_t v, unsigned base, int upper, char* tmp) {
    const char* digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char rev[12];
    int n = 0, i;
    do {
        rev[n++] = digits[v % base];
        v /= base;
    } while (v);
    for (i = 0; i < n; i++) tmp[i] = rev[n - 1 - i];
    return n;
}

int kvsnprintf(char* buf, size_t size, const char* fmt, va_list ap) {
    out_t o = { buf, size, 0 };
    char tmp[16];

    while (*fmt) {
        int left = 0, width = 0, len;
        char pad = ' ';

        if (*fmt != '%') {
            out_char(&o, *fmt++);
            continue;
        }
        fmt++;                                   /* skip '%' */

        /* flags */
        while (*fmt == '-' || *fmt == '0') {
            if (*fmt == '-') left = 1;
            else pad = '0';
            fmt++;
        }
        /* width */
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }
        if (left) pad = ' ';

        switch (*fmt) {
        case 'd':
        case 'i': {
            int v = va_arg(ap, int);
            uint32_t u = (v < 0) ? (uint32_t)(-(v + 1)) + 1 : (uint32_t)v;
            int p = 0;
            if (v < 0) tmp[p++] = '-';
            len = p + utoa(u, 10, 0, tmp + p);
            if (v < 0 && pad == '0') {        /* keep '-' before zeros */
                out_char(&o, '-');
                out_padded(&o, tmp + 1, len - 1, width - 1, left, pad);
            } else {
                out_padded(&o, tmp, len, width, left, pad);
            }
            break;
        }
        case 'u':
            len = utoa(va_arg(ap, uint32_t), 10, 0, tmp);
            out_padded(&o, tmp, len, width, left, pad);
            break;
        case 'x':
        case 'X':
            len = utoa(va_arg(ap, uint32_t), 16, *fmt == 'X', tmp);
            out_padded(&o, tmp, len, width, left, pad);
            break;
        case 'p':
            out_char(&o, '0');
            out_char(&o, 'x');
            len = utoa((uint32_t)va_arg(ap, void*), 16, 0, tmp);
            out_padded(&o, tmp, len, 8, 0, '0');
            break;
        case 's': {
            const char* s = va_arg(ap, const char*);
            if (s == NULL) s = "(null)";
            len = 0;
            while (s[len]) len++;
            out_padded(&o, s, len, width, left, ' ');
            break;
        }
        case 'c':
            tmp[0] = (char)va_arg(ap, int);
            out_padded(&o, tmp, 1, width, left, ' ');
            break;
        case '%':
            out_char(&o, '%');
            break;
        case '\0':
            fmt--;                               /* stray '%' at the end */
            break;
        default:                                 /* unknown: print as is */
            out_char(&o, '%');
            out_char(&o, *fmt);
            break;
        }
        fmt++;
    }

    if (size > 0) {
        buf[(o.pos < size) ? o.pos : size - 1] = '\0';
    }
    return (int)o.pos;
}

int ksnprintf(char* buf, size_t size, const char* fmt, ...) {
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = kvsnprintf(buf, size, fmt, ap);
    va_end(ap);
    return n;
}

int kprintf(const char* fmt, ...) {
    char buf[KPRINTF_BUF];
    va_list ap;
    int n;
    intmask m;

    va_start(ap, fmt);
    n = kvsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    m = disable();              /* keep the line atomic */
    serial_puts(buf);
    restore(m);
    return n;
}

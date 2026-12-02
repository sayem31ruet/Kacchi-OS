/* string.c - String and memory utility implementations
 *
 * Owner : 2203136 (extended)
 * Base  : kacchiOS (strlen, strcmp, strcpy)
 *
 * The kernel is built with -ffreestanding -nostdinc, so there is no libc.
 * GCC may still emit calls to memset/memcpy for struct copies, so these
 * must exist.
 */
#include "string.h"

size_t strlen(const char* str) {
    size_t len = 0;
    while (str[len]) {
        len++;
    }
    return len;
}

int strcmp(const char* str1, const char* str2) {
    while (*str1 && (*str1 == *str2)) {
        str1++;
        str2++;
    }
    return *(unsigned char*)str1 - *(unsigned char*)str2;
}

char* strcpy(char* dest, const char* src) {
    char* original_dest = dest;
    while ((*dest++ = *src++));
    return original_dest;
}

int strncmp(const char* s1, const char* s2, size_t n) {
    while (n && *s1 && (*s1 == *s2)) {
        s1++;
        s2++;
        n--;
    }
    if (n == 0) {
        return 0;
    }
    return *(unsigned char*)s1 - *(unsigned char*)s2;
}

/* Copies at most n-1 characters and always NUL-terminates (safer than libc). */
char* strncpy(char* dest, const char* src, size_t n) {
    size_t i = 0;
    if (n == 0) {
        return dest;
    }
    while (i < n - 1 && src[i]) {
        dest[i] = src[i];
        i++;
    }
    while (i < n) {
        dest[i++] = '\0';
    }
    return dest;
}

void* memset(void* dest, int value, size_t n) {
    uint8_t* d = (uint8_t*)dest;
    while (n--) {
        *d++ = (uint8_t)value;
    }
    return dest;
}

void* memcpy(void* dest, const void* src, size_t n) {
    uint8_t* d = (uint8_t*)dest;
    const uint8_t* s = (const uint8_t*)src;
    while (n--) {
        *d++ = *s++;
    }
    return dest;
}

int memcmp(const void* a, const void* b, size_t n) {
    const uint8_t* x = (const uint8_t*)a;
    const uint8_t* y = (const uint8_t*)b;
    while (n--) {
        if (*x != *y) {
            return *x - *y;
        }
        x++;
        y++;
    }
    return 0;
}

int str_to_int(const char* s, int* out) {
    int sign = 1;
    int value = 0;

    if (s == NULL || *s == '\0') {
        return -1;
    }
    if (*s == '-') {
        sign = -1;
        s++;
        if (*s == '\0') {
            return -1;
        }
    }
    while (*s) {
        if (*s < '0' || *s > '9') {
            return -1;
        }
        value = value * 10 + (*s - '0');
        s++;
    }
    *out = value * sign;
    return 0;
}

/* string.h - String and memory utility functions
 *
 * Owner : 2203136 (extended: memset, memcpy, memcmp, strncmp, strncpy, str_to_int)
 * Base  : kacchiOS (strlen, strcmp, strcpy)
 */
#ifndef STRING_H
#define STRING_H

#include "types.h"

/* Original kacchiOS helpers */
size_t strlen(const char* str);
int strcmp(const char* str1, const char* str2);
char* strcpy(char* dest, const char* src);

/* Added for the memory / process managers */
int   strncmp(const char* s1, const char* s2, size_t n);
char* strncpy(char* dest, const char* src, size_t n);
void* memset(void* dest, int value, size_t n);
void* memcpy(void* dest, const void* src, size_t n);
int   memcmp(const void* a, const void* b, size_t n);

/* Parse a decimal integer (optional leading '-').
 * Returns 0 on success and stores the value in *out, -1 on bad input. */
int   str_to_int(const char* s, int* out);

#endif

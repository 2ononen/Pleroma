/* freestanding string.h for the WebAssembly build: only what the core uses (web.c defines them) */
#pragma once
#include <stddef.h>
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);

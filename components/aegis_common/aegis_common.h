#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Monotonic time used by all timeout and blink logic. */
int64_t aegis_now_ms(void);

/* Copy only safe identifier characters into a fixed-size destination. */
void aegis_copy_sanitized(char *dst, size_t dst_size, const char *src, const char *fallback);

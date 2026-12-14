#include "aegis_common.h"

#include "esp_timer.h"

int64_t aegis_now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

void aegis_copy_sanitized(char *dst, size_t dst_size, const char *src, const char *fallback)
{
    size_t written = 0;

    if (dst == NULL || dst_size == 0) {
        return;
    }
    if (src != NULL) {
        for (size_t i = 0; src[i] != '\0' && written + 1 < dst_size; ++i) {
            char ch = src[i];
            bool allowed = (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') ||
                           (ch >= 'a' && ch <= 'z') || ch == '_' || ch == '-' ||
                           ch == '.' || ch == ':';
            if (allowed) {
                dst[written++] = ch;
            }
        }
    }

    if (written == 0 && fallback != NULL) {
        while (*fallback != '\0' && written + 1 < dst_size) {
            dst[written++] = *fallback++;
        }
    }
    dst[written] = '\0';
}

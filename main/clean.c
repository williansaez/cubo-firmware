#include <string.h>
#include "notices.h"

void notices_clean(char *out, int size, const uint8_t *in, int len) {
    int n = 0;
    for (int i = 0; i < len;) {
        uint8_t c = in[i];
        int bytes = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 0;
        if (!bytes) {  // stray byte
            i++;
            continue;
        }
        if (i + bytes > len) break;
        uint32_t code = bytes == 1 ? c : c & (0x7F >> bytes);
        for (int k = 1; k < bytes; k++) code = code << 6 | (in[i + k] & 0x3F);
        bool blank = code <= 32 || code == 0xA0 || code == 0x2028 || code == 0x2029 || code == 0x202F;
        // Emoji, their joiners and direction marks have no glyphs here.
        bool drop = bytes == 4 || (code >= 0x200B && code <= 0x200F) || (code >= 0x202A && code <= 0x202E) || (code >= 0x2060 && code <= 0x206F) ||
                    (code >= 0x2190 && code <= 0x2BFF) || (code >= 0xFE00 && code <= 0xFE0F) || code == 0x20E3 || code == 0xFFFC || code == 0x7F;
        if (blank) {
            if (n && out[n - 1] != ' ' && n + 1 < size) out[n++] = ' ';
        } else if (!drop) {
            if (n + bytes >= size) break;
            memcpy(out + n, in + i, bytes);
            n += bytes;
        }
        i += bytes;
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
}

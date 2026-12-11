#include "cobs.h"
#include <string.h>

int cobs_encode(const uint8_t *in, size_t len, uint8_t *out, size_t out_cap)
{
    if (out_cap < len + len / 254 + 2) {
        return -1;
    }
    size_t code_pos = 0;   /* index of the current group's code byte */
    size_t d = 1;          /* next write position (out[0] reserved for code) */
    uint8_t code = 1;

    for (size_t s = 0; s < len; s++) {
        uint8_t c = in[s];
        if (c != 0) {
            out[d++] = c;
            code++;
            if (code == 255) {       /* 254 data bytes: close this group */
                out[code_pos] = 255;
                code = 1;
                code_pos = d;
                d++;                 /* reserve next code byte slot */
            }
        } else {
            out[code_pos] = code;
            code = 1;
            code_pos = d;
            d++;                     /* reserve next code byte slot */
        }
    }
    out[code_pos] = code;
    out[d++] = 0x00;                 /* frame delimiter */
    return (int)d - 1;               /* length excluding delimiter */
}

int cobs_decode(const uint8_t *in, size_t len, uint8_t *out, size_t out_cap)
{
    size_t s = 0, d = 0;
    while (s < len) {
        uint8_t code = in[s++];
        if (code == 0) {
            return -1;               /* delimiter inside frame body */
        }
        if (code > 1) {
            if (s + (code - 1) > len || d + (code - 1) > out_cap) {
                return -1;
            }
            memcpy(out + d, in + s, code - 1);
            d += code - 1;
            s += code - 1;
        }
        /* Virtual zero between groups. Code 255 is special: it means the
         * next byte is another code byte (run continues), not a zero. */
        if (s < len && code != 255) {
            if (d >= out_cap) {
                return -1;
            }
            out[d++] = 0;
        }
    }
    return (int)d;
}

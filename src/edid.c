#include "edid.h"
#include <stdio.h>
#include <string.h>

/* FNV-1a, 64 bit: enough to tell a handful of monitors apart. */
static unsigned long long Hash(unsigned long long h, const unsigned char *p, int n)
{
    for (int i = 0; i < n; i++)
        h = (h ^ p[i]) * 1099511628211ULL;
    return h;
}

int Edid_Id(const unsigned char *edid, int len, char *out, int cap)
{
    static const unsigned char kHeader[8] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };
    if (cap <= 0)
        return 0;
    out[0] = '\0';
    if (len < 128 || memcmp(edid, kHeader, 8) != 0)
        return 0;

    /* Maker: three letters of 5 bits each, big-endian. Product: little-endian. */
    unsigned maker = ((unsigned)edid[8] << 8) | edid[9];
    unsigned product = ((unsigned)edid[11] << 8) | edid[10];
    char letters[3];
    for (int i = 0; i < 3; i++) {
        unsigned v = (maker >> (10 - 5 * i)) & 31;
        letters[i] = (v >= 1 && v <= 26) ? (char)('A' + v - 1) : '_';
    }

    /* The serial as a number (bytes 12 to 15) and, in many monitors, as text
       in the descriptor with tag 0xFF. Some fill in only one of them. */
    unsigned long long h = Hash(14695981039346656037ULL, edid + 12, 4);
    for (int off = 54; off + 18 <= 126; off += 18)
        if (edid[off] == 0 && edid[off + 1] == 0 && edid[off + 2] == 0 && edid[off + 3] == 0xFF)
            h = Hash(h, edid + off + 5, 13);

    int n = snprintf(out, (size_t)cap, "%c%c%c%04X-%08X%08X", letters[0], letters[1], letters[2],
                     product, (unsigned)(h >> 32), (unsigned)(h & 0xFFFFFFFFu));
    if (n < 0 || n >= cap) {
        out[0] = '\0';
        return 0;
    }
    return 1;
}

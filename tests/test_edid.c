#include "edid.h"
#include <stdio.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", msg); failures++; } } while (0)

/* An Acer (ACR) 0E02 with a serial number and, unless NULL, a serial text. */
static void Make(unsigned char *e, unsigned serial, const char *text)
{
    memset(e, 0, 128);
    memset(e + 1, 0xFF, 6);
    e[8] = 0x04; e[9] = 0x72;          /* A=1, C=3, R=18 */
    e[10] = 0x02; e[11] = 0x0E;
    for (int i = 0; i < 4; i++) e[12 + i] = (unsigned char)(serial >> (8 * i));
    if (text) {
        e[54 + 3] = 0xFF;
        memcpy(e + 54 + 5, text, strlen(text));
    }
}

int main(void)
{
    unsigned char a[128], b[128];
    char ia[EDID_ID_MAX], ib[EDID_ID_MAX];

    Make(a, 1234, "TX100");
    CHECK(Edid_Id(a, 128, ia, sizeof ia) && strncmp(ia, "ACR0E02-", 8) == 0, "model code first");
    CHECK(strlen(ia) == 24, "fixed length");
    Make(b, 1234, "TX100");
    Edid_Id(b, 128, ib, sizeof ib);
    CHECK(strcmp(ia, ib) == 0, "the same monitor gives the same id");
    Make(b, 1235, "TX100");
    Edid_Id(b, 128, ib, sizeof ib);
    CHECK(strcmp(ia, ib) != 0, "another serial number gives another id");
    Make(b, 1234, "TX101");
    Edid_Id(b, 128, ib, sizeof ib);
    CHECK(strcmp(ia, ib) != 0, "another serial text gives another id");
    Make(a, 0, NULL);
    Make(b, 0, NULL);
    b[16] = 12; b[17] = 30;            /* week and year of manufacture */
    Edid_Id(a, 128, ia, sizeof ia);
    Edid_Id(b, 128, ib, sizeof ib);
    CHECK(strcmp(ia, ib) == 0, "without a serial number only the model counts");
    CHECK(!Edid_Id(a, 127, ia, sizeof ia) && ia[0] == '\0', "a short block is refused");
    CHECK(!Edid_Id(b, 128, ib, 10) && ib[0] == '\0', "an id that does not fit is refused");
    b[1] = 0;
    CHECK(!Edid_Id(b, 128, ib, sizeof ib), "a block without the EDID header is refused");

    if (failures == 0) printf("All edid tests passed.\n");
    return failures ? 1 : 0;
}

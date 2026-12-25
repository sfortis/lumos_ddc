#ifndef EDID_H
#define EDID_H

/* Win32-free EDID helpers, unit-tested (test_edid.c). */

#define EDID_ID_MAX 32

/* An identifier of this one monitor: the maker and product code Windows also
 * uses ("ACR0E02"), a dash, and a hash of the serial numbers in the EDID.
 * Two monitors of the same model differ in the hash, so the one at the office
 * is not taken for the one at home. The hash keeps the serial number itself
 * out of config.ini, which people attach to bug reports. Monitors that carry
 * no serial number get the same hash, so only their model counts.
 * Returns 0 and an empty text when the block is not an EDID. */
int Edid_Id(const unsigned char *edid, int len, char *out, int cap);

#endif /* EDID_H */

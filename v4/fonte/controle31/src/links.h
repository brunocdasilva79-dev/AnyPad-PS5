/* SPDX-License-Identifier: GPL-3.0-or-later
 * Campos de uma ligação, dentro do estado Bluetooth da 3.0.1. */
#ifndef AP31_LINKS_H
#define AP31_LINKS_H
#include "base301.h"

enum {
    LINKS=0x5e0, LINK_SIZE=0x18e8, SEARCH_UNTIL=0x73f8, SAVED_COUNT=0x5d8, SAVED=0x238, SAVED_SIZE=0x3a,
    ADDRESS=0x4, CONNECTED=0xc, HANDLE=0x10, OUTGOING=0x14, BEGIN=0x18, SINCE=0x20,
    SAFE=0x2c, ENCRYPTED=0x34, SAFE_TRIES=0x48, SAFE_TIME=0x50, CRYPT_TRIES=0x4c, CRYPT_TIME=0x58,
    VENDOR=0x64, PRODUCT=0x66, PROFILE=0x68, CONTROL_LOCAL=0x524, CONTROL=0x528, CONTROL_STATE=0x52c,
    INTERRUPT=0x558, INTERRUPT_STATE=0x55c, READY=0x580,
    CLOSING=0x584, READER=0x9d0, STEP=0x11d0, TRIES=0x11d4, INIT_DONE=0x11d8, FULL=0x11dc, LOW_ENERGY=0x11f0,
    PAIR_STEP=0x11fc, SMP_SC=0x1200, SMP_AUTH=0x1207, ENC_SENT=0x12fc, KNOWN=0x1300, PAIR_TIME=0x1308, ENC_TIME=0x1310, ASKING=0x1340, ASK_TIME=0x1348,
    LAST_REQUEST=0x6980, P256_READY=0x7258, AD_CACHE=0x7278, AD_ENTRY=0x18, AD_COUNT=16
};
static inline int word(const uint8_t *l, int at) { return *(const int *)(l+at); }
static inline int half(const uint8_t *l, int at) { return *(const uint16_t *)(l+at); }
static inline int64_t *clock_at(uint8_t *l, int at) { return (int64_t *)(l+at); }
static inline int64_t begin(const uint8_t *l) { return *(const int64_t *)(l+BEGIN); }
static inline uint8_t *link_at(uint8_t *host, int s) { return host+LINKS+s*LINK_SIZE; }
static inline int64_t kind(const uint8_t *l)
{
    const uint8_t *p=*(const uint8_t *const *)(l+PROFILE);
    return p ? (p-legacy_profiles[0])/PROFILE_SIZE : -1;
}
/* Estes mandam relatórios o tempo todo. Se calaram, é defeito na ligação. */
static inline int always_sends(const uint8_t *l)
{
    int64_t k=kind(l);
    return k==PROFILE_DS4 || k==PROFILE_DS5 || k==PROFILE_SWITCH;
}
static inline int same(const uint8_t *a, const uint8_t *b)
{
    for (int i=0; i<6; ++i) if (a[i]!=b[i]) return 0;
    return 1;
}
#endif

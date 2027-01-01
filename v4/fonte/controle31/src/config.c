/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pad.h"

void defaults(Config *cfg)
{
    *cfg = (Config){.gain=100, .dead=20, .interval=700, .auto_zero=1};
}

int config_valid(const Config *cfg)
{
    static const uint8_t minimum[] = {0, 1, 2, 2};
    static const uint8_t maximum[] = {0, 1, 4, STEPS};
    if (cfg->home > HOME_ORDER || cfg->count < minimum[cfg->home] ||
        cfg->count > maximum[cfg->home] || cfg->long_press > 1 ||
        cfg->stick > STICK_BOTH || cfg->lever > LEVER_RIGHT ||
        cfg->mode > IMU_SWITCH || cfg->invert > 7 || cfg->auto_zero > 1 ||
        cfg->gain < 25 || cfg->gain > 300 || cfg->dead > 500 ||
        cfg->interval < 200 || cfg->interval > 2000) return 0;
    uint64_t seen = 0;
    for (int i=0; i<cfg->count; ++i) {
        uint64_t key = key_bit(cfg->keys[i]);
        if (!key || (cfg->home == HOME_CHORD && (seen & key))) return 0;
        seen |= key;
    }
    for (int i=0; i<INPUTS; ++i) if (cfg->map[i] > UNMAPPED) return 0;
    for (int i=0; i<3; ++i)
        if (cfg->bias[i] < -30000 || cfg->bias[i] > 30000) return 0;
    return 1;
}

static void config_u16(uint8_t *d, uint16_t v)
{
    d[0]=v;
    d[1]=v>>8;
}

void pack_config(const Config *c, uint8_t out[CONFIG_SIZE])
{
    out[0]=c->home; out[1]=c->count;
    for (unsigned i=0; i<STEPS; ++i) out[2+i]=i<c->count?c->keys[i]:0;
    /* Entrada e saída da alavanca em nibbles separados. O zero é automático. */
    out[10]=c->long_press; out[11]=c->stick | c->lever<<4;
    out[12]=c->mode; out[13]=c->invert; out[14]=c->auto_zero;
    for (int i=0; i<INPUTS; ++i) out[15+i]=c->map[i];
    config_u16(out+CONFIG_SIZE-6,c->gain);
    config_u16(out+CONFIG_SIZE-4,c->dead);
    config_u16(out+CONFIG_SIZE-2,c->interval);
}

int unpack_config(Config *c, const uint8_t in[CONFIG_SIZE])
{
    Config tmp=*c;
    tmp.home=in[0]; tmp.count=in[1];
    for (unsigned i=0; i<STEPS; ++i) {
        tmp.keys[i]=in[2+i];
        if (i>=tmp.count && tmp.keys[i]) return 0;
    }
    tmp.long_press=in[10]; tmp.stick=in[11]&15; tmp.lever=in[11]>>4;
    tmp.mode=in[12]; tmp.invert=in[13]; tmp.auto_zero=in[14];
    for (int i=0; i<INPUTS; ++i) tmp.map[i]=in[15+i];
    tmp.gain=(uint16_t)le16(in+CONFIG_SIZE-6);
    tmp.dead=(uint16_t)le16(in+CONFIG_SIZE-4);
    tmp.interval=(uint16_t)le16(in+CONFIG_SIZE-2);
    if (!config_valid(&tmp)) return 0;
    *c=tmp;
    return 1;
}

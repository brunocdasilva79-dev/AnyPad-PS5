/* SPDX-License-Identifier: GPL-3.0-or-later
 * Decodificadores sem E/S. Nunca transformar padding de um pacote simples
 * ou de uma placa de arcade em uma amostra de movimento. */
#include "motion.h"

#define SONY_DPS (2000.f / 32768.f)

static int measured(const uint8_t *p)
{
    int any = 0, all = 255;
    for (int i=0; i<12; ++i) { any |= p[i]; all &= p[i]; }
    return any && all != 255;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint16_t)le16(p) | (uint32_t)(uint16_t)le16(p+2) << 16;
}

int sensor_sony(Packet *p, int kind, int usb, const uint8_t *d, int n)
{
    *p = (Packet){0};
    if (!d || n < 1) return 0;
    const int ps4 = kind == SOURCE_DS4;
    if (!ps4 && kind != SOURCE_DS5) return 0;
    /* Relatórios básicos Bluetooth 0x01 só carregam botões e eixos. */
    if (d[0] != (usb ? 1 : ps4 ? 0x11 : 0x31)) return 0;
    int shift = usb ? 0 : ps4 ? 2 : 1;
    int at = shift + (ps4 ? 13 : 16);
    if (n < at + 12 || !measured(d+at)) return 0;
    if (ps4) {
        p->stamp = (uint16_t)le16(d+10+shift);
        p->clock_bits = 16;
        p->tick_us = 16.f/3.f;
    } else if (n >= 32 + shift) {
        p->stamp = le32(d+28+shift);
        p->clock_bits = 32;
        p->tick_us = 1.f/3.f;
    }
    for (int i=0; i<3; ++i) {
        p->data[0].dps[i] = le16(d+at+i*2) * SONY_DPS;
        p->data[0].g[i] = le16(d+at+6+i*2) / 8192.f;
    }
    p->data[0].gravity = 1;
    p->source = kind;
    p->count = 1;
    return 1;
}

int sensor_switch(Packet *p, int right, const uint8_t *d, int n)
{
    *p = (Packet){0};
    /* 0x21 inclui respostas a comandos. Os mesmos bytes ali não são IMU. */
    if (!d || n < 49 || d[0] != 0x30) return 0;
    for (int k=0; k<3; ++k) {
        const uint8_t *v = d + 13 + k*12;
        if (!measured(v)) continue;
        Reading *a = &p->data[p->count++];
        /* Base do Joy-Con em pé / controle Pro → base Sony. */
        const float sign = right ? -1.f : 1.f;
        a->dps[0] = -sign * le16(v+8) * .070f;
        a->dps[1] =  sign * le16(v+10) * .070f;
        a->dps[2] =       -le16(v+6) * .070f;
        a->g[0] = -sign * le16(v+2) / 4096.f;
        a->g[1] =  sign * le16(v+4) / 4096.f;
        a->g[2] =       -le16(v) / 4096.f;
        a->gravity = 1;
    }
    if (!p->count) return 0;
    p->source = right ? SOURCE_SWITCH_R : SOURCE_SWITCH;
    p->stamp = d[1];
    p->clock_bits = 8;
    p->tick_us = 5000.f;
    return 1;
}

int sensor_steam(Packet *p, const uint8_t *d, int n)
{
    *p = (Packet){0};
    if (!d || n < 40 || d[0]!=1 || d[2]!=1 || !measured(d+28)) return 0;
    Reading *a = p->data;
    a->dps[0] = le16(d+34) * (2000.f/32768.f);
    a->dps[1] = le16(d+38) * (2000.f/32768.f);
    a->dps[2] = -le16(d+36) * (2000.f/32768.f);
    a->g[0] = le16(d+28) / 16384.f;
    a->g[1] = le16(d+32) / 16384.f;
    a->g[2] = -le16(d+30) / 16384.f;
    a->gravity = 1;
    p->source = SOURCE_STEAM;
    p->count = 1;
    return 1;
}

int sensor_ds3(Packet *p, const uint8_t *d, int n)
{
    *p = (Packet){0};
    if (!d || n < 49 || d[0]!=1) return 0;
    int v[4];
    for (int i=0; i<4; ++i) {
        v[i] = (d[41+i*2] << 8) | d[42+i*2];
        if (v[i] > 1023) return 0;
    }
    if (!(v[0] | v[1] | v[2]) || !v[3]) return 0;
    Reading *a = p->data;
    /* O Sixaxis só mede rotação de guinada. Não inventar pitch e roll. */
    a->dps[1] = (v[3]-512) * (90.f/123.f);
    a->g[0] = (v[0]-511) / 113.f;
    a->g[1] = (511-v[2]) / 113.f;
    a->g[2] = (511-v[1]) / 113.f;
    a->gravity = 1;
    p->source = SOURCE_DS3;
    p->count = 1;
    return 1;
}

/* Relatório HID de fábrica. No DS4 BT, as três medidas positivas precedem
 * as negativas. No DS4 USB e no DualSense os pares são intercalados. */
int sony_factory(Factory *f, int kind, int usb, const uint8_t *d, int n)
{
    int ps4 = kind==SOURCE_DS4;
    if (!f || !d || (!ps4 && kind!=SOURCE_DS5)) return 0;
    if (n!=(usb && ps4?37:41) || d[0]!=(usb && ps4?2:5)) return 0;
    if (!usb) {
        /* CRC-32 do HIDP DATA/Feature, começando pelo byte de transação. */
        uint32_t crc = UINT32_MAX;
        for (int i=-1; i<n-4; ++i) {
            crc ^= i<0 ? 0xa3 : d[i];
            for (int j=0; j<8; ++j)
                crc = (crc>>1) ^ ((crc&1) ? 0xedb88320u : 0);
        }
        if (~crc != le32(d+n-4)) return 0;
    }
    int speed = le16(d+19) + le16(d+21);
    if (speed<200 || speed>4000) return 0;
    Factory tmp={.source=kind};
    for (int i=0; i<3; ++i) {
        int bias = le16(d+1+2*i);
        int hi = le16(d+7+(ps4 && !usb?2:4)*i);
        int lo = le16(d+(ps4 && !usb?13+2*i:9+4*i));
        int plus = le16(d+23+4*i), minus = le16(d+25+4*i);
        if (bias < -320 || bias > 320 || hi<=bias || lo>=bias ||
            plus<6000 || plus>11000 || minus> -6000 || minus< -11000) return 0;
        float conv = (float)speed/(hi-lo);
        if (conv<.04f || conv>.085f) return 0;
        tmp.zero[i] = bias * SONY_DPS;
        tmp.scale[i] = conv / SONY_DPS;
        tmp.zero[i+3] = (plus+minus) / 16384.f;
        tmp.scale[i+3] = 16384.f/(plus-minus);
    }
    *f = tmp;
    return 1;
}

/* Calibração de fábrica (SPI 0x6020, 24 bytes) ou do usuário (0x8026, magic
 * 0xB2 0xA1 + 24 bytes) do Nintendo Switch Pro / Joy-Con em resposta 0x21.
 * Aplica a mesma rotação de eixos de sensor_switch para o referencial Sony. */
int switch_factory(Factory *f, int right, const uint8_t *d, int n)
{
    if (!f || !d || n < 44 || d[0] != 0x21 || !(d[13] & 0x80) || d[14] != 0x10) return 0;
    uint32_t addr = le32(d + 15);
    int len = d[19], is_user = 0;
    const uint8_t *c = NULL;
    if (addr == 0x6020u && len >= 24 && n >= 44) {
        if (f->source && f->user) return 0;
        c = d + 20;
    } else if (addr == 0x8026u && len >= 26 && n >= 46 && d[20] == 0xb2 && d[21] == 0xa1) {
        c = d + 22;
        is_user = 1;
    } else return 0;
    int any = 0, all = 255;
    for (int i = 0; i < 24; ++i) { any |= c[i]; all &= c[i]; }
    if (!any || all == 255) return 0;
    /* Ordem bruta Nintendo (0=X,1=Y,2=Z) -> Sony (0=-sign*Y, 1=+sign*Z, 2=-X). */
    const float sign = right ? -1.f : 1.f;
    const int map[3] = {1, 2, 0};
    const float dir[3] = {-sign, sign, -1.f};
    Factory tmp = {.source = (uint8_t)(right ? SOURCE_SWITCH_R : SOURCE_SWITCH),
                   .user = (uint8_t)is_user};
    for (int i = 0; i < 3; ++i) {
        int j = map[i];
        int ao = le16(c + j * 2), ac = le16(c + 6 + j * 2), adiv = ac - ao;
        int go = le16(c + 12 + j * 2), gc = le16(c + 18 + j * 2), gdiv = gc - go;
        if (ao < -1500 || ao > 1500 || adiv < 12000 || adiv > 21000 ||
            go < -1000 || go > 1000 || gdiv < 10000 || gdiv > 17000) return 0;
        tmp.zero[i] = dir[i] * (float)go * .070f;
        tmp.scale[i] = (936.f / (float)gdiv) / .070f;
        tmp.zero[i + 3] = dir[i] * (float)ao / 4096.f;
        tmp.scale[i + 3] = 16384.f / (float)adiv;
    }
    *f = tmp;
    return 1;
}

static int parse_stick9(StickCal *dst, const uint8_t *b, int left, int user)
{
    if (!user && dst->valid && dst->user) return 0;
    int any = 0, all = 255;
    for (int i = 0; i < 9; ++i) { any |= b[i]; all &= b[i]; }
    if (!any || all == 255) return 0;
    uint16_t a0 = (uint16_t)(b[0] | ((b[1] & 0xf) << 8));
    uint16_t a1 = (uint16_t)((b[1] >> 4) | (b[2] << 4));
    uint16_t b0 = (uint16_t)(b[3] | ((b[4] & 0xf) << 8));
    uint16_t b1 = (uint16_t)((b[4] >> 4) | (b[5] << 4));
    uint16_t c0 = (uint16_t)(b[6] | ((b[7] & 0xf) << 8));
    uint16_t c1 = (uint16_t)((b[7] >> 4) | (b[8] << 4));
    uint16_t cx = left ? b0 : a0, cy = left ? b1 : a1;
    uint16_t minx = left ? c0 : b0, miny = left ? c1 : b1;
    uint16_t maxx = left ? a0 : c0, maxy = left ? a1 : c1;
    if (cx < 1000 || cx > 3100 || cy < 1000 || cy > 3100 ||
        minx < 400 || minx > 2048 || maxx < 400 || maxx > 2048 ||
        miny < 400 || miny > 2048 || maxy < 400 || maxy > 2048 ||
        cx < minx || cx + maxx > 4095 || cy < miny || cy + maxy > 4095)
        return 0;
    *dst = (StickCal){
        .cx = cx, .cy = cy, .min_x = minx, .max_x = maxx,
        .min_y = miny, .max_y = maxy, .valid = 1, .user = (uint8_t)user
    };
    return 1;
}

/* Calibração SPI de analógicos do Switch: fábrica 0x603d (18 bytes = E+D) e
 * usuário 0x8010 (22 bytes = magic B2 A1 + 9B E, magic B2 A1 + 9B D). */
int switch_sticks(SwitchSticks *s, const uint8_t *d, int n)
{
    if (!s || !d || n < 38 || d[0] != 0x21 || !(d[13] & 0x80) || d[14] != 0x10) return 0;
    uint32_t addr = le32(d + 15);
    int len = d[19], ok = 0;
    if (addr == 0x603du && len >= 18 && n >= 38) {
        ok |= parse_stick9(&s->left, d + 20, 1, 0);
        ok |= parse_stick9(&s->right, d + 29, 0, 0);
    } else if (addr == 0x8010u && len >= 22 && n >= 42) {
        if (d[20] == 0xb2 && d[21] == 0xa1) ok |= parse_stick9(&s->left, d + 22, 1, 1);
        if (d[31] == 0xb2 && d[32] == 0xa1) ok |= parse_stick9(&s->right, d + 33, 0, 1);
    }
    return ok;
}

static uint8_t scale_sw_axis(uint16_t raw, uint16_t c, uint16_t lo, uint16_t hi, int invert)
{
    int v;
    if (!invert) {
        if (raw >= c) v = 128 + ((int)(raw - c) * 127 + hi / 2) / hi;
        else v = 128 - ((int)(c - raw) * 128 + lo / 2) / lo;
    } else {
        if (raw >= c) v = 128 - ((int)(raw - c) * 128 + hi / 2) / hi;
        else v = 128 + ((int)(c - raw) * 127 + lo / 2) / lo;
    }
    return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}

void switch_apply_sticks(Pad *st, const SwitchSticks *s, const uint8_t *d, int n)
{
    if (!st || !s || !d || n < 12 || (d[0] != 0x30 && d[0] != 0x21)) return;
    if (s->left.valid) {
        uint16_t lx = (uint16_t)(d[6] | ((d[7] & 0xf) << 8));
        uint16_t ly = (uint16_t)((d[7] >> 4) | (d[8] << 4));
        st->lx = scale_sw_axis(lx, s->left.cx, s->left.min_x, s->left.max_x, 0);
        st->ly = scale_sw_axis(ly, s->left.cy, s->left.min_y, s->left.max_y, 1);
    }
    if (s->right.valid) {
        uint16_t rx = (uint16_t)(d[9] | ((d[10] & 0xf) << 8));
        uint16_t ry = (uint16_t)((d[10] >> 4) | (d[11] << 4));
        st->rx = scale_sw_axis(rx, s->right.cx, s->right.min_x, s->right.max_x, 0);
        st->ry = scale_sw_axis(ry, s->right.cy, s->right.min_y, s->right.max_y, 1);
    }
}

void sony_adjust(Packet *p, const Factory *f)
{
    if (!f->source || p->source!=f->source || !p->count || p->count>MAX_SAMPLES) return;
    for (int k=0; k<p->count; ++k) {
        Reading *r=&p->data[k];
        for (int i=0; i<3; ++i) {
            r->dps[i] = (r->dps[i]-f->zero[i])*f->scale[i];
            r->g[i] = (r->g[i]-f->zero[i+3])*f->scale[i+3];
        }
    }
}

/* SPDX-License-Identifier: GPL-3.0-or-later
 * IDs de produtos são pistas. A escolha final é por protocolo, tamanho
 * de pacote e configuração do usuário. Ver docs/3.1.0/REFERENCIAS.md. */
#include "devices.h"

int known_arcade(unsigned v, unsigned p)
{
    switch (v) {
    case 0x0f0d:  /* HORI, variantes PS3, PS4, PS5, Xbox e Switch */
        switch (p) {
        case 0x000a: case 0x000d: case 0x0016: case 0x001b: case 0x0040:
        case 0x0063: case 0x006a: case 0x0078: case 0x0087: case 0x0088:
        case 0x008a: case 0x008b: case 0x008c: case 0x00aa: case 0x00ed:
        case 0x011c: case 0x011e: case 0x0137: case 0x0184: return 1;
        }
        return 0;
    case 0x2c22:  /* Qanba (Drone 1/2, Obsidian, Dragon) */
        return p==0x2000 || p==0x2003 || p==0x2010 || p==0x2012 ||
               p==0x2300 || p==0x2302 || p==0x2303 || p==0x2500 ||
               p==0x2502 || p==0x2503;
    case 0x0079: return p==0x181a || p==0x181b || p==0x1830; /* Venom / Mayflash F300-F500. 0006 e 181c são compartilhados. */
    case 0x2f24: return p==0x0037 || p==0x0039 || p==0x0087; /* Mayflash F101 / F300 Elite / F500 V2-Elite */
    case 0x0f30: return p==0x1100;
    case 0x0c12: return p==0x0ef6 || p==0x0ef8; /* Hit Box / Brook */
    case 0x0e6f: /* PDP e Victrix Pro FS / FS-12 */
        return p==0x0125 || p==0x0143 || p==0x015c || p==0x0203 ||
               p==0x0205 || p==0x0207 || p==0x0209 || p==0x020a ||
               p==0x020c;
    case 0x20d6: return p==0xa715;
    case 0x12ab: return p==0x0303;
    case 0x146b: return p==0x0604;
    case 0x1532: return p==0x0a00 || p==0x0401 || p==0x1008; /* Atrox / Panthera */
    case 0x24c6: return p==0x5000 || p==0x5501 || p==0x5502 || p==0x5503 || p==0x550e;
    case 0x0738: /* Mad Catz */
        return p==0x3481 || p==0x4718 || p==0x4758 || p==0x4a01 ||
               p==0x8180 || p==0x8384 || p==0x8480 || p==0x8481 ||
               p==0x8838 || p==0xf738;
    case 0x1bad:
        return (p>=0xf502 && p<=0xf506) || (p>=0xf03d && p<=0xf03f) ||
               p==0xf018 || p==0xf038 || p==0xf03a || p==0xf042 ||
               p==0xf080 || p==0xf906;
    default: return 0;
    }
}

int known_ds4(unsigned v, unsigned p)
{
    switch (v) {
    case 0x054c: return p==0x05c4 || p==0x09cc || p==0x0ba0;
    case 0x146b: /* Nacon / Bigben PS4 (incl. Revolution Pro 1/2/3/Unlimited/5 Pro) */
        return p==0x0601 || p==0x0603 || p==0x0604 || p==0x0d01 || p==0x0d02 ||
               p==0x0d06 || p==0x0d08 || p==0x0d09 || p==0x0d10 || p==0x0d11 ||
               p==0x0d12 || p==0x0d13 || p==0x0d18 || p==0x1103;
    case 0x3285: /* Nacon VID recente (Revolution 5 Pro / PS4 licenciados) */
        return p==0x0603 || p==0x0d01 || p==0x0d02 || p==0x0d08 || p==0x0d10 ||
               p==0x0d11 || p==0x0d12 || p==0x0d13 || p==0x0d18 || p==0x0d19;
    case 0x20d6: return p==0x792a; /* PowerA FUSION Pro Wireless PS4 */
    case 0x1532: /* Razer Raiju / Panthera / Wolverine PS4 (0705/0707 são HID genéricos) */
        return p==0x0401 || p==0x1000 || p==0x1004 ||
               p==0x1007 || p==0x1008 || p==0x1009 || p==0x100a || p==0x100b ||
               p==0x100c || p==0x1100;
    case 0x0e6f: /* PDP / Victrix Pro FS & BFG PS4 (0209 é PS5 em known_ds5_usb) */
        return p==0x0203 || p==0x0207 || p==0x0208 || p==0x020a ||
               p==0x020d || p==0x020e;
    case 0x0f0d: /* HORI PS4 (RAP / Mini 4 PS4 / Onyx / OCTA; 0088 é PS3 HID) */
        return p==0x0055 || p==0x005e || p==0x0066 || p==0x006a || p==0x0084 ||
               p==0x0087 || p==0x008a || p==0x009c || p==0x00ee ||
               p==0x00f6 || p==0x0152 || p==0x0164 || p==0x0165;
    case 0x2c22: /* Qanba PS4 (Obsidian 1/2, Dragon, Drone 1/2 PS4; 2010 é PS5) */
        return p==0x2000 || p==0x2003 || p==0x2012 || p==0x2300 || p==0x2302 ||
               p==0x2303 || p==0x2500 || p==0x2502 || p==0x2503;
    case 0x0c12: /* Brook PS4 / Fighting Board */
        return p==0x0e10 || p==0x0e15 || p==0x0e16 || p==0x0e20 || p==0x0ef6 ||
               p==0x0ef7 || p==0x0ef8 || p==0x1e10 || p==0x1e16 || p==0x1e20;
    case 0x0738: return p==0x8180 || p==0x8384 || p==0x8480 || p==0x8481;
    case 0x9886: return p==0x0025; /* Astro C40 TR */
    case 0x2e95: return p==0x7725; /* Scuf Vantage */
    default: return 0;
    }
}

int known_ds5_usb(unsigned v, unsigned p)
{
    if (v==0x0e6f) return p==0x0209; /* Victrix Pro FS (modo PS5) */
    if (v==0x2c22) return p==0x2010; /* Qanba Drone 2 (modo PS5) */
    if (v==0x0f0d) return p==0x0184; /* HORI Fighting Stick Alpha (modo PS5) */
    return 0;
}

int known_switch_usb(unsigned v, unsigned p)
{
    if (v!=0x057e) return 0;
    return p==0x2006 || p==0x2007 || p==0x2009 || p==0x200e ||
           p==0x2017 || p==0x2019 || p==0x201a;
}

int known_hori_switch(unsigned v, unsigned p)
{
    if (v==0x0f0d)
        return p==0x0092 || p==0x00c1 || p==0x00dc || p==0x0121 ||
               p==0x0138 || p==0x014d || p==0x0151 || p==0x0172;
    if (v==0x20d6) return p>=0xa711 && p<=0xa71f; /* PowerA Switch Wired */
    if (v==0x0e6f) return p>=0x0180 && p<=0x018f; /* PDP Switch Wired */
    return 0;
}

int known_xbox_bt(unsigned v, unsigned p)
{
    if (v!=0x045e) return 0;
    return p==0x0b16 || p==0x0b17 || p==0x0b25 || p==0x0b26 || p==0x0b27;
}

int report_format(unsigned v, unsigned p)
{
    if (v==0x054c) {
        if (p==0x0ce6 || p==0x0df2) return SOURCE_DS5;
        if (p==0x0268) return SOURCE_DS3;
    }
    if (known_ds5_usb(v,p)) return SOURCE_DS5;
    if (known_ds4(v,p)) return SOURCE_DS4;
    if (v==0x057e) {
        if (p==0x2007) return SOURCE_SWITCH_R;
        if (p==0x2006 || p==0x2009 || p==0x200e ||
            p==0x2017 || p==0x2019 || p==0x201a) return SOURCE_SWITCH;
    }
    if (v==0x28de && (p==0x1102 || p==0x1142)) return SOURCE_STEAM;
    return SOURCE_NONE;
}

static int begins(const char *s, const char *prefix)
{
    if (!s) return 0;
    while (*prefix) if (*s++ != *prefix++) return 0;
    return 1;
}

int device_home(unsigned vid, unsigned pid, const char *name)
{
    if (vid==0x057e && (pid==0x2006 || pid==0x2017)) return 0;
    return report_format(vid,pid) || begins(name,"DualShock") || begins(name,"DualSense") ||
           (begins(name,"Xbox") && !begins(name,"Xbox Original")) ||
           begins(name,"Switch Pro") || begins(name,"PS4") ||
           begins(name,"PS5") || begins(name,"Steam Controller");
}

static uint32_t hats(unsigned v)
{
    static const uint8_t sides[] = {UP, UP|RIGHT, RIGHT, RIGHT|DOWN,
                                    DOWN, DOWN|LEFT, LEFT, LEFT|UP};
    return v < 8 ? sides[v] : 0;
}

static uint32_t face(uint8_t nibble)
{
    uint32_t b = 0;
    if (nibble & 1) b |= SQUARE;
    if (nibble & 2) b |= CROSS;
    if (nibble & 4) b |= CIRCLE;
    if (nibble & 8) b |= TRIANGLE;
    return b;
}

static uint32_t shoulder(uint8_t v)
{
    return (v & 3u) << 10 | (v & 12u) << 6 |
           ((v & 16u) ? CREATE : 0) | ((v & 32u) ? OPTIONS : 0) | (v >> 6) << 1;
}

int sony_usb(Pad *s, int source, const uint8_t *d, int n)
{
    int dual = source == SOURCE_DS5;
    if ((!dual && source!=SOURCE_DS4) || !s || !d || n<(dual?11:10) || d[0]!=1) return 0;
    int at = dual ? 8 : 5;
    *s=(Pad){.lx=d[1],.ly=d[2],.rx=d[3],.ry=d[4],.l2=d[dual?5:8],.r2=d[dual?6:9]};
    s->buttons = hats(d[at]&15) | face(d[at]>>4) | shoulder(d[at+1]);
    if (d[at+2]&1) s->buttons |= PS;
    if (d[at+2]&2) s->buttons |= TOUCH;
    if (s->l2>32) s->buttons |= L2;
    if (s->r2>32) s->buttons |= R2;
    /* Arcades PS5/PS4 com botões digitais L2/R2 podem enviar eixo analógico 0. */
    if ((s->buttons & L2) && !s->l2) s->l2 = 255;
    if ((s->buttons & R2) && !s->r2) s->r2 = 255;
    int battery = dual ? 53 : 30;
    if (n>battery) {
        int level = d[battery]&15;
        s->has_battery = 1;
        s->battery_pct = level>=10 ? 100 : level*10+5;
        s->charging = (d[battery]&0xf0)==0x10 && level<10;
    }
    int touch = dual ? 33 : 35;
    if (n>=touch+8 && (dual || d[33])) {
        s->has_touch = 1;
        for (int i=0; i<2; ++i) {
            const uint8_t *a = d+touch+i*4;
            s->touch[i].down = !(a[0]&128);
            s->touch[i].x = a[1] | (a[2]&15)<<8;
            s->touch[i].y = (a[2]>>4) | a[3]<<4;
        }
    }
    return 1;
}

int hori_usb(Pad *p, const uint8_t *d, int n)
{
    if (!p || !d || n<7 || (d[2]&15)>8) return 0;
    uint32_t b = hats(d[2]&15) | face(d[0]&15) |
                 shoulder((d[0]>>4) | (d[1]<<4));
    if (d[1]&0x10) b |= PS;
    if (d[1]&0x20) b |= TOUCH;
    *p = (Pad){.buttons=b,.l2=(b&L2)?255:0,.r2=(b&R2)?255:0,
               .lx=d[3],.ly=d[4],.rx=d[5],.ry=d[6]};
    return 1;
}

int arcade_short(Pad *p, unsigned vid, unsigned pid, const uint8_t *d, int n)
{
    if (!known_arcade(vid,pid)) return 0;
    if (n==8) return hori_usb(p,d,n);
    return n==9 && d && d[0]==1 && hori_usb(p,d+1,n-1);
}

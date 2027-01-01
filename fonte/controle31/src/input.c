/* SPDX-License-Identifier: GPL-3.0-or-later
 * Pontes para os leitores já existentes. O processamento é síncrono no laço
 * de entrada do AnyPad. Um relatório pode gerar no máximo um consumo.
 */
#include "profile.h"
#include "radio.h"

typedef struct {
    const Pad *owner;
    Packet packet;
    RawKeys keys;
    uint8_t hid;
} Received;

static Received received[PLAYERS+1];


uint8_t *usb_device(int slot)
{
    if (!in_range(slot)) return NULL;
    unsigned index=legacy_usb_index[slot];
    if (index<1 || index>PLAYERS || legacy_usb_sub[slot]>=4) return NULL;
    return legacy_usb_devices[index-1];
}

static void sync_hid(Profile *p, Hid *ctx)
{
    hid_reset(ctx);
    p->native |= ctx->more.native;
    p->arcade |= ctx->more.arcade;
    p->keys.available = ctx->more.available;
    p->keys.home = ctx->more.native;
    p->keys.arcade = p->arcade;
    for (int i = 0; i < PHYSICAL; ++i)
        p->keys.binds[i] = ctx->base.binds[i] & ALL_KEYS;
}

void attach_usb(Profile *p, int slot)
{
    uint8_t *d=usb_device(slot);
    if (!d) return;
    p->owner=(const Pad *)(seat_at(d,legacy_usb_sub[slot])+0x28);
    p->protocol=d[3];
    if (p->protocol==USB_DS4 || p->protocol==USB_DS3 || p->protocol==USB_GIP ||
        p->protocol==USB_XINPUT || p->protocol==USB_X360W ||
        p->protocol==USB_SWITCH || p->protocol==USB_STADIA || p->protocol==USB_STEAM ||
        (p->protocol==USB_HORI && !(p->id.vid==0x0f0d && p->id.pid==0x0092)))
        p->native=1;
    if (board_stick(slot)) p->arcade=1;
    if (p->protocol==USB_HID) {
        Hid *ctx=(Hid *)(seat_at(d,legacy_usb_sub[slot])+0x54);
        sync_hid(p,ctx);
    }
    usb_motion_mode(p,slot);
}

void attach_bt(Profile *p, int slot)
{
    if (legacy_host && in_range(slot)) {
        uint8_t *link = legacy_host+0x5e0+slot*0x18e8;
        p->owner=(const Pad *)(link+0x990);
        const uint8_t *prof;
        __builtin_memcpy(&prof, link+0x68, sizeof prof);
        if (prof == legacy_bt_generic)
            sync_hid(p, (Hid *)(link+0x9d0));
        if (!p->factory.source) radio_bt_factory(slot, &p->factory);
    }
}

static Profile *find_source(const Pad *st)
{
    for (int i=0; i<PLAYERS; ++i)
        if (profiles[i].active && profiles[i].owner==st) return &profiles[i];
    return NULL;
}

static Received *begin(const Pad *st, Profile *p)
{
    Received *r=&received[p ? (int)(p-profiles) : PLAYERS];
    *r=(Received){.owner=st};
    return r;
}

void reset_pending(const Pad *owner)
{
    for (int i=0; i<=PLAYERS; ++i)
        if (received[i].owner==owner) received[i].owner=NULL;
}

static int wants(int mode, int source)
{
    return mode==IMU_AUTO || (mode==IMU_DS4 && source==SOURCE_DS4) ||
           (mode==IMU_DS5 && source==SOURCE_DS5) ||
           (mode==IMU_SWITCH && (source==SOURCE_SWITCH || source==SOURCE_SWITCH_R));
}

/* Apenas interfaces de controle identificadas e abertas pelo próprio AnyPad.
 * A alteração de modo não depende de desconectar o cabo. Falhas mantêm
 * os botões e a calibração nominal disponíveis. */
void usb_motion_mode(Profile *p, int slot)
{
    uint8_t *d=usb_device(slot);
    if (!d || !p->id.usb || d[3]!=p->protocol ||
        p->owner!=(const Pad *)(seat_at(d,legacy_usb_sub[slot])+0x28)) return;
    if (p->protocol==USB_SWITCH) {
        p->switch_attempts=p->switch_sent=0;
        p->switch_cal &= (uint8_t)~(1u | 8u);
        return;
    }
    int fd;
    __builtin_memcpy(&fd,d+12,sizeof fd);
    if (fd<0) return;
    if (p->protocol==USB_DS4 && p->id.vid==0x054c &&
        (p->id.pid==0x05c4 || p->id.pid==0x09cc || p->id.pid==0x0ba0) && !p->factory.source &&
        wants(p->config.mode,SOURCE_DS4)) {
        uint8_t calib[37]={0};
        if (legacy_control(fd,0xa1,1,0x0302,d[4],calib,37)==37)
            sony_factory(&p->factory,SOURCE_DS4,1,calib,37);
    } else if (p->protocol==USB_STEAM && d[4]>=1 &&
               report_format(p->id.vid,p->id.pid)==SOURCE_STEAM) {
        int on=wants(p->config.mode,SOURCE_STEAM);
        if (on==p->steam_started) return;
        /* Feature sem ID, uma opção de sessão no controle Valve.
         * Opção 48, combinar aceleração (8) e giro (16). Não gravar em flash. */
        uint8_t f[64]={0x87,3,48,on?24:0};
        if (legacy_control(fd,0x21,9,0x0300,d[4],f,sizeof f)>=0)
            p->steam_started=on;
    }
}

void ingest(Profile *p, const Pad *st, int64_t t)
{
    Received *r=&received[p-profiles];
    if (r->owner!=st) r=&received[PLAYERS];
    if (r->owner!=st || !st) return;
    r->owner=NULL;
    if (r->hid) {
        p->keys=r->keys;
        p->arcade |= p->keys.arcade;
        p->native |= p->keys.home;
    }
    Packet *packet=&r->packet;
    if (!packet->count || !wants(p->config.mode,packet->source)) return;
    if (p->factory.source==SOURCE_SWITCH || p->factory.source==SOURCE_SWITCH_R) {
        Packet raw=*packet;
        sony_adjust(packet,&p->factory);
        const Reading *ra=&raw.data[0], *ca=&packet->data[0];
        if (ra->gravity) {
            float rg=ra->g[0]*ra->g[0]+ra->g[1]*ra->g[1]+ra->g[2]*ra->g[2];
            float cg=ca->g[0]*ca->g[0]+ca->g[1]*ca->g[1]+ca->g[2]*ca->g[2];
            if (rg>=.64f && rg<=1.44f && (cg<.49f || cg>1.69f)) {
                if (++p->switch_bad_cal>=16) {
                    legacy_log("imu: discarding bad Switch factory cal (raw g2=%d cal g2=%d)",
                               rounded(rg*100.f), rounded(cg*100.f));
                    p->factory=(Factory){0};
                    p->switch_bad_cal=0;
                    *packet=raw;
                }
            } else {
                p->switch_bad_cal=0;
            }
        }
    } else {
        sony_adjust(packet,&p->factory);
    }
    int32_t bias[3];
    if (motion_process(&p->imu,&p->config,packet,t,bias)) {
        Config c=p->config;
        for (int i=0; i<3; ++i) c.bias[i]=bias[i];
        c.auto_zero=0;
        if (profile_write(p,&c)) {
            p->imu.still=(Still){0};
            p->config=c;
            p->read_error=0;
            ++p->revision;
            motion_center(&p->imu);
        } else {
            p->imu.cal.state=CAL_IO;
        }
    }
}

/* A varredura USB tenta de novo, a cada segundo e meio, um aparelho recusado
 * que continua no cabo. O mesmo formato não precisa ser lido outra vez, nem
 * encher o registro. */
static struct { uint32_t sum; int size; uint16_t vid, pid; } refused;
static uint8_t norm_desc[2048];

int ap_setup(Hid *ctx, const uint8_t *d, int n, unsigned vid, unsigned pid, const char *name)
{
    if (!ctx) return 0;
    uint32_t sum=2166136261u;
    for (int i=0; d && i<n; ++i) sum=(sum^d[i])*16777619u;
    int again=n>0 && refused.size==n && refused.sum==sum && refused.vid==vid && refused.pid==pid;
    if (!again) {
        int nn=hid_normalize(norm_desc,sizeof norm_desc,d,n);
        int ok=legacy_setup(ctx,nn ? norm_desc : d,nn ? nn : n,vid,pid,name);
        if (!ok) return 0;
        hid_attach(ctx,vid,pid,d,n);
        if (hid_usable(ctx)) {
            radio_accept(ctx);
            board_report(ctx,d,n);
            return ok;
        }
        refused.sum=sum; refused.size=n; refused.vid=(uint16_t)vid; refused.pid=(uint16_t)pid;
        legacy_log("generic %04x:%04x: nothing to press, so it is not in gamepad mode: refused",vid,pid);
    }
    radio_refuse(ctx,vid,pid);
    os_fill(ctx,0,sizeof *ctx);
    return 0;
}

static int named_packet(int kind, int usb, const uint8_t *d, int n, Packet *m)
{
    if (kind==SOURCE_DS4 || kind==SOURCE_DS5)
        return sensor_sony(m,kind,usb,d,n);
    if (kind==SOURCE_SWITCH || kind==SOURCE_SWITCH_R)
        return sensor_switch(m,kind==SOURCE_SWITCH_R,d,n);
    if (kind==SOURCE_DS3 && usb) return sensor_ds3(m,d,n);
    if (kind==SOURCE_STEAM && usb) return sensor_steam(m,d,n);
    return 0;
}

/* Relatório completo da Sony por Bluetooth: 0x11 no PS4 e 0x31 no PS5. Vale
 * para um controle já conhecido. Nos demais, a soma CRC-32 no fim dos 78 bytes
 * prova o formato, sem depender de marca ou modelo. */
static int sony_full(const uint8_t *d, int n, int kind)
{
    enum { SIZE = 78 };
    int full=d[0]==0x11 ? SOURCE_DS4 : d[0]==0x31 ? SOURCE_DS5 : SOURCE_NONE;
    if (full==SOURCE_NONE || full==kind) return full;
    if (n!=SIZE) return SOURCE_NONE;
    uint32_t sum=~0u;
    for (int i=-1; i<SIZE; ++i) {
        /* O cabeçalho 0xa1 do Bluetooth entra na conta. */
        sum^=i<0 ? 0xa1u : d[i];
        for (int bit=0; bit<8; ++bit) sum=sum>>1 ^ (sum&1 ? 0xedb88320u : 0);
    }
    /* Somar também os quatro bytes finais deixa sempre o mesmo resto. */
    return sum==0xdebb20e3u ? full : SOURCE_NONE;
}

int ap_parse(Hid *ctx, const uint8_t *d, int n, Pad *st)
{
    if (!ctx || !d || !st || n<1 || n>513) return 0;
    uint8_t *other=ctx->base.ids ? board_other(ctx,d[0]) : NULL;
    if (other) {
        /* Este relatório é de outro jogador da mesma placa. */
        if (ap_parse((Hid *)(other+0x54),d,n,(Pad *)(other+0x28))) ap_usb_push(other);
        return 0;
    }
    Profile *p=find_source(st);
    Received *r=begin(st,p);
    if (p && p->clear_hid) {
        /* O relatório seguinte pode conter só o acelerômetro. Não herdar
         * botões de antes da pausa, nem completar amostras interrompidas. */
        p->clear_hid=0;
        hid_reset(ctx);
        *st=(Pad){.lx=128,.ly=128,.rx=128,.ry=128};
    }
    int usb=p ? p->id.usb : (uintptr_t)ctx==(uintptr_t)st+0x2c;
    int mode=p ? p->config.mode : IMU_AUTO;
    int kind=report_format(ctx->more.vid,ctx->more.pid);
    if (mode==IMU_DS4) kind=SOURCE_DS4;
    else if (mode==IMU_DS5) kind=SOURCE_DS5;
    else if (mode==IMU_SWITCH && kind!=SOURCE_SWITCH_R) kind=SOURCE_SWITCH;

    int id=ctx->base.ids?d[0]:0;
    int length=n-!!ctx->base.ids;
    /* O 3.0.1 admite perder bytes de enchimento no fim de alguns
     * pacotes. Respeitar essa decisão sem promover um pacote rejeitado. */
    int ok=legacy_parse(ctx,d,n,st);
    int complete=ctx->base.tail[0x10] || ctx->base.bytes[id]<=length;
    /* Alguns firmwares usam um ID para botões e outro para os sensores.
     * No segundo caso, o estado anterior dos botões continua inalterado. */
    int extra=hid_read(ctx,d,n,&r->keys,&r->packet,(uint32_t)legacy_now());
    r->hid=(ok || extra) && (r->keys.available==ctx->more.available);
    if (!ok && extra && complete) ok=1;
    int fallback=0;
    if (mode!=IMU_OFF && kind && (!r->packet.count || mode!=IMU_AUTO)) {
        if ((kind==SOURCE_SWITCH || kind==SOURCE_SWITCH_R) && d[0]==0x21 && p) {
            if (switch_factory(&p->factory,kind==SOURCE_SWITCH_R,d,n)) p->switch_bad_cal=0;
            switch_sticks(&p->sticks,d,n);
        }
        Packet sample;
        if (named_packet(kind,usb,d,n,&sample)) {
            if (!ok) {
                if (kind==SOURCE_DS4 || kind==SOURCE_DS5) {
                    if (usb) ok=sony_usb(st,kind,d,n);
                    else if (kind==SOURCE_DS4) ok=legacy_bt4(ctx,d,n,st);
                    else ok=legacy_bt5(ctx,d,n,st);
                } else if (kind==SOURCE_SWITCH || kind==SOURCE_SWITCH_R) {
                    ok=legacy_usb_switch(d,n,st);
                    if (ok && p) switch_apply_sticks(st,&p->sticks,d,n);
                }
                fallback=ok!=0;
            }
            if (ok) r->packet=sample;
        }
    }
    if (!ok) {
        if (usb) ok=arcade_short(st,ctx->more.vid,ctx->more.pid,d,n);
        else {
            /* Os botões valem mesmo sem sensores ou com o movimento desligado.
             * Sem eles, o que estava apertado antes nunca seria solto. */
            int full=sony_full(d,n,kind);
            if (full==SOURCE_DS4) ok=legacy_bt4(ctx,d,n,st);
            else if (full==SOURCE_DS5) ok=legacy_bt5(ctx,d,n,st);
        }
        fallback=ok!=0;
    }
    if (fallback && !r->hid) {
        ctx->more.held=0;
        r->keys=(RawKeys){.available=ctx->more.available,.arcade=ctx->more.arcade,.home=ctx->more.native};
        for (int i=0; i<PHYSICAL; ++i) r->keys.binds[i]=ctx->base.binds[i] & ALL_KEYS;
        r->hid=1;
    }
    if (!ok) r->owner=NULL;
    return ok;
}

static int parse_bt(void *ctx, const uint8_t *d, int n, Pad *st, int source)
{
    if (!st || !d || n<1) return 0;
    Profile *p=find_source(st);
    Received *r=begin(st,p);
    int ok;
    if (source==SOURCE_DS4) ok=legacy_bt4(ctx,d,n,st);
    else if (source==SOURCE_DS5) ok=legacy_bt5(ctx,d,n,st);
    else {
        int right=p && p->id.vid==0x057e && p->id.pid==0x2007;
        if (d[0]==0x21 && p) {
            if (switch_factory(&p->factory,right,d,n)) p->switch_bad_cal=0;
            switch_sticks(&p->sticks,d,n);
        }
        ok=legacy_bt_switch(ctx,d,n,st);
        if (ok && p) switch_apply_sticks(st,&p->sticks,d,n);
        if (right) source=SOURCE_SWITCH_R;
    }
    if (ok) named_packet(source,0,d,n,&r->packet);
    else r->owner=NULL;
    return ok;
}

int ap_bt4(void *c, const uint8_t *d, int n, Pad *st)
{
    return parse_bt(c,d,n,st,SOURCE_DS4);
}
int ap_bt5(void *c, const uint8_t *d, int n, Pad *st)
{
    return parse_bt(c,d,n,st,SOURCE_DS5);
}
int ap_bt_switch(void *c, const uint8_t *d, int n, Pad *st)
{
    return parse_bt(c,d,n,st,SOURCE_SWITCH);
}

static int parse_usb(const uint8_t *d, int n, Pad *st, int kind)
{
    if (!st || !d || n<1) return 0;
    Profile *p=find_source(st);
    Received *r=begin(st,p);
    int ok=0;
    if (kind==SOURCE_DS4) {
        /* Há placas de fliperama que se identificam como PS4 mas usam o
         * relatório compacto, sem touchpad ou sensores. */
        if (p && n<=9) ok=arcade_short(st,p->id.vid,p->id.pid,d,n);
        if (ok) return ok;
        int ps5 = p && ((known_ds5_usb(p->id.vid,p->id.pid) && n>=11) ||
                        (p->config.mode==IMU_DS5 && n>=32));
        if (ps5 && d[0]==1) {
            kind=SOURCE_DS5;
            ok=sony_usb(st,kind,d,n);
        } else ok=legacy_usb4(d,n,st);
        if (ok && p && p->arcade) {
            if ((st->buttons & L2) && !st->l2) st->l2=255;
            if ((st->buttons & R2) && !st->r2) st->r2=255;
        }
    } else if (kind==SOURCE_DS3) ok=legacy_usb3(d,n,st);
    else if (kind==SOURCE_STEAM) ok=legacy_usb_steam(d,n,st);
    else if (kind==SOURCE_SWITCH) {
        int right=p && p->id.vid==0x057e && p->id.pid==0x2007;
        if (d[0]==0x21 && p) {
            if (switch_factory(&p->factory,right,d,n)) p->switch_bad_cal=0;
            switch_sticks(&p->sticks,d,n);
        }
        ok=legacy_usb_switch(d,n,st);
        if (ok && p) switch_apply_sticks(st,&p->sticks,d,n);
        if (right) kind=SOURCE_SWITCH_R;
    }
    if (ok) named_packet(kind,1,d,n,&r->packet);
    else r->owner=NULL;
    return ok;
}

int ap_usb4(const uint8_t *d, int n, Pad *st)
{
    return parse_usb(d,n,st,SOURCE_DS4);
}
int ap_usb3(const uint8_t *d, int n, Pad *st)
{
    return parse_usb(d,n,st,SOURCE_DS3);
}
int ap_usb_switch(const uint8_t *d, int n, Pad *st)
{
    return parse_usb(d,n,st,SOURCE_SWITCH);
}
int ap_usb_steam(const uint8_t *d, int n, Pad *st)
{
    return parse_usb(d,n,st,SOURCE_STEAM);
}

/* Sequências de inicialização GIP extras (xpad.c) após as etapas 0 e 1 da 3.0.1:
 *  - PowerA (0x20d6 / 0x24c6): s_init + LED on + rumblebegin + rumbleend
 *  - PDP / Victrix (0x0e6f):   LED on + auth 06 20
 *  - HORI (0x0f0d):            hori_ack_id + s_init
 *  - Demais GIP (Xbox Series/One S/Razer/Nacon/GameSir/8BitDo): s_init + LED on */
static uint8_t gip_stage[PLAYERS][PLAYERS];

static int gip_send(uint8_t *d, uint8_t *s, const uint8_t *tpl, int n, int64_t t)
{
    uint8_t pkt[16];
    for (int i=0; i<n; ++i) pkt[i]=tpl[i];
    pkt[2]=s[6]++;
    if (!legacy_usb_send(d,s,pkt,n)) return 0;
    __builtin_memcpy(s+0x20,&t,8);
    return 1;
}

static void gip_extra_init(uint8_t *d, int sub, uint8_t *s, int64_t t)
{
    static const uint8_t s_init[5]={0x05,0x20,0,0x0f,0x06};
    static const uint8_t pdp_led[7]={0x0a,0x20,0,0x03,0x00,0x01,0x14};
    static const uint8_t pdp_auth[6]={0x06,0x20,0,0x02,0x01,0x00};
    static const uint8_t rumble_on[13]={0x09,0x00,0,0x09,0x00,0x0f,0x00,0x00,0x1d,0x1d,0xff,0x00,0x00};
    static const uint8_t rumble_off[13]={0x09,0x00,0,0x09,0x00,0x0f,0x00,0x00,0x00,0x00,0x00,0x00,0x00};
    static const uint8_t hori_ack[13]={0x01,0x20,0,0x09,0x00,0x04,0x20,0x3a,0x00,0x00,0x00,0x80,0x00};
    uintptr_t off=(uintptr_t)d-(uintptr_t)legacy_usb_devices;
    if (off>=sizeof legacy_usb_devices || off%sizeof legacy_usb_devices[0]) return;
    int idx=(int)(off/sizeof legacy_usb_devices[0]);
    uint8_t *st=&gip_stage[idx][sub];
    if (s[8]<=1) { *st=0; return; }
    if (s[8]!=2 || s[3]==0xff || s[5]) return;
    uint16_t vid, pid;
    __builtin_memcpy(&vid,d+6,2);
    __builtin_memcpy(&pid,d+8,2);
    int64_t prev;
    __builtin_memcpy(&prev,s+0x20,8);
    int64_t wait=(*st==3 && (vid==0x20d6 || vid==0x24c6)) ? 20000 : 50000;
    if (t-prev<wait) return;
    const uint8_t *pkt=NULL;
    int len=0, done=0;
    if (vid==0x20d6 || vid==0x24c6) {
        if (*st==0) { pkt=s_init; len=sizeof s_init; }
        else if (*st==1) { pkt=pdp_led; len=sizeof pdp_led; }
        else if (*st==2) { pkt=rumble_on; len=sizeof rumble_on; }
        else { pkt=rumble_off; len=sizeof rumble_off; done=1; }
    } else if (vid==0x0e6f) {
        if (*st==0) { pkt=pdp_led; len=sizeof pdp_led; }
        else { pkt=pdp_auth; len=sizeof pdp_auth; done=1; }
    } else if (vid==0x0f0d) {
        if (*st==0) { pkt=hori_ack; len=sizeof hori_ack; }
        else { pkt=s_init; len=sizeof s_init; done=1; }
    } else if (vid==0x045e && (pid==0x02d1 || pid==0x02dd || pid==0x02e3)) {
        pkt=pdp_led; len=sizeof pdp_led; done=1;
    } else {
        if (*st==0) { pkt=s_init; len=sizeof s_init; }
        else { pkt=pdp_led; len=sizeof pdp_led; done=1; }
    }
    if (pkt && gip_send(d,s,pkt,len,t)) {
        if (done) { *st=0; s[8]=4; }
        else ++*st;
    }
}

/* Após a negociação USB e a solicitação do relatório 0x30, pedir a IMU e
 * as calibrações SPI (fábrica/usuário de IMU e analógicos). Para GIP,
 * completar o handshake por fabricante. */
void ap_usb_init(uint8_t *d, int sub, int64_t t)
{
    static const struct { uint16_t addr; uint8_t len, bit, imu; } sw_spi[4]={
        {0x6020,0x18,1,1}, {0x603d,0x12,2,0}, {0x8010,0x16,4,0}, {0x8026,0x1a,8,1}
    };
    if (!d || (unsigned)sub>=4) return;
    uint8_t *s=seat_at(d,sub);
    int slot=s[1];
    if (d[3]==USB_GIP) {
        gip_extra_init(d,sub,s,t);
        if (s[8]>=2) return;
    }
    if (d[3]==USB_SWITCH && (s[8]==3 || s[8]==4) &&
        s[3]!=0xff && !s[5] && in_range(slot)) {
        Profile *p=&profiles[slot];
        int64_t prev;
        __builtin_memcpy(&prev,s+0x20,8);
        int imu_on=wants(p->config.mode,SOURCE_SWITCH);
        if (p->active && p->owner==(Pad *)(s+0x28) && t-prev>=50000) {
            if (imu_on && !p->switch_sent && p->switch_attempts<2) {
                uint8_t req[12]={1,0,0,1,0x40,0x40,0,1,0x40,0x40,0x40,1};
                req[1]=s[6]++ & 0xf;
                ++p->switch_attempts;
                if (legacy_usb_send(d,s,req,sizeof req)) {
                    p->switch_sent=1;
                    __builtin_memcpy(s+0x20,&t,8);
                    return;
                }
                if (p->switch_attempts<2) return;
            } else if (s[8]>=4) {
                for (int i=0; i<4; ++i) {
                    if (p->switch_cal & sw_spi[i].bit) continue;
                    if (sw_spi[i].imu && (!imu_on || !p->switch_sent)) continue;
                    uint8_t spi[16]={1,0,0,1,0x40,0x40,0,1,0x40,0x40,0x10,
                                     (uint8_t)(sw_spi[i].addr&0xff),(uint8_t)(sw_spi[i].addr>>8),0,0,
                                     sw_spi[i].len};
                    spi[1]=s[6]++ & 0xf;
                    p->switch_cal |= sw_spi[i].bit;
                    if (legacy_usb_send(d,s,spi,sizeof spi))
                        __builtin_memcpy(s+0x20,&t,8);
                    return;
                }
            }
        }
    }
    if (d[3]!=USB_SWITCH || s[8]<4) legacy_usb_init(d,sub,t);
}

/* Se a primeira conexão ocorreu com o movimento desligado, ou se restam
 * calibrações SPI pendentes (analógicos/IMU), concluir no laço de tick. */
void usb_late_init(Profile *p, int slot, int64_t t)
{
    if (p->protocol!=USB_SWITCH) return;
    int imu_on=wants(p->config.mode,SOURCE_SWITCH);
    int need_imu=imu_on && !p->switch_sent && p->switch_attempts<2;
    uint8_t want_spi=(uint8_t)(0x06u | ((imu_on && p->switch_sent) ? 0x09u : 0u));
    if (!need_imu && !(want_spi & ~p->switch_cal)) return;
    uint8_t *d=usb_device(slot);
    if (!d) return;
    int sub=legacy_usb_sub[slot];
    uint8_t *s=seat_at(d,sub);
    if (s[8]==4 && s[1]==slot && d[3]==USB_SWITCH)
        ap_usb_init(d,sub,t);
}

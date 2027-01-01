/* SPDX-License-Identifier: GPL-3.0-or-later
 * Convívio com o Bluetooth do PS5. O chip é um só, e cada evento vai para
 * quem estiver lendo na hora: o AnyPad ou o console.
 */
#include "links.h"
#include "profile.h"
#include "radio.h"

/* ---- Busca de controles ---- */

/* O chip não procura controles comuns enquanto um BLE ainda conecta ou pareia,
 * e a 3.0.1 adia a busca nessa hora. Só que ela olhava um campo que nunca muda
 * e adiava também com o BLE já em uso. Assim, PS4 e modo Nintendo não eram
 * achados enquanto outro controle estivesse ligado. */
static int securing(uint8_t *host)
{
    for (int s=0; s<PLAYERS; ++s) {
        const uint8_t *l=link_at(host,s);
        if (word(l,0) && !word(l,LOW_ENERGY) && !word(l,ENCRYPTED) && !word(l,CLOSING)) return 1;
    }
    return 0;
}
void ap_search(uint8_t *host, int64_t now)
{
    enum { CANCEL=0x402, SCAN=0x200c, SCANNING=0x725c, SCAN_TIME=0x7268, LIMIT=0x7408, NEXT=0x7410,
           SEARCHING=0x7420, POSTPONE=2500 };
    if (legacy_mode) return;
    for (int s=0; s<PLAYERS; ++s) {
        const uint8_t *l=link_at(host,s);
        if (!word(l,0) || !word(l,LOW_ENERGY) || word(l,READY)) continue;
        if (word(host,SEARCHING)) {
            const uint8_t none=0;
            legacy_send_cmd(host,CANCEL,&none,0);
            *(int *)(host+SEARCHING)=0;
            *(int64_t *)(host+LIMIT)=0;
        }
        int64_t *next=(int64_t *)(host+NEXT);
        if (*next<now+POSTPONE) *next=now+POSTPONE;
        break;
    }
    /* A busca BLE para até o controle comum terminar a parte da segurança. É
     * precaução: a base anota que o chip recusa pedidos (0x0c) enquanto procura, e
     * ela estava ligada nas duas voltas do PS4 que falharam. Sozinha não explica as
     * falhas, porque o Switch pareou com ela ligada. */
    if (securing(host)) {
        if (word(host,SCANNING)) {
            static const uint8_t off[2];
            legacy_send_cmd(host,SCAN,off,sizeof off);
            *(int *)(host+SCANNING)=0;
        }
        return;
    }
    /* Trocar entre a busca leve e a de pareamento assim que o pedido muda. */
    if (legacy_scan_host==host && word(host,SCANNING) && legacy_scan_kind &&
        legacy_scan_wanted(host)!=legacy_scan_kind) *(int64_t *)(host+SCAN_TIME)=0;
    legacy_le_poll(host,now);
}

/* ---- Botão segurado em silêncio ---- */

/* A 3.0.1 solta tudo quando um controle que vinha repetindo relatórios se cala
 * por 250 ms. Isso protege de uma ligação perdida com botão apertado, mas
 * muitos controles só avisam quando algo muda. */
typedef struct { int64_t begin; uint8_t pauses, cut, away; } Quiet;
static Quiet quiet[PLAYERS];
enum { PROOF=2 };

void ap_silence(uint8_t *host, int64_t now)
{
    uint8_t before[PLAYERS];
    queue_tick(host,legacy_ms());
    for (int s=0; s<PLAYERS; ++s) {
        const uint8_t *l=link_at(host,s);
        Stream301 *stream=&legacy_stream[s];
        Quiet *q=&quiet[s];
        if (!word(l,0) || q->begin!=begin(l)) *q=(Quiet){.begin=begin(l)};
        if (legacy_mode || legacy_pause_end) q->away=1;
        if (q->cut && !stream->released) {
            q->cut=0;
            if (q->pauses<PROOF) ++q->pauses;
        }
        /* No Bluetooth LE o próprio chip percebe em segundos que a ligação caiu.
         * No clássico, duas pausas com volta provam que calar é normal. A regra só
         * volta quando o PS5 levou um relatório, que podia ser o de soltar. */
        if (queue_missing(s)) stream->until=INT64_MAX;
        else if (word(l,LOW_ENERGY) || q->pauses==PROOF || stream->until==INT64_MAX) stream->until=0;
        before[s]=stream->released;
    }
    legacy_silence(host,now);
    for (int s=0; s<PLAYERS; ++s)
        quiet[s].cut |= !before[s] && legacy_stream[s].released && !always_sends(link_at(host,s));
}

/* ---- Controle no modo errado ---- */

/* Um controle salvo volta a chamar assim que é recusado. O descanso evita
 * conectar e recusar sem parar enquanto ele não muda de modo. */
enum { REST=10000, NOTICE=30000, NO_VIRTUAL_PAD=9 };
static struct { int64_t until, told; uint8_t address[6]; } resting[PLAYERS];

static uint8_t *link_of(const Hid *ctx)
{
    uintptr_t at=(uintptr_t)ctx-(uintptr_t)legacy_host-LINKS-READER;
    return legacy_host && at%LINK_SIZE==0 && at/LINK_SIZE<PLAYERS ? (uint8_t *)ctx-READER : NULL;
}
static int find(const uint8_t *address)
{
    for (int i=0; i<PLAYERS; ++i)
        if (resting[i].until && same(resting[i].address,address)) return i;
    return -1;
}

void radio_accept(const Hid *ctx)
{
    const uint8_t *l=link_of(ctx);
    int i=l ? find(l+ADDRESS) : -1;
    if (i>=0) resting[i].until=0;
}

void radio_refuse(const Hid *ctx, unsigned vid, unsigned pid)
{
    const uint8_t *l=link_of(ctx);
    if (!l) return;
    int64_t now=legacy_ms();
    int i=find(l+ADDRESS), again=i>=0;
    if (!again) {
        i=0;
        for (int k=1; k<PLAYERS; ++k) if (resting[k].until<resting[i].until) i=k;
        os_copy(resting[i].address,l+ADDRESS,6);
    }
    resting[i].until=now+REST;
    /* Avisar uma vez. Na busca pedida pelo dono, repetir de vez em quando. */
    int searching=now<*(const int64_t *)(legacy_host+SEARCH_UNTIL);
    if (again && (!searching || now-resting[i].told<NOTICE)) return;
    resting[i].told=now;
    char name[16];
    os_print(name,sizeof name,"%04x:%04x",vid,pid);
    legacy_notify(legacy_text(NO_VIRTUAL_PAD),name);
}

/* Anúncio BLE: a 3.0.1 ignora quem já tem ligação. Quem está no descanso
 * recebe o mesmo tratamento, e por isso basta não devolver nulo. */
const void *ap_le_again(void *host, const uint8_t *address)
{
    int i=find(address);
    if (i>=0 && legacy_ms()<resting[i].until) return resting+i;
    return legacy_link_by_addr(host,address);
}

/* ---- Descoberta BLE ampliada ---- */

/* A 3.0.1 só pareia BLE com Appearance 0x03C3/0x03C4 ou UUID 0x1812 junto com
 * uma de 5 palavras no nome. Controles BLE modernos anunciam 0x1812 com
 * Appearance 0x03C0 (Generic HID) ou nomes de marca (Flydigi, GuliKit, etc.).
 * Rejeitar teclado/mouse explicitamente; o resto passa por hid_usable(). */
enum { EXT_BAD=1, EXT_GOOD_NAME=2, EXT_GENERIC_HID=4, EXT_HID_UUID=8 };
static struct { int64_t seen; uint8_t addr[6], atype, extra; } ble_ad[AD_COUNT];

static int contains_word(const char *haystack, const char *packed)
{
    for (const char *w=packed; *w; ) {
        int wlen=0;
        while (w[wlen]) ++wlen;
        for (const char *h=haystack; *h; ++h) {
            int i=0;
            while (i<wlen && h[i]==w[i]) ++i;
            if (i==wlen) return 1;
        }
        w+=wlen+1;
    }
    return 0;
}

static int is_bt_hid_uuid128(const uint8_t *u)
{
    static const uint8_t base[16]={0xfb,0x34,0x9b,0x5f,0x80,0x00,0x00,0x80,
                                   0x00,0x10,0x00,0x00,0x12,0x18,0x00,0x00};
    for (int i=0; i<16; ++i) if (u[i]!=base[i]) return 0;
    return 1;
}

static uint8_t scan_ad(const uint8_t *ad, int len)
{
    static const char bad_words[]=
        "keyboard\0keypad\0numpad\0deskpad\0mouse\0kbd\0trackpad\0touchpad\0"
        "presenter\0earbud\0headset\0airpod\0watch\0band\0ring\0scale\0"
        "printer\0stylus\0pencil\0speaker\0remote\0";
    static const char good_words[]=
        "flydigi\0gulikit\0easysmx\0machenike\0mocute\0ipega\0terios\0"
        "backbone\0kishi\0nimbus\0stadia\0luna\0xbox\0wireless\0joy-con\0"
        "pro con\0shanwan\0bm763\0mfi\0dualshock\0dualsense\0hori\0"
        "powera\0moga\0pdp\0victrix\0razer\0steelseries\0logitech\0scuf\0"
        "nomad\0envision\0gamesir\0nova\0tegenaria\0"
        "nacon\0mg-x\0astro\0qanba\0brook\0turtle\0thrustmaster\0hyperkin\0"
        "bigbig\0mobapad\0betop\0dobe\0manba\0vader\0apex\0direwolf\0"
        "cyclone\0tarantula\0kaleid\0kk3\0zen pro\0ultimate\0sn30\0"
        "pro 2\0m30\0arcade\0fight\0pad\0stick\0";
    uint8_t flags=0;
    for (int p=0; p<len; ) {
        int flen=ad[p];
        if (!flen || p+1+flen>len) break;
        uint8_t type=ad[p+1];
        const uint8_t *v=ad+p+2;
        int vlen=flen-1;
        if (type==0x19 && vlen>=2) {
            uint16_t app=(uint16_t)(v[0]|(v[1]<<8));
            if (app==0x03c1 || app==0x03c2) flags|=EXT_BAD;
            else if (app==0x03c0) flags|=EXT_GENERIC_HID;
        } else if ((type==0x06 || type==0x07) && vlen>=16) {
            for (int k=0; k+16<=vlen; k+=16)
                if (is_bt_hid_uuid128(v+k)) flags|=EXT_HID_UUID;
        } else if ((type==0x08 || type==0x09) && vlen>=1) {
            char low[32];
            int n=vlen<31 ? vlen : 31;
            for (int i=0; i<n; ++i) {
                uint8_t c=v[i];
                low[i]=(char)(c>='A' && c<='Z' ? c+32 : c);
            }
            low[n]=0;
            if (contains_word(low,bad_words)) flags|=EXT_BAD;
            if (contains_word(low,good_words)) flags|=EXT_GOOD_NAME;
        }
        p+=1+flen;
    }
    return flags;
}

void ap_le_meta(uint8_t *host, const uint8_t *d, int n)
{
    legacy_le_meta(host,d,n);
    if (!host || !d || n<2 || d[0]!=2) return;
    if (legacy_ms()>=*(const int64_t *)(host+SEARCH_UNTIL)) return;
    int count=d[1], off=2;
    for (int r=0; r<count; ++r) {
        if (off+10>n) return;
        int ad_len=d[off+8];
        if (ad_len>31 || off+10+ad_len>n) return;
        uint8_t ev=d[off], atype=d[off+1];
        const uint8_t *addr=d+off+2, *ad=d+off+9;
        off+=10+ad_len;
        if (atype>1 || (ev!=0 && ev!=1 && ev!=4)) continue;
        int idx=-1;
        for (int i=0; i<AD_COUNT; ++i) {
            uint8_t *e=host+AD_CACHE+i*AD_ENTRY;
            if (e[0] && e[7]==atype && same(e+1,addr)) { idx=i; break; }
        }
        if (idx<0) continue;
        uint8_t *e=host+AD_CACHE+idx*AD_ENTRY;
        int64_t seen=*(const int64_t *)(e+16);
        if (ble_ad[idx].atype!=atype || !same(ble_ad[idx].addr,addr) ||
            seen-ble_ad[idx].seen>5000 || seen<ble_ad[idx].seen) {
            os_copy(ble_ad[idx].addr,addr,6);
            ble_ad[idx].atype=atype;
            ble_ad[idx].extra=0;
        }
        ble_ad[idx].seen=seen;
        ble_ad[idx].extra|=scan_ad(ad,ad_len);
        if (ble_ad[idx].extra & EXT_HID_UUID) e[8]|=1;
        if ((e[8]&2) || (e[8]&5)==5) continue;
        if (!e[9] || !(e[8]&1) || (ble_ad[idx].extra & EXT_BAD)) continue;
        if (!(ble_ad[idx].extra & (EXT_GOOD_NAME|EXT_GENERIC_HID))) continue;
        e[8]|=4;
        uint8_t trigger[12]={2,1,0,atype,0,0,0,0,0,0,0,0xc4};
        os_copy(trigger+4,addr,6);
        legacy_le_meta(host,trigger,sizeof trigger);
    }
}

/* ---- Fallback BLE SMP Secure Connections -> Legacy ---- */

/* Controles BLE 4.0 rejeitam SMP Pairing Request com bit SC (0x08) usando
 * Pairing Failed (0x05) em vez de responder sem SC. Tentar Legacy uma vez
 * antes de derrubar a ligação. */
static struct { int64_t begin; uint8_t used; } smp_legacy_tried[PLAYERS];

void ap_le_frame(uint8_t *host, uint8_t *l, int cid, const uint8_t *d, int n)
{
    enum { SMP_CID=6, SMP_FAILED=5 };
    if (host && l && cid==SMP_CID && d && n>=2 && d[0]==SMP_FAILED &&
        !word(l,ENCRYPTED) && !word(l,CLOSING)) {
        uintptr_t off=(uintptr_t)l-(uintptr_t)link_at(host,0);
        int slot=(off%LINK_SIZE==0 && off/LINK_SIZE<PLAYERS) ? (int)(off/LINK_SIZE) : -1;
        int step=word(l,PAIR_STEP);
        if (slot>=0 && step>=1 && step<=6 && (l[SMP_AUTH]&8) &&
            (!smp_legacy_tried[slot].used || smp_legacy_tried[slot].begin!=begin(l))) {
            smp_legacy_tried[slot].begin=begin(l);
            smp_legacy_tried[slot].used=1;
            legacy_log("le: pad %d: SMP failed (0x%02x) with SC, retrying legacy pairing",
                       slot,d[1]);
            *(int *)(l+PAIR_STEP)=0;
            *(int *)(l+SMP_SC)=0;
            *(int *)(l+0x12a4)=0;
            *(int *)(l+0x12a8)=0;
            *(int *)(l+0x12b0)=0;
            *(int *)(l+0x12b4)=0;
            l[0x12c9]=0;
            int p256=word(host,P256_READY);
            *(int *)(host+P256_READY)=0;
            legacy_smp_step(host,l,legacy_ms());
            *(int *)(host+P256_READY)=p256;
            return;
        }
    }
    legacy_le_frame(host,l,cid,d,n);
}

/* ---- Perfis Bluetooth ampliados ---- */

/* Mantém toda a tabela da 3.0.1 e adiciona controles PS4 licenciados (Nacon
 * 146b/3285, PowerA PS4, Razer, Victrix, Brook, HORI, Qanba) e revisões Xbox. */
const void *ap_profile_find(int vid, int pid)
{
    const void *p=legacy_profile_find(vid,pid);
    if (p) return p;
    if (known_ds4((unsigned)vid,(unsigned)pid)) return legacy_profiles[PROFILE_DS4];
    if (known_xbox_bt((unsigned)vid,(unsigned)pid)) return legacy_profiles[PROFILE_XBOX];
    return NULL;
}

/* ---- DualShock 4 e Switch Pro ---- */

/* Captura respostas HIDP DATA/Feature (0xa3) de calibração Sony (0x05 de 41 B
 * com CRC-32 para DS4/DualSense, ou 0x02 de 37 B no DS4) no canal L2CAP de
 * controle, inclusive divididas em mais de um pacote ACL. A 3.0.1 ignora tudo
 * nesse canal exceto 0x15. */
static struct {
    int64_t begin;
    uint8_t buf[48], want, got;
} ds4_cal_rx[PLAYERS];
static struct {
    int64_t begin;
    Factory f;
} bt_cal[PLAYERS];

int radio_bt_factory(int slot, Factory *out)
{
    if (!legacy_host || !in_range(slot) || !out) return 0;
    const uint8_t *l=link_at(legacy_host,slot);
    if (!bt_cal[slot].f.source || bt_cal[slot].begin!=begin(l)) return 0;
    *out=bt_cal[slot].f;
    return 1;
}

void radio_bt_acl(const uint8_t *d, int n)
{
    enum { OPEN=3 };
    if (!legacy_host || !d || n<5) return;
    int handle=(d[0]|(d[1]<<8))&0xfff, pb=(d[1]>>4)&3;
    int acl_len=d[2]|(d[3]<<8);
    if (acl_len<=0 || acl_len>n-4) return;
    for (int s=0; s<PLAYERS; ++s) {
        const uint8_t *l=link_at(legacy_host,s);
        int64_t k=kind(l);
        if (!word(l,0) || !word(l,CONNECTED) || word(l,LOW_ENERGY) ||
            word(l,HANDLE)!=handle || (k!=PROFILE_DS4 && k!=PROFILE_DS5) ||
            word(l,CONTROL_STATE)!=OPEN) continue;
        int ds5=k==PROFILE_DS5;
        int64_t started=begin(l);
        if (pb==2) {
            ds4_cal_rx[s].want=ds4_cal_rx[s].got=0;
            if (acl_len<6) return;
            int l2_len=d[4]|(d[5]<<8), cid=d[6]|(d[7]<<8);
            if (cid!=word(l,CONTROL_LOCAL) || d[8]!=0xa3) return;
            if (!((l2_len==42 && d[9]==0x05) || (!ds5 && l2_len==38 && d[9]==0x02))) return;
            int take=acl_len-4;
            if (take>l2_len) take=l2_len;
            os_copy(ds4_cal_rx[s].buf,d+8,(size_t)take);
            ds4_cal_rx[s].want=(uint8_t)l2_len;
            ds4_cal_rx[s].got=(uint8_t)take;
            ds4_cal_rx[s].begin=started;
        } else if (pb==1) {
            if (!ds4_cal_rx[s].want || ds4_cal_rx[s].begin!=started) return;
            int take=ds4_cal_rx[s].want-ds4_cal_rx[s].got;
            if (acl_len<take) take=acl_len;
            os_copy(ds4_cal_rx[s].buf+ds4_cal_rx[s].got,d+4,(size_t)take);
            ds4_cal_rx[s].got=(uint8_t)(ds4_cal_rx[s].got+take);
        } else return;
        if (ds4_cal_rx[s].want && ds4_cal_rx[s].got==ds4_cal_rx[s].want) {
            int got=ds4_cal_rx[s].got;
            ds4_cal_rx[s].want=ds4_cal_rx[s].got=0;
            Factory f={0};
            int usb_layout=!ds5 && ds4_cal_rx[s].buf[1]==0x02;
            int src=ds5 ? SOURCE_DS5 : SOURCE_DS4;
            if (sony_factory(&f,src,usb_layout,ds4_cal_rx[s].buf+1,got-1)) {
                bt_cal[s].begin=started;
                bt_cal[s].f=f;
                if (profiles[s].active && !profiles[s].id.usb && !profiles[s].factory.source)
                    profiles[s].factory=f;
            }
        }
        return;
    }
}

/* O DualShock 4 e o DualSense começam no relatório básico, sem giroscópio nem
 * painel de toque. Pedir o relatório de recurso 0x05 pelo canal de controle
 * ativa o modo completo e devolve a calibração de fábrica da IMU (41 B + CRC).
 * No DS4, envia apenas 0x05 na 1ª tentativa para respeitar uma transação HIDP
 * por vez no canal de controle; só envia 0x02 120 ms depois se FULL continuar 0
 * (clones que só respondem a 0x02).
 * Para Switch Pro / Joy-Con, após o init_tick, pedir em sequência as quatro
 * calibrações SPI: fábrica IMU (0x6020), fábrica analógicos (0x603d),
 * usuário analógicos (0x8010) e usuário IMU (0x8026). */
static struct { int64_t begin, sent; uint8_t stage; } switch_cal_bt[PLAYERS];
static struct { int64_t begin; uint8_t sent; } ds4_fb02[PLAYERS];

void ap_bt_init(void *host, uint8_t *l, int64_t now)
{
    enum { OPEN=3, GET_FEATURE=0x43, INIT_TIME=0x11e8, DS4_FB02_DELAY=60, SPI_DELAY=120, SPI_STEP=80 };
    static const struct { uint16_t addr; uint8_t len; } sw_spi[4]={
        {0x6020,0x18}, {0x603d,0x12}, {0x8010,0x16}, {0x8026,0x1a}
    };
    int step=word(l,STEP);
    legacy_init_tick(host,l,now);
    int64_t k=kind(l);
    if (k==PROFILE_DS4 && !word(l,FULL) && word(l,CONTROL_STATE)==OPEN) {
        if (!step && word(l,STEP)==1) {
            int tries=word(l,TRIES);
            if (!tries) {
                const uint8_t ask5[2]={GET_FEATURE,5};
                legacy_l2_send(host,l,word(l,CONTROL),ask5,sizeof ask5);
            } else if (tries<4) {
                const uint8_t ask[2]={GET_FEATURE,tries&1 ? 5 : 2};
                legacy_l2_send(host,l,word(l,CONTROL),ask,sizeof ask);
            }
            return;
        }
        /* init_tick encerra try 0 aos +60 ms (STEP=-1, TRIES=1, INIT_TIME=t+60);
         * +60 ms depois (= 120 ms após 0x05), se FULL ainda for 0, tenta 0x02. */
        if (word(l,STEP)==-1 && word(l,TRIES)==1 &&
            now-*(const int64_t *)(l+INIT_TIME)>=DS4_FB02_DELAY) {
            uintptr_t off=(uintptr_t)l-(uintptr_t)link_at(host,0);
            if (off%LINK_SIZE==0 && off/LINK_SIZE<PLAYERS) {
                int slot=(int)(off/LINK_SIZE);
                int64_t started=begin(l);
                if (!ds4_fb02[slot].sent || ds4_fb02[slot].begin!=started) {
                    const uint8_t ask2[2]={GET_FEATURE,2};
                    ds4_fb02[slot].begin=started;
                    ds4_fb02[slot].sent=1;
                    legacy_l2_send(host,l,word(l,CONTROL),ask2,sizeof ask2);
                }
            }
        }
        return;
    }
    if (k==PROFILE_DS5 && !step && word(l,STEP)==1 && !word(l,FULL) &&
        word(l,CONTROL_STATE)==OPEN) {
        const uint8_t ask5[2]={GET_FEATURE,5};
        legacy_l2_send(host,l,word(l,CONTROL),ask5,sizeof ask5);
        return;
    }
    if (k==PROFILE_SWITCH && word(l,INIT_DONE) && word(l,INTERRUPT_STATE)==OPEN &&
        word(l,INTERRUPT)) {
        uintptr_t off=(uintptr_t)l-(uintptr_t)link_at(host,0);
        if (off%LINK_SIZE!=0 || off/LINK_SIZE>=PLAYERS) return;
        int slot=(int)(off/LINK_SIZE);
        int64_t started=begin(l);
        if (switch_cal_bt[slot].begin!=started) {
            switch_cal_bt[slot].begin=started;
            switch_cal_bt[slot].sent=0;
            switch_cal_bt[slot].stage=0;
        }
        int st=switch_cal_bt[slot].stage;
        if (st>=4) return;
        int64_t ref=st ? switch_cal_bt[slot].sent : *(const int64_t *)(l+INIT_TIME);
        if (now-ref<(st ? SPI_STEP : SPI_DELAY)) return;
        uint8_t ask[17]={0xa2,0x01,0,0,1,0x40,0x40,0,1,0x40,0x40,0x10,
                         (uint8_t)(sw_spi[st].addr&0xff),(uint8_t)(sw_spi[st].addr>>8),0,0,
                         sw_spi[st].len};
        ask[2]=l[READER]++ & 0xf;
        if (legacy_l2_send(host,l,word(l,INTERRUPT),ask,sizeof ask)) {
            switch_cal_bt[slot].sent=now;
            switch_cal_bt[slot].stage=(uint8_t)(st+1);
        }
    }
}

/* O mesmo controle chamou de novo. A 3.0.1 esquece a ligação velha sem avisar
 * o chip, que a mantém aberta por segundos junto com a nova. Só fechar quando
 * nenhum evento escapou desde que ela começou. Do contrário o número pode já
 * ser de um controle do PS5. */
void *ap_link_again(void *host, const uint8_t *address)
{
    enum { DISCONNECT=0x406, REMOTE_LEFT=0x13, SONY=0x54c, DUALSENSE=0xce6, EDGE=0xdf2 };
    uint8_t *l=legacy_link_by_addr(host,address);
    if (!l || !word(l,CONNECTED) || word(l,CLOSING) || word(l,LOW_ENERGY) ||
        (half(l,VENDOR)==SONY && (half(l,PRODUCT)==DUALSENSE || half(l,PRODUCT)==EDGE))) return l;
    const Quiet *q=&quiet[(l-link_at(host,0))/LINK_SIZE];
    if (q->away || q->begin!=begin(l)) return l;
    const uint8_t close[3]={(uint8_t)l[HANDLE],l[HANDLE+1]&0xf,REMOTE_LEFT};
    const Transport301 *t=host;
    t->calls->command(t->device,DISCONNECT,close,sizeof close);
    return l;
}

/* ---- Proteção experimental do BT interno compartilhado (1286:2059) ---- */

/* No chip interno do PS5, cancelar transferências Bulk IN no endpoint 0x81
 * com USB_FS_STOP pode derrubar o pipe ACL do console, e armar leituras em
 * 0x81 sem nenhum controle BT ativo no AnyPad disputa pacotes do DualSense
 * à toa. Só armar 40..59 quando houver ligação BT ativa do AnyPad e nunca
 * chamar USB_FS_STOP em 0x81 no modo compartilhado. */
static int bt_link_active(void)
{
    if (!legacy_host) return 0;
    for (int s=0; s<PLAYERS; ++s)
        if (word(link_at(legacy_host,s),0)) return 1;
    return 0;
}
static int bt_data_armed(const uint8_t *usb)
{
    enum { ACTIVE=0x11708, EVENT_READS=40, DATA_READS=20 };
    for (int i=0; i<DATA_READS; ++i)
        if (usb[ACTIVE+EVENT_READS+i]) return 1;
    return 0;
}
void ap_bt_stop(void *usb, int base, int count)
{
    enum { EVENT_READS=40 };
    if (legacy_shared && base>=EVENT_READS) return;
    legacy_bt_stop(usb,base,count);
}
int ap_bt_start(void *usb, int xfer, int len)
{
    enum { EVENT_READS=40, DATA_END=60 };
    if (legacy_shared && xfer>=EVENT_READS && xfer<DATA_END) {
        if (!bt_link_active()) return 0;
        if (!bt_data_armed((const uint8_t *)usb)) queue_data_armed();
    }
    return legacy_bt_start(usb,xfer,len);
}

/* A janela de troca de perfil (0x281d75, 9 s) da 3.0.1 abortava quando a
 * busca BLE passiva por controles salvos estava ligada (host+0x725c != 0)
 * ou quando quem assumiu o perfil foi um controle USB (sem ligação BT ativa,
 * bt_state == 0). Desbloquear ambos sem interferir na busca manual do dono. */
static int any_active_vpad(void)
{
    for (int s=0; s<PLAYERS; ++s)
        if (legacy_slots[s].status==3) return 1;
    return 0;
}
void ap_profile_switch(const char *line, int64_t now)
{
    enum { SCANNING=0x725c };
    int saved=0;
    int mask=legacy_host && now>=*(const int64_t *)(legacy_host+SEARCH_UNTIL);
    if (mask) {
        saved=*(int *)(legacy_host+SCANNING);
        *(int *)(legacy_host+SCANNING)=0;
    }
    legacy_profile_switch(line,now);
    if (mask) *(int *)(legacy_host+SCANNING)=saved;
}
int ap_switch_bt_state(void *host)
{
    int st=legacy_bt_state(host);
    if (!st && any_active_vpad()) return 1;
    return st;
}

/* Só entrar no modo ocioso (0 leituras de evento no chip) quando não houver
 * nenhum controle pareado salvo no AnyPad. Se existir DS4/KNUP salvo, manter
 * as leituras de evento ativas (e 0 ACL em 0x81 via ap_bt_start) para que o
 * controle reconecte sozinho ao apertar Home, sem bloquear o DualSense. */
int ap_bt_idle_ok(const uint8_t *host)
{
    return host && word(host,SAVED_COUNT)==0;
}

/* No modo DS4 (legacy_mode==1) ou janela (3), a 3.0.1 fazia ioctl
 * USB_GET_DEV_STATS a ~1000 Hz, disputando o lock USB do PS5 e gerando
 * travadas de 4–6 ms (~40x/min). Consultar a cada 8 ms (125 Hz) elimina ~88%
 * dos ioctls mantendo a detecção do DualSense praticamente instantânea. */
static int64_t stats_last;
static int stats_mode;
void ap_bt_stats(void *usb, int64_t now)
{
    enum { STATS_MS=8 };
    int m=legacy_mode;
    if (m!=stats_mode || !stats_last || now<stats_last || now-stats_last>=STATS_MS) {
        stats_mode=m;
        stats_last=now;
        legacy_bt_stats(usb,now);
    }
}

/* Com controle USB ativo, select() só monitora o fd do BT; limitar a espera a
 * 250 us reduz em 4x o atraso médio de USB sem alterar a resposta do BT. */
int ap_bt_wait(int64_t us)
{
    if (us>250) {
        for (int i=0; i<PLAYERS; ++i)
            if (legacy_usb_devices[i][0]==1) { us=250; break; }
    }
    return legacy_bt_wait(us);
}

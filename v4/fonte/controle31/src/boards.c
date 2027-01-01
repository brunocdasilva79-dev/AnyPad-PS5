/* SPDX-License-Identifier: GPL-3.0-or-later
 * Leitura do cabo e placas com mais de um jogador no mesmo USB.
 *
 * Nenhuma decisão daqui usa VID ou PID. Só valem os descritores enviados
 * pelo aparelho e o tamanho de pacote que ele declara.
 */
#include "profile.h"

enum { TRANSFERS = 8, REPORT_MAX = 1024, NORM_MAX = 2048, READ_MAX = 128, PIECE_WAIT = 100000, MAX_HID = 16 };

/* Um registro por aparelho USB aberto. As primeiras "lanes" posições têm
 * leitura própria. As seguintes dividem a leitura de uma delas e se
 * distinguem pelo número do relatório. */
typedef struct {
    uint8_t lanes, seats;
    uint8_t lane[PLAYERS];        /* leitura usada por este jogador */
    uint8_t reports[PLAYERS][32]; /* conjunto de números de relatório dele */
    uint8_t stick[PLAYERS];       /* o XInput declarou controle de fliperama */
    uint8_t ask[TRANSFERS];       /* quanto pedir em cada leitura */
    uint8_t split[PLAYERS];       /* pacote, quando o relatório vem em pedaços */
    uint16_t got[PLAYERS];        /* bytes já recebidos do relatório atual */
    int64_t piece[PLAYERS];       /* chegada do último pedaço */
    uint32_t down[PLAYERS];       /* botões segurados na última leitura */
    int64_t pressed[PLAYERS];     /* começo do último aperto */
} Board;

static Board boards[PLAYERS];
static uint8_t report[PLAYERS][REPORT_MAX], filtered[REPORT_MAX], normalized[NORM_MAX];
static int report_size[PLAYERS];
static uint8_t pieces[PLAYERS][PLAYERS][READ_MAX];
static uint8_t declared[PLAYERS];
static uint8_t single;            /* segunda tentativa, só com o primeiro jogador */
static struct {
    uint16_t vid, pid;
    int count;
    uint8_t iface[MAX_HID], in[MAX_HID], out[MAX_HID];
    uint16_t in_size[MAX_HID], out_size[MAX_HID];
} hid_scan;

static Hid *reader(uint8_t *device, int seat)
{
    return (Hid *)(seat_at(device,seat) + 0x54);
}

/* Registro do aparelho dono deste endereço. O jogador é -1 no cabeçalho.
 * Leitores Bluetooth ficam fora dessa área e devolvem NULL. */
static Board *board_of(const void *p, int *seat)
{
    uintptr_t at=(uintptr_t)p, first=(uintptr_t)legacy_usb_devices;
    if (at<first || at>=first+sizeof legacy_usb_devices) return NULL;
    unsigned offset=(unsigned)(at-first), size=sizeof legacy_usb_devices[0];
    if (seat) *seat=offset%size<HEAD ? -1 : (int)((offset%size-HEAD)/SEAT);
    return &boards[offset/size];
}

/* ---- Tamanho de cada leitura ----
 * Uma leitura termina com um pacote menor que o máximo do endpoint ou quando
 * chega tudo o que foi pedido. Pedir sempre 128 bytes junta 16 relatórios de
 * uma placa que manda 8 bytes em pacotes de 8, e só o primeiro era lido.
 * Pedir um relatório, arredondado para pacotes inteiros, entrega cada um. */

/* Tamanho do relatório com este número, contando o próprio número. */
static uint32_t report_bytes(uint8_t *d, int lane, int id)
{
    const HidBase *g=&reader(d,lane)->base;
    return g->bytes[id] ? g->bytes[id]+!!g->ids : 0;
}

/* Quando um relatório menor que o maior também enche os seus pacotes, nada
 * avisa que ele acabou e a leitura ficaria esperando o próximo. Nesse caso,
 * pedir um pacote por vez e juntar os pedaços em ap_usb_report. */
static uint32_t read_size(Board *b, uint8_t *d, int lane, uint32_t packet)
{
    uint32_t largest=0, full=0;
    for (int id=0; id<256; ++id) {
        uint32_t n=report_bytes(d,lane,id);
        if (n>largest) largest=n;
        if (n && !(n%packet) && (!full || n<full)) full=n;
    }
    uint32_t want=(largest+packet-1)/packet*packet;
    /* Pedir menos cortaria o fim. O último pacote é menor e ainda cabe. */
    if (want>READ_MAX) want=READ_MAX;
    b->split[lane]=full && full<want ? (uint8_t)packet : 0;
    return b->split[lane] ? packet : want;
}

static void deliver(Board *b, uint8_t *d, int lane)
{
    int n=b->got[lane];
    b->got[lane]=0;
    legacy_usb_report(d,(int)(b-boards),lane,pieces[b-boards][lane],n<READ_MAX ? n : READ_MAX);
}

/* Antes da primeira leitura, a base deixa no tamanho o pacote do endpoint. */
int ap_usb_first(uint8_t *d, unsigned transfer, uint32_t size)
{
    Board *b=board_of(d,NULL);
    if (b && transfer<TRANSFERS) {
        uint32_t packet, want=0;
        __builtin_memcpy(&packet,d+0x1a8+4*transfer,4);
        b->ask[transfer]=0;
        if (packet && packet<=READ_MAX) {
            for (int i=0; i<b->lanes && d[3]==USB_HID; ++i)
                if (seat_at(d,i)[2]==transfer) want=read_size(b,d,i,packet);
            b->ask[transfer]=(uint8_t)(want ? want : packet);
        }
    }
    return ap_usb_next(d,transfer,size);
}

int ap_usb_next(uint8_t *d, unsigned transfer, uint32_t size)
{
    Board *b=board_of(d,NULL);
    if (b && transfer<TRANSFERS) {
        uint32_t error, last;
        __builtin_memcpy(&error,d+0x48+0x28*transfer,4);
        __builtin_memcpy(&last,d+0x1a8+4*transfer,4);
        for (int i=0; i<b->lanes; ++i) {
            if (!b->got[i] || seat_at(d,i)[2]!=transfer) continue;
            /* Um pacote vazio encerra o relatório. Um erro estraga os pedaços. */
            if (error) b->got[i]=0;
            else if (!last) deliver(b,d,i);
        }
        if (b->ask[transfer]) size=b->ask[transfer];
    }
    return legacy_usb_start(d,transfer,size);
}

/* Cada leitura terminada. Só junta pedaços quando read_size pediu assim. */
void ap_usb_report(uint8_t *d, int index, int lane, const uint8_t *data, int n)
{
    Board *b=board_of(d,NULL);
    if (!b || !in_range(lane) || !b->split[lane]) {
        legacy_usb_report(d,index,lane,data,n);
        return;
    }
    int64_t t=legacy_now();
    /* Um relatório que parou no meio não pode se misturar com o seguinte. */
    if (t-b->piece[lane]>PIECE_WAIT) b->got[lane]=0;
    b->piece[lane]=t;
    uint8_t *whole=pieces[b-boards][lane];
    int at=b->got[lane];
    for (int i=0; i<n && at+i<READ_MAX; ++i) whole[at+i]=data[i];
    b->got[lane]=(uint16_t)(at+n);
    int id=reader(d,lane)->base.ids ? whole[0] : 0;
    if (n==b->split[lane] && b->got[lane]<report_bytes(d,lane,id)) return;
    deliver(b,d,lane);
}

/* ---- Descoberta ---- */

/* O XInput descreve cada controle em uma interface FF/5D/01. O descritor
 * próprio 0x21 traz o tipo: 3 e 0x13 são controles de fliperama. */
static void scan_hid_ifaces(const uint8_t *device, const uint8_t *config, int n)
{
    int count=0, fresh=0;
    uint8_t iface=0, in=0, out=0;
    uint16_t in_size=0, out_size=0;
    for (int at=0;;) {
        int end=at+2>n || config[at]<2 || at+config[at]>n;
        const uint8_t *d=config+at;
        if (end || (d[1]==4 && d[0]>=9)) {
            if (fresh && in && count<MAX_HID) {
                hid_scan.iface[count]=iface;
                hid_scan.in[count]=in;
                hid_scan.out[count]=out;
                hid_scan.in_size[count]=in_size ? in_size : 64;
                hid_scan.out_size[count]=out_size ? out_size : 64;
                ++count;
            }
            if (end) break;
            int boot_km=d[6]==1 && (d[7]==1 || d[7]==2);
            fresh=d[5]==3 && !d[3] && !boot_km;
            iface=d[2];
            in=out=0;
            in_size=out_size=0;
        } else if (fresh && d[1]==5 && d[0]>=7 && (d[3]&3)==3) {
            uint16_t size=(uint16_t)le16(d+4) & 0x7ff;
            if (size>READ_MAX) size=READ_MAX;
            if ((d[2]&0x80) && !in) { in=d[2]; in_size=size; }
            else if (!(d[2]&0x80) && !out) { out=d[2]; out_size=size; }
        }
        at+=d[0];
    }
    hid_scan.vid=(uint16_t)le16(device+8);
    hid_scan.pid=(uint16_t)le16(device+10);
    hid_scan.count=count;
}

static void pick_single(Match *m, int proto, int idx)
{
    m->protocol=proto;
    m->iface=m->ifaces[0]=hid_scan.iface[idx];
    m->in=m->ins[0]=hid_scan.in[idx];
    m->out=m->outs[0]=hid_scan.out[idx];
    m->in_size=m->in_sizes[0]=hid_scan.in_size[idx];
    m->out_size=m->out_sizes[0]=hid_scan.out_size[idx];
    m->count=1;
    m->hid=0;
}

/* Em controles PS4 com mais de uma interface HID (ex.: Nacon Pro 2 / Razer /
 * Astro com interface de headset ou config de 8 B antes do controle), escolher
 * a interface de 64 bytes com entrada e saída. */
static int best_ds4_iface(void)
{
    int best=0, score=-1;
    for (int i=0; i<hid_scan.count; ++i) {
        int s=(hid_scan.in_size[i]>=64 ? 4 : 0) + (hid_scan.out[i] ? 2 : 0) +
              (hid_scan.in_size[i]>=32 ? 1 : 0);
        if (s>score) { score=s; best=i; }
    }
    return best;
}

int ap_usb_match(const uint8_t *device, const uint8_t *config, int n, Match *m)
{
    for (int i=0; i<PLAYERS; ++i) declared[i]=0;
    hid_scan.count=0;
    int ok=legacy_usb_match(device,config,n,m);
    if (!ok) return 0;
    unsigned vid=(uint16_t)le16(device+8), pid=(uint16_t)le16(device+10);
    if (m->protocol==USB_DS4) {
        scan_hid_ifaces(device,config,n);
        if (hid_scan.count>1 && (!m->out || m->in_size<64)) {
            int best=best_ds4_iface();
            if (hid_scan.iface[best]!=m->iface) pick_single(m,USB_DS4,best);
        }
        return ok;
    }
    if (m->protocol==USB_HID) {
        /* A 3.0.1 guarda no máximo 4 interfaces HID. Guardar todas (até 16)
         * para alcançar gamepads atrás de interfaces de áudio/mídia/vendor
         * e promover controles DS4/Switch/Hori mais novos. */
        scan_hid_ifaces(device,config,n);
        if (hid_scan.count>0) {
            if (known_ds4(vid,pid) || known_ds5_usb(vid,pid)) {
                pick_single(m,USB_DS4,best_ds4_iface());
                return ok;
            }
            if (known_switch_usb(vid,pid)) {
                for (int i=0; i<hid_scan.count; ++i) {
                    if (hid_scan.out[i]) { pick_single(m,USB_SWITCH,i); return ok; }
                }
            }
            if (known_hori_switch(vid,pid)) {
                pick_single(m,USB_HORI,0);
                return ok;
            }
        }
        return ok;
    }
    if (m->protocol!=USB_XINPUT) return ok;
    int count=0, fresh=0;
    uint8_t iface=0, in=0, out=0, kind=0;
    uint16_t in_size=0, out_size=0;
    for (int at=0;;) {
        int end=at+2>n || config[at]<2 || at+config[at]>n;
        const uint8_t *d=config+at;
        if (end || (d[1]==4 && d[0]>=9)) {
            if (fresh && in && count<PLAYERS) {
                m->ifaces[count]=iface;
                m->ins[count]=in;
                m->outs[count]=out;
                m->in_sizes[count]=in_size ? in_size : 32;
                m->out_sizes[count]=out_size ? out_size : 32;
                declared[count++]=kind;
            }
            if (end) break;
            /* Uma variação da mesma interface (d[3]) não é outro controle. */
            fresh=d[5]==0xff && d[6]==0x5d && d[7]==1 && !d[3];
            iface=d[2];
            in=out=kind=0;
            in_size=out_size=0;
        } else if (fresh && d[1]==0x21 && d[0]>=5) kind=d[4];
        else if (fresh && d[1]==5 && d[0]>=7 && (d[3]&3)==3) {
            uint16_t size=(uint16_t)le16(d+4) & 0x7ff;
            if (size>READ_MAX) size=READ_MAX;
            if ((d[2]&0x80) && !in) { in=d[2]; in_size=size; }
            else if (!(d[2]&0x80) && !out) { out=d[2]; out_size=size; }
        }
        at+=d[0];
    }
    /* Conferir com a escolha original antes de aumentar a contagem. */
    if (count>1 && m->ifaces[0]==m->iface && m->ins[0]==m->in) m->count=count;
    else {
        m->ifaces[0]=m->iface; m->ins[0]=m->in; m->outs[0]=m->out;
        m->in_sizes[0]=m->in_size; m->out_sizes[0]=m->out_size;
        m->count=1;
    }
    return ok;
}

static void add_report(int lane, const uint8_t *d, int n)
{
    report_size[lane]=0;
    if (!d || n<1 || n>REPORT_MAX) return;
    for (int i=0; i<n; ++i) report[lane][i]=d[i];
    report_size[lane]=n;
}

/* O leitor original usa a primeira interface HID que serve. Guardar o que ela
 * descreveu evita pedir o mesmo descritor de novo ao aparelho. */
void board_report(const Hid *ctx, const uint8_t *d, int n)
{
    int seat;
    if (board_of(ctx,&seat) && !seat) add_report(0,d,n);
}

/* Prepara um leitor em que os relatórios de outros jogadores são constantes,
 * o que preserva a posição de cada bit. */
static int read_only(Hid *ctx, const uint8_t *d, int n, const uint8_t ids[32], int except,
                     unsigned vid, unsigned pid)
{
    if (!hid_only(filtered,d,n,ids,except)) return 0;
    int nn=hid_normalize(normalized,sizeof normalized,filtered,n);
    if (!legacy_setup(ctx,nn ? normalized : filtered,nn ? nn : n,vid,pid,"/data/anypad/maps"))
        return 0;
    hid_attach(ctx,vid,pid,filtered,n);
    return 1;
}

int ap_usb_hid(int fd, const uint8_t *device, Match *m, Hid *ctx)
{
    static const uint8_t nobody[32];
    Match all=*m;
    Board *b=board_of(ctx,NULL);
    unsigned vid=(uint16_t)le16(device+8), pid=(uint16_t)le16(device+10);
    int has_scan=hid_scan.count>0 && hid_scan.vid==vid && hid_scan.pid==pid;
    report_size[0]=0;
    int ok=legacy_usb_hid(fd,device,m,ctx);
    if (!ok && has_scan && hid_scan.count>PLAYERS) {
        /* As 4 primeiras interfaces HID não eram gamepad: sondar da 5ª em diante. */
        for (int base=PLAYERS; !ok && base<hid_scan.count; base+=PLAYERS) {
            Match batch=*m;
            int cnt=hid_scan.count-base;
            if (cnt>PLAYERS) cnt=PLAYERS;
            batch.hid=(uint8_t)cnt;
            for (int k=0; k<cnt; ++k) {
                batch.ifaces[k]=hid_scan.iface[base+k];
                batch.ins[k]=hid_scan.in[base+k];
                batch.outs[k]=hid_scan.out[base+k];
                batch.in_sizes[k]=hid_scan.in_size[base+k];
                batch.out_sizes[k]=hid_scan.out_size[base+k];
            }
            report_size[0]=0;
            ok=legacy_usb_hid(fd,device,&batch,ctx);
            if (ok) *m=batch;
        }
    }
    if (!ok && has_scan) {
        /* Fallback para descritores HID > 512 B ou compostos (ex.: Gamepad +
         * teclas macro Keyboard no Scuf Envision / GameSir). Exige hid_seats>=1,
         * mantendo teclados e mouses puros 100% recusados. */
        for (int i=0; i<hid_scan.count; ++i) {
            if (!hid_scan.in[i]) continue;
            int n=legacy_control(fd,0x81,6,0x2200,hid_scan.iface[i],report[0],REPORT_MAX);
            uint8_t seats[PLAYERS][32];
            int sc=(n>=6 && n<=REPORT_MAX) ? hid_seats(report[0],n,seats) : 0;
            if (sc<1) continue;
            uint8_t keep[32]={0};
            for (int s=0; s<sc; ++s)
                for (int j=0; j<32; ++j) keep[j]|=seats[s][j];
            hid_consumer_ids(report[0],n,keep);
            int parsed=read_only(ctx,report[0],n,keep,0,vid,pid);
            if (!parsed) parsed=read_only(ctx,report[0],n,nobody,1,vid,pid);
            if (parsed && hid_usable(ctx)) {
                legacy_control(fd,0x21,10,0,hid_scan.iface[i],NULL,0);
                for (int k=0; k<n; ++k) report[0][k]=filtered[k];
                report_size[0]=n;
                m->iface=m->ifaces[0]=hid_scan.iface[i];
                m->in=m->ins[0]=hid_scan.in[i];
                m->out=m->outs[0]=hid_scan.out[i];
                m->in_size=m->in_sizes[0]=hid_scan.in_size[i];
                m->out_size=m->out_sizes[0]=hid_scan.out_size[i];
                m->count=1;
                ok=1;
                break;
            }
            os_fill(ctx,0,sizeof *ctx);
            report_size[0]=0;
        }
    }
    if (!ok || !b) return ok;
    uint8_t *d=legacy_usb_devices[b-boards];
    b->lanes=b->seats=1;
    if (single || !report_size[0]) return ok;

    /* Uma interface HID para cada jogador. As recusadas antes da escolhida
     * já foram examinadas pelo leitor original. */
    int lanes=1;
    if (has_scan) {
        int chosen=0;
        while (chosen<hid_scan.count && hid_scan.iface[chosen]!=m->iface) ++chosen;
        for (int i=chosen+1; i<hid_scan.count && lanes<PLAYERS; ++i) {
            uint8_t *text=report[lanes];
            int n=legacy_control(fd,0x81,6,0x2200,hid_scan.iface[i],text,REPORT_MAX);
            uint8_t seats[PLAYERS][32];
            if (n<6 || n>REPORT_MAX || !hid_scan.in[i] || hid_seats(text,n,seats)<1 ||
                !read_only(reader(d,lanes),text,n,nobody,1,vid,pid)) continue;
            legacy_control(fd,0x21,10,0,hid_scan.iface[i],NULL,0);
            report_size[lanes]=n;
            m->ifaces[lanes]=hid_scan.iface[i];
            m->ins[lanes]=hid_scan.in[i];
            m->outs[lanes]=hid_scan.out[i];
            m->in_sizes[lanes]=hid_scan.in_size[i];
            m->out_sizes[lanes]=hid_scan.out_size[i];
            b->lane[lanes]=(uint8_t)lanes;
            ++lanes;
        }
    } else {
        int chosen=0;
        while (chosen<PLAYERS && all.ifaces[chosen]!=m->iface) ++chosen;
        for (int i=chosen+1; i<PLAYERS && i<all.hid && lanes<PLAYERS; ++i) {
            uint8_t *text=report[lanes];
            int n=legacy_control(fd,0x81,6,0x2200,all.ifaces[i],text,REPORT_MAX);
            uint8_t seats[PLAYERS][32];
            if (n<6 || n>REPORT_MAX || !all.ins[i] || hid_seats(text,n,seats)<1 ||
                !read_only(reader(d,lanes),text,n,nobody,1,vid,pid)) continue;
            legacy_control(fd,0x21,10,0,all.ifaces[i],NULL,0);
            report_size[lanes]=n;
            m->ifaces[lanes]=all.ifaces[i];
            m->ins[lanes]=all.ins[i];
            m->outs[lanes]=all.outs[i];
            m->in_sizes[lanes]=all.in_sizes[i];
            m->out_sizes[lanes]=all.out_sizes[i];
            b->lane[lanes]=(uint8_t)lanes;
            ++lanes;
        }
    }

    /* Vários joysticks na mesma interface, cada um com seu número de relatório. */
    int next=lanes;
    for (int i=0; i<lanes; ++i) {
        uint8_t seats[PLAYERS][32], others[32]={0};
        int n=report_size[i], count=hid_seats(report[i],n,seats), first=next;
        for (int k=1; k<count && next<PLAYERS; ++k) {
            if (!read_only(reader(d,next),report[i],n,seats[k],0,vid,pid)) continue;
            b->lane[next]=(uint8_t)i;
            for (int j=0; j<32; ++j) {
                b->reports[next][j]=seats[k][j];
                others[j]|=seats[k][j];
            }
            ++next;
        }
        /* O primeiro fica com todo o resto, como um Home em outro número. */
        if (next>first && !read_only(reader(d,i),report[i],n,others,1,vid,pid))
            read_only(reader(d,i),report[i],n,nobody,1,vid,pid);
    }
    m->count=lanes;
    b->lanes=(uint8_t)lanes;
    b->seats=(uint8_t)next;
    if (next>1) legacy_log("usb pad: %04x:%04x has %d players on one cable",vid,pid,next);
    return ok;
}

/* Alguns aparelhos de terceiros só mandam botões depois deste pedido, que o
 * Windows e o Linux fazem ao abrir um controle de Xbox 360. Quem não o conhece
 * recusa na hora, e a resposta não importa. */
static void ask_to_start(int fd, const uint8_t *device)
{
    enum { MODEL=6, LATE=500 };
    static uint32_t silent;           /* modelo que deixou o sistema esperando */
    uint8_t answer[20];
    uint32_t model;
    __builtin_memcpy(&model,device+MODEL,4);
    if (model==silent) return;
    int64_t t=legacy_now();
    int got=legacy_control(fd,0xc1,1,0x100,0,answer,sizeof answer);
    int ms=(int)((legacy_now()-t)/1000);
    if (got<0 && ms>=LATE) silent=model;
    legacy_log("usb-pad: start request answered %d in %d ms",got,ms);
}

/* Clones DualShock 3 USB (ShanWan/Gasia) ficam mudos só com SET_REPORT 0xF4
 * da 3.0.1 e precisam de GET_REPORT Feature 0xF2/0xF5 para começar a mandar. */
static void wake_ds3(int fd, const uint8_t *device)
{
    enum { MODEL=6, LATE=500 };
    static uint32_t silent;
    uint8_t buf[17];
    uint32_t model;
    __builtin_memcpy(&model,device+MODEL,4);
    if (model==silent) return;
    int64_t t=legacy_now();
    int got=legacy_control(fd,0xa1,1,0x03f2,device[4],buf,sizeof buf);
    int ms=(int)((legacy_now()-t)/1000);
    if (got<0 && ms>=LATE) { silent=model; return; }
    if (ms<LATE) legacy_control(fd,0xa1,1,0x03f5,device[4],buf,8);
    legacy_log("usb-pad: ds3 feature 0xf2 answered %d in %d ms",got,ms);
}

/* Controles PS4 licenciados de terceiros (Nacon Pro 2, Razer, HORI, PowerA,
 * Victrix) podem esperar a leitura Feature 0x03 feita pelo PS4 ao abrir. */
static void wake_ds4(int fd, const uint8_t *device)
{
    enum { MODEL=6, LATE=500 };
    static uint32_t silent;
    uint16_t vid;
    __builtin_memcpy(&vid,device+MODEL,2);
    if (vid==0x054c) return;
    uint32_t model;
    __builtin_memcpy(&model,device+MODEL,4);
    if (model==silent) return;
    uint8_t buf[49];
    int64_t t=legacy_now();
    int got=legacy_control(fd,0xa1,1,0x0303,device[4],buf,48);
    int ms=(int)((legacy_now()-t)/1000);
    if (got<0 && ms>=LATE) silent=model;
    legacy_log("usb-pad: ds4 feature 0x03 answered %d in %d ms",got,ms);
}

int ap_usb_open(int index, int fd, int bus, int address, const uint8_t *device, Match *m)
{
    if (!in_range(index)) return legacy_usb_open(index,fd,bus,address,device,m);
    Board *b=&boards[index];
    *b=(Board){0};
    int extra=m->protocol==USB_XINPUT ? m->count : 0;
    /* O primeiro jogador é registrado ainda dentro da abertura. */
    if (extra) for (int i=0; i<PLAYERS; ++i) b->stick[i]=declared[i]==3 || declared[i]==0x13;
    int ok=legacy_usb_open(index,fd,bus,address,device,m);
    if (!ok && (extra>1 || b->lanes>1)) {
        /* Uma das interfaces a mais não abriu. O primeiro jogador não pode
         * perder o controle por causa dela. */
        b->lanes=b->seats=0;
        if (extra) m->count=extra=1;
        single=1;
        ok=legacy_usb_open(index,fd,bus,address,device,m);
        single=0;
    }
    if (!ok) return 0;
    uint8_t *d=legacy_usb_devices[index];
    if (d[3]==USB_XINPUT) ask_to_start(fd,d);
    else if (d[3]==USB_DS3) wake_ds3(fd,d);
    else if (d[3]==USB_DS4) wake_ds4(fd,d);
    if (extra) b->lanes=b->seats=(uint8_t)extra;
    for (int i=b->lanes; i<b->seats; ++i) {
        /* Sem leitura própria e ainda sem vaga no console. */
        uint8_t *s=seat_at(d,i);
        s[1]=s[2]=s[3]=0xff;
        s[7]=s[15]=0;
        *(Pad *)(s+0x28)=(Pad){.lx=128,.ly=128,.rx=128,.ry=128};
    }
    if (b->seats>b->lanes) {
        int seats=b->seats;
        __builtin_memcpy(d+0x14,&seats,4);
    }
    return ok;
}

/* ---- Uso ---- */

/* Jogador que divide esta leitura e a quem pertence o relatório, ou NULL. */
uint8_t *board_other(const Hid *ctx, int id)
{
    int seat;
    const Board *b=board_of(ctx,&seat);
    if (!b || seat>=b->lanes) return NULL;
    for (int i=b->lanes; i<b->seats; ++i)
        if (b->lane[i]==seat && (b->reports[i][id>>3]>>(id&7)&1))
            return seat_at(legacy_usb_devices[b-boards],i);
    return NULL;
}

/* O primeiro jogador entra ao conectar. Os outros entram ao soltar um botão
 * que só eles apertaram. Assim um lado sem fios não ocupa vaga no console, um
 * fio preso não cria um jogador e um controle que repete os mesmos botões em
 * duas interfaces continua sendo um só. */
enum { SAME_PRESS = 12000 };

static void join(uint8_t *s)
{
    int seat;
    Board *b=board_of(s,&seat);
    if (!b || b->seats<2 || seat>=b->seats) return;
    uint8_t *d=legacy_usb_devices[b-boards];
    int64_t t=legacy_now();
    uint32_t down=((const Pad *)(s+0x28))->buttons, before=b->down[seat];
    if (d[3]==USB_HID) down|=((const Hid *)(s+0x54))->more.held;
    b->down[seat]=down;
    if (down & ~before) b->pressed[seat]=t;
    if (s[11] || !before || down || t-b->pressed[seat]<=SAME_PRESS) return;
    for (int i=0; i<b->seats; ++i) {
        int64_t apart=b->pressed[i]-b->pressed[seat];
        if (i!=seat && b->pressed[i] && apart<=SAME_PRESS && apart>=-SAME_PRESS) return;
    }
    legacy_usb_register(d,(int)(b-boards),seat);
}

void ap_usb_push(uint8_t *s)
{
    int seat;
    if (!board_of(s,&seat) || seat<0) return;   /* não é a área de um jogador */
    join(s);
    legacy_usb_push(s);
}

/* Três erros seguidos soltam os botões. Quem divide a leitura também para. */
void ap_usb_fault(uint8_t *d, int seat, int64_t t)
{
    legacy_usb_fault(d,seat,t);
    const Board *b=board_of(d,NULL);
    if (!b) return;
    for (int i=b->lanes; i<b->seats; ++i)
        if (b->lane[i]==seat) legacy_usb_fault(d,i,t);
}

int board_seats(int slot)
{
    const Board *b=board_of(usb_device(slot),NULL);
    return b && b->seats ? b->seats : 1;
}

int board_stick(int slot)
{
    const Board *b=board_of(usb_device(slot),NULL);
    return b && in_range(legacy_usb_sub[slot]) && b->stick[legacy_usb_sub[slot]];
}

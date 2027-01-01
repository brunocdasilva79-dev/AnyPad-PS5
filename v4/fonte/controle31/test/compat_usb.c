/* SPDX-License-Identifier: GPL-3.0-or-later
 * Testes TDD (3.2.4) de compatibilidade e conexão USB no barramento simulado:
 *  - Descritor HID com campo > 32 bits (padding 64 bits)
 *  - Interface HID de gamepad além da 4ª interface (índice 4 e 5)
 *  - Wakeup GET_REPORT 0xF2/0xF5 para clones DualShock 3 USB (ShanWan/Gasia)
 *  - Inicialização Xbox One S / Series GIP (05 20 seq 0f 06)
 *  - Switch Pro USB: leitura SPI 0x6020 de calibração de fábrica + proteção
 *    contra clone de taxa alta (~180 Hz) com contador d[1] incompatível
 */
#define SIMULATED_BUS
#include "radio.h"

/* Estendemos cabo.h via gancho fino de controle para DS3/GIP/Switch. */
enum { PLUGS=2, PIPES=16, QUEUE_SIZE=64, FIRST_FD=700 };
enum { PIPE_IDLE, PIPE_READING, PIPE_READY };
typedef struct { uint8_t d[1024]; int n; } Bytes;
typedef struct {
    void **buffer;
    uint32_t *length, frames, done;
    uint16_t flags, timeout, isoc;
    int status;
} Transfer;
typedef struct {
    uint8_t address;
    int packet, size[QUEUE_SIZE];
    uint8_t data[QUEUE_SIZE][256];
    unsigned head, tail;
} Endpoint;
typedef struct {
    int plugged, opened, bus, address;
    uint8_t device[18];
    Bytes config, report[16];
    Endpoint in[16];
    int inputs, interfaces;
    Transfer *transfers;
    int count;
    struct { uint8_t address; int max, wanted, got, state; } pipe[PIPES];
    int reads, commands;
    int ds3_needs_f2, ds3_f2_seen, ds3_f2_stall;
    int ds4_f2_seen, ds4_f3_seen;
    uint8_t ds4_f2_reply[37];
    int gip_power_seen, gip_led_seen, gip_s_init_seen;
    int gip_pdp_led_seen, gip_rumble_begin_seen, gip_rumble_end_seen, gip_hori_ack_seen;
    int switch_imu_seen, switch_spi_seen, switch_stick_spi_seen, switch_usr_stick_seen, switch_usr_imu_seen;
    uint8_t out_log[32][64];
    int out_len[32], out_count;
} Plug;
static Plug plug[PLUGS];

#define PUT(b,...) do { const uint8_t bytes_[]={__VA_ARGS__}; \
    CHK((b)->n+(int)sizeof bytes_<=(int)sizeof (b)->d); \
    memcpy((b)->d+(b)->n,bytes_,sizeof bytes_); (b)->n+=(int)sizeof bytes_; } while(0)

static Plug *plug_of(int fd)
{
    int i=fd-FIRST_FD;
    return i>=0 && i<PLUGS && plug[i].opened ? &plug[i] : NULL;
}
static Endpoint *endpoint(Plug *p,int address)
{
    for (int i=0; i<p->inputs; ++i) if (p->in[i].address==address) return &p->in[i];
    return NULL;
}
static int bus_open(const char *path,int flags,...)
{
    int bus,address;
    if (sscanf(path,"/dev/ugen%d.%d",&bus,&address)!=2) return my_open(path,flags);
    for (int i=0; i<PLUGS; ++i)
        if (plug[i].plugged && !plug[i].opened && plug[i].bus==bus && plug[i].address==address) {
            plug[i].opened=1;
            return FIRST_FD+i;
        }
    errno=ENXIO;
    return -1;
}
static int bus_close(int fd)
{
    Plug *p=plug_of(fd);
    if (!p) return close(fd);
    p->opened=0;
    p->transfers=NULL;
    memset(p->pipe,0,sizeof p->pipe);
    return 0;
}
static int bus_transfer(Plug *p,int i)
{
    if (i>=p->count || !p->pipe[i].address || p->pipe[i].state!=PIPE_IDLE) {
        errno=EINVAL;
        return -1;
    }
    Transfer *t=&p->transfers[i];
    CHK(t->frames==1 && t->buffer && t->length && *t->buffer);
    int n=(int)*t->length;
    t->status=0;
    if (!(p->pipe[i].address&0x80)) {
        const uint8_t *buf=*t->buffer;
        if (p->out_count<32 && n>0 && n<=64) {
            memcpy(p->out_log[p->out_count],buf,(size_t)n);
            p->out_len[p->out_count++]=n;
        }
        if (n>=5 && buf[0]==0x05 && buf[1]==0x20 && buf[3]==0x01 && buf[4]==0x00) ++p->gip_power_seen;
        if (n>=6 && buf[0]==0x06 && buf[1]==0x20 && buf[3]==0x02 && buf[4]==0x01) ++p->gip_led_seen;
        if (n>=5 && buf[0]==0x05 && buf[1]==0x20 && buf[3]==0x0f && buf[4]==0x06) ++p->gip_s_init_seen;
        if (n>=7 && buf[0]==0x0a && buf[1]==0x20 && buf[3]==0x03 && buf[5]==0x01 && buf[6]==0x14) ++p->gip_pdp_led_seen;
        if (n>=13 && buf[0]==0x09 && buf[1]==0x00 && buf[3]==0x09 && buf[5]==0x0f && buf[8]==0x1d && buf[9]==0x1d) ++p->gip_rumble_begin_seen;
        if (n>=13 && buf[0]==0x09 && buf[1]==0x00 && buf[3]==0x09 && buf[5]==0x0f && buf[8]==0x00 && buf[9]==0x00) ++p->gip_rumble_end_seen;
        if (n>=13 && buf[0]==0x01 && buf[1]==0x20 && buf[3]==0x09 && buf[5]==0x04 && buf[6]==0x20 && buf[7]==0x3a) ++p->gip_hori_ack_seen;
        if (n>=12 && buf[0]==0x01 && buf[10]==0x40 && buf[11]==0x01) ++p->switch_imu_seen;
        if (n>=16 && buf[0]==0x01 && buf[10]==0x10 && buf[11]==0x20 && buf[12]==0x60 &&
            buf[13]==0x00 && buf[14]==0x00 && buf[15]==0x18) ++p->switch_spi_seen;
        if (n>=16 && buf[0]==0x01 && buf[10]==0x10 && buf[11]==0x3d && buf[12]==0x60 &&
            buf[13]==0x00 && buf[14]==0x00 && buf[15]==0x12) ++p->switch_stick_spi_seen;
        if (n>=16 && buf[0]==0x01 && buf[10]==0x10 && buf[11]==0x10 && buf[12]==0x80 &&
            buf[13]==0x00 && buf[14]==0x00 && buf[15]==0x16) ++p->switch_usr_stick_seen;
        if (n>=16 && buf[0]==0x01 && buf[10]==0x10 && buf[11]==0x26 && buf[12]==0x80 &&
            buf[13]==0x00 && buf[14]==0x00 && buf[15]==0x1a) ++p->switch_usr_imu_seen;
        ++p->commands;
        p->pipe[i].state=PIPE_READY;
        return 0;
    }
    p->pipe[i].wanted=n;
    p->pipe[i].got=0;
    p->pipe[i].state=PIPE_READING;
    return 0;
}
static int bus_ioctl(int fd,unsigned long request,void *data)
{
    Plug *p=plug_of(fd);
    uint8_t *d=data;
    if (!p || !p->plugged) { errno=ENXIO; return -1; }
    switch ((uint32_t)request) {
    case 0x40125569u: memcpy(d,p->device,18); return 0;
    case 0xc020556du: {
        void *to; uint16_t max,n=(uint16_t)p->config.n;
        memcpy(&to,d,8); memcpy(&max,d+10,2);
        if (n>max) n=max;
        memcpy(to,p->config.d,n); memcpy(d+12,&n,2);
        return 0;
    }
    case 0xc018556fu: {
        void *to; uint16_t value,index,length,n=0;
        memcpy(&to,d,8); memcpy(&value,d+0xf,2); memcpy(&index,d+0x11,2); memcpy(&length,d+0x13,2);
        if (d[0xd]==0x81 && d[0xe]==6 && value==0x2200 && index<p->interfaces && p->report[index].n) {
            n=(uint16_t)(p->report[index].n<length ? p->report[index].n : length);
            memcpy(to,p->report[index].d,n);
        } else if (d[0xd]==0xa1 && d[0xe]==1 && value==0x03f2 && length>=17) {
            ++p->ds3_f2_seen;
            if (p->ds3_f2_stall) { bench_us+=1000000; errno=EIO; return -1; }
            memset(to,0,n=17);
        } else if (d[0xd]==0xa1 && d[0xe]==1 && value==0x03f5 && length>=8) {
            memset(to,0,n=8);
        } else if (d[0xd]==0xa1 && d[0xe]==1 && value==0x0302 && length>=37 && p->ds4_f2_reply[0]==2) {
            ++p->ds4_f2_seen;
            memcpy(to,p->ds4_f2_reply,n=37);
        } else if (d[0xd]==0xa1 && d[0xe]==1 && value==0x0303 && length>=48) {
            ++p->ds4_f3_seen;
            memset(to,0,n=48);
            ((uint8_t *)to)[0]=3;
        } else if (d[0xd]!=0x21) {
            errno=EIO;
            return -1;
        }
        memcpy(d+10,&n,2);
        return 0;
    }
    case 0x801055c3u:
        memcpy(&p->transfers,d,8);
        p->count=d[8];
        CHK(p->count>0 && p->count<=PIPES);
        memset(p->pipe,0,sizeof p->pipe);
        return 0;
    case 0xc01055c5u: {
        uint32_t max,frames;
        memcpy(&max,d,4); memcpy(&frames,d+4,4);
        int i=d[11],address=d[12];
        CHK(p->transfers && frames==1);
        if (i>=p->count || p->pipe[i].address) { errno=EINVAL; return -1; }
        for (int j=0; j<p->count; ++j) if (p->pipe[j].address==address) { errno=EBUSY; return -1; }
        Endpoint *e=endpoint(p,address);
        if ((address&0x80) && !e) { errno=EINVAL; return -1; }
        int packet=e ? e->packet : 64;
        p->pipe[i].address=(uint8_t)address;
        p->pipe[i].max=((int)max+packet-1)/packet*packet;
        return 0;
    }
    case 0x800155c0u: return bus_transfer(p,d[0]);
    case 0x800155c1u: if (d[0]<PIPES) p->pipe[d[0]].state=PIPE_IDLE; return 0;
    case 0x400155c2u:
        for (int i=0; i<p->count; ++i) if (p->pipe[i].state==PIPE_READY) {
            p->pipe[i].state=PIPE_IDLE;
            if ((p->pipe[i].address&0x80) && !p->transfers[i].status) {
                *p->transfers[i].length=(uint32_t)p->pipe[i].got;
                ++p->reads;
            }
            d[0]=(uint8_t)i;
            return 0;
        }
        errno=EBUSY;
        return -1;
    case 0x800155c4u:
        p->transfers=NULL; p->count=0;
        memset(p->pipe,0,sizeof p->pipe);
        return 0;
    }
    errno=ENOTTY;
    return -1;
}
static void bus_frame(void)
{
    for (int k=0; k<PLUGS; ++k) {
        Plug *p=&plug[k];
        if (!p->plugged || !p->opened || (p->ds3_needs_f2 && !p->ds3_f2_seen)) continue;
        for (int i=0; i<p->count; ++i) {
            if (p->pipe[i].state!=PIPE_READING) continue;
            Endpoint *e=endpoint(p,p->pipe[i].address);
            if (!e || e->head==e->tail) continue;
            unsigned q=e->head++%QUEUE_SIZE;
            int n=e->size[q],room=p->pipe[i].wanted-p->pipe[i].got;
            if (n>room) {
                p->transfers[i].status=11;
                p->pipe[i].state=PIPE_READY;
                continue;
            }
            memcpy((uint8_t *)*p->transfers[i].buffer+p->pipe[i].got,e->data[q],(size_t)n);
            p->pipe[i].got+=n;
            if (n<e->packet || p->pipe[i].got==p->pipe[i].wanted) p->pipe[i].state=PIPE_READY;
        }
    }
}
static void device_sends(int k,int address,const uint8_t *d,int n)
{
    Endpoint *e=endpoint(&plug[k],address);
    CHK(e && n>0);
    while (n>0) {
        int size=n<e->packet ? n : e->packet;
        CHK(e->tail-e->head<QUEUE_SIZE);
        memcpy(e->data[e->tail%QUEUE_SIZE],d,(size_t)size);
        e->size[e->tail++%QUEUE_SIZE]=size;
        d+=size; n-=size;
    }
}
static Plug *new_device(int k,uint16_t vid,uint16_t pid)
{
    Plug *p=&plug[k];
    CHK(!p->plugged);
    *p=(Plug){.bus=1,.address=3+k};
    const uint8_t dev[18]={18,1,0,2,0,0,0,64,(uint8_t)vid,(uint8_t)(vid>>8),
                           (uint8_t)pid,(uint8_t)(pid>>8),0,1,1,2,0,1};
    memcpy(p->device,dev,18);
    PUT(&p->config,9,2,0,0,0,1,0,0x80,50);
    return p;
}
static void add_endpoint(Plug *p,int address,int packet)
{
    PUT(&p->config,7,5,(uint8_t)address,3,(uint8_t)packet,(uint8_t)(packet>>8),8);
    if (address&0x80) p->in[p->inputs++]=(Endpoint){.address=(uint8_t)address,.packet=packet};
}
static int add_interface(Plug *p,int cls,int sub,int proto,int eps)
{
    int i=p->interfaces++;
    CHK(i<16);
    PUT(&p->config,9,4,(uint8_t)i,0,(uint8_t)eps,(uint8_t)cls,(uint8_t)sub,(uint8_t)proto,0);
    return i;
}
static int add_hid_ep(Plug *p,const Bytes *rep,int ep_in,int packet)
{
    int i=add_interface(p,3,0,0,1);
    PUT(&p->config,9,0x21,0x11,1,0,1,0x22,(uint8_t)rep->n,(uint8_t)(rep->n>>8));
    p->report[i]=*rep;
    add_endpoint(p,ep_in,packet);
    return i;
}
static void plug_in(Plug *p)
{
    p->config.d[2]=(uint8_t)p->config.n;
    p->config.d[3]=(uint8_t)(p->config.n>>8);
    p->config.d[4]=(uint8_t)p->interfaces;
    p->plugged=1;
}
static void run(int ms)
{
    while (ms-->0) {
        bus_frame();
        FN(0x285dbd,void(*)(int64_t,int))(bench_us,1);
        advance(1000);
    }
}
static int slot_of(int index,int sub)
{
    const uint8_t *s=usb_sub(index,sub);
    return s[0] && s[1]<PLAYERS ? s[1] : -1;
}
static void detach_all(void)
{
    for (int k=0; k<PLUGS; ++k) plug[k].plugged=0;
    run(10);
    run(5200);
    for (int k=0; k<PLUGS; ++k) plug[k]=(Plug){0};
    for (int s=0; s<PLAYERS; ++s) CHK(!SLOT[s].status);
}

static void fail_note(const char *name,const char *why)
{
    fprintf(stderr,"[FAIL] %s: %s\n",name,why);
}
static int failures;
#define EXPECT(name,cond,why) do { ++verify_count; if (!(cond)) { fail_note(name,why); ++failures; detach_all(); return; } } while(0)

/* 1. Descritor HID com campo Report Size = 64 (padding/vendor) */
static void report_size_over_32(void)
{
    /* Gamepad: X,Y,Z,Rz (4x8b) + 16 botões (16x1b) + padding 64 bits (Report Size 64, Count 1) */
    static const uint8_t desc64[]={
        0x05,0x01, 0x09,0x05, 0xa1,0x01,
        0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x35,
        0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x04, 0x81,0x02,
        0x05,0x09, 0x19,0x01, 0x29,0x10, 0x15,0x00, 0x25,0x01,
        0x75,0x01, 0x95,0x10, 0x81,0x02,
        0x75,0x40, 0x95,0x01, 0x81,0x03, /* 64-bit constant padding */
        0xc0
    };
    Bytes b={.n=sizeof desc64};
    memcpy(b.d,desc64,sizeof desc64);
    Plug *p=new_device(0,0x6b6b,0x0401);
    add_hid_ep(p,&b,0x81,16);
    plug_in(p);
    run(1600);
    EXPECT("report_size_over_32",usb(0)[0]==1,"legacy_setup rejeitou descritor com Report Size 64");
    int s=slot_of(0,0);
    EXPECT("report_size_over_32",s>=0,"slot nao alocado");
    if (SLOT[s].status!=3) ready(s);
    run(5);
    uint8_t pkt[14]={128,128,128,128,0x01,0x00, 0,0,0,0,0,0,0,0};
    device_sends(0,0x81,pkt,sizeof pkt);
    run(20);
    EXPECT("report_size_over_32",last_frame[s].buttons!=0,"botao nao lido apos normalizar 64 bits");
    pkt[4]=0;
    device_sends(0,0x81,pkt,sizeof pkt);
    run(20);
    EXPECT("report_size_over_32",last_frame[s].buttons==0,"botao nao soltou");
    detach_all();
    fprintf(stderr,"[PASS] report_size_over_32\n");
}

/* 2. Gamepad na 5ª e 6ª interfaces HID (após 4 interfaces vendor/mídia) */
static void hid_interface_beyond_four(void)
{
    /* Vendor-only HID descriptor (sem coleção Joystick/Gamepad) */
    static const uint8_t vendor_desc[]={
        0x06,0x00,0xff, 0x09,0x01, 0xa1,0x01,
        0x09,0x02, 0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x08, 0x81,0x02,
        0xc0
    };
    Bytes vb={.n=sizeof vendor_desc}, gb={.n=sizeof common_format};
    memcpy(vb.d,vendor_desc,sizeof vendor_desc);
    memcpy(gb.d,common_format,sizeof common_format);
    Plug *p=new_device(0,0x6b6b,0x0402);
    for (int i=0; i<4; ++i) add_hid_ep(p,&vb,0x81+i,16);
    add_hid_ep(p,&gb,0x85,8);  /* 5ª interface HID = jogador 1 */
    add_hid_ep(p,&gb,0x86,8);  /* 6ª interface HID = jogador 2 */
    plug_in(p);
    run(1600);
    EXPECT("hid_interface_beyond_four",usb(0)[0]==1,"gamepad na 5a interface HID foi ignorado");
    int one=slot_of(0,0);
    EXPECT("hid_interface_beyond_four",one>=0,"jogador 1 nao alocado");
    if (SLOT[one].status!=3) ready(one);
    run(5);
    device_sends(0,0x85,held,7); run(20);
    EXPECT("hid_interface_beyond_four",last_frame[one].buttons!=0,"jogador 1 sem botoes na interface 4");
    device_sends(0,0x85,rest,7); run(20);
    /* Jogador 2 na 6ª interface (0x86) entra ao apertar e soltar */
    device_sends(0,0x86,held,7); run(25);
    device_sends(0,0x86,rest,7); run(25);
    int two=slot_of(0,1);
    EXPECT("hid_interface_beyond_four",two>=0 && two!=one,"jogador 2 na 6a interface HID nao entrou");
    detach_all();
    fprintf(stderr,"[PASS] hid_interface_beyond_four\n");
}

/* 3. Clone DualShock 3 USB que só acorda com GET_REPORT Feature 0xF2 */
static void ds3_clone_wakeup(void)
{
    Plug *p=new_device(0,0x054c,0x0268);
    p->ds3_needs_f2=1;
    int iface=add_interface(p,3,0,0,2);
    (void)iface;
    add_endpoint(p,0x81,64);
    add_endpoint(p,0x02,64);
    plug_in(p);
    run(1600);
    EXPECT("ds3_clone_wakeup",usb(0)[0]==1 && usb(0)[3]==USB_DS3,"DS3 nao abriu");
    EXPECT("ds3_clone_wakeup",p->ds3_f2_seen>=1,"GET_REPORT 0xF2 nao foi enviado para acordar clone DS3");
    int s=slot_of(0,0);
    EXPECT("ds3_clone_wakeup",s>=0,"slot DS3 nao alocado");
    if (SLOT[s].status!=3) ready(s);
    run(5);
    uint8_t ds3[49]={0x01,0,0,0x40,0,0,128,128,128,128}; /* Cross = bit 0x40 em d[3] */
    device_sends(0,0x81,ds3,sizeof ds3);
    run(20);
    EXPECT("ds3_clone_wakeup",(last_frame[s].buttons & CROSS)!=0,"clone DS3 nao entregou botao apos 0xF2");
    detach_all();
    fprintf(stderr,"[PASS] ds3_clone_wakeup\n");
}

/* 4. Xbox One S / Series GIP USB: enviar xboxone_s_init (05 20 seq 0f 06) */
static void gip_xbox_one_s_init(void)
{
    Plug *p=new_device(0,0x045e,0x02ea);
    add_interface(p,0xff,0x47,0xd0,2);
    add_endpoint(p,0x81,64);
    add_endpoint(p,0x01,64);
    plug_in(p);
    run(1600);
    EXPECT("gip_xbox_one_s_init",usb(0)[0]==1 && usb(0)[3]==USB_GIP,"GIP nao abriu");
    run(300);
    EXPECT("gip_xbox_one_s_init",p->gip_power_seen>=1,"GIP power-on nao enviado");
    EXPECT("gip_xbox_one_s_init",p->gip_led_seen>=1,"GIP LED nao enviado");
    EXPECT("gip_xbox_one_s_init",p->gip_s_init_seen>=1,"GIP xboxone_s_init (05 20 seq 0f 06) nao enviado");
    detach_all();
    fprintf(stderr,"[PASS] gip_xbox_one_s_init\n");
}

/* 5. Switch Pro USB: calibração SPI 0x6020 + proteção contra clone ~180 Hz */
static void switch_usb_spi_cal_and_180hz(void)
{
    Plug *p=new_device(0,0x057e,0x2009);
    add_interface(p,3,0,0,2);
    add_endpoint(p,0x81,64);
    add_endpoint(p,0x01,64);
    plug_in(p);
    run(1600);
    EXPECT("switch_usb_spi_cal_and_180hz",usb(0)[0]==1 && usb(0)[3]==USB_SWITCH,"Switch USB nao abriu");
    int s=slot_of(0,0);
    EXPECT("switch_usb_spi_cal_and_180hz",s>=0,"slot Switch nao alocado");
    if (SLOT[s].status!=3) ready(s);
    /* Conclui handshake USB 0x81 e aguarda IMU + pedido SPI 0x10 0x6020 */
    run(600);
    EXPECT("switch_usb_spi_cal_and_180hz",p->switch_imu_seen>=1,"Switch IMU nao foi ativada");
    EXPECT("switch_usb_spi_cal_and_180hz",p->switch_spi_seen>=1,"Switch SPI 0x6020 nao foi pedido");

    /* Responde 0x21 com calibração de fábrica (offset gyro = +50,+60,-40 raw; coeff = origin + 13371) */
    uint8_t cal[64]={0};
    cal[0]=0x21; cal[1]=1; cal[13]=0x90; cal[14]=0x10;
    cal[15]=0x20; cal[16]=0x60; cal[17]=0x00; cal[18]=0x00; cal[19]=24;
    int16_t acc_o[3]={0,0,0}, acc_c[3]={16384,16384,16384};
    int16_t gyr_o[3]={50,60,-40}, gyr_c[3]={13371+50,13371+60,13371-40};
    memcpy(cal+20,acc_o,6); memcpy(cal+26,acc_c,6);
    memcpy(cal+32,gyr_o,6); memcpy(cal+38,gyr_c,6);
    device_sends(0,0x81,cal,sizeof cal);
    run(20);

    /* Envia pacotes 0x30 em repouso (raw gyro == origin) a ~180 Hz (5 ms/pacote, d[1] += 3!) */
    uint8_t timer=0;
    for (int i=0; i<30; ++i) {
        uint8_t pkt[49]={0};
        pkt[0]=0x30; pkt[1]=timer; timer=(uint8_t)(timer+3);
        for (int k=0; k<3; ++k) {
            uint8_t *v=pkt+13+k*12;
            int16_t ax=0, ay=0, az=4096, gx=50, gy=60, gz=-40;
            memcpy(v+0,&ax,2); memcpy(v+2,&ay,2); memcpy(v+4,&az,2);
            memcpy(v+6,&gx,2); memcpy(v+8,&gy,2); memcpy(v+10,&gz,2);
        }
        device_sends(0,0x81,pkt,sizeof pkt);
        run(5);
    }
    /* Sem calibração SPI, o repouso teria ~3.5-4.2 dps (0.06-0.07 rad/s)! Com SPI deve ser ~0 */
    float err=fabsf(last_frame[s].motion.rad[0])+fabsf(last_frame[s].motion.rad[1])+fabsf(last_frame[s].motion.rad[2]);
    EXPECT("switch_usb_spi_cal_and_180hz",err<0.005f,"offset de fabrica do giroscopio Switch nao foi zerado");

    /* Agora gira 90 dps em yaw (eixo 1 -> gz = origin + 90/0.07 = -40 + 1286) por 1 segundo a 200 Hz (5 ms, d[1]+=3) */
    PROFILE[s].imu.pose.q[0]=PROFILE[s].imu.pose.q[1]=PROFILE[s].imu.pose.q[2]=0.f;
    PROFILE[s].imu.pose.q[3]=1.f;
    for (int i=0; i<200; ++i) {
        uint8_t pkt[49]={0};
        pkt[0]=0x30; pkt[1]=timer; timer=(uint8_t)(timer+3);
        for (int k=0; k<3; ++k) {
            uint8_t *v=pkt+13+k*12;
            int16_t ax=0, ay=0, az=4096, gx=50, gy=60, gz=(int16_t)(-40+1286);
            memcpy(v+0,&ax,2); memcpy(v+2,&ay,2); memcpy(v+4,&az,2);
            memcpy(v+6,&gx,2); memcpy(v+8,&gy,2); memcpy(v+10,&gz,2);
        }
        device_sends(0,0x81,pkt,sizeof pkt);
        run(5);
    }
    /* 1 segundo a 90 dps => angulo = 90 deg => q[1] = sin(45 deg) ~= 0.7071.
     * Sem protecao de clone 180 Hz, integraria ~270 deg (q[1] ~= 0.707, q[3] ~= -0.707)! */
    float qy=last_frame[s].motion.q[1], qw=last_frame[s].motion.q[3];
    EXPECT("switch_usb_spi_cal_and_180hz",qy>0.62f && qy<0.78f && qw>0.62f && qw<0.78f,
           "clone Switch ~180Hz integrou angulo distorcido (relogio d[1] 3x maior que tempo real)");
    detach_all();
    fprintf(stderr,"[PASS] switch_usb_spi_cal_and_180hz\n");
}

/* 6. Controle PowerA para Xbox Series X/S (20d6:2009 e 24c6:543a):
 * exige handshake GIP completo (power + led + s_init + pdp_led + rumblebegin/end). */
static void powera_xbox_series_init(void)
{
    static const uint16_t list[][2]={{0x20d6,0x2009},{0x20d6,0x400b},{0x24c6,0x543a}};
    for (unsigned i=0; i<sizeof list/sizeof *list; ++i) {
        Plug *p=new_device(0,list[i][0],list[i][1]);
        add_interface(p,0xff,0x47,0xd0,2);
        add_endpoint(p,0x81,64);
        add_endpoint(p,0x01,64);
        plug_in(p);
        run(1600);
        EXPECT("powera_xbox_series_init",usb(0)[0]==1 && usb(0)[3]==USB_GIP,"PowerA Series nao abriu como USB_GIP");
        int s=slot_of(0,0);
        EXPECT("powera_xbox_series_init",s>=0,"slot PowerA nao alocado");
        if (SLOT[s].status!=3) ready(s);
        run(500);
        EXPECT("powera_xbox_series_init",p->gip_power_seen>=1,"PowerA sem power-on");
        EXPECT("powera_xbox_series_init",p->gip_s_init_seen>=1,"PowerA sem xboxone_s_init");
        EXPECT("powera_xbox_series_init",p->gip_pdp_led_seen>=1,"PowerA sem GIP LED on (0a 20)");
        EXPECT("powera_xbox_series_init",p->gip_rumble_begin_seen>=1,"PowerA sem rumblebegin_init");
        EXPECT("powera_xbox_series_init",p->gip_rumble_end_seen>=1,"PowerA sem rumbleend_init");
        uint8_t gip[18]={0x20,0,1,14, 0x10,0}; /* A (Cross) = bit 0x10 em d[4] */
        device_sends(0,0x81,gip,sizeof gip);
        run(20);
        EXPECT("powera_xbox_series_init",(last_frame[s].buttons & CROSS)!=0,"PowerA Series nao entregou botao A");
        detach_all();
    }
    /* HORI Xbox (0f0d:0067) recebe hori_ack_id; PDP Xbox (0e6f:02d5) recebe pdp_led + auth */
    {
        Plug *p=new_device(0,0x0f0d,0x0067);
        add_interface(p,0xff,0x47,0xd0,2);
        add_endpoint(p,0x81,64); add_endpoint(p,0x01,64);
        plug_in(p); run(1600); run(400);
        EXPECT("powera_xbox_series_init",p->gip_hori_ack_seen>=1,"HORI Xbox GIP sem hori_ack_id");
        detach_all();
    }
    {
        Plug *p=new_device(0,0x0e6f,0x02d5);
        add_interface(p,0xff,0x47,0xd0,2);
        add_endpoint(p,0x81,64); add_endpoint(p,0x01,64);
        plug_in(p); run(1600); run(400);
        EXPECT("powera_xbox_series_init",p->gip_pdp_led_seen>=1 && p->gip_led_seen>=1,"PDP Xbox GIP sem LED/auth");
        detach_all();
    }
    fprintf(stderr,"[PASS] powera_xbox_series_init\n");
}

/* 7. Nacon Revolution Pro 2 (146b:0d02) com múltiplas interfaces HID + novos DS4/Switch/Hori */
static void nacon_pro2_and_new_pads(void)
{
    /* Nacon Pro 2: interface 0 = headset/config 8 bytes (só IN), interface 1 = DS4 64 bytes (IN+OUT) */
    {
        Plug *p=new_device(0,0x146b,0x0d02);
        add_interface(p,3,0,0,1);
        add_endpoint(p,0x81,8);
        add_interface(p,3,0,0,2);
        add_endpoint(p,0x82,64);
        add_endpoint(p,0x02,64);
        plug_in(p);
        run(1600);
        EXPECT("nacon_pro2_and_new_pads",usb(0)[0]==1 && usb(0)[3]==USB_DS4,"Nacon Pro 2 nao abriu como USB_DS4");
        EXPECT("nacon_pro2_and_new_pads",usb(0)[4]==1,"Nacon Pro 2 escolheu interface headset 8B em vez da DS4 64B");
        EXPECT("nacon_pro2_and_new_pads",p->ds4_f3_seen>=1,"Nacon Pro 2 nao recebeu handshake GET_REPORT 0x03");
        int s=slot_of(0,0);
        EXPECT("nacon_pro2_and_new_pads",s>=0 && PROFILE[s].own_home==1,"Nacon Pro 2 nao marcado com Home nativo");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        uint8_t ds4[64]={0x01,128,128,128,128,0x28,0,0,0,0}; /* Cross = 0x20, hat=8 */
        device_sends(0,0x82,ds4,sizeof ds4);
        run(20);
        EXPECT("nacon_pro2_and_new_pads",(last_frame[s].buttons & CROSS)!=0,"Nacon Pro 2 nao leu botao Cross");
        detach_all();
    }
    /* Novos modelos DS4 USB: Nacon Rev 5 Pro (3285:0d18), PowerA FUSION PS4 (20d6:792a),
     * Qanba Obsidian 2 (2c22:2303), Victrix Pro BFG (0e6f:020d), Brook PS4 (0c12:0e10) */
    static const uint16_t ds4s[][2]={
        {0x3285,0x0d18},{0x146b,0x0d06},{0x20d6,0x792a},{0x2c22,0x2303},{0x0e6f,0x020d},{0x0c12,0x0e10}
    };
    for (unsigned i=0; i<sizeof ds4s/sizeof *ds4s; ++i) {
        Plug *p=new_device(0,ds4s[i][0],ds4s[i][1]);
        add_interface(p,3,0,0,2);
        add_endpoint(p,0x81,64); add_endpoint(p,0x01,64);
        plug_in(p); run(1600);
        EXPECT("nacon_pro2_and_new_pads",usb(0)[0]==1 && usb(0)[3]==USB_DS4,"novo controle PS4 nao abriu como USB_DS4");
        int s=slot_of(0,0);
        EXPECT("nacon_pro2_and_new_pads",s>=0,"slot novo DS4 nao alocado");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        uint8_t ds4[64]={0x01,128,128,128,128,0x28,0,0,0,0};
        device_sends(0,0x81,ds4,sizeof ds4); run(20);
        EXPECT("nacon_pro2_and_new_pads",(last_frame[s].buttons & CROSS)!=0,"novo controle PS4 nao entregou botao");
        detach_all();
    }
    /* Switch N64 USB (057e:2019) -> USB_SWITCH; PowerA Switch Wired novo (20d6:a71b) -> USB_HORI */
    {
        Plug *p=new_device(0,0x057e,0x2019);
        add_interface(p,3,0,0,2);
        add_endpoint(p,0x81,64); add_endpoint(p,0x01,64);
        plug_in(p); run(1600);
        EXPECT("nacon_pro2_and_new_pads",usb(0)[0]==1 && usb(0)[3]==USB_SWITCH,"Switch N64 USB nao abriu como USB_SWITCH");
        detach_all();
    }
    {
        Plug *p=new_device(0,0x20d6,0xa71b);
        add_interface(p,3,0,0,1);
        add_endpoint(p,0x81,64);
        plug_in(p); run(1600);
        EXPECT("nacon_pro2_and_new_pads",usb(0)[0]==1 && usb(0)[3]==USB_HORI,"PowerA Switch Wired novo nao abriu como USB_HORI");
        detach_all();
    }
    fprintf(stderr,"[PASS] nacon_pro2_and_new_pads\n");
}

static void pack12(uint8_t *dst,uint16_t a,uint16_t b)
{
    dst[0]=(uint8_t)(a&0xff);
    dst[1]=(uint8_t)(((a>>8)&0x0f)|((b&0x0f)<<4));
    dst[2]=(uint8_t)((b>>4)&0xff);
}
static void pack_sw_stick(uint8_t *dst,int left,uint16_t cx,uint16_t cy,
                          uint16_t minx,uint16_t miny,uint16_t maxx,uint16_t maxy)
{
    if (left) {
        pack12(dst+0,maxx,maxy);
        pack12(dst+3,cx,cy);
        pack12(dst+6,minx,miny);
    } else {
        pack12(dst+0,cx,cy);
        pack12(dst+3,minx,miny);
        pack12(dst+6,maxx,maxy);
    }
}

/* 8. Switch USB: calibração SPI de analógicos (0x603d fábrica + 0x8010 usuário)
 * e calibração IMU do usuário (0x8026 sobrescrevendo 0x6020). */
static void switch_usb_stick_and_user_cal(void)
{
    Plug *p=new_device(0,0x057e,0x2009);
    add_interface(p,3,0,0,2);
    add_endpoint(p,0x81,64);
    add_endpoint(p,0x01,64);
    plug_in(p);
    run(1600);
    int s=slot_of(0,0);
    EXPECT("switch_usb_stick_and_user_cal",s>=0,"slot Switch nao alocado");
    if (SLOT[s].status!=3) ready(s);
    run(900);
    EXPECT("switch_usb_stick_and_user_cal",p->switch_stick_spi_seen>=1,"Switch USB nao pediu SPI 0x603d de analogicos");
    EXPECT("switch_usb_stick_and_user_cal",p->switch_usr_stick_seen>=1,"Switch USB nao pediu SPI 0x8010 de analogicos usuario");
    EXPECT("switch_usb_stick_and_user_cal",p->switch_usr_imu_seen>=1,"Switch USB nao pediu SPI 0x8026 de IMU usuario");

    /* Fábrica: esquerdo descentrado em (1800,2250) com curso curto +-1100;
     * direito em (2300,1900) com curso assimétrico (-1000/+1200, -1100/+900). */
    uint8_t scal[64]={0};
    scal[0]=0x21; scal[1]=2; scal[13]=0x90; scal[14]=0x10;
    scal[15]=0x3d; scal[16]=0x60; scal[19]=18;
    pack_sw_stick(scal+20,1,1800,2250,1100,1150,1100,1150);
    pack_sw_stick(scal+29,0,2300,1900,1000,1100,1200,900);
    device_sends(0,0x81,scal,sizeof scal);
    run(20);

    /* Em repouso (1800,2250) e (2300,1900) -> saída exata 128,128,128,128! */
    uint8_t rep[49]={0x30,10};
    pack12(rep+6,1800,2250);
    pack12(rep+9,2300,1900);
    device_sends(0,0x81,rep,sizeof rep);
    run(20);
    EXPECT("switch_usb_stick_and_user_cal",
           last_frame[s].lx==128 && last_frame[s].ly==128 &&
           last_frame[s].rx==128 && last_frame[s].ry==128,
           "analogico Switch descentrado nao zerou no centro calibrado (0x603d)");

    /* Curso máximo direito no esquerdo (1800+1100=2900) e cima (2250+1150=3400) -> lx=255, ly=0 */
    rep[1]=13;
    pack12(rep+6,2900,3400);
    pack12(rep+9,1300,800); /* direito: min X (2300-1000=1300->0), min Y (1900-1100=800->255) */
    device_sends(0,0x81,rep,sizeof rep);
    run(20);
    EXPECT("switch_usb_stick_and_user_cal",
           last_frame[s].lx==255 && last_frame[s].ly==0 &&
           last_frame[s].rx==0 && last_frame[s].ry==255,
           "analogico Switch de curso curto nao atingiu 0/255 com calibracao 0x603d");

    /* Calibração de usuário 0x8010 sobrescreve o esquerdo para centro (2000,2000) +-1200 */
    uint8_t ucal[64]={0};
    ucal[0]=0x21; ucal[1]=3; ucal[13]=0x90; ucal[14]=0x10;
    ucal[15]=0x10; ucal[16]=0x80; ucal[19]=22;
    ucal[20]=0xb2; ucal[21]=0xa1;
    pack_sw_stick(ucal+22,1,2000,2000,1200,1200,1200,1200);
    memset(ucal+31,0xff,11); /* direito sem calibração de usuário -> mantém fábrica */
    device_sends(0,0x81,ucal,sizeof ucal);
    run(20);
    rep[1]=16;
    pack12(rep+6,2000,2000);
    pack12(rep+9,2300,1900);
    device_sends(0,0x81,rep,sizeof rep);
    run(20);
    EXPECT("switch_usb_stick_and_user_cal",
           last_frame[s].lx==128 && last_frame[s].ly==128 &&
           last_frame[s].rx==128 && last_frame[s].ry==128,
           "calibracao de usuario 0x8010 nao sobrescreveu ou estragou o direito");

    /* Calibração de usuário IMU 0x8026 deve sobrescrever fábrica 0x6020 */
    uint8_t f_imu[64]={0}, u_imu[64]={0};
    f_imu[0]=0x21; f_imu[13]=0x90; f_imu[14]=0x10; f_imu[15]=0x20; f_imu[16]=0x60; f_imu[19]=24;
    int16_t z0[3]={0,0,0}, a1[3]={16384,16384,16384}, g1[3]={13371,13371,13371};
    memcpy(f_imu+20,z0,6); memcpy(f_imu+26,a1,6); memcpy(f_imu+32,z0,6); memcpy(f_imu+38,g1,6);
    device_sends(0,0x81,f_imu,sizeof f_imu);
    run(10);
    u_imu[0]=0x21; u_imu[13]=0x90; u_imu[14]=0x10; u_imu[15]=0x26; u_imu[16]=0x80; u_imu[19]=26;
    u_imu[20]=0xb2; u_imu[21]=0xa1;
    int16_t go[3]={80,-80,80}, gc[3]={13371+80,13371-80,13371+80};
    memcpy(u_imu+22,z0,6); memcpy(u_imu+28,a1,6); memcpy(u_imu+34,go,6); memcpy(u_imu+40,gc,6);
    device_sends(0,0x81,u_imu,sizeof u_imu);
    run(10);
    uint8_t irep[49]={0x30,19};
    for (int k=0; k<3; ++k) {
        uint8_t *v=irep+13+k*12;
        int16_t az=4096;
        memcpy(v+4,&az,2); memcpy(v+6,&go[0],2); memcpy(v+8,&go[1],2); memcpy(v+10,&go[2],2);
    }
    device_sends(0,0x81,irep,sizeof irep);
    run(20);
    float err=fabsf(last_frame[s].motion.rad[0])+fabsf(last_frame[s].motion.rad[1])+fabsf(last_frame[s].motion.rad[2]);
    EXPECT("switch_usb_stick_and_user_cal",err<0.005f,"calibracao IMU usuario 0x8026 nao sobrescreveu 0x6020");
    detach_all();
    fprintf(stderr,"[PASS] switch_usb_stick_and_user_cal\n");
}

/* 9. Adaptador sem fio oficial Sony DS4 (054c:0ba0) pede calibração 0x02 +
 * Razer Raiju Mobile (1532:0705) continua no parser HID genérico (não DS4). */
static void ds4_dongle_cal_and_razer_mobile(void)
{
    {
        Plug *p=new_device(0,0x054c,0x0ba0);
        p->ds4_f2_reply[0]=2;
        int16_t bias[3]={120,-100,80}, hi[3]={9120,8900,9080}, lo[3]={-8880,-9100,-8920};
        for (int i=0; i<3; ++i) {
            memcpy(p->ds4_f2_reply+1+2*i,&bias[i],2);
            memcpy(p->ds4_f2_reply+7+4*i,&hi[i],2);
            memcpy(p->ds4_f2_reply+9+4*i,&lo[i],2);
            int16_t ap=8192, am=-8192;
            memcpy(p->ds4_f2_reply+23+4*i,&ap,2);
            memcpy(p->ds4_f2_reply+25+4*i,&am,2);
        }
        int16_t sp=540;
        memcpy(p->ds4_f2_reply+19,&sp,2); memcpy(p->ds4_f2_reply+21,&sp,2);
        add_interface(p,3,0,0,2);
        add_endpoint(p,0x84,64); add_endpoint(p,0x03,64);
        plug_in(p); run(1600);
        EXPECT("ds4_dongle_cal_and_razer_mobile",p->ds4_f2_seen>=1,"dongle oficial Sony DS4 054c:0ba0 nao pediu calibracao 0x02");
        int s=slot_of(0,0);
        EXPECT("ds4_dongle_cal_and_razer_mobile",s>=0,"slot 0ba0 nao alocado");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        uint8_t pkt[64]={1,128,128,128,128,8,0,0,0,0};
        int16_t ay=8192;
        memcpy(pkt+13,&bias[0],2); memcpy(pkt+15,&bias[1],2); memcpy(pkt+17,&bias[2],2);
        memcpy(pkt+21,&ay,2);
        device_sends(0,0x84,pkt,sizeof pkt); run(20);
        float err=fabsf(last_frame[s].motion.rad[0])+fabsf(last_frame[s].motion.rad[1])+fabsf(last_frame[s].motion.rad[2]);
        EXPECT("ds4_dongle_cal_and_razer_mobile",err<0.005f,"dongle Sony 054c:0ba0 nao zerou offset do giroscopio");
        detach_all();
    }
    {
        Plug *p=new_device(0,0x1532,0x0705);
        Bytes gb={.n=sizeof common_format};
        memcpy(gb.d,common_format,sizeof common_format);
        add_hid_ep(p,&gb,0x81,8);
        plug_in(p); run(1600);
        EXPECT("ds4_dongle_cal_and_razer_mobile",usb(0)[0]==1 && usb(0)[3]==USB_HID,
               "Razer Raiju Mobile (1532:0705) foi desviado para USB_DS4 em vez de USB_HID");
        detach_all();
    }
    fprintf(stderr,"[PASS] ds4_dongle_cal_and_razer_mobile\n");
}

/* 10. Controles de arcade: Mayflash F500 Elite, Qanba Drone 2,
 * Hori Fighting Stick Mini e Victrix Pro FS (modos PS5, PS4, PS3/HID, XInput, GIP). */
static void arcade_sticks_four_models(void)
{
    /* Victrix Pro FS modo PS5 (0e6f:0209) e Qanba Drone 2 modo PS5 (2c22:2010):
     * devem abrir em USB_DS4 com arcade=1, ler relatório PS5 (botões em d[8..10],
     * gatilhos em d[5..6]) e preencher l2/r2=255 em botões digitais sem eixo. */
    static const uint16_t ps5_sticks[][2]={{0x0e6f,0x0209},{0x2c22,0x2010},{0x0f0d,0x0184}};
    for (unsigned i=0; i<sizeof ps5_sticks/sizeof *ps5_sticks; ++i) {
        Plug *p=new_device(0,ps5_sticks[i][0],ps5_sticks[i][1]);
        add_interface(p,3,0,0,2);
        add_endpoint(p,0x81,64); add_endpoint(p,0x01,64);
        plug_in(p); run(1600);
        EXPECT("arcade_sticks_four_models",usb(0)[0]==1 && usb(0)[3]==USB_DS4,
               "arcade PS5 nao abriu via USB_DS4");
        int s=slot_of(0,0);
        EXPECT("arcade_sticks_four_models",s>=0 && PROFILE[s].arcade==1,
               "arcade PS5 nao marcou modo arcade");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        /* PS5 USB 0x01: d[1..4]=axes, d[5..6]=L2/R2(0), d[8]=0x28(Cross), d[9]=0x04(L2), d[10]=0x01(PS) */
        uint8_t pkt[64]={1,128,128,128,128, 0,0,0, 0x28,0x04,0x01};
        device_sends(0,0x81,pkt,sizeof pkt); run(20);
        EXPECT("arcade_sticks_four_models",
               last_frame[s].buttons==(CROSS|L2|PS) && last_frame[s].l2==255,
               "arcade PS5 leu botoes no formato DS4 ou nao preencheu L2 digital");
        /* Chave física em LS: alavanca para esquerda vira D-pad LEFT com lx=128 */
        pkt[1]=0; pkt[8]=8; pkt[9]=0; pkt[10]=0;
        device_sends(0,0x81,pkt,sizeof pkt); run(20);
        EXPECT("arcade_sticks_four_models",
               last_frame[s].buttons==LEFT && last_frame[s].lx==128,
               "alavanca LS do arcade PS5 nao converteu para D-pad");
        detach_all();
    }

    /* Qanba Drone 2 PS4 (2c22:2012), Victrix Pro FS PS4 (0e6f:020a) e Hori Mini 4 PS4 (0f0d:0087):
     * relatório DS4 com L2/R2 digitais (d[6]=0x0c, d[8]=d[9]=0) deve preencher l2=r2=255. */
    static const uint16_t ps4_sticks[][2]={{0x2c22,0x2012},{0x0e6f,0x020a},{0x0f0d,0x0087}};
    for (unsigned i=0; i<sizeof ps4_sticks/sizeof *ps4_sticks; ++i) {
        Plug *p=new_device(0,ps4_sticks[i][0],ps4_sticks[i][1]);
        add_interface(p,3,0,0,2);
        add_endpoint(p,0x81,64); add_endpoint(p,0x01,64);
        plug_in(p); run(1600);
        EXPECT("arcade_sticks_four_models",usb(0)[0]==1 && usb(0)[3]==USB_DS4,
               "arcade PS4 nao abriu via USB_DS4");
        int s=slot_of(0,0);
        EXPECT("arcade_sticks_four_models",s>=0 && PROFILE[s].arcade==1,
               "arcade PS4 nao marcou modo arcade");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        uint8_t pkt[64]={1,128,128,128,128, 0x18,0x0c,0, 0,0}; /* Square + L2 + R2 digitais */
        device_sends(0,0x81,pkt,sizeof pkt); run(20);
        EXPECT("arcade_sticks_four_models",
               last_frame[s].buttons==(SQUARE|L2|R2) && last_frame[s].l2==255 && last_frame[s].r2==255,
               "arcade PS4 nao leu botoes ou nao preencheu L2/R2 digitais");
        detach_all();
    }

    /* Hori Fighting Stick Mini 4 PS3 (0f0d:0088) com relatório PS3 HID de 27 bytes (sem ID 0x01):
     * antes era desviado para USB_DS4 e descartava o pacote. Agora lê o descritor HID real! */
    {
        static const uint8_t ps3_27_desc[]={
            0x05,0x01, 0x09,0x05, 0xa1,0x01,
            0x05,0x09, 0x19,0x01, 0x29,0x0d, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x0d, 0x81,0x02,
            0x75,0x03, 0x95,0x01, 0x81,0x03,
            0x05,0x01, 0x09,0x39, 0x15,0x00, 0x25,0x07, 0x75,0x04, 0x95,0x01, 0x81,0x42,
            0x75,0x04, 0x95,0x01, 0x81,0x03,
            0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x35,
            0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x04, 0x81,0x02,
            0x75,0x08, 0x95,0x14, 0x81,0x03, /* 20 bytes pressão/padding -> total 27 bytes */
            0xc0
        };
        Bytes b={.n=sizeof ps3_27_desc};
        memcpy(b.d,ps3_27_desc,sizeof ps3_27_desc);
        Plug *p=new_device(0,0x0f0d,0x0088);
        add_hid_ep(p,&b,0x81,64);
        plug_in(p); run(1600);
        EXPECT("arcade_sticks_four_models",usb(0)[0]==1 && usb(0)[3]==USB_HID,
               "Hori Mini 4 PS3 (0f0d:0088) foi sequestrado para USB_DS4 em vez de USB_HID");
        int s=slot_of(0,0);
        EXPECT("arcade_sticks_four_models",s>=0 && PROFILE[s].arcade==1,
               "Hori Mini 4 PS3 nao marcou modo arcade");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        uint8_t pkt[27]={0x02,0x00,0x02,128,128,128,128}; /* Cross (b1) + hat RIGHT (2) */
        device_sends(0,0x81,pkt,sizeof pkt); run(20);
        EXPECT("arcade_sticks_four_models",last_frame[s].buttons==(CROSS|RIGHT),
               "Hori Mini 4 PS3 27B nao entregou Cross+Right");
        detach_all();
    }

    /* Mayflash F500 V2/Elite XInput (2f24:0087) e Hori Mini Switch/XInput (0f0d:0137):
     * mesmo declarando subtype XInput 1 (gamepad), known_arcade ativa alavanca -> D-pad. */
    static const uint16_t xinput_sticks[][2]={{0x2f24,0x0087},{0x0f0d,0x0137}};
    for (unsigned i=0; i<sizeof xinput_sticks/sizeof *xinput_sticks; ++i) {
        Plug *p=new_device(0,xinput_sticks[i][0],xinput_sticks[i][1]);
        add_interface(p,0xff,0x5d,1,2);
        PUT(&p->config,16,0x21,0x10,1,1,0x24,0x81,20,0,0,0,0x13,2,0,3,0);
        add_endpoint(p,0x81,32); add_endpoint(p,0x02,32);
        plug_in(p); run(1600);
        EXPECT("arcade_sticks_four_models",usb(0)[0]==1 && usb(0)[3]==USB_XINPUT,
               "arcade XInput nao abriu como USB_XINPUT");
        int s=slot_of(0,0);
        EXPECT("arcade_sticks_four_models",s>=0 && PROFILE[s].arcade==1,
               "Mayflash F500 / Hori Mini XInput nao marcou modo arcade");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        uint8_t x[20]={0,20};
        int16_t left=-32768;
        memcpy(x+6,&left,2);
        device_sends(0,0x81,x,sizeof x); run(20);
        EXPECT("arcade_sticks_four_models",last_frame[s].buttons==LEFT && last_frame[s].lx==128,
               "alavanca do Mayflash F500 / Hori Mini XInput nao converteu para D-pad");
        detach_all();
    }

    /* Mayflash F300/F500 DInput (0079:1830) e Hori Mini 3 PS3 (0f0d:0040): USB_HID + arcade=1 */
    static const uint16_t hid_sticks[][2]={{0x0079,0x1830},{0x0f0d,0x0040},{0x0e6f,0x020c}};
    for (unsigned i=0; i<sizeof hid_sticks/sizeof *hid_sticks; ++i) {
        Plug *p=new_device(0,hid_sticks[i][0],hid_sticks[i][1]);
        Bytes gb={.n=sizeof common_format};
        memcpy(gb.d,common_format,sizeof common_format);
        add_hid_ep(p,&gb,0x81,8);
        plug_in(p); run(1600);
        int s=slot_of(0,0);
        EXPECT("arcade_sticks_four_models",s>=0 && usb(0)[3]==USB_HID && PROFILE[s].arcade==1,
               "Mayflash DInput / Hori Mini 3 / Victrix FS-12 nao abriu como USB_HID arcade");
        detach_all();
    }

    /* Mayflash F500 V2/Elite modo CONSOLE (0079:181c) com descritor Joystick 15 botões:
     * deve preservar ordem Android (b0=Cross, b3=Square, b12=PS) sem ser sobrescrito. */
    {
        static const uint8_t f500_console_desc[]={
            0x05,0x01, 0x09,0x04, 0xa1,0x01,
            0x05,0x09, 0x19,0x01, 0x29,0x0f, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x0f, 0x81,0x02,
            0x75,0x01, 0x95,0x01, 0x81,0x03,
            0x05,0x01, 0x09,0x39, 0x15,0x00, 0x25,0x07, 0x75,0x04, 0x95,0x01, 0x81,0x42,
            0x75,0x04, 0x95,0x01, 0x81,0x03,
            0x09,0x30, 0x09,0x31, 0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x02, 0x81,0x02,
            0xc0
        };
        Bytes b={.n=sizeof f500_console_desc};
        memcpy(b.d,f500_console_desc,sizeof f500_console_desc);
        Plug *p=new_device(0,0x0079,0x181c);
        add_hid_ep(p,&b,0x81,8);
        plug_in(p); run(1600);
        int s=slot_of(0,0);
        EXPECT("arcade_sticks_four_models",s>=0 && usb(0)[3]==USB_HID,
               "Mayflash F500 CONSOLE (0079:181c) nao abriu via USB_HID");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        uint8_t pkt[5]={0x01,0x00,0x08,128,128}; /* b0 = Cross na ordem Android do F500 */
        device_sends(0,0x81,pkt,sizeof pkt); run(20);
        EXPECT("arcade_sticks_four_models",last_frame[s].buttons==CROSS,
               "Mayflash F500 CONSOLE (0079:181c) teve ordem Android sobrescrita por console_order");
        pkt[0]=0x08; /* b3 = Square */
        device_sends(0,0x81,pkt,sizeof pkt); run(20);
        EXPECT("arcade_sticks_four_models",last_frame[s].buttons==SQUARE,
               "Mayflash F500 CONSOLE (0079:181c) b3 nao mapeou para Square");
        detach_all();
    }

    /* Victrix Pro Fight Stick Xbox One (0e6f:0205): GIP + handshake PDP + arcade=1 */
    {
        Plug *p=new_device(0,0x0e6f,0x0205);
        add_interface(p,0xff,0x47,0xd0,2);
        add_endpoint(p,0x81,64); add_endpoint(p,0x01,64);
        plug_in(p); run(1600); run(400);
        int s=slot_of(0,0);
        EXPECT("arcade_sticks_four_models",
               s>=0 && usb(0)[3]==USB_GIP && PROFILE[s].arcade==1 &&
               p->gip_pdp_led_seen>=1 && p->gip_led_seen>=1,
               "Victrix Pro Fight Stick Xbox (0e6f:0205) nao abriu como GIP arcade com wakeup PDP");
        detach_all();
    }

    fprintf(stderr,"[PASS] arcade_sticks_four_models\n");
}

/* 11. Scuf Gaming (Envision/Pro/V2, Vantage, Valor Pro) e linha GameSir
 * (G7 SE/Pro GIP, Nova/Super Nova XInput, G7 Pro 11B HID, Tarantula >512B/composto). */
static void scuf_and_gamesir_usb(void)
{
    /* 11a. Scuf Envision Pro (2e95:434b) e Envision Pro V2 (1b1c:3a05) com descritor
     * HID composto (Report ID 1 = Gamepad 12 botões, Report ID 2 = Teclado macro G1-G5):
     * a 3.0.1 rejeitava por conter Usage Keyboard e errava os botões frontais. */
    static const uint8_t envision_desc[]={
        0x05,0x01, 0x09,0x05, 0xa1,0x01, 0x85,0x01,
        0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x35, 0x09,0x33, 0x09,0x34,
        0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x06, 0x81,0x02,
        0x09,0x39, 0x15,0x00, 0x25,0x07, 0x75,0x04, 0x95,0x01, 0x81,0x42,
        0x75,0x04, 0x95,0x01, 0x81,0x03,
        0x05,0x09, 0x19,0x01, 0x29,0x0c, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x0c, 0x81,0x02,
        0x75,0x04, 0x95,0x01, 0x81,0x03,
        0xc0,
        /* Coleção Keyboard para teclas macro G1-G5 no mesmo descritor (Report ID 2) */
        0x05,0x01, 0x09,0x06, 0xa1,0x01, 0x85,0x02,
        0x05,0x07, 0x19,0xe0, 0x29,0xe7, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x08, 0x81,0x02,
        0x95,0x06, 0x75,0x08, 0x15,0x00, 0x25,0x65, 0x19,0x00, 0x29,0x65, 0x81,0x00,
        0xc0
    };
    static const uint16_t env_ids[][2]={{0x2e95,0x434b},{0x1b1c,0x3a05}};
    for (unsigned i=0; i<sizeof env_ids/sizeof *env_ids; ++i) {
        Bytes b={.n=sizeof envision_desc};
        memcpy(b.d,envision_desc,sizeof envision_desc);
        Plug *p=new_device(0,env_ids[i][0],env_ids[i][1]);
        add_hid_ep(p,&b,0x81,64);
        plug_in(p); run(1600);
        EXPECT("scuf_and_gamesir_usb",usb(0)[0]==1 && usb(0)[3]==USB_HID,
               "Scuf Envision composto (Gamepad+Keyboard G-keys) foi rejeitado");
        int s=slot_of(0,0);
        EXPECT("scuf_and_gamesir_usb",s>=0,"slot Scuf Envision nao alocado");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        /* Report ID 1: b0=Cross, b2=Square, b10=PS (bit 2 do segundo byte de botoes) */
        uint8_t pkt[10]={1, 128,128,128,128,0,0, 8, 0x05, 0x04};
        device_sends(0,0x81,pkt,sizeof pkt); run(20);
        EXPECT("scuf_and_gamesir_usb",last_frame[s].buttons==(CROSS|SQUARE|PS),
               "Scuf Envision nao mapeou b0=Cross, b2=Square, b10=PS");
        /* Pacote de macro teclado (Report ID 2) não pode soltar os botões segurados */
        uint8_t kbd[8]={2, 0x01, 0x04, 0,0,0,0,0};
        device_sends(0,0x81,kbd,sizeof kbd); run(20);
        EXPECT("scuf_and_gamesir_usb",last_frame[s].buttons==(CROSS|SQUARE|PS),
               "pacote de macro teclado (ID 2) derrubou botoes do Scuf Envision");
        detach_all();
    }

    /* 11b. Teclado puro (sem coleção Gamepad) continua 100% recusado! */
    {
        static const uint8_t pure_kb[]={
            0x05,0x01, 0x09,0x06, 0xa1,0x01,
            0x05,0x07, 0x19,0xe0, 0x29,0xe7, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x08, 0x81,0x02,
            0x95,0x06, 0x75,0x08, 0x15,0x00, 0x25,0x65, 0x19,0x00, 0x29,0x65, 0x81,0x00,
            0xc0
        };
        Bytes b={.n=sizeof pure_kb};
        memcpy(b.d,pure_kb,sizeof pure_kb);
        Plug *p=new_device(0,0x1b1c,0x1b55);
        add_hid_ep(p,&b,0x81,8);
        plug_in(p); run(1600);
        EXPECT("scuf_and_gamesir_usb",usb(0)[0]==0,"teclado puro foi aceito por engano");
        detach_all();
    }

    /* 11c. Scuf Vantage PS4 (2e95:7725) e Scuf Valor Pro Xbox GIP (2e95:0504) */
    {
        Plug *p=new_device(0,0x2e95,0x7725);
        add_interface(p,3,0,0,2);
        add_endpoint(p,0x81,64); add_endpoint(p,0x01,64);
        plug_in(p); run(1600);
        EXPECT("scuf_and_gamesir_usb",usb(0)[0]==1 && usb(0)[3]==USB_DS4 && p->ds4_f3_seen>=1,
               "Scuf Vantage (2e95:7725) nao abriu como DS4 com wakeup 0x03");
        detach_all();
    }
    {
        Plug *p=new_device(0,0x2e95,0x0504);
        add_interface(p,0xff,0x47,0xd0,2);
        add_endpoint(p,0x81,64); add_endpoint(p,0x01,64);
        plug_in(p); run(1600); run(400);
        int s=slot_of(0,0);
        EXPECT("scuf_and_gamesir_usb",s>=0 && usb(0)[3]==USB_GIP && p->gip_s_init_seen>=1 && p->gip_pdp_led_seen>=1,
               "Scuf Valor Pro GIP (2e95:0504) nao concluiu init Xbox");
        detach_all();
    }

    /* 11d. GameSir GIP (G7 SE 3537:1010, G7 Pro 3537:109c) e XInput (Nova Lite 3537:1040, Super Nova 3537:103e) */
    static const uint16_t gs_gip[]={0x1010, 0x109c};
    for (unsigned i=0; i<sizeof gs_gip/sizeof *gs_gip; ++i) {
        Plug *p=new_device(0,0x3537,gs_gip[i]);
        add_interface(p,0xff,0x47,0xd0,2);
        add_endpoint(p,0x81,64); add_endpoint(p,0x01,64);
        plug_in(p); run(1600); run(400);
        int s=slot_of(0,0);
        EXPECT("scuf_and_gamesir_usb",s>=0 && usb(0)[3]==USB_GIP && p->gip_s_init_seen>=1,
               "GameSir G7 SE/Pro GIP nao abriu com s_init");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        uint8_t gip[18]={0x20,0,1,14, 0x10,0};
        device_sends(0,0x81,gip,sizeof gip); run(20);
        EXPECT("scuf_and_gamesir_usb",(last_frame[s].buttons & CROSS)!=0,"GameSir GIP sem botao A");
        detach_all();
    }
    static const uint16_t gs_xi[]={0x1040, 0x103e, 0x100f};
    for (unsigned i=0; i<sizeof gs_xi/sizeof *gs_xi; ++i) {
        Plug *p=new_device(0,0x3537,gs_xi[i]);
        add_interface(p,0xff,0x5d,1,2);
        add_endpoint(p,0x81,32); add_endpoint(p,0x02,32);
        plug_in(p); run(1600);
        int s=slot_of(0,0);
        EXPECT("scuf_and_gamesir_usb",s>=0 && usb(0)[3]==USB_XINPUT,"GameSir XInput nao abriu");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        uint8_t xi[20]={0,20, 0,0x10};
        device_sends(0,0x81,xi,sizeof xi); run(20);
        EXPECT("scuf_and_gamesir_usb",(last_frame[s].buttons & CROSS)!=0,"GameSir XInput sem botao A");
        detach_all();
    }

    /* 11e. GameSir G7 Pro (3537:100a) em HID de 11 botões: b2=Square e b8=PS não podem ficar mortos! */
    {
        static const uint8_t gs11[]={
            0x05,0x01, 0x09,0x05, 0xa1,0x01,
            0x09,0x30, 0x09,0x31, 0x09,0x33, 0x09,0x34,
            0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x04, 0x81,0x02,
            0x09,0x39, 0x15,0x00, 0x25,0x07, 0x75,0x04, 0x95,0x01, 0x81,0x42,
            0x75,0x04, 0x95,0x01, 0x81,0x03,
            0x05,0x09, 0x19,0x01, 0x29,0x0b, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x0b, 0x81,0x02,
            0x75,0x05, 0x95,0x01, 0x81,0x03,
            0xc0
        };
        Bytes b={.n=sizeof gs11};
        memcpy(b.d,gs11,sizeof gs11);
        Plug *p=new_device(0,0x3537,0x100a);
        add_hid_ep(p,&b,0x81,16);
        plug_in(p); run(1600);
        int s=slot_of(0,0);
        EXPECT("scuf_and_gamesir_usb",s>=0 && usb(0)[3]==USB_HID,"GameSir 11B HID nao abriu");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        uint8_t pkt[7]={128,128,128,128, 8, 0x04, 0x03}; /* b2=Square, b8=PS, b9=L3 */
        device_sends(0,0x81,pkt,sizeof pkt); run(20);
        EXPECT("scuf_and_gamesir_usb",last_frame[s].buttons==(SQUARE|PS|L3),
               "GameSir 3537 11B HID deixou b2 morto ou embaralhou PS/L3");
        detach_all();
    }

    /* 11f. GameSir Tarantula 8K (3537:103c) com descritor > 512 bytes (560 B) + 18 botões Android */
    {
        Bytes b={0};
        PUT(&b,0x05,0x01, 0x09,0x04, 0xa1,0x01, 0x85,0x01,
            0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x35,
            0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x04, 0x81,0x02,
            0x09,0x39, 0x15,0x00, 0x25,0x07, 0x75,0x04, 0x95,0x01, 0x81,0x42,
            0x75,0x04, 0x95,0x01, 0x81,0x03,
            0x05,0x09, 0x19,0x01, 0x29,0x12, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x12, 0x81,0x02,
            0x75,0x06, 0x95,0x01, 0x81,0x03, 0xc0);
        /* Coleções vendor extras passando de 512 bytes no descritor total */
        for (int k=0; k<24; ++k) {
            PUT(&b,0x06,0x00,0xff, 0x09,0x01, 0xa1,0x01, 0x85,(uint8_t)(10+k),
                0x09,0x02, 0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x04, 0xb1,0x02, 0xc0);
        }
        CHK(b.n>512 && b.n<=1024);
        Plug *p=new_device(0,0x3537,0x103c);
        add_hid_ep(p,&b,0x81,64);
        plug_in(p); run(1600);
        int s=slot_of(0,0);
        EXPECT("scuf_and_gamesir_usb",s>=0 && usb(0)[3]==USB_HID,
               "GameSir Tarantula 8K com descritor >512B nao abriu");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        uint8_t pkt[9]={1, 128,128,128,128, 8, 0x09, 0x10, 0x00}; /* b0=Cross, b3=Square, b12=PS */
        device_sends(0,0x81,pkt,sizeof pkt); run(20);
        EXPECT("scuf_and_gamesir_usb",last_frame[s].buttons==(CROSS|SQUARE|PS),
               "GameSir Tarantula 8K 18B perdeu ordem Android");
        detach_all();
    }

    fprintf(stderr,"[PASS] scuf_and_gamesir_usb\n");
}

/* 12. Casos de borda encontrados na revisão completa da 3.2.4:
 *  - GameSir 3537 com 12 botões (DInput) não pode ter b2/b5/L3/R3 destruídos por phone_binds
 *  - Descritor HID composto com Mouse (ID 2) ANTES de Gamepad (ID 1) + Consumer Home (ID 3)
 *  - Switch Pro relatório 0x21 também aplica calibração SPI dos analógicos */
static void audit_edge_cases_usb(void)
{
    /* 12a. GameSir 3537 com 12 botões (DInput): preserva common_binds (b2=Circle, b5=R1, b10=L3, b11=R3) */
    {
        static const uint8_t gs12[]={
            0x05,0x01, 0x09,0x05, 0xa1,0x01,
            0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x35,
            0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x04, 0x81,0x02,
            0x09,0x39, 0x15,0x00, 0x25,0x07, 0x75,0x04, 0x95,0x01, 0x81,0x42,
            0x75,0x04, 0x95,0x01, 0x81,0x03,
            0x05,0x09, 0x19,0x01, 0x29,0x0c, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x0c, 0x81,0x02,
            0x75,0x04, 0x95,0x01, 0x81,0x03,
            0xc0
        };
        Bytes b={.n=sizeof gs12};
        memcpy(b.d,gs12,sizeof gs12);
        Plug *p=new_device(0,0x3537,0x1020);
        add_hid_ep(p,&b,0x81,16);
        plug_in(p); run(1600);
        int s=slot_of(0,0);
        EXPECT("audit_edge_cases_usb",s>=0 && usb(0)[3]==USB_HID,"GameSir 12B DInput nao abriu");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        uint8_t pkt[7]={128,128,128,128, 8, 0x24, 0x04}; /* b2=Circle, b5=R1, b10=L3 */
        device_sends(0,0x81,pkt,sizeof pkt); run(20);
        EXPECT("audit_edge_cases_usb",last_frame[s].buttons==(CIRCLE|R1|L3),
               "GameSir 3537 12B teve common_binds sobrescrito por phone_binds");
        pkt[5]=0x00; pkt[6]=0x08; /* b11=R3 */
        device_sends(0,0x81,pkt,sizeof pkt); run(20);
        EXPECT("audit_edge_cases_usb",last_frame[s].buttons==R3,
               "GameSir 3537 12B nao mapeou b11 para R3");
        detach_all();
    }

    /* 12b. Composto: Mouse (Report ID 2) ANTES de Gamepad (Report ID 1) + Consumer AC Home (Report ID 3) */
    {
        static const uint8_t mouse_first_desc[]={
            /* Coleção Mouse (Report ID 2): 3 botões + X/Y relativos */
            0x05,0x01, 0x09,0x02, 0xa1,0x01, 0x85,0x02,
            0x05,0x09, 0x19,0x01, 0x29,0x03, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x03, 0x81,0x02,
            0x75,0x05, 0x95,0x01, 0x81,0x03,
            0x05,0x01, 0x09,0x30, 0x09,0x31, 0x15,0x81, 0x25,0x7f, 0x75,0x08, 0x95,0x02, 0x81,0x06,
            0xc0,
            /* Coleção Gamepad (Report ID 1): X/Y/Z/Rz + Hat + 12 botões */
            0x05,0x01, 0x09,0x05, 0xa1,0x01, 0x85,0x01,
            0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x35,
            0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x04, 0x81,0x02,
            0x09,0x39, 0x15,0x00, 0x25,0x07, 0x75,0x04, 0x95,0x01, 0x81,0x42,
            0x75,0x04, 0x95,0x01, 0x81,0x03,
            0x05,0x09, 0x19,0x01, 0x29,0x0c, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x0c, 0x81,0x02,
            0x75,0x04, 0x95,0x01, 0x81,0x03,
            0xc0,
            /* Coleção Consumer Control (Report ID 3): AC Home (0x0223) */
            0x05,0x0c, 0x09,0x01, 0xa1,0x01, 0x85,0x03,
            0x0a,0x23,0x02, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x01, 0x81,0x02,
            0x75,0x07, 0x95,0x01, 0x81,0x03,
            0xc0
        };
        Bytes b={.n=sizeof mouse_first_desc};
        memcpy(b.d,mouse_first_desc,sizeof mouse_first_desc);
        Plug *p=new_device(0,0x1949,0x0499);
        add_hid_ep(p,&b,0x81,64);
        plug_in(p); run(1600);
        int s=slot_of(0,0);
        EXPECT("audit_edge_cases_usb",s>=0 && usb(0)[3]==USB_HID,
               "composto Mouse+Gamepad+Consumer nao abriu via USB_HID");
        if (SLOT[s].status!=3) ready(s);
        run(5);
        /* Mouse (ID 2) não pode sequestrar eixos nem botões do gamepad */
        uint8_t mouse_pkt[4]={2, 0x07, 50, 200};
        device_sends(0,0x81,mouse_pkt,sizeof mouse_pkt); run(20);
        EXPECT("audit_edge_cases_usb",
               last_frame[s].buttons==0 && last_frame[s].lx==128 && last_frame[s].ly==128,
               "colecao Mouse (ID 2) sequestrou botoes ou eixos do Gamepad");
        /* Gamepad (ID 1): lx=10, ly=240, b1=Cross */
        uint8_t pad_pkt[8]={1, 10,240,128,128, 8, 0x02, 0x00};
        device_sends(0,0x81,pad_pkt,sizeof pad_pkt); run(20);
        EXPECT("audit_edge_cases_usb",
               last_frame[s].buttons==CROSS && last_frame[s].lx<=15 && last_frame[s].ly>=235,
               "Gamepad (ID 1) nao funcionou apos colecao Mouse (ID 2)");
        /* Consumer AC Home (ID 3) preservado */
        uint8_t home_pkt[2]={3, 0x01};
        device_sends(0,0x81,home_pkt,sizeof home_pkt); run(20);
        EXPECT("audit_edge_cases_usb",(last_frame[s].buttons & PS)!=0,
               "Consumer AC Home (ID 3) foi perdido ao filtrar colecao Mouse");
        detach_all();
    }

    /* 12c. Switch Pro USB: resposta 0x21 (subcomando) também aplica calibração SPI dos analógicos */
    {
        Plug *p=new_device(0,0x057e,0x2009);
        add_interface(p,3,0,0,2);
        add_endpoint(p,0x81,64); add_endpoint(p,0x01,64);
        plug_in(p); run(1600);
        int s=slot_of(0,0);
        EXPECT("audit_edge_cases_usb",s>=0 && usb(0)[3]==USB_SWITCH,"Switch Pro nao abriu");
        if (SLOT[s].status!=3) ready(s);
        run(500);
        uint8_t scal[64]={0};
        scal[0]=0x21; scal[13]=0x90; scal[14]=0x10; scal[15]=0x3d; scal[16]=0x60; scal[19]=18;
        pack12(scal+20,1100,1100); pack12(scal+23,1820,2240); pack12(scal+26,1100,1100);
        pack12(scal+29,2280,1850); pack12(scal+32,1050,1050); pack12(scal+35,1050,1050);
        /* O próprio pacote 0x21 já traz stick em repouso calibrado (1820,2240) / (2280,1850) */
        pack12(scal+6,1820,2240); pack12(scal+9,2280,1850);
        device_sends(0,0x81,scal,sizeof scal); run(20);
        EXPECT("audit_edge_cases_usb",
               last_frame[s].lx==128 && last_frame[s].ly==128 &&
               last_frame[s].rx==128 && last_frame[s].ry==128,
               "relatorio Switch 0x21 ignorou calibracao SPI dos analogicos");
        detach_all();
    }

    fprintf(stderr,"[PASS] audit_edge_cases_usb\n");
}

/* 13. Xbox USB GIP: re-anúncio 0x02 no meio do handshake reinicia gip_stage=0
 *     (não pula s_init 05 20 0f 06) e Xbox One original (045e:02d1) pula s_init. */
static void usb_gip_reannounce_resets_stage(void)
{
    /* 13a. Xbox One S (045e:02ea): 0x02 no meio de s[8]=2 (st=1) deve reiniciar gip_stage */
    {
        Plug *p=new_device(0,0x045e,0x02ea);
        add_interface(p,0xff,0x47,0xd0,2);
        add_endpoint(p,0x81,64); add_endpoint(p,0x01,64);
        plug_in(p);
        /* Escaneia em ~1500ms; avança em passos curtos para pausar logo após s_init (st=1) */
        for (int t=0; t<400 && p->gip_s_init_seen==0; ++t) run(5);
        EXPECT("usb_gip_reannounce_resets_stage",p->gip_s_init_seen==1 && p->gip_pdp_led_seen==0,
               "precondicao: nao pausou no meio do handshake GIP (st=1)");
        int prev_s=p->gip_s_init_seen, prev_led=p->gip_pdp_led_seen;
        /* Injeta anúncio GIP 0x02 como se o controle tivesse reiniciado no cabo */
        uint8_t ann[16]={0x02,0x20,0x01,0x0c};
        device_sends(0,0x81,ann,sizeof ann);
        run(350);
        EXPECT("usb_gip_reannounce_resets_stage",
               p->gip_s_init_seen>prev_s && p->gip_pdp_led_seen>prev_led,
               "re-anuncio GIP 0x02 no meio do handshake pulou s_init ou LED no Xbox One S");
        detach_all();
    }
    /* 13b. Xbox One original (045e:02d1): não envia s_init (05 20 0f 06), só LED on */
    {
        Plug *p=new_device(0,0x045e,0x02d1);
        add_interface(p,0xff,0x47,0xd0,2);
        add_endpoint(p,0x81,64); add_endpoint(p,0x01,64);
        plug_in(p); run(1900);
        EXPECT("usb_gip_reannounce_resets_stage",
               p->gip_power_seen>=1 && p->gip_s_init_seen==0 && p->gip_pdp_led_seen>=1,
               "Xbox One 2013 (045e:02d1) recebeu s_init desnecessario ou ficou sem LED");
        detach_all();
    }
    fprintf(stderr,"[PASS] usb_gip_reannounce_resets_stage\n");
}

int main(int argc,char **argv)
{
    CHK(argc>=2);
    mount_elf(1,argv[1]);
    report_size_over_32();
    hid_interface_beyond_four();
    ds3_clone_wakeup();
    gip_xbox_one_s_init();
    switch_usb_spi_cal_and_180hz();
    powera_xbox_series_init();
    nacon_pro2_and_new_pads();
    switch_usb_stick_and_user_cal();
    ds4_dongle_cal_and_razer_mobile();
    arcade_sticks_four_models();
    scuf_and_gamesir_usb();
    audit_edge_cases_usb();
    usb_gip_reannounce_resets_stage();
    unmount_elf();
    if (failures) {
        fprintf(stderr,"compat_usb: %d falha(s)\n",failures);
        return 1;
    }
    printf("OK %lu verificações de compatibilidade USB (3.2.4)\n",verify_count);
    return 0;
}

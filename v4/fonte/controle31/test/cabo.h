/* SPDX-License-Identifier: GPL-3.0-or-later
 * Barramento USB simulado, para testar desde a descoberta do aparelho.
 *
 * Reproduz a regra das leituras por /dev/ugen no FreeBSD: uma leitura só
 * termina com um pacote menor que o máximo do endpoint ou quando chega tudo
 * o que foi pedido. Um pacote maior que o espaço livre termina em erro.
 * Nenhum aparelho real é aberto.
 */
#ifndef AP31_CABO_H
#define AP31_CABO_H
#ifndef SIMULATED_BUS
#define SIMULATED_BUS
#endif
#include "bench.h"

enum { PLUGS=2, PIPES=16, QUEUE_SIZE=64, FIRST_FD=700 };
enum { PIPE_IDLE, PIPE_READING, PIPE_READY };
typedef struct { uint8_t d[1024]; int n; } Bytes;
typedef struct {
    void **buffer;
    uint32_t *length, frames, done;
    uint16_t flags, timeout, isoc;
    int status;
} Transfer;
_Static_assert(sizeof(Transfer)==0x28 && offsetof(Transfer,status)==0x20,"usb_fs_endpoint");
typedef struct {
    uint8_t address;
    int packet, size[QUEUE_SIZE];
    uint8_t data[QUEUE_SIZE][256];
    unsigned head, tail;
} Endpoint;
typedef struct {
    int plugged, opened, bus, address;
    uint8_t device[18];
    Bytes config, report[8];
    Endpoint in[8];
    int inputs, interfaces;
    Transfer *transfers;
    int count;
    struct { uint8_t address; int max, wanted, got, state; } pipe[PIPES];
    int refuse;            /* endereço do endpoint que não abre */
    int reads, overflows;  /* leituras entregues e pacotes que não couberam */
    int commands;
    int sleeps, woken;     /* só manda botões depois do pedido de início */
    int ignores;           /* deixa esse pedido sem resposta, e o sistema espera 5 s */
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
        CHK(n>0 && n<=p->pipe[i].max);
        ++p->commands;
        p->pipe[i].state=PIPE_READY;
        return 0;
    }
    p->pipe[i].wanted=n;
    p->pipe[i].got=0;
    p->pipe[i].state=PIPE_READING;
    if (n<1 || n>p->pipe[i].max) {
        t->status=4;
        p->pipe[i].state=PIPE_READY;
    }
    return 0;
}

static int bus_ioctl(int fd,unsigned long request,void *data)
{
    Plug *p=plug_of(fd);
    uint8_t *d=data;
    if (!p || !p->plugged) { errno=ENXIO; return -1; }
    switch ((uint32_t)request) {
    case 0x40125569u:                                  /* descritor do aparelho */
        memcpy(d,p->device,18);
        return 0;
    case 0xc020556du: {                                /* descritor completo */
        void *to; uint16_t max,n=(uint16_t)p->config.n;
        memcpy(&to,d,8); memcpy(&max,d+10,2);
        if (n>max) n=max;
        memcpy(to,p->config.d,n); memcpy(d+12,&n,2);
        return 0;
    }
    case 0xc018556fu: {                                /* pedido de controle */
        void *to; uint16_t value,index,length,n=0;
        memcpy(&to,d,8); memcpy(&value,d+0xf,2); memcpy(&index,d+0x11,2); memcpy(&length,d+0x13,2);
        if (d[0xd]==0x81 && d[0xe]==6 && value==0x2200 && index<p->interfaces && p->report[index].n) {
            n=(uint16_t)(p->report[index].n<length?p->report[index].n:length);
            memcpy(to,p->report[index].d,n);
        } else if ((p->sleeps || p->ignores) && d[0xd]==0xc1 && d[0xe]==1 && value==0x100 && !index && length==20) {
            ++p->woken;
            if (p->ignores) { bench_us+=5000000; errno=EIO; return -1; }
            memset(to,0,n=20);
        } else if (d[0xd]!=0x21) { errno=EIO; return -1; }
        memcpy(d+10,&n,2);
        return 0;
    }
    case 0x801055c3u:                                  /* prepara as transferências */
        memcpy(&p->transfers,d,8);
        p->count=d[8];
        CHK(p->count>0 && p->count<=PIPES);
        memset(p->pipe,0,sizeof p->pipe);
        return 0;
    case 0xc01055c5u: {                                /* abre um endpoint */
        uint32_t max,frames;
        memcpy(&max,d,4); memcpy(&frames,d+4,4);
        int i=d[11],address=d[12];
        CHK(p->transfers && frames==1);
        if (i>=p->count || address==p->refuse || p->pipe[i].address) { errno=EINVAL; return -1; }
        for (int j=0; j<p->count; ++j) if (p->pipe[j].address==address) { errno=EBUSY; return -1; }
        Endpoint *e=endpoint(p,address);
        if ((address&0x80) && !e) { errno=EINVAL; return -1; }
        int packet=e?e->packet:64;
        p->pipe[i].address=(uint8_t)address;
        p->pipe[i].max=((int)max+packet-1)/packet*packet;
        return 0;
    }
    case 0x800155c0u: return bus_transfer(p,d[0]);     /* começa */
    case 0x800155c1u:                                  /* para */
        if (d[0]<PIPES) p->pipe[d[0]].state=PIPE_IDLE;
        return 0;
    case 0x400155c2u:                                  /* entrega uma terminada */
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
        p->transfers=NULL;p->count=0;
        memset(p->pipe,0,sizeof p->pipe);
        return 0;
    }
    errno=ENOTTY;
    return -1;
}

/* Um intervalo de consulta: cada leitura aberta recebe no máximo um pacote. */
static void bus_frame(void)
{
    for (int k=0; k<PLUGS; ++k) {
        Plug *p=&plug[k];
        if (!p->plugged || !p->opened || (p->sleeps && !p->woken)) continue;
        for (int i=0; i<p->count; ++i) {
            if (p->pipe[i].state!=PIPE_READING) continue;
            Endpoint *e=endpoint(p,p->pipe[i].address);
            if (!e || e->head==e->tail) continue;
            unsigned q=e->head++%QUEUE_SIZE;
            int n=e->size[q],room=p->pipe[i].wanted-p->pipe[i].got;
            if (n>room) {
                ++p->overflows;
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

/* O aparelho escreve um relatório, dividido em pacotes do tamanho do endpoint. */
static void device_sends(int k,int address,const uint8_t *d,int n)
{
    Endpoint *e=endpoint(&plug[k],address);
    CHK(e && n>0);
    while (n>0) {
        int size=n<e->packet?n:e->packet;
        CHK(e->tail-e->head<QUEUE_SIZE);
        memcpy(e->data[e->tail%QUEUE_SIZE],d,(size_t)size);
        e->size[e->tail++%QUEUE_SIZE]=size;
        d+=size;n-=size;
    }
}

/* Pacote vazio, que pode encerrar um relatório do tamanho exato dos pacotes. */
static void device_ends(int k,int address)
{
    Endpoint *e=endpoint(&plug[k],address);
    CHK(e && e->tail-e->head<QUEUE_SIZE);
    e->size[e->tail++%QUEUE_SIZE]=0;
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
static int add_interface(Plug *p,int class,int subclass,int protocol,int endpoints)
{
    int i=p->interfaces++;
    CHK(i<8);
    PUT(&p->config,9,4,(uint8_t)i,0,(uint8_t)endpoints,(uint8_t)class,(uint8_t)subclass,(uint8_t)protocol,0);
    return i;
}
/* Interface HID comum, com o descritor de relatório já preenchido. */
static int add_hid(Plug *p,const Bytes *report,int packet)
{
    int i=add_interface(p,3,0,0,1);
    PUT(&p->config,9,0x21,0x11,1,0,1,0x22,(uint8_t)report->n,(uint8_t)(report->n>>8));
    p->report[i]=*report;
    add_endpoint(p,0x81+i,packet);
    return i;
}
static void plug_in(Plug *p)
{
    p->config.d[2]=(uint8_t)p->config.n;
    p->config.d[3]=(uint8_t)(p->config.n>>8);
    p->config.d[4]=(uint8_t)p->interfaces;
    p->plugged=1;
}

static void usb_loop(void)
{
    FN(0x285dbd,void(*)(int64_t,int))(bench_us,1);
}
/* Passa o tempo em passos de 1 ms: barramento, laço USB e saída. */
static void run(int ms)
{
    while (ms-->0) {
        bus_frame();
        usb_loop();
        advance(1000);
    }
}
static int slot_of(int index,int sub)
{
    const uint8_t *s=usb_sub(index,sub);
    return s[0] && s[1]<PLAYERS ? s[1] : -1;
}
static int players(void)
{
    int n=0;
    for (int s=0; s<PLAYERS; ++s) n+=PROFILE[s].active;
    return n;
}
static void unplug(int k)
{
    plug[k].plugged=0;
    run(5);
    CHK(!usb(0)[0] || k);
    plug[k]=(Plug){0};
}
/* Conecta e espera a varredura encontrar o aparelho no nó 0. Desde a 3.2.3, um
 * aparelho igual ao que acabou de sair volta para o mesmo controle virtual. */
static int attach(Plug *p)
{
    plug_in(p);
    run(1600);
    CHK(usb(0)[0]==1);
    int s=slot_of(0,0);
    CHK(s>=0);
    if (SLOT[s].status!=3) ready(s);
    run(3);
    return s;
}
#endif

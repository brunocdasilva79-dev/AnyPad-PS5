/* SPDX-License-Identifier: GPL-3.0-or-later
 * Erros vistos nos registros do console e corrigidos na 3.2.2 e na 3.2.3. O laço do
 * AnyPad roda inteiro, com um chip Bluetooth simulado que é dividido com o
 * PS5: quem está lendo na hora recebe o evento. Tudo é simulado, com endereços
 * inventados. Não substitui o teste com os controles no console.
 */
#define SIMULATED_BUS
#include "radio.h"

enum { CHIP_FD=700, EVENT_READS=40, DATA_READS=20, ACTIVE=0x11708 };
enum { READING, DS4_ONLY, IDLE, WINDOW };
enum { INQUIRY=0x401, CANCEL=0x402, DISCONNECT=0x406, ACCEPT=0x409, REFUSE=0x40a, LE_CONNECT=0x200d };
#define MODE VAR(0x99a90,int)

/* ---- Chip dividido entre o AnyPad e o PS5 ---- */

typedef struct { int op,n; uint8_t d[96]; } Command;
static uint8_t chip[0x36000] __attribute__((aligned(16)));
static Command sent[256], data[256];
static int sents, datas, notices, console_got;
static uint32_t chip_events;
static struct { uint8_t d[64]; int n; } inbox[32];
static unsigned in_head, in_tail;

static void keep(Command *list,int *n,int op,const void *d,int size)
{
    CHK(*n<256 && size>=0 && size<=96);
    Command *c=&list[(*n)++];
    *c=(Command){.op=op,.n=size};
    if (size) memcpy(c->d,d,(size_t)size);
}
static int bus_open(const char *path,int flags,...) { (void)path;(void)flags; errno=ENXIO; return -1; }
static int bus_close(int fd) { return close(fd); }
static int bus_ioctl(int fd,unsigned long request,void *arg)
{
    uint8_t *d=arg;
    if (fd!=CHIP_FD) { errno=ENXIO; return -1; }
    switch ((uint32_t)request) {
    case 0x40205505u:                                  /* contadores do aparelho */
        memset(d,0,32);
        memcpy(d+12,&chip_events,4);
        return 0;
    case 0x800155c0u: return 0;                        /* começa uma leitura */
    case 0x800155c1u: chip[ACTIVE+d[0]]=0; return 0;   /* devolve uma leitura */
    case 0xc018556fu: {                                /* comando para o chip */
        const uint8_t *p; memcpy(&p,d,8);
        keep(sent,&sents,p[0]|p[1]<<8,p+3,p[2]);
        return 0;
    }
    }
    errno=ENOTTY;
    return -1;
}

static int chip_data(void *ctx,const uint8_t *d,int n)
{
    (void)ctx;
    keep(data,&datas,d[6]|d[7]<<8,d+8,n-8);
    return 1;
}
static int chip_wait(void *ctx) { (void)ctx; return 0; }
static int chip_event(void *ctx,uint8_t *d,int size)
{
    (void)ctx;
    if (in_head==in_tail) return 0;
    unsigned i=in_head++%COUNT(inbox);
    CHK(inbox[i].n<=size);
    memcpy(d,inbox[i].d,(size_t)inbox[i].n);
    FN(0x216b5,void *(*)(uint8_t *,int))(d,inbox[i].n);
    return inbox[i].n;
}
static int chip_no_data(void *ctx,uint8_t *d,int size) { (void)ctx;(void)d;(void)size; return 0; }
/* Os comandos passam pela função original, que encerra a pausa quando o AnyPad
 * volta a usar o chip. */
static const void *transport[]={BASE+0x214ae,chip_data,chip_wait,chip_event,chip_no_data,NULL,NULL};

static char last_notice[256];
static int notice(const char *format,...)
{
    va_list list;
    va_start(list,format);
    vsnprintf(last_notice,sizeof last_notice,format,list);
    va_end(list);
    ++notices;
    return 0;
}
static int nothing(void) { return 0; }

/* O PS5 só recebe quando nenhuma leitura de evento do AnyPad está aberta. */
static int console_reads(void)
{
    for (int i=0; i<EVENT_READS; ++i) if (chip[ACTIVE+i]) return 0;
    return 1;
}
static int arrives(const uint8_t *d,int n)
{
    ++chip_events;
    if (console_reads()) { ++console_got; return 1; }
    CHK(in_tail-in_head<COUNT(inbox) && n<=64);
    memcpy(inbox[in_tail%COUNT(inbox)].d,d,(size_t)n);
    inbox[in_tail++%COUNT(inbox)].n=n;
    return 0;
}
static void loop(int ms)
{
    while (ms-->0) {
        bench_us+=1000;
        FN(0x6250,void(*)(void *))(host);
    }
}
static int asked(int op)
{
    int n=0;
    for (int i=0; i<sents; ++i) n+=sent[i].op==op;
    return n;
}
static void forget(void) { sents=datas=notices=0; }

static void clear_state(void)
{
    /* Estado Bluetooth da base, entre os contadores e o fim das janelas. */
    memset(BASE+0xa0320,0,0x3c0);
    memset(chip,0,sizeof chip);
    memset(host,0,sizeof host);
    in_head=in_tail=0;
    *(int *)chip=CHIP_FD;
    memset(chip+ACTIVE,1,EVENT_READS+DATA_READS);
    *(int *)(chip+0x11748)=EVENT_READS;
    *(int *)(chip+0x1174c)=DATA_READS;
    *(const void **)host=transport;
    *(void **)(host+8)=chip;
    *(void **)(host+0x10)=BASE+0x16290;
    *(void **)(host+0x18)=BASE+0x281a41;
    *(void **)(host+0x20)=BASE+0x22b8a;
    *(int *)(host+0x6de0)=*(int *)(host+0x6de4)=8;     /* espaço para dados */
    MODE=READING;
    VAR(0x99a94,int)=1;                                /* o chip é do console */
    VAR(0x99aa0,int64_t)=0;
    VAR(0xa0428,int)=1;
    VAR(0xa0560,int)=1;
    loop(3);
    forget();
}

/* ---- DualSense original ---- */

/* O DualSense procura o console. Diz se foi o PS5 quem recebeu a chamada. */
static int dualsense_calls(void)
{
    static const uint8_t call[]={4,10,0x61,0x62,0x63,0x64,0x65,0x66,0x08,0x25,0x00,1};
    int console=arrives(call,sizeof call);
    int refused=asked(REFUSE);
    loop(300);
    CHK(asked(REFUSE)==refused+!console);
    return console;
}
static void same_pad_calls(void)
{
    uint8_t call[]={4,10,0,0,0,0,0,0,0x08,0x25,0x00,1};
    memcpy(call+2,saved,6);
    CHK(!arrives(call,sizeof call));
    loop(20);
}
static void console_turns_off(void) { FN(0x22083,void(*)(int64_t,int64_t))(0x30300,now_ms()); }
static int window_ms(int limit)
{
    int ms=0;
    while (MODE==WINDOW && ms<limit) { loop(10); ms+=10; }
    return ms;
}

/* No teste da 3.2.2 no console, a espera para ajudar o DualSense deixou os
 * outros controles sem resposta por quase quatro minutos. Valem de novo os
 * tempos da 3.0.1, com ou sem controle do AnyPad ligado. */
static void after_turning_off(void)
{
    for (int in_use=0; in_use<2; ++in_use) {
        clear_state();
        save_pad(0,saved,0x054c,0x09cc);
        save_pad(1,(const uint8_t[]){1,2,3,4,5,11},OTHER_VID,1);
        if (in_use) {
            connect_pad(1,4,OTHER_VID,1,0x80);
            memcpy(bt_link(0)+4,(const uint8_t[]){1,2,3,4,5,11},6);
        }
        loop(1000);
        CHK(MODE==READING);
        console_turns_off();
        CHK(MODE==WINDOW && window_ms(60000)<=1510 && MODE==READING);
        loop(100);
        forget();
        same_pad_calls();
        CHK(asked(ACCEPT)==1);
        memset(bt_link(0),0,0x18e8);
        memset(bt_link(1),0,0x18e8);
        if (in_use) drop(0);
    }
}
static void after_missed_call(void)
{
    clear_state();
    save_pad(0,saved,0x054c,0x09cc);
    save_pad(1,(const uint8_t[]){1,2,3,4,5,11},OTHER_VID,1);
    loop(1000);
    CHK(!dualsense_calls());
    CHK(window_ms(200000)<=30000 && MODE==READING);
    loop(100);
    forget();
    same_pad_calls();
    CHK(asked(ACCEPT)==1);
    memset(bt_link(0),0,0x18e8);
}
/* Procurar controles na página devolve o chip ao AnyPad na hora. */
static void search_ends_window(void)
{
    clear_state();
    save_pad(1,saved,OTHER_VID,1);
    loop(1000);
    CHK(!dualsense_calls());
    loop(5000);
    CHK(MODE==WINDOW);
    *(int64_t *)(host+0x73f8)=now_ms()+60000;
    loop(20);
    CHK(MODE==READING && !console_reads());
}

/* ---- Procurar um controle com outro ligado ---- */

static void owner_searches(void) { FN(0x5f10,void(*)(void *,int))(host,60); }
/* Com um controle BLE em uso, a busca dos controles comuns (PS4, modo Nintendo)
 * nunca começava. O dono apertou o botão duas vezes e nada foi procurado. */
static void search_with_pad_in_use(void)
{
    for (int slot=0; slot<PLAYERS; ++slot) {
        clear_state();
        save_pad(1,saved,OTHER_VID,1);
        uint8_t *l=connect_pad(1,4,OTHER_VID,1,0x80);
        if (slot) { memcpy(bt_link(slot),l,0x18e8); memset(l,0,0x18e8); }
        loop(3000);
        CHK(MODE==READING);
        forget();
        owner_searches();
        loop(3000);
        CHK(asked(INQUIRY)==1);
        memset(bt_link(slot),0,0x18e8);
        drop(0);
    }
}
/* Enquanto o BLE ainda conecta, o chip recusa a outra busca: ela para e volta
 * depois que ele fica pronto. */
static void search_waits_for_setup(void)
{
    clear_state();
    save_pad(1,saved,OTHER_VID,1);
    loop(100);
    owner_searches();
    loop(100);
    CHK(asked(INQUIRY)==1 && !asked(CANCEL));
    uint8_t *l=connect_pad(1,4,OTHER_VID,1,0x80);
    *(int *)(l+0x580)=0;
    forget();
    loop(2000);
    CHK(asked(CANCEL)==1 && !asked(INQUIRY));
    *(int *)(l+0x580)=1;
    loop(3000);
    CHK(asked(INQUIRY)==1);
    memset(l,0,0x18e8);
    drop(0);
}

/* ---- Botão que se soltava sozinho ---- */

static void repeats(const uint8_t *d,int n,int ms)
{
    for (int t=0; t<ms; t+=15) { report_bt(0,d,n); loop(15); }
}
static int released_after(int ms)
{
    for (int t=0; t<ms; ++t) { loop(1); if (!last_frame[0].buttons) return t; }
    return -1;
}

/* Controle BLE só avisa quando algo muda. Silêncio com o botão apertado é
 * normal, e o próprio chip avisa quando a ligação cai. */
static void held_on_low_energy(void)
{
    clear_state();
    generic(1);
    repeats(rest,7,45);
    repeats(held,7,1500);
    CHK(last_frame[0].buttons);
    CHK(released_after(5000)<0);
    repeats(rest,7,30);
    CHK(!last_frame[0].buttons);
    repeats(held,7,1500);
    CHK(last_frame[0].buttons);
    static const uint8_t lost[]={5,4,0,0x80,0x00,8};
    CHK(!arrives(lost,sizeof lost));
    loop(20);
    CHK(!SLOT[0].status);
}
/* No Bluetooth clássico, duas pausas com volta provam que o controle se cala
 * parado. Antes disso, e em cada ligação nova, vale a proteção. */
static void held_on_classic(void)
{
    /* Genérico e Xbox, que também só avisam quando algo muda. */
    static const uint8_t xbox_rest[17]={1,0,0x80,0,0x80,0,0x80,0,0x80};
    uint8_t xbox_held[17];
    memcpy(xbox_held,xbox_rest,17);
    xbox_held[14]=1;
    clear_state();
    for (int k=0; k<4; ++k) {
        const uint8_t *still=rest,*press=held;
        int n=7;
        if (k&1) {
            connect_pad(0,2,0x045e,0x02fd,0x40);
            still=xbox_rest;press=xbox_held;n=17;
        } else generic(0);
        repeats(still,n,1500);
        loop(400);
        repeats(press,n,1500);
        CHK(last_frame[0].buttons);
        int ms=released_after(5000);
        CHK(ms>=0 && ms<=250);
        repeats(press,n,1500);
        CHK(last_frame[0].buttons);
        CHK(released_after(5000)<0);
        drop(0);
    }
}
/* DualShock 4 manda sempre. Se calou, é defeito: soltar continua certo. */
static void held_on_ds4(void)
{
    clear_state();
    connect_pad(0,0,0x054c,0x09cc,0x40);
    uint8_t d[10]={1,128,128,128,128,8};
    for (int k=0; k<4; ++k) {
        d[5]=8;repeats(d,10,45);
        d[5]=0x28;repeats(d,10,1500);
        CHK(last_frame[0].buttons);
        int ms=released_after(5000);
        CHK(ms>=0 && ms<=250);
    }
    drop(0);
}

/* ---- Controle sem botões ---- */

static const uint8_t bare_format[]={
    5,1,9,5,0xa1,1,9,0x30,9,0x31,0x15,0,0x26,255,0,0x75,8,0x95,2,0x81,2,0xc0
};
static void without_buttons(void)
{
    static const uint8_t only_hat[]={5,1,9,4,0xa1,1,9,0x39,0x15,0,0x25,7,0x75,4,0x95,1,0x81,0x42,
                                     0x75,4,0x95,1,0x81,3,0xc0};
    static const uint8_t one_button[]={5,1,9,4,0xa1,1,9,0x30,9,0x31,0x15,0,0x26,255,0,0x75,8,0x95,2,0x81,2,
                                       5,9,9,1,0x15,0,0x25,1,0x75,1,0x95,1,0x81,2,0x75,7,0x95,1,0x81,3,0xc0};
    static const uint8_t listed[]={5,1,9,4,0xa1,1,9,0x30,9,0x31,0x15,0,0x26,255,0,0x75,8,0x95,2,0x81,2,
                                   5,9,0x19,0,0x29,12,0x15,0,0x25,12,0x75,8,0x95,4,0x81,0,0xc0};
    static const uint8_t directions[]={5,1,9,5,0xa1,1,0x19,0x90,0x29,0x93,0x15,0,0x25,1,0x75,1,0x95,4,0x81,2,
                                       0x75,4,0x95,1,0x81,3,0xc0};
    clear_state();
    uint8_t *l=bt_link(0),*ctx=l+0x9d0;
    CHK(prepare(ctx,common_format,sizeof common_format,OTHER_VID,3)==1);
    CHK(prepare(ctx,only_hat,sizeof only_hat,OTHER_VID,4)==1);
    CHK(prepare(ctx,one_button,sizeof one_button,OTHER_VID,5)==1);
    CHK(prepare(ctx,listed,sizeof listed,OTHER_VID,6)==1);
    CHK(prepare(ctx,directions,sizeof directions,OTHER_VID,7)==1);
    static uint8_t cable[2048];
    CHK(prepare(cable,common_format,sizeof common_format,OTHER_VID,3)==1);
    CHK(!notices);
    CHK(prepare(ctx,bare_format,sizeof bare_format,OTHER_VID,8)==0);
    CHK(prepare(cable,bare_format,sizeof bare_format,OTHER_VID,8)==0);
}

static void advertise(const uint8_t address[6])
{
    uint8_t d[]={0x3e,21,2,1,0,0,0,0,0,0,0,0,9,2,1,6,5,2,0x12,0x18,0x0f,0x18,0xc4};
    memcpy(d+6,address,6);
    arrives(d,sizeof d);
    loop(20);
}
/* Salvo, mas no modo errado: sem descanso, o AnyPad chamaria e recusaria o
 * controle sem parar, ocupando o chip. */
static void wrong_mode_rests(void)
{
    static const uint8_t other[6]={1,2,3,4,5,11};
    clear_state();
    save_pad(1,saved,OTHER_VID,8);
    save_pad(1,other,OTHER_VID,9);
    loop(1000);
    CHK(MODE==READING);
    uint8_t *l=bt_link(0);
    for (int k=0; k<3; ++k) {
        advertise(saved);
        CHK(asked(LE_CONNECT)==k+1);
        CHK(*(int *)l && !memcmp(l+4,saved,6));
        CHK(prepare(l+0x9d0,bare_format,sizeof bare_format,OTHER_VID,8)==0);
        memset(l,0,0x18e8);
        for (int i=0; i<50; ++i) advertise(saved);
        CHK(asked(LE_CONNECT)==k+1);
        CHK(notices==1 && strstr(last_notice,"6b6b:0008") && !strchr(last_notice,'%'));
        loop(60000);
    }
    /* Os outros controles salvos continuam sendo chamados. */
    advertise(saved);
    CHK(prepare(l+0x9d0,bare_format,sizeof bare_format,OTHER_VID,8)==0);
    memset(l,0,0x18e8);
    int before=asked(LE_CONNECT);
    advertise(other);
    CHK(asked(LE_CONNECT)==before+1 && !memcmp(l+4,other,6));
    memset(l,0,0x18e8);
    /* Na busca pedida pelo dono o aviso volta, mas não a cada tentativa. */
    forget();
    *(int64_t *)(host+0x73f8)=now_ms()+60000;
    for (int t=0; t<58000; t+=100) {
        advertise(saved);
        if (*(int *)l) {
            CHK(prepare(l+0x9d0,bare_format,sizeof bare_format,OTHER_VID,8)==0);
            memset(l,0,0x18e8);
        }
        loop(80);
    }
    CHK(asked(LE_CONNECT)>=4 && asked(LE_CONNECT)<=6 && notices>=1 && notices<=2);
}

/* ---- DualShock 4 ---- */

static int control_asks(int from,uint8_t id)
{
    for (int i=from; i<datas; ++i)
        if (data[i].op==0x51 && data[i].n==2 && data[i].d[0]==0x43 && (!id || data[i].d[1]==id))
            return i;
    return -1;
}
static uint8_t *ds4(void)
{
    uint8_t *l=connect_pad(0,0,0x054c,0x09cc,1);
    *(int *)(l+0x11d0)=*(int *)(l+0x11d4)=*(int *)(l+0x11d8)=*(int *)(l+0x11dc)=0;
    *(int64_t *)(l+0x11e8)=0;
    return l;
}
/* Pedir um relatório de recurso pelo canal de controle é o outro jeito de o
 * DualShock 4 sair do modo básico, além do comando de saída. */
static void full_report_request(void)
{
    clear_state();
    uint8_t *l=ds4();
    loop(200);
    CHK(datas>=1 && data[0].op==0x53 && data[0].d[0]==0xa2 && data[0].d[1]==0x11);
    CHK(control_asks(0,2)>=0);
    loop(6000);
    CHK(control_asks(0,2)>=0 && control_asks(0,5)>=0);
    int n=datas;
    CHK(n<=10);
    loop(3000);
    CHK(datas==n);
    drop(0);
    /* Já no modo completo, não pede de novo. */
    clear_state();
    l=ds4();
    loop(200);
    *(int *)(l+0x11dc)=1;
    n=datas;
    loop(6000);
    CHK(control_asks(n,0)<0);
    drop(0);
    /* Sem o canal de controle, só o comando de sempre. */
    clear_state();
    l=ds4();
    *(int *)(l+0x52c)=2;
    loop(200);
    CHK(datas>=1 && control_asks(0,0)<0);
    drop(0);
}
static int order_of(int op)
{
    for (int i=0; i<sents; ++i) if (sent[i].op==op) return i;
    return -1;
}
/* No registro, a ligação velha ficou 5 s aberta no chip junto com a nova. */
static void old_link_is_closed(void)
{
    clear_state();
    save_pad(0,saved,0x054c,0x09cc);
    save_pad(1,(const uint8_t[]){1,2,3,4,5,11},OTHER_VID,1);
    connect_pad(0,0,0x054c,0x09cc,0x123);
    loop(1000);
    CHK(MODE==READING);
    forget();
    same_pad_calls();
    int closed=order_of(DISCONNECT),accepted=order_of(ACCEPT);
    CHK(accepted>=0 && !memcmp(sent[accepted].d,saved,6));
    CHK(closed>=0 && closed<accepted && sent[closed].n==3);
    CHK(sent[closed].d[0]==0x23 && sent[closed].d[1]==1 && sent[closed].d[2]==0x13);
    CHK(asked(DISCONNECT)==1 && asked(ACCEPT)==1);
    memset(bt_link(0),0,0x18e8);
}
/* Se o PS5 recebeu eventos depois daquela ligação, o número dela pode já ser
 * do DualSense. Nesse caso não pode mandar fechar. */
static void old_number_may_be_reused(void)
{
    clear_state();
    save_pad(0,saved,0x054c,0x09cc);
    save_pad(1,(const uint8_t[]){1,2,3,4,5,11},OTHER_VID,1);
    connect_pad(0,0,0x054c,0x09cc,0x123);
    loop(1000);
    console_turns_off();
    CHK(MODE==WINDOW);
    window_ms(60000);
    loop(100);
    forget();
    same_pad_calls();
    CHK(asked(ACCEPT)==1 && !asked(DISCONNECT));
    memset(bt_link(0),0,0x18e8);
}

#define RUN(f) do { fprintf(stderr,"%s\n",#f); f(); } while(0)
int main(int argc,char **argv)
{
    CHK(argc==2);
    mount_elf(1,argv[1]);
    CHK(mprotect(BASE,0x24000,PROT_READ|PROT_WRITE)==0);
    jump(0x13fe0,(void *)notice);
    jump(0x230bb,(void *)nothing);                     /* leitura do kernel do PS5 */
    CHK(mprotect(BASE,0x24000,PROT_READ|PROT_EXEC)==0);
    const char *only=getenv("PARTE");
#define PART(name,f) if (!only || !strcmp(only,name)) RUN(f)
    PART("espera",after_turning_off);
    PART("espera",after_missed_call);
    PART("espera",search_ends_window);
    PART("busca",search_with_pad_in_use);
    PART("busca",search_waits_for_setup);
    PART("botao",held_on_low_energy);
    PART("botao",held_on_classic);
    PART("botao",held_on_ds4);
    PART("sem",without_buttons);
    PART("sem",wrong_mode_rests);
    PART("ps4",full_report_request);
    PART("volta",old_link_is_closed);
    PART("volta",old_number_may_be_reused);
    unmount_elf();
    printf("console: %lu conferências, OK\n",verify_count);
    return 0;
}

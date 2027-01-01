/* SPDX-License-Identifier: GPL-3.0-or-later
 * A fila do chip Bluetooth. O AnyPad deixa 40 leituras de eventos e 20 de dados
 * esperando, e o PS5 deixa a dele no mesmo lugar. Cada pacote vai para a leitura
 * que está na frente. O código USB e Bluetooth é o do ELF, com o chip e os
 * controles simulados e endereços inventados. Não substitui o teste no console.
 */
#define SIMULATED_BUS
#include "radio.h"

enum { CHIP_FD=700, EVENT_READS=40, DATA_READS=20, OUT=60, READ_SIZE=0x44c, CONSOLE=-1 };
enum { BUSY=0x11708, LENGTH=0xba8, BUFFER=0xca0 };
enum { HARMLESS=0x1009 };

static uint8_t ctx[0x36000] __attribute__((aligned(16)));

/* ---- Fila de leituras ---- */

typedef struct { int who[128]; unsigned head,tail; int taken; } Line;
static Line line[2];                       /* 0 eventos, 1 dados */
static int console_on, finished[256];
static unsigned fin_head, fin_tail;
typedef struct { int64_t at; int data,n,used; unsigned order; uint8_t d[280]; } Radio;
static Radio air[128];
static unsigned order;
static int lose_code, lose_op, lost_code;  /* perder de propósito um evento */
static uint8_t taken_first[2][8];          /* o primeiro que o PS5 levou */
static int taken_last;                     /* o último evento que o PS5 levou */

static void enter(Line *l,int who) { CHK(l->tail-l->head<128); l->who[l->tail++%128]=who; }
static void leave(Line *l,int who)
{
    unsigned to=l->head;
    for (unsigned i=l->head; i!=l->tail; ++i)
        if (l->who[i%128]!=who) l->who[to++%128]=l->who[i%128];
    l->tail=to;
}
static int before_console(const Line *l)   /* leituras do AnyPad na frente da do PS5 */
{
    for (unsigned i=l->head; i!=l->tail; ++i) if (l->who[i%128]==CONSOLE) return (int)(i-l->head);
    return -1;
}
static void send_later(int data,int ms,const uint8_t *d,int n)
{
    int i=0;
    while (i<COUNT(air) && air[i].used) ++i;
    CHK(i<COUNT(air) && n>0 && n<=(int)sizeof air[i].d);
    air[i]=(Radio){.at=now_ms()+ms,.data=data,.n=n,.used=1,.order=order++};
    memcpy(air[i].d,d,(size_t)n);
}
/* Falso quando ninguém está lendo: o chip segura o pacote. */
static int deliver(const Radio *p)
{
    Line *l=&line[p->data];
    int step=p->data ? READ_SIZE : 64;
    if ((int)(l->tail-l->head)<(p->n+step-1)/step) return 0;
    if (!p->data && lose_code==p->d[0] &&
        (!lose_op || (p->d[0]==0x0e ? p->d[3]|p->d[4]<<8 : p->d[4]|p->d[5]<<8)==lose_op)) {
        lost_code=lose_code;
        lose_code=lose_op=0;
        return 1;
    }
    for (int at=0; at<p->n; at+=step) {
        int who=l->who[l->head++%128], n=p->n-at<step ? p->n-at : step;
        if (who==CONSOLE) {
            if (getenv("VER")) fprintf(stderr,"    %ld o PS5 levou %02x %02x %02x %02x %02x\n",now_ms(),p->d[0],p->d[1],p->d[2],p->d[3],p->d[4]);
            if (!p->data) taken_last=p->d[0];
            if (!l->taken++) memcpy(taken_first[p->data],p->d+at,(size_t)(n<8 ? n : 8));
            enter(l,CONSOLE);              /* o PS5 volta a ler na hora */
            continue;
        }
        if (getenv("VER") && p->data) fprintf(stderr,"    %ld dado para o AnyPad: canal %x: %02x\n",now_ms(),p->d[6],p->d[8]);
        memcpy(ctx+BUFFER+who*READ_SIZE,p->d+at,(size_t)n);
        memcpy(ctx+LENGTH+4*who,&n,4);
        *(int *)(ctx+0x1c+who*0x28)=1;
        finished[fin_tail++%256]=who;
    }
    return 1;
}
static void chip_moves(void)
{
    int blocked[2]={0,0};
    for (;;) {
        Radio *p=NULL;
        for (int i=0; i<COUNT(air); ++i)
            if (air[i].used && air[i].at<=now_ms() && !blocked[air[i].data] &&
                (!p || air[i].at<p->at || (air[i].at==p->at && air[i].order<p->order))) p=&air[i];
        if (!p) return;
        if (deliver(p)) p->used=0; else blocked[p->data]=1;
    }
}

/* ---- O chip e o controle ---- */

typedef struct { uint8_t address[6], key[16]; int le,handle,up,asked,safe,silent,pairing; } Remote;
static Remote pad;
static int scanning, sent_ops[4096], sents, smp_sent[16], att_sent[256], echoes, deaf;
static int blocks;            /* recusa a segurança de um controle comum com a busca leve ligada */
static int starts;            /* 1: o controle começa a segurança sozinho; 2: e o pedido da chave some */
static int thinking=300;      /* quanto o controle novo demora para confirmar */

static void event(int ms,int code,const void *p,int n)
{
    uint8_t d[260]={(uint8_t)code,(uint8_t)n};
    memcpy(d+2,p,(size_t)n);
    send_later(0,ms,d,n+2);
}
static void answer(int op,const void *p,int n)
{
    uint8_t d[80]={1,(uint8_t)op,(uint8_t)(op>>8)};
    memcpy(d+3,p,(size_t)n);
    event(1,0x0e,d,n+3);
}
static void status(int op,int st)
{
    event(1,0x0f,(uint8_t[]){(uint8_t)st,1,(uint8_t)op,(uint8_t)(op>>8)},4);
}
static void about(int ms,int code,int st)  /* evento com estado e endereço */
{
    uint8_t d[7]={(uint8_t)st};
    memcpy(d+1,pad.address,6);
    event(ms,code,d,7);
}
static void to_host(int ms,int channel,const uint8_t *d,int n)
{
    uint8_t p[280]={(uint8_t)pad.handle,(uint8_t)(0x20|pad.handle>>8),(uint8_t)(n+4),0,(uint8_t)n,0,
                    (uint8_t)channel,0};
    memcpy(p+8,d,(size_t)n);
    send_later(1,ms,p,n+8);
}
static void now_connected(int ms)
{
    uint8_t d[11]={0,(uint8_t)pad.handle,0};
    memcpy(d+3,pad.address,6);
    d[9]=1;
    event(ms,3,d,11);
    pad.up=1;
}
static void authenticated(int ms,int st)
{
    event(ms,6,(uint8_t[]){(uint8_t)st,(uint8_t)pad.handle,0},3);
    pad.safe=!st;
}
static void command(int op,const uint8_t *p,int n)
{
    (void)n;
    if (getenv("VER")) fprintf(stderr,"    %ld comando %04x, fila %d\n",now_ms(),op,before_console(&line[0]));
    CHK(sents<COUNT(sent_ops));
    sent_ops[sents++]=op;
    const uint8_t h=(uint8_t)pad.handle;
    switch (op) {
    case 0x1005: answer(op,(uint8_t[]){0,0xfd,3,0xf0,7,0,3,0},8); return;
    case 0x0c55: answer(op,(uint8_t[]){0,1},2); return;
    case 0x0c19: answer(op,(uint8_t[]){0,2},2); return;
    case HARMLESS: answer(op,(uint8_t[]){0,1,2,3,4,5,6},7); return;
    case 0x2002: answer(op,(uint8_t[]){0,0,1,8},4); return;
    case 0x200c: scanning=p[0]; answer(op,(uint8_t[]){0},1); return;
    case 0x0809: answer(op,(uint8_t[]){0,h,0,0},4); return;
    case 0x080d: answer(op,(uint8_t[]){0,h,0},3); return;
    case 0x1405: answer(op,(uint8_t[]){0,h,0,200},4); return;
    case 0x0807: {
        uint8_t d[21]={0,h,0,0,1};
        status(op,0);
        event(20,0x0d,d,21);
        return;
    }
    case 0x0401: status(op,0); return;
    case 0x0409:                           /* aceitou a chamada do controle */
        status(op,0);
        about(48,0x12,0);
        now_connected(65);
        if (starts) pad.asked=1;
        if (starts==1) event(90,0x17,pad.address,6);
        return;
    case 0x0405:                           /* chamou um controle para parear */
        status(op,0);
        now_connected(300);
        return;
    case 0x0411:                           /* autenticar: o chip pede a chave */
        if (blocks==2 || (blocks && scanning)) { status(op,0x0c); return; }
        if (pad.silent==2) { status(op,0); return; }
        if (pad.asked) { status(op,0x0c); return; }
        status(op,0);
        pad.asked=1;
        event(4,0x17,pad.address,6);
        return;
    case 0x040b:
        answer(op,(uint8_t[]){pad.asked==1 ? 0 : 0x0c},1);
        if (pad.asked!=1 || pad.silent) return;
        pad.asked=0;
        if (starts) {                      /* foi o controle que pediu: só vem a cifra */
            pad.safe=!memcmp(p+6,pad.key,16);
            if (pad.safe) event(40,8,(uint8_t[]){0,h,0,1},4);
            return;
        }
        authenticated(25,memcmp(p+6,pad.key,16) ? 5 : 0);
        return;
    case 0x040c:
        answer(op,(uint8_t[]){pad.asked==1 ? 0 : 0x0c},1);
        if (pad.asked!=1) return;
        if (!pad.pairing) { pad.asked=0; authenticated(20,0x18); return; }
        pad.asked=2;
        event(15,0x31,pad.address,6);
        return;
    case 0x042b:
        answer(op,(uint8_t[]){pad.asked==2 ? 0 : 0x0c},1);
        if (pad.asked!=2) return;
        pad.asked=3;
        event(thinking,0x33,pad.address,6);
        return;
    case 0x042c: {
        uint8_t d[23];
        answer(op,(uint8_t[]){pad.asked==3 ? 0 : 0x0c},1);
        if (pad.asked!=3) return;
        about(100,0x36,0);
        memcpy(d,pad.address,6); memcpy(d+6,pad.key,16); d[22]=4;
        event(110,0x18,d,23);
        /* O chip do PS5 pede de novo a chave que acabou de criar. */
        event(110,0x17,pad.address,6);
        pad.asked=1;
        return;
    }
    case 0x0413:
        if (blocks && scanning) { status(op,0x0c); return; }
        status(op,0);
        if (pad.safe) event(12,8,(uint8_t[]){0,h,0,1},4);
        return;
    case 0x0406:
        status(op,0);
        if (pad.up) event(20,5,(uint8_t[]){0,p[0],p[1],0x16},4);
        pad.up=pad.asked=pad.safe=0;
        return;
    case 0x200d: {                         /* o chip não liga um BLE enquanto procura */
        if (scanning) { status(op,0x0c); return; }
        uint8_t d[19]={1,0,h,0,0,1};
        status(op,0);
        memcpy(d+6,pad.address,6);
        d[12]=12; d[16]=0x2c; d[17]=1;
        event(70,0x3e,d,19);
        pad.up=1;
        return;
    }
    case 0x2019:                           /* cifrar com a chave salva */
        status(op,0);
        event(20,8,(uint8_t[]){0,h,0,1},4);
        return;
    case 0x200e: answer(op,(uint8_t[]){0x0c},1); return;
    case 0x2025: case 0x2016: status(op,0); return;
    default: answer(op,(uint8_t[]){0},1);
    }
}
/* O que o controle BLE recebe: pareamento (canal 6) e atributos (canal 4). */
static void pad_hears(const uint8_t *p,int n)
{
    CHK(n>=9);
    if (getenv("VER")) fprintf(stderr,"    %ld o controle recebeu canal %x: %02x %02x, fila %d\n",now_ms(),p[6],p[8],p[9],before_console(&line[1]));
    const uint8_t *d=p+8;
    int channel=p[6]|p[7]<<8;
    if (!pad.le) {
        /* Todo controle comum responde a um eco. */
        if (channel==1 && d[0]==8) { ++echoes; if (!deaf) to_host(30,1,(uint8_t[]){9,d[1],0,0},4); }
        return;
    }
    if (channel==6) {
        CHK(d[0]<16);
        ++smp_sent[d[0]];
        if (d[0]==1) to_host(30,6,(uint8_t[]){2,3,0,1,16,1,1},7);
    } else if (channel==4) {
        ++att_sent[d[0]];
        if (deaf) return;
        if (d[0]==2) to_host(30,4,(uint8_t[]){3,23,0},3);
        else to_host(30,4,(uint8_t[]){1,d[0],d[1],d[2],10},5);
    }
}

static int bus_open(const char *path,int flags,...) { (void)path;(void)flags; errno=ENXIO; return -1; }
static int bus_close(int fd) { return close(fd); }
static int bus_ioctl(int fd,unsigned long request,void *arg)
{
    uint8_t *d=arg;
    if (fd!=CHIP_FD) { errno=ENXIO; return -1; }
    switch ((uint32_t)request) {
    case 0x40205505u: memset(d,0,32); return 0;
    case 0x800155c0u:                      /* começa uma transferência */
        if (d[0]<OUT) enter(&line[d[0]>=EVENT_READS],d[0]);
        else {
            pad_hears(ctx+BUFFER+d[0]*READ_SIZE,*(int *)(ctx+LENGTH+4*d[0]));
            finished[fin_tail++%256]=d[0];
        }
        return 0;
    case 0x800155c1u:                      /* cancela uma leitura */
        leave(&line[d[0]>=EVENT_READS],d[0]);
        ctx[BUSY+d[0]]=0;
        return 0;
    case 0x400155c2u:                      /* recolhe uma que terminou */
        if (fin_head==fin_tail) { errno=EBUSY; return -1; }
        d[0]=(uint8_t)finished[fin_head++%256];
        return 0;
    case 0xc018556fu: {
        const uint8_t *p; memcpy(&p,d,8);
        command(p[0]|p[1]<<8,p+3,p[2]);
        return 0;
    }
    }
    errno=ENOTTY;
    return -1;
}

/* ---- Tempo ---- */

static void one_ms(void) { bench_us+=1000; chip_moves(); }
static int pace=1;                         /* milissegundos entre uma passada e outra */
static void loop(int ms)
{
    for (int64_t end=now_ms()+ms; now_ms()<end;) {
        FN(0x6250,void(*)(void *,int))(host,1);
        for (int i=1; i<pace; ++i) one_ms();
    }
}
static int nothing(void) { return 0; }

/* Liga o Bluetooth como no console. Devolve quanto demorou. */
static int start(int with_console)
{
    memset(BASE+0xa0320,0,0x3c0);
    memset(ctx,0,sizeof ctx);
    memset(line,0,sizeof line);
    memset(air,0,sizeof air);
    memset(&pad,0,sizeof pad);
    memset(smp_sent,0,sizeof smp_sent);
    memset(att_sent,0,sizeof att_sent);
    memset(taken_first,0,sizeof taken_first);
    fin_head=fin_tail=0;
    scanning=echoes=deaf=sents=lose_code=lose_op=lost_code=0;
    console_on=with_console;
    if (with_console) { enter(&line[0],CONSOLE); enter(&line[1],CONSOLE); }
    *(int *)ctx=CHIP_FD;
    *(int *)(ctx+0x11748)=EVENT_READS;
    *(int *)(ctx+0x1174c)=DATA_READS;
    *(int *)(ctx+0x33f78)=64;
    *(int *)(ctx+0x33f6c)=OUT;
    VAR(0x99a90,int)=0;                    /* lendo o chip */
    VAR(0x99a94,int)=1;                    /* chip dividido com o console */
    VAR(0x99aa0,int64_t)=0;
    VAR(0x99a80,int)=0; VAR(0x99a88,void *)=NULL;
    VAR(0xa0428,int)=VAR(0xa0560,int)=1;
    VAR(0x99038,void *)=NULL;
    const void *calls[5]={BASE+0x16290,BASE+0x281a41,BASE+0x22b8a,NULL,NULL};
    int64_t begin=now_ms();
    void *h=FN(0x9c30,void *(*)(void *,void *,const char *,const void **))
        (BASE+0x2b1f8,ctx,"/nenhum",calls);
    CHK(h);
    int ms=(int)(now_ms()-begin);
    memcpy(host,h,0x7440);
    free(h);
    VAR(0x99038,void *)=host;
    return ms;
}
static uint8_t *pad_link(void) { return bt_link(0); }
static int encrypted(void) { return *(int *)pad_link() && *(int *)(pad_link()+0x34); }

static const uint8_t pad_key[16]={7,1,7,2,7,3,7,4,7,5,7,6,7,7,7,8};
static void own_pad(int le,int known)
{
    memcpy(pad.address,saved,6);
    memcpy(pad.key,pad_key,16);
    pad.le=le; pad.handle=le ? 0x40 : 2; pad.pairing=!known;
    if (le) *(int *)(host+0x6ff0)=1;
    if (!known) return;
    uint8_t *p=save_pad(le,saved,0x054c,0x09cc);
    memcpy(p+6,pad_key,16);
    p[0x16]=4;
}
/* Com um controle BLE também salvo, o AnyPad escuta o tempo todo. */
static void other_pad(void) { save_pad(1,(const uint8_t[]){1,2,3,4,5,11},OTHER_VID,1); }
/* Outros aparelhos BLE da casa aparecem na busca o tempo todo. */
static void neighbours(int n)
{
    while (n-->0) {
        event(0,0x3e,(uint8_t[]){2,1,3,1,0x71,0x72,0x73,0x74,0x75,0x76,0,190},12);
        loop(3);
    }
}
static void pad_calls(void)
{
    uint8_t d[10];
    memcpy(d,pad.address,6);
    d[6]=0x08; d[7]=0x25; d[8]=0; d[9]=1;
    event(0,4,d,10);
}
static int until_encrypted(int limit)
{
    for (int64_t begin=now_ms(); now_ms()-begin<limit;) {
        loop(1);
        if (encrypted()) return (int)(now_ms()-begin);
    }
    return -1;
}

/* ---- Testes ---- */

static int bad;
static int first(void) { return getenv("SO") ? atoi(getenv("SO")) : 0; }
static int last(void) { return getenv("SO") ? atoi(getenv("SO")) : EVENT_READS; }
static void continue_after(int ok) { bad+=!ok; }

/* Nas cinco vezes em que o AnyPad abriu, a primeira resposta sumiu e o começo
 * levou 1,01 s. Se a simulação está certa, o ELF original faz igual aqui. */
static void same_as_the_logs(void)
{
    int ms=start(1);
    CHK(ms>=1000 && ms<=1030);
    CHK(line[0].taken==1 && taken_first[0][0]==0x0e && taken_first[0][3]==0x05 && taken_first[0][4]==0x10);
    CHK(start(0)<30);
}
/* Controle salvo que chama, com a leitura do PS5 em cada posição da fila. */
static void calls_back(void)
{
    int worst=0;
    for (int k=first(); k<=last(); ++k) {
        start(1);
        own_pad(0,1);
        other_pad();
        loop(300);
        neighbours(k);
        pad_calls();
        int ms=until_encrypted(32000);
        if (getenv("MOSTRA")) fprintf(stderr,"volta %d: %d ms, fila %d\n",k,ms,before_console(&line[0]));
        if (getenv("MOSTRA")) continue_after(ms>=0 && ms<=2500); else CHK(ms>=0 && ms<=2500);
        if (ms>worst) worst=ms;
        memset(pad_link(),0,0x18e8);
    }
    fprintf(stderr,"  volta mais lenta: %d ms; ruins %d\n",worst,bad);
    bad=0;
}
/* O laço também cuida do USB e da página, e uma passada pode demorar mais que o
 * intervalo entre dois avisos do chip. Aí não dá tempo de gastar a vez do PS5 no
 * meio da conexão, e ela tem de caber inteira antes. */
static void calls_back_busy(void)
{
    int worst=0,unheard=0;
    pace=8;
    for (int k=first(); k<=last(); ++k) {
        start(1);
        own_pad(0,1);
        other_pad();
        loop(300);
        neighbours(k);
        taken_last=0;
        pad_calls();
        int ms=until_encrypted(32000);
        if (getenv("MOSTRA")) fprintf(stderr,"ocupado %d: %d ms, fila %d\n",k,ms,before_console(&line[0]));
        if (ms<0 && taken_last==4) ++unheard;   /* o PS5 levou a chamada: ninguém aqui soube */
        else CHK(ms>=0 && ms<=2700);
        if (ms>worst) worst=ms;
        memset(pad_link(),0,0x18e8);
    }
    pace=1;
    fprintf(stderr,"  volta com o laço ocupado: até %d ms; chamadas que o PS5 levou: %d\n",worst,unheard);
    CHK(unheard<=1);
}
static int key_saved(void);
/* Quem chama pode começar a segurança sozinho. Se o pedido da chave não chega ao
 * AnyPad, o chip recusa a nossa autenticação e espera. O registro de uma volta que
 * falhou é igual: três tentativas, nenhum resultado e o fim aos 30 s. */
static void pad_starts_alone(void)
{
    for (starts=1; starts<=2; ++starts) {
        start(1);
        own_pad(0,1);
        other_pad();
        loop(300);
        pad_calls();
        int ms=until_encrypted(32000);
        fprintf(stderr,"  o controle começa sozinho, pedido da chave %s: %d ms\n",
                starts==1 ? "visto" : "perdido",ms);
        CHK(ms>=0 && ms<=2700);
        memset(pad_link(),0,0x18e8);
    }
    starts=0;
}
/* Com outro controle BLE salvo, a busca leve fica ligada. Ela estava ligada nas duas
 * voltas do PS4 que falharam no console. Sozinha não explica tudo: o Switch pareou
 * com ela ligada. */
static void calls_back_scanning(void)
{
    int worst=0,failed=0;
    blocks=1;
    for (int k=first(); k<=last(); ++k) {
        start(1);
        own_pad(0,1);
        other_pad();
        loop(300);
        CHK(scanning);
        neighbours(k);
        pad_calls();
        int ms=until_encrypted(32000);
        if (getenv("MOSTRA")) { failed+=ms<0; if (ms<0) { memset(pad_link(),0,0x18e8); continue; } }
        CHK(ms>=0 && ms<=2700);
        if (ms>worst) worst=ms;
        loop(300);
        CHK(scanning);                     /* a busca do outro continua depois */
        memset(pad_link(),0,0x18e8);
    }
    blocks=0;
    fprintf(stderr,"  volta com a busca leve ligada: até %d ms; falhas %d\n",worst,failed);
}
/* Se o chip recusar mesmo assim, o registro tem de dizer. */
static void says_why(void)
{
    static char got[1<<16];
    start(1);
    own_pad(0,1);
    fflush(g_log);
    long from=ftell(g_log);
    blocks=2;
    pad_calls();
    CHK(until_encrypted(12000)<0);
    blocks=0;
    fflush(g_log);
    FILE *f=my_fopen("/data/anypad/anypad.log","rb");
    CHK(f && !fseek(f,from,SEEK_SET));
    got[fread(got,1,sizeof got-1,f)]=0;
    fclose(f);
    CHK(strstr(got,"the chip refused command 0411 (status 0c)"));
    CHK(strstr(got,"key request seen at -1 ms"));
    memset(pad_link(),0,0x18e8);
}
/* A busca geral procura os dois tipos, e o controle comum tem de parear nela. */
static void pairs_scanning(void)
{
    blocks=1;
    start(1);
    own_pad(0,0);
    loop(300);
    FN(0x5f10,void(*)(void *,int))(host,60);
    loop(50);
    CHK(scanning);
    uint8_t d[15]={1};
    memcpy(d+1,pad.address,6);
    d[7]=1; d[10]=0x08; d[11]=0x25;
    event(0,2,d,15);
    int ms=until_encrypted(40000);
    CHK(ms>=0 && ms<=1000 && key_saved());
    blocks=0;
    memset(pad_link(),0,0x18e8);
}
/* Quem demora para confirmar não pode ser solto assim que a chave aparece. */
static void pairs_slowly(void)
{
    thinking=10000;
    start(1);
    own_pad(0,0);
    loop(300);
    FN(0x5f10,void(*)(void *,int))(host,60);
    loop(50);
    uint8_t d[15]={1};
    memcpy(d+1,pad.address,6);
    d[7]=1; d[10]=0x08; d[11]=0x25;
    event(0,2,d,15);
    int ms=until_encrypted(40000);
    CHK(ms>10000 && ms<=11000 && key_saved());
    thinking=300;
    memset(pad_link(),0,0x18e8);
}
/* O mesmo ao parear um controle comum. */
static int key_saved(void)
{
    for (int i=0; i<*(int *)(host+0x5d8); ++i) {
        const uint8_t *p=host+0x238+0x3a*i;
        if (!memcmp(p,pad.address,6)) return !memcmp(p+6,pad.key,16);
    }
    return 0;
}
static void pairs(void)
{
    int worst=0,slow=0;
    for (int k=first(); k<=last(); ++k) {
        start(1);
        own_pad(0,0);
        other_pad();
        loop(300);
        neighbours(k);
        FN(0x5f10,void(*)(void *,int))(host,60);
        loop(50);
        uint8_t d[15]={1};
        memcpy(d+1,pad.address,6);
        d[7]=1; d[10]=0x08; d[11]=0x25;
        event(0,2,d,15);
        int ms=until_encrypted(40000);
        if (getenv("MOSTRA")) fprintf(stderr,"parear %d: %d ms, fila %d\n",k,ms,before_console(&line[0]));
        if (getenv("MOSTRA")) continue_after(ms>=0 && ms<=3500); else CHK(ms>=0 && ms<=3500);
        CHK(key_saved());                  /* senão ele não voltaria sozinho */
        if (ms>worst) worst=ms;
        slow+=ms>1000;
        memset(pad_link(),0,0x18e8);
    }
    fprintf(stderr,"  pareamento mais lento: %d ms; acima de 1 s: %d; ruins %d\n",worst,slow,bad);
    /* Dois avisos no mesmo instante não deixam tempo de gastar a vez do PS5. */
    CHK(getenv("SO") || slow<=2);
    bad=0;
}

/* Uma vez cada, os eventos de que a volta depende se perdem de propósito. */
static void one_event_lost(void)
{
    static const struct { int code,op,limit; } lost[]={
        {0x0f,0x411,2500},{0x17,0,4000},{0x0e,0x40b,2500},{6,0,5500},{0x0f,0x413,2500},{8,0,5500}
    };
    for (int i=0; i<COUNT(lost); ++i) {
        start(1);
        own_pad(0,1);
        other_pad();
        loop(300);
        lose_code=lost[i].code; lose_op=lost[i].op;
        pad_calls();
        int ms=until_encrypted(32000);
        fprintf(stderr,"  sem o evento %02x (%03x): %d ms\n",lost[i].code,lost[i].op,ms);
        CHK(lost_code==lost[i].code);
        CHK(ms>=0 && ms<=lost[i].limit);
        memset(pad_link(),0,0x18e8);
    }
}
static int until_gone(int limit)
{
    for (int64_t begin=now_ms(); now_ms()-begin<limit;) {
        loop(5);
        if (!*(int *)pad_link()) return (int)(now_ms()-begin);
    }
    return -1;
}
/* Sem o aviso de conexão, a ligação fica pela metade. Limpar logo deixa o
 * controle chamar de novo. */
static void connection_lost(void)
{
    start(1);
    own_pad(0,1);
    other_pad();
    loop(300);
    lose_code=3;
    pad_calls();
    loop(200);
    CHK(lost_code==3 && *(int *)pad_link());
    int ms=until_gone(32000);
    fprintf(stderr,"  ligação pela metade some em %d ms\n",ms);
    CHK(ms>0 && ms<=6500);
    pad.up=pad.asked=0;
    pad_calls();
    CHK(until_encrypted(5000)>=0);
    memset(pad_link(),0,0x18e8);
}
/* Controle que conecta e nunca responde: soltar antes dos 30 s da 3.0.1, sem
 * soltar um que só está lento para parear. */
static void never_answers(void)
{
    for (int known=0; known<2; ++known) {
        start(1);
        own_pad(0,known);
        other_pad();
        loop(300);
        pad.silent=2;
        if (known) pad_calls();
        else {
            FN(0x5f10,void(*)(void *,int))(host,60);
            loop(50);
            uint8_t d[15]={1};
            memcpy(d+1,pad.address,6);
            d[7]=1; d[10]=0x08; d[11]=0x25;
            event(0,2,d,15);
        }
        loop(1000);
        CHK(*(int *)pad_link());
        int ms=until_gone(40000);
        fprintf(stderr,"  mudo, %s: solto em %d ms\n",known ? "salvo" : "novo",ms);
        CHK(known ? ms>6000 && ms<=10000 : ms>12000 && ms<=17000);
    }
}

/* Os dados também têm a leitura do PS5 no meio. O primeiro pacote depois de
 * abrir é dele, e o primeiro pareamento BLE falhava depois de 4 s. */
static void advertise(void)               /* controle de jogo com HID */
{
    uint8_t d[]={0x3e,23,2,1,0,0,0,0,0,0,0,0,11,2,1,6,3,0x19,0xc4,3,3,2,0x12,0x18,0xc4};
    memcpy(d+6,pad.address,6);
    send_later(0,0,d,sizeof d);
}
static void junk_data(int n)               /* pacotes de uma ligação do PS5 */
{
    while (n-->0) {
        send_later(1,0,(uint8_t[]){0x33,0x20,5,0,1,0,0x70,0,0},9);
        loop(3);
    }
}
static int until_heard(const int *what,int limit)
{
    for (int64_t begin=now_ms(); now_ms()-begin<limit;) {
        if (scanning && !*(int *)pad_link() && (now_ms()-begin)%30==0) { pad.up=0; advertise(); }
        loop(1);
        if (*what) return (int)(now_ms()-begin);
    }
    return -1;
}
static void low_energy_first_pair(void)
{
    int worst=0;
    for (int k=0; k<=DATA_READS; ++k) {
        start(1);
        own_pad(1,0);
        loop(300);
        FN(0x5f10,void(*)(void *,int))(host,60);
        loop(100);
        junk_data(k);
        int ms=until_heard(&smp_sent[3],12000);
        if (getenv("MOSTRA")) fprintf(stderr,"ble %d: %d ms\n",k,ms);
        CHK(ms>=0 && ms<=1500);
        if (ms>worst) worst=ms;
        memset(pad_link(),0,0x18e8);
    }
    fprintf(stderr,"  pareamento BLE mais lento: %d ms\n",worst);
}
static void low_energy_back(void)
{
    int worst=0;
    for (int k=0; k<=DATA_READS; ++k) {
        start(1);
        own_pad(1,1);
        loop(300);
        junk_data(k);
        int ms=until_heard(&att_sent[6],12000);
        if (getenv("MOSTRA")) fprintf(stderr,"ble salvo %d: %d ms\n",k,ms);
        CHK(ms>=0 && ms<=900);
        if (ms>worst) worst=ms;
        memset(pad_link(),0,0x18e8);
    }
    fprintf(stderr,"  volta BLE mais lenta: %d ms\n",worst);
}

/* Botão num controle que só avisa quando algo muda. */
static void in_use(int le)
{
    uint8_t *l=generic(le);
    pad.le=le; pad.handle=0x80; pad.up=1;
    *(int *)(l+0x524)=0x42; *(int *)(l+0x554)=0x43;    /* canais do nosso lado */
    *(uint16_t *)(l+0x1358)=0x21; *(uint16_t *)(l+0x135c)=0x2a4d;
    l[0x135e]=0x10; l[0x1360]=1;
    *(int *)(l+0x14d8)=1;
}
static void moves(const uint8_t *d,int turn)
{
    uint8_t p[10]={0x1b,0x21,0};
    int head=pad.le ? 3 : 1;
    if (!pad.le) p[0]=0xa1;
    memcpy(p+head,d,7);
    p[head]=(uint8_t)(p[head]+turn);
    to_host(0,pad.le ? 4 : 0x43,p,head+7);
}
static int buttons(void) { return last_frame[0].buttons!=0; }
static void warm_up(int le)
{
    in_use(le);
    /* No clássico, duas pausas com volta provam que calar é normal. */
    for (int i=0; i<(le ? 1 : 3); ++i) {
        for (int t=0; t<(le ? 5 : 100); ++t) { moves(rest,t&1); loop(15); }
        loop(400);
    }
}
static void release_lost(void)
{
    for (int le=1; le>=0; --le) {
        int missed=0;
        for (int k=first(); k<=(getenv("SO") ? last() : DATA_READS); ++k) {
            start(1);
            warm_up(le);
            for (int i=0; i<k; ++i) { moves(rest,i&1); loop(15); }
            /* Toque rápido, sem tempo de perguntar antes. */
            moves(held,0);
            loop(60);
            missed+=!buttons();
            moves(rest,0);
            loop(300);
            if (getenv("MOSTRA")) { if (buttons()) fprintf(stderr,"%s %d: preso\n",le ? "ble" : "comum",k); }
            else CHK(!buttons());
            /* Depois de uma calma, apertar e segurar por três segundos. */
            loop(1500);
            moves(held,0);
            loop(60);
            if (getenv("MOSTRA")) { if (!buttons()) fprintf(stderr,"%s %d: aperto perdido\n",le ? "ble" : "comum",k); }
            else CHK(buttons());
            for (int t=0; t<3000 && buttons(); ++t) loop(1);
            if (getenv("MOSTRA")) { if (!buttons()) fprintf(stderr,"%s %d: soltou sozinho\n",le ? "ble" : "comum",k); }
            else CHK(buttons());
            moves(rest,0);
            loop(300);
            if (getenv("MOSTRA")) { if (buttons()) fprintf(stderr,"%s %d: preso depois\n",le ? "ble" : "comum",k); }
            else CHK(!buttons());
            drop(0);
            memset(pad_link(),0,0x18e8);
        }
        fprintf(stderr,"  %s: %d de %d toques rápidos perdidos\n",le ? "BLE" : "comum",missed,DATA_READS+1);
        CHK(missed<=1);
    }
}
/* Se um aviso mais novo chegou, o que o PS5 levou não importa mais. Quando ele
 * leva o último, não há como saber o que havia nele, e vale soltar. */
static void newer_report_wins(void)
{
    for (int le=1; le>=0; --le) {
        int unknown=0;
        for (int k=0; k<=DATA_READS; ++k) {
            start(1);
            warm_up(le);
            for (int i=0; i<k; ++i) { moves(rest,i&1); loop(15); }
            loop(20);                      /* a pergunta sai neste intervalo */
            moves(held,0);
            loop(5);
            int before=line[1].taken;
            moves(held,1);
            loop(5);
            int last=line[1].taken>before;
            unknown+=last;
            loop(3000);
            CHK(buttons()==!last);
            moves(rest,0);
            loop(300);
            CHK(!buttons());
            drop(0);
            memset(pad_link(),0,0x18e8);
        }
        CHK(unknown==1);
    }
}
/* Muitos avisos logo depois da pergunta passam mais de uma vez pela vez do PS5,
 * e a conta continua certa. Se errar, solta um botão que está apertado. */
static void busy_after_question(void)
{
    for (int le=1; le>=0; --le) {
        int unknown=0;
        for (int n=DATA_READS; n<=2*DATA_READS+1; ++n) {
            start(1);
            warm_up(le);
            for (int i=0; before_console(&line[1]); ++i) { moves(rest,i&1); loop(10); }
            loop(100);                     /* a pergunta foi, e o PS5 levou a resposta */
            CHK(before_console(&line[1])==DATA_READS);
            for (int i=0; i<n; ++i) { moves(rest,i&1); loop(10); }
            int before=line[1].taken;
            moves(held,0);
            loop(5);
            int last=line[1].taken>before;
            unknown+=last;
            loop(3000);
            CHK(last || buttons());
            moves(rest,0);
            loop(300);
            CHK(!buttons());
            drop(0);
            memset(pad_link(),0,0x18e8);
        }
        CHK(unknown>=1 && unknown<=2);
    }
}
/* Um controle que não responde à pergunta fica como na 3.2.2. */
static void never_replies(void)
{
    for (int le=0; le<2; ++le) {
        start(1);
        warm_up(le);
        deaf=1;
        for (int i=0; i<40; ++i) { moves(rest,i&1); loop(15); }
        loop(1000);
        moves(held,0); moves(held,0);
        loop(3000);
        CHK(buttons());
        int asks=echoes+att_sent[0x10];
        loop(5000);
        CHK(echoes+att_sent[0x10]<=asks+1);
        moves(rest,0); moves(rest,0);
        loop(20);
        CHK(!buttons());
        drop(0);
        memset(pad_link(),0,0x18e8);
    }
}

/* ---- Sem incomodar o PS5 ---- */

static int harmless(void)
{
    int n=0;
    for (int i=0; i<sents; ++i) n+=sent_ops[i]==HARMLESS;
    return n;
}
/* Se o PS5 não lê aqui, não há vez para passar. */
static void console_not_reading(void)
{
    start(0);
    save_pad(0,saved,0x054c,0x09cc);
    other_pad();
    loop(1000);
    neighbours(300);
    int n=harmless();
    CHK(n>EVENT_READS && n<=3*EVENT_READS+30);
    neighbours(200);
    CHK(harmless()==n);
    in_use(1);
    /* Pela conta, a vez do PS5 chega no fim de cada volta. */
    for (int k=0; k<3; ++k) {
        for (int i=k>0; i<DATA_READS; ++i) { moves(rest,i&1); loop(15); }
        loop(6000);
    }
    int asks=att_sent[0x10];
    fprintf(stderr,"  sem o PS5 lendo: %d comandos e %d perguntas ao controle\n",n,asks);
    CHK(asks>DATA_READS && asks<=3*DATA_READS+3);
    moves(held,0);
    loop(3000);
    CHK(buttons());
    CHK(att_sent[0x10]==asks);
    drop(0);
    memset(pad_link(),0,0x18e8);
}
/* Poucos comandos: no máximo os da folga em cada volta da fila. */
static void few_commands(void)
{
    start(1);
    save_pad(0,saved,0x054c,0x09cc);
    other_pad();
    loop(1000);
    int n=harmless();
    CHK(n>=1);
    neighbours(410);
    int calm=harmless()-n;
    in_use(1);
    loop(100);
    n=harmless();
    neighbours(410);
    int playing=harmless()-n;
    n=harmless();
    int asks=att_sent[0x10];
    loop(10000);
    fprintf(stderr,"  comandos em 410 eventos: %d sem controle, %d jogando\n",calm,playing);
    CHK(calm<=320 && playing<=30);
    CHK(harmless()-n<=2 && att_sent[0x10]-asks<=2);
    /* Quem manda sem parar não precisa de pergunta: o próximo aviso corrige. */
    asks=att_sent[0x10];
    for (int i=0; i<1000; ++i) { moves(rest,i&1); loop(10); }
    CHK(att_sent[0x10]-asks<=2);
    drop(0);
    memset(pad_link(),0,0x18e8);
}
/* Na janela do DualSense o chip é do PS5: nada de comandos. */
static void quiet_in_window(void)
{
    start(1);
    own_pad(0,1);
    other_pad();
    loop(500);
    FN(0x22083,void(*)(int64_t,int64_t))(0x30300,now_ms());
    loop(200);
    CHK(VAR(0x99a90,int)!=0);
    int n=sents;
    loop(800);
    CHK(VAR(0x99a90,int)!=0 && sents==n);
    for (int t=0; t<60000 && VAR(0x99a90,int); t+=10) loop(10);
    CHK(!VAR(0x99a90,int));
    loop(300);
    pad_calls();
    int ms=until_encrypted(32000);
    CHK(ms>=0 && ms<=2500);
    memset(pad_link(),0,0x18e8);
}

#define RUN(f) do { fprintf(stderr,"%s\n",#f); f(); } while(0)
int main(int argc,char **argv)
{
    CHK(argc==2);
    mount_elf(!getenv("ORIGINAL"),argv[1]);
    CHK(mprotect(BASE,0x24000,PROT_READ|PROT_WRITE)==0);
    jump(0x13fe0,(void *)nothing);
    jump(0x230bb,(void *)nothing);         /* leitura do kernel do PS5 */
    jump(0x157c1,(void *)one_ms);          /* a espera do laço */
    CHK(mprotect(BASE,0x24000,PROT_READ|PROT_EXEC)==0);
    const char *only=getenv("PARTE");
#define PART(name,f) if (!only || !strcmp(only,name)) RUN(f)
    PART("inicio",same_as_the_logs);
    PART("volta",calls_back);
    PART("volta",calls_back_busy);
    PART("sozinho",pad_starts_alone);
    PART("leve",calls_back_scanning);
    PART("leve",pairs_scanning);
    PART("leve",says_why);
    PART("lento",pairs_slowly);
    PART("parear",pairs);
    PART("perdido",one_event_lost);
    PART("perdido",connection_lost);
    PART("mudo",never_answers);
    PART("ble",low_energy_first_pair);
    PART("ble",low_energy_back);
    PART("botao",release_lost);
    PART("botao",newer_report_wins);
    PART("botao",busy_after_question);
    PART("botao",never_replies);
    PART("ps5",console_not_reading);
    PART("ps5",few_commands);
    PART("ps5",quiet_in_window);
    unmount_elf();
    printf("fila: %lu conferências, OK\n",verify_count);
    return 0;
}

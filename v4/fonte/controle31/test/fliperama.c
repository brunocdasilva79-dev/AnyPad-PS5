/* SPDX-License-Identifier: GPL-3.0-or-later
 * Placas de fliperama, da descoberta no USB até o quadro virtual.
 * Os descritores foram escritos aqui a partir da especificação HID. Usam
 * IDs inventados para provar que nada depende de uma lista de produtos.
 * Aprova só a simulação: não substitui o teste com a placa no console.
 */
#define SIMULATED_BUS
#include "api.h"
#include "cabo.h"

#define BOARD_VID 0x6b6b
static void axes2(Bytes *b,int bits)
{
    PUT(b,5,1,9,0x30,9,0x31,0x15,0,0x26,255,0,0x75,(uint8_t)bits,0x95,2,0x81,2);
}
static void keys(Bytes *b,int n,int pad)
{
    PUT(b,5,9,0x19,1,0x29,(uint8_t)n,0x15,0,0x25,1,0x75,1,0x95,(uint8_t)n,0x81,2);
    if (pad) PUT(b,0x75,(uint8_t)pad,0x95,1,0x81,3);
}
static void hat(Bytes *b,int pad)
{
    PUT(b,5,1,9,0x39,0x15,0,0x25,7,0x75,4,0x95,1,0x81,0x42);
    if (pad) PUT(b,0x75,4,0x95,1,0x81,3);
}
/* Alavanca em dois eixos de 8 bits e 10 botões. Quatro bytes por jogador. */
static void player(Bytes *b,int usage,int id)
{
    PUT(b,5,1,9,(uint8_t)usage,0xa1,1);
    if (id) PUT(b,0x85,(uint8_t)id);
    axes2(b,8);
    keys(b,10,6);
    PUT(b,0xc0);
}

static uint32_t out(int s) { return last_frame[s].buttons; }
static void sends(int k,int address,const uint8_t *d,int n,int ms)
{
    device_sends(k,address,d,n);
    run(ms);
}

/* ---- Leitura do cabo ---- */

/* Placa barata: relatório de 8 bytes em pacotes de 8 bytes, a 125 Hz. */
static Bytes full_packet(int bytes)
{
    Bytes b={0};
    PUT(&b,5,1,9,4,0xa1,1);
    axes2(&b,8);
    keys(&b,10,6);
    PUT(&b,0x75,8,0x95,(uint8_t)(bytes-4),0x81,3,0xc0);
    return b;
}
static void every_press(int packet,int bytes)
{
    Plug *p=new_device(0,BOARD_VID,(uint16_t)(packet<<8|bytes));
    Bytes b=full_packet(bytes);
    add_hid(p,&b,packet);
    int s=attach(p);
    uint8_t d[64]={128,128};
    int seen=0, down=0, worst=0, since=0;
    /* 20 toques de 40 ms. A placa repete o estado a cada 8 ms. */
    for (int ms=0; ms<20*80; ++ms) {
        int want=ms%80<40;
        if (ms%80==0 || ms%80==40) since=0;
        d[2]=want?2:0;
        if (ms%8==0 && p->in[0].head==p->in[0].tail) device_sends(0,0x81,d,bytes);
        run(1);
        ++since;
        int now=out(s)==CROSS;
        if (now && !down) ++seen;
        down=now;
        if (now!=want && since>worst) worst=since;
    }
    CHK(seen==20);
    CHK(worst<=8*((bytes+packet-1)/packet)+4);
    CHK(!p->overflows);
    run(40);
    /* Muitas placas só mandam algo quando muda. Um relatório basta. */
    d[2]=0;sends(0,0x81,d,bytes,16);
    CHK(!out(s));
    d[2]=2;sends(0,0x81,d,bytes,16);
    CHK(out(s)==CROSS);
    d[2]=0;sends(0,0x81,d,bytes,16);
    CHK(!out(s));
    unplug(0);
}
static void whole_reads(void)
{
    every_press(8,8);
    every_press(64,8);
    every_press(64,64);
    every_press(8,16);
    every_press(8,12);
    every_press(16,16);
    every_press(32,64);
}

/* Os leitores próprios também recebem pacotes cheios. */
static void whole_protocols(void)
{
    /* DualShock 4: 64 bytes em um endpoint de 64. */
    Plug *p=new_device(0,0x054c,0x09cc);
    add_interface(p,3,0,0,2);
    add_endpoint(p,0x84,64);
    add_endpoint(p,3,64);
    int s=attach(p);
    CHK(usb(0)[3]==USB_DS4);
    uint8_t d[64]={1,128,128,128,128,8};
    sends(0,0x84,d,64,6);
    d[5]=0x28;sends(0,0x84,d,64,6);
    CHK(out(s)==CROSS);
    d[5]=8;sends(0,0x84,d,64,6);
    CHK(!out(s));
    unplug(0);

    /* Adaptador de GameCube: 37 em 37. Não pode estourar o espaço. */
    p=new_device(0,0x057e,0x0337);
    add_interface(p,3,0,0,2);
    add_endpoint(p,0x81,37);
    add_endpoint(p,2,5);
    plug_in(p);
    run(1600);
    CHK(usb(0)[0]==1 && usb(0)[3]==USB_GC);
    uint8_t g[37]={0x21,0x10,0,0,128,128,128,128};
    for (int i=0; i<8; ++i) sends(0,0x81,g,37,8);
    CHK(!p->overflows);
    s=slot_of(0,0);
    CHK(s>=0);
    ready(s);
    g[2]=1;sends(0,0x81,g,37,8);
    CHK(out(s)==CROSS);
    g[2]=0;sends(0,0x81,g,37,8);
    CHK(!out(s));
    unplug(0);
}

/* ---- Eixo repetido no descritor ---- */

/* Forma das placas baratas mais vendidas: cinco bytes de eixos em que um uso
 * se repete, direcional de 4 bits, botões e sobras. Oito bytes por relatório,
 * em pacotes de oito. A última cópia do eixo é a que se mexe. */
static void cheap(Bytes *b,const uint8_t use[5],int hat_use,int buttons)
{
    PUT(b,5,1,9,4,0xa1,1,0xa1,2,0x75,8,0x95,5,0x15,0,0x26,255,0,0x35,0,0x46,255,0);
    for (int i=0; i<5; ++i) PUT(b,9,use[i]);
    PUT(b,0x81,2,0x75,4,0x95,1,0x25,7,0x46,0x3b,1,0x65,0x14,9,(uint8_t)hat_use,0x81,0x42,0x65,0,
        0x75,1,0x95,(uint8_t)buttons,0x25,1,0x45,1,5,9,0x19,1,0x29,(uint8_t)buttons,0x81,2,
        6,0,255,0x75,1,0x95,(uint8_t)(20-buttons),9,1,0x81,2,0xc0,
        0xa1,2,0x75,8,0x95,7,0x26,255,0,9,2,0x91,2,0xc0,0xc0);
}
static void repeated_axis(void)
{
    static const uint8_t ends[]={0,255,60,200};
    /* X quatro vezes e um Y: os três primeiros bytes são fixos. */
    Bytes b={0};
    cheap(&b,(uint8_t[]){0x30,0x30,0x30,0x30,0x31},0,10);
    Plug *p=new_device(0,BOARD_VID,0x0101);
    add_hid(p,&b,8);
    int s=attach(p);
    uint8_t d[8]={1,127,127,127,127,0x0f};
    sends(0,0x81,d,8,10);
    const Pad *o=&PROFILE[s].original;
    CHK(o->lx==127 && o->ly==127 && !out(s) && PROFILE[s].keys.available==0x3ff);
    for (int i=0; i<4; ++i) {
        d[3]=ends[i];d[4]=127;sends(0,0x81,d,8,10);
        CHK(o->lx==ends[i] && o->ly==127);
        d[3]=127;d[4]=ends[i];sends(0,0x81,d,8,10);
        CHK(o->lx==127 && o->ly==ends[i]);
    }
    d[4]=127;d[5]=0x1f;sends(0,0x81,d,8,10);
    CHK(out(s)==SQUARE);
    unplug(0);
    /* X, Y, Z, Z, Rz: a segunda alavanca usa o último Z. O primeiro é uma
     * mistura dos outros eixos. */
    b=(Bytes){0};
    cheap(&b,(uint8_t[]){0x30,0x31,0x32,0x32,0x35},0x39,12);
    p=new_device(0,BOARD_VID,0x0102);
    add_hid(p,&b,8);
    s=attach(p);
    o=&PROFILE[s].original;
    uint8_t e[8]={127,127,127,127,127,0x0f};
    for (int i=0; i<4; ++i) {
        e[2]=(uint8_t)(100+i);
        e[3]=ends[i];sends(0,0x81,e,8,10);
        CHK(o->rx==ends[i] && o->ry==127 && o->lx==127);
        e[3]=127;e[4]=ends[i];sends(0,0x81,e,8,10);
        CHK(o->rx==127 && o->ry==ends[i] && o->ly==127);
        e[4]=127;e[0]=ends[i];sends(0,0x81,e,8,10);
        CHK(o->lx==ends[i] && o->rx==127);
        e[0]=127;
    }
    e[5]=6;sends(0,0x81,e,8,10);
    CHK(out(s)==LEFT);
    unplug(0);
    /* X, Y, X, Y são duas alavancas. A primeira continua sendo a esquerda. */
    b=(Bytes){0};
    cheap(&b,(uint8_t[]){0x30,0x31,0x30,0x31,0x32},0x39,12);
    p=new_device(0,BOARD_VID,0x0103);
    add_hid(p,&b,8);
    s=attach(p);
    o=&PROFILE[s].original;
    uint8_t f[8]={127,127,127,127,127,0x0f};
    for (int i=0; i<4; ++i) {
        f[0]=ends[i];sends(0,0x81,f,8,10);
        CHK(o->lx==ends[i] && o->ly==127);
        f[0]=127;f[1]=ends[i];sends(0,0x81,f,8,10);
        CHK(o->lx==127 && o->ly==ends[i]);
        f[1]=127;f[2]=f[3]=ends[i];sends(0,0x81,f,8,10);
        CHK(o->lx==127 && o->ly==127);
        f[2]=f[3]=127;
    }
    unplug(0);
}

/* ---- Ordem dos botões ---- */

static const uint32_t console[14]={SQUARE,CROSS,CIRCLE,TRIANGLE,L1,R1,L2,R2,
                                   CREATE,OPTIONS,L3,R3,PS,TOUCH};
static const uint32_t android[15]={CROSS,CIRCLE,0,SQUARE,TRIANGLE,0,L1,R1,L2,R2,
                                   CREATE,OPTIONS,PS,L3,R3};
static void order(const char *name,const Bytes *b,int at,int bytes,int hat_at,
                  const uint32_t *want,int n)
{
    Plug *p=new_device(0,BOARD_VID,0x0100);
    add_hid(p,b,64);
    int s=attach(p);
    for (int i=0; i<n; ++i) {
        uint8_t d[64];
        memset(d,128,sizeof d);
        for (int j=0; j<32; ++j) if (at+j<hat_at || at+j>=hat_at+4) d[(at+j)>>3]&=(uint8_t)~(1u<<((at+j)&7));
        d[hat_at>>3]=(uint8_t)((d[hat_at>>3] & ~(15<<(hat_at&7))) | 8<<(hat_at&7));
        run(400);
        sends(0,0x81,d,bytes,3);
        d[(at+i)>>3]|=(uint8_t)(1u<<((at+i)&7));
        sends(0,0x81,d,bytes,3);
        uint32_t got=PROFILE[s].original.buttons;
        if (got!=want[i]) fprintf(stderr,"%s B%d: %x em vez de %x\n",name,i+1,got,want[i]);
        CHK(got==want[i]);
    }
    unplug(0);
}
static void orders(void)
{
    /* Relatório de PS5 de terceiros com 15 botões: seis eixos, um byte
     * próprio, direcional e botões colados, assinatura 0x2821. */
    Bytes b={0};
    PUT(&b,5,1,9,5,0xa1,1,0x15,0,0x26,255,0,0x75,8,0x95,6,
        9,0x30,9,0x31,9,0x32,9,0x35,9,0x33,9,0x34,0x81,2,
        6,0,255,9,0x20,0x95,1,0x81,2);
    hat(&b,0);
    keys(&b,15,5);
    PUT(&b,6,0,255,0x0a,0x21,0x28,0x95,47,0x75,8,0xb1,2,0xc0);
    order("PS5",&b,60,10,56,console,14);

    /* Tipo Switch: 16 botões, direcional, quatro eixos, assinatura 0x2621. */
    b=(Bytes){0};
    PUT(&b,5,1,9,5,0xa1,1);
    keys(&b,16,0);
    hat(&b,1);
    PUT(&b,0x15,0,0x26,255,0,0x75,8,0x95,4,9,0x30,9,0x31,9,0x32,9,0x35,0x81,2,
        6,0,255,9,0x20,0x95,1,0x81,2,0x0a,0x21,0x26,0x95,8,0x91,2,0xc0);
    order("Switch",&b,0,8,16,console,14);

    /* Firmware livre de placa: 32 botões, direcional, quatro eixos. */
    b=(Bytes){0};
    PUT(&b,5,1,9,5,0xa1,1);
    keys(&b,32,0);
    hat(&b,1);
    PUT(&b,0x15,0,0x26,255,0,0x75,8,0x95,4,9,0x30,9,0x31,9,0x32,9,0x35,0x81,2,0xc0);
    order("32 botões",&b,0,9,32,console,14);

    /* Joystick de microcontrolador com 16 botões, sem mais pistas. */
    b=(Bytes){0};
    PUT(&b,5,1,9,4,0xa1,1);
    keys(&b,16,0);
    hat(&b,1);
    axes2(&b,8);
    PUT(&b,0xc0);
    order("Joystick",&b,0,5,16,console,14);

    /* Gamepad de celular: gatilhos de simulador. A ordem não muda. */
    b=(Bytes){0};
    PUT(&b,5,1,9,5,0xa1,1);
    keys(&b,16,0);
    hat(&b,1);
    PUT(&b,0x15,0,0x26,255,0,0x75,8,0x95,4,9,0x30,9,0x31,9,0x32,9,0x35,0x81,2,
        5,2,9,0xc5,9,0xc4,0x95,2,0x81,2,0xc0);
    order("Android",&b,0,9,16,android,15);
    b.d[3]=4;
    order("Android com uso Joystick",&b,0,9,16,android,15);

    /* 16 botões em um Game Pad sem nenhuma pista: continua como na 3.0.1. */
    b=(Bytes){0};
    PUT(&b,5,1,9,5,0xa1,1);
    keys(&b,16,0);
    hat(&b,1);
    PUT(&b,0x15,0,0x26,255,0,0x75,8,0x95,4,9,0x30,9,0x31,9,0x32,9,0x35,0x81,2,0xc0);
    order("Game Pad",&b,0,7,16,android,15);
}

/* ---- Mais de um jogador no mesmo cabo ---- */

/* O segundo jogador entra ao soltar o primeiro botão, sem ocupar vaga antes. */
static void two(Plug *p,const int address[2],int ids)
{
    int one=attach(p),n=4+(ids?1:0);
    uint8_t a[5]={1,128,128},b[5]={2,128,128};
    uint8_t *a0=a+!ids,*b0=b+!ids;
    CHK(players()==1);
    sends(0,address[0],a0,n,10);
    sends(0,address[1],b0,n,10);
    CHK(players()==1 && !out(one));
    /* A alavanca sozinha não chama um jogador: pode ser só um eixo solto. */
    b[1]=0;sends(0,address[1],b0,n,10);
    CHK(players()==1 && last_frame[one].lx==128);
    b[1]=128;b[3]=2;sends(0,address[1],b0,n,40);
    CHK(players()==1 && !out(one));
    b[3]=0;sends(0,address[1],b0,n,10);
    CHK(players()==2 && !out(one));
    int two=slot_of(0,1);
    CHK(two>=0 && two!=one);
    ready(two);
    run(40);
    CHK(!out(two));
    /* Cada um no seu controle, ao mesmo tempo. */
    a[3]=1;b[3]=4;a[1]=0;b[2]=255;
    sends(0,address[0],a0,n,10);
    sends(0,address[1],b0,n,10);
    CHK(out(one)==SQUARE && out(two)==CIRCLE);
    CHK(last_frame[one].lx==0 && last_frame[one].ly==128);
    /* A curva dos analógicos da 3.0.1 devolve 254 para 255. */
    CHK(last_frame[two].lx==128 && last_frame[two].ly>=254 && PROFILE[two].original.ly==255);
    CHK(PROFILE[one].keys.held==1 && PROFILE[two].keys.held==4);
    CHK(PROFILE[one].id.sub==0 && PROFILE[two].id.sub==1);
    /* Atalho sem Home também no segundo jogador. */
    b[3]=0;b[2]=128;b[4]=3;
    sends(0,address[1],b0,n,1010);
    CHK(out(two)==PS && out(one)==SQUARE);
    b[4]=0;sends(0,address[1],b0,n,400);
    CHK(!out(two));
    a[3]=0;a[1]=128;sends(0,address[0],a0,n,10);
    CHK(!out(one));
    /* Perfis separados. */
    Config c=PROFILE[two].config;
    c.map[LOGICAL+1]=16;
    save(two,&c);
    a[3]=b[3]=2;
    sends(0,address[0],a0,n,10);sends(0,address[1],b0,n,10);
    CHK(out(one)==CROSS && out(two)==SQUARE);
    a[3]=b[3]=0;
    sends(0,address[0],a0,n,10);sends(0,address[1],b0,n,10);
    CHK(!out(one) && !out(two));
    CHK(strstr(action(two,"defaults"),"\"ok\":1"));
    unplug(0);
    CHK(!players());
    run(5100);                             /* a 3.2.3 espera 5 s pela volta */
    CHK(!SLOT[one].status && !SLOT[two].status);
}
static void two_players(void)
{
    /* Uma interface, dois joysticks separados pelo número do relatório. */
    Bytes both={0};
    player(&both,4,1);
    player(&both,4,2);
    Plug *p=new_device(0,BOARD_VID,0x0201);
    add_hid(p,&both,8);
    two(p,(int[]){0x81,0x81},1);

    /* Uma interface HID para cada jogador. */
    Bytes b={0};
    player(&b,4,0);
    p=new_device(0,BOARD_VID,0x0202);
    add_hid(p,&b,8);
    add_hid(p,&b,8);
    two(p,(int[]){0x81,0x82},0);
}

/* Dois controles XInput na mesma placa. */
static void two_xinput(void)
{
    Plug *p=new_device(0,BOARD_VID,0x0203);
    for (int i=0; i<2; ++i) {
        add_interface(p,0xff,0x5d,1,2);
        PUT(&p->config,16,0x21,0x10,1,1,0x24,(uint8_t)(0x81+i),20,0,0,0,0x13,(uint8_t)(1+i),0,3,0);
        add_endpoint(p,0x81+i,32);
        add_endpoint(p,1+i,32);
    }
    int one=attach(p);
    CHK(usb(0)[3]==USB_XINPUT && players()==1);
    uint8_t a[20]={0,20},b[20]={0,20};
    sends(0,0x82,b,20,10);
    CHK(players()==1);
    b[3]=0x10;sends(0,0x82,b,20,40);
    CHK(players()==1);
    b[3]=0;sends(0,0x82,b,20,10);
    CHK(players()==2 && !out(one));
    int two=slot_of(0,1);
    CHK(two>=0);
    ready(two);
    b[3]=0x10;sends(0,0x82,b,20,40);
    CHK(out(two)==CROSS);
    a[3]=0x20;b[3]=0x40;
    sends(0,0x81,a,20,10);sends(0,0x82,b,20,10);
    CHK(out(one)==CIRCLE && out(two)==SQUARE);
    unplug(0);
    CHK(!players());
}

/* Quatro jogadores: duas interfaces, cada uma com dois joysticks. */
static void four_players(void)
{
    Bytes both={0};
    player(&both,4,1);
    player(&both,4,2);
    Plug *p=new_device(0,BOARD_VID,0x0204);
    add_hid(p,&both,8);
    add_hid(p,&both,8);
    attach(p);
    uint8_t d[5]={0,128,128};
    for (int k=1; k<4; ++k) {
        d[0]=(uint8_t)(1+k%2);d[3]=1;
        sends(0,0x81+k/2,d,5,40);
        CHK(players()==k);
        d[3]=0;
        sends(0,0x81+k/2,d,5,10);
        CHK(players()==k+1);
        for (int i=0; i<PLAYERS; ++i) if (SLOT[i].status==1) ready(i);
        run(40);
    }
    unsigned used=0;
    for (int k=0; k<4; ++k) {
        d[0]=(uint8_t)(1+k%2);d[3]=(uint8_t)(1<<k);
        sends(0,0x81+k/2,d,5,10);
        int hit=-1;
        for (int s=0; s<PLAYERS; ++s) if (out(s)==console[k]) { CHK(hit<0); hit=s; }
        CHK(hit>=0 && !(used & 1u<<hit));
        used|=1u<<hit;
        d[3]=0;sends(0,0x81+k/2,d,5,10);
        CHK(!out(hit));
    }
    CHK(used==15);
    unplug(0);
    CHK(!players());
}

/* ---- Quem não é um segundo jogador ---- */

static void not_players(void)
{
    /* Controle sem fio comum: teclado, mouse e um gamepad no mesmo receptor. */
    Plug *p=new_device(0,BOARD_VID,0x0301);
    Bytes kb={0},mixed={0},b={0};
    PUT(&kb,5,1,9,6,0xa1,1,5,7,0x19,0xe0,0x29,0xe7,0x15,0,0x25,1,0x75,1,0x95,8,0x81,2,0xc0);
    PUT(&mixed,5,1,9,2,0xa1,1,0x85,1,5,9,0x19,1,0x29,3,0x15,0,0x25,1,0x75,1,0x95,3,0x81,2,
        0x75,5,0x95,1,0x81,3,5,1,9,0x30,9,0x31,0x15,0x81,0x25,127,0x75,8,0x95,2,0x81,6,0xc0,
        5,12,9,1,0xa1,1,0x85,2,0x15,0,0x26,255,3,0x19,0,0x2a,255,3,0x75,16,0x95,1,0x81,0,0xc0);
    player(&b,5,0);
    int i=add_interface(p,3,1,1,1);
    p->report[i]=kb;
    add_endpoint(p,0x81,8);
    add_hid(p,&mixed,8);
    add_hid(p,&b,8);
    int s=attach(p);
    CHK(usb(0)[0x14]==1);
    uint8_t d[4]={128,128,2};
    sends(0,0x83,d,4,10);
    CHK(out(s)==CROSS && players()==1);
    unplug(0);

    /* Um só controle com botões e comandos de mídia em números diferentes. */
    p=new_device(0,BOARD_VID,0x0302);
    b=(Bytes){0};
    player(&b,5,1);
    PUT(&b,5,12,9,1,0xa1,1,0x85,2,0x15,0,0x25,1,0x0a,0x23,2,0x75,1,0x95,1,0x81,2,0x95,7,0x81,3,0xc0);
    add_hid(p,&b,8);
    s=attach(p);
    CHK(usb(0)[0x14]==1 && PROFILE[s].native);
    uint8_t e[5]={1,128,128,2},m[2]={2,1};
    sends(0,0x81,e,5,10);
    CHK(out(s)==CROSS);
    sends(0,0x81,m,2,10);
    CHK(out(s)==(CROSS|PS) && players()==1);
    unplug(0);

    /* A segunda interface não abre: o primeiro jogador continua valendo. */
    p=new_device(0,BOARD_VID,0x0303);
    b=(Bytes){0};
    player(&b,4,0);
    add_hid(p,&b,8);
    add_hid(p,&b,8);
    p->refuse=0x82;
    s=attach(p);
    CHK(players()==1 && usb(0)[0x14]==1);
    sends(0,0x81,d,4,10);
    CHK(out(s)==CROSS);
    unplug(0);
}

/* Um aperto só chama outro jogador quando é só dele. */
static void own_press(void)
{
    /* O mesmo controle em duas interfaces de formatos diferentes. As duas
     * mudam juntas, com alguns milissegundos de atraso, em qualquer ordem. */
    for (int first=0; first<2; ++first) {
        Bytes b={0},c={0};
        player(&b,5,0);
        PUT(&c,5,1,9,4,0xa1,1);keys(&c,16,0);hat(&c,1);axes2(&c,8);PUT(&c,0xc0);
        Plug *p=new_device(0,BOARD_VID,0x0305);
        add_hid(p,&b,8);
        add_hid(p,&c,8);
        int s=attach(p);
        CHK(usb(0)[0x14]==2);
        for (int i=0; i<60; ++i) {
            uint8_t x[4]={128,128,(uint8_t)(1<<i%8)},y[5]={(uint8_t)(1<<i%8),0,8,128,128};
            for (int down=1; down>=0; --down) {
                if (!down) x[2]=y[0]=0;
                if (!first) sends(0,0x81,x,4,i%9);
                sends(0,0x82,y,5,first?i%9:0);
                if (first) sends(0,0x81,x,4,0);
                run(down?20+i:15);
            }
            CHK(players()==1 && !out(s));
        }
        unplug(0);
    }

    Bytes b={0};
    player(&b,4,0);
    Plug *p=new_device(0,BOARD_VID,0x0306);
    add_hid(p,&b,8);
    add_hid(p,&b,8);
    int s=attach(p);
    uint8_t a[4]={128,128,1},d[4]={128,128,4};
    /* Fio preso: botão apertado desde sempre. */
    for (int i=0; i<200; ++i) sends(0,0x82,d,4,10);
    CHK(players()==1);
    d[2]=0;sends(0,0x82,d,4,100);
    unplug(0);
    /* Os dois jogadores apertam no mesmo instante: vale o próximo aperto. */
    p=new_device(0,BOARD_VID,0x0306);
    add_hid(p,&b,8);
    add_hid(p,&b,8);
    s=attach(p);
    d[2]=4;
    sends(0,0x81,a,4,1);sends(0,0x82,d,4,60);
    d[2]=0;sends(0,0x82,d,4,40);
    CHK(players()==1 && out(s)==SQUARE);
    /* O primeiro continua segurando enquanto o segundo entra. */
    d[2]=4;sends(0,0x82,d,4,60);
    d[2]=0;sends(0,0x82,d,4,40);
    CHK(players()==2 && out(s)==SQUARE);
    unplug(0);
}

/* Erros de leitura soltam os dois jogadores que dividem o mesmo cabo. */
static void shared_failure(void)
{
    Bytes both={0};
    player(&both,4,1);
    player(&both,4,2);
    Plug *p=new_device(0,BOARD_VID,0x0401);
    add_hid(p,&both,8);
    int one=attach(p);
    uint8_t a[5]={1,128,128,1},b[5]={2,128,128,2};
    sends(0,0x81,b,5,40);
    b[3]=0;sends(0,0x81,b,5,10);
    int two=slot_of(0,1);
    CHK(two>=0);
    ready(two);
    b[3]=2;sends(0,0x81,b,5,40);
    sends(0,0x81,a,5,40);
    CHK(out(one)==SQUARE && out(two)==CROSS);
    for (int n=0; n<3; ++n) {
        int i=usb_sub(0,0)[2];
        p->transfers[i].status=9;
        p->pipe[i].state=PIPE_READY;
        run(3);
    }
    CHK(!out(one) && !out(two));
    unplug(0);
    CHK(!players());
}

/* ---- Tipo declarado pelo próprio XInput ---- */
static void declared_stick(void)
{
    for (int kind=1; kind<=0x13; ++kind) {
        if (kind>4 && kind!=0x13) continue;
        Plug *p=new_device(0,0x045e,0x028e);
        add_interface(p,0xff,0x5d,1,2);
        PUT(&p->config,16,0x21,0x10,1,(uint8_t)kind,0x24,0x81,20,0,0,0,0x13,2,0,3,0);
        add_endpoint(p,0x81,32);
        add_endpoint(p,2,32);
        int s=attach(p);
        CHK(PROFILE[s].arcade==(kind==3 || kind==0x13));
        uint8_t d[20]={0,20};
        int16_t left=-32768;
        memcpy(d+6,&left,2);
        sends(0,0x81,d,20,10);
        if (kind==3 || kind==0x13) CHK(out(s)==LEFT && last_frame[s].lx==128);
        else CHK(!out(s) && !last_frame[s].lx);
        unplug(0);
    }
}

/* ---- Partes sem botões ---- */

/* Alavanca em uma parte do cabo e botões em outra. A 3.2.1 ficava com a
 * primeira, e nenhum botão saía. */
static void split_board(void)
{
    for (int buttons_at=0; buttons_at<2; ++buttons_at) {
        Bytes part[2];
        memset(part,0,sizeof part);
        for (int i=0; i<2; ++i) {
            PUT(&part[i],5,1,9,4,0xa1,1);
            axes2(&part[i],8);
            if (i==buttons_at) keys(&part[i],16,0);
            PUT(&part[i],0xc0);
        }
        Plug *p=new_device(0,BOARD_VID,(uint16_t)(0x700+buttons_at));
        for (int i=0; i<2; ++i) add_hid(p,&part[i],8);
        int s=attach(p);
        CHK(players()==1);
        for (int k=0; k<8; ++k) {
            uint8_t d[4]={128,128,(uint8_t)(1<<k),0};
            sends(0,0x81+buttons_at,d,4,30);
            CHK(out(s));
            d[2]=0;
            sends(0,0x81+buttons_at,d,4,30);
            CHK(!out(s));
        }
        unplug(0);
    }
}
/* Um aparelho sem nada para apertar não vira jogador. A varredura tenta de
 * novo enquanto ele estiver no cabo, e isso não pode encher o registro. */
static void nothing_to_press(void)
{
    Bytes b={0};
    PUT(&b,5,1,9,4,0xa1,1);
    axes2(&b,8);
    PUT(&b,0xc0);
    Plug *p=new_device(0,BOARD_VID,0x710);
    add_hid(p,&b,8);
    plug_in(p);
    run(5100);                             /* a vaga do teste anterior já saiu */
    CHK(!players());
    long size=ftell(g_log);
    run(60000);
    CHK(!players() && ftell(g_log)==size);
    p->plugged=0;
    run(5);
    plug[0]=(Plug){0};
}

/* ---- Alavanca digital em uma placa fora de qualquer lista ---- */
static int lever_board(void)
{
    Bytes b={0};
    player(&b,4,0);
    Plug *p=new_device(0,0x0079,0x0006);
    add_hid(p,&b,8);
    return attach(p);
}
static void lever(uint8_t x,uint8_t y,int ms)
{
    uint8_t d[4]={x,y};
    sends(0,0x81,d,4,ms);
}
static void digital_lever(void)
{
    static const uint8_t moves[][2]={{0,127},{255,127},{127,0},{127,255}};
    static const uint32_t way[]={LEFT,RIGHT,UP,DOWN};
    int s=lever_board();
    CHK(!PROFILE[s].arcade);
    lever(127,127,8);
    for (int i=0; i<4; ++i) {
        lever(moves[i][0],moves[i][1],40);
        if (i<3) {
            /* Até ter certeza, continua como analógico. */
            CHK(!PROFILE[s].arcade && !out(s));
            CHK(PROFILE[s].original.lx==moves[i][0] && PROFILE[s].original.ly==moves[i][1]);
            CHK(last_frame[s].lx!=128 || last_frame[s].ly!=128);
        } else CHK(PROFILE[s].arcade && out(s)==DOWN && last_frame[s].ly==128);
        lever(127,127,40);
        CHK(!out(s));
    }
    for (int i=0; i<4; ++i) {
        lever(moves[i][0],moves[i][1],8);
        CHK(out(s)==way[i] && last_frame[s].lx==128 && last_frame[s].ly==128);
    }
    lever(0,0,8);
    CHK(out(s)==(LEFT|UP));
    lever(127,127,8);
    CHK(!out(s));
    /* A escolha feita na página continua mandando. */
    Config c=PROFILE[s].config;
    c.stick=STICK_OFF;
    save(s,&c);
    lever(0,127,40);
    CHK(!out(s) && last_frame[s].lx==0);
    lever(127,127,8);
    CHK(strstr(action(s,"defaults"),"\"ok\":1"));
    unplug(0);

    /* Controles com botão ANALOG mandam as setas como alavanca até serem
     * ligados. O primeiro valor do meio devolve o analógico. */
    s=lever_board();
    lever(127,127,8);
    for (int i=0; i<4; ++i) { lever(0,127,8);lever(127,127,8); }
    CHK(PROFILE[s].arcade);
    lever(60,127,8);
    CHK(!PROFILE[s].arcade && !out(s) && last_frame[s].lx<128 && last_frame[s].lx>0);
    for (int i=0; i<8; ++i) {
        lever(0,127,8);
        CHK(!PROFILE[s].arcade && !out(s) && last_frame[s].lx==0);
        lever(127,127,8);
    }
    unplug(0);

    /* Um analógico passa pelo meio do curso. Uma vez basta para saber. */
    s=lever_board();
    lever(127,127,8);
    lever(190,127,8);
    for (int i=0; i<20; ++i) {
        lever(i&1?255:0,127,8);
        CHK(!PROFILE[s].arcade && !out(s));
        lever(127,127,8);
    }
    unplug(0);
    s=lever_board();
    for (int i=0; i<20; ++i) {
        static const uint8_t swing[]={127,150,215,255,255,201,140};
        for (unsigned j=0; j<sizeof swing; ++j) lever(swing[j],127,8);
        CHK(!PROFILE[s].arcade);
    }
    unplug(0);
    /* Eixo solto, preso em um canto ou ausente não é alavanca. */
    s=lever_board();
    for (int i=0; i<20; ++i) { lever(0,0,8); CHK(!PROFILE[s].arcade); }
    unplug(0);
}

/* ---- Conecta, desconecta e estraga descritores ao acaso ---- */
static uint32_t dice(void)
{
    static uint32_t x=0x5eed1234u;
    x^=x<<13;x^=x>>17;x^=x<<5;
    return x;
}
static void random_board(int k)
{
    Plug *p=new_device(k,(uint16_t)(BOARD_VID+dice()%3),(uint16_t)(dice()%4));
    int sides=1+(int)(dice()%5),packet=(int[]){8,8,16,32,64,37}[dice()%6];
    for (int i=0; i<sides; ++i) {
        if (dice()%6==0) {
            add_interface(p,0xff,0x5d,1,2);
            PUT(&p->config,16,0x21,0x10,1,(uint8_t)(dice()%5),0x24,(uint8_t)(0x81+i),20,0,0,0,0x13,1,0,3,0);
            add_endpoint(p,0x81+i,32);
            add_endpoint(p,1+i,32);
            continue;
        }
        Bytes b={0};
        int inside=1+(int)(dice()%4);
        for (int j=0; j<inside; ++j) player(&b,dice()%4?4+(int)(dice()&1):6,inside>1?j+1:0);
        if (dice()%4==0) for (int n=1+(int)(dice()%4); n; --n) b.d[dice()%(uint32_t)b.n]=(uint8_t)dice();
        add_hid(p,&b,packet);
    }
    if (dice()%6==0) p->refuse=0x81+(int)(dice()%(uint32_t)sides);
    plug_in(p);
    /* O tamanho total e os cabeçalhos ficam certos em 5 de cada 6 vezes. */
    if (dice()%6==0) p->config.d[9+dice()%(uint32_t)(p->config.n-9)]=(uint8_t)dice();
}
static void consistent(void)
{
    static int64_t left[PLAYERS];
    int used[PLAYERS][PLAYERS]={{0}};
    for (int s=0; s<PLAYERS; ++s) {
        /* Sem aparelho, a vaga só pode estar esperando a volta, por até 5 s. */
        int waits=SLOT[s].status==3 && !PROFILE[s].active;
        if (!waits) left[s]=0; else if (!left[s]) left[s]=bench_us;
        CHK(waits ? bench_us-left[s]<=5010000 : !!SLOT[s].status==PROFILE[s].active);
        int index=BASE[0xab620+s],sub=BASE[0xab624+s];
        CHK(!!index==PROFILE[s].active);
        if (!index) continue;
        CHK(index<=PLAYERS && sub<PLAYERS && !used[index-1][sub]++);
        CHK(usb(index-1)[0] && slot_of(index-1,sub)==s);
        CHK(PROFILE[s].owner==(Pad *)(usb_sub(index-1,sub)+0x28));
    }
}
static void churn(void)
{
    unsigned peak=0,met=0;
    for (int round=0; round<400; ++round) {
        for (int k=0; k<PLUGS; ++k)
            if (!plug[k].plugged && dice()%3) random_board(k);
        for (int ms=0; ms<1700; ms+=2) {
            for (int k=0; k<PLUGS && ms>200; ++k) {
                Plug *p=&plug[k];
                if (!p->plugged || !p->inputs || dice()%8) continue;
                Endpoint *e=&p->in[dice()%(uint32_t)p->inputs];
                if (e->tail-e->head>8) continue;
                uint8_t d[64];
                for (unsigned i=0; i<sizeof d; ++i) d[i]=(uint8_t)(dice()%3?0:dice());
                d[0]=(uint8_t)(dice()%5);
                device_sends(k,e->address,d,dice()%4?4+(int)(dice()&1):1+(int)(dice()%64));
            }
            run(2);
            for (int s=0; s<PLAYERS; ++s) if (SLOT[s].status==1) ready(s);
        }
        consistent();
        unsigned now=(unsigned)players();
        met+=now;
        if (now>peak) peak=now;
        for (int s=0; s<PLAYERS; ++s)
            if (PROFILE[s].active) CHK(strstr(get_profile(s),"\"seats\":"));
        for (int k=0; k<PLUGS; ++k)
            if (plug[k].plugged && dice()%2) { plug[k].plugged=0; run(5); plug[k]=(Plug){0}; consistent(); }
    }
    for (int k=0; k<PLUGS; ++k) { plug[k].plugged=0; run(5); plug[k]=(Plug){0}; }
    consistent();
    run(5100);
    for (int s=0; s<PLAYERS; ++s) CHK(!SLOT[s].status);
    CHK(!players() && peak==PLAYERS && met>400);
}

int main(int argc,char **argv)
{
    if (argc<2) return 2;
    static const struct { const char *name; void (*test)(void); } all[]={
        {"leitura",whole_reads},{"protocolos",whole_protocols},{"repetido",repeated_axis},{"ordem",orders},
        {"dois",two_players},{"xinput2",two_xinput},{"quatro",four_players},
        {"enganos",not_players},{"aperto",own_press},{"erros",shared_failure},{"tipo",declared_stick},
        {"partes",split_board},{"vazio",nothing_to_press},
        {"alavanca",digital_lever},{"acaso",churn}};
    mount_elf(1,argv[1]);
    for (unsigned i=0; i<sizeof all/sizeof *all; ++i)
        if (argc<3 || !strcmp(argv[2],all[i].name)) {
            all[i].test();
            if (argc>2) printf("OK %s\n",all[i].name);
        }
    unmount_elf();
    printf("OK %lu verificações de placas de fliperama\n",verify_count);
    return 0;
}

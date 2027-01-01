/* SPDX-License-Identifier: GPL-3.0-or-later
 * Erros achados na 3.2.0 e corrigidos na 3.2.1. Cada parte falha na 3.2.0.
 * Tudo é simulado: não substitui o teste com o controle no console.
 */
#define SIMULATED_BUS
#include "api.h"
#include "cabo.h"

enum { VID=0x6b6b };
static uint32_t out(int s) { return last_frame[s].buttons; }
static void sends(const uint8_t *d,int n,int ms)
{
    device_sends(0,0x81,d,n);
    run(ms);
}
static void joystick(Bytes *b,int id)
{
    PUT(b,5,1,9,4,0xa1,1);
    if (id) PUT(b,0x85,(uint8_t)id);
    PUT(b,9,0x30,9,0x31,0x15,0,0x26,255,0,0x75,8,0x95,2,0x81,2);
}
static void buttons(Bytes *b,int first,int last)
{
    PUT(b,5,9,0x19,(uint8_t)first,0x29,(uint8_t)last,0x15,0,0x25,1,0x75,1,
        0x95,(uint8_t)(last-first+1),0x81,2);
}
static void filler(Bytes *b,int bytes)
{
    if (bytes>0) PUT(b,0x75,8,0x95,(uint8_t)bytes,0x81,3);
}

/* ---- Relatório que não fecha em 128 bytes arredondados ---- */

/* Um botão no começo e outro no último byte. Nada pode ser cortado. */
static void whole_report(void)
{
    static const uint8_t size[][2]={{100,104},{100,105},{100,128},{120,121},{48,100},
                                    {20,121},{33,100},{64,100},{64,128},{128,128}};
    for (unsigned i=0; i<sizeof size/sizeof *size; ++i) {
        int bytes=size[i][1];
        Bytes b={0};
        joystick(&b,0);buttons(&b,1,8);filler(&b,bytes-4);buttons(&b,9,16);PUT(&b,0xc0);
        Plug *p=new_device(0,VID,(uint16_t)(0x100+i));
        add_hid(p,&b,size[i][0]);
        int s=attach(p);
        uint8_t d[128]={128,128};
        for (int k=0; k<20; ++k) {
            d[2]=2;sends(d,bytes,20);CHK(out(s)==CROSS);
            d[2]=0;sends(d,bytes,20);CHK(!out(s));
            d[bytes-1]=4;sends(d,bytes,20);CHK(out(s)==L3);
            d[bytes-1]=0;sends(d,bytes,20);CHK(!out(s));
        }
        CHK(!p->overflows);
        unplug(0);
    }
}

/* ---- Relatórios de tamanhos diferentes na mesma leitura ---- */

static int two_sizes(int id,int packet,int first,int second)
{
    Bytes b={0};
    joystick(&b,1);buttons(&b,1,16);filler(&b,first-5);PUT(&b,0xc0);
    joystick(&b,2);buttons(&b,1,16);filler(&b,second-5);PUT(&b,0xc0);
    Plug *p=new_device(0,VID,(uint16_t)id);
    add_hid(p,&b,packet);
    return attach(p);
}
/* A placa só envia quando algo muda. Cada relatório precisa valer na hora. */
static void mixed_sizes(void)
{
    static const uint8_t size[][3]={{8,8,16},{8,16,8},{8,8,24},{8,16,24},{8,8,12},
                                    {8,24,64},{16,16,40},{64,64,100},{64,5,5},{8,8,8}};
    for (unsigned i=0; i<sizeof size/sizeof *size; ++i) {
        int n=size[i][1],m=size[i][2],one=two_sizes(0x200+(int)i,size[i][0],n,m);
        uint8_t x[128]={1,128,128},y[128]={2,128,128};
        for (int k=0; k<20; ++k) {
            x[3]=2;sends(x,n,20);CHK(out(one)==CROSS);
            x[3]=0;sends(x,n,20);CHK(!out(one));
        }
        y[3]=2;sends(y,m,60);
        y[3]=0;sends(y,m,60);
        CHK(players()==2);
        int two=slot_of(0,1);
        CHK(two>=0);
        ready(two);
        run(40);
        for (int k=0; k<20; ++k) {
            x[3]=2;sends(x,n,20);CHK(out(one)==CROSS && !out(two));
            y[3]=4;sends(y,m,20);CHK(out(one)==CROSS && out(two)==CIRCLE);
            x[3]=0;sends(x,n,20);CHK(!out(one) && out(two)==CIRCLE);
            y[3]=0;sends(y,m,20);CHK(!out(one) && !out(two));
        }
        /* Os dois no mesmo instante, um relatório colado no outro. */
        x[3]=2;y[3]=4;device_sends(0,0x81,x,n);sends(y,m,30);
        CHK(out(one)==CROSS && out(two)==CIRCLE);
        x[3]=y[3]=0;device_sends(0,0x81,y,m);sends(x,n,30);
        CHK(!out(one) && !out(two) && !plug[0].overflows);
        unplug(0);
    }

    /* O segundo relatório é do fabricante, sem nenhum botão. */
    Bytes b={0};
    joystick(&b,1);buttons(&b,1,16);filler(&b,3);PUT(&b,0xc0);
    PUT(&b,6,0,255,9,1,0xa1,1,0x85,2,9,2,0x15,0,0x26,255,0,0x75,8,0x95,15,0x81,2,0xc0);
    Plug *p=new_device(0,VID,0x0220);
    add_hid(p,&b,8);
    int s=attach(p);
    uint8_t x[8]={1,128,128},z[16];
    memset(z,255,sizeof z);z[0]=2;
    for (int k=0; k<20; ++k) {
        x[3]=2;sends(x,8,20);CHK(out(s)==CROSS);
        sends(z,16,20);CHK(out(s)==CROSS);
        x[3]=0;sends(x,8,20);CHK(!out(s));
        sends(z,16,20);CHK(!out(s));
    }
    unplug(0);
}
/* Pacote vazio no fim, erro no meio e pedaço que nunca se completa. */
static void broken_pieces(void)
{
    int one=two_sizes(0x0230,8,8,24);
    uint8_t x[8]={1,128,128},y[24]={2,128,128};
    y[3]=2;sends(y,24,60);y[3]=0;sends(y,24,60);
    int two=slot_of(0,1);
    CHK(two>=0);
    ready(two);
    run(40);
    x[3]=2;device_sends(0,0x81,x,8);device_ends(0,0x81);run(20);CHK(out(one)==CROSS);
    x[3]=0;device_sends(0,0x81,x,8);device_ends(0,0x81);run(20);CHK(!out(one));
    y[3]=4;device_sends(0,0x81,y,16);device_ends(0,0x81);run(20);CHK(out(two)==CIRCLE);
    y[3]=0;sends(y,24,20);CHK(!out(two));

    y[3]=4;sends(y,8,3);
    int i=usb_sub(0,0)[2];
    plug[0].transfers[i].status=9;
    plug[0].pipe[i].state=PIPE_READY;
    run(3);
    y[3]=1;sends(y,24,20);CHK(out(two)==SQUARE);
    y[3]=0;sends(y,24,20);CHK(!out(two));

    y[3]=4;sends(y,8,300);
    x[3]=2;sends(x,8,20);CHK(out(one)==CROSS && !out(two));
    x[3]=0;sends(x,8,20);CHK(!out(one));
    y[3]=1;sends(y,24,20);CHK(out(two)==SQUARE);
    y[3]=0;sends(y,24,20);CHK(!out(two));
    unplug(0);
}

/* ---- Fim do modo Testar com algo apertado ---- */

/* Pela página ou por tempo, o que já estava apertado não pode chegar ao jogo. */
static void leaving_test_mode(void)
{
    static const uint8_t pad24[]={5,1,9,4,0xa1,1,9,0x30,9,0x31,0x15,0,0x26,255,0,0x75,8,0x95,2,0x81,2,
        5,9,0x19,1,0x29,24,0x15,0,0x25,1,0x75,1,0x95,24,0x81,2,0xc0};
    for (int k=0; k<12; ++k) {
        int timeout=k&1, always=k>>1&1, what=k>>2;
        prepare_usb(0,0,0x0079,0x0006,USB_HID);
        CHK(FN(VA_ap_setup,int(*)(Hid *,const uint8_t *,int,unsigned,unsigned,const char *))
            ((Hid *)(usb_sub(0,0)+0x54),pad24,sizeof pad24,0x0079,0x0006,"/data/anypad/maps"));
        int s=register_usb(0,0);
        PROFILE[s].config.stick=STICK_DPAD;
        PROFILE[s].config.map[LOGICAL+19]=1+14;
        uint8_t up[5]={128,128},d[5]={128,128};
        if (what==0) d[2]=2;       /* botão comum */
        else if (what==1) d[0]=0;  /* alavanca */
        else d[4]=8;               /* botão 20, remapeado */
        /* O que este aperto faz fora do teste. */
        report_usb(0,0,up,5);advance(20000);
        report_usb(0,0,d,5);advance(20000);
        uint32_t want=out(s);
        CHK(want && (what!=1 || want==LEFT));
        report_usb(0,0,up,5);advance(20000);
        CHK(!out(s));
        TEST_UNTIL[s]=bench_us+4000000;
        advance(20000);
        report_usb(0,0,d,5);advance(20000);
        CHK(!out(s));
        if (timeout) bench_us+=4100000;
        else FN(0x1fa7e,void(*)(int,int))(s,3);
        for (int i=0; i<50; ++i) {
            if (always || !i) report_usb(0,0,d,5);
            advance(10000);
            CHK(!out(s) && last_frame[s].lx==128);
        }
        report_usb(0,0,up,5);advance(20000);
        CHK(!out(s));
        report_usb(0,0,d,5);advance(20000);
        CHK(out(s)==want);
        report_usb(0,0,up,5);advance(20000);
        CHK(!out(s));
        drop(s);
    }
    memset(usb(0),0,0x2728);       /* foi montado à mão, sem cabo para tirar */
}

/* ---- Relatório completo da Sony por Bluetooth ---- */

static uint32_t crc_bt(const uint8_t *p,int n)
{
    uint32_t c=~0u;
    for (int i=-1; i<n; ++i) {
        c^=i<0 ? 0xa1 : p[i];
        for (int b=0; b<8; ++b) c=c>>1 ^ (c&1 ? 0xedb88320u : 0);
    }
    return ~c;
}
static void full(int s,int ds5,int sensors,uint8_t keys,int damaged)
{
    uint8_t r[78]={0};
    if (ds5) { r[0]=0x31;r[1]=2;memset(r+2,128,4);r[9]=keys; }
    else { r[0]=0x11;r[1]=0xc0;memset(r+3,128,4);r[7]=keys; }
    if (sensors) {
        int16_t g=8192;
        uint32_t t=(uint32_t)bench_us;
        memcpy(r+(ds5?0x19:0x17),&g,2);
        memcpy(r+(ds5?0x1d:0x0c),&t,ds5?4:2);
    }
    uint32_t c=crc_bt(r,74) ^ (damaged ? 0x100u : 0);
    memcpy(r+74,&c,4);
    report_bt(s,r,78);
    advance(20000);
}
static void full_reports(void)
{
    /* Botões e eixos no relatório 1. Em "both", o aparelho também declara os
     * relatórios completos, só que como dados do fabricante. */
    static const uint8_t both[]={5,1,9,5,0xa1,1,0x85,1,5,9,0x19,1,0x29,8,0x15,0,0x25,1,0x75,1,0x95,8,0x81,2,
        5,1,9,0x30,9,0x31,0x15,0,0x26,255,0,0x75,8,0x95,2,0x81,2,
        6,0,255,0x85,0x11,9,0x20,0x15,0,0x26,255,0,0x75,8,0x95,77,0x81,2,0x85,0x31,9,0x20,0x95,77,0x81,2,0xc0};
    uint8_t simple[42];
    memcpy(simple,both,41);
    simple[41]=0xc0;
    for (int k=0; k<48; ++k) {
        int ds5=k&1, declared=k>>1&1, sensors=k>>2&1, sony=k>>3&1, mode=k>>4;
        uint16_t vid=sony?0x054c:0x1234, pid=sony?(ds5?0x0ce6:0x09cc):0x5678;
        uint8_t *l=bt_link(0);
        memset(l,0,0x18e8);
        Device id={.vid=vid,.pid=pid,.name="Clone",.address={1,2,3,4,5,0x40}};
        *(int *)l=1;*(int *)(l+0xc)=1;*(int *)(l+0x580)=1;
        memcpy(l+4,id.address,6);memcpy(l+0x64,&id,4);
        *(void **)(l+0x68)=BASE+0x2ac00;
        *(Pad *)(l+0x990)=(Pad){.lx=128,.ly=128,.rx=128,.ry=128};
        CHK(FN(VA_ap_setup,int(*)(Hid *,const uint8_t *,int,unsigned,unsigned,const char *))
            ((Hid *)(l+0x9d0),declared?both:simple,declared?(int)sizeof both:(int)sizeof simple,vid,pid,
             "/data/anypad/maps"));
        FN(0x16290,void(*)(void *,int,const Device *))(NULL,0,&id);
        ready(0);
        int chosen=mode==1;
        PROFILE[0].config.mode=mode==2 ? IMU_OFF : !chosen ? IMU_AUTO : ds5 ? IMU_DS5 : IMU_DS4;
        uint8_t r[4]={1,1,128,128};
        report_bt(0,r,4);advance(20000);
        uint32_t before=out(0);
        CHK(before);
        /* Marca desconhecida e soma de verificação errada: não é prova de nada. */
        if (!sony && !chosen) { full(0,ds5,sensors,8,1);CHK(out(0)==before); }
        full(0,ds5,sensors,8,0);
        CHK(!out(0) && !PROFILE[0].keys.held);
        full(0,ds5,sensors,0x28,0);CHK(out(0)==CROSS);
        full(0,ds5,sensors,8,0);CHK(!out(0));
        /* De volta ao relatório simples. */
        report_bt(0,r,4);advance(20000);CHK(out(0)==before);
        r[1]=0;report_bt(0,r,4);advance(20000);CHK(!out(0));
        drop(0);
    }
}

/* ---- Endereço fora da área dos jogadores ---- */

static void wrong_seat(void)
{
    static uint8_t before[0x4000];
    two_sizes(0x0240,64,5,5);
    uint8_t *s=usb(0)+0x100;       /* cabeçalho do aparelho, não um jogador */
    uint32_t down=0x80000,zero=0;
    CHK(!s[11]);
    memcpy(before,BASE+0x240000,sizeof before);
    memcpy(s+0x28,&down,4);
    FN(VA_ap_usb_push,void(*)(uint8_t *))(s);
    memcpy(s+0x28,&zero,4);
    bench_us+=50000;
    FN(VA_ap_usb_push,void(*)(uint8_t *))(s);
    CHK(!memcmp(before,BASE+0x240000,sizeof before));
    CHK(players()==1);
    unplug(0);
}

int main(int argc,char **argv)
{
    if (argc<2) return 2;
    static const struct { const char *name; void (*test)(void); } all[]={
        {"cortado",whole_report},{"misturado",mixed_sizes},{"pedacos",broken_pieces},
        {"tempo",leaving_test_mode},{"completo",full_reports},{"endereco",wrong_seat}};
    mount_elf(1,argv[1]);
    for (unsigned i=0; i<sizeof all/sizeof *all; ++i)
        if (argc<3 || !strcmp(argv[2],all[i].name)) {
            all[i].test();
            if (argc>2) printf("OK %s\n",all[i].name);
        }
    unmount_elf();
    printf("OK %lu verificações dos erros corrigidos na 3.2.1\n",verify_count);
    return 0;
}

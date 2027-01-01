/* SPDX-License-Identifier: GPL-3.0-or-later
 * Controles sem botão Home, do pacote recebido até o quadro virtual.
 * Roda o ELF montado, com o relógio e os aparelhos simulados.
 */
#include "api.h"

#define PAIR (CREATE|OPTIONS)
#define TOUCH_MODE (*(int *)(BASE+0x9fd40))
#define TOUCH_READ (*(int *)(BASE+0x9fd44))

static Pad idle={.lx=128,.ly=128,.rx=128,.ry=128};
static uint32_t press(int s,uint32_t keys,long ms)
{
    advance(ms*1000);
    Pad sample=idle;
    sample.buttons=keys;
    direct(s,&sample);
    return last_frame[s].buttons;
}
static uint32_t wait(int s,long ms)
{
    /* O console passa muitas vezes pelo laço entre dois pacotes. */
    for(;ms>0;ms-=5) advance(5000);
    return last_frame[s].buttons;
}
static void calm(int s)
{
    press(s,0,300);
    CHK(!wait(s,400));
}
static void quiet(int s)
{
    FN(VA_ap_quiet,void(*)(int,const Pad *))(s,&idle);
}
static uint32_t shown(int s,const char *key)
{
    const char *json=get_profile(s),*at=strstr(json,key);
    CHK(at);
    return (uint32_t)strtoul(at+strlen(key),NULL,10);
}

static void bluetooth(void)
{
    /* Controle comum, sem Home e sem nenhum ajuste salvo. */
    int s=2;
    add_bt(s,0x5151,0x2100,4,"Generic HID");
    CHK(!PROFILE[s].native && !PROFILE[s].config.home);
    CHK(!press(s,0,5));
    CHK(shown(s,"\"hold\":")==PAIR);
    CHK(!press(s,PAIR,5));
    CHK(!wait(s,990));
    CHK(wait(s,15)==PS);
    CHK(wait(s,2000)==PS);
    CHK(shown(s,"\"hits\":")==1);
    CHK(!press(s,0,5));
    CHK(!wait(s,300));
    /* Toque curto dos dois: o jogo recebe os dois, uma vez. */
    CHK(!press(s,PAIR,5));
    CHK(press(s,0,200)==PAIR);
    CHK(!wait(s,80));
    /* Os atalhos antigos continuam aqui. O fim deles fica fora da bancada. */
    CHK(press(s,L3|R3,20)==PS);
    quiet(s);calm(s);
    CHK(press(s,L3|TRIANGLE,20)==PS);
    quiet(s);calm(s);
    /* Sair no meio não deixa nada apertado. */
    CHK(!press(s,PAIR,5));
    quiet(s);
    CHK(!wait(s,3000));
    CHK(!PROFILE[s].buttons.hold_at);
    calm(s);
    CHK(!press(s,PAIR,5));
    drop(s);
    add_bt(s,0x5151,0x2100,4,"Generic HID");
    CHK(!wait(s,3000));
    drop(s);
}

static void xinput(void)
{
    /* O protocolo tem o bit Guide, mas a placa pode não ter o botão. */
    prepare_usb(0,0,0x045e,0x028e,USB_XINPUT);
    int s=register_usb(0,0);
    uint8_t d[20]={0,20};
    report_usb(0,0,d,20);
    CHK(PROFILE[s].native && shown(s,"\"hold\":")==PAIR);
    d[2]=0x30;
    advance(8000);report_usb(0,0,d,20);
    CHK(!last_frame[s].buttons);
    CHK(wait(s,1005)==PS);
    d[2]=0;report_usb(0,0,d,20);
    CHK(!wait(s,300));
    CHK(!PROFILE[s].ps_seen);
    /* Apertou o Guide de verdade: ele existe, o atalho automático sai. */
    d[3]=4;
    advance(8000);report_usb(0,0,d,20);
    CHK(last_frame[s].buttons==PS);
    d[3]=0;
    advance(8000);report_usb(0,0,d,20);
    CHK(!wait(s,300));
    CHK(!shown(s,"\"hold\":"));
    d[2]=0x20;
    advance(8000);report_usb(0,0,d,20);
    CHK(last_frame[s].buttons==CREATE);
    d[2]=0x30;
    advance(8000);report_usb(0,0,d,20);
    CHK(last_frame[s].buttons==PAIR);
    CHK(wait(s,3000)==PAIR);
    d[2]=0;report_usb(0,0,d,20);
    CHK(!wait(s,300));
    drop(s);
}

static void official(void)
{
    /* Os oficiais têm o botão PS. Nada muda neles. */
    int s=1;
    add_bt(s,0x054c,0x0ce6,1,"DualSense");
    CHK(!press(s,0,5));
    CHK(!shown(s,"\"hold\":"));
    CHK(press(s,CREATE,5)==CREATE);
    CHK(press(s,PAIR,5)==PAIR);
    CHK(wait(s,3000)==PAIR);
    calm(s);drop(s);
    add_bt(s,0x045e,0x0b13,4,"Xbox Wireless Controller");
    CHK(!press(s,0,5));
    CHK(press(s,PAIR,5)==PAIR);
    CHK(wait(s,3000)==PAIR);
    calm(s);drop(s);
    prepare_usb(1,0,0x054c,0x09cc,USB_DS4);
    s=register_usb(1,0);
    uint8_t d[64]={1,128,128,128,128,8,0x30};
    report_usb(1,0,d,sizeof d);
    CHK(last_frame[s].buttons==PAIR);
    CHK(wait(s,3000)==PAIR);
    drop(s);
}

static void arcade_board(void)
{
    /* Placa de luta no protocolo do PS4, sem L3, R3 e PS ligados. */
    prepare_usb(2,0,0x0f0d,0x008a,USB_DS4);
    int s=register_usb(2,0);
    CHK(PROFILE[s].arcade);
    uint8_t d[64]={1,128,128,128,128,8};
    report_usb(2,0,d,sizeof d);
    d[5]=2;d[6]=0x10;
    advance(4000);report_usb(2,0,d,sizeof d);
    CHK(last_frame[s].buttons==RIGHT);
    d[5]=0;d[6]=0x30;
    advance(40000);report_usb(2,0,d,sizeof d);
    CHK(last_frame[s].buttons==UP);
    CHK(wait(s,995)==UP);
    CHK(wait(s,15)==(PS|UP));
    d[5]=8;d[6]=0;report_usb(2,0,d,sizeof d);
    CHK(!wait(s,300));
    drop(s);

    /* Troca de fios feita na página: B7 vira SELECT e B8 vira START. */
    const uint8_t desc[]={5,1,9,4,0xa1,1,9,0x30,9,0x31,0x15,0,0x26,255,0,0x75,8,0x95,2,0x81,2,
                          5,9,0x19,1,0x29,12,0x15,0,0x25,1,0x75,1,0x95,12,0x81,2,0x75,4,0x95,1,0x81,3,0xc0};
    prepare_usb(2,0,0x6a6a,0x0020,USB_HID);
    Hid *ctx=(Hid *)(usb_sub(2,0)+0x54);
    CHK(FN(0x1e70,int(*)(Hid *,const uint8_t *,int,int,int,const char *))
        (ctx,desc,sizeof desc,0x6a6a,0x20,"USB Arcade"));
    s=register_usb(2,0);
    uint8_t p[4]={128,128,0,0};
    report_usb(2,0,p,4);
    CHK(shown(s,"\"hold\":")==PAIR);
    Config c=PROFILE[s].config;
    c.map[LOGICAL+6]=1;c.map[LOGICAL+7]=4;
    save(s,&c);
    p[2]=0xc0;
    advance(4000);report_usb(2,0,p,4);
    CHK(!last_frame[s].buttons);
    CHK(wait(s,1005)==PS);
    p[2]=0;report_usb(2,0,p,4);
    CHK(!wait(s,300));
    /* Escolher outro atalho na página desliga o automático. */
    c.home=HOME_ORDER;c.count=3;c.keys[0]=6;c.keys[1]=4;c.keys[2]=3;
    save(s,&c);
    CHK(!PROFILE[s].keys.hold && shown(s,"\"hold\":")==PAIR);
    p[2]=0xc0;
    advance(4000);report_usb(2,0,p,4);
    CHK(last_frame[s].buttons==PAIR && wait(s,3000)==PAIR);
    CHK(strstr(action(s,"defaults"),"\"ok\":1"));
    p[2]=0;report_usb(2,0,p,4);
    CHK(!wait(s,300) && PROFILE[s].keys.hold==PAIR);
    drop(s);
}

static void guessed_ps(void)
{
    /* Até 14 botões, o mapa genérico supõe que B13 é o PS. Quem dá outra
     * função ao B13 fica de novo sem Home e recebe o atalho de volta. */
    const uint8_t desc[]={5,1,9,4,0xa1,1,9,0x30,9,0x31,0x15,0,0x26,255,0,0x75,8,0x95,2,0x81,2,
                          5,9,0x19,1,0x29,13,0x15,0,0x25,1,0x75,1,0x95,13,0x81,2,0x75,3,0x95,1,0x81,3,0xc0};
    prepare_usb(2,0,0x6a6a,0x0021,USB_HID);
    Hid *ctx=(Hid *)(usb_sub(2,0)+0x54);
    CHK(FN(0x1e70,int(*)(Hid *,const uint8_t *,int,int,int,const char *))
        (ctx,desc,sizeof desc,0x6a6a,0x21,"USB Arcade"));
    int s=register_usb(2,0);
    uint8_t p[4]={128,128,0,0x10};
    report_usb(2,0,p,4);
    CHK(last_frame[s].buttons==PS && PROFILE[s].ps_seen==PS_GUESSED);
    CHK(!shown(s,"\"hold\":"));
    p[3]=0;advance(4000);report_usb(2,0,p,4);
    Config c=PROFILE[s].config;
    c.map[LOGICAL+12]=10;
    save(s,&c);
    CHK(shown(s,"\"hold\":")==PAIR);
    p[3]=0x10;advance(4000);report_usb(2,0,p,4);
    CHK(last_frame[s].buttons==R2 && !PROFILE[s].ps_seen);
    p[3]=3;advance(4000);report_usb(2,0,p,4);
    CHK(!last_frame[s].buttons);
    CHK(wait(s,1005)==PS);
    p[3]=0;report_usb(2,0,p,4);
    CHK(!wait(s,300));
    drop(s);
}

static void gamecube(void)
{
    /* Não há SELECT nem L3. O atalho é Z + START. */
    prepare_usb(3,0,0x057e,0x0337,USB_GC);
    *(int *)(usb(3)+20)=4;
    for (int i=1;i<4;++i) {
        uint8_t *x=usb_sub(3,i);
        x[1]=x[2]=x[3]=0xff;
        *(Pad *)(x+0x28)=idle;
    }
    uint8_t d[37]={0x21,0x10,0,0,128,128,128,128,0,0};
    int s=register_usb(3,0);
    report_usb(3,0,d,37);
    CHK(shown(s,"\"hold\":")==(R1|OPTIONS));
    d[3]=2;
    advance(8000);report_usb(3,0,d,37);
    CHK(last_frame[s].buttons==R1);
    d[3]=3;
    advance(8000);report_usb(3,0,d,37);
    CHK(!last_frame[s].buttons);
    CHK(wait(s,1005)==PS);
    d[3]=0;report_usb(3,0,d,37);
    CHK(!wait(s,300));
    drop(s);
}

static void touch_mode(void)
{
    /* O modo touchpad 2 já usa SELECT + START. Ele tem prioridade. */
    int s=0;
    TOUCH_READ=1;TOUCH_MODE=2;
    add_bt(s,0x5151,0x2101,4,"Generic HID");
    CHK(!press(s,0,5));
    CHK(!shown(s,"\"hold\":") && shown(s,"\"holdTaken\":")==1);
    CHK(press(s,PAIR,5)==TOUCH);
    CHK(wait(s,3000)==TOUCH);
    calm(s);
    /* No modo 1 só o SELECT vira touchpad. Os dois juntos viram Home. */
    TOUCH_MODE=1;
    CHK(!press(s,0,5));
    CHK(shown(s,"\"hold\":")==PAIR && !shown(s,"\"holdTaken\":"));
    CHK(!press(s,PAIR,5));
    CHK(wait(s,1005)==PS);
    calm(s);
    CHK(!press(s,CREATE,5));
    CHK(wait(s,155)==TOUCH);
    calm(s);
    TOUCH_MODE=0;
    drop(s);
}

static void test_mode(void)
{
    /* No teste nada chega ao console. A placa sem L3 e R3 consegue sair. */
    for (int repeat=0;repeat<2;++repeat) {
        int s=0;
        add_bt(s,0x5151,0x2102,4,"Generic HID");
        CHK(!press(s,0,5));
        TEST_UNTIL[s]=bench_us+20000000;
        CHK(!press(s,PAIR,10));
        if (repeat) for (int i=0;i<100;++i) CHK(!press(s,PAIR,10));
        else CHK(!wait(s,1005));
        CHK(PROFILE[s].mapped.home_down && TEST_UNTIL[s] && !last_frame[s].buttons);
        CHK(shown(s,"\"home\":")==1);
        if (repeat) for (int i=0;i<160;++i) CHK(!press(s,PAIR,10));
        else CHK(!wait(s,1600));
        CHK(!TEST_UNTIL[s]);
        CHK(!last_frame[s].buttons);
        CHK(!press(s,OPTIONS,10));
        CHK(!press(s,0,10));
        CHK(!wait(s,300));
        CHK(press(s,CROSS,10)==CROSS);
        calm(s);
        drop(s);
    }
}

int main(int argc,char **argv)
{
    if (argc<2) return 2;
    mount_elf(1,argv[1]);
    bluetooth();xinput();official();arcade_board();guessed_ps();gamecube();touch_mode();test_mode();
    unmount_elf();
    printf("OK %lu verificações de controles sem Home\n",verify_count);
}

/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _DEFAULT_SOURCE
#include "check.h"

static Hid hid;
static Packet m;
static RawKeys r;

static void buttons(void)
{
    memset(&hid,0,sizeof hid);
    hid.base.ids=1;
    hid.base.bytes[1]=2;hid.base.bytes[2]=2;
    for (unsigned i=0;i<32;++i) {
        hid.base.button[i]=(HidField){1,(i/16)+1,i%16,1,0,1};
        hid.base.binds[i]=logical_bit(i%17);
    }
    hid.base.home.present=1;
    hid_attach(&hid,0x0f0d,0x008a,NULL,0);
    CHECK(!hid.more.enabled && hid.more.arcade && hid.more.native);
    uint8_t d[]={1,1,0};
    CHECK(hid_read(&hid,d,3,&r,&m,100));
    CHECK(!m.count && r.held==1 && r.available==UINT32_MAX);
    d[0]=2;d[1]=0;d[2]=128;
    CHECK(hid_read(&hid,d,3,&r,&m,200));
    CHECK(r.held==0x80000001 && r.binds[31]==CROSS);
    d[2]=0;
    CHECK(!hid_read(&hid,d,2,&r,&m,300));
    CHECK(hid.more.held==0x80000001);
    CHECK(hid_read(&hid,d,3,&r,&m,400) && r.held==1);
    d[0]=3;
    CHECK(!hid_read(&hid,d,3,&r,&m,600));
    hid_reset(&hid);CHECK(!hid.more.held);
    d[0]=1;d[1]=0x12;
    hid.base.bytes[1]=9;
    CHECK(hid_read(&hid,d,3,&r,&m,700) && r.held==0x12);
}
static void arrays(void)
{
    memset(&hid,0,sizeof hid);
    hid.base.bytes[0]=4;
    hid.base.arrays=1;
    hid.base.array[0]=(HidArray){1,0,0,8,4,9,0,0,32};
    hid_attach(&hid,0x79,6,NULL,0);
    CHECK(!hid.more.arcade && !hid.more.native && hid.more.available==UINT32_MAX);
    hid.base.arrays=2;
    hid.base.array[1]=(HidArray){1,0,0,16,1,0x0c,0,0x223,0x225};
    hid_attach(&hid,0x79,6,NULL,0);
    CHECK(hid.more.native);
    uint8_t d[]={2,14,0,32};
    CHECK(hid_read(&hid,d,4,&r,&m,1000));
    CHECK(r.held==0x80002002);
    d[0]=0;d[1]=33;d[3]=2;
    CHECK(hid_read(&hid,d,4,&r,&m,2000));
    CHECK(r.held==2);
    memset(d,0,sizeof d);
    CHECK(!hid_read(&hid,d,3,&r,&m,3000) && hid.more.held==2);
    CHECK(hid_read(&hid,d,4,&r,&m,4000) && r.held==0);
}

static void sensors(void)
{
    uint8_t desc[]={
        5,1,9,5,0xa1,1,0x85,1,0x05,0x09,0x19,1,0x29,8,0x15,0,0x25,1,0x75,1,0x95,8,0x81,2,
        5,0x20,0x85,2,0x16,0,0x80,0x26,0xff,0x7f,0x75,16,0x95,3,
        0x55,15,0x65,0x15,0x1a,0x57,4,0x2a,0x59,4,0x81,2,
        0x85,3,0x55,13,0x65,0x1a,0x0a,0x53,4,0x0a,0x54,4,0x0a,0x55,4,0x81,2,0xc0
    };
    memset(&hid,0,sizeof hid);
    hid.base.ids=1;hid.base.bytes[1]=1;hid.base.bytes[2]=6;hid.base.bytes[3]=6;
    hid.base.button[0]=(HidField){1,1,0,1,0,1};
    hid_attach(&hid,0x79,6,desc,sizeof desc);
    CHECK(hid.more.enabled && hid.more.supported==63 && !hid.more.arcade);
    uint8_t d[7]={1,1};
    CHECK(hid_read(&hid,d,2,&r,&m,1000) && r.held==1 && !m.count);
    d[0]=2;
    word16(d+1,-500);word16(d+3,900);word16(d+5,300);
    CHECK(hid_read(&hid,d,7,&r,&m,2000) && r.held==1 && m.count==1);
    CHECK(!m.data[0].gravity);
    NEAR(m.data[0].dps[0],-50,1e-4);
    NEAR(m.data[0].dps[1],90,1e-4);
    NEAR(m.data[0].dps[2],30,1e-4);
    d[0]=3;
    word16(d+1,100);word16(d+3,980);word16(d+5,-200);
    CHECK(!hid_read(&hid,d,7,&r,&m,3000) && !m.count);
    d[0]=2;
    CHECK(hid_read(&hid,d,7,&r,&m,4000) && m.count==1);
    CHECK(m.source==SOURCE_HID && m.data[0].gravity);
    NEAR(m.data[0].g[0],.1,1e-5);NEAR(m.data[0].g[1],.98,1e-5);NEAR(m.data[0].g[2],-.2,1e-5);
    for (int i=0;i<7;++i)CHECK(!hid_read(&hid,d,i,&r,&m,7000) && !m.count);
    CHECK(hid_read(&hid,d,7,&r,&m,99000) && !m.data[0].gravity);
    desc[24]=1;
    hid_attach(&hid,0x79,6,desc,sizeof desc);
    CHECK(!hid.more.enabled && !hid_read(&hid,d,7,&r,&m,110000));
}

static void non_aligned(void)
{
    uint8_t descriptor[]={
        5,0x20,0x75,3,0x95,1,0x81,1,0x16,0,0xfc,0x26,0xff,3,0x75,11,
        0x36,0x00,0xfe,0x46,0xff,1,0x55,15,0x66,0x12,0xf0,
        0x0a,0x57,4,0x81,2
    };
    memset(&hid,0,sizeof hid);
    hid.base.bytes[0]=2;
    hid_attach(&hid,1,1,descriptor,sizeof descriptor);
    CHECK(hid.more.enabled && hid.more.supported==1);
    uint8_t d[2]={0};
    word16(d,((uint16_t)-200)<<3);
    CHECK(hid_read(&hid,d,2,&r,&m,3100) && m.count==1);
    double physical=-512+824*1023./2047.;
    NEAR(m.data[0].dps[0],physical*.1*180/M_PI,.001);
    NEAR(m.data[0].dps[1],0,0);
    NEAR(m.data[0].dps[2],0,0);
    descriptor[25]=0xff;
    hid_attach(&hid,1,1,descriptor,sizeof descriptor);
    CHECK(!hid.more.enabled);
}
static void split_gyro(void)
{
    uint8_t descriptor[]={
        5,0x20,0x15,0,0x25,0x7f,0x75,8,0x95,1,
        0x85,11,0x0a,0x57,4,0x81,2,0x85,12,0x0a,0x58,4,0x81,2,
        0x85,13,0x0a,0x59,4,0x81,2
    };
    memset(&hid,0,sizeof hid);
    hid.base.ids=1;
    hid.base.bytes[11]=hid.base.bytes[12]=hid.base.bytes[13]=1;
    hid_attach(&hid,1,1,descriptor,sizeof descriptor);
    CHECK(hid.more.enabled && hid.more.supported==7);
    uint8_t d[2]={11,17};
    CHECK(!hid_read(&hid,d,2,&r,&m,1000));
    d[0]=12;d[1]=18;CHECK(!hid_read(&hid,d,2,&r,&m,8000));
    d[0]=13;d[1]=19;CHECK(!hid_read(&hid,d,2,&r,&m,44000));
    d[0]=11;d[1]=20;CHECK(!hid_read(&hid,d,2,&r,&m,48000));
    d[0]=12;d[1]=21;CHECK(hid_read(&hid,d,2,&r,&m,50000));
    NEAR(m.data[0].dps[0],20,0);
    NEAR(m.data[0].dps[1],21,0);
    NEAR(m.data[0].dps[2],19,0);
    for (int i=0;i<3;++i){
        d[0]=11+i;
        d[1]=i==2?250:25;
        CHECK(!hid_read(&hid,d,2,&r,&m,55000+i));
    }
    d[1]=26;CHECK(hid_read(&hid,d,2,&r,&m,58000));
    NEAR(m.data[0].dps[2],26,0);
    hid_reset(&hid);
    for (uint32_t i=0;i<3;++i){
        d[0]=11+i;
        CHECK(hid_read(&hid,d,2,&r,&m,UINT32_MAX-1000u+i*1000)==(i==2));
    }
}

/* Eixo repetido em seguida no mesmo campo: vale a última cópia. Repetição
 * separada por outro eixo é outra alavanca e não muda nada. */
static void repeated(void)
{
    static const uint8_t d[]={
        5,1,9,4,0xa1,1,0x85,1,0x15,0,0x26,255,0,0x75,8,0x95,6,
        9,0x30,9,0x30,9,0x30,9,0x31,9,0x30,9,0x32,0x81,2,       /* X X X Y X Z */
        0x95,3,9,0x35,0x81,2,                                   /* Rz e duas sobras */
        0x85,2,0x95,4,9,0x33,9,0x33,9,0x33,9,0x33,0x81,2,       /* Rx em outro relatório */
        0x95,2,9,0x34,9,0x34,0x81,3,0xc0                        /* constantes */
    };
    static const uint16_t was[6]={0,24,40,0,32,48}, want[6]={16,24,40,24,32,48};
    memset(&hid,0,sizeof hid);
    hid.base.ids=1;
    hid.base.bytes[1]=9;hid.base.bytes[2]=6;
    for (int i=0; i<6; ++i) hid.base.axes[i]=(HidField){1,i==3 || i==4 ? 2 : 1,was[i],8,0,255};
    hid_attach(&hid,1,1,d,sizeof d);
    for (int i=0; i<6; ++i) {
        CHECK(hid.base.axes[i].offset==want[i]);
        CHECK(hid.base.axes[i].report==(i==3 || i==4 ? 2 : 1) && hid.base.axes[i].size==8);
    }
    /* Dois direcionais ou dois controles deslizantes são peças diferentes. */
    static const uint8_t pair[]={5,1,9,4,0xa1,1,0x15,0,0x25,7,0x75,4,0x95,2,9,0x39,9,0x39,0x81,0x42,
                                 0x75,8,0x26,255,0,9,0x36,9,0x36,0x81,2,0xc0};
    memset(&hid,0,sizeof hid);
    hid.base.axes[10]=(HidField){1,0,0,4,0,7};
    hid.base.axes[6]=(HidField){1,0,8,8,0,255};
    hid_attach(&hid,1,1,pair,sizeof pair);
    CHECK(hid.base.axes[10].offset==0 && hid.base.axes[6].offset==8);
    /* Campo que começa logo depois do eixo, ou fora do passo dele. */
    static const uint8_t bits[]={5,1,9,4,0xa1,1,0x75,8,0x95,1,0x81,3,
                                 0x75,1,0x95,2,9,0x30,9,0x30,0x81,2,
                                 0x75,8,0x95,3,9,0x31,9,0x31,9,0x31,0x81,2,0xc0};
    memset(&hid,0,sizeof hid);
    hid.base.axes[0]=(HidField){1,0,7,1,0,1};
    hid.base.axes[1]=(HidField){1,0,14,8,0,255};
    hid_attach(&hid,1,1,bits,sizeof bits);
    CHECK(hid.base.axes[0].offset==7 && hid.base.axes[1].offset==14);
    /* Descritor cortado ou de outro tamanho não mexe em nada. */
    for (int n=0; n<(int)sizeof d; ++n) {
        HidField x={1,1,0,8,0,255};
        memset(&hid,0,sizeof hid);
        hid.base.axes[0]=x;
        uint8_t *cut=malloc((size_t)n+1);
        CHECK(cut);
        memcpy(cut,d,(size_t)n);
        hid_attach(&hid,1,1,cut,n);
        CHECK(hid.base.axes[0].offset==(n<31?0:16));
        free(cut);
    }
}
/* Quem é a segunda alavanca e quem são os gatilhos, pela resolução. */
static const uint32_t common_order[14]={SQUARE,CROSS,CIRCLE,TRIANGLE,L1,R1,L2,R2,
                                        CREATE,OPTIONS,L3,R3,PS,TOUCH};
static void six_axes(int stick, int trigger, int buttons)
{
    static const uint8_t sony[6]={0,1,2,5,3,4};
    memset(&hid,0,sizeof hid);
    for (int i=0; i<6; ++i) {
        int bits=i==2 || i==5 ? trigger : stick;
        hid.base.axes[i]=(HidField){1,0,(uint16_t)(i*16),(uint16_t)bits,0,(1<<bits)-1};
        hid.base.role[i]=sony[i];
    }
    hid.base.buttons=buttons;
    for (int i=0; i<buttons && i<14; ++i) hid.base.button[i]=(HidField){1,0,(uint16_t)(100+i),1,0,1};
    for (int i=0; i<14; ++i) hid.base.binds[i]=common_order[i];
}
static int xbox_axes(void)
{
    const uint8_t *r=hid.base.role;
    if (r[0]==0 && r[1]==1 && r[2]==3 && r[3]==4 && r[4]==2 && r[5]==5) return 1;
    CHECK(r[0]==0 && r[1]==1);
    return 0;
}
static int common_binds(void) { return !memcmp(hid.base.binds,common_order,sizeof common_order); }
static void axis_order(void)
{
    static const uint8_t none[]={5,1,9,5,0xa1,1,0xc0};
    six_axes(16,10,10);
    hid_attach(&hid,1,1,none,sizeof none);
    CHECK(xbox_axes() && hid.base.binds[0]==CROSS && hid.base.binds[2]==SQUARE);
    CHECK(hid.base.binds[6]==CREATE && hid.base.binds[9]==R3 && !hid.base.binds[10] && !hid.base.binds[13]);
    /* PS4 e PS5: tudo com 8 bits. Sem diferença não há o que concluir. */
    six_axes(8,8,14);
    hid_attach(&hid,1,1,none,sizeof none);
    CHECK(!xbox_axes() && hid.base.role[2]==2 && hid.base.role[4]==3 && common_binds());
    six_axes(16,16,10);
    hid_attach(&hid,1,1,none,sizeof none);
    CHECK(!xbox_axes() && common_binds());
    /* Com mais botões, L2 e R2 também são teclas e a ordem comum continua. */
    six_axes(16,8,12);
    hid_attach(&hid,1,1,none,sizeof none);
    CHECK(xbox_axes() && common_binds());
    /* O mapa do usuário vem antes. */
    six_axes(16,10,10);
    hid.base.binds[3]=L3;
    hid_attach(&hid,1,1,none,sizeof none);
    CHECK(xbox_axes() && hid.base.binds[3]==L3 && hid.base.binds[0]==SQUARE);
    for (int i=0; i<6; ++i) {
        six_axes(16,10,10);
        hid.base.invert[i]=1;
        hid_attach(&hid,1,1,none,sizeof none);
        CHECK(!xbox_axes() && common_binds());
        six_axes(16,10,10);
        hid.base.role[i]=255;
        hid_attach(&hid,1,1,none,sizeof none);
        CHECK(hid.base.role[i]==255 && common_binds());
    }
    /* Volantes e manches: eixos de resoluções soltas. */
    for (int i=0; i<6; ++i) {
        six_axes(16,10,10);
        hid.base.axes[i].size=12;
        hid.base.axes[i].max=4095;
        hid_attach(&hid,1,1,none,sizeof none);
        CHECK(!xbox_axes() && common_binds());
        six_axes(16,10,10);
        hid.base.axes[i].present=0;
        hid_attach(&hid,1,1,none,sizeof none);
        CHECK(!xbox_axes() && common_binds());
    }
    /* Híbrido com Brake/Accelerator (axes[8..9]) + X/Y/Rx/Ry 16-bit e Z/Rz 10-bit:
     * a segunda alavanca deve ir para Rx/Ry mantendo gatilhos em Brake/Accelerator. */
    six_axes(16,10,10);
    hid.base.axes[8]=(HidField){1,0,120,10,0,1023};
    hid.base.axes[9]=(HidField){1,0,130,10,0,1023};
    hid.base.role[4]=8;
    hid.base.role[5]=9;
    hid_attach(&hid,1,1,none,sizeof none);
    CHECK(hid.base.role[0]==0 && hid.base.role[1]==1 &&
          hid.base.role[2]==3 && hid.base.role[3]==4 &&
          hid.base.role[4]==8 && hid.base.role[5]==9);
}
static void models(void)
{
    CHECK(report_format(0x054c,0x0ce6)==SOURCE_DS5);
    CHECK(device_home(0x054c,0x0ce6,NULL));
    CHECK(!device_home(0x79,6,"USB/2.4G HID Pad"));
    CHECK(device_home(0x1234,0xabcd,"DualShock 4 compatible"));
    CHECK(!known_arcade(0x79,6));
    CHECK(known_arcade(0x2c22,0x2003));
    CHECK(known_arcade(0x0f0d,0x008a));
    CHECK(known_arcade(0x1bad,0xf502));
    CHECK(known_arcade(0x1532,0x0401) && known_arcade(0x1532,0x1008));
    CHECK(known_arcade(0x0079,0x181b) && known_arcade(0x0738,0x8838));
    CHECK(known_arcade(0x0c12,0x0ef8) && known_arcade(0x0e6f,0x020a));
    CHECK(known_arcade(0x24c6,0x5503));
    CHECK(!known_arcade(0x1532,0x1007) && !known_arcade(0x0f0d,0x00c1));
    CHECK(!known_arcade(0x146b,0x0603) && !known_arcade(0x0f0d,0x009c));
    CHECK(!known_arcade(0x054c,0x09cc));
    /* Razer Raiju Mobile (1532:0705/0707) usa mapa genérico Android/HID da 3.0.1, não DS4. */
    CHECK(!known_ds4(0x1532,0x0705) && !known_ds4(0x1532,0x0707));
    CHECK(known_ds4(0x1532,0x100b) && known_ds4(0x146b,0x0d02));
    /* Novos arcades: Mayflash F500 Elite/F300/F101, Qanba Drone 2, Hori Mini, Victrix Pro FS */
    CHECK(known_arcade(0x2f24,0x0087) && known_arcade(0x0079,0x1830));
    CHECK(known_arcade(0x2f24,0x0039) && known_arcade(0x2f24,0x0037));
    CHECK(!known_arcade(0x0079,0x181c)); /* compartilhado com gamepads analógicos Android */
    CHECK(known_arcade(0x2c22,0x2010) && known_arcade(0x2c22,0x2012));
    CHECK(known_arcade(0x0f0d,0x0040) && known_arcade(0x0f0d,0x0087) &&
          known_arcade(0x0f0d,0x0088) && known_arcade(0x0f0d,0x00ed) &&
          known_arcade(0x0f0d,0x0137));
    CHECK(known_arcade(0x0e6f,0x0203) && known_arcade(0x0e6f,0x0205) &&
          known_arcade(0x0e6f,0x0207) && known_arcade(0x0e6f,0x0209) &&
          known_arcade(0x0e6f,0x020a) && known_arcade(0x0e6f,0x020c));
    /* PS5 USB de terceiros (Victrix Pro FS PS5, Qanba Drone 2 PS5, HORI Alpha PS5) */
    CHECK(known_ds5_usb(0x0e6f,0x0209) && !known_ds4(0x0e6f,0x0209) &&
          report_format(0x0e6f,0x0209)==SOURCE_DS5);
    CHECK(known_ds5_usb(0x2c22,0x2010) && !known_ds4(0x2c22,0x2010) &&
          report_format(0x2c22,0x2010)==SOURCE_DS5);
    CHECK(known_ds5_usb(0x0f0d,0x0184) && !known_ds4(0x0f0d,0x0184) &&
          report_format(0x0f0d,0x0184)==SOURCE_DS5);
    CHECK(known_ds4(0x2c22,0x2012) && !known_ds5_usb(0x2c22,0x2012) &&
          report_format(0x2c22,0x2012)==SOURCE_DS4);
    /* Hori Fighting Stick Mini 4 PS3 (0088) usa HID PS3, não relatório DS4 64B. */
    CHECK(known_ds4(0x0f0d,0x0087) && !known_ds4(0x0f0d,0x0088));
    /* Mayflash F500/F300 CONSOLE (0079:181c) mantém ordem Android mesmo declarando Joystick. */
    {
        static const uint8_t joy15[]={
            5,1,9,4,0xa1,1,
            5,9,0x19,1,0x29,15,0x15,0,0x25,1,0x75,1,0x95,15,0x81,2,
            0x75,1,0x95,1,0x81,3,
            5,1,9,0x39,0x15,0,0x25,7,0x75,4,0x95,1,0x81,0x42,0x75,4,0x95,1,0x81,3,
            9,0x30,9,0x31,0x15,0,0x26,255,0,0x75,8,0x95,2,0x81,2,0xc0
        };
        static const uint32_t phone[15]={CROSS,CIRCLE,0,SQUARE,TRIANGLE,0,L1,R1,L2,R2,
                                         CREATE,OPTIONS,PS,L3,R3};
        memset(&hid,0,sizeof hid);
        hid.base.buttons=15;
        for (int i=0; i<15; ++i) {
            hid.base.button[i]=(HidField){1,0,(uint16_t)i,1,0,1};
            hid.base.binds[i]=phone[i];
        }
        hid_attach(&hid,0x0079,0x181c,joy15,sizeof joy15);
        CHECK(hid.base.binds[0]==CROSS && hid.base.binds[1]==CIRCLE &&
              hid.base.binds[3]==SQUARE && hid.base.binds[4]==TRIANGLE &&
              hid.base.binds[6]==L1 && hid.base.binds[12]==PS);
    }
    /* Scuf Envision / Envision Pro / V2 (2e95:434b/434d/434e/5046, 1b1c:3a04/3a05/3a08/3a09):
     * ordem Xbox-12 (b0=Cross..b3=Triangle, b6=Create, b7=Options, b8=L3, b9=R3, b10=PS, b11=Touch) */
    {
        static const uint8_t env_desc[]={5,1,9,5,0xa1,1,0xc0};
        static const uint16_t scufs[][2]={
            {0x2e95,0x434b},{0x2e95,0x434d},{0x2e95,0x434e},{0x2e95,0x5046},
            {0x1b1c,0x3a04},{0x1b1c,0x3a05},{0x1b1c,0x3a08},{0x1b1c,0x3a09}
        };
        for (unsigned i=0; i<sizeof scufs/sizeof *scufs; ++i) {
            memset(&hid,0,sizeof hid);
            hid.base.buttons=12;
            for (int b=0; b<12; ++b) hid.base.button[b]=(HidField){1,0,(uint16_t)b,1,0,1};
            for (int b=0; b<14; ++b) hid.base.binds[b]=common_order[b];
            hid_attach(&hid,scufs[i][0],scufs[i][1],env_desc,sizeof env_desc);
            CHECK(hid.base.binds[0]==CROSS && hid.base.binds[1]==CIRCLE &&
                  hid.base.binds[2]==SQUARE && hid.base.binds[3]==TRIANGLE &&
                  hid.base.binds[4]==L1 && hid.base.binds[5]==R1 &&
                  hid.base.binds[6]==CREATE && hid.base.binds[7]==OPTIONS &&
                  hid.base.binds[8]==L3 && hid.base.binds[9]==R3 &&
                  hid.base.binds[10]==PS && hid.base.binds[11]==TOUCH);
        }
        /* Mapa personalizado do usuário não pode ser sobrescrito. */
        memset(&hid,0,sizeof hid);
        hid.base.buttons=12;
        for (int b=0; b<14; ++b) hid.base.binds[b]=common_order[b];
        hid.base.binds[0]=L3;
        hid_attach(&hid,0x2e95,0x434b,env_desc,sizeof env_desc);
        CHECK(hid.base.binds[0]==L3 && hid.base.binds[1]==CROSS);
    }
    /* Toda a linha GameSir (0x3537 + legados 0x05ac/0x8555/0x20bc):
     * - 3537 Android (Joystick ou >16 botões com macros) mantém ordem Android
     * - 3537 Xbox HID de 11 botões (G7 Pro/T4 Kaleid/Cyclone 2) corrige para Xbox-11
     * - 3537 com assinatura console (0xff002721) ou hat colado em b0 usa ordem console
     * - Legados 05ac:033d/044d/061a/061c, 8555:061b e 20bc:5500 usam ordem Android */
    {
        static const uint32_t phone[15]={CROSS,CIRCLE,0,SQUARE,TRIANGLE,0,L1,R1,L2,R2,
                                         CREATE,OPTIONS,PS,L3,R3};
        static const uint8_t joy18[]={5,1,9,4,0xa1,1,0xc0};
        /* GameSir Tarantula 8K / G7 Pro 8K / Nova Lite com 18 botões + uso Joystick */
        static const uint16_t gs_and[][2]={
            {0x3537,0x1022},{0x3537,0x103c},{0x3537,0x1041},{0x3537,0x10b8},
            {0x3537,0x1094},{0x3537,0x1116}
        };
        for (unsigned i=0; i<sizeof gs_and/sizeof *gs_and; ++i) {
            memset(&hid,0,sizeof hid);
            hid.base.buttons=18;
            for (int b=0; b<18; ++b) hid.base.button[b]=(HidField){1,0,(uint16_t)b,1,0,1};
            for (int b=0; b<15; ++b) hid.base.binds[b]=phone[b];
            hid_attach(&hid,gs_and[i][0],gs_and[i][1],joy18,sizeof joy18);
            CHECK(hid.base.binds[0]==CROSS && hid.base.binds[1]==CIRCLE &&
                  hid.base.binds[2]==0 && hid.base.binds[3]==SQUARE &&
                  hid.base.binds[4]==TRIANGLE && hid.base.binds[6]==L1 &&
                  hid.base.binds[10]==CREATE && hid.base.binds[11]==OPTIONS &&
                  hid.base.binds[12]==PS && hid.base.binds[13]==L3 && hid.base.binds[14]==R3);
        }
        /* GameSir 3537 modo HID de 11 botões (G7 Pro 100a / T4 Kaleid 1004 / Cyclone 2 100b) */
        static const uint8_t pad_desc[]={5,1,9,5,0xa1,1,0xc0};
        memset(&hid,0,sizeof hid);
        hid.base.buttons=11;
        for (int b=0; b<11; ++b) hid.base.button[b]=(HidField){1,0,(uint16_t)b,1,0,1};
        for (int b=0; b<15; ++b) hid.base.binds[b]=phone[b];
        hid_attach(&hid,0x3537,0x100a,pad_desc,sizeof pad_desc);
        CHECK(hid.base.binds[0]==CROSS && hid.base.binds[1]==CIRCLE &&
              hid.base.binds[2]==SQUARE && hid.base.binds[3]==TRIANGLE &&
              hid.base.binds[4]==L1 && hid.base.binds[5]==R1 &&
              hid.base.binds[6]==CREATE && hid.base.binds[7]==OPTIONS &&
              hid.base.binds[8]==PS && hid.base.binds[9]==L3 && hid.base.binds[10]==R3);
        /* GameSir 3537 em modo PS4/console (assinatura 0xff002721) converte para console */
        static const uint8_t ps4_sig[]={5,1,9,5,0xa1,1,6,0,255,0x0a,0x21,0x27,0xc0};
        memset(&hid,0,sizeof hid);
        hid.base.buttons=15;
        for (int b=0; b<15; ++b) hid.base.binds[b]=phone[b];
        hid_attach(&hid,0x3537,0x1050,ps4_sig,sizeof ps4_sig);
        CHECK(hid.base.binds[0]==SQUARE && hid.base.binds[1]==CROSS &&
              hid.base.binds[2]==CIRCLE && hid.base.binds[3]==TRIANGLE);
        /* GameSir legados: G3 (05ac:033d), G4 (05ac:044d), T3 (05ac:061a), T4 (05ac:061c),
         * G4 Pro (8555:061b), G3w Android (20bc:5500); G3w console (05ac:055b) fica console. */
        static const uint16_t gs_leg[][2]={
            {0x05ac,0x033d},{0x05ac,0x044d},{0x05ac,0x061a},{0x05ac,0x061c},
            {0x8555,0x061b},{0x20bc,0x5500}
        };
        for (unsigned i=0; i<sizeof gs_leg/sizeof *gs_leg; ++i) {
            memset(&hid,0,sizeof hid);
            hid.base.buttons=16;
            for (int b=0; b<16; ++b) hid.base.button[b]=(HidField){1,0,(uint16_t)b,1,0,1};
            for (int b=0; b<14; ++b) hid.base.binds[b]=common_order[b];
            hid_attach(&hid,gs_leg[i][0],gs_leg[i][1],joy18,sizeof joy18);
            CHECK(hid.base.binds[0]==CROSS && hid.base.binds[3]==SQUARE &&
                  hid.base.binds[6]==L1 && hid.base.binds[10]==CREATE && hid.base.binds[12]==PS);
            if (gs_leg[i][0]==0x05ac && gs_leg[i][1]==0x061a) CHECK(hid.base.binds[15]==PS);
        }
        memset(&hid,0,sizeof hid);
        hid.base.buttons=13;
        for (int b=0; b<14; ++b) hid.base.binds[b]=common_order[b];
        hid_attach(&hid,0x05ac,0x055b,pad_desc,sizeof pad_desc);
        CHECK(hid.base.binds[0]==SQUARE && hid.base.binds[1]==CROSS);
    }
    Pad p;
    uint8_t hori[9]={1,2,0,3,128,128,128,128,0};
    CHECK(arcade_short(&p,0x2c22,0x2000,hori,9) && p.buttons==(CROSS|RIGHT|DOWN));
    CHECK(arcade_short(&p,0x2c22,0x2000,hori+1,8) && p.buttons==(CROSS|RIGHT|DOWN));
    CHECK(!arcade_short(&p,0x2c22,0x2000,hori,7));
    CHECK(!arcade_short(&p,0x79,6,hori,8));
    hori[3]=14;CHECK(!arcade_short(&p,0x2c22,0x2000,hori,9));
    uint8_t dual[64]={1,102,109,117,251,10,140,0,0x28,0x30,3};
    dual[33]=128;dual[37]=128;dual[53]=0x15;
    CHECK(sony_usb(&p,SOURCE_DS5,dual,64));
    CHECK(p.buttons==(CROSS|R2|PS|TOUCH|OPTIONS|CREATE));
    CHECK(p.has_touch && !p.touch[0].down && p.has_battery && p.charging);
    CHECK(p.l2==10 && p.r2==140);
    /* Gatilhos digitais de fliperama PS5 (bit L2/R2 em d[9] com eixo d[5]/d[6]==0) */
    uint8_t stick_ps5[64]={1,128,128,128,128,0,0,0,0x08,0x0c,0};
    CHECK(sony_usb(&p,SOURCE_DS5,stick_ps5,64));
    CHECK(p.buttons==(L2|R2) && p.l2==255 && p.r2==255);
    CHECK(!sony_usb(&p,SOURCE_DS5,dual,10));
}

/* ---- Vários jogadores no mesmo descritor ---- */
typedef struct { uint8_t d[1500]; int n; } Text;
static void add(Text *t,int n,const uint8_t *d)
{
    CHECK(t->n+n<=(int)sizeof t->d);
    memcpy(t->d+t->n,d,(size_t)n);
    t->n+=n;
}
#define TEXT(t,...) do { const uint8_t b_[]={__VA_ARGS__}; add(t,(int)sizeof b_,b_); } while(0)
enum { WITH_XY=1, WITH_HAT=2, WITH_PAD=4, WITH_KEYS=8, WITH_LIST=16 };
static void fields(Text *t,int what)
{
    if (what&WITH_XY) TEXT(t,5,1,9,0x30,9,0x31,0x15,0,0x26,255,0,0x75,8,0x95,2,0x81,2);
    if (what&WITH_HAT) TEXT(t,5,1,9,0x39,0x15,0,0x25,7,0x75,4,0x95,1,0x81,0x42,0x81,3);
    if (what&WITH_PAD) TEXT(t,5,1,0x19,0x90,0x29,0x93,0x15,0,0x25,1,0x75,1,0x95,4,0x81,2,0x81,3);
    if (what&WITH_KEYS) TEXT(t,5,9,0x19,1,0x29,16,0x15,0,0x25,1,0x75,1,0x95,16,0x81,2);
    if (what&WITH_LIST) TEXT(t,5,9,9,1,9,2,9,3,0x15,0,0x25,1,0x75,1,0x95,3,0x81,2,0x95,5,0x81,3);
}
static void stick(Text *t,int use,int id,int what)
{
    TEXT(t,5,1,9,(uint8_t)use,0xa1,1);
    if (id) TEXT(t,0x85,(uint8_t)id);
    fields(t,what);
    TEXT(t,0xc0);
}
static uint8_t seat[PLAYERS][32];
static int owns(int k,int id) { return seat[k][id>>3]>>(id&7)&1; }
static int amount(int k)
{
    int n=0;
    for (int id=0; id<256; ++id) n+=owns(k,id);
    return n;
}
static void seats(void)
{
    Text t={0};
    stick(&t,4,0,WITH_XY|WITH_KEYS);
    CHECK(hid_seats(t.d,t.n,seat)==1 && owns(0,0) && amount(0)==1);
    /* Dois sem número: um único relatório, não há como separar. */
    stick(&t,4,0,WITH_XY|WITH_KEYS);
    CHECK(hid_seats(t.d,t.n,seat)==1);

    t=(Text){0};
    stick(&t,4,1,WITH_XY|WITH_KEYS);
    stick(&t,5,200,WITH_HAT|WITH_LIST);
    CHECK(hid_seats(t.d,t.n,seat)==2 && owns(0,1) && owns(1,200) && amount(0)==1 && amount(1)==1);
    /* Teclado, mouse, mídia e um joystick sem botões não são jogadores. */
    TEXT(&t,5,1,9,6,0xa1,1,0x85,3,5,7,0x19,0xe0,0x29,0xe7,0x15,0,0x25,1,0x75,1,0x95,8,0x81,2,0xc0);
    TEXT(&t,5,1,9,2,0xa1,1,0x85,4,5,9,0x19,1,0x29,3,0x95,3,0x81,2,5,1,9,0x30,9,0x31,0x75,8,0x95,2,0x81,6,0xc0);
    TEXT(&t,5,12,9,1,0xa1,1,0x85,5,0x0a,0x23,2,0x75,1,0x95,1,0x81,2,0xc0);
    stick(&t,4,6,WITH_XY);
    stick(&t,4,7,WITH_KEYS);
    CHECK(hid_seats(t.d,t.n,seat)==2);
    stick(&t,5,8,WITH_PAD|WITH_KEYS);
    CHECK(hid_seats(t.d,t.n,seat)==3 && owns(2,8));
    /* O mesmo número não pode ser de dois. */
    stick(&t,5,8,WITH_XY|WITH_KEYS);
    CHECK(hid_seats(t.d,t.n,seat)==3);
    for (int id=20; id<26; ++id) stick(&t,4,id,WITH_XY|WITH_KEYS);
    CHECK(hid_seats(t.d,t.n,seat)==PLAYERS && owns(3,20) && !owns(3,21));

    /* Uma coleção com dois relatórios completos: um jogador em cada. */
    t=(Text){0};
    TEXT(&t,5,1,9,4,0xa1,1,0x85,1);fields(&t,WITH_XY|WITH_KEYS);
    TEXT(&t,0x85,2);fields(&t,WITH_XY|WITH_KEYS);TEXT(&t,0xc0);
    CHECK(hid_seats(t.d,t.n,seat)==2 && owns(0,1) && owns(1,2) && !owns(0,2));
    /* Direção em um relatório e botões em outro: o mesmo jogador. */
    t=(Text){0};
    TEXT(&t,5,1,9,4,0xa1,1,0x85,1);fields(&t,WITH_XY);
    TEXT(&t,0x85,2);fields(&t,WITH_KEYS);TEXT(&t,0xc0);
    CHECK(hid_seats(t.d,t.n,seat)==1 && owns(0,1) && owns(0,2));

    /* Estado global guardado e restaurado, item longo e lixo no fim. */
    t=(Text){0};
    TEXT(&t,5,1,9,4,0xa1,1,0x85,9,0xa4,0x85,10,5,9,0xb4);
    fields(&t,WITH_XY|WITH_KEYS);TEXT(&t,0xfe,2,0x10,1,2,0xc0);
    CHECK(hid_seats(t.d,t.n,seat)==1 && owns(0,9) && amount(0)==1);
    for (int n=0; n<t.n; ++n) CHECK(!hid_seats(t.d,n,seat));
    TEXT(&t,0xc0);
    CHECK(!hid_seats(t.d,t.n,seat));
    CHECK(!hid_seats(NULL,4,seat) && !hid_seats(t.d,0,seat));
}

/* Percorre o descritor de outro jeito, só para conferir os resultados. */
static void measure(const uint8_t *d,int n,uint32_t bits[256],uint32_t useful[256])
{
    uint32_t size=0,count=0,id=0,stack[8][3];
    int depth=0;
    memset(bits,0,1024);memset(useful,0,1024);
    for (int at=0; at<n;) {
        int tag=d[at]&0xfc,width=(d[at]&3)==3?4:d[at]&3;
        if (d[at]==254) { at+=d[at+1]+3; continue; }
        uint32_t v=0;
        for (int i=width; i; --i) v=v<<8 | d[at+i];
        at+=1+width;
        if (tag==0x74) size=v;
        if (tag==0x94) count=v;
        if (tag==0x84) id=v;
        if (tag==0xa4) { stack[depth][0]=size;stack[depth][1]=count;stack[depth++][2]=id; }
        if (tag==0xb4) { size=stack[--depth][0];count=stack[depth][1];id=stack[depth][2]; }
        if (tag==0x80) {
            bits[id&255]+=size*count;
            if (!(v&1)) useful[id&255]+=size*count;
        }
    }
}

/* Placas sorteadas com resposta conhecida: até seis lados e outras coleções. */
static void random_seats(int iterations)
{
    uint32_t seed=0x7713a55u;
    static uint32_t before[256],useful[256],after[256],left[256];
    for (int round=0; round<iterations; ++round) {
        Text t={0};
        int want=0,id=1+(int)(next32(&seed)%9);
        uint8_t expect[PLAYERS]={0};
        for (int k=(int)(next32(&seed)%7); k>=0; --k) {
            int use=next32(&seed)%5?4+(int)(next32(&seed)&1):(int[]){1,2,6,8,0x80}[next32(&seed)%5];
            int what=(int)(next32(&seed)%32);
            int good=(use==4 || use==5) && (what&(WITH_XY|WITH_HAT|WITH_PAD)) && (what&(WITH_KEYS|WITH_LIST));
            stick(&t,use,id,what);
            if (good && want<PLAYERS) expect[want++]=(uint8_t)id;
            id+=1+(int)(next32(&seed)%30);
        }
        /* Cópia do tamanho exato: o ASan acusa qualquer leitura a mais. */
        uint8_t *d=malloc((size_t)t.n),*copy=malloc((size_t)t.n);
        CHECK(d && copy);
        memcpy(d,t.d,(size_t)t.n);
        CHECK(hid_seats(d,t.n,seat)==want);
        uint8_t own[PLAYERS][32];
        memcpy(own,seat,sizeof own);
        measure(d,t.n,before,useful);
        for (int k=0; k<want; ++k) {
            CHECK(owns(k,expect[k]) && amount(k)==1);
            CHECK(hid_only(copy,d,t.n,own[k],0));
            measure(copy,t.n,after,left);
            for (int i=0; i<256; ++i) {
                CHECK(after[i]==before[i]);
                CHECK(left[i]==(i==expect[k]?useful[i]:0));
            }
            CHECK(hid_only(copy,d,t.n,own[k],1));
            measure(copy,t.n,after,left);
            CHECK(!left[expect[k]] && after[expect[k]]==before[expect[k]]);
            CHECK(hid_seats(copy,t.n,seat)==(want<PLAYERS?want-1:hid_seats(copy,t.n,seat)));
            memcpy(seat,own,sizeof own);
        }
        /* O mesmo texto estragado não pode ler fora nem inventar jogadores. */
        for (int bad=0; bad<4; ++bad) {
            for (int i=1+(int)(next32(&seed)%6); i; --i) d[next32(&seed)%(uint32_t)t.n]=(uint8_t)next32(&seed);
            int n=1+(int)(next32(&seed)%(uint32_t)t.n),count=hid_seats(d+t.n-n,n,seat);
            CHECK(count>=0 && count<=PLAYERS);
            for (int a=0; a<count; ++a) for (int b=a+1; b<count; ++b)
                for (int i=0; i<32; ++i) CHECK(!(seat[a][i]&seat[b][i]));
            if (hid_only(copy,d+t.n-n,n,seat[0],bad&1))
                for (int i=0; i<n; ++i) CHECK((copy[i]|1)==(d[t.n-n+i]|1));
        }
        free(d);free(copy);
    }
}

static void normalize(void)
{
    uint8_t out[256];
    /* Descritor comum (<=32 bits): fast path devolve 0. */
    static const uint8_t small[]={
        5,1,9,5,0xa1,1,9,0x30,9,0x31,0x15,0,0x26,255,0,0x75,8,0x95,2,0x81,2,0xc0
    };
    CHECK(hid_normalize(out,sizeof out,small,sizeof small)==0);
    /* Padding de 64, 48, 40 e 33 bits + Push/Pop. */
    static const uint8_t big[]={
        5,1,9,5,0xa1,1,
        0x75,64,0x95,1,0x81,3,
        0x75,48,0x95,2,0x81,2,
        0x75,40,0x95,1,0x81,3,
        0x75,33,0x95,1,0x81,3,
        0xa4,0x75,8,0x95,2,0x81,2,0xb4,
        0x81,3,
        0xc0
    };
    int nn=hid_normalize(out,sizeof out,big,sizeof big);
    CHECK(nn>0 && nn<(int)sizeof out);
    /* Descritor normalizado nao pode mais ter campo Input > 32 bits. */
    CHECK(hid_normalize(out,sizeof out,out,nn)==0);
    /* > 64 bits ou buffer curto demais deve falhar com 0. */
    static const uint8_t huge[]={5,1,9,5,0xa1,1,0x75,72,0x95,1,0x81,3,0xc0};
    CHECK(hid_normalize(out,sizeof out,huge,sizeof huge)==0);
    CHECK(hid_normalize(out,sizeof big,big,sizeof big)==0);
    CHECK(hid_normalize(NULL,sizeof out,big,sizeof big)==0);
}

static void randomized(int iterations)
{
    uint32_t seed=0x48ab231u;
    uint8_t payload[514], norm[512];
    for (int i=0;i<iterations;++i){
        int n=next32(&seed)%160;
        uint8_t *desc=malloc(n+1);
        CHECK(desc);
        for (int j=0;j<n;++j)desc[j]=next32(&seed);
        memset(&hid,0,sizeof hid);
        hid.base.bytes[0]=8;
        hid_attach(&hid,1,1,desc,n);
        int nn=hid_normalize(norm,sizeof norm,desc,n);
        CHECK(nn>=0 && nn<=(int)sizeof norm);
        if (nn>0) CHECK(hid_normalize(norm,sizeof norm,norm,nn)==0);
        int bytes=next32(&seed)%80;
        for (int j=0;j<bytes;++j)payload[j]=next32(&seed);
        uint8_t *data=malloc(bytes?bytes:1);
        CHECK(data);
        if (bytes)memcpy(data,payload,bytes);
        hid_read(&hid,data,bytes,&r,&m,next32(&seed));
        CHECK(m.count<=1);
        sensor_sony(&m,SOURCE_DS4,i&1,data,bytes);
        sensor_sony(&m,SOURCE_DS5,i&1,data,bytes);
        sensor_ds3(&m,data,bytes);
        sensor_switch(&m,i&1,data,bytes);
        sensor_steam(&m,data,bytes);
        Factory f={0};
        sony_factory(&f,(i&2)?SOURCE_DS5:SOURCE_DS4,i&1,data,bytes);
        switch_factory(&f,i&1,data,bytes);
        SwitchSticks ss={0};
        switch_sticks(&ss,data,bytes);
        Pad p={.lx=128,.ly=128,.rx=128,.ry=128};
        switch_apply_sticks(&p,&ss,data,bytes);
        sony_usb(&p,(i&2)?SOURCE_DS5:SOURCE_DS4,data,bytes);
        hori_usb(&p,data,bytes);
        free(desc);free(data);
    }
}

int main(int argc,char **argv)
{
    buttons();arrays();sensors();non_aligned();split_gyro();models();repeated();axis_order();seats();normalize();
    random_seats((argc>1?atoi(argv[1]):100000)/10);
    randomized(argc>1?atoi(argv[1]):100000);
    printf("OK %lu verificações de descritores e pacotes HID\n",checks);
}

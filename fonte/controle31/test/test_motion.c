/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _DEFAULT_SOURCE
#include "check.h"

static Packet packet;
static Motion m;
static Config c;
static int32_t result[3];
static long now;

static void reboot(void)
{
    motion_reset(&m);
    defaults(&c);
    now=14500000;
    memset(result,0,sizeof result);
    packet=(Packet){.count=1,.source=SOURCE_HID,.data={{{0,0,0},{0,1,0},1}}};
}

static int feed(int microseconds)
{
    now+=microseconds;
    return motion_process(&m,&c,&packet,now,result);
}

static void verify_pose(void)
{
    double s=0;
    for (int i=0; i<4; ++i) s+=m.pose.q[i]*m.pose.q[i];
    NEAR(s,1,2e-6);
    for (int i=0; i<3; ++i) {
        CHECK(isfinite(m.pose.g[i]) && isfinite(m.pose.rad[i]));
        CHECK(fabs(m.pose.rad[i])<=40.00001);
    }
}

static void absolute_rotation(void)
{
    for (int axis=0; axis<3; ++axis) {
        for (int sign=-1; sign<=1; sign+=2) {
            reboot();
            Reading *v=&packet.data[0];
            v->gravity=0;
            v->dps[axis]=sign*90.f;
            feed(0);
            for (int j=0; j<250; ++j) {
                feed(4000);
                verify_pose();
            }
            NEAR(m.pose.q[axis],sign*sqrt(.5),1e-5);
            NEAR(m.pose.q[3],sqrt(.5),1e-5);
            NEAR(m.pose.rad[axis],sign*M_PI_2,1e-6);
            NEAR(m.pose.g[1],1,0);
            c.invert=(1u<<axis);c.gain=200;
            motion_center(&m);
            for (int j=0; j<250; ++j) feed(4000);
            NEAR(m.pose.q[axis],-sign,1e-5);NEAR(m.pose.q[3],0,1e-5);
            NEAR(m.pose.rad[axis],-sign*M_PI,1e-5);
            c.bias[axis]=500;c.dead=100;v->dps[axis]=1.49f;feed(4000);
            NEAR(m.pose.rad[axis],0,0);
            v->dps[axis]=1.51f;feed(4000);
            NEAR(m.pose.rad[axis],-1.01*2*M_PI/180,1e-6);
        }
    }
    for (int dt=1; dt<=40; ++dt) {
        reboot();
        packet.data[0].gravity=0;
        packet.data[0].dps[1]=2000;
        feed(1);
        for (int j=0; j<25; ++j)feed(dt*1000);
        double half=2000*M_PI/360*dt*.025;
        NEAR(m.pose.q[1],sin(half),3e-5);
        NEAR(m.pose.q[3],cos(half),3e-5);
        verify_pose();
    }
}

static void gravity(void)
{
    reboot();
    packet.data[0].g[1]=0;packet.data[0].g[2]=-1;
    feed(4000);
    NEAR(m.pose.q[0],sqrt(.5),1e-6);
    NEAR(m.pose.q[3],sqrt(.5),1e-6);
    motion_center(&m);
    for (int i=0;i<1000;++i)feed(5000);
    NEAR(m.pose.q[0],0,1e-6);
    NEAR(m.pose.q[3],1,1e-6);
    packet.data[0].g[2]=-.5;packet.data[0].g[1]=sqrt(.75);
    for (int i=0;i<3500;++i)feed(4000);
    NEAR(m.pose.q[0],-.5,1e-4);
    NEAR(m.pose.q[3],sqrt(.75),1e-4);
    for (int i=0;i<3;++i) NEAR(m.pose.rad[i],0,0);
    reboot();
    packet.data[0].g[1]=-1;feed(1000);
    NEAR(m.pose.q[0],1,0);NEAR(m.pose.q[3],0,0);
    reboot();
    packet.data[0].g[1]=0;feed(5000);
    verify_pose();
    packet.data[0].g[0]=1.5;feed(1000);
    NEAR(m.pose.q[3],1,0);
}

static void timing(void)
{
    for (int width=8; width<=32; width*=2) {
        reboot();
        packet.data[0].dps[1]=100;
        packet.clock_bits=width;
        packet.tick_us=1000;
        packet.stamp=width==32?0xfffffffeu:(1u<<width)-2;
        feed(50);
        packet.stamp=2;
        feed(900);
        NEAR(m.pose.q[1],sin(.4*M_PI/360),2e-7);
        feed(4000);
        NEAR(m.pose.q[1],sin(.8*M_PI/360),2e-7);
        CHECK(motion_fresh(&m,now+89999));
        CHECK(!motion_fresh(&m,now+90000));
        CHECK(!motion_fresh(&m,now-1));
        float was=m.pose.q[1];
        feed(750000);
        NEAR(m.pose.q[1],was,1e-7);
        feed(2000001);
        NEAR(m.pose.q[1],0,1e-7);
    }
    reboot();
    packet.count=3;
    for (int i=0; i<3; ++i) {
        packet.data[i].dps[0]=(i+1)*30;
        packet.data[i].gravity=0;
    }
    feed(1);feed(15000);
    NEAR(m.pose.q[0],sin(.9*M_PI/360),1e-6);
    NEAR(m.pose.rad[0],60*M_PI/180,1e-6);
    CHECK(m.samples==6);
}

static void calibration(void)
{
    reboot();
    calibration_begin(&m,now);
    Reading *r=&packet.data[0];
    r->dps[0]=-.28;r->dps[1]=.08;r->dps[2]=.72;
    int saved=0;
    for (int i=0;i<600;++i)saved+=feed(5000);
    CHECK(saved==1 && m.cal.state==CAL_DONE);
    CHECK(result[0]==-280 && result[1]==80 && result[2]==720);
    calibration_begin(&m,now);
    feed(350000);r->dps[1]=9;feed(5000);
    CHECK(m.cal.state==CAL_MOVED);
    CHECK(result[0]==-280 && result[1]==80);
    calibration_begin(&m,now);
    calibration_expire(&m,now+3500001);
    CHECK(m.cal.state==CAL_NO_DATA);
    r->dps[1]=0;
    calibration_begin(&m,now);
    feed(400000);feed(130000);
    CHECK(m.cal.state==CAL_NO_DATA);
    calibration_begin(&m,now);
    for (int i=0;i<200;++i)feed(4000);
    r->g[1]=2;
    feed(5000);
    CHECK(m.cal.state==CAL_MOVED);
    reboot();r=&packet.data[0];
    r->dps[0]=-.27;r->dps[1]=.16;r->dps[2]=-.143;
    for (int i=0;i<450;++i)feed(4000);
    CHECK(m.still.ready);
    CHECK(m.still.bias[0]==-270 && m.still.bias[1]==160 && m.still.bias[2]==-143);
    for (int i=0;i<3;++i)NEAR(m.pose.rad[i],0,0);
    r->dps[1]=.5;feed(4000);
    NEAR(m.pose.rad[1],.34*DEG_TO_RAD,1e-7);
    c.auto_zero=0;feed(4000);NEAR(m.pose.rad[1],.5*DEG_TO_RAD,1e-7);
    c.bias[1]=150;feed(4000);NEAR(m.pose.rad[1],.35*DEG_TO_RAD,1e-7);
    reboot();r=&packet.data[0];r->dps[0]=.72;
    for (int i=0;i<1200;++i)feed(4000);
    CHECK(!m.still.ready);
    r->dps[0]=.48;
    for (int i=0;i<1500;++i) {
        r->g[2]=.00004f*i;
        feed(4000);
    }
    CHECK(!m.still.ready);
    reboot();r=&packet.data[0];r->gravity=0;
    for (int i=0;i<450;++i)feed(4000);
    CHECK(!m.still.ready);

    /* Controle clone parado com desvio fixo forte (KNUP Switch: Y=-14.4°/s, |g|=1.85g):
     * deve calibrar normalmente e zerar a rotação, mas rejeitar movimento real. */
    reboot();
    r=&packet.data[0];
    r->dps[0]=.7f; r->dps[1]=-14.4f; r->dps[2]=-1.1f;
    r->g[0]=-.22f; r->g[1]=1.17f; r->g[2]=1.41f;
    calibration_begin(&m,now);
    saved=0;
    for (int i=0;i<600;++i) saved+=feed(5000);
    CHECK(saved==1 && m.cal.state==CAL_DONE);
    CHECK(result[0]==700 && result[1]==-14400 && result[2]==-1100);
    for (int i=0;i<3;++i) c.bias[i]=result[i];
    c.auto_zero=0;
    feed(5000);
    for (int i=0;i<3;++i) NEAR(m.pose.rad[i],0,1e-6);
    /* Movimento real no meio da calibração continua sendo rejeitado */
    calibration_begin(&m,now);
    for (int i=0;i<100;++i) feed(5000);
    r->dps[1]=-10.f; feed(5000);
    CHECK(m.cal.state==CAL_MOVED);
    r->dps[1]=-14.4f;
    calibration_begin(&m,now);
    for (int i=0;i<100;++i) feed(5000);
    r->g[1]=1.60f; feed(5000);
    CHECK(m.cal.state==CAL_MOVED);
}

static void invalid(void)
{
    reboot();packet.data[0].dps[1]=NAN;feed(4000);CHECK(!m.tracking);
    packet.data[0].dps[1]=0;packet.data[0].g[0]=INFINITY;feed(4000);CHECK(!m.tracking);
    packet.data[0].g[0]=33;feed(1000);CHECK(!m.tracking);
    packet.data[0].g[0]=0;packet.count=4;feed(1000);CHECK(!m.tracking);
    packet.count=1;c.mode=IMU_OFF;feed(1000);CHECK(!m.tracking);
    c.mode=IMU_AUTO;packet.source=255;feed(1000);CHECK(!m.tracking);
    packet.source=SOURCE_SWITCH;packet.count=0;feed(1000);CHECK(!m.tracking);
    CHECK(!motion_process(&m,&c,NULL,now,result));CHECK(!m.tracking);
}

static void sony(void)
{
    for (int usb=0; usb<2; ++usb) {
        for (int source=SOURCE_DS4; source<=SOURCE_DS5; ++source) {
            int ps4=source==SOURCE_DS4, shift=usb?0:ps4?2:1;
            uint8_t d[78]={0};
            d[0]=usb?1:ps4?0x11:0x31;
            const int offset=(ps4?13:16)+shift;
            CHECK(!sensor_sony(&packet,source,usb,d,sizeof d));
            word16(d+offset,16384);word16(d+offset+2,-1024);word16(d+offset+4,4096);
            word16(d+offset+8,8192);
            if (ps4)word16(d+10+shift,65534);
            else word32(d+28+shift,0x778899aau);
            for (int len=0; len<offset+12; ++len)
                CHECK(!sensor_sony(&packet,source,usb,d,len));
            CHECK(sensor_sony(&packet,source,usb,d,sizeof d));
            CHECK(packet.count==1 && packet.source==source);
            CHECK(packet.clock_bits==(ps4?16:32));
            CHECK(packet.stamp==(ps4?65534u:0x778899aau));
            NEAR(packet.data[0].dps[0],1000,0);
            NEAR(packet.data[0].dps[1],-62.5,0);
            NEAR(packet.data[0].dps[2],250,0);
            NEAR(packet.data[0].g[1],1,0);
            memset(d+offset,255,12);
            CHECK(!sensor_sony(&packet,source,usb,d,sizeof d));
            d[0]=0x21;CHECK(!sensor_sony(&packet,source,usb,d,sizeof d));
        }
    }
    uint8_t d[41]={2};
    Factory f={0};
    for (int i=0;i<3;++i){
        word16(d+1+2*i,i-1);word16(d+7+4*i,9000+i*100);
        word16(d+9+4*i,-9000-i*100);
        word16(d+23+4*i,8100+i);word16(d+25+4*i,-8200-i);
    }
    word16(d+19,540);word16(d+21,540);
    CHECK(sony_factory(&f,SOURCE_DS4,1,d,37));
    CHECK(!sony_factory(&f,SOURCE_DS4,1,d,36));
    CHECK(!sony_factory(&f,SOURCE_DS5,1,d,41));
    d[0]=5;
    CHECK(sony_factory(&f,SOURCE_DS5,1,d,41));
    CHECK(!sony_factory(&f,SOURCE_DS5,0,d,41));
    uint8_t sample[64]={1};
    for (int i=0;i<3;++i) {
        word16(sample+16+2*i,9000+i*100+i-1);
        word16(sample+22+2*i,8100+i);
    }
    CHECK(sensor_sony(&packet,SOURCE_DS5,1,sample,64));
    sony_adjust(&packet,&f);
    for (int i=0; i<3; ++i){
        NEAR(packet.data[0].dps[i],540,.001);
        NEAR(packet.data[0].g[i],1,1e-6);
    }
    word16(d+7,0);word16(d+9,0);
    CHECK(!sony_factory(&f,SOURCE_DS5,1,d,41));
    CHECK(!sony_factory(&f,SOURCE_DS5,1,NULL,41));
}

static void nintendo(void)
{
    uint8_t d[64]={0x30,12};
    CHECK(!sensor_switch(&packet,0,d,49));
    for (int k=0;k<3;k++) {
        uint8_t *p=d+13+k*12;
        word16(p+4,4096);
        word16(p+6,1000+k*100);
        word16(p+8,-1000-k*100);
        word16(p+10,500);
    }
    CHECK(sensor_switch(&packet,0,d,sizeof d));
    CHECK(packet.count==3 && packet.source==SOURCE_SWITCH);
    for (int k=0;k<3;k++) {
        NEAR(packet.data[k].g[1],1,0);
        NEAR(packet.data[k].dps[0],70+k*7,.0001);
        NEAR(packet.data[k].dps[1],35,.0001);
        NEAR(packet.data[k].dps[2],-70-k*7,.0001);
    }
    CHECK(sensor_switch(&packet,1,d,sizeof d));
    CHECK(packet.source==SOURCE_SWITCH_R);
    NEAR(packet.data[0].dps[0],-70,.0001);
    NEAR(packet.data[0].dps[1],-35,.0001);
    NEAR(packet.data[0].dps[2],-70,.0001);
    memset(d+25,0,12);
    CHECK(sensor_switch(&packet,0,d,49) && packet.count==2);
    for (int n=0;n<49;++n) CHECK(!sensor_switch(&packet,0,d,n));
    d[0]=0x21; CHECK(!sensor_switch(&packet,0,d,sizeof d));
    d[0]=0x3f; CHECK(!sensor_switch(&packet,0,d,sizeof d));

    /* Calibração SPI de fábrica (0x6020) e do usuário (0x8026) + multi-amostra */
    uint8_t cal[64]={0};
    Factory sf={0};
    cal[0]=0x21; cal[13]=0x90; cal[14]=0x10;
    cal[15]=0x20; cal[16]=0x60; cal[19]=24;
    CHECK(!switch_factory(&sf,0,cal,sizeof cal)); /* tudo zero rejeitado */
    memset(cal+20,0xff,24);
    CHECK(!switch_factory(&sf,0,cal,sizeof cal)); /* tudo 0xFF rejeitado */
    word16(cal+20,10); word16(cal+22,-20); word16(cal+24,30);
    word16(cal+26,16394); word16(cal+28,16364); word16(cal+30,16414);
    word16(cal+32,40); word16(cal+34,-50); word16(cal+36,60);
    word16(cal+38,13411); word16(cal+40,13321); word16(cal+42,13431);
    CHECK(switch_factory(&sf,0,cal,sizeof cal) && sf.source==SOURCE_SWITCH);
    uint8_t rep[49]={0x30,3};
    for (int k=0;k<3;++k) {
        uint8_t *p=rep+13+k*12;
        word16(p+0,10); word16(p+2,-20); word16(p+4,30+4096);
        word16(p+6,40); word16(p+8,-50); word16(p+10,60);
    }
    CHECK(sensor_switch(&packet,0,rep,sizeof rep) && packet.count==3);
    sony_adjust(&packet,&sf);
    for (int k=0;k<3;++k) {
        for (int i=0;i<3;++i) NEAR(packet.data[k].dps[i],0,1e-4);
        NEAR(packet.data[k].g[0],0,1e-4);
        NEAR(packet.data[k].g[1],1,1e-4);
        NEAR(packet.data[k].g[2],0,1e-4);
    }
    /* Calibração de usuário 0x8026 (magic 0xB2 0xA1) + Joy-Con direito */
    uint8_t ucal[64]={0};
    ucal[0]=0x21; ucal[13]=0x90; ucal[14]=0x10;
    ucal[15]=0x26; ucal[16]=0x80; ucal[19]=26;
    ucal[20]=0xb2; ucal[21]=0xa1;
    memcpy(ucal+22,cal+20,24);
    CHECK(switch_factory(&sf,1,ucal,sizeof ucal) && sf.source==SOURCE_SWITCH_R);
    CHECK(sensor_switch(&packet,1,rep,sizeof rep));
    sony_adjust(&packet,&sf);
    for (int k=0;k<3;++k)
        for (int i=0;i<3;++i) NEAR(packet.data[k].dps[i],0,1e-4);

    /* Calibração de usuário 0x8026 sobrescreve fábrica 0x6020, mas 0x6020 não sobrescreve 0x8026 */
    CHECK(sf.user==1);
    CHECK(!switch_factory(&sf,1,cal,sizeof cal));

    /* Tabelas SPI de fábrica distorcidas de clones (ex.: adiv=8500 -> ~1.9g ou offset exagerado) são rejeitadas */
    {
        uint8_t bad[64];
        Factory bf={0};
        memcpy(bad,cal,sizeof bad);
        word16(bad+26,8510); /* adiv = 8500 (< 12000) */
        CHECK(!switch_factory(&bf,0,bad,sizeof bad));
        memcpy(bad,cal,sizeof bad);
        word16(bad+20,-2500); word16(bad+26,13884); /* ao = -2500 (< -1500) */
        CHECK(!switch_factory(&bf,0,bad,sizeof bad));
        memcpy(bad,cal,sizeof bad);
        word16(bad+32,1500); word16(bad+38,14871); /* go = 1500 (> 1000) */
        CHECK(!switch_factory(&bf,0,bad,sizeof bad));
        memcpy(bad,cal,sizeof bad);
        word16(bad+38,8540); /* gdiv = 8500 (< 10000) */
        CHECK(!switch_factory(&bf,0,bad,sizeof bad));
    }

    /* Calibração SPI de analógicos Switch: fábrica (0x603d) + usuário (0x8010) + Joy-Con único */
    SwitchSticks ss={0};
    uint8_t sc[48]={0};
    sc[0]=0x21; sc[13]=0x90; sc[14]=0x10; sc[15]=0x3d; sc[16]=0x60; sc[19]=18;
    CHECK(!switch_sticks(&ss,sc,sizeof sc)); /* zeros rejeitados */
    memset(sc+20,0xff,18);
    CHECK(!switch_sticks(&ss,sc,sizeof sc)); /* 0xFF rejeitado */
    /* Joy-Con L: só esquerdo válido (centro 1850,2200, +-1100), direito 0xFF */
    uint8_t *lb=sc+20;
    lb[0]=1100&0xff; lb[1]=(uint8_t)((1100>>8)|((1100&0xf)<<4)); lb[2]=1100>>4;
    lb[3]=1850&0xff; lb[4]=(uint8_t)((1850>>8)|((2200&0xf)<<4)); lb[5]=2200>>4;
    lb[6]=1100&0xff; lb[7]=(uint8_t)((1100>>8)|((1100&0xf)<<4)); lb[8]=1100>>4;
    CHECK(switch_sticks(&ss,sc,sizeof sc) && ss.left.valid && !ss.left.user && !ss.right.valid);
    Pad sp={.lx=99,.ly=99,.rx=128,.ry=128};
    uint8_t srep[12]={0x30,1,0,0,0,0};
    srep[6]=1850&0xff; srep[7]=(uint8_t)((1850>>8)|((2200&0xf)<<4)); srep[8]=2200>>4;
    switch_apply_sticks(&sp,&ss,srep,sizeof srep);
    CHECK(sp.lx==128 && sp.ly==128 && sp.rx==128 && sp.ry==128);
    /* Calibração de usuário 0x8010 sobrescreve 0x603d e bloqueia retrocesso */
    uint8_t us[48]={0};
    us[0]=0x21; us[13]=0x90; us[14]=0x10; us[15]=0x10; us[16]=0x80; us[19]=22;
    us[20]=0xb2; us[21]=0xa1;
    uint8_t *ul=us+22;
    ul[0]=1000&0xff; ul[1]=(uint8_t)((1000>>8)|((1000&0xf)<<4)); ul[2]=1000>>4;
    ul[3]=2000&0xff; ul[4]=(uint8_t)((2000>>8)|((2000&0xf)<<4)); ul[5]=2000>>4;
    ul[6]=1000&0xff; ul[7]=(uint8_t)((1000>>8)|((1000&0xf)<<4)); ul[8]=1000>>4;
    CHECK(switch_sticks(&ss,us,sizeof us) && ss.left.user && ss.left.cx==2000);
    CHECK(!switch_sticks(&ss,sc,sizeof sc) && ss.left.cx==2000);

    /* Proteção de relógio para clone ~180 Hz (5 ms reais, d[1] salta 3 -> 15 ms) */
    reboot();
    packet.source=SOURCE_SWITCH; packet.count=3;
    packet.clock_bits=8; packet.tick_us=5000.f;
    for (int k=0;k<3;++k) {
        packet.data[k].gravity=0;
        packet.data[k].dps[0]=packet.data[k].dps[2]=0;
        packet.data[k].dps[1]=90.f;
    }
    packet.stamp=0; feed(0);
    for (int i=1;i<=30;++i) { packet.stamp=(uint32_t)(i*3)&255u; feed(5000); }
    CHECK(m.clock_broken==1);
    motion_center(&m);
    for (int i=31;i<=230;++i) { packet.stamp=(uint32_t)(i*3)&255u; feed(5000); }
    NEAR(m.pose.q[1],sin(M_PI/4),2e-4);
    NEAR(m.pose.q[3],cos(M_PI/4),2e-4);

    /* Controle Switch genuíno (15 ms reais, d[1] salta 3 -> 15 ms): mantém relógio do sensor */
    reboot();
    packet.source=SOURCE_SWITCH; packet.count=3;
    packet.clock_bits=8; packet.tick_us=5000.f;
    for (int k=0;k<3;++k) { packet.data[k].gravity=0; packet.data[k].dps[1]=90.f; }
    packet.stamp=0; feed(0);
    for (int i=1;i<=40;++i) { packet.stamp=(uint32_t)(i*3)&255u; feed(15000); }
    CHECK(m.clock_broken==0);

    /* Clone 125 Hz (8 ms reais, d[1] salta 1 -> 5 ms, razão 0.625) e clone 100 Hz (10 ms, d[1]+=3 -> 15 ms, razão 1.50) */
    reboot();
    packet.source=SOURCE_SWITCH; packet.count=3;
    packet.clock_bits=8; packet.tick_us=5000.f;
    for (int k=0;k<3;++k) { packet.data[k].gravity=0; packet.data[k].dps[1]=90.f; }
    packet.stamp=0; feed(0);
    for (int i=1;i<=30;++i) { packet.stamp=(uint32_t)i&255u; feed(8000); }
    CHECK(m.clock_broken==1);
    reboot();
    packet.source=SOURCE_SWITCH; packet.count=3;
    packet.clock_bits=8; packet.tick_us=5000.f;
    for (int k=0;k<3;++k) { packet.data[k].gravity=0; packet.data[k].dps[1]=90.f; }
    packet.stamp=0; feed(0);
    for (int i=1;i<=30;++i) { packet.stamp=(uint32_t)(i*3)&255u; feed(10000); }
    CHECK(m.clock_broken==1);
}
static void other_sensors(void)
{
    uint8_t d[64]={1,0,1};
    word16(d+32,16384);
    word16(d+34,-16384);
    CHECK(sensor_steam(&packet,d,40));
    NEAR(packet.data[0].dps[0],-1000,0);
    NEAR(packet.data[0].g[1],1,0);
    CHECK(!sensor_steam(&packet,d,39));
    int v[4]={511,511,398,635};
    for (int i=0;i<4;++i) {
        d[41+i*2]=v[i]>>8;
        d[42+i*2]=v[i];
    }
    CHECK(sensor_ds3(&packet,d,49));
    NEAR(packet.data[0].dps[1],90,1e-5);
    NEAR(packet.data[0].g[1],1,0);
    CHECK(!sensor_ds3(&packet,d,48));
    d[41]=4;
    CHECK(!sensor_ds3(&packet,d,49));
}
static void random_motion(int iterations)
{
    uint32_t seed=314159;
    reboot();
    packet.source=SOURCE_SWITCH;
    packet.clock_bits=8;
    packet.tick_us=5000;
    for (int i=0;i<iterations;++i) {
        packet.count=1+next32(&seed)%3;
        packet.stamp=(packet.stamp+next32(&seed)%8)&255;
        for (int j=0;j<packet.count;++j) {
            Reading *r=packet.data+j;
            r->gravity=1;
            for (int k=0;k<3;++k){
                r->dps[k]=((int)(next32(&seed)%6000)-3000)*.7f;
                r->g[k]=((int)(next32(&seed)%2000)-1000)*.002f;
            }
            if (i%17==0)r->g[1]=1;
        }
        feed(next32(&seed)%50000);
        verify_pose();
        if (i%2000==0)motion_center(&m);
    }
}
int main(int argc,char **argv)
{
    absolute_rotation();gravity();timing();calibration();invalid();
    sony();nintendo();other_sensors();
    random_motion(argc>1?atoi(argv[1]):100000);
    printf("OK %lu verificações de movimento e relógios\n",checks);
}

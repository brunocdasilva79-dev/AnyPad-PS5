/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "api.h"
#include <dirent.h>

static void put16(uint8_t *p,int x){int16_t v=x;memcpy(p,&v,2);}
static void put32(uint8_t *p,uint32_t x){memcpy(p,&x,4);}
static Pad idle={.lx=128,.ly=128,.rx=128,.ry=128};
static void generic(int s)
{
    add_bt(s,0x5050,0x2000,4,"Generic HID");
}
static uint32_t press(int s,uint32_t keys,long dt)
{
    advance(dt*1000);
    Pad sample=idle;
    sample.buttons=keys;
    direct(s,&sample);
    return last_frame[s].buttons;
}
static void release_all(int slot)
{
    press(slot,0,2000);advance(100000);
    CHK(!last_frame[slot].buttons);
}
static void quiet(int s)
{
    FN(VA_ap_quiet,void(*)(int,const Pad *))(s,&idle);
}
static void native_and_custom(void)
{
    generic(2);int s=2;
    CHK(!PROFILE[s].config.home && !SLOT[s].native);
    CHK(press(s,L3|R3,1)==PS);
    quiet(s);CHK(!last_frame[s].buttons);
    CHK(!press(s,0,5));
    Config c=PROFILE[s].config;
    c.home=HOME_ONE;c.count=1;c.keys[0]=14;
    save(s,&c);
    CHK(SLOT[s].native);
    CHK(press(s,L3|R3,4)==(L3|R3));
    CHK(press(s,L3|TRIANGLE,4)==(L3|TRIANGLE));
    CHK(press(s,CROSS|TRIANGLE,4)==(PS|TRIANGLE));
    CHK(press(s,TRIANGLE,2)==(PS|TRIANGLE));
    advance(117999);CHK(last_frame[s].buttons==(PS|TRIANGLE));
    advance(1);CHK(last_frame[s].buttons==TRIANGLE);
    release_all(s);
    c.long_press=1;save(s,&c);
    CHK(press(s,CROSS,10)==PS);
    CHK(press(s,0,5)==PS);
    advance(1494999);CHK(last_frame[s].buttons==PS);
    advance(1);CHK(!last_frame[s].buttons);
    c.long_press=0;
    c.home=HOME_CHORD;c.count=2;c.keys[0]=0;c.keys[1]=3;save(s,&c);
    CHK(!press(s,CREATE,10));
    CHK(press(s,CREATE|OPTIONS,22)==PS);
    CHK(press(s,0,4)==PS);
    advance(125000);
    CHK(!last_frame[s].buttons);
    CHK(!press(s,CREATE,1));
    advance(65000);
    CHK(last_frame[s].buttons==CREATE);
    release_all(s);
    c.home=HOME_ORDER;c.count=4;
    c.keys[0]=4;c.keys[1]=4;c.keys[2]=6;c.keys[3]=10;
    save(s,&c);
    CHK(press(s,UP,40)==UP);
    CHK(press(s,0,50)==0);
    CHK(press(s,UP,40)==UP);
    CHK(press(s,0,50)==0);
    CHK(press(s,DOWN,40)==DOWN);
    CHK(press(s,0,50)==0);
    CHK(press(s,L1,40)==PS);
    release_all(s);
    CHK(press(s,UP,3)==UP);
    CHK(PROFILE[s].buttons.position==1);
    advance(700000);CHK(!PROFILE[s].buttons.position);
    /* O teste reconhece a ação, porém o serviço vê o estado neutro. */
    c.home=HOME_ONE;c.count=1;c.keys[0]=14;
    release_all(s);save(s,&c);
    uint32_t count=PROFILE[s].buttons.activations;
    TEST_UNTIL[s]=bench_us+2000000;
    advance(1000);
    CHK(!press(s,CROSS,5));
    CHK(PROFILE[s].buttons.activations==count+1);
    CHK(!press(s,0,1));
    advance(200000);CHK(!last_frame[s].buttons);
    TEST_UNTIL[s]=0;
    CHK(!press(s,0,10));
    CHK(press(s,CROSS,10)==PS);
    quiet(s);advance(200000);CHK(last_frame[s].buttons==0);
    CHK(!press(s,CROSS,10));
    CHK(!press(s,0,10));
    CHK(press(s,CROSS,10)==PS);
    drop(s);
    generic(s);
    CHK(PROFILE[s].config.home==HOME_ONE && PROFILE[s].config.keys[0]==14);
    CHK(!press(s,0,1));
    CHK(press(s,PS,10)==PS);release_all(s);
    CHK(strstr(action(s,"defaults"),"\"ok\":1"));
    CHK(!PROFILE[s].config.home);
    CHK(PROFILE[s].native);
    CHK(press(s,L3|R3,10)==(L3|R3));
    drop(s);
}

static void persistence(void)
{
    int s=0;
    generic(s);
    uint32_t old=PROFILE[s].session;
    Config c=PROFILE[s].config;
    c.gain=177;c.dead=41;c.invert=2;save(s,&c);
    uint32_t rev=PROFILE[s].revision;
    CHK(strstr(call_api(0,"/api/perfil?slot=4"),"\"error\":\"slot\""));
    CHK(strstr(call_api(0,"/api/perfil?slot=0&do=defaults"),"\"error\":\"request\""));
    CHK(strstr(call_api(1,"/api/perfil?slot=0&sid=1&rev=1&do=defaults"),"changed"));
    CHK(strstr(call_api(1,"/api/perfil?slot=0&sid=4294967296&rev=1&do=defaults"),"request"));
    CHK(strstr(action(s,"center"),"sensor"));
    CHK(strstr(action(s,"save&v=1"),"config"));
    CHK(strstr(action(s,"save&v=%"),"config"));
    CHK(strstr(action(s,"defaults&extra"),"request"));
    CHK(strstr(action(s,"save&v=00"),"config"));
    c.gain=800;CHK(strstr(change(s,&c),"config"));
    c.gain=180;c.mode=IMU_DS5;CHK(strstr(change(s,&c),"config"));
    c.mode=IMU_AUTO;c.map[20]=3;CHK(strstr(change(s,&c),"config"));
    c.map[20]=0;
    fail_write=1;
    CHK(strstr(change(s,&c),"write"));
    CHK(PROFILE[s].config.gain==177);
    fail_write=0;fail_rename=1;
    CHK(strstr(change(s,&c),"write"));
    fail_rename=0;
    CHK(PROFILE[s].config.gain==177 && PROFILE[s].revision==rev);
    char command[180];
    snprintf(command,sizeof command,"/api/perfil?slot=0&sid=%u&rev=%u&do=defaults",old,rev-1);
    CHK(strstr(call_api(1,command),"stale"));
    drop(s);generic(s);
    CHK(PROFILE[s].config.gain==177 && PROFILE[s].session!=old);
    CHK(strstr(call_api(1,command),"changed"));
    CHK(PROFILE[s].config.gain==177);
    drop(s);
    char pathbuf[256]={0};
    DIR *dir=opendir(g_dir);
    CHK(dir);
    struct dirent *entry;
    unsigned found=0;
    while ((entry=readdir(dir))) {
        CHK(!strstr(entry->d_name,".tmp"));
        if (strstr(entry->d_name,"p31-b50502000-") && strstr(entry->d_name,".cfg")) {
            char local[600];
            snprintf(local,sizeof local,"%s/%s",g_dir,entry->d_name);
            FILE *f=fopen(local,"rb"); CHK(f);
            uint8_t data[128]={0};CHK(fread(data,1,sizeof data,f)>90);
            fclose(f);
            if (data[16+64]!=177)continue;
            CHK(strlen(local)<sizeof pathbuf);
            strcpy(pathbuf,local);++found;
        }
    }
    closedir(dir);
    CHK(found==1);
    FILE *bad=fopen(pathbuf,"ab");CHK(bad);
    fputc(42,bad);fclose(bad);
    generic(s);
    CHK(PROFILE[s].read_error && PROFILE[s].config.gain==100);
    CHK(strstr(action(s,"defaults"),"\"ok\":1"));
    CHK(!PROFILE[s].read_error);
    drop(s);generic(s);
    CHK(!PROFILE[s].read_error && PROFILE[s].config.gain==100);
    drop(s);
}


static void calibrate_and_resume(void)
{
    int s=1;
    add_bt(s,0x054c,0x09cc,0,"DualShock 4");
    uint8_t pkt[78]={0x11,0xc0,0,128,128,128,128,8};
    pkt[32]=8;pkt[38]=pkt[42]=128;
    put16(pkt+15,8);put16(pkt+17,-5);put16(pkt+19,2);put16(pkt+23,8192);
    report_bt(s,pkt,sizeof pkt);
    CHK(PROFILE[s].imu.samples==1 && PROFILE[s].native);
    CHK(strstr(action(s,"calibrate"),"\"cal\":1"));
    CHK(strstr(action(s,"calibrate"),"busy"));
    CHK(strstr(action(s,"center"),"busy"));
    CHK(strstr(action(s,"defaults"),"\"error\":\"busy\""));
    CHK(strstr(change(s,&PROFILE[s].config),"\"error\":\"busy\""));
    for (int i=0;i<410;i++) {
        advance(5000);
        put16(pkt+12,i*937);
        report_bt(s,pkt,sizeof pkt);
    }
    Profile *p=&PROFILE[s];
    CHK(p->imu.cal.state==CAL_DONE && p->revision==2);
    CHK(p->config.bias[0]==488 && p->config.bias[1]==-305 && p->config.bias[2]==122);
    CHK(!p->config.auto_zero);
    advance(5000);
    for (int i=0;i<3;++i)CHK(last_frame[s].motion.rad[i]==0.f);
    uint32_t revision=p->revision;
    CHK(strstr(action(s,"calibrate"),"\"cal\":1"));
    for (int i=0;i<125;++i){
        advance(5000);put16(pkt+15,i>70?650:0);report_bt(s,pkt,sizeof pkt);
    }
    CHK(p->imu.cal.state==CAL_MOVED && p->revision==revision);
    CHK(p->config.bias[0]==488);
    CHK(strstr(action(s,"center"),"\"pose\":[0,0,0,10000]"));
    CHK(strstr(action(s,"calibrate"),"\"cal\":1"));
    advance(4000000);
    CHK(!last_frame[s].motion.rad[0] && p->imu.cal.state==CAL_NO_DATA);
    CHK(p->config.bias[0]==488);
    put16(pkt+15,-10);
    report_bt(s,pkt,sizeof pkt);
    fail_write=1;
    CHK(strstr(action(s,"calibrate"),"\"cal\":1"));
    for (int i=0;i<400;++i){advance(5000);report_bt(s,pkt,sizeof pkt);}
    fail_write=0;
    CHK(p->imu.cal.state==CAL_IO && p->config.bias[0]==488);
    drop(s);
    add_bt(s,0x054c,0x09cc,0,"DualShock 4");
    CHK(p->config.bias[0]==488);
    CHK(strstr(action(s,"zero"),"\"bias\":[0,0,0]"));
    report_bt(s,pkt,sizeof pkt);
    CHK(p->imu.samples==1);
    Config c=p->config;c.mode=IMU_OFF;save(s,&c);
    for (int i=0;i<20;++i){advance(5000);report_bt(s,pkt,sizeof pkt);}
    CHK(!p->imu.tracking && !last_frame[s].motion.rad[0]);
    CHK(last_frame[s].motion.q[3]==1);
    c.mode=IMU_AUTO;save(s,&c);
    report_bt(s,pkt,sizeof pkt);advance(4000);
    CHK(p->imu.tracking);
    TEST_UNTIL[s]=bench_us+2000000;
    advance(5000);
    CHK(last_frame[s].motion.rad[0]==0);
    pkt[7]=0x28;
    report_bt(s,pkt,sizeof pkt);
    CHK(!last_frame[s].buttons);
    CHK(PROFILE[s].last_buttons==CROSS);
    TEST_UNTIL[s]=0;
    pkt[7]=8;
    report_bt(s,pkt,sizeof pkt);
    advance(4000);
    CHK(last_frame[s].motion.rad[0]<0);
    /* A versão antiga retinha dados de movimento no pacote simples 0x01. */
    const uint8_t simple[10]={1,128,128,128,128,8};
    for (int i=0;i<25;++i){advance(4000);report_bt(s,simple,10);}
    CHK(!last_frame[s].motion.rad[0]);
    CHK(!last_frame[s].buttons);
    CHK(strstr(action(s,"defaults"),"\"ok\":1"));
    drop(s);
}
static void sensors_split(void)
{
    uint8_t desc[]={
        5,1,9,5,0xa1,1,0x85,1,0x05,0x09,0x19,1,0x29,8,0x15,0,0x25,1,0x75,1,0x95,8,0x81,2,
        5,0x20,0x85,2,0x16,0,0x80,0x26,0xff,0x7f,0x75,16,0x95,3,
        0x55,15,0x65,0x15,0x1a,0x57,4,0x2a,0x59,4,0x81,2,
        0x85,3,0x55,13,0x65,0x1a,0x0a,0x53,4,0x0a,0x54,4,0x0a,0x55,4,0x81,2,0xc0
    };
    prepare_usb(2,0,0x07aa,0x32,USB_HID);
    Hid *ctx=(Hid *)(usb_sub(2,0)+0x54);
    CHK(FN(0x1e70,int(*)(Hid *,const uint8_t *,int,int,int,const char *))
       (ctx,desc,sizeof desc,0x07aa,0x32,NULL));
    CHK(ctx->more.enabled && ctx->more.supported==63);
    int s=register_usb(2,0);
    uint8_t btn[]={1,2},acc[]={3,0,0,0xe8,3,0,0},gyro[]={2,0x84,3,0,0,0,0};
    report_usb(2,0,btn,sizeof btn);
    advance(4000);
    uint32_t key=last_frame[s].buttons;
    CHK(key && !PROFILE[s].imu.samples);
    report_usb(2,0,acc,sizeof acc);advance(4000);
    report_usb(2,0,gyro,sizeof gyro);advance(4000);
    CHK(PROFILE[s].imu.samples==1);
    CHK(last_frame[s].buttons==key);
    CHK(fabs(last_frame[s].motion.rad[0]-M_PI_2)<.0001);
    CHK(fabs(last_frame[s].motion.g[1]-1)<.0001);
    report_usb(2,0,gyro,5);advance(4000);
    CHK(PROFILE[s].imu.samples==1);
    btn[1]=0;
    report_usb(2,0,btn,sizeof btn);advance(4000);
    CHK(!last_frame[s].buttons && PROFILE[s].imu.samples==1);
    advance(95000);
    CHK(!last_frame[s].motion.rad[0]);
    btn[1]=4;
    report_usb(2,0,btn,sizeof btn);advance(4000);
    CHK(PROFILE[s].keys.held==4 && last_frame[s].buttons);
    quiet(s);
    CHK(!last_frame[s].buttons && !PROFILE[s].keys.held);
    report_usb(2,0,gyro,sizeof gyro);advance(4000);
    CHK(PROFILE[s].imu.samples==1 && !PROFILE[s].keys.held);
    CHK(!last_frame[s].buttons);
    drop(s);
}
static void usb_factory_and_touch(void)
{
    supply_factory=1;control_count=0;
    prepare_usb(1,0,0x054c,0x09cc,USB_DS4);
    *(int *)(usb(1)+12)=42;
    int s=register_usb(1,0);
    CHK(control_count==1 && PROFILE[s].factory.source==SOURCE_DS4);
    uint8_t d[64]={1,128,128,128,128,8};
    put16(d+13,9002);put16(d+21,8000);
    d[33]=1;d[35]=5;d[36]=0x34;d[37]=0x12;d[38]=0x20;d[39]=0x80;
    report_usb(1,0,d,sizeof d);advance(4000);
    Frame *f=&last_frame[s];
    CHK(fabs(f->motion.rad[0]-3*M_PI)<.0001 && fabs(f->motion.g[1]-1)<.0001);
    CHK(f->touchscreen[0]==1 && f->touchscreen[8]==0x34 && f->touchscreen[9]==2);
    drop(s);
    prepare_usb(1,0,0x2c22,0x2000,USB_DS4);
    *(int *)(usb(1)+12)=42;
    s=register_usb(1,0);
    CHK(control_count==1 && PROFILE[s].arcade);
    uint8_t h[]={1,0,7,128,128,128,128,0};
    report_usb(1,0,h,sizeof h);
    advance(4000);
    CHK(last_frame[s].buttons==(SQUARE|UP|LEFT));
    CHK(!PROFILE[s].imu.samples);
    drop(s);
    supply_factory=0;
}


static void init_switch(int idx)
{
    FN(VA_ap_usb_init,void(*)(uint8_t *,int,long))(usb(idx),0,bench_us);
}
static void switch_usb(void)
{
    for(int pass=0;pass<2;++pass){
        prepare_usb(3,0,0x057e,0x2009,USB_SWITCH);
        uint8_t *sub=usb_sub(3,0);
        sub[3]=1;
        int s=register_usb(3,0);
        send_count=0;
        reject_imu=pass;
        init_switch(3);
        CHK(send_count==1 && usb_len[0]==2 && usb_packets[0][1]==2);
        init_switch(3);CHK(send_count==1);
        advance(51000);init_switch(3);
        CHK(send_count==2 && usb_len[1]==2 && usb_packets[1][1]==4);
        advance(51000);init_switch(3);
        CHK(send_count==3 && usb_packets[2][10]==3 && usb_packets[2][11]==0x30);
        advance(51000);
        sub[5]=1;init_switch(3);CHK(send_count==3);
        sub[5]=0;init_switch(3);
        CHK(send_count==4 && usb_packets[3][10]==0x40 && usb_packets[3][11]==1);
        CHK(usb_packets[3][1]==((usb_packets[2][1]+1)&15));
        advance(51000);init_switch(3);
        CHK(send_count==(pass?6:5));
        CHK(usb_packets[send_count-1][10]==0x30 && sub[8]==4);
        CHK(PROFILE[s].switch_sent==!pass);
        uint8_t d[49]={0x30,1,0x80,0,0,0,0,8,128,0,8,128};
        for(int i=0;i<3;++i){
            put16(d+13+12*i+4,4096);
            put16(d+13+12*i+10,1000+i*500);
        }
        report_usb(3,0,d,sizeof d);advance(4000);
        CHK(PROFILE[s].imu.samples==3 && PROFILE[s].imu.source==SOURCE_SWITCH);
        CHK(fabs(last_frame[s].motion.rad[1]-105.*M_PI/180)<1e-5);
        d[0]=0x21;report_usb(3,0,d,sizeof d);advance(4000);
        CHK(PROFILE[s].imu.samples==3);
        drop(s);
    }
    reject_imu=0;
}

static void switch_late(void)
{
    prepare_usb(3,0,0x057e,0x2009,USB_SWITCH);
    int slot=register_usb(3,0);
    Config c=PROFILE[slot].config;c.mode=IMU_OFF;save(slot,&c);
    drop(slot);
    prepare_usb(3,0,0x057e,0x2009,USB_SWITCH);
    uint8_t *sub=usb_sub(3,0);sub[3]=1;
    slot=register_usb(3,0);
    CHK(PROFILE[slot].config.mode==IMU_OFF);
    send_count=0;
    for(int i=0;i<6;++i){advance(51000);init_switch(3);}
    /* Com IMU_OFF: 4 passos da 3.0.1 + 2 pedidos SPI de analógicos (0x603d e 0x8010), sem ativar IMU (0x40). */
    CHK(send_count==6 && sub[8]==4 && usb_packets[3][10]==0x30);
    CHK(usb_packets[4][10]==0x10 && usb_packets[4][11]==0x3d && usb_packets[4][12]==0x60);
    CHK(usb_packets[5][10]==0x10 && usb_packets[5][11]==0x10 && usb_packets[5][12]==0x80);
    sub[5]=1;
    c.mode=IMU_AUTO;save(slot,&c);
    advance(60000);
    CHK(send_count==6);
    sub[5]=0;advance(1000);
    CHK(send_count==7 && usb_packets[6][10]==0x40 && usb_packets[6][11]==1);
    CHK(PROFILE[slot].switch_sent);
    for(int i=0;i<10;++i)advance(55000);
    CHK(send_count==9 && usb_packets[7][10]==0x10 && usb_packets[7][11]==0x20 && usb_packets[7][12]==0x60 &&
        usb_packets[8][10]==0x10 && usb_packets[8][11]==0x26 && usb_packets[8][12]==0x80);
    drop(slot);
}

static void valve(void)
{
    for (int i=0; i<5; ++i) {
        uint16_t pid=i==2 ? 0x9999 : i==1 ? 0x1142 : 0x1102;
        prepare_usb(2,0,0x28de,pid,USB_STEAM);
        *(int *)(usb(2)+12)=77;
        usb(2)[4]=i==3?0:2;
        steam_reject=(i==4);
        steam_iface=control_count=0;
        int s=register_usb(2,0);
        int allowed=i<2 || i==4;
        CHK(control_count==allowed);
        if (allowed){
            const uint8_t expected[64]={0x87,3,0x30,0x18};
            CHK(!memcmp(expected,steam_command,64) && steam_iface==2);
        }
        CHK(PROFILE[s].steam_started==(i<2));
        uint8_t packet[64]={1,0,1,60,1,0,0,0,0x80};
        report_usb(2,0,packet,64);advance(4000);
        CHK(!PROFILE[s].imu.samples && last_frame[s].buttons==CROSS);
        put16(packet+32,16384);put16(packet+34,16384);
        put16(packet+36,8192);put16(packet+38,-8192);
        packet[8]=0;packet[9]=0x20;
        report_usb(2,0,packet,64);advance(4000);
        CHK(PROFILE[s].imu.source==SOURCE_STEAM && last_frame[s].buttons==PS);
        const Pose *m=&last_frame[s].motion;
        CHK(fabs(m->g[1]-1)<.0001);
        CHK(fabs(m->rad[0]-1000*M_PI/180)<.0001);
        CHK(fabs(m->rad[1]+500*M_PI/180)<.0001 && fabs(m->rad[2]+500*M_PI/180)<.0001);
        Config c=PROFILE[s].config;c.mode=IMU_OFF;save(s,&c);
        CHK(!PROFILE[s].steam_started && control_count==allowed+(i<2));
        if(i<2) CHK(!steam_command[3]);
        packet[9]=0;report_usb(2,0,packet,64);advance(4000);
        CHK(!last_frame[s].buttons && !m->rad[0] && !PROFILE[s].imu.samples);
        c.mode=IMU_AUTO;save(s,&c);
        CHK(control_count==allowed*2+(i<2));
        drop(s);
    }
    steam_reject=0;
}

static void multi(void)
{
    int slots[4];
    for (int i=0;i<4;++i) {
        prepare_usb(i,0,0x0f0d,0x008a,USB_DS4);
        int s=slots[i]=register_usb(i,0);
        CHK(s==3-i);
        CHK(PROFILE[s].id.copy==i);
        Config c=PROFILE[s].config;
        c.home=HOME_ONE;c.count=1;c.keys[0]=12+i;c.gain=100+10*i;
        c.stick=STICK_OFF;
        save(s,&c);
    }
    uint8_t packet[64]={1,128,128,128,128,8};
    int keys[]={8,4,2,1};
    for(int i=0;i<4;++i){
        packet[5]=(keys[i]<<4)+8;
        put16(packet+13,(i+1)*1024);
        put16(packet+21,8192);
        report_usb(i,0,packet,sizeof packet);
        advance(1000);
    }
    for(int i=0;i<4;++i){
        int s=slots[i];
        CHK(last_frame[s].buttons==PS);
        CHK(PROFILE[s].buttons.activations==1);
        CHK(fabs(last_frame[s].motion.rad[0]-(i+1)*62.5*M_PI/180*(1+i*.1))<1e-5);
    }
    packet[5]=8;
    report_usb(3,0,packet,sizeof packet);
    advance(130000);
    CHK(!last_frame[slots[3]].buttons);
    for(int i=0;i<3;++i)CHK(last_frame[slots[i]].buttons==PS);
    for (int i=0;i<4;++i)drop(slots[i]);
    for (int i=0;i<4;++i) {
        prepare_usb(i,0,0x0f0d,0x008a,USB_DS4);
        int s=slots[i]=register_usb(i,0);
        CHK(PROFILE[s].config.gain==100+10*i);
        CHK(PROFILE[s].buttons.activations==0 && !PROFILE[s].imu.tracking);
        CHK(!SLOT[s].state.buttons);
        CHK(strstr(action(s,"defaults"),"\"ok\":1"));
    }
    for (int i=0;i<4;++i)drop(slots[i]);
}

static void bluetooth_motion(void)
{
    int s=1;
    add_bt(s,0x057e,0x2009,3,"Switch Pro");
    uint8_t sw[49]={0x30,4,0x80,4,0,0,0,8,128,0,8,128};
    for(int i=0;i<3;++i){
        put16(sw+13+12*i+4,4096);
        put16(sw+13+12*i+8,-1000);
    }
    report_bt(s,sw,sizeof sw);
    advance(5000);CHK(PROFILE[s].imu.samples==3);
    CHK(fabs(last_frame[s].motion.rad[0]-70*M_PI/180)<1e-5);
    drop(s);
    add_bt(s,0x054c,0x0ce6,1,"DualSense");
    uint8_t ps[78]={0x31,0,128,128,128,128,0,0,0,8,0,3};
    put16(ps+17,2000);put16(ps+25,8192);
    put32(ps+29,10000);
    ps[34]=128;ps[38]=128;
    report_bt(s,ps,sizeof ps);
    advance(4000);CHK(PROFILE[s].imu.samples==1);
    CHK((last_frame[s].buttons&(TOUCH|PS))==(TOUCH|PS));
    ps[11]=0; ps[10]=0xc0;
    report_bt(s,ps,sizeof ps);
    advance(10000);
    CHK(last_frame[s].buttons==(L3|R3));
    CHK(PROFILE[s].imu.source==SOURCE_DS5);
    drop(s);
}

static void communication_errors(void)
{
    int slot=1;
    generic(slot);
    fail_submit=1;press(slot,TRIANGLE,30);fail_submit=0;
    CHK(SLOT[slot].status==4);
    drop(slot);
    generic(slot);
    CHK(SLOT[slot].status==3);
    CHK(press(slot,CIRCLE,20)==CIRCLE);
    release_all(slot);drop(slot);
}

int main(int argc,char **argv)
{
    if (argc<2)return 2;
    mount_elf(1,argv[1]);
    native_and_custom();persistence();
    calibrate_and_resume();sensors_split();usb_factory_and_touch();
    switch_usb();switch_late();valve();multi();bluetooth_motion();communication_errors();
    unmount_elf();
    printf("OK %lu verificações de integração\n",verify_count);
}

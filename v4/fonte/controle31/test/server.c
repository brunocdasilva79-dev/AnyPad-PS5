/* SPDX-License-Identifier: GPL-3.0-or-later
 * Servidor do ELF montado na bancada. Limitado a 127.0.0.1. Entradas
 * sintéticas por stdin permitem verificar o navegador sem hardware extra.
 */
#include "cabo.h"
#include <poll.h>

static uint8_t ds4[78]={0x11,0,0,128,128,128,128,8};
static uint8_t stick[]={128,128,0,0};
static int s4=-1, arc=-1, motion=1;

static void add_arcade(void)
{
    prepare_usb(0,0,0x0079,0x0006,USB_HID);
    const uint8_t descriptor[]={5,1,9,4,0xa1,1,9,0x30,9,0x31,0x15,0,
                          0x26,255,0,0x75,8,0x95,2,0x81,2,5,9,0x19,1,0x29,16,
                          0x15,0,0x25,1,0x75,1,0x95,16,0x81,2,0xc0};
    Hid *h=(Hid *)(usb_sub(0,0)+0x54);
    CHK(FN(0x1e70,int(*)(Hid *,const uint8_t *,int,int,int,const char *))
        (h,descriptor,sizeof descriptor,0x79,6,"USB Arcade"));
    arc=register_usb(0,0);
}

/* Placa com dois jogadores em uma interface, ligada ao cabo simulado. */
static void add_board(void)
{
    Bytes b={0};
    for (int id=1; id<3; ++id)
        PUT(&b,5,1,9,4,0xa1,1,0x85,(uint8_t)id,9,0x30,9,0x31,0x15,0,0x26,255,0,0x75,8,0x95,2,0x81,2,
            5,9,0x19,1,0x29,10,0x15,0,0x25,1,0x75,1,0x95,10,0x81,2,0x75,6,0x95,1,0x81,3,0xc0);
    Plug *p=new_device(0,0x6b6b,0x0201);
    add_hid(p,&b,8);
    plug_in(p);
}

static void put_i16(uint8_t *p,int v) { int16_t s=(int16_t)v; memcpy(p,&s,2); }

static int command(const char *line)
{
    int b,lx,ly;
    if (sscanf(line,"fail %d",&b)==1){fail_write=!!b;return 1;}
    if (!strncmp(line,"status",6)){
        printf("arc=%d vpad=%u test=%d\n",arc,arc>=0?last_frame[arc].buttons:0,
               arc>=0?!!TEST_UNTIL[arc]:0);fflush(stdout);return 1;
    }
    if (!strncmp(line,"quit",4)) return 0;
    if (!strncmp(line,"remove",6) && arc>=0) { drop(arc); arc=-1; }
    else if (!strncmp(line,"add",3) && arc<0) add_arcade();
    else if (!strncmp(line,"board",5) && !plug[0].plugged) add_board();
    else if (!strncmp(line,"unplug",6)) plug[0].plugged=0;
    else if (sscanf(line,"side %d %d %d",&b,&lx,&ly)==3) {
        uint8_t d[5]={(uint8_t)b,(uint8_t)ly,128,(uint8_t)lx,(uint8_t)(lx>>8)};
        device_sends(0,0x81,d,sizeof d);
    }
    else if (sscanf(line,"arc %d %d %d",&b,&lx,&ly)==3) {
        stick[0]=lx; stick[1]=ly; stick[2]=b; stick[3]=(unsigned)b>>8;
    } else if (sscanf(line,"motion %d",&b)==1) motion=b;
    else if (sscanf(line,"ds %d",&b)==1) ds4[7]=8|(b<<4);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc<3) return 2;
    int port=atoi(argv[2]);
    if (port<1024 || port>65535) return 2;
    int pads=argc>3?atoi(argv[3]):2;
    int updated=argc>4?atoi(argv[4]):1;
    setvbuf(stdin,NULL,_IONBF,0);
    realtime=1;
    mount_elf(updated,argv[1]);
    uintptr_t init[10]={0};
    uint32_t loc[10]={0x99038,0x99040,0x99044,0x99048,0x99050,0x2d402,0x2f7a5,0,0,0x16260};
    for (int i=0; i<10; ++i) if (loc[i]) init[i]=(uintptr_t)(BASE+loc[i]);
    *(int *)(BASE+0x99040)=1;
    *(int *)(BASE+0x99048)=1;
    if (pads>0) {
        s4=0;
        add_bt(0,0x054c,0x09cc,0,"DualShock 4");
        ds4[32]=8;
        ds4[38]=ds4[42]=128;
    }
    if (pads>1) add_arcade();
    void *web=FN(0xf090,void *(*)(void *,int))(init,port);
    CHK(web!=NULL);
    printf("http://127.0.0.1:%d/\n",port);
    fflush(stdout);
    int input_open=1;
    long start=0,last=0;
    while (1) {
        if (input_open) {
            struct pollfd fd={.fd=0,.events=POLLIN};
            if (poll(&fd,1,0)>0) {
                char line[128];
                if (!fgets(line,sizeof line,stdin)) input_open=0;
                else if (!command(line)) break;
            }
        }
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC,&ts);
        bench_us=ts.tv_sec*1000000+ts.tv_nsec/1000;
        if (!start) start=bench_us;
        if (bench_us-last>=3800) {
            last=bench_us;
            if (s4>=0 && motion>=0) {
                double time=(bench_us-start)/1e6;
                double w=motion?sin(time*1.7)*48:0;
                double x=motion?-cos(time*1.7)*.49:0;
                put_i16(ds4+12,(bench_us-start)*3/16);
                put_i16(ds4+15,rounded(w*16)-4);
                put_i16(ds4+17,motion?rounded(280*cos(time*2.1)):2);
                put_i16(ds4+19,motion?rounded(490*cos(time*1.4)):3);
                put_i16(ds4+23,rounded(8192*cos(x)));
                put_i16(ds4+25,rounded(-8192*sin(x)));
                report_bt(s4,ds4,sizeof ds4);
            }
            if (arc>=0) report_usb(0,0,stick,sizeof stick);
        }
        bus_frame();
        usb_loop();
        for (int s=0; s<PLAYERS; ++s) if (SLOT[s].status==1) ready(s);
        flush();
        FN(0xf260,void(*)(void *))(web);
        usleep(1000);
    }
    unmount_elf();
    return 0;
}

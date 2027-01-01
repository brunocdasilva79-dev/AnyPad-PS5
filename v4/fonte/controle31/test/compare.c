/* SPDX-License-Identifier: GPL-3.0-or-later
 * Compara dois executáveis com a mesma série de relatórios e o mesmo relógio.
 * Eixos, touchpad, bateria, gatilhos e botões fora dos novos atalhos devem
 * permanecer iguais. A unidade dos sensores é testada separadamente.
 */
#include "bench.h"

enum { BT4=13,BT5,BTSW,LIMIT,COUNT=2048 };
typedef struct { uint16_t vid,pid;uint8_t n;const char *name; } Format31;
static const Format31 formats[LIMIT]={
    [USB_GIP]={0x045e,0x0b12,23,"Xbox GIP"},
    [USB_XINPUT]={0x045e,0x028e,20,"XInput"},
    [USB_X360W]={0x045e,0x0719,32,"Xbox 360 receptor"},
    [USB_DS4]={0x054c,0x09cc,64,"DualShock 4 USB"},
    [USB_SWITCH]={0x057e,0x2009,49,"Switch Pro USB"},
    [USB_HID]={0x0079,0x0006,6,"HID genérico"},
    [USB_DS3]={0x054c,0x0268,49,"DualShock 3"},
    [USB_ORIGINAL]={0x045e,0x0202,20,"Xbox original"},
    [USB_GC]={0x057e,0x0337,37,"GameCube"},
    [USB_HORI]={0x0f0d,0x00c1,8,"Horipad"},
    [USB_STADIA]={0x18d1,0x9400,10,"Stadia"},
    [USB_STEAM]={0x28de,0x1102,64,"Steam Controller"},
    [BT4]={0x054c,0x05c4,78,"DualShock 4 BT"},
    [BT5]={0x054c,0x0ce6,78,"DualSense BT"},
    [BTSW]={0x057e,0x2009,49,"Switch Pro BT"}
};
typedef struct { Frame frame;Pad state;uint64_t submitted; } Record;
static Record baseline[LIMIT][COUNT];
static const uint8_t desc[]={
    5,1,9,5,0xa1,1,9,0x30,9,0x31,9,0x32,9,0x35,0x15,0,0x26,255,0,0x75,8,0x95,4,0x81,2,
    5,9,0x19,1,0x29,16,0x15,0,0x25,1,0x75,1,0x95,16,0x81,2,0xc0
};

static uint8_t random_byte(uint32_t *s)
{
    *s=*s*1664525u+1013904223u;
    return *s>>24;
}
static void fill(int kind, unsigned step, uint8_t d[80], uint32_t *seed)
{
    /* O bit L3 é testado em separado em integration.c. Isso evita acionar
     * intencionalmente os atalhos antigos em aparelhos com Home dedicado. */
    for(unsigned i=0;i<formats[kind].n;++i) d[i]=random_byte(seed);
    switch(kind){
    case USB_GIP:d[0]=32;d[1]=0;d[2]=step;d[3]=19;d[5]&=~0x40;break;
    case USB_X360W:d[0]=0;d[1]=1;d[2]=d[3]=0;d+=4;/* fall through */
    case USB_XINPUT:case USB_ORIGINAL:d[0]=0;d[1]=20;d[2]&=~0x40;break;
    case BT4:d[0]=17;d[1]=0xc0;d[2]=0;d+=2;/* fall through */
    case USB_DS4:
        if(kind==USB_DS4)d[0]=1;
        d[5]=(d[5]&0xf0)|step%9;d[6]&=~0x40;
        d[30]=step%11|((step&1)<<4);
        d[33]=1;d[35]=step&127;d[39]=128;
        break;
    case BT5:d[0]=49;d[1]=0;d[9]=(d[9]&0xf0)|step%9;d[10]&=~0x40;
        d[34]=step&127;d[38]=128;d[54]=step%11;break;
    case USB_SWITCH:case BTSW:d[0]=0x30;d[1]=step*3;d[4]&=~8;break;
    case USB_HID:d[5]&=~(0x04|0x20);break;
    case USB_DS3:
        d[0]=1;d[2]&=~2;
        for(int i=0;i<4;++i) d[41+2*i]=i==2?1:2;
        break;
    case USB_GC:d[0]=0x21;d[1]=0x10;memset(d+10,0,27);break;
    case USB_HORI:d[1]&=~4;d[2]=step%9;break;
    case USB_STADIA:d[0]=3;d[1]=step%9;d[3]&=~1;break;
    case USB_STEAM:d[0]=1;d[1]=0;d[2]=1;d[3]=60;d[9]&=127;d[10]&=~0x40;break;
    }
}

static int slot_for(int kind)
{
    const Format31 *f=&formats[kind];
    if(kind>=BT4){
        add_bt(0,f->vid,f->pid,kind==BT4?0:kind==BT5?1:3,f->name);
        return 0;
    }
    prepare_usb(0,0,f->vid,f->pid,kind);
    if(kind==USB_HID){
        Hid *h=(Hid *)(usb_sub(0,0)+0x54);
        CHK(FN(0x1e70,int(*)(Hid *,const uint8_t *,int,int,int,const char *))
            (h,desc,sizeof desc,f->vid,f->pid,"HID"));
    }
    return register_usb(0,0);
}

static int compare(int kind)
{
    const Format31 *fmt=&formats[kind];
    uint32_t seed=0xaa551234u+kind;
    int s=slot_for(kind);
    uint64_t before=submitted[s];
    int mismatches=0;
    for(unsigned i=0;i<COUNT;++i){
        uint8_t d[80]={0};
        fill(kind,i,d,&seed);
        if(kind<BT4) report_usb(0,0,d,fmt->n);
        else report_bt(s,d,fmt->n);
        advance(7900);
        Record r={.frame=last_frame[s],.state=SLOT[s].state,.submitted=submitted[s]-before};
        r.frame.motion=(Pose){0};
        /* Inclui os 24 bytes do touchpad. Ignora bytes não documentados. */
        r.state.has_motion=0;
        memset(r.state.gyro,0,sizeof r.state.gyro);
        memset(r.state.accel,0,sizeof r.state.accel);
        Record *b=&baseline[kind][i];
        if(!generation){*b=r;continue;}
        if(!memcmp(&r.frame,&b->frame,offsetof(Frame,pad)) &&
           r.frame.timestamp==b->frame.timestamp && r.submitted==b->submitted &&
           r.state.has_battery==b->state.has_battery &&
           r.state.battery_pct==b->state.battery_pct && r.state.charging==b->state.charging)
            continue;
        if(mismatches<2){
            fprintf(stderr,"%s #%u  botões %x / %x  quadros %lu/%lu  t %ld/%ld\n",
                    fmt->name,i,b->frame.buttons,r.frame.buttons,b->submitted,r.submitted,
                    b->frame.timestamp,r.frame.timestamp);
        }
        ++mismatches;
    }
    CHK(submitted[s]-before>COUNT/2);
    if(generation)printf("%-22s %d/%d iguais\n",fmt->name,COUNT-mismatches,COUNT);
    drop(s);
    advance(75000);
    return mismatches;
}

int main(int argc,char **argv)
{
    if(argc<2)return 2;
    int bad=0;
    for(int pass=0;pass<2;++pass){
        memset(host,0,sizeof host);
        memset(last_frame,0,sizeof last_frame);
        memset(submitted,0,sizeof submitted);
        bench_us=10000000;
        mount_elf(pass,argv[1]);
        for(int k=1;k<LIMIT;++k)bad+=compare(k);
        unmount_elf();
    }
    CHK(!bad);
    printf("OK %d comparações do controle virtual na versão de referência e na extensão\n",
           (LIMIT-1)*COUNT);
}

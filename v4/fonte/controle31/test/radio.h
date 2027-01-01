/* SPDX-License-Identifier: GPL-3.0-or-later
 * Controles Bluetooth salvos e ligados, para os testes do chip dividido.
 * Endereços inventados. */
#include "api.h"

#define VAR(va,type) (*(type *)(BASE+(va)))
#define COUNT(a) (int)(sizeof (a)/sizeof *(a))
enum { OTHER_VID=0x6b6b };

static uint8_t *save_pad(int low_energy,const uint8_t address[6],uint16_t vid,uint16_t pid)
{
    int *n=(int *)(host+0x5d8);
    uint8_t *p=host+0x238+0x3a*(*n)++;
    memset(p,0,0x3a);
    memcpy(p,address,6);
    memcpy(p+0x18,&vid,2); memcpy(p+0x1a,&pid,2);
    p[0x1c]=(uint8_t)low_energy;
    if (low_energy) *(int *)(host+0x6ff0)=1;
    return p;
}
static const uint8_t saved[6]={1,2,3,4,5,10};
static uint8_t *connect_pad(int low_energy,int profile,uint16_t vid,uint16_t pid,int handle)
{
    uint8_t *l=bt_link(0);
    add_bt(0,vid,pid,profile,"Controle");
    *(int *)(l+0x10)=handle;
    *(int64_t *)(l+0x18)=*(int64_t *)(l+0x20)=now_ms();
    *(int *)(l+0x2c)=*(int *)(l+0x34)=1;               /* autenticado e cifrado */
    *(int64_t *)(l+0x40)=now_ms();
    *(int *)(l+0x60)=1;
    *(int *)(l+0x11f0)=low_energy;
    *(int *)(l+0x528)=0x51; *(int *)(l+0x52c)=3;       /* canal de controle */
    *(int *)(l+0x558)=0x53; *(int *)(l+0x55c)=3;       /* canal de relatórios */
    *(int *)(l+0x11d8)=1;
    *(int *)(l+0x1318)=9;                              /* serviços BLE já lidos */
    return l;
}

/* X, Y, Z, Rz, direcional e dezesseis botões, como nos controles genéricos. */
static const uint8_t common_format[]={
    5,1,9,5,0xa1,1,9,0x30,9,0x31,9,0x32,9,0x35,0x15,0,0x26,255,0,0x75,8,0x95,4,0x81,2,
    9,0x39,0x15,0,0x25,7,0x75,4,0x95,1,0x81,0x42,0x75,4,0x95,1,0x81,3,
    5,9,0x19,1,0x29,16,0x15,0,0x25,1,0x75,1,0x95,16,0x81,2,0xc0
};
static int prepare(void *ctx,const uint8_t *d,int n,uint16_t vid,uint16_t pid)
{
    return FN(0x1e70,int(*)(void *,const uint8_t *,int,unsigned,unsigned,const char *))
        (ctx,d,n,vid,pid,NULL);
}
static uint8_t *generic(int low_energy)
{
    uint8_t *l=connect_pad(low_energy,4,OTHER_VID,2,0x80);
    CHK(prepare(l+0x9d0,common_format,sizeof common_format,OTHER_VID,2)==1);
    return l;
}
static const uint8_t rest[7]={128,128,128,128,8}, held[7]={128,128,128,128,8,1};

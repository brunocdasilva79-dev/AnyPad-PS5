/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "profile.h"

enum { PREFIX = 16, CHECK = PREFIX+CONFIG_SIZE+OFFSET_SIZE, LENGTH = CHECK+4 };

static uint32_t fingerprint(const uint8_t *d, int n)
{
    /* FNV-1a identifica endereços no nome do arquivo e detecta danos acidentais.
     * Não constitui autenticação. O endereço não vai para a página nem o log. */
    uint32_t h=2166136261u;
    while (n-->0) h=(h ^ *d++)*16777619u;
    return h;
}

static uint32_t take32(const uint8_t *src)
{
    return (uint16_t)le16(src) | ((uint32_t)(uint16_t)le16(src+2)<<16);
}
static void put16(uint8_t *d, uint16_t v)
{
    d[0]=v;
    d[1]=v>>8;
}
static void put32(uint8_t *d, uint32_t v)
{
    put16(d,v);
    put16(d+2,v>>16);
}

void unpack_identity(Identity *id, const Device *pad, int usb, int sub, int slot)
{
    *id = (Identity){.vid=pad->vid, .pid=pad->pid, .usb=!!usb, .sub=(uint8_t)sub};
    if (!usb) {
        int any=0;
        for (int i=0; i<6; ++i) any|=pad->address[i];
        if (any) id->unit=fingerprint(pad->address,6);
        else if (pad->name) {
            int n=0;
            while (n<80 && pad->name[n]) ++n;
            id->unit=fingerprint((const uint8_t *)pad->name,n);
        }
    }
    /* Receptores com várias saídas usam o índice da saída. Dois modelos USB
     * idênticos sem número de série distinguem-se pela ordem dos conectados. */
    unsigned taken=0;
    for (int s=0; s<PLAYERS; ++s) {
        const Identity *x=&profiles[s].id;
        if (s==slot || !profiles[s].active || x->copy>=PLAYERS) continue;
        if (id->vid==x->vid && id->pid==x->pid && id->usb==x->usb &&
            id->sub==x->sub && id->unit==x->unit) taken |= 1u<<x->copy;
    }
    while (taken & (1u<<id->copy)) ++id->copy;
}

static void filename(char *path, const Identity *id, int temp)
{
    os_print(path,80,"/data/anypad/p31-%c%04x%04x-%08x-%u%u.%s",id->usb?'u':'b',
             (unsigned)id->vid,(unsigned)id->pid,id->unit,
             (unsigned)id->sub,(unsigned)id->copy,temp?"tmp":"cfg");
}

static void prefix(uint8_t *record, const Identity *id)
{
    record[0]='A'; record[1]='P'; record[2]='3'; record[3]='1';
    record[4]=1; record[5]=id->usb; record[6]=id->sub; record[7]=id->copy;
    put16(record+8,id->vid); put16(record+10,id->pid); put32(record+12,id->unit);
}

static void center_filename(char *path, const Identity *id, int temp)
{
    os_print(path,80,"/data/anypad/p31-%c%04x%04x-%08x-%u%u.%s",id->usb?'u':'b',
             (unsigned)id->vid,(unsigned)id->pid,id->unit,
             (unsigned)id->sub,(unsigned)id->copy,temp?"ctmp":"ctr");
}

void stick_center_load(Profile *p)
{
    for (int i=0; i<4; ++i) p->stick_off[i]=0;
    char path[80];
    center_filename(path,&p->id,0);
    APFile *file=os_open(path,"rb");
    if (!file) return;
    uint8_t buf[9];
    size_t n=os_read(buf,1,sizeof buf,file);
    int ok=os_close(file)==0;
    if (!ok || n!=8 || buf[0]!='S' || buf[1]!='C' || buf[2]!='0' || buf[3]!='1') return;
    for (int i=0; i<4; ++i) {
        int8_t v=(int8_t)buf[4+i];
        if (v<-48 || v>48) return;
    }
    for (int i=0; i<4; ++i) p->stick_off[i]=(int8_t)buf[4+i];
}

int stick_center_save(const Profile *p)
{
    char path[80], temp[80];
    center_filename(path,&p->id,0);
    int any=0;
    for (int i=0; i<4; ++i) {
        if (p->stick_off[i]<-48 || p->stick_off[i]>48) return 0;
        any |= p->stick_off[i]!=0;
    }
    if (!any) {
        os_remove(path);
        return 1;
    }
    uint8_t buf[8]={'S','C','0','1',(uint8_t)p->stick_off[0],(uint8_t)p->stick_off[1],
                    (uint8_t)p->stick_off[2],(uint8_t)p->stick_off[3]};
    center_filename(temp,&p->id,1);
    APFile *file=os_open(temp,"wb");
    if (!file) return 0;
    size_t n=os_write(buf,1,sizeof buf,file);
    int ok=os_close(file)==0;
    if (!ok || n!=sizeof buf || os_rename(temp,path)!=0) {
        os_remove(temp);
        return 0;
    }
    return 1;
}

int profile_load(Profile *p)
{
    uint8_t record[LENGTH+1], expected[PREFIX];
    char path[80];
    defaults(&p->config);
    stick_center_load(p);
    filename(path,&p->id,0);
    APFile *file=os_open(path,"rb");
    if (!file) return 0;
    size_t n=os_read(record,1,sizeof record,file);
    int ok=os_close(file)==0;
    if (!ok || n!=LENGTH || take32(record+CHECK)!=fingerprint(record,CHECK)) return -1;
    prefix(expected,&p->id);
    for (int i=0; i<PREFIX; ++i) if (record[i]!=expected[i]) return -1;
    Config c=p->config;
    for (int i=0; i<3; ++i)
        c.bias[i]=(int32_t)take32(record+PREFIX+CONFIG_SIZE+i*4);
    if (!unpack_config(&c,record+PREFIX)) return -1;
    if (c.mode==IMU_DS5) c.mode=IMU_AUTO;
    p->config=c;
    return 1;
}

int profile_write(const Profile *p, const Config *c)
{
    if (!config_valid(c)) return 0;
    char path[80], temp[80];
    uint8_t record[LENGTH];
    prefix(record,&p->id);
    pack_config(c,record+PREFIX);
    for (int i=0; i<3; ++i) put32(record+PREFIX+CONFIG_SIZE+i*4,(uint32_t)c->bias[i]);
    put32(record+CHECK,fingerprint(record,CHECK));
    filename(path,&p->id,0);
    filename(temp,&p->id,1);
    APFile *file=os_open(temp,"wb");
    if (!file) return 0;
    size_t n=os_write(record,1,sizeof record,file);
    int ok=os_close(file)==0;
    if (!ok || n!=sizeof record || os_rename(temp,path)!=0) {
        os_remove(temp);
        return 0;
    }
    return 1;
}

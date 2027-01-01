/* SPDX-License-Identifier: GPL-3.0-or-later
 * Bancada Linux. Usa a emulação de libc já fornecida pelo autor no ZIP.
 * Não inicia main do console. Só chama funções de controle e painel.
 */
#ifndef BENCH_H
#define BENCH_H
#define main original_web_main
#include "../../work/src/test/run_web.c"
#undef main
#include <math.h>
#include <assert.h>
#include "profile.h"
#include "simbolos.h"

#define REF_ELF "../base/AnyPad-PS5-3.0.1.elf"
#define NEW_ELF "build/AnyPad-PS5-v4.elf"
#define FN(va,type) ((type)(BASE+(va)))
#define SLOT ((Slot301 *)(BASE+0x98a50))
#define PROFILE ((Profile *)(BASE+VA_profiles))
#define QUEUE ((Out301 *)(BASE+0x9fea0))
#define TEST_UNTIL ((int64_t *)(BASE+0x9fce0))
#define CHK(value) do { ++verify_count; if (!(value)) { \
    fprintf(stderr,"FALHA %s:%d  %s  t=%ld\n",__FILE__,__LINE__,#value,bench_us); \
    exit(1); } } while(0)

typedef struct {
    uint32_t buttons;
    uint8_t lx,ly,rx,ry,l2,r2,reserved[2];
    Pose motion;
    uint8_t touchscreen[24],connected,pad[3];
    int64_t timestamp;
    uint8_t rest[32];
} Frame;
_Static_assert(sizeof(Frame)==120 && offsetof(Frame,timestamp)==80,"quadro virtual");
static uint64_t verify_count;
static long bench_us=10000000;
static int realtime;
static Frame last_frame[PLAYERS];
static uint64_t submitted[PLAYERS];
static uint8_t host[0x8000] __attribute__((aligned(32)));
static int generation;
static int fail_write, fail_rename, fail_submit;
static int simulated_clock(clockid_t id, struct timespec *ts)
{
    (void)id;
    if (realtime) return clock_gettime(CLOCK_MONOTONIC,ts);
    ts->tv_sec=bench_us/1000000;
    ts->tv_nsec=(bench_us%1000000)*1000;
    return 0;
}
static long now_ms(void) { return realtime ? my_now():bench_us/1000; }
static int bench_insert(int handle, const void *f)
{
    int i=handle-61;
    CHK(i>=0 && i<PLAYERS);
    memcpy(&last_frame[i],f,120);
    ++submitted[i];
    return fail_submit?-1:0;
}
static int bench_bind(int fd, const uint8_t *addr, socklen_t n)
{
    /* Nunca expor o simulador à rede local. */
    if (n<8 || addr[1]!=AF_INET) return -1;
    struct sockaddr_in local={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    memcpy(&local.sin_port,addr+2,2);
    return bind(fd,(struct sockaddr *)&local,sizeof local);
}
static FILE *bench_fopen(const char *p,const char *m)
{
    if (strstr(p,"..")) return NULL;
    if (fail_write && *m=='w' && strstr(p,"/p31-")) return NULL;
    return my_fopen(p,m);
}
static int bench_rename(const char *a,const char *b)
{
    if (fail_rename && strstr(a,"/p31-")) return -1;
    return my_rename(a,b);
}
static int ignore_event(const void *p,...){ (void)p; return 0; }
static int no_device(void){return -1;}
static int control_count, supply_factory, send_count, reject_imu;
static uint8_t usb_packets[32][64];
static uint8_t steam_command[64];
static int steam_iface,steam_reject;
static int usb_len[32];
static int control_request(int fd,uint8_t type,uint8_t request,uint16_t value,
                           uint16_t index,void *buffer,uint16_t length)
{
    (void)fd;
    ++control_count;
    if (type==0x21 && request==9 && value==0x0300 && length==64) {
        memcpy(steam_command,buffer,64);
        steam_iface=index;
        return steam_reject ? -1 : 64;
    }
    if (!supply_factory || type!=0xa1 || request!=1 || value!=0x0302 || length!=37) return -1;
    uint8_t *p=buffer;
    memset(p,0,length);
    p[0]=2;
    const int16_t gyro[11]={2,-3,-4,9000,-9000,9000,-9000,9000,-9000,540,540};
    const int16_t accel[6]={8000,-8000,8000,-8000,8000,-8000};
    memcpy(p+1,gyro,22);memcpy(p+23,accel,12);
    return 37;
}
static int intercept_output(uint8_t *dev,uint8_t *sub,const uint8_t *p,int length)
{
    (void)dev;(void)sub;
    CHK(send_count<32 && length>0 && length<=64);
    memcpy(usb_packets[send_count],p,length);
    usb_len[send_count++]=length;
    if (reject_imu && length==12 && p[10]==0x40)return 0;
    return 1;
}
static int delete_device(int handle) { (void)handle; return 0; }
#ifdef SIMULATED_BUS
/* Ver cabo.h. As transferências passam pelo código USB original. */
static int bus_ioctl(int fd,unsigned long request,void *data);
static int bus_open(const char *path,int flags,...);
static int bus_close(int fd);
#endif
static void *library(const char *name)
{
#ifdef SIMULATED_BUS
    if (!strcmp(name,"ioctl")) return bus_ioctl;
    if (!strcmp(name,"open")) return bus_open;
    if (!strcmp(name,"close")) return bus_close;
#endif
    if (!strcmp(name,"scePadVirtualDeviceInsertData")) return bench_insert;
    if (!strcmp(name,"scePadVirtualDeviceDeleteDevice")) return delete_device;
    if (!strcmp(name,"clock_gettime")) return simulated_clock;
    if (!strcmp(name,"bind")) return bench_bind;
    if (!strcmp(name,"fopen")) return bench_fopen;
    if (!strcmp(name,"rename")) return bench_rename;
    if (!strcmp(name,"ioctl")) return no_device;
    return import(name);
}

#ifdef INTERCEPT_JSON
static char api_buf[8192];
static void capture_json(void *client,int status,const char *type,const char *data,long len)
{
    (void)client;
    (void)type;
    CHK(status==200 && len>=0 && (size_t)len<sizeof api_buf);
    memcpy(api_buf,data,(size_t)len);
    api_buf[len]=0;
}
#endif

static void mount_elf(int newer, const char *dir)
{
    static uint8_t bytes[SPAN];
    const char *name=newer?NEW_ELF:REF_ELF;
    generation=newer;
    FILE *f=fopen(name,"rb");
    CHK(f!=NULL);
    size_t size=fread(bytes,1,sizeof bytes,f);
    fclose(f);
    CHK(size>0x240000 && size<sizeof bytes);
    Elf64_Ehdr *hdr=(void *)bytes;
    CHK(!memcmp(hdr->e_ident,ELFMAG,4) && hdr->e_phnum==5 && hdr->e_phoff==64);
    g_dir=dir;
    if (mkdir(dir,0700) && errno!=EEXIST) { perror(dir); exit(2); }
    g_log=my_fopen("/data/anypad/anypad.log","w");
    CHK(g_log);
    void *buf=mmap(BASE,SPAN,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|
                   MAP_FIXED_NOREPLACE,-1,0);
    CHK(buf==BASE);
    Elf64_Phdr *ph=(void *)(bytes+hdr->e_phoff);
    Elf64_Dyn *dyn=NULL;
    for (unsigned i=0; i<hdr->e_phnum; ++i) {
        CHK(ph[i].p_offset+ph[i].p_filesz<=size && ph[i].p_vaddr+ph[i].p_memsz<=SPAN);
        if (ph[i].p_type==PT_LOAD)
            memcpy(BASE+ph[i].p_vaddr,bytes+ph[i].p_offset,ph[i].p_filesz);
        if (ph[i].p_type==PT_DYNAMIC) dyn=(void *)(BASE+ph[i].p_vaddr);
    }
    CHK(dyn);
    const char *str=NULL;
    Elf64_Sym *symbols=NULL;
    Elf64_Rela *rels=NULL;
    size_t count=0;
    for (; dyn->d_tag; ++dyn) {
        uintptr_t off=dyn->d_un.d_ptr;
        switch (dyn->d_tag) {
        case DT_STRTAB:str=(void *)(BASE+off);break;
        case DT_SYMTAB:symbols=(void *)(BASE+off);break;
        case DT_RELA:rels=(void *)(BASE+off);break;
        case DT_RELASZ:count=off/sizeof *rels;break;
        }
    }
    CHK(str && symbols && rels && count);
    for (size_t i=0; i<count; ++i) {
        Elf64_Rela *r=rels+i;
        uintptr_t ptr=(uintptr_t)BASE+r->r_addend;
        if (ELF64_R_TYPE(r->r_info)!=R_X86_64_RELATIVE) {
            const char *symbol=str+symbols[ELF64_R_SYM(r->r_info)].st_name;
            ptr=(uintptr_t)library(symbol);
        }
        CHK(r->r_offset+8<SPAN);
        memcpy(BASE+r->r_offset,&ptr,8);
    }
    jump(0x0,(void *)now_ms);
    jump(0xf0,(void *)my_log);
    jump(0x13fe0,(void *)ignore_event);
#ifndef SIMULATED_BUS
    jump(0x284445,(void *)control_request);
    jump(0x2843dd,(void *)intercept_output);
#else
    (void)control_request;(void)intercept_output;
#endif
#ifdef INTERCEPT_JSON
    jump(0x10120,(void *)capture_json);
#endif
    *(int *)(BASE+0x98a48)=1;
    *(int *)(BASE+0x64014)=-1;
    *(void **)(BASE+0x99038)=host;
    *(void **)(host+0x18)=BASE+0x281a41;
    /* W^X na bancada. Dados da aplicação continuam em regiões separadas. */
    CHK(mprotect(BASE,0x24000,PROT_READ|PROT_EXEC)==0);
    CHK(mprotect(BASE+0x280000,0x80000,PROT_READ|PROT_EXEC)==0);
}

static void unmount_elf(void)
{
    fclose(g_log);
    CHK(munmap(BASE,SPAN)==0);
}

static uint8_t *bt_link(int s){ return host+0x5e0+s*0x18e8; }
static void ready(int s)
{
    CHK(s>=0 && s<PLAYERS);
    CHK(SLOT[s].status==1);
    SLOT[s].status=3;
    SLOT[s].handle=s+61;
    SLOT[s].device=s+200;
    if (generation) CHK(PROFILE[s].active);
}
static void add_bt(int s,uint16_t vid,uint16_t pid,int profile,const char *name)
{
    uint8_t *l=bt_link(s);
    memset(l,0,0x18e8);
    Device d={.vid=vid,.pid=pid,.name=name,.address={1,2,3,4,5,(uint8_t)(s+10)}};
    *(int *)l=1;
    memcpy(l+4,d.address,6);
    *(int *)(l+0xc)=1;
    memcpy(l+0x64,&d,4);
    *(void **)(l+0x68)=BASE+0x2ab00+profile*64;
    *(int *)(l+0x580)=1;
    *(Pad *)(l+0x990)=(Pad){.lx=128,.ly=128,.rx=128,.ry=128};
    FN(0x16290,void(*)(void *,int,const Device *))(NULL,s,&d);
    ready(s);
}
static void report_bt(int s, const uint8_t *d, int n)
{
    FN(0x5c10,void(*)(void *,void *,const uint8_t *,int))(host,bt_link(s),d,n);
}
static void direct(int s, const Pad *input)
{
    FN(0x281a41,void(*)(void *,int,const Pad *))(NULL,s,input);
}
static long flush(void)
{
    return FN(0x2075e,long(*)(long))(bench_us);
}
static void advance(long dt)
{
    bench_us+=dt;
    flush();
}

static uint8_t *usb(int index){ return BASE+0xa1980+0x2728*index; }
static uint8_t *usb_sub(int index,int sub){ return usb(index)+0x5c8+0x858*sub; }
static int prepare_usb(int index, int sub, uint16_t vid, uint16_t pid, int proto)
{
    uint8_t *d=usb(index),*s=usb_sub(index,sub);
    if (!sub) memset(d,0,0x2728);
    d[0]=1; d[1]=1; d[2]=2+index; d[3]=proto;
    memcpy(d+6,&vid,2); memcpy(d+8,&pid,2);
    *(int *)(d+12)=-1;
    *(int *)(d+20)=sub+1;
    s[1]=0xff; s[3]=0xff;
    *(Pad *)(s+0x28)=(Pad){.lx=128,.ly=128,.rx=128,.ry=128};
    return index;
}
static int register_usb(int index,int sub)
{
    uint8_t *s=usb_sub(index,sub);
    FN(0x2846ab,void(*)(uint8_t *,int,int))(usb(index),index,sub);
    CHK(s[0] && s[1]<4);
    int slot=s[1];
    ready(slot);
    return slot;
}
static void report_usb(int index,int sub,const uint8_t *d,int n)
{
    FN(0x285670,void(*)(uint8_t *,int,int,const uint8_t *,int))(usb(index),index,sub,d,n);
}
static void drop(int s)
{
    if (BASE[0xab620+s])
        FN(0x284629,void(*)(int))(s);
    else {
        FN(0x22b8a,void(*)(int))(s);
        memset(bt_link(s),0,0x18e8);
    }
    CHK(!SLOT[s].status);
    if (generation) CHK(!PROFILE[s].active);
}
#endif

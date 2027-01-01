/* SPDX-License-Identifier: GPL-3.0-or-later
 * Testes TDD (3.2.4) de compatibilidade e conexão Bluetooth / BLE no chip simulado:
 *  - Descoberta BLE ampliada (Flydigi, GuliKit split ADV+SCAN_RSP, Generic HID 0x03C0)
 *    rejeitando teclados (0x03C1) e mouses (0x03C2)
 *  - Fallback automático BLE SMP Secure Connections (0x09) -> Legacy (0x01)
 *  - Descritor HID Bluetooth com Report Size > 32 bits (64 bits)
 *  - Supressão de respostas de sonda (ATT 0x11 / Error 0x01) em ap_data
 *  - Switch Pro BT: leitura SPI 0x6020 de calibração de fábrica da IMU
 */
#define SIMULATED_BUS
#include "radio.h"

enum { CHIP_FD=700, EVENT_READS=40, DATA_READS=20, ACTIVE=0x11708 };
enum { DISCONNECT=0x406, LE_CONNECT=0x200d };
#define MODE VAR(0x99a90,int)

typedef struct { int op,n; uint8_t d[96]; } Command;
static uint8_t chip[0x36000] __attribute__((aligned(16)));
static Command sent[256], data[256];
static int sents, datas;
static int usb_start_ev, usb_start_data, usb_stop_ev, usb_stop_data, usb_stats_calls;
static uint32_t chip_events;
static struct { uint8_t d[64]; int n; } inbox[32];
static unsigned in_head, in_tail;
static struct { uint8_t d[64]; int n; } dinbox[32];
static unsigned din_head, din_tail;

static void keep(Command *list,int *n,int op,const void *d,int size)
{
    CHK(*n<256 && size>=0 && size<=96);
    Command *c=&list[(*n)++];
    *c=(Command){.op=op,.n=size};
    if (size) memcpy(c->d,d,(size_t)size);
}
static int bus_open(const char *path,int flags,...) { (void)path;(void)flags; errno=ENXIO; return -1; }
static int bus_close(int fd) { return close(fd); }
static int bus_ioctl(int fd,unsigned long request,void *arg)
{
    uint8_t *d=arg;
    if (fd!=CHIP_FD) { errno=ENXIO; return -1; }
    switch ((uint32_t)request) {
    case 0x40205505u: ++usb_stats_calls; memset(d,0,32); memcpy(d+12,&chip_events,4); return 0;
    case 0x800155c0u:
        if (d[0]<EVENT_READS) ++usb_start_ev;
        else if (d[0]<EVENT_READS+DATA_READS) ++usb_start_data;
        return 0;
    case 0x800155c1u:
        if (d[0]<EVENT_READS) ++usb_stop_ev;
        else if (d[0]<EVENT_READS+DATA_READS) ++usb_stop_data;
        chip[ACTIVE+d[0]]=0;
        return 0;
    case 0x400155c2u: errno=EBUSY; return -1;
    case 0xc018556fu: {
        const uint8_t *p; memcpy(&p,d,8);
        keep(sent,&sents,p[0]|p[1]<<8,p+3,p[2]);
        return 0;
    }
    }
    errno=ENOTTY;
    return -1;
}
static int chip_data(void *ctx,const uint8_t *d,int n)
{
    (void)ctx;
    keep(data,&datas,d[6]|d[7]<<8,d+8,n-8);
    return 1;
}
static int chip_wait(void *ctx) { (void)ctx; return 0; }
static int chip_event(void *ctx,uint8_t *d,int size)
{
    (void)ctx;
    if (in_head==in_tail) return 0;
    unsigned i=in_head++%COUNT(inbox);
    CHK(inbox[i].n<=size);
    memcpy(d,inbox[i].d,(size_t)inbox[i].n);
    FN(0x216b5,void *(*)(uint8_t *,int))(d,inbox[i].n);
    return inbox[i].n;
}
static int chip_read_data(void *ctx,uint8_t *d,int size)
{
    (void)ctx;
    if (din_head==din_tail) return 0;
    unsigned i=din_head++%COUNT(dinbox);
    CHK(dinbox[i].n<=size);
    memcpy(d,dinbox[i].d,(size_t)dinbox[i].n);
    return dinbox[i].n;
}
/* Usa a tabela de transporte com ap_data no índice 4 (ou chip_read_data via patch). */
static void *transport[]={BASE+0x214ae,chip_data,chip_wait,chip_event,NULL,NULL,NULL};
static int nothing(void) { return 0; }

static void arrives(const uint8_t *d,int n)
{
    ++chip_events;
    CHK(in_tail-in_head<COUNT(inbox) && n<=64);
    memcpy(inbox[in_tail%COUNT(inbox)].d,d,(size_t)n);
    inbox[in_tail++%COUNT(inbox)].n=n;
}
static void arrives_data(int handle,int cid,const uint8_t *d,int n)
{
    uint8_t p[64]={(uint8_t)handle,(uint8_t)(0x20|(handle>>8)),(uint8_t)(n+4),0,
                   (uint8_t)n,0,(uint8_t)cid,(uint8_t)(cid>>8)};
    CHK(n+8<=64 && din_tail-din_head<COUNT(dinbox));
    memcpy(p+8,d,(size_t)n);
    memcpy(dinbox[din_tail%COUNT(dinbox)].d,p,(size_t)(n+8));
    dinbox[din_tail++%COUNT(dinbox)].n=n+8;
}
static void loop(int ms)
{
    while (ms-->0) {
        bench_us+=1000;
        FN(0x6250,void(*)(void *))(host);
    }
}
static int asked(int op)
{
    int n=0;
    for (int i=0; i<sents; ++i) n+=sent[i].op==op;
    return n;
}
static void forget(void) { sents=datas=usb_start_ev=usb_start_data=usb_stop_ev=usb_stop_data=usb_stats_calls=0; }

static void clear_state(void)
{
    for (int s=0; s<PLAYERS; ++s) {
        if (SLOT[s].status) drop(s);
        memset(bt_link(s),0,0x18e8);
    }
    memset(BASE+0xa0320,0,0x3c0);
    memset(chip,0,sizeof chip);
    memset(host,0,sizeof host);
    in_head=in_tail=din_head=din_tail=0;
    *(int *)chip=CHIP_FD;
    memset(chip+ACTIVE,1,EVENT_READS+DATA_READS);
    *(int *)(chip+0x11748)=EVENT_READS;
    *(int *)(chip+0x1174c)=DATA_READS;
    *(void **)host=transport;
    *(void **)(host+8)=chip;
    *(void **)(host+0x10)=BASE+0x16290;
    *(void **)(host+0x18)=BASE+0x281a41;
    *(void **)(host+0x20)=BASE+0x22b8a;
    *(int *)(host+0x6de0)=*(int *)(host+0x6de4)=8;
    MODE=0;
    VAR(0x99a94,int)=1;
    VAR(0x99aa0,int64_t)=0;
    VAR(0xa0428,int)=1;
    VAR(0xa0560,int)=1;
    loop(3);
    forget();
}

static void fail_note(const char *name,const char *why)
{
    fprintf(stderr,"[FAIL] %s: %s\n",name,why);
}
static int failures;
#define EXPECT(name,cond,why) do { ++verify_count; if (!(cond)) { fail_note(name,why); ++failures; return; } } while(0)

static void send_adv(uint8_t ev_type,const uint8_t addr[6],const uint8_t *ad,int ad_len)
{
    uint8_t d[64]={0x3e,(uint8_t)(12+ad_len),0x02,0x01,ev_type,0x00};
    memcpy(d+6,addr,6);
    d[12]=(uint8_t)ad_len;
    if (ad_len) memcpy(d+13,ad,(size_t)ad_len);
    d[13+ad_len]=0xc4; /* RSSI */
    arrives(d,14+ad_len);
    loop(20);
}

/* 1. Descoberta BLE ampliada durante busca do dono */
static void ble_expanded_discovery(void)
{
    /* 1a. Flydigi Vader 4 Pro (UUID 0x1812 + nome fora das 5 palavras da 3.0.1) */
    clear_state();
    *(int64_t *)(host+0x73f8)=now_ms()+60000;
    const uint8_t a1[6]={0x11,0x22,0x33,0x44,0x55,0x01};
    const uint8_t ad1[]={3,0x03,0x12,0x18, 20,0x09,'F','l','y','d','i','g','i',' ','V','a','d','e','r',' ','4',' ','P','r','o'};
    send_adv(0,a1,ad1,sizeof ad1);
    EXPECT("ble_expanded_discovery",asked(LE_CONNECT)==1,"Flydigi BLE (0x1812) nao foi pareado");
    memset(bt_link(0),0,0x18e8);

    /* 1b. Generic HID Appearance 0x03C0 + UUID 0x1812 + nome "BM763RF24G" */
    clear_state();
    *(int64_t *)(host+0x73f8)=now_ms()+60000;
    const uint8_t a2[6]={0x11,0x22,0x33,0x44,0x55,0x02};
    const uint8_t ad2[]={3,0x19,0xc0,0x03, 3,0x03,0x12,0x18, 11,0x09,'B','M','7','6','3','R','F','2','4','G'};
    send_adv(0,a2,ad2,sizeof ad2);
    EXPECT("ble_expanded_discovery",asked(LE_CONNECT)==1,"Generic HID 0x03C0 (BM763RF24G) nao foi pareado");
    memset(bt_link(0),0,0x18e8);

    /* 1c. Split ADV_IND (UUID 0x1812) + SCAN_RSP (nome GuliKit KK3 MAX) */
    clear_state();
    *(int64_t *)(host+0x73f8)=now_ms()+60000;
    const uint8_t a3[6]={0x11,0x22,0x33,0x44,0x55,0x03};
    const uint8_t ad3_ind[]={2,0x01,0x06, 3,0x03,0x12,0x18};
    const uint8_t ad3_rsp[]={16,0x09,'G','u','l','i','K','i','t',' ','K','K','3',' ','M','A','X'};
    send_adv(0,a3,ad3_ind,sizeof ad3_ind);
    send_adv(4,a3,ad3_rsp,sizeof ad3_rsp);
    EXPECT("ble_expanded_discovery",asked(LE_CONNECT)==1,"GuliKit em ADV_IND+SCAN_RSP nao foi pareado");
    memset(bt_link(0),0,0x18e8);

    /* 1d. Teclado (0x03C1) e Mouse (0x03C2) e teclado disfarçado de 0x03C0 devem ser rejeitados */
    clear_state();
    *(int64_t *)(host+0x73f8)=now_ms()+60000;
    const uint8_t ak[6]={0xaa,0xbb,0xcc,0xdd,0xee,0x01};
    const uint8_t adk[]={3,0x19,0xc1,0x03, 3,0x03,0x12,0x18, 9,0x09,'K','e','y','b','o','a','r','d'};
    const uint8_t am[6]={0xaa,0xbb,0xcc,0xdd,0xee,0x02};
    const uint8_t adm[]={3,0x19,0xc2,0x03, 3,0x03,0x12,0x18, 6,0x09,'M','o','u','s','e'};
    const uint8_t ak2[6]={0xaa,0xbb,0xcc,0xdd,0xee,0x03};
    const uint8_t adk2[]={3,0x19,0xc0,0x03, 3,0x03,0x12,0x18, 13,0x09,'M','i','n','i','K','e','y','b','o','a','r','d'};
    send_adv(0,ak,adk,sizeof adk);
    send_adv(0,am,adm,sizeof adm);
    send_adv(0,ak2,adk2,sizeof adk2);
    EXPECT("ble_expanded_discovery",asked(LE_CONNECT)==0,"teclado ou mouse BLE foi aceito por engano");

    fprintf(stderr,"[PASS] ble_expanded_discovery\n");
}

/* 2. BLE SMP Secure Connections (0x09) rejeitado -> fallback Legacy (0x01) */
static void ble_smp_sc_to_legacy_fallback(void)
{
    clear_state();
    *(int *)(host+0x7258)=1; /* P-256 pronta -> smp_step começa com SC (0x09) */
    uint8_t *l=bt_link(0);
    *(int *)l=1;
    memcpy(l+4,saved,6);
    *(int *)(l+0xc)=1;
    *(int *)(l+0x10)=0x40;
    *(int64_t *)(l+0x18)=*(int64_t *)(l+0x20)=now_ms();
    *(int *)(l+0x11f0)=1; /* LOW_ENERGY */
    loop(10);
    /* Primeiro SMP Pairing Request deve ter auth_req = 0x09 (SC) */
    int sc_req=-1;
    for (int i=0; i<datas; ++i)
        if (data[i].op==6 && data[i].n==7 && data[i].d[0]==1 && (data[i].d[3]&0x08)) sc_req=i;
    EXPECT("ble_smp_sc_to_legacy_fallback",sc_req>=0,"primeiro pedido SMP SC nao saiu");

    /* Controle BLE 4.0 responde SMP Pairing Failed (0x05, reason=0x03) */
    forget();
    const uint8_t smp_fail[]={0x05,0x03};
    arrives_data(0x40,6,smp_fail,sizeof smp_fail);
    loop(20);
    EXPECT("ble_smp_sc_to_legacy_fallback",asked(DISCONNECT)==0,"desconectou em vez de tentar pareamento Legacy");
    int leg_req=-1;
    for (int i=0; i<datas; ++i)
        if (data[i].op==6 && data[i].n==7 && data[i].d[0]==1 && data[i].d[3]==0x01) leg_req=i;
    EXPECT("ble_smp_sc_to_legacy_fallback",leg_req>=0,"nao reenviou SMP Pairing Request Legacy (auth_req=0x01)");
    EXPECT("ble_smp_sc_to_legacy_fallback",*(int *)(host+0x7258)==1,"p256_ready do host nao foi restaurado");

    /* Se o Legacy tambem falhar com 0x05, agora sim deve desconectar! */
    forget();
    arrives_data(0x40,6,smp_fail,sizeof smp_fail);
    loop(20);
    EXPECT("ble_smp_sc_to_legacy_fallback",asked(DISCONNECT)==1,"segunda falha SMP nao desconectou");
    memset(l,0,0x18e8);
    fprintf(stderr,"[PASS] ble_smp_sc_to_legacy_fallback\n");
}

/* 3. Descritor HID Bluetooth com Report Size 64 */
static void bt_hid_report_size_over_32(void)
{
    static const uint8_t desc64[]={
        0x05,0x01, 0x09,0x05, 0xa1,0x01,
        0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x35,
        0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x04, 0x81,0x02,
        0x05,0x09, 0x19,0x01, 0x29,0x10, 0x15,0x00, 0x25,0x01,
        0x75,0x01, 0x95,0x10, 0x81,0x02,
        0x75,0x40, 0x95,0x01, 0x81,0x03,
        0xc0
    };
    clear_state();
    uint8_t *l=connect_pad(1,4,OTHER_VID,0x0403,0x81);
    int ok=prepare(l+0x9d0,desc64,sizeof desc64,OTHER_VID,0x0403);
    EXPECT("bt_hid_report_size_over_32",ok==1,"BT ap_setup rejeitou descritor com Report Size 64");
    uint8_t pkt[14]={128,128,128,128,0x01,0x00,0,0,0,0,0,0,0,0};
    report_bt(0,pkt,sizeof pkt);
    advance(4000);
    EXPECT("bt_hid_report_size_over_32",last_frame[0].buttons!=0,"BT botao nao lido com padding 64 bits");
    drop(0);
    memset(l,0,0x18e8);
    fprintf(stderr,"[PASS] bt_hid_report_size_over_32\n");
}

/* 4. Switch Pro BT: leitura SPI 0x6020 de calibração de fábrica da IMU */
static void bt_switch_spi_cal(void)
{
    clear_state();
    uint8_t *l=connect_pad(0,3,0x057e,0x2009,0x42);
    *(int *)(l+0x11d0)=0; *(int *)(l+0x11d8)=0;
    loop(500);
    /* Simula conclusão do init_tick da 3.0.1 */
    *(int *)(l+0x11d8)=1;
    forget();
    loop(300);
    int spi_asked=0;
    for (int i=0; i<datas; ++i) {
        if (data[i].op==0x53 && data[i].n>=17 && data[i].d[0]==0xa2 && data[i].d[1]==0x01 &&
            data[i].d[11]==0x10 && data[i].d[12]==0x20 && data[i].d[13]==0x60 && data[i].d[16]==0x18)
            ++spi_asked;
    }
    EXPECT("bt_switch_spi_cal",spi_asked==1,"Switch Pro BT nao pediu SPI 0x6020 (esperado 1 pedido)");

    /* Envia resposta 0x21 com offset gyro = +60 raw (4.2 dps) */
    uint8_t cal[64]={0};
    cal[0]=0x21; cal[1]=1; cal[13]=0x90; cal[14]=0x10;
    cal[15]=0x20; cal[16]=0x60; cal[17]=0x00; cal[18]=0x00; cal[19]=24;
    int16_t acc_o[3]={0,0,0}, acc_c[3]={16384,16384,16384};
    int16_t gyr_o[3]={60,-60,60}, gyr_c[3]={13371+60,13371-60,13371+60};
    memcpy(cal+20,acc_o,6); memcpy(cal+26,acc_c,6);
    memcpy(cal+32,gyr_o,6); memcpy(cal+38,gyr_c,6);
    report_bt(0,cal,sizeof cal);
    advance(5000);

    /* Envia pacote 0x30 em repouso (raw == origin) */
    uint8_t pkt[49]={0x30,3};
    for (int k=0; k<3; ++k) {
        uint8_t *v=pkt+13+k*12;
        int16_t ax=0,ay=0,az=4096,gx=60,gy=-60,gz=60;
        memcpy(v+0,&ax,2); memcpy(v+2,&ay,2); memcpy(v+4,&az,2);
        memcpy(v+6,&gx,2); memcpy(v+8,&gy,2); memcpy(v+10,&gz,2);
    }
    report_bt(0,pkt,sizeof pkt);
    advance(15000);
    pkt[1]=6;
    report_bt(0,pkt,sizeof pkt);
    advance(15000);
    float err=fabsf(last_frame[0].motion.rad[0])+fabsf(last_frame[0].motion.rad[1])+fabsf(last_frame[0].motion.rad[2]);
    EXPECT("bt_switch_spi_cal",err<0.005f,"offset de fabrica BT Switch Pro nao foi zerado");
    drop(0);
    memset(l,0,0x18e8);
    fprintf(stderr,"[PASS] bt_switch_spi_cal\n");
}

/* 5. Resposta de sonda de fila (ATT 0x11) nao deve vazar para le_on_frame */
static void bt_queue_probe_suppressed(void)
{
    clear_state();
    /* Reinicia contador de eventos para garantir reports.ahead == 0 */
    *(int *)(chip+0x1174c)=0;
    loop(5);
    *(int *)(chip+0x1174c)=DATA_READS;
    uint8_t *l=generic(1);
    *(uint16_t *)(l+0x1358)=0x21; *(uint16_t *)(l+0x135c)=0x2a4d;
    l[0x135e]=0x10; l[0x1360]=1; *(int *)(l+0x14d8)=1;
    forget();
    /* Aguarda calma (CALM=30ms) para queue.c enviar a sonda ATT 0x10 */
    loop(60);
    int probed=0;
    for (int i=0; i<datas; ++i)
        if (data[i].op==4 && data[i].n>=1 && data[i].d[0]==0x10) probed=1;
    EXPECT("bt_queue_probe_suppressed",probed,"sonda ATT 0x10 nao foi enviada");
    /* Simula transacao GATT pendente e chegada da resposta ATT 0x11 da sonda + relatorio real */
    *(int *)(l+0x1340)=1;
    l[0x131e]=0x10;
    const uint8_t probe_rsp[]={0x11,0x06, 0x01,0x00, 0x05,0x00, 0x00,0x18};
    uint8_t real_inp[10]={0x1b,0x21,0x00};
    memcpy(real_inp+3,held,7);
    arrives_data(0x80,4,probe_rsp,sizeof probe_rsp);
    arrives_data(0x80,4,real_inp,sizeof real_inp);
    loop(5);
    EXPECT("bt_queue_probe_suppressed",*(int *)(l+0x1340)==1,
           "resposta de sonda ATT 0x11 vazou para le_on_frame e corrompeu ASKING");
    EXPECT("bt_queue_probe_suppressed",last_frame[0].buttons!=0,
           "relatorio real logo apos a sonda nao foi entregue");
    drop(0);
    memset(l,0,0x18e8);
    fprintf(stderr,"[PASS] bt_queue_probe_suppressed\n");
}

/* 6. Perfis Bluetooth ampliados (Nacon 3285, PowerA PS4, Victrix, Razer, Brook) + BLE MOGA/Manba */
static void bt_expanded_profiles(void)
{
    /* Simula descoberta BLE de PowerA MOGA XP-Ultra e Manba One */
    clear_state();
    *(int64_t *)(host+0x73f8)=now_ms()+60000;
    const uint8_t a1[6]={0x21,0x22,0x33,0x44,0x55,0x01};
    const uint8_t ad1[]={3,0x03,0x12,0x18, 14,0x09,'M','O','G','A',' ','X','P','-','U','l','t','r','a'};
    send_adv(0,a1,ad1,sizeof ad1);
    EXPECT("bt_expanded_profiles",asked(LE_CONNECT)==1,"PowerA MOGA XP-Ultra BLE nao foi pareado");
    memset(bt_link(0),0,0x18e8);

    clear_state();
    *(int64_t *)(host+0x73f8)=now_ms()+60000;
    const uint8_t a2[6]={0x21,0x22,0x33,0x44,0x55,0x02};
    const uint8_t ad2[]={3,0x03,0x12,0x18, 10,0x09,'M','a','n','b','a',' ','O','n','e'};
    send_adv(0,a2,ad2,sizeof ad2);
    EXPECT("bt_expanded_profiles",asked(LE_CONNECT)==1,"Manba One BLE nao foi pareado");
    memset(bt_link(0),0,0x18e8);

    /* Testa resolução de perfil BT via chamada real de profile_find em 0x6644 -> destino */
    /* Lê o alvo da instrução `67 e8 rel32` em 0x6644 */
    int32_t rel=0;
    memcpy(&rel,BASE+0x6646,4);
    const void *(*pfind)(int,int)=(const void *(*)(int,int))(BASE+0x664a+rel);
    const uint8_t *ds4_prof=BASE+0x2ab00;
    const uint8_t *xbox_prof=BASE+0x2ab80;
    EXPECT("bt_expanded_profiles",pfind(0x146b,0x0d02)==ds4_prof,"Nacon Pro 2 BT nao retornou PROFILE_DS4");
    EXPECT("bt_expanded_profiles",pfind(0x3285,0x0d18)==ds4_prof,"Nacon Rev 5 Pro BT nao retornou PROFILE_DS4");
    EXPECT("bt_expanded_profiles",pfind(0x20d6,0x792a)==ds4_prof,"PowerA FUSION PS4 BT nao retornou PROFILE_DS4");
    EXPECT("bt_expanded_profiles",pfind(0x1532,0x0705)==NULL,"Razer Raiju Mobile (1532:0705) nao deve virar PROFILE_DS4");
    EXPECT("bt_expanded_profiles",pfind(0x1532,0x100b)==ds4_prof,"Razer Wolverine V2 Pro nao retornou PROFILE_DS4");
    EXPECT("bt_expanded_profiles",pfind(0x0e6f,0x020d)==ds4_prof,"Victrix Pro BFG BT nao retornou PROFILE_DS4");
    EXPECT("bt_expanded_profiles",pfind(0x0c12,0x0e10)==ds4_prof,"Brook PS4 BT nao retornou PROFILE_DS4");
    EXPECT("bt_expanded_profiles",pfind(0x045e,0x0b16)==xbox_prof,"Xbox BT revisao 0b16 nao retornou PROFILE_XBOX");
    fprintf(stderr,"[PASS] bt_expanded_profiles\n");
}

static uint32_t ds4_crc32(uint8_t header,const uint8_t *d,int n)
{
    uint32_t crc=0xffffffffu;
    for (int i=-1; i<n; ++i) {
        crc^=(i<0 ? header : d[i]);
        for (int b=0; b<8; ++b) crc=(crc>>1)^((crc&1)?0xedb88320u:0u);
    }
    return ~crc;
}

static void pack12_bt(uint8_t *dst,uint16_t a,uint16_t b)
{
    dst[0]=(uint8_t)(a&0xff);
    dst[1]=(uint8_t)(((a>>8)&0x0f)|((b&0x0f)<<4));
    dst[2]=(uint8_t)((b>>4)&0xff);
}

/* 7. DS4 BT: captura resposta 0xa3 0x05 de calibração de fábrica no canal
 * de controle (inclusive fragmentada em 2 pacotes ACL) e aplica no giroscópio. */
static void bt_ds4_factory_cal(void)
{
    clear_state();
    uint8_t *l=connect_pad(0,0,0x054c,0x09cc,0x44);
    *(int *)(l+0x524)=0x42; /* CONTROL local CID */
    *(int *)(l+0x554)=0x43; /* INTERRUPT local CID */
    /* Monta payload L2CAP de 42 bytes: 0xa3 + report 0x05 (41 bytes, CRC-32 válido) */
    uint8_t l2[42]={0xa3, 0x05};
    int16_t bias[3]={140,-110,95};
    int16_t hi[3]={9140,8890,9095}, lo[3]={-8860,-9110,-8905};
    for (int i=0; i<3; ++i) {
        memcpy(l2+2+2*i,&bias[i],2);
        memcpy(l2+8+2*i,&hi[i],2);   /* DS4 BT: positivos agrupados */
        memcpy(l2+14+2*i,&lo[i],2);  /* DS4 BT: negativos agrupados */
        int16_t ap=8192, am=-8192;
        memcpy(l2+24+4*i,&ap,2);
        memcpy(l2+26+4*i,&am,2);
    }
    int16_t sp=540;
    memcpy(l2+20,&sp,2); memcpy(l2+22,&sp,2);
    uint32_t crc=ds4_crc32(0xa3,l2+1,37);
    memcpy(l2+38,&crc,4);

    /* Entrega em dois fragmentos ACL (27 bytes + 19 bytes = 4B L2CAP hdr + 42B payload) */
    uint8_t f1[4+4+23]={0x44,0x20,27,0, 42,0, 0x42,0};
    memcpy(f1+8,l2,23);
    uint8_t f2[4+19]={0x44,0x10,19,0}; /* PB=1 (continuation) */
    memcpy(f2+4,l2+23,19);
    memcpy(dinbox[din_tail%COUNT(dinbox)].d,f1,sizeof f1);
    dinbox[din_tail++%COUNT(dinbox)].n=sizeof f1;
    memcpy(dinbox[din_tail%COUNT(dinbox)].d,f2,sizeof f2);
    dinbox[din_tail++%COUNT(dinbox)].n=sizeof f2;
    loop(10);

    /* Envia relatório completo 0x11 em repouso (raw gyro == bias) */
    uint8_t rep[78]={0x11,0xc0,0,128,128,128,128,8,0,0,0,0};
    int16_t ay=8192;
    memcpy(rep+15,&bias[0],2); memcpy(rep+17,&bias[1],2); memcpy(rep+19,&bias[2],2);
    memcpy(rep+23,&ay,2);
    report_bt(0,rep,sizeof rep);
    advance(5000);
    float err=fabsf(last_frame[0].motion.rad[0])+fabsf(last_frame[0].motion.rad[1])+fabsf(last_frame[0].motion.rad[2]);
    EXPECT("bt_ds4_factory_cal",err<0.005f,"DS4 BT nao aplicou calibracao de fabrica 0x05 do canal de controle");
    drop(0);
    memset(l,0,0x18e8);
    fprintf(stderr,"[PASS] bt_ds4_factory_cal\n");
}

/* 8. Switch Pro BT: leitura SPI de analógicos (0x603d + 0x8010) e IMU usuário (0x8026) */
static void bt_switch_stick_cal(void)
{
    clear_state();
    uint8_t *l=connect_pad(0,3,0x057e,0x2009,0x45);
    *(int *)(l+0x11d8)=1;
    forget();
    loop(600);
    int ask_stick=0, ask_ustick=0, ask_uimu=0;
    for (int i=0; i<datas; ++i) {
        if (data[i].op==0x53 && data[i].n>=17 && data[i].d[0]==0xa2 && data[i].d[1]==0x01 && data[i].d[11]==0x10) {
            uint16_t addr=(uint16_t)(data[i].d[12]|(data[i].d[13]<<8));
            if (addr==0x603du && data[i].d[16]==0x12) ++ask_stick;
            if (addr==0x8010u && data[i].d[16]==0x16) ++ask_ustick;
            if (addr==0x8026u && data[i].d[16]==0x1a) ++ask_uimu;
        }
    }
    EXPECT("bt_switch_stick_cal",ask_stick==1 && ask_ustick==1 && ask_uimu==1,
           "Switch Pro BT nao pediu SPI 0x603d, 0x8010 e 0x8026");

    uint8_t scal[64]={0};
    scal[0]=0x21; scal[13]=0x90; scal[14]=0x10; scal[15]=0x3d; scal[16]=0x60; scal[19]=18;
    /* Esquerdo: centro (1820, 2240), +-1100; Direito: centro (2280, 1850), +-1050 */
    pack12_bt(scal+20,1100,1100); pack12_bt(scal+23,1820,2240); pack12_bt(scal+26,1100,1100);
    pack12_bt(scal+29,2280,1850); pack12_bt(scal+32,1050,1050); pack12_bt(scal+35,1050,1050);
    report_bt(0,scal,sizeof scal);
    advance(5000);

    uint8_t rep[49]={0x30,3};
    pack12_bt(rep+6,1820,2240);
    pack12_bt(rep+9,2280,1850);
    report_bt(0,rep,sizeof rep);
    advance(15000);
    EXPECT("bt_switch_stick_cal",
           last_frame[0].lx==128 && last_frame[0].ly==128 &&
           last_frame[0].rx==128 && last_frame[0].ry==128,
           "Switch Pro BT nao centralizou analogicos com calibracao SPI 0x603d");

    rep[1]=6;
    pack12_bt(rep+6,2920,3340); /* max X -> 255, max Y -> 0 */
    pack12_bt(rep+9,1230,800);  /* min X -> 0, min Y -> 255 */
    report_bt(0,rep,sizeof rep);
    advance(15000);
    EXPECT("bt_switch_stick_cal",
           last_frame[0].lx==255 && last_frame[0].ly==0 &&
           last_frame[0].rx==0 && last_frame[0].ry==255,
           "Switch Pro BT nao atingiu curso completo 0/255 com calibracao 0x603d");
    drop(0);
    memset(l,0,0x18e8);
    fprintf(stderr,"[PASS] bt_switch_stick_cal\n");
}

/* 9. Descoberta BLE e mapeamento BT da linha GameSir e Scuf Gaming */
static void bt_scuf_and_gamesir(void)
{
    /* Descoberta BLE com UUID 0x1812 (sem Appearance 0x03C3/0x03C4/0x03C0) */
    static const char *names[]={
        "GameSir-Nova Lite", "GameSir-G7 Pro", "GameSir-G8+",
        "GameSir-Tegenaria", "SCUF Nomad"
    };
    for (unsigned i=0; i<sizeof names/sizeof *names; ++i) {
        clear_state();
        *(int64_t *)(host+0x73f8)=now_ms()+60000;
        uint8_t a[6]={0x31,0x32,0x33,0x34,0x35,(uint8_t)(1+i)};
        uint8_t ad[40]={3,0x03,0x12,0x18};
        int nlen=(int)strlen(names[i]);
        ad[4]=(uint8_t)(nlen+1); ad[5]=0x09;
        memcpy(ad+6,names[i],(size_t)nlen);
        send_adv(0,a,ad,6+nlen);
        EXPECT("bt_scuf_and_gamesir",asked(LE_CONNECT)==1,
               "controle GameSir ou Scuf BLE nao foi descoberto");
        memset(bt_link(0),0,0x18e8);
    }

    /* GameSir Nova Lite BT (3537:1041) declarando Joystick 16 botões mantém ordem Android */
    {
        static const uint8_t gs_bt_desc[]={
            0x05,0x01, 0x09,0x04, 0xa1,0x01,
            0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x35,
            0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x04, 0x81,0x02,
            0x09,0x39, 0x15,0x00, 0x25,0x07, 0x75,0x04, 0x95,0x01, 0x81,0x42,
            0x75,0x04, 0x95,0x01, 0x81,0x03,
            0x05,0x09, 0x19,0x01, 0x29,0x10, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x10, 0x81,0x02,
            0xc0
        };
        clear_state();
        uint8_t *l=connect_pad(1,4,0x3537,0x1041,0x82);
        int ok=prepare(l+0x9d0,gs_bt_desc,sizeof gs_bt_desc,0x3537,0x1041);
        EXPECT("bt_scuf_and_gamesir",ok==1,"GameSir Nova Lite BT falhou no setup HID");
        uint8_t pkt[7]={128,128,128,128, 8, 0x09, 0x10}; /* b0=Cross, b3=Square, b12=PS */
        report_bt(0,pkt,sizeof pkt);
        advance(4000);
        EXPECT("bt_scuf_and_gamesir",last_frame[0].buttons==(CROSS|SQUARE|PS),
               "GameSir Nova Lite BT perdeu mapa Android em descritor Joystick");
        drop(0);
        memset(l,0,0x18e8);
    }

    /* GameSir T3 2.02 BT (05ac:061a) com Guide em b15 */
    {
        static const uint8_t t3_desc[]={
            0x05,0x01, 0x09,0x05, 0xa1,0x01,
            0x09,0x30, 0x09,0x31, 0x09,0x32, 0x09,0x35,
            0x15,0x00, 0x26,0xff,0x00, 0x75,0x08, 0x95,0x04, 0x81,0x02,
            0x05,0x09, 0x19,0x01, 0x29,0x10, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x10, 0x81,0x02,
            0xc0
        };
        clear_state();
        uint8_t *l=connect_pad(1,4,0x05ac,0x061a,0x83);
        int ok=prepare(l+0x9d0,t3_desc,sizeof t3_desc,0x05ac,0x061a);
        EXPECT("bt_scuf_and_gamesir",ok==1,"GameSir T3 BT falhou no setup HID");
        uint8_t pkt[6]={128,128,128,128, 0x01, 0x80}; /* b0=Cross, b15=PS */
        report_bt(0,pkt,sizeof pkt);
        advance(4000);
        EXPECT("bt_scuf_and_gamesir",last_frame[0].buttons==(CROSS|PS),
               "GameSir T3 BT nao mapeou b0=Cross e b15=PS");
        drop(0);
        memset(l,0,0x18e8);
    }

    /* Scuf Vantage BT (2e95:7725) -> PROFILE_DS4 */
    {
        int32_t rel=0;
        memcpy(&rel,BASE+0x6646,4);
        const void *(*pfind)(int,int)=(const void *(*)(int,int))(BASE+0x664a+rel);
        EXPECT("bt_scuf_and_gamesir",pfind(0x2e95,0x7725)==BASE+0x2ab00,
               "Scuf Vantage BT (2e95:7725) nao retornou PROFILE_DS4");
    }

    fprintf(stderr,"[PASS] bt_scuf_and_gamesir\n");
}

/* 10. BT interno compartilhado (1286:2059): proteger EP 0x81 (transferencias 40..59)
 *     - Nao armar 0x81 sem controle BT do AnyPad ativo
 *     - Nunca chamar USB_FS_STOP (0x800155c1) em 0x81 em janelas, pausas ou encerramento
 *     - Manter comportamento normal (3.0.1) em dongle BT externo (legacy_shared == 0) */
static void bt_shared_ep81_protection(void)
{
    /* 10a. Sem controle BT (ex.: so controle USB ativo): 0x81 nao e armado */
    clear_state();
    memset(chip+ACTIVE,0,EVENT_READS+DATA_READS);
    *(int *)(chip+0x11748)=EVENT_READS;
    *(int *)(chip+0x1174c)=DATA_READS;
    *(int *)(chip+0x33f78)=64;
    SLOT[0].status=3;
    SLOT[0].handle=61;
    SLOT[0].device=0x31030d;
    forget();
    FN(0x12750,int(*)(void *,int))(chip,0);
    EXPECT("bt_shared_ep81_protection",usb_start_ev==EVENT_READS,
           "eventos 0x82 nao foram armados em hci_usb_poll");
    EXPECT("bt_shared_ep81_protection",usb_start_data==0,
           "EP 0x81 foi armado sem nenhum controle BT ativo no AnyPad");
    int any_data=0;
    for (int i=0; i<DATA_READS; ++i) any_data|=chip[ACTIVE+EVENT_READS+i];
    EXPECT("bt_shared_ep81_protection",!any_data,"ACTIVE[40..59] ficou ligado sem controle BT");

    /* Mesmo chamando bt_arm(0x20eea) diretamente para DATA_ON, 0x81 segue desarmado */
    FN(0x20eea,void(*)(void *,int,int,int,int))(chip,0x1174c,DATA_READS,EVENT_READS,0x44c);
    EXPECT("bt_shared_ep81_protection",usb_start_data==0,
           "bt_arm (0x20eea) armou 0x81 sem controle BT ativo");

    /* 10b. Ao surgir um controle BT do AnyPad, 0x81 e armado normalmente */
    uint8_t *l=bt_link(0);
    *(int *)l=1; *(int *)(l+0x580)=1;
    forget();
    FN(0x12750,int(*)(void *,int))(chip,0);
    EXPECT("bt_shared_ep81_protection",usb_start_data==DATA_READS,
           "EP 0x81 nao foi armado quando um controle BT do AnyPad ficou ativo");

    /* Janela do DualSense (0x281727): para 0x82, mas NUNCA chama USB_FS_STOP em 0x81 */
    forget();
    CHK(FN(0x281727,int(*)(int))(4)==1);
    EXPECT("bt_shared_ep81_protection",usb_stop_ev==EVENT_READS,
           "janela DualSense nao devolveu eventos 0x82 para o PS5");
    EXPECT("bt_shared_ep81_protection",usb_stop_data==0,
           "janela DualSense (0x281727) chamou USB_FS_STOP em 0x81");

    /* Retry de pausa (0x469f): nunca chama USB_FS_STOP em 0x81 */
    forget();
    FN(0x469f,void(*)(void *,int64_t))(chip,now_ms()+1000);
    EXPECT("bt_shared_ep81_protection",usb_stop_data==0,
           "retry de pausa (0x469f) chamou USB_FS_STOP em 0x81");

    /* Sai da janela e desconecta controle BT: transferencias drenadas nao sao rearmadas */
    FN(0x211c7,void(*)(void *,const char *))(chip,"test");
    memset(l,0,0x18e8);
    memset(chip+ACTIVE+EVENT_READS,0,DATA_READS);
    forget();
    FN(0x12750,int(*)(void *,int))(chip,0);
    EXPECT("bt_shared_ep81_protection",usb_start_data==0,
           "EP 0x81 foi rearmado depois que o controle BT desconectou");

    /* Pausa para IDLE (0x212bb) e encerramento (0x111be): nunca USB_FS_STOP em 0x81 */
    memset(chip+ACTIVE,1,EVENT_READS+DATA_READS);
    *(int *)(chip+0x11748)=EVENT_READS;
    *(int *)(chip+0x1174c)=DATA_READS;
    forget();
    FN(0x212bb,void(*)(void *,int,int))(host,0,2);
    EXPECT("bt_shared_ep81_protection",usb_stop_ev==EVENT_READS && usb_stop_data==0,
           "pause enter (0x212bb) chamou USB_FS_STOP em 0x81");
    FN(0x211c7,void(*)(void *,const char *))(chip,"test");

    memset(chip+ACTIVE,1,EVENT_READS+DATA_READS);
    forget();
    FN(0x111be,void(*)(void *))(chip);
    EXPECT("bt_shared_ep81_protection",usb_stop_ev==EVENT_READS && usb_stop_data==0,
           "bt shutdown (0x111be) chamou USB_FS_STOP em 0x81");

    /* 10c. Dongle BT externo (legacy_shared == 0): comportamento 3.0.1 preservado */
    SLOT[0].status=0;
    SLOT[0].handle=0;
    SLOT[0].device=0;
    clear_state();
    VAR(0x99a94,int)=0;
    memset(chip+ACTIVE,0,EVENT_READS+DATA_READS);
    *(int *)(chip+0x11748)=EVENT_READS;
    *(int *)(chip+0x1174c)=DATA_READS;
    *(int *)(chip+0x33f78)=64;
    forget();
    FN(0x12750,int(*)(void *,int))(chip,0);
    EXPECT("bt_shared_ep81_protection",usb_start_data==DATA_READS,
           "dongle BT externo (shared=0) deixou de armar 0x81");
    forget();
    FN(0x111be,void(*)(void *))(chip);
    EXPECT("bt_shared_ep81_protection",usb_stop_data==DATA_READS,
           "dongle BT externo (shared=0) deixou de parar 0x81 no shutdown");

    SLOT[0].status=0;
    SLOT[0].handle=0;
    SLOT[0].device=0;
    fprintf(stderr,"[PASS] bt_shared_ep81_protection\n");
}

/* 11. Janela profile switch (0x281d75, 9 s): desbloqueada para controle USB e scan BLE passivo */
static void feed_klog(const char *src)
{
    char buf[256];
    size_t len=strlen(src);
    CHK(len+2<sizeof buf);
    memcpy(buf,src,len);
    buf[len]='\n'; buf[len+1]=0;
    FN(0x28232f,void(*)(char *,size_t,int))(buf,len,0);
}
static void bt_profile_switch_usb_and_ble_scan(void)
{
    static const char rem_line[]=
        "[Umm] processMbusEvent() event=DEVICE_REMOVED deviceId=0xf0301 deviceType=22 userId=0x139dc8e9(329107689)";
    static const char own_line[]=
        "[Umm] processMbusEvent() event=DEVICE_OWNER_CHANGED deviceId=0x31030d deviceType=22 userId=0x139dc8e9(329107689)";

    /* 11a. Controle USB ativo (0 links BT) + scan BLE passivo ligado (host+0x725c == 1) */
    clear_state();
    save_pad(1,(const uint8_t[]){1,2,3,4,5,11},OTHER_VID,1);
    SLOT[0].status=3;
    SLOT[0].handle=61;
    SLOT[0].device=0x31030d;
    loop(5);
    *(int *)(host+0x725c)=1; /* passive BLE scan */
    FN(0x22083,void(*)(int64_t,int64_t))(0xf0301,now_ms());
    EXPECT("bt_profile_switch_usb_and_ble_scan",MODE==3 && VAR(0xa05c4,int)==4,
           "DualSense off nao entrou em WINDOW (reason=4)");
    int64_t wstart=VAR(0xa05e0,int64_t);
    forget();
    feed_klog(rem_line);
    feed_klog(own_line);
    EXPECT("bt_profile_switch_usb_and_ble_scan",VAR(0xa05c4,int)==9,
           "profile switch (0x281d75) bloqueado com controle USB + scan BLE passivo");
    EXPECT("bt_profile_switch_usb_and_ble_scan",VAR(0xa0430,int64_t)-wstart>=9000,
           "janela profile switch nao estendeu para 9000 ms");
    EXPECT("bt_profile_switch_usb_and_ble_scan",*(int *)(host+0x725c)==1,
           "estado de scan BLE passivo do host nao foi preservado");
    EXPECT("bt_profile_switch_usb_and_ble_scan",sents==0,
           "enviou comando HCI durante a janela do DualSense");
    loop(2000);
    EXPECT("bt_profile_switch_usb_and_ble_scan",MODE==3 && asked(0x0c1a)==1,
           "janela de 9 s encerrou cedo ou nao reativou Page Scan (0x0c1a) com controle USB");
    loop(6500);
    EXPECT("bt_profile_switch_usb_and_ble_scan",MODE==3,
           "janela de 9 s nao sustentou ate 8.5 s com controle USB");
    loop(1000);
    EXPECT("bt_profile_switch_usb_and_ble_scan",MODE!=3,
           "janela de 9 s nao encerrou apos 9.5 s");
    SLOT[0].status=0;
    SLOT[0].handle=0;
    SLOT[0].device=0;

    /* 11b. Controle BT classico (Switch Pro) ativo + scan BLE passivo -> janela 9 s e volta limpa */
    clear_state();
    save_pad(1,(const uint8_t[]){1,2,3,4,5,11},OTHER_VID,1);
    uint8_t *l=connect_pad(0,3,0x057e,0x2009,0x44);
    SLOT[0].status=3;
    SLOT[0].handle=61;
    SLOT[0].device=0x31030d;
    loop(5);
    *(int *)(host+0x725c)=1;
    /* Simula fluxo ativo recente em 0x99ac0 para 0x28195d reconhecer entrada classica */
    *(int64_t *)(BASE+0x99ac0+0xc10)=now_ms()*1000;
    *(int *)(BASE+0x99ac0+0xc40)=60;
    *(int *)(BASE+0x99ac0+0xc50)=120;
    FN(0x22083,void(*)(int64_t,int64_t))(0xf0301,now_ms());
    wstart=VAR(0xa05e0,int64_t);
    forget();
    feed_klog(rem_line);
    feed_klog(own_line);
    EXPECT("bt_profile_switch_usb_and_ble_scan",
           VAR(0xa05c4,int)==9 && VAR(0xa0430,int64_t)-wstart>=9000,
           "profile switch BT classico + scan BLE passivo nao ativou janela 9 s");
    loop(2000);
    EXPECT("bt_profile_switch_usb_and_ble_scan",MODE==3 && asked(0x0c1a)==1,
           "janela 9 s BT classico + scan BLE nao sustentou ou nao reativou Page Scan");
    loop(6500);
    EXPECT("bt_profile_switch_usb_and_ble_scan",MODE==3,
           "janela 9 s BT classico + scan BLE nao sustentou ate 8.5 s");
    loop(1000);
    EXPECT("bt_profile_switch_usb_and_ble_scan",MODE==0,
           "apos janela de 9 s com BLE salvo nao voltou limpo para MODE=0");
    drop(0);
    memset(l,0,0x18e8);

    /* 11c. Busca manual do dono (SEARCH_UNTIL > now) continua com prioridade */
    clear_state();
    save_pad(1,(const uint8_t[]){1,2,3,4,5,11},OTHER_VID,1);
    SLOT[0].status=3;
    SLOT[0].handle=61;
    SLOT[0].device=0x31030d;
    loop(5);
    *(int *)(host+0x725c)=1;
    FN(0x22083,void(*)(int64_t,int64_t))(0xf0301,now_ms());
    *(int64_t *)(host+0x73f8)=now_ms()+60000;
    feed_klog(rem_line);
    feed_klog(own_line);
    EXPECT("bt_profile_switch_usb_and_ble_scan",VAR(0xa05c4,int)!=9,
           "busca manual do dono foi bloqueada pelo profile switch");
    SLOT[0].status=0;
    SLOT[0].handle=0;
    SLOT[0].device=0;

    fprintf(stderr,"[PASS] bt_profile_switch_usb_and_ble_scan\n");
}

/* 12. Giroscópio BT: DS4 pede GET_FEATURE 0x05 já na 1ª tentativa (antes de FULL=1)
 *     e DualSense BT (PROFILE_DS5) pede e aplica calibração de fábrica 0x05 (CRC-32). */
static void bt_ds4_and_ds5_cal_request(void)
{
    /* 12a. DS4 BT: tenta 0x05 já na primeira tentativa antes do controle virar FULL=1 */
    clear_state();
    uint8_t *l=connect_pad(0,0,0x054c,0x09cc,0x46);
    *(int *)(l+0x11d0)=*(int *)(l+0x11d4)=*(int *)(l+0x11d8)=*(int *)(l+0x11dc)=0;
    *(int64_t *)(l+0x11e8)=0;
    forget();
    loop(200);
    *(int *)(l+0x11dc)=1; /* DS4 real entra em modo 0x11 logo na 1ª tentativa */
    int asked05=0, asked02=0;
    for (int i=0; i<datas; ++i) {
        if (data[i].op==0x51 && data[i].n==2 && data[i].d[0]==0x43) {
            if (data[i].d[1]==0x05) ++asked05;
            if (data[i].d[1]==0x02) ++asked02;
        }
    }
    EXPECT("bt_ds4_and_ds5_cal_request",asked05>=1 && asked02>=1,
           "DS4 BT nao pediu GET_FEATURE 0x05 (calibracao BT) na 1a tentativa antes de FULL=1");
    drop(0);
    memset(l,0,0x18e8);

    /* 12b. Controle em protocolo DS5 BT (PROFILE_DS5; 054c:0ce6/0df2 ficam nativos no PS5):
     *      pede GET_FEATURE 0x05 e aplica calibração de fábrica 0x05 com CRC-32. */
    clear_state();
    l=connect_pad(0,1,0x054c,0x0e5f,0x47);
    *(int *)(l+0x524)=0x42; /* CONTROL local CID */
    *(int *)(l+0x554)=0x43; /* INTERRUPT local CID */
    *(int *)(l+0x11d0)=*(int *)(l+0x11d4)=*(int *)(l+0x11d8)=*(int *)(l+0x11dc)=0;
    *(int64_t *)(l+0x11e8)=0;
    forget();
    loop(200);
    asked05=0;
    for (int i=0; i<datas; ++i)
        if (data[i].op==0x51 && data[i].n==2 && data[i].d[0]==0x43 && data[i].d[1]==0x05) ++asked05;
    EXPECT("bt_ds4_and_ds5_cal_request",asked05>=1,
           "DualSense BT (PROFILE_DS5) nao pediu GET_FEATURE 0x05 no canal de controle");

    /* Monta 0xa3 0x05 do DualSense (41 bytes com pares hi/lo intercalados + CRC-32) */
    uint8_t l2[42]={0xa3, 0x05};
    int16_t bias[3]={140,-110,95};
    int16_t hi[3]={9140,8890,9095}, lo[3]={-8860,-9110,-8905};
    for (int i=0; i<3; ++i) {
        memcpy(l2+2+2*i,&bias[i],2);
        memcpy(l2+8+4*i,&hi[i],2);   /* DualSense: pares intercalados */
        memcpy(l2+10+4*i,&lo[i],2);
        int16_t ap=8192, am=-8192;
        memcpy(l2+24+4*i,&ap,2);
        memcpy(l2+26+4*i,&am,2);
    }
    int16_t sp=540;
    memcpy(l2+20,&sp,2); memcpy(l2+22,&sp,2);
    uint32_t crc=ds4_crc32(0xa3,l2+1,37);
    memcpy(l2+38,&crc,4);

    /* Entrega fragmentada em 2 pacotes ACL */
    uint8_t f1[4+4+23]={0x47,0x20,27,0, 42,0, 0x42,0};
    memcpy(f1+8,l2,23);
    uint8_t f2[4+19]={0x47,0x10,19,0};
    memcpy(f2+4,l2+23,19);
    memcpy(dinbox[din_tail%COUNT(dinbox)].d,f1,sizeof f1);
    dinbox[din_tail++%COUNT(dinbox)].n=sizeof f1;
    memcpy(dinbox[din_tail%COUNT(dinbox)].d,f2,sizeof f2);
    dinbox[din_tail++%COUNT(dinbox)].n=sizeof f2;
    loop(10);

    /* Relatório DualSense BT 0x31 em repouso (gyro em d[17..22], accel em d[23..28]) */
    uint8_t rep[78]={0x31,0x02, 128,128,128,128, 0,0, 0, 8,0,0};
    int16_t ay=8192;
    memcpy(rep+17,&bias[0],2); memcpy(rep+19,&bias[1],2); memcpy(rep+21,&bias[2],2);
    memcpy(rep+25,&ay,2);
    report_bt(0,rep,sizeof rep);
    advance(5000);
    float err=fabsf(last_frame[0].motion.rad[0])+fabsf(last_frame[0].motion.rad[1])+fabsf(last_frame[0].motion.rad[2]);
    EXPECT("bt_ds4_and_ds5_cal_request",err<0.005f,
           "DualSense BT nao aplicou calibracao de fabrica 0x05 do canal de controle");
    drop(0);
    memset(l,0,0x18e8);
    fprintf(stderr,"[PASS] bt_ds4_and_ds5_cal_request\n");
}

/* 13. Xbox BLE + DS4 BT:
 *  - 13a: Xbox Series BLE salvo com evento 0x08 (Encryption Change) perdido/roubado
 *         pelo PS5 -> ap_le_step reenvia 0x2019 após ~1,1s e 0x30 (Key Refresh)
 *         recupera ENCRYPTED=1 sem desconectar após 4s; se em modo busca (parear)
 *         e a chave morreu, cai para pareamento SMP novo após 2 tentativas.
 *  - 13b: Xbox BLE travado em !CONNECTED (LE_Connection_Complete perdido) cancela
 *         0x200e em ~3s em vez de travar por 8s.
 *  - 13c: DS4 BT envia só 0x43 0x05 no t=0 (sem colidir com 0x02 no mesmo ms);
 *         se FULL=1 chega antes de 120ms, nunca manda 0x02. */
static void bt_xbox_ble_and_ds4_reliability(void)
{
    /* 13a-1: Xbox BLE reconectando com evento 0x08 roubado pelo PS5 */
    clear_state();
    static const uint8_t xbox_addr[6]={0x11,0x22,0x33,0x44,0x55,0x66};
    /* Salva bond BLE Xbox Series (045e:0b13) em host+0x238 (SAVED_SIZE=0x3a) */
    uint8_t *b=host+0x238;
    memcpy(b,xbox_addr,6);
    memset(b+6,0xaa,16); /* LTK */
    b[0x18]=0x5e; b[0x19]=0x04; b[0x1a]=0x13; b[0x1b]=0x0b;
    b[0x1c]=1; /* LE */
    b[0x1d]=0; /* public addr */
    *(int *)(host+0x5d8)=1;

    uint8_t *l=bt_link(0);
    *(int *)l=1;
    memcpy(l+4,xbox_addr,6);
    *(int *)(l+0xc)=1;       /* CONNECTED */
    *(int *)(l+0x10)=0x0048; /* HANDLE */
    *(int64_t *)(l+0x18)=bench_us/1000;
    *(int64_t *)(l+0x20)=bench_us/1000;
    *(int *)(l+0x11f0)=1;    /* LOW_ENERGY */
    *(int *)(l+0x1300)=1;    /* KNOWN */
    forget();
    loop(50);
    EXPECT("bt_xbox_ble_and_ds4_reliability",asked(0x2019)==1,
           "Xbox BLE salvo nao enviou 0x2019 inicial");
    /* Simula 0x08 perdido pelo PS5: espera 1200ms -> deve reenviar 0x2019 */
    loop(1200);
    EXPECT("bt_xbox_ble_and_ds4_reliability",asked(0x2019)>=2,
           "Xbox BLE com evento 0x08 perdido nao reenviou 0x2019 antes do timeout de 4s");
    /* Chip responde 0x30 (Encryption Key Refresh Complete, status=0, handle=0x0048) */
    uint8_t kr[]={0x30,3, 0x00, 0x48,0x00};
    arrives(kr,sizeof kr);
    loop(20);
    EXPECT("bt_xbox_ble_and_ds4_reliability",*(int *)(l+0x34)==1 && !*(int *)(l+0x584),
           "Xbox BLE nao recuperou ENCRYPTED=1 via Key Refresh 0x30");
    memset(l,0,0x18e8);

    /* 13a-2: Xbox BLE em modo parear (SEARCH_UNTIL ativo) com chave antiga morta
     * -> após 2 tentativas silenciosas, limpa KNOWN e inicia SMP Pairing Request */
    clear_state();
    b=host+0x238;
    memcpy(b,xbox_addr,6);
    memset(b+6,0xbb,16);
    b[0x18]=0x5e; b[0x19]=0x04; b[0x1a]=0x13; b[0x1b]=0x0b;
    b[0x1c]=1; b[0x1d]=0;
    *(int *)(host+0x5d8)=1;
    *(int64_t *)(host+0x73f8)=bench_us/1000+60000; /* busca ativa */
    l=bt_link(0);
    *(int *)l=1;
    memcpy(l+4,xbox_addr,6);
    *(int *)(l+0xc)=1;
    *(int *)(l+0x10)=0x0049;
    *(int64_t *)(l+0x18)=bench_us/1000;
    *(int64_t *)(l+0x20)=bench_us/1000;
    *(int *)(l+0x11f0)=1;
    *(int *)(l+0x1300)=1;
    forget();
    loop(3500);
    int smp_req=0;
    for (int i=0; i<datas; ++i)
        if (data[i].op==6 && data[i].n>=7 && data[i].d[0]==1) ++smp_req;
    EXPECT("bt_xbox_ble_and_ds4_reliability",!*(int *)(l+0x1300) && smp_req>=1,
           "Xbox BLE com chave morta durante busca nao caiu para pareamento SMP novo");
    memset(l,0,0x18e8);

    /* 13b: Xbox BLE travado em !CONNECTED (LE_Connection_Complete perdido)
     * cancela 0x200e em ~3s em vez de travar 8s */
    clear_state();
    l=bt_link(0);
    *(int *)l=1;
    memcpy(l+4,xbox_addr,6);
    *(int *)(l+0xc)=0;       /* !CONNECTED */
    *(int64_t *)(l+0x18)=bench_us/1000;
    *(int *)(l+0x11f0)=1;    /* LOW_ENERGY */
    forget();
    loop(3200);
    EXPECT("bt_xbox_ble_and_ds4_reliability",asked(0x200e)>=1 && !*(int *)l,
           "Xbox BLE travado em !CONNECTED nao cancelou 0x200e em ~3s");

    /* 13c: DS4 BT envia só 0x43 0x05 no t=0 (sem 0x02 simultâneo no canal HIDP);
     * se FULL=1 chega antes de 120ms, nunca manda 0x02. */
    clear_state();
    l=connect_pad(0,0,0x054c,0x09cc,0x4a);
    *(int *)(l+0x11d0)=*(int *)(l+0x11d4)=*(int *)(l+0x11d8)=*(int *)(l+0x11dc)=0;
    *(int64_t *)(l+0x11e8)=0;
    forget();
    loop(20);
    int ask5=0, ask2=0;
    for (int i=0; i<datas; ++i) {
        if (data[i].op==0x51 && data[i].n==2 && data[i].d[0]==0x43) {
            if (data[i].d[1]==0x05) ++ask5;
            if (data[i].d[1]==0x02) ++ask2;
        }
    }
    EXPECT("bt_xbox_ble_and_ds4_reliability",ask5==1 && ask2==0,
           "DS4 BT colidiu enviando 0x05 e 0x02 juntos no mesmo ms no canal de controle");
    *(int *)(l+0x11dc)=1; /* FULL=1 chegou antes de 120ms */
    loop(200);
    ask2=0;
    for (int i=0; i<datas; ++i)
        if (data[i].op==0x51 && data[i].n==2 && data[i].d[0]==0x43 && data[i].d[1]==0x02) ++ask2;
    EXPECT("bt_xbox_ble_and_ds4_reliability",ask2==0,
           "DS4 BT enviou 0x02 mesmo depois de FULL=1 chegar");
    drop(0);
    memset(l,0,0x18e8);
    fprintf(stderr,"[PASS] bt_xbox_ble_and_ds4_reliability\n");
}

/* 14. Correções do teste real no PS5 13.60 (KNUP PS4/Switch + latência):
 *  - 14a: Com apenas DS4 salvo (0 BLE), não entra em IDLE ao desconectar;
 *         mantém leituras de evento abertas para o KNUP reconectar no Home.
 *  - 14b: Em modo DS4_ONLY (1), ap_bt_stats limita ioctl USB_GET_DEV_STATS
 *         a 125 Hz (8 ms) em vez de 1000 Hz.
 *  - 14c: Switch Pro com SPI 0x6020 corrompida (distorce 1g -> ~1.9g) descarta
 *         automaticamente a calibração de fábrica após 16 pacotes e volta ao raw.
 *  - 14d: Calibração de centro analógico /api/stickcenter (.ctr) corrige
 *         DS4 deslocado (132,159 -> 128,128), mantém 0..255, rejeita movimento,
 *         persiste ao reconectar e zera em do=reset. */
static void bt_knup_ps4_switch_stick_and_latency(void)
{
    /* 14a: DS4 salvo (0 BLE) mantém MODE==0 (não IDLE) e aceita reconexão */
    clear_state();
    static const uint8_t knup_mac[6]={0x02,0x00,0x00,0x00,0x00,0x4b};
    save_pad(0,knup_mac,0x054c,0x09cc);
    forget();
    loop(400);
    EXPECT("bt_knup_ps4_switch_stick_and_latency",MODE==0 && usb_stop_ev==0,
           "com DS4 salvo entrou em IDLE e soltou as 40 leituras de evento");
    uint8_t conn_req[]={0x04,0x0a, 0x02,0x00,0x00,0x00,0x00,0x4b, 0x08,0x25,0x00, 0x01};
    arrives(conn_req,sizeof conn_req);
    loop(20);
    EXPECT("bt_knup_ps4_switch_stick_and_latency",asked(0x0409)==1,
           "KNUP DS4 salvo nao foi aceito imediatamente ao religar no Home");
    memset(bt_link(0),0,0x18e8);

    /* Sem nenhum controle salvo (SAVED_COUNT==0), IDLE continua permitido */
    clear_state();
    EXPECT("bt_knup_ps4_switch_stick_and_latency",
           FN(VA_ap_bt_idle_ok,int(*)(const uint8_t *))(host)==1,
           "ap_bt_idle_ok nao permitiu IDLE quando SAVED_COUNT==0");

    /* 14b: Throttling de USB_GET_DEV_STATS (8 ms) em DS4_ONLY */
    clear_state();
    save_pad(0,knup_mac,0x054c,0x09cc);
    uint8_t *l=connect_pad(0,0,0x054c,0x09cc,0x4c);
    loop(50);
    MODE=1;
    forget();
    loop(100);
    EXPECT("bt_knup_ps4_switch_stick_and_latency",usb_stats_calls>=10 && usb_stats_calls<=20,
           "ap_bt_stats nao limitou ioctl USB_GET_DEV_STATS para ~125 Hz (8 ms)");
    drop(0);
    memset(l,0,0x18e8);

    /* 14c: Switch Pro com calibração de fábrica corrompida em tempo real */
    clear_state();
    l=connect_pad(0,3,0x057e,0x2009,0x4d);
    uint8_t scal[64]={0};
    scal[0]=0x21; scal[1]=1; scal[13]=0x90; scal[14]=0x10;
    scal[15]=0x20; scal[16]=0x60; scal[19]=24;
    /* Passa limites estáticos (ao=-1400, adiv=12100), mas transforma 1.0g em ~1.93g */
    int16_t ao[3]={-1400,-1400,-1400}, ac[3]={10700,10700,10700};
    int16_t go[3]={0,0,0}, gc[3]={13371,13371,13371};
    memcpy(scal+20,ao,6); memcpy(scal+26,ac,6);
    memcpy(scal+32,go,6); memcpy(scal+38,gc,6);
    report_bt(0,scal,sizeof scal);
    advance(5000);
    EXPECT("bt_knup_ps4_switch_stick_and_latency",PROFILE[0].factory.source==SOURCE_SWITCH,
           "fabrica Switch de teste nao carregou antes da checagem em tempo real");
    uint8_t spkt[49]={0x30,0};
    for (int p=1; p<=20; ++p) {
        spkt[1]=(uint8_t)((p*3)&255);
        for (int k=0; k<3; ++k) {
            uint8_t *v=spkt+13+k*12;
            int16_t ax=0,ay=0,az=4096,gx=0,gy=0,gz=0;
            memcpy(v+0,&ax,2); memcpy(v+2,&ay,2); memcpy(v+4,&az,2);
            memcpy(v+6,&gx,2); memcpy(v+8,&gy,2); memcpy(v+10,&gz,2);
        }
        report_bt(0,spkt,sizeof spkt);
        advance(15000);
    }
    EXPECT("bt_knup_ps4_switch_stick_and_latency",PROFILE[0].factory.source==0,
           "calibração Switch corrompida (1g -> 1.93g) nao foi descartada automaticamente");
    EXPECT("bt_knup_ps4_switch_stick_and_latency",fabsf(last_frame[0].motion.g[1]-1.f)<0.05f,
           "gravidade Switch nao voltou a ~1.0g apos descartar fabrica corrompida");
    drop(0);
    memset(l,0,0x18e8);

    /* 14d: Centralização persistente de analógicos (.ctr) no DS4 */
    clear_state();
    VAR(0x9ccc0,int)=0; VAR(0x9ccc4,int)=0; VAR(0x9ccc8,int)=100;
    VAR(0x9cccc,int)=0; VAR(0x9ccd0,int)=0; VAR(0x9ccd4,int)=100;
    l=connect_pad(0,0,0x054c,0x09cc,0x4e);
    uint8_t rep[78]={0x11,0xc0,0, 132,159,128,128, 8,0,0,0,0};
    report_bt(0,rep,sizeof rep);
    advance(5000);
    EXPECT("bt_knup_ps4_switch_stick_and_latency",
           last_frame[0].lx==132 && last_frame[0].ly==159,
           "DS4 bruto nao mostrou deslocamento 132,159 antes de centralizar");
    const char *j=call_api(1,"/api/stickcenter?slot=0&do=set");
    EXPECT("bt_knup_ps4_switch_stick_and_latency",
           strstr(j,"\"ok\":1") && strstr(j,"\"off\":[4,31,0,0]"),
           "POST /api/stickcenter do=set nao salvou offset [4,31,0,0]");
    report_bt(0,rep,sizeof rep);
    advance(5000);
    EXPECT("bt_knup_ps4_switch_stick_and_latency",
           last_frame[0].lx==128 && last_frame[0].ly==128,
           "DS4 centralizado nao entregou 128,128 em repouso");
    rep[3]=0; rep[4]=0;
    report_bt(0,rep,sizeof rep);
    advance(5000);
    EXPECT("bt_knup_ps4_switch_stick_and_latency",
           last_frame[0].lx==0 && last_frame[0].ly==0,
           "DS4 centralizado perdeu extremo minimo 0,0");
    rep[3]=255; rep[4]=255;
    report_bt(0,rep,sizeof rep);
    advance(5000);
    EXPECT("bt_knup_ps4_switch_stick_and_latency",
           last_frame[0].lx==255 && last_frame[0].ly==255,
           "DS4 centralizado perdeu extremo maximo 255,255");
    /* Rejeita salvar com analógico inclinado (> 48) */
    rep[3]=200; rep[4]=128;
    report_bt(0,rep,sizeof rep);
    advance(5000);
    j=call_api(1,"/api/stickcenter?slot=0&do=set");
    EXPECT("bt_knup_ps4_switch_stick_and_latency",
           strstr(j,"\"error\":\"moved\"") && PROFILE[0].stick_off[0]==4 && PROFILE[0].stick_off[1]==31,
           "stickcenter aceitou salvar com analogico fora do repouso");
    /* Persiste em .ctr ao reconectar */
    drop(0);
    memset(l,0,0x18e8);
    l=connect_pad(0,0,0x054c,0x09cc,0x4f);
    EXPECT("bt_knup_ps4_switch_stick_and_latency",
           PROFILE[0].stick_off[0]==4 && PROFILE[0].stick_off[1]==31,
           "centro salvo em .ctr nao recarregou ao reconectar o DS4");
    j=call_api(1,"/api/stickcenter?slot=0&do=reset");
    EXPECT("bt_knup_ps4_switch_stick_and_latency",
           strstr(j,"\"ok\":1") && strstr(j,"\"off\":[0,0,0,0]"),
           "POST /api/stickcenter do=reset nao zerou o centro");
    rep[3]=132; rep[4]=159;
    report_bt(0,rep,sizeof rep);
    advance(5000);
    EXPECT("bt_knup_ps4_switch_stick_and_latency",
           last_frame[0].lx==132 && last_frame[0].ly==159,
           "apos reset o DS4 nao voltou aos eixos brutos");
    drop(0);
    memset(l,0,0x18e8);
    fprintf(stderr,"[PASS] bt_knup_ps4_switch_stick_and_latency\n");
}

int main(int argc,char **argv)
{
    CHK(argc>=2);
    mount_elf(1,argv[1]);
    transport[4]=BASE+VA_ap_data;
    CHK(mprotect(BASE,0x24000,PROT_READ|PROT_WRITE)==0);
    jump(0x13fe0,(void *)nothing);
    jump(0x230bb,(void *)nothing);
    jump(0x21d09,(void *)chip_read_data);
    CHK(mprotect(BASE,0x24000,PROT_READ|PROT_EXEC)==0);
    ble_expanded_discovery();
    ble_smp_sc_to_legacy_fallback();
    bt_hid_report_size_over_32();
    bt_switch_spi_cal();
    bt_queue_probe_suppressed();
    bt_expanded_profiles();
    bt_ds4_factory_cal();
    bt_switch_stick_cal();
    bt_scuf_and_gamesir();
    bt_shared_ep81_protection();
    bt_profile_switch_usb_and_ble_scan();
    bt_ds4_and_ds5_cal_request();
    bt_xbox_ble_and_ds4_reliability();
    bt_knup_ps4_switch_stick_and_latency();
    unmount_elf();
    if (failures) {
        fprintf(stderr,"compat_bt: %d falha(s)\n",failures);
        return 1;
    }
    printf("OK %lu verificações de compatibilidade BT/BLE (3.2.4)\n",verify_count);
    return 0;
}

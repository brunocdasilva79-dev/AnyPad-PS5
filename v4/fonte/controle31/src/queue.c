/* SPDX-License-Identifier: GPL-3.0-or-later
 * A fila do chip Bluetooth. O AnyPad deixa 40 leituras de eventos e 20 de dados
 * esperando, e o PS5 deixa a dele na mesma fila. Cada pacote do chip vai para a
 * leitura que está na frente. Ao começar a ler, a do PS5 já estava lá. Depois,
 * a cada volta das nossas, um pacote vai para ele.
 *
 * Nos registros do console, isso tirou a primeira resposta ao abrir (1 s a mais)
 * e o primeiro pacote de um BLE novo (o primeiro pareamento sempre falhava).
 */
#include "links.h"
#include "radio.h"

enum { EVENT_READS=40, DATA_READS=20 };
typedef struct {
    int reads;            /* quantas leituras são nossas */
    int ahead;            /* quantas estão na frente da do PS5. Zero: a vez é dele */
    int at, since;        /* posição ao perguntar e pacotes desde então */
    int back;             /* perguntas na vez dele cuja resposta voltou */
    int64_t sent;         /* hora da pergunta que gasta a vez dele, ou zero */
    uint8_t answered, off, away;
} Line;
static Line events, reports;

static void restart(Line *q, int reads) { *q=(Line){.reads=reads}; }
static void arrived(Line *q, int answer)
{
    if (q->back<2) {
        if (!q->ahead) q->ahead=q->reads;  /* o PS5 já levou o dele */
        --q->ahead;
    }
    ++q->since;
    if (answer) q->answered=1;
}
/* Perguntar algo na vez do PS5 faz a resposta ir para ele, e não um pacote que
 * importa. */
static void asked(Line *q, int64_t now)
{
    q->at=q->ahead;
    q->since=q->answered=0;
    q->sent=now;
}
/* Falso enquanto ainda se espera a resposta. */
static int settled(Line *q, int wait, int64_t now)
{
    if (!q->sent) return 1;
    if (q->answered) {
        /* Na vez dele a resposta voltou: outro pacote foi no lugar dela, e
         * arrived já contou assim. Duas vezes seguidas, a conta está errada, e
         * só uma resposta que não volta diz a posição de novo. */
        if (!q->at && ++q->back>1) q->ahead=0;
        if (q->back>3*q->reads) q->off=1;  /* o PS5 não está lendo aqui */
    } else {
        if (now-q->sent<wait) return 0;
        /* A resposta foi para ele. Com a conta certa, arrived já seguiu daí. */
        int sure=!q->at && q->back<2, whole=q->since>=q->reads;
        if (!q->since) q->ahead=q->reads;
        else if (!sure) q->ahead=whole ? 0 : q->reads-q->since;
        q->back=!sure && whole ? 2 : 0;
    }
    q->sent=0;
    return 1;
}

/* ---- Eventos ---- */

/* Ler o endereço do chip não muda nada nele, e a 3.0.1 já manda esse comando
 * quando devolve a fila ao console. */
enum { HARMLESS=0x1009 };
static int64_t key_asked[PLAYERS], key_made[PLAYERS];
static void note_time(int64_t *when, const uint8_t *address, int64_t now)
{
    const uint8_t *l=legacy_host ? legacy_link_by_addr(legacy_host,address) : NULL;
    if (l) when[(l-link_at(legacy_host,0))/LINK_SIZE]=now;
}
/* A 3.0.1 não olha quando o chip recusa aceitar, autenticar, cifrar ou a chave, e
 * o registro não dizia nada. */
static void refused(int command, int reason)
{
    static const uint16_t watched[]={0x409,0x40b,0x411,0x413};
    for (unsigned i=0; reason && i<sizeof watched/sizeof *watched; ++i)
        if (command==watched[i])
            legacy_log("bt: the chip refused command %04x (status %02x)",command,reason);
}

/* Cada leitura de evento que termina. */
void ap_event(void *stream, const uint8_t *d, int n, int64_t now, const void *done, void *usb)
{
    enum { COMPLETE=0x0e, STATUS=0x0f, KEY_REQUEST=0x17, NEW_KEY=0x18, FINISHED=0x340c0 };
    static int last;
    int finished=word(usb,FINISHED);
    if (!events.reads || finished<last) {
        /* Bluetooth aberto agora: a leitura do PS5 já estava na frente. */
        restart(&events,EVENT_READS);
        restart(&reports,DATA_READS);
    }
    last=finished;
    arrived(&events,n>=6 && d[0]==COMPLETE && d[3]==(HARMLESS&255) && d[4]==HARMLESS>>8);
    if (n>=6 && d[0]==COMPLETE) refused(d[3]|d[4]<<8,d[5]);
    if (n>=6 && d[0]==STATUS) refused(d[4]|d[5]<<8,d[2]);
    if (n>=8 && d[0]==KEY_REQUEST) note_time(key_asked,d+2,now);
    if (n>=8 && d[0]==NEW_KEY) note_time(key_made,d+2,now);
    legacy_event(stream,d,n,now,done,usb);
}

/* Sem nenhum controle ligado, a vez do PS5 passa com folga, e uma conexão
 * inteira cabe antes da próxima. Com algum ligado, só quando ela chega. */
static int margin(uint8_t *host)
{
    enum { SETUP=17 };              /* avisos de uma conexão, do pedido à cifra */
    for (int s=0; s<PLAYERS; ++s) if (word(link_at(host,s),0)) return 0;
    return SETUP;
}
static void pass_event(uint8_t *host, const uint8_t *usb, int64_t now)
{
    enum { ACTIVE=0x11708, EVENTS_ON=0x11748, ANSWER=60 };
    if (!legacy_shared || legacy_mode || legacy_pause_end || word(usb,EVENTS_ON)!=EVENT_READS) {
        events.away=1;
        return;
    }
    if (events.away) {
        /* As leituras entram na fila na passada seguinte do laço. */
        if (!usb[ACTIVE]) return;
        restart(&events,EVENT_READS);
    }
    if (!settled(&events,ANSWER,now) || events.off || events.ahead>margin(host)) return;
    asked(&events,now);
    legacy_send_cmd(host,HARMLESS,NULL,0);
}

/* ---- Relatórios ---- */

/* Muitos controles só avisam quando algo muda. Se o PS5 levar o aviso de que o
 * botão soltou, o botão fica preso. Quando a vez é dele e os controles se calam,
 * uma pergunta que todos respondem gasta essa vez. Se a resposta chegar aqui, o
 * PS5 tinha levado um relatório, e volta a valer a regra da 3.0.1: soltar tudo
 * depois de 250 ms de silêncio. */
enum { SIGNAL=1, ATTRIBUTES=4, ECHO=8, LIST_SERVICES=0x10 };
static uint8_t missing[PLAYERS];
static int64_t last_data;
static int asked_pad;

int queue_missing(int s) { return missing[s]; }
static int only_changes(const uint8_t *l)
{
    return word(l,0) && word(l,READY) && !word(l,CLOSING) && !always_sends(l);
}

/* Cada pacote de dados, antes de a 3.0.1 ler. */
int ap_data(void *usb, uint8_t *d, int size)
{
    enum { REFUSED=1 };
    for (;;) {
        int n=legacy_data(usb,d,size);
        if (n<=0) return n;
        last_data=legacy_ms();
        int handle=n>=9 ? (d[0]|d[1]<<8)&0xfff : -1, channel=n>=9 ? d[6]|d[7]<<8 : 0;
        int answer=reports.sent && handle==asked_pad &&
            ((channel==SIGNAL && d[8]==ECHO+1) ||
             (channel==ATTRIBUTES && (d[8]==LIST_SERVICES+1 || (d[8]==REFUSED && d[9]==LIST_SERVICES))));
        arrived(&reports,answer);
        /* A resposta da nossa própria sonda não deve vazar para le_on_frame/l2_on_sig. */
        if (answer) continue;
        radio_bt_acl(d,n);
        for (int s=0; s<PLAYERS && legacy_host; ++s)
            if (word(link_at(legacy_host,s),HANDLE)==handle) missing[s]=0;
        return n;
    }
}
static int ask_pad(uint8_t *host, uint8_t *l)
{
    if (word(l,LOW_ENERGY)) {
        static const uint8_t list[7]={LIST_SERVICES,1,0,0xff,0xff,0,0x28};
        return !word(l,ASKING) && legacy_l2_send(host,l,ATTRIBUTES,list,sizeof list);
    }
    uint8_t *id=host+LAST_REQUEST;
    if (!++*id) *id=1;
    const uint8_t echo[4]={ECHO,*id};
    return legacy_l2_send(host,l,SIGNAL,echo,sizeof echo);
}
static int data_armed(const uint8_t *usb)
{
    enum { ACTIVE=0x11708 };
    for (int i=0; i<DATA_READS; ++i)
        if (usb[ACTIVE+EVENT_READS+i]) return 1;
    return 0;
}
void queue_data_armed(void) { restart(&reports,DATA_READS); }

static void pass_report(uint8_t *host, const uint8_t *usb, int64_t now)
{
    enum { DATA_ON=0x1174c, CALM=30, ANSWER=600 };
    if (word(usb,DATA_ON)!=DATA_READS || (legacy_shared && !data_armed(usb))) {
        reports.away=1;
        return;
    }
    if (reports.away || !reports.reads) restart(&reports,DATA_READS);
    /* A resposta voltou, e nenhum relatório veio depois do que se perdeu. */
    int lost=reports.sent && reports.answered && !reports.at && reports.back<2 && reports.since==1;
    if (!settled(&reports,ANSWER,now)) return;
    for (int s=0; s<PLAYERS; ++s) missing[s]=only_changes(link_at(host,s)) && (missing[s] || lost);
    if (reports.off || reports.ahead || now-last_data<CALM) return;
    for (int s=0; s<PLAYERS; ++s) {
        uint8_t *l=link_at(host,s);
        if (!only_changes(l)) continue;
        if (!ask_pad(host,l)) return;
        asked_pad=word(l,HANDLE);
        asked(&reports,now);
        return;
    }
}

/* ---- Conexão que parou no meio ---- */

static const uint8_t *saved_key(const uint8_t *host, const uint8_t *address)
{
    for (int i=0; i<word(host,SAVED_COUNT); ++i) {
        const uint8_t *p=host+SAVED+i*SAVED_SIZE;
        if (same(p,address)) return p+6;
    }
    return NULL;
}
/* Repetir logo o que a 3.0.1 só repetiria depois de 5 s. */
static void again(uint8_t *l, int tries, int time, int64_t now)
{
    enum { LAST_TRY=3, SOON=2500, BASE_WAIT=5000 };
    int n=word(l,tries);
    if (n>0 && n<LAST_TRY && now-*clock_at(l,time)>=SOON) *clock_at(l,time)=now-BASE_WAIT;
}
/* Um evento ainda pode se perder. Com a chave salva, a conexão normal leva
 * menos de um segundo, e esperar 30 s só faz a pessoa desistir. */
static void unstick(uint8_t *host, int s, int64_t now)
{
    enum { GIVE_KEY=0x40b, KEY_WAIT=1200, NO_LINK=6000, KNOWN_PAD=9000, NEW_PAD=16000,
           BASE_NO_LINK=20001, BASE_SETUP=30001 };
    static int64_t given[PLAYERS];
    uint8_t *l=link_at(host,s);
    if (!word(l,0) || word(l,LOW_ENERGY) || word(l,CLOSING) || word(l,READY)) return;
    if (!word(l,CONNECTED)) {
        /* Aceito, mas o aviso de conexão não veio. Até limpar, a 3.0.1 ignora
         * as novas chamadas do mesmo controle. */
        if (!word(l,OUTGOING) && now-begin(l)>=NO_LINK) *clock_at(l,BEGIN)=now-BASE_NO_LINK;
        return;
    }
    if (word(l,ENCRYPTED)) return;
    const uint8_t *key=saved_key(host,l+ADDRESS);
    /* Quem acabou de criar a chave ganha o tempo de novo. */
    int64_t since=*clock_at(l,SINCE);
    if (now-(key_made[s]>since ? key_made[s] : since)>=(key ? KNOWN_PAD : NEW_PAD)) {
        legacy_log("bt: pad %d: setup stopped after %d ms, key request seen at %d ms",s,
                   (int)(now-since),key_asked[s]>=begin(l) ? (int)(key_asked[s]-since) : -1);
        *clock_at(l,SINCE)=now-BASE_SETUP;
        return;
    }
    if (!key) return;
    /* O chip do PS5 pede a chave ao autenticar, e de novo logo depois de criar uma. */
    int64_t tried=*clock_at(l,SAFE_TIME), asked=key_made[s]>tried ? key_made[s] : tried;
    if (word(l,SAFE)) again(l,CRYPT_TRIES,CRYPT_TIME,now);
    else {
        if (word(l,SAFE_TRIES) && now-asked>=KEY_WAIT && given[s]!=asked &&
            (key_asked[s]<begin(l) || key_asked[s]<key_made[s])) {
            /* O chip espera a chave, mas o pedido dele não chegou aqui. */
            uint8_t reply[22];
            os_copy(reply,l+ADDRESS,6);
            os_copy(reply+6,key,16);
            given[s]=asked;
            legacy_log("bt: pad %d: no key request in %d ms, key sent anyway",s,KEY_WAIT);
            legacy_send_cmd(host,GIVE_KEY,reply,sizeof reply);
        }
        again(l,SAFE_TRIES,SAFE_TIME,now);
    }
}

/* ---- Resposta BLE que foi para o PS5 ---- */

/* A 3.0.1 espera 4 s pelo pareamento e 1,5 s por cada atributo. Quando a vez
 * era do PS5, a resposta não vai chegar, e repetir logo resolve. Além disso,
 * para controles BLE salvos (ex.: Xbox Series/One S), um evento 0x08
 * (Encryption Change) roubado pelo PS5 travava 0x2019 até o timeout de 4 s, e
 * um LE_Connection_Complete perdido travava novas conexões BLE por 8 s. */
static struct { int64_t begin; uint8_t tries; } le_enc_retry[PLAYERS];

void ap_le_step(void *host, uint8_t *l, int64_t now)
{
    enum { PATIENCE=400, LAST_KEYS=8, BASE_PAIR=4001, BASE_ASK=1501,
           LE_CONNECT_WAIT=3000, BASE_LE_CONNECT=8001, ENC_RETRY_WAIT=1100, ENC_RETRIES=2 };
    if (!word(l,CONNECTED)) {
        if (now-begin(l)>=LE_CONNECT_WAIT) *clock_at(l,BEGIN)=now-BASE_LE_CONNECT;
        legacy_le_step(host,l,now);
        return;
    }
    if (!word(l,CLOSING)) {
        if (word(l,KNOWN) && !word(l,ENCRYPTED) && word(l,ENC_SENT)) {
            uintptr_t off=(uintptr_t)l-(uintptr_t)link_at(host,0);
            if (off%LINK_SIZE==0 && off/LINK_SIZE<PLAYERS) {
                int slot=(int)(off/LINK_SIZE);
                int64_t started=begin(l);
                if (le_enc_retry[slot].begin!=started) {
                    le_enc_retry[slot].begin=started;
                    le_enc_retry[slot].tries=0;
                }
                if (now-*clock_at(l,ENC_TIME)>=ENC_RETRY_WAIT) {
                    if (le_enc_retry[slot].tries<ENC_RETRIES) {
                        ++le_enc_retry[slot].tries;
                        *(int *)(l+ENC_SENT)=0;
                    } else if (now<*(const int64_t *)((const uint8_t *)host+SEARCH_UNTIL)) {
                        *(int *)(l+KNOWN)=0;
                        *(int *)(l+ENC_SENT)=0;
                        *(int *)(l+PAIR_STEP)=0;
                    }
                }
            }
        }
        if (!reports.ahead && !reports.away) {
            int step=word(l,PAIR_STEP);
            int pairing=!word(l,ENCRYPTED) && !word(l,KNOWN) && step>0 && step<LAST_KEYS;
            int64_t *time=clock_at(l,pairing ? PAIR_TIME : ASK_TIME);
            if ((pairing || word(l,ASKING)) && now-*time>=PATIENCE) {
                *time=now-(pairing ? BASE_PAIR : BASE_ASK);
                reports.ahead=DATA_READS;
            }
        }
    }
    legacy_le_step(host,l,now);
}

void queue_tick(uint8_t *host, int64_t now)
{
    const uint8_t *usb=*(uint8_t *const *)(host+8);
    if (!usb) return;
    pass_event(host,usb,now);
    pass_report(host,usb,now);
    for (int s=0; s<PLAYERS; ++s) unstick(host,s,now);
}

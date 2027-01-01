/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "profile.h"

/* Conteúdo empacotado localmente. As duas páginas usam a mesma lógica. */
extern const char ap_js[], ap_js_end[], ap_css[], ap_css_end[], ap_text[], ap_text_end[];
static char response[4096];
static const char json[]="application/json; charset=utf-8";
static const char alphabet[]="0123456789abcdef";

static int nibble(char c)
{
    if (c>='0' && c<='9') return c-'0';
    if (c>='a' && c<='f') return c-'a'+10;
    return -1;
}

static int number(const char **s, uint32_t *value)
{
    uint32_t val=0;
    int n=0;
    while (**s>='0' && **s<='9') {
        unsigned digit=**s-'0';
        if (++n>10 || val>(UINT32_MAX-digit)/10) return 0;
        val=val*10+digit;
        ++*s;
    }
    *value=val;
    return n!=0;
}

static int prefix(const char **s, const char *key)
{
    const char *p=*s;
    while (*key) {
        if (*p!=*key++) return 0;
        ++p;
    }
    *s=p;
    return 1;
}

static int read_config(Config *c, const char *s)
{
    uint8_t data[CONFIG_SIZE];
    for (int i=0; i<CONFIG_SIZE; ++i) {
        int a=nibble(*s++);
        if (a<0) return 0;
        int b=nibble(*s++);
        if (b<0) return 0;
        data[i]=(uint8_t)(a*16+b);
    }
    return !*s && unpack_config(c,data);
}

static void as_hex(const Config *c, char *out)
{
    uint8_t data[CONFIG_SIZE];
    pack_config(c,data);
    for (int i=0; i<CONFIG_SIZE; ++i) {
        *out++=alphabet[data[i]>>4];
        *out++=alphabet[data[i]&15];
    }
    *out=0;
}

static int write_permitted(const Profile *p, const Config *c)
{
    uint32_t inputs=0, names=0, aliases=0;
    for (int i=0; i<c->count; ++i) {
        unsigned k=c->keys[i];
        if (k<LOGICAL) names|=logical_bit(k);
        else {
            inputs|=1u<<(k-LOGICAL);
            aliases|=p->keys.binds[k-LOGICAL];
        }
    }
    /* Dois nomes do mesmo botão não formam uma combinação. */
    if (c->home==HOME_CHORD && (names&aliases)) return 0;
    for (int i=0; i<PHYSICAL; ++i) if (c->map[i+LOGICAL]) inputs|=1u<<i;
    return !(inputs & ~p->keys.available);
}

static const char *post_action(int slot, const char *s, int64_t t)
{
    Profile *p=&profiles[slot];
    uint32_t session, revision;
    if (!prefix(&s,"&sid=") || !number(&s,&session) ||
        !prefix(&s,"&rev=") || !number(&s,&revision) || !prefix(&s,"&do="))
        return "request";
    if (!p->active || p->session!=session) return "changed";
    if (p->revision!=revision) return "stale";
    if (p->imu.cal.state==CAL_WAIT) return "busy";
    if (!os_cmp(s,"center") || !os_cmp(s,"calibrate")) {
        if (!motion_fresh(&p->imu,t)) return "sensor";
        if (!os_cmp(s,"center")) motion_center(&p->imu);
        else calibration_begin(&p->imu,t);
        return NULL;
    }
    Config c=p->config;
    if (!os_cmp(s,"defaults")) defaults(&c);
    else if (!os_cmp(s,"zero")) c.bias[0]=c.bias[1]=c.bias[2]=0;
    else if (prefix(&s,"save&v=")) {
        if (!read_config(&c,s) || c.mode==IMU_DS5 || !write_permitted(p,&c)) return "config";
        if (c.mode!=p->config.mode || c.auto_zero) c.bias[0]=c.bias[1]=c.bias[2]=0;
    } else return "request";
    if (!profile_write(p,&c)) return "write";
    apply_config(slot,&c,t);
    return NULL;
}

static void error(void *client, const char *why)
{
    int n=os_print(response,sizeof response,"{\"ok\":0,\"error\":\"%s\"}",why);
    if (n>0 && n<(int)sizeof response)
        legacy_respond(client,200,json,response,n);
}

#define ADD(...) do { \
    int n_=os_print(response+len,sizeof response-len,__VA_ARGS__); \
    if (n_<0 || (size_t)n_>=sizeof response-len) { error(client,"length"); return; } \
    len+=(size_t)n_; \
} while(0)

static void send_profile(void *client, int slot, int history, int64_t t)
{
    Profile *p=&profiles[slot];
    size_t len=0;
    int mask=0;
    for (int i=0; i<PLAYERS; ++i) if (profiles[i].active) mask|=1<<i;
    ADD("{\"ok\":1,\"slot\":%d,\"active\":%d,\"players\":%d",slot,p->active,mask);
    if (p->active) {
        const Motion *m=&p->imu;
        const Config *c=&p->config;
        const Pose *pose=&m->pose;
        const float *q=pose->q;
        const Pad *raw=&p->original;
        int fresh=motion_fresh(m,t);
        char cfg[CONFIG_SIZE*2+1];
        as_hex(c,cfg);
        ADD(",\"sid\":%u,\"rev\":%u,\"config\":\"%s\",\"usb\":%d,"
            "\"vid\":%u,\"pid\":%u,\"proto\":%d,\"copy\":%d,\"sub\":%d,"
            "\"native\":%d,\"arcade\":%d,\"readError\":%d,\"hold\":%u,\"holdTaken\":%d,\"seats\":%d",
            p->session,p->revision,cfg,p->id.usb,(unsigned)p->id.vid,(unsigned)p->id.pid,
            p->protocol,p->id.copy,p->id.sub,p->native,p->arcade,p->read_error,
            hold_offer(p),hold_taken(p),p->id.usb?board_seats(slot):1);
        ADD(",\"autoReady\":%d,\"autoBias\":[%d,%d,%d]",m->still.ready,
            m->still.bias[0],m->still.bias[1],m->still.bias[2]);
        int progress=0;
        if (m->cal.state==CAL_WAIT && t>m->cal.start)
            progress=(int)limitf((float)(t-m->cal.start)/18500.f,0,99);
        if (m->cal.state==CAL_DONE) progress=100;
        ADD(",\"sensor\":%d,\"source\":%d,\"samples\":%u,\"factory\":%d,"
            "\"bias\":[%d,%d,%d],\"cal\":%d,\"progress\":%d",
            fresh,m->source,m->samples,!!p->factory.source,
            c->bias[0],c->bias[1],c->bias[2],m->cal.state,progress);
        /* Entregar inteiros para não depender de printf de ponto flutuante
         * ou do separador decimal instalado no console. */
        ADD(",\"gyro\":[%d,%d,%d],\"accel\":[%d,%d,%d],\"pose\":[%d,%d,%d,%d]",
            fresh?rounded(pose->rad[0]*1000/DEG_TO_RAD):0,
            fresh?rounded(pose->rad[1]*1000/DEG_TO_RAD):0,
            fresh?rounded(pose->rad[2]*1000/DEG_TO_RAD):0,
            fresh?rounded(pose->g[0]*1000):0,fresh?rounded(pose->g[1]*1000):0,
            fresh?rounded(pose->g[2]*1000):0,rounded(q[0]*10000),rounded(q[1]*10000),
            rounded(q[2]*10000),rounded(q[3]*10000));
        ADD(",\"buttons\":%u,\"raw\":%u,\"available\":%u,\"mapped\":%u,"
            "\"axes\":[%d,%d,%d,%d,%d,%d],\"home\":%d,\"hits\":%u,\"step\":%d,"
            "\"test\":%d,\"reports\":%u,\"seq\":%u",
            raw->buttons|p->mapped.axis,p->keys.held,p->keys.available,p->mapped.pad.buttons,
            raw->lx,raw->ly,raw->rx,raw->ry,raw->l2,raw->r2,
            !!(p->mapped.pad.buttons&PS),p->buttons.activations,p->buttons.position,
            !!legacy_test[slot],p->reports,p->downs);
        const Pad *v=&p->mapped.pad;
        ADD(",\"virtualAxes\":[%d,%d,%d,%d],\"stickOff\":[%d,%d,%d,%d]",
            v->lx,v->ly,v->rx,v->ry,
            (int)p->stick_off[0],(int)p->stick_off[1],
            (int)p->stick_off[2],(int)p->stick_off[3]);
        if (p->keys.available) {
            ADD(",\"binds\":[");
            for (int i=0;i<PHYSICAL;++i) ADD("%s%u",i?",":"",p->keys.binds[i]);
            ADD("]");
        }
        if (history) {
            ADD(",\"edges\":[");
            unsigned amount=p->downs<INPUT_HISTORY?p->downs:INPUT_HISTORY;
            for (unsigned i=0; i<amount; ++i) {
                const Edge *e=&p->recent[(p->downs-amount+i)%INPUT_HISTORY];
                ADD("%s[%u,%u,%u]",i?",":"",e->seq,e->buttons,e->raw);
            }
            ADD("]");
        }
    }
    ADD("}");
    legacy_respond(client,200,json,response,(long)len);
}

/* O registro inteiro, em pedaços: /api/registro/0/N é o de agora e /api/registro/1/N o da vez anterior,
 * a partir do byte N. O da vez anterior é o que conta por que o console reiniciou. O resto da página só
 * tem os últimos 6 KB. Um pedaço com menos de 32 KB é o último. A resposta é copiada pela 3.0.1. */
enum { LOG_PIECE=32768 };
static void send_log(void *client, const char *s)
{
    uint32_t from;
    int old=*s=='1';
    if ((*s!='0' && !old) || *++s!='/' || (++s,!number(&s,&from)) || *s || from>INT32_MAX) {
        error(client,"request");
        return;
    }
    char *text=os_alloc(LOG_PIECE);
    if (!text) { error(client,"memory"); return; }
    size_t n=0;
    APFile *file=os_open(old?"/data/anypad/anypad.log.1":"/data/anypad/anypad.log","rb");
    if (file) {
        if (!os_seek(file,(long)from,0)) n=os_read(text,1,LOG_PIECE,file);
        os_close(file);
    }
    legacy_respond(client,200,"text/plain; charset=utf-8",text,(long)n);
    os_free(text);
}

/* O servidor 3.0.1 encaminha aqui somente depois de verificar X-AnyPad para POST.
 * Não registrar dados de botões nem endereços na página. */
void ap_route(void *client, int status, const char *ctype, const char *body,
              long n, const char *frame)
{
    const char *method=frame-0x48, *path=frame-0x1d0;
    int get=!os_cmp(method,"GET");
    if (get && !os_cmp(path,"/perfis.js")) {
        legacy_respond(client,200,"text/javascript; charset=utf-8\r\nContent-Encoding: gzip",
                       ap_js,(long)((uintptr_t)ap_js_end-(uintptr_t)ap_js));
        return;
    }
    if (get && !os_cmp(path,"/perfis-text.js")) {
        legacy_respond(client,200,"text/javascript; charset=utf-8\r\nContent-Encoding: gzip",
                       ap_text,(long)((uintptr_t)ap_text_end-(uintptr_t)ap_text));
        return;
    }
    if (get && !os_cmp(path,"/perfis.css")) {
        legacy_respond(client,200,"text/css; charset=utf-8\r\nContent-Encoding: gzip",
                       ap_css,(long)((uintptr_t)ap_css_end-(uintptr_t)ap_css));
        return;
    }
    if (get && !os_ncmp(path,"/api/registro/",14)) {
        send_log(client,path+14);
        return;
    }
    if ((get || !os_cmp(method,"POST")) && prefix(&path,"/api/stickcenter?slot=")) {
        if (*path<'0' || *path>'3') { error(client,"slot"); return; }
        int slot=*path++-'0';
        Profile *p=&profiles[slot];
        if (!p->active) { error(client,"missing"); return; }
        if (!get) {
            if (!os_cmp(path,"&do=reset")) {
                for (int i=0; i<4; ++i) p->stick_off[i]=0;
                if (!stick_center_save(p)) { error(client,"write"); return; }
            } else if (!os_cmp(path,"&do=set")) {
                int raw[4]={p->original.lx,p->original.ly,p->original.rx,p->original.ry};
                int8_t next[4];
                for (int i=0; i<4; ++i) {
                    int d=raw[i]-128;
                    if (d<-48 || d>48) { error(client,"moved"); return; }
                    next[i]=(int8_t)d;
                }
                for (int i=0; i<4; ++i) p->stick_off[i]=next[i];
                if (!stick_center_save(p)) { error(client,"write"); return; }
            } else { error(client,"request"); return; }
        }
        int len=os_print(response,sizeof response,
                         "{\"ok\":1,\"slot\":%d,\"off\":[%d,%d,%d,%d]}",slot,
                         (int)p->stick_off[0],(int)p->stick_off[1],
                         (int)p->stick_off[2],(int)p->stick_off[3]);
        if (len>0 && len<(int)sizeof response)
            legacy_respond(client,200,json,response,len);
        return;
    }
    if ((get || !os_cmp(method,"POST")) && prefix(&path,"/api/perfil?slot=")) {
        if (*path<'0' || *path>'3') { error(client,"slot"); return; }
        int slot=*path++-'0';
        int64_t t=legacy_now();
        int listen=get && !os_cmp(path,"&listen=1");
        if (get && *path && !listen) { error(client,"request"); return; }
        calibration_expire(&profiles[slot].imu,t);
        if (!get) {
            const char *why=post_action(slot,path,t);
            if (why) { error(client,why); return; }
        }
        send_profile(client,slot,listen,t);
        return;
    }
    legacy_route(client,status,ctype,body,n,frame);
}

/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "hid.h"

/* Campos da página Sensors (0x20). Um joystick Rx/Ry/Rz não é uma IMU. */
typedef struct {
    uint32_t page, bits, count, unit, hi_u, pmax_u;
    int32_t lo, hi_s, pmin, pmax_s;
    int exponent;
    uint8_t report;
} Format;

static uint32_t word(const uint8_t *p, int size, int sign)
{
    uint32_t v = 0;
    for (int i=0; i<size; ++i) v |= (uint32_t)p[i] << (8*i);
    if (sign && size>0 && size<4 && (v & (1u << (8*size-1))))
        v |= UINT32_MAX << (8*size);
    return v;
}

static int scale_for(const Format *f, int gyro, float *scale)
{
    float unit = 1.f;
    if (gyro) {
        if (f->unit==0x12f0 || f->unit==0xf012) unit = 1.f/DEG_TO_RAD;
        else if (f->unit && f->unit!=0x15 && f->unit!=0xf014 && f->unit!=0x14f0) return 0;
    } else {
        if (f->unit==0x11e0) unit = 1.f/9.80665f;
        else if (f->unit==0xe011) unit = .01f/9.80665f;
        else if (f->unit && f->unit!=0x1a) return 0;
    }
    for (int i=0; i<f->exponent; ++i) unit *= 10.f;
    for (int i=0; i>f->exponent; --i) unit /= 10.f;
    *scale = unit;
    return 1;
}

static void assign(HidMore *e, const Format *f, unsigned at, uint32_t usage)
{
    if (usage>>16 != 0x20 || f->bits<2 || f->bits>32) return;
    if (f->lo >= 0 && f->hi_u > (uint32_t)INT32_MAX) return;
    int32_t hi = f->lo < 0 ? f->hi_s : (int32_t)f->hi_u;
    if (hi <= f->lo) return;
    unsigned code = usage & 0xffff;
    int i = code>=0x457 && code<=0x459 ? (int)code-0x457 :
            code>=0x453 && code<=0x455 ? (int)code-0x453+3 : -1;
    float unit;
    if (i<0 || e->axis[i].size || !scale_for(f,i<3,&unit)) return;
    SensorAxis *a = &e->axis[i];
    a->report = f->report;
    a->offset = at;
    a->size = f->bits;
    a->low = f->lo;
    a->high = hi;
    a->scale = unit;
    int32_t pmax = f->pmin < 0 ? f->pmax_s :
                   (f->pmax_u <= (uint32_t)INT32_MAX ? (int32_t)f->pmax_u : f->pmin);
    if (pmax > f->pmin) {
        a->scale *= ((float)pmax-f->pmin) / ((float)hi-f->lo);
        a->zero = f->pmin*unit - f->lo*a->scale;
    }
    e->supported |= 1u << i;
}

static void consumer_array(HidBase *g, const Format *f, unsigned at, uint32_t low, uint32_t high)
{
    if (!g || f->bits < 1 || f->bits > 16 || f->count < 1 || f->count > 64 ||
        !g->bytes[f->report] || g->arrays < 0 || g->arrays >= 6) return;
    if ((low >> 16) != 0x0c || (high >> 16) != 0x0c) return;
    uint32_t lo = low & 0xffffu, hi = high & 0xffffu;
    if (hi < lo) return;
    int relevant = (lo <= 0x223 && hi >= 0x223) || (lo <= 0x224 && hi >= 0x224) ||
                   (lo <= 0xb2 && hi >= 0xb2) || (lo <= 0x40 && hi >= 0x40);
    if (!relevant) return;
    for (int i = 0; i < g->arrays; ++i) {
        const HidArray *a = &g->array[i];
        if (a->present && a->page == 0x0c && a->report == f->report && a->offset == at) return;
    }
    g->array[g->arrays++] = (HidArray){
        .present = 1, .report = f->report, .offset = (uint16_t)at,
        .size = (uint16_t)f->bits, .count = (uint16_t)f->count,
        .page = 0x0c, .first = f->lo, .low = lo, .high = hi
    };
}

static void consumer_field(HidBase *g, const Format *f, unsigned at, uint32_t usage)
{
    if (!g || (usage >> 16) != 0x0c || f->bits < 1 || f->bits > 32 || !g->bytes[f->report]) return;
    int32_t hi = f->lo < 0 ? f->hi_s : (f->hi_u <= (uint32_t)INT32_MAX ? (int32_t)f->hi_u : INT32_MAX);
    unsigned code = usage & 0xffffu;
    HidField *dst = code == 0x223 ? &g->home : code == 0x224 ? &g->back : code == 0x40 ? &g->menu : NULL;
    if (!dst || dst->present) return;
    *dst = (HidField){
        .present = 1, .report = f->report, .offset = (uint16_t)at,
        .size = (uint16_t)f->bits, .min = f->lo, .max = hi
    };
}

enum { HID_JOYSTICK = 0x10004, HID_GAMEPAD = 0x10005 };

/* Os consoles pedem aos controles licenciados um campo próprio na página
 * FF00. Encontrá-lo diz qual relatório o aparelho imita, sem olhar o VID:PID.
 * 2621 PS3 e Switch, 2721 PS4, 2821 PS5. */
static int console_usage(uint32_t usage)
{
    return usage==0xff002621u || usage==0xff002721u || usage==0xff002821u;
}

/* Placas baratas repetem o mesmo eixo em seguida, como X X X X Y ou
 * X Y Z Z Rz. Só a última cópia da sequência se mexe com a alavanca. As
 * outras são fixas ou misturas, e o leitor original fica com a primeira.
 * X Y X Y são duas alavancas e ficam como estão. Só vale para X, Y, Z, Rx,
 * Ry e Rz: dois direcionais no mesmo campo são peças diferentes. */
static void last_copy(HidBase *g, const Format *f, uint32_t at, const uint32_t *uses, uint32_t n)
{
    for (int i=0; i<6; ++i) {
        HidField *a=&g->axes[i];
        if (!a->present || a->report!=f->report || a->offset<at || (a->offset-at)%f->bits) continue;
        uint32_t first=(a->offset-at)/f->bits;
        for (uint32_t j=first+1; j<n && uses[j]==uses[first]; ++j)
            a->offset=(uint16_t)(at+j*f->bits);
    }
}

/* Uma única passagem durante a conexão. Os offsets são por ID, inclusive
 * para campos constantes e campos de outras coleções do mesmo pacote. */
static int descriptor(HidBase *g, HidMore *e, const uint8_t *d, int n)
{
    Format f={0}, saved[8];
    uint16_t pos[256]={0};
    uint32_t uses[64], low=0, high=0;
    unsigned depth=0, count=0, range=0, col_depth=0;
    int in_consumer=0;
    if (!d || n<1 || n>4096) return 0;
    for (int at=0; at<n;) {
        unsigned h=d[at++];
        if (h==254) {
            if (n-at<2 || d[at]>n-at-2) return 0;
            at+=d[at]+2;
            continue;
        }
        int width=(h&3)==3 ? 4 : (int)(h&3);
        if (n-at<width) return 0;
        uint32_t v=word(d+at,width,0);
        int32_t s=(int32_t)word(d+at,width,1);
        at+=width;
        int type=(h>>2)&3, tag=h>>4;
        if (type==1) {
            switch (tag) {
            case 0: f.page=v&65535; break;
            case 1: f.lo=s; break;
            case 2: f.hi_u=v; f.hi_s=s; break;
            case 3: f.pmin=s; break;
            case 4: f.pmax_u=v; f.pmax_s=s; break;
            case 5: f.exponent=(int)(v&15)-((v&8)?16:0); break;
            case 6: f.unit=v; break;
            case 7: f.bits=v; break;
            case 8: if (!v || v>255) return 0; f.report=v; break;
            case 9: f.count=v; break;
            case 10: if (depth==8) return 0; saved[depth++]=f; break;
            case 11: if (!depth) return 0; f=saved[--depth]; break;
            }
        } else if (type==2) {
            if (width<4) v = (v&65535) | f.page<<16;
            if (!tag) {
                if (console_usage(v)) e->console=1;
                if (count<64) uses[count]=v;
                if (count<UINT32_MAX) ++count;
            } else if (tag==1) {
                low=v; range|=1;
            } else if (tag==2) {
                high=v; range|=2;
            }
        } else if (!type) {
            if (tag==10) {
                if (!col_depth) {
                    uint32_t cu = count ? uses[0] : (range==3 ? low : 0);
                    in_consumer = (v==1) && (cu==0x0c0001u);
                    if (v==1 && !e->joystick && (cu==HID_JOYSTICK || cu==HID_GAMEPAD))
                        e->joystick = cu==HID_JOYSTICK ? 1 : 2;
                }
                ++col_depth;
            } else if (tag==12) {
                if (col_depth) {
                    --col_depth;
                    if (!col_depth) in_consumer = 0;
                }
            } else if (tag==8) {
                if (!f.bits || f.bits>64 || f.count>4096 ||
                    (uint64_t)pos[f.report]+(uint64_t)f.bits*f.count>4096) return 0;
                if (in_consumer && !(v&1) && !(v&2)) {
                    if (range==3)
                        consumer_array(g,&f,pos[f.report],low,high);
                    else if (count>0 && count<=64)
                        consumer_array(g,&f,pos[f.report],uses[0],uses[count-1]);
                }
                if ((v&3)==2 && f.bits<=32) {
                    if (count>1 && count<=64)
                        last_copy(g,&f,pos[f.report],uses,count<f.count ? count : f.count);
                    for (uint32_t j=0; j<f.count; ++j) {
                        uint32_t u;
                        if (j<count) {
                            if (j>=64) break;
                            u=uses[j];
                        } else if (range==3 && high>=low && high-low>=j) u=low+j;
                        else break;
                        assign(e,&f,pos[f.report]+j*f.bits,u);
                        if (in_consumer) consumer_field(g,&f,pos[f.report]+j*f.bits,u);
                    }
                }
                pos[f.report]+=f.bits*f.count;
            }
            count=range=0;
        }
    }
    return !depth && (e->supported&7)!=0;
}

/* ---- Vários jogadores no mesmo descritor ---- */

/* Prefixos dos itens curtos, sem os dois bits de tamanho. */
enum { ITEM_PAGE = 0x04, ITEM_SIZE = 0x74, ITEM_ID = 0x84, ITEM_COUNT = 0x94,
       ITEM_PUSH = 0xa4, ITEM_POP = 0xb4,
       ITEM_USAGE = 0x08, ITEM_LOW = 0x18, ITEM_HIGH = 0x28,
       ITEM_INPUT = 0x80, ITEM_OPEN = 0xa0, ITEM_CLOSE = 0xc0, ITEM_LONG = 0xfe };
typedef struct { unsigned tag; int at, width; uint32_t value; } Item;

/* Próximo item curto. Devolve 0 no fim e -1 se o texto estiver cortado. */
static int next_item(const uint8_t *d, int n, int *at, Item *item)
{
    while (*at<n) {
        unsigned h=d[(*at)++];
        int left=n-*at, width=(h&3)==3 ? 4 : (int)(h&3);
        if (h==ITEM_LONG) {
            if (left<2 || d[*at]>left-2) return -1;
            *at+=d[*at]+2;
            continue;
        }
        if (left<width) return -1;
        *item=(Item){h&0xfc,*at,width,word(d+*at,width,0)};
        *at+=width;
        return 1;
    }
    return 0;
}

static int has(const uint8_t set[32], unsigned id) { return set[id>>3]>>(id&7)&1; }
static void put(uint8_t set[32], unsigned id) { set[id>>3]|=(uint8_t)(1u<<(id&7)); }

enum { MARK_X = 1, MARK_Y = 2, MARK_HAT = 4, MARK_KEY = 8 };

static uint8_t mark(uint32_t usage)
{
    if (usage==0x10030) return MARK_X;
    if (usage==0x10031) return MARK_Y;
    if (usage==0x10039 || (usage>=0x10090 && usage<=0x10093)) return MARK_HAT;
    return usage>=0x90001 && usage<=0x90020 ? MARK_KEY : 0;
}

/* Basta saber quais grupos o intervalo toca. */
static uint8_t mark_range(uint32_t low, uint32_t high)
{
    static const uint32_t groups[]={0x10030,0x10031,0x10039,0x10090,0x90001};
    uint8_t all=low<=high ? mark(low) : 0;
    for (unsigned i=0; i<sizeof groups/sizeof *groups; ++i)
        if (low<=groups[i] && high>=groups[i]) all|=mark(groups[i]);
    return all;
}

static int playable(unsigned marks)
{
    return (marks&MARK_KEY) && ((marks&MARK_HAT) || (marks&(MARK_X|MARK_Y))==(MARK_X|MARK_Y));
}

/* Separa os joysticks de um descritor pelo número do relatório. Um jogador
 * tem direção e botões próprios. Uma coleção Joystick ou Game Pad é um
 * jogador, ou vários quando mais de um relatório dela já é completo sozinho.
 * Devolve quantos há e quais relatórios pertencem a cada um. */
int hid_seats(const uint8_t *d, int n, uint8_t seats[PLAYERS][32])
{
    uint8_t marks[256], taken[32]={0}, ids[16], reports[8], local=0;
    uint16_t pages[8];
    uint32_t low=0, high=0, first=0;
    unsigned depth=0, held=0, count=0, range=0, page=0, id=0, listed=0;
    int seated=0, inside=0, at=0, more;
    Item it;
    for (int i=0; i<PLAYERS; ++i) for (int j=0; j<32; ++j) seats[i][j]=0;
    if (!d || n<1 || n>4096) return 0;
    while ((more=next_item(d,n,&at,&it))>0) {
        uint32_t usage=it.width<4 ? (it.value&65535) | page<<16 : it.value;
        if (it.tag==ITEM_PAGE) page=it.value&65535;
        else if (it.tag==ITEM_ID) {
            if (!it.value || it.value>255) return 0;
            id=it.value;
        } else if (it.tag==ITEM_PUSH) {
            if (held==8) return 0;
            pages[held]=(uint16_t)page;
            reports[held++]=(uint8_t)id;
        } else if (it.tag==ITEM_POP) {
            if (!held) return 0;
            page=pages[--held];
            id=reports[held];
        } else if (it.tag==ITEM_USAGE) {
            if (!count++) first=usage;
            local|=mark(usage);
        } else if (it.tag==ITEM_LOW) { low=usage; range|=1; }
        else if (it.tag==ITEM_HIGH) { high=usage; range|=2; }
        else if (it.tag==ITEM_INPUT && inside && !(it.value&1)) {
            if (range==3) local|=mark_range(low,high);
            unsigned i=0;
            while (i<listed && ids[i]!=id) ++i;
            if (i==listed) {
                if (listed==sizeof ids) return seated;
                ids[listed++]=(uint8_t)id;
                marks[id]=0;
            }
            marks[id]|=local;
        } else if (it.tag==ITEM_OPEN) {
            if (!depth++) {
                uint32_t use=count ? first : range&1 ? low : 0;
                inside=it.value==1 && (use==HID_JOYSTICK || use==HID_GAMEPAD);
                listed=0;
            }
        } else if (it.tag==ITEM_CLOSE) {
            if (!depth) return 0;
            if (!--depth && inside) {
                unsigned all=0, whole=0;
                /* Sem número próprio não há como saber de quem é o relatório. */
                int own=!seated || (listed && ids[0]), base=seated;
                inside=0;
                for (unsigned i=0; i<listed; ++i) {
                    all|=marks[ids[i]];
                    whole+=playable(marks[ids[i]]);
                    if (has(taken,ids[i])) own=0;
                }
                if (own && playable(all)) {
                    if (whole<2) ++seated;
                    for (unsigned i=0; i<listed; ++i) {
                        int to=whole>1 && playable(marks[ids[i]]) ? seated++ : base;
                        if (to>=PLAYERS) continue;
                        put(seats[to],ids[i]);
                        put(taken,ids[i]);
                    }
                    if (seated>PLAYERS) seated=PLAYERS;
                }
            }
        }
        if (!(it.tag&0x0c)) count=range=local=0;
    }
    return more || depth || held ? 0 : seated;
}

/* Marca os números de relatório usados em coleções Consumer Control (0x0c0001)
 * para preservar teclas como AC Home ao filtrar descritores compostos. */
void hid_consumer_ids(const uint8_t *d, int n, uint8_t out[32])
{
    uint8_t reports[8];
    uint16_t pages[8];
    uint32_t low=0, first=0;
    unsigned depth=0, held=0, count=0, range=0, page=0, id=0;
    int inside=0, at=0, more;
    Item it;
    if (!d || !out || n<1 || n>4096) return;
    while ((more=next_item(d,n,&at,&it))>0) {
        uint32_t usage=it.width<4 ? (it.value&65535) | page<<16 : it.value;
        if (it.tag==ITEM_PAGE) page=it.value&65535;
        else if (it.tag==ITEM_ID) {
            if (!it.value || it.value>255) return;
            id=it.value;
        } else if (it.tag==ITEM_PUSH) {
            if (held==8) return;
            pages[held]=(uint16_t)page;
            reports[held++]=(uint8_t)id;
        } else if (it.tag==ITEM_POP) {
            if (!held) return;
            page=pages[--held];
            id=reports[held];
        } else if (it.tag==ITEM_USAGE) {
            if (!count++) first=usage;
        } else if (it.tag==ITEM_LOW) { low=usage; range|=1; }
        else if (it.tag==ITEM_INPUT && inside && !(it.value&1)) put(out,id);
        else if (it.tag==ITEM_OPEN) {
            if (!depth++) {
                uint32_t use=count ? first : range&1 ? low : 0;
                inside=it.value==1 && use==0x0c0001u;
            }
        } else if (it.tag==ITEM_CLOSE) {
            if (!depth) return;
            if (!--depth) inside=0;
        }
        if (!(it.tag&0x0c)) count=range=0;
    }
}

/* Copia o descritor deixando como constantes as entradas dos relatórios que
 * não interessam. Elas continuam ocupando os mesmos bits. */
int hid_only(uint8_t *copy, const uint8_t *d, int n, const uint8_t reports[32], int except)
{
    uint8_t saved[8];
    unsigned held=0, id=0;
    int at=0, more;
    Item it;
    if (!copy || !d || n<1) return 0;
    for (int i=0; i<n; ++i) copy[i]=d[i];
    while ((more=next_item(d,n,&at,&it))>0) {
        if (it.tag==ITEM_ID) id=it.value&255;
        else if (it.tag==ITEM_PUSH) {
            if (held==8) return 0;
            saved[held++]=(uint8_t)id;
        } else if (it.tag==ITEM_POP) {
            if (!held) return 0;
            id=saved[--held];
        } else if (it.tag==ITEM_INPUT && has(reports,id)==!!except) {
            if (!it.width) return 0;
            copy[it.at]|=1;
        }
    }
    return !more;
}

/* O leitor da 3.0.1 rejeita qualquer campo Input com Report Size > 32, mesmo
 * preenchimento constante de 40 ou 64 bits. Divide esses campos em blocos
 * constantes <= 32 bits preservando exatamente a posição de cada bit.
 * Devolve 0 se o descritor não precisa de ajuste ou não puder ser reescrito. */
static int emit_u(uint8_t *dst, int cap, int *pos, uint8_t tag, uint32_t v)
{
    int bytes = v <= 255 ? 1 : 2;
    if (*pos + 1 + bytes > cap) return 0;
    dst[(*pos)++] = (uint8_t)(tag | bytes);
    dst[(*pos)++] = (uint8_t)(v & 0xffu);
    if (bytes == 2) dst[(*pos)++] = (uint8_t)((v >> 8) & 0xffu);
    return 1;
}

int hid_normalize(uint8_t *dst, int cap, const uint8_t *src, int n)
{
    if (!dst || !src || n < 1 || n > 4096 || cap < n) return 0;
    uint32_t bits = 0, count = 0, s_bits[8], s_count[8];
    unsigned depth = 0;
    int at = 0, more, needs = 0;
    Item it;
    while ((more = next_item(src, n, &at, &it)) > 0) {
        if (it.tag == ITEM_SIZE) bits = it.value;
        else if (it.tag == ITEM_COUNT) count = it.value;
        else if (it.tag == ITEM_PUSH) {
            if (depth == 8) return 0;
            s_bits[depth] = bits;
            s_count[depth++] = count;
        } else if (it.tag == ITEM_POP) {
            if (!depth) return 0;
            bits = s_bits[--depth];
            count = s_count[depth];
        } else if (it.tag == ITEM_INPUT && bits > 32) {
            if (bits > 64 || count > 4096) return 0;
            needs = 1;
        }
    }
    if (more || depth || !needs) return 0;

    bits = count = 0;
    depth = 0;
    at = 0;
    int out = 0;
    while (at < n) {
        int start = at;
        more = next_item(src, n, &at, &it);
        if (more <= 0) {
            int rem = n - start;
            if (more < 0 || out + rem > cap) return 0;
            for (int i = 0; i < rem; ++i) dst[out++] = src[start + i];
            break;
        }
        if (it.tag == ITEM_SIZE) bits = it.value;
        else if (it.tag == ITEM_COUNT) count = it.value;
        else if (it.tag == ITEM_PUSH) {
            s_bits[depth] = bits;
            s_count[depth++] = count;
        } else if (it.tag == ITEM_POP) {
            bits = s_bits[--depth];
            count = s_count[depth];
        }
        if (it.tag == ITEM_INPUT && bits > 32 && bits <= 64) {
            uint32_t sub = !(bits % 32) ? 32 : !(bits % 16) ? 16 : !(bits % 8) ? 8 : 1;
            uint32_t expanded = count * (bits / sub);
            if (expanded > 4096) return 0;
            /* Copia eventuais itens longos pulados antes deste item curto. */
            int prefix = (it.at - 1) - start;
            if (prefix > 0) {
                if (out + prefix > cap) return 0;
                for (int i = 0; i < prefix; ++i) dst[out++] = src[start + i];
            }
            uint8_t flags = (uint8_t)((it.width ? (it.value & 0xffu) : 0u) | 1u);
            if (!emit_u(dst, cap, &out, ITEM_SIZE, sub) ||
                !emit_u(dst, cap, &out, ITEM_COUNT, expanded) ||
                !emit_u(dst, cap, &out, ITEM_INPUT, flags) ||
                !emit_u(dst, cap, &out, ITEM_SIZE, bits) ||
                !emit_u(dst, cap, &out, ITEM_COUNT, count))
                return 0;
            continue;
        }
        int len = at - start;
        if (out + len > cap) return 0;
        for (int i = 0; i < len; ++i) dst[out++] = src[start + i];
    }
    return out;
}

static uint32_t key_range(unsigned a, unsigned b)
{
    if (a>32 || b<1 || b<a) return 0;
    uint32_t m = b>=32 ? UINT32_MAX : (1u<<b)-1;
    return a<=1 ? m : m & (UINT32_MAX << (a-1));
}

static const uint32_t common_binds[14]={SQUARE,CROSS,CIRCLE,TRIANGLE,L1,R1,L2,R2,
                                        CREATE,OPTIONS,L3,R3,PS,TOUCH};
static const uint32_t phone_binds[15]={CROSS,CIRCLE,0,SQUARE,TRIANGLE,0,L1,R1,L2,R2,
                                       CREATE,OPTIONS,PS,L3,R3};

static int same_binds(const HidBase *g, const uint32_t *t, int n)
{
    for (int i=0; i<PHYSICAL; ++i)
        if (g->binds[i]!=(i<n ? t[i] : 0)) return 0;
    return 1;
}

static int hat_glued(const HidBase *g)
{
    const HidField *hat=&g->axes[10], *one=&g->button[0];
    return hat->present && one->present && hat->size==4 &&
           hat->report==one->report && one->offset==hat->offset+4;
}

static int is_scuf_envision(unsigned v, unsigned p)
{
    if (v==0x2e95) return p==0x434b || p==0x434d || p==0x434e || p==0x5046;
    if (v==0x1b1c) return p==0x3a04 || p==0x3a05 || p==0x3a08 || p==0x3a09;
    return 0;
}

static int is_gamesir_android(unsigned v, unsigned p)
{
    if (v==0x3537) return 1;
    if (v==0x05ac) return p==0x022d || p==0x033d || p==0x044d || p==0x056b ||
                          p==0x061a || p==0x061c;
    if (v==0x8555) return p==0x061b;
    if (v==0x20bc) return p==0x5500;
    return 0;
}

/* Ajustes por fabricante quando o usuário não forneceu mapa próprio:
 *  - Scuf Envision / Pro / V2: 12 botões em ordem Xbox + Guide em B11
 *  - GameSir 3537 HID de 10/11 botões (G7 Pro / T4 Kaleid / Cyclone 2): Xbox
 *  - GameSir Android (3537 e legados 05ac/8555/20bc): ordem Android preservada */
static void brand_binds(Hid *h)
{
    static const uint32_t envision[12]={CROSS,CIRCLE,SQUARE,TRIANGLE,L1,R1,
                                        CREATE,OPTIONS,L3,R3,PS,TOUCH};
    static const uint32_t xbox11[11]={CROSS,CIRCLE,SQUARE,TRIANGLE,L1,R1,
                                      CREATE,OPTIONS,PS,L3,R3};
    static const uint32_t xbox10[10]={CROSS,CIRCLE,SQUARE,TRIANGLE,L1,R1,
                                      CREATE,OPTIONS,L3,R3};
    HidBase *g=&h->base;
    unsigned vid=h->more.vid, pid=h->more.pid;
    int is_common=same_binds(g,common_binds,14);
    int is_phone=same_binds(g,phone_binds,15);
    if (!is_common && !is_phone) return;
    if (is_scuf_envision(vid,pid) && is_common) {
        for (int i=0; i<PHYSICAL; ++i) g->binds[i]=i<12 ? envision[i] : 0;
        return;
    }
    if (h->more.console || hat_glued(g)) return;
    if (vid==0x3537 && (g->buttons==10 || g->buttons==11)) {
        const uint32_t *t = g->buttons==11 ? xbox11 : xbox10;
        int n = g->buttons;
        for (int i=0; i<PHYSICAL; ++i) g->binds[i]=i<n ? t[i] : 0;
        return;
    }
    if (vid==0x3537 && is_phone && g->buttons>=12 && g->buttons<=14) {
        for (int i=0; i<PHYSICAL; ++i) g->binds[i]=i<14 ? common_binds[i] : 0;
        return;
    }
    if (g->buttons>=15 && is_gamesir_android(vid,pid)) {
        for (int i=0; i<PHYSICAL; ++i) g->binds[i]=i<15 ? phone_binds[i] : 0;
        if (vid==0x05ac && pid==0x061a && g->button[15].present) g->binds[15]=PS;
    }
}

/* A partir de 15 botões, o leitor original supõe a ordem dos gamepads de
 * celular: A, B, C, X, Y, Z, L1... Nela o B3 e o B6 não fazem nada. As placas
 * de fliperama e os controles de console usam a ordem de até 14 botões. */
static int phone_order(const Hid *h)
{
    return same_binds(&h->base,phone_binds,15) && h->base.buttons>=15;
}

static int console_order(const Hid *h)
{
    const HidBase *g=&h->base;
    /* 0079:181c (Mayflash F300/F500 V2-Elite modo CONSOLE e gamepads Android)
     * já usa a tabela Android da 3.0.1 — não sobrescrever mesmo com uso Joystick. */
    if (h->more.vid==0x0079 && h->more.pid==0x181c) return 0;
    if (h->more.console) return 1;
    /* Freio e acelerador de simulador, ou Voltar e Início de mídia, são a
     * marca dos gamepads de celular. */
    if (g->axes[8].present || g->axes[9].present || h->more.native || g->back.present) return 0;
    /* Direcional de 4 bits colado no primeiro botão: relatório de PS4 e PS5. */
    if (hat_glued(g)) return 1;
    /* Linha GameSir Android (3537 e legados) mantém ordem Android mesmo em
     * descritores Joystick ou com botões extras/macros (>16 botões). */
    if (is_gamesir_android(h->more.vid,h->more.pid)) return 0;
    /* Celulares não passam de 16 botões nem se apresentam como Joystick. */
    return g->buttons>16 || h->more.joystick==1;
}

static void order_buttons(Hid *h)
{
    /* Um mapa do usuário ou uma correção por modelo já mudou a tabela. */
    if (!phone_order(h) || !console_order(h)) return;
    for (int i=0; i<PHYSICAL; ++i) h->base.binds[i]=i<14 ? common_binds[i] : 0;
}

static int alike(const HidField *a, const HidField *b)
{
    return a->present && b->present && a->size==b->size && a->min==b->min && a->max==b->max;
}

/* As alavancas de um controle têm a mesma resolução. Quando Rx e Ry são iguais
 * a X e Y, e Z e Rz não são, a segunda alavanca é Rx/Ry e os gatilhos são Z/Rz.
 * É o formato do Xbox sem fio, que outras marcas usam. O leitor original supõe
 * o contrário, que é a ordem da Sony, e a câmera fica presa em um canto. */
static void sort_axes(Hid *h)
{
    static const uint8_t sony[6]={0,1,2,5,3,4};
    static const uint32_t common[14]={SQUARE,CROSS,CIRCLE,TRIANGLE,L1,R1,L2,R2,
                                      CREATE,OPTIONS,L3,R3,PS,TOUCH};
    static const uint32_t xbox[10]={CROSS,CIRCLE,SQUARE,TRIANGLE,L1,R1,CREATE,OPTIONS,L3,R3};
    HidBase *g=&h->base;
    const HidField *a=g->axes;
    /* Um mapa do usuário ou uma correção por modelo já mudou as tabelas.
     * Também corrige o caso híbrido com Brake/Accelerator (8/9) nos gatilhos
     * onde Rx/Ry são a segunda alavanca e Z/Rz têm outra resolução. */
    int sim_triggers = g->role[4]==8 && g->role[5]==9;
    for (int i=0; i<6; ++i)
        if (g->invert[i] || (g->role[i]!=sony[i] && !(sim_triggers && i>=4))) return;
    if (!alike(a,a+1) || !alike(a,a+3) || !alike(a,a+4) || !alike(a+2,a+5) || alike(a,a+2)) return;
    g->role[2]=3;
    g->role[3]=4;
    if (!sim_triggers) {
        g->role[4]=2;
        g->role[5]=5;
    }
    /* Com os gatilhos nos eixos e o Início à parte, dez botões são A, B, X, Y,
     * LB, RB, View, Menu e os dois cliques das alavancas. */
    if (sim_triggers || g->buttons!=10) return;
    for (int i=0; i<PHYSICAL; ++i) if (g->binds[i]!=(i<14 ? common[i] : 0)) return;
    for (int i=0; i<PHYSICAL; ++i) g->binds[i]=i<10 ? xbox[i] : 0;
}

void hid_attach(Hid *ctx, unsigned vid, unsigned pid, const uint8_t *desc, int size)
{
    HidBase *g = &ctx->base;
    HidMore *e = &ctx->more;
    *e = (HidMore){.vid=vid, .pid=pid};
    e->enabled = descriptor(g,e,desc,size);
    e->native = g->home.present;
    e->has_axes = g->axes[0].present && g->axes[1].present;
    e->has_hat = g->axes[10].present;
    int n=0;
    for (int i=0; i<PHYSICAL; ++i) {
        if (g->button[i].present) { e->available |= 1u<<i; ++n; }
    }
    for (int i=0; i<g->arrays && i<6; ++i) {
        const HidArray *a = &g->array[i];
        if (!a->present) continue;
        if (a->page==9) e->available |= key_range(a->low,a->high);
        if (a->page==0x0c && a->low<=0x223 && a->high>=0x223)
            e->native=1; /* AC Home em um vetor de comandos de consumo. */
    }
    brand_binds(ctx);
    order_buttons(ctx);
    sort_axes(ctx);
    /* 0079:0006 é compartilhado por placas Zero Delay e gamepads comuns.
     * Só assumir arcade com eixos discretos de três posições e sem câmera. */
    int discrete = e->has_axes && ((int64_t)g->axes[0].max-g->axes[0].min==2) &&
                   ((int64_t)g->axes[1].max-g->axes[1].min==2);
    e->arcade = known_arcade(vid,pid) || (n>=6 && discrete &&
                g->role[2]==255 && g->role[3]==255 && !e->enabled);
}

void hid_reset(Hid *ctx)
{
    ctx->more.held = 0;
    ctx->more.received = ctx->more.accel_ready = 0;
}

static int valid_field(unsigned at, unsigned bits, int n)
{
    return bits && bits<=32 && at<=4096 && n>0 && (at+bits+7)/8 <= (unsigned)n;
}

static int32_t sample(const uint8_t *d, unsigned at, unsigned bits, int negative)
{
    uint32_t v=0;
    for (unsigned i=0; i<bits; ++i) {
        unsigned b=at+i;
        v |= ((d[b>>3] >> (b&7)) & 1u) << i;
    }
    if (negative && bits<32 && (v & (1u<<(bits-1)))) v|=UINT32_MAX<<bits;
    return (int32_t)v;
}

static int read_buttons(Hid *h, const uint8_t *d, int n, int id)
{
    uint32_t mask=0, pressed=0;
    const HidBase *g=&h->base;
    for (int i=0; i<PHYSICAL; ++i) {
        const HidField *f=&g->button[i];
        if (!f->present || f->report!=id || !valid_field(f->offset,f->size,n)) continue;
        mask |= 1u<<i;
        int32_t v = sample(d,f->offset,f->size,f->min<0);
        if (f->min<0 ? (v > 0) : ((uint32_t)v > (uint32_t)f->min)) pressed |= 1u<<i;
    }
    for (int i=0; i<g->arrays && i<6; ++i) {
        const HidArray *a=&g->array[i];
        if (!a->present || a->page!=9 || a->report!=id || !a->count ||
            a->count>64 || !valid_field(a->offset+(a->count-1u)*a->size,a->size,n)) continue;
        mask |= key_range(a->low,a->high);
        for (unsigned j=0; j<a->count; ++j) {
            int32_t raw=sample(d,a->offset+j*a->size,a->size,a->first<0);
            int64_t usage=(int64_t)a->low+raw-a->first;
            if (raw>=a->first && usage>=1 && usage<=32 && usage<=a->high)
                pressed |= 1u << (usage-1);
        }
    }
    h->more.held = (h->more.held & ~mask) | pressed;
    return !!mask;
}

static void read_imu(HidMore *e, const uint8_t *d, int n, int id, Packet *p, uint32_t us)
{
    if (!e->enabled) return;
    uint8_t changed=0;
    /* Não fundir dados de períodos diferentes quando o sensor usa mais de um ID. */
    if (us-e->gyro_at>40000) e->received &= ~7;
    if (us-e->accel_at>90000) { e->received &= ~56; e->accel_ready = 0; }
    for (unsigned i=0; i<6; ++i) {
        SensorAxis *a=&e->axis[i];
        if (a->report!=id || !valid_field(a->offset,a->size,n)) continue;
        int32_t v=sample(d,a->offset,a->size,a->low<0);
        float value=a->zero + a->scale*v;
        if (v<a->low || v>a->high || !(absf32(value)<=(i<3?5000.f:32.f))) {
            e->received &= ~(1u<<i);
            continue;
        }
        e->last[i]=value;
        changed |= 1u<<i;
    }

    if ((changed&7) && !(e->received&7)) e->gyro_at=us;
    if ((changed&56) && !(e->received&56)) e->accel_at=us;
    e->received |= changed;
    if ((e->received&56)==56) {
        e->accel_ready=1;
        e->received &= ~56;
        e->accel_at=us;
    }
    uint8_t axes=e->supported&7;
    if (!(changed&7) || (e->received&7)!=axes) return;
    e->received &= ~7;
    p->count=1;
    p->source=SOURCE_HID;
    p->data[0].gravity=e->accel_ready;
    for (int i=0; i<3; ++i) {
        p->data[0].dps[i]=e->last[i];
        p->data[0].g[i]=e->accel_ready ? e->last[i+3] : 0.f;
    }
}

/* Sem botão, direcional nem lista de botões, não há como jogar nem chamar o
 * menu. É um controle em modo de toque ou de mouse, ou outro aparelho. */
int hid_usable(const Hid *h)
{
    const HidBase *g = &h->base;
    int any = g->buttons>0 || h->more.available || g->axes[10].present ||
              g->home.present || g->back.present || g->menu.present;
    for (int i=0; i<4; ++i) any |= g->directions[i].present;
    return any;
}

int hid_read(Hid *h, const uint8_t *d, int n, RawKeys *keys, Packet *imu, uint32_t us)
{
    *imu=(Packet){0};
    *keys=(RawKeys){0};
    if (!h || !d || n<=0 || n>513) return 0;
    int id=0;
    uint8_t compact=h->base.tail[0x10];
    if (compact) {
        if (n==10 && *d==compact) { ++d; --n; }
        else if (n!=9 || compact!=1) return 0;
        id=h->base.axes[0].report;
    } else if (h->base.ids) {
        id=*d++;
        --n;
    }
    if (!h->base.bytes[id] || !n) return 0;
    if (!compact && n<h->base.bytes[id]) {
        for (int i=0; i<PHYSICAL; ++i) {
            const HidField *f=&h->base.button[i];
            if (f->present && f->report==id && !valid_field(f->offset,f->size,n))
                return 0;
        }
        for (int i=0; i<h->base.arrays && i<6; ++i) {
            const HidArray *a=&h->base.array[i];
            if (a->report==id && a->present && a->count &&
                !valid_field(a->offset+(a->count-1u)*a->size,a->size,n)) return 0;
        }
    }
    int digital=read_buttons(h,d,n,id);
    if (n>=h->base.bytes[id]) read_imu(&h->more,d,n,id,imu,us);
    keys->held=h->more.held;
    keys->available=h->more.available;
    keys->arcade=h->more.arcade;
    keys->home=h->more.native;
    for (int i=0; i<PHYSICAL; ++i) keys->binds[i]=h->base.binds[i] & ALL_KEYS;
    return digital || imu->count;
}

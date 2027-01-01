/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "buttons.h"

#define CHORD_GRACE 65000
#define REPLAY_MIN 16000
#define SHORT_HOME 120000
#define LONG_HOME 1500000
#define HOLD_TIME 1000000   /* SELECT + START segurados */
#define ALONE_GRACE 150000  /* diferença normal entre os dois dedos */
#define KEY_MASK ((UINT64_C(1) << LOGICAL) - 1)

void buttons_clear(Buttons *b, int wait_release)
{
    *b = (Buttons){.wait_up=!!wait_release, .activations=b->activations};
}

static uint32_t clean(uint32_t mask)
{
    if ((mask & (LEFT | RIGHT)) == (LEFT | RIGHT)) mask &= ~(LEFT | RIGHT);
    if ((mask & (UP | DOWN)) == (UP | DOWN)) mask &= ~(UP | DOWN);
    return mask;
}

static uint8_t axis_bits(unsigned value, unsigned old, uint8_t low, uint8_t high)
{
    /* Histerese para que um eixo entre duas leituras não vire vários toques. */
    if (value <= ((old & low) ? 87u : 55u)) return low;
    if (value >= ((old & high) ? 169u : 201u)) return high;
    return 0;
}

static uint64_t to_keys(uint32_t buttons)
{
    return (buttons & 65535u) | ((buttons & TOUCH) ? key_bit(16) : 0);
}

static uint32_t from_keys(uint64_t keys)
{
    return (uint32_t)(keys & 65535u) | ((keys & key_bit(16)) ? TOUCH : 0);
}

static uint64_t configured(const Config *c)
{
    uint64_t mask = 0;
    for (int i=0; i<c->count; ++i) mask |= key_bit(c->keys[i]);
    return mask;
}

static void fire(Buttons *b, const Config *c, uint64_t release, int64_t t)
{
    b->pulse_end = t + (c->long_press ? LONG_HOME : SHORT_HOME);
    b->active = 1;
    b->blocked = release;
    b->activations++;
    b->pending = b->replay = 0;
    b->first_down = b->replay_end = b->expires = 0;
    b->position = b->chord_late = 0;
}

/* Os passos anteriores da sequência continuam disponíveis ao jogo. Somente
 * o passo que abre o PS é consumido. Repetir um botão exige soltá-lo. */
static void ordered(Buttons *b, const Config *c, uint64_t pressed, int64_t t)
{
    if (b->expires && t >= b->expires) {
        b->position = 0;
        b->expires = 0;
    }
    if (!pressed) return;
    /* Procurar o maior prefixo que também termina no novo toque. Por
     * exemplo, A, A, A, B contém A, A, B a partir do segundo toque. */
    int n=b->position+1, matched=0;
    for (int len=n; len>0; --len) {
        if (pressed!=key_bit(c->keys[len-1])) continue;
        int i=0;
        for (; i<len-1 && c->keys[i]==c->keys[n-len+i]; ++i) {}
        if (i==len-1) { matched=len; break; }
    }
    b->position=(uint8_t)matched;
    if (matched == c->count) fire(b, c, pressed, t);
    else b->expires = matched ? t + (int64_t)c->interval * 1000 : 0;
}

static void together(Buttons *b, const Config *c, uint64_t down, uint64_t wanted, int64_t t)
{
    down &= wanted;
    if (down == wanted) {
        fire(b, c, wanted, t);
        return;
    }
    if (b->pending && (b->pending & ~down)) {
        /* Toque curto que não formou a combinação. Não o perder entre pacotes. */
        b->replay |= b->pending & ~down;
        int64_t length = t - b->first_down;
        if (length < REPLAY_MIN) length = REPLAY_MIN;
        b->replay_end = t + (length < CHORD_GRACE ? length : CHORD_GRACE);
    }
    if (!down) {
        b->first_down = 0;
        b->chord_late = 0;
    } else if (!b->pending && !b->chord_late) {
        b->first_down = t;
    } else if (t - b->first_down >= CHORD_GRACE) {
        b->chord_late = 1;
    }
    b->pending = b->chord_late ? 0 : down;
}

int buttons_due(const Buttons *b, int64_t t)
{
    return (b->expires && t >= b->expires) ||
           (b->pending && t - b->first_down >= CHORD_GRACE) ||
           (b->replay_end && t >= b->replay_end) ||
           (b->pulse_end && t >= b->pulse_end) ||
           (b->hold_at && t >= b->hold_at);
}

static uint64_t home(Buttons *b, const Config *c, uint64_t raw,
                     const RawKeys *hid, int64_t t, uint8_t *ps)
{
    uint64_t wanted = configured(c), use = raw;
    /* Não contar um botão duas vezes quando Bn também gera uma tecla lógica. */
    uint32_t numbered = (uint32_t)(wanted >> LOGICAL);
    use &= KEY_MASK | wanted;
    uint64_t stripped = 0;
    for (unsigned i=0; numbered; ++i, numbered >>= 1)
        if ((numbered&1) && (raw&key_bit(LOGICAL+i))) {
            uint64_t alias = to_keys(hid->binds[i]) & ~wanted;
            stripped |= alias;
            use &= ~alias;
        }
    if (c->home==HOME_ORDER) {
        /* Um botão HID sem função ou cujo alias foi suprimido também interrompe ordem incorreta. */
        uint32_t other=(uint32_t)((raw & ~wanted)>>LOGICAL);
        for (unsigned i=0; other; ++i,other>>=1)
            if ((other&1) && (!hid->binds[i] || (to_keys(hid->binds[i]) & stripped)))
                use|=key_bit(LOGICAL+i);
    }
    uint64_t pressed = use & ~b->previous;
    b->previous = use;
    if (b->wait_up) {
        if (!(use & wanted)) b->wait_up = 0;
        return raw & ~wanted;
    }
    if (b->pulse_end && t >= b->pulse_end) b->pulse_end = 0;
    if (b->replay_end && t >= b->replay_end) {
        b->replay = 0;
        b->replay_end = 0;
    }
    if (b->active && (use & b->blocked)!=b->blocked) b->active=0;
    if (b->blocked && !(use & b->blocked)) b->blocked = 0;
    if (!b->blocked) {
        if (c->home == HOME_ONE && (pressed & wanted)) fire(b,c,wanted,t);
        else if (c->home == HOME_CHORD) together(b,c,use,wanted,t);
        else if (c->home == HOME_ORDER) ordered(b,c,pressed,t);
    }
    *ps = !!(b->pulse_end || (b->active && (use & b->blocked) == b->blocked));
    return ((raw & ~(b->blocked | b->pending)) | b->replay);
}

static void remap(const Config *cfg, const RawKeys *hid, uint64_t physical,
                  uint64_t live, uint8_t axis, Pad *out)
{
    /* Cada entrada é traduzida apenas uma vez, inclusive nas trocas A ↔ B. */
    uint32_t base = from_keys(live), extra = 0;
    uint32_t raw = (uint32_t)(live >> LOGICAL);
    uint32_t observed = (uint32_t)(physical >> LOGICAL) | raw;
    uint32_t removed=0, retained=base & (uint32_t)axis, replay=0;
    for (unsigned n=0; observed; ++n, observed >>= 1) {
        if (!(observed & 1)) continue;
        unsigned m = cfg->map[LOGICAL+n];
        if (m || !(raw & (1u << n))) removed |= hid->binds[n];
        if (raw & (1u << n)) {
            if (m) extra |= logical_bit(m-1);
            else {
                retained|=hid->binds[n];
                if (!(physical & key_bit(LOGICAL+n))) replay|=hid->binds[n];
            }
        }
    }
    /* Duas entradas de uma placa podem apontar para a mesma tecla. Alterar
     * uma não cancela a outra. O toque curto volta pelo mapa lógico. */
    base=(base & ~(removed & ~retained)) | replay;
    uint32_t keep = base;
    for (unsigned i=0; i<LOGICAL; ++i) {
        unsigned m = cfg->map[i];
        if (!m) continue;
        uint32_t bit = logical_bit(i);
        keep &= ~bit;
        if (base & bit) extra |= logical_bit(m-1);
    }
    uint32_t before = out->buttons;
    uint32_t native = before & PS;
    if (native && !hid->home && hid->held) {
        /* Alguns mapas genéricos chutam que B13 é o botão PS. Em uma
         * placa de luta ele pode ser um botão de ação. Só trocar essa
         * inferência se o usuário reatribuir a entrada. Uma tecla Home
         * declarada pelo descritor permanece independente. */
        int guessed=0, keep_ps=0;
        uint64_t reserved=configured(cfg);
        for (int i=0; i<PHYSICAL; ++i) {
            if (!(hid->held & (1u<<i)) || !(hid->binds[i]&PS)) continue;
            guessed=1;
            if (!cfg->map[LOGICAL+i] && !(reserved & key_bit(LOGICAL+i))) keep_ps=1;
        }
        if (guessed && !keep_ps) native=0;
    }
    out->buttons = (before & ~ALL_KEYS) | native | keep | extra;
    if (((before & L2) && !(keep & L2)) || cfg->map[8]) out->l2 = 0;
    if (((before & R2) && !(keep & R2)) || cfg->map[9]) out->r2 = 0;
    if ((out->buttons & L2) && (!(before & L2) || (extra & L2))) out->l2 = 255;
    if ((out->buttons & R2) && (!(before & R2) || (extra & R2))) out->r2 = 255;
}

static void translate(Buttons *b, const Config *cfg, const Pad *input, const RawKeys *hid,
                      int64_t t, Mapped *out)
{
    *out = (Mapped){.pad=*input};
    Pad *p = &out->pad;
    uint8_t stick = cfg->stick;
    if (stick == STICK_AUTO) stick = (hid->arcade || cfg->lever) ? STICK_DPAD : STICK_OFF;
    out->stick = stick;
    if (stick != STICK_OFF) {
        /* Algumas chaves físicas selecionam DP / LS / RS. Em automático,
         * o eixo de câmera só entra em placas reconhecidas, após um repouso
         * no centro. Ignorar campos fictícios fixos em 00 ou FF. */
        int left=cfg->lever==LEVER_LEFT || cfg->lever==LEVER_AUTO;
        int rs_auto=cfg->lever==LEVER_AUTO && hid->arcade;
        if (p->rx>=96 && p->rx<=160 && p->ry>=96 && p->ry<=160) b->seen_right=1;
        int right=cfg->lever==LEVER_RIGHT || (rs_auto && b->seen_right);
        b->axis = left ? axis_bits(p->lx,b->axis,LEFT,RIGHT) |
                         axis_bits(p->ly,b->axis,UP,DOWN) : 0;
        b->axis_right=right ? axis_bits(p->rx,b->axis_right,LEFT,RIGHT) |
                              axis_bits(p->ry,b->axis_right,UP,DOWN) : 0;
        out->axis=b->axis | b->axis_right;
        p->buttons |= out->axis;
        if (left || cfg->lever==LEVER_PAD) {
            p->lx=p->ly=128;
            out->replace_xy|=1;
        }
        if (right || rs_auto || cfg->lever==LEVER_PAD) {
            p->rx=p->ry=128;
            out->replace_xy|=2;
        }
    }
    uint64_t keys = to_keys(p->buttons) | ((uint64_t)hid->held << LOGICAL);
    out->keys = keys;
    uint64_t live = cfg->home ? home(b,cfg,keys,hid,t,&out->home_down) : keys;
    uint32_t consumed=from_keys(keys & ~live);
    if (consumed && hid->held) {
        for (uint32_t i=0; i<PHYSICAL; ++i)
            if (hid->binds[i]&consumed) live&=~key_bit(LOGICAL+i);
    }
    remap(cfg,hid,keys,live,out->axis,p);
    if (cfg->home == HOME_ONE) {
        unsigned k = cfg->keys[0];
        uint32_t bit = k < LOGICAL ? logical_bit(k) : hid->binds[k - LOGICAL];
        if ((bit & L2) && !(p->buttons & L2)) p->l2 = 0;
        if ((bit & R2) && !(p->buttons & R2)) p->r2 = 0;
    }
    if (out->home_down) p->buttons |= PS;
    if (stick == STICK_OFF) return;
    p->buttons = clean(p->buttons);
    if (stick == STICK_LEFT || stick == STICK_BOTH || stick == STICK_RIGHT) {
        uint8_t x = (p->buttons & LEFT) ? 0 : (p->buttons & RIGHT) ? 255 : 128;
        uint8_t y = (p->buttons & UP) ? 0 : (p->buttons & DOWN) ? 255 : 128;
        if (stick == STICK_RIGHT) { p->rx=x; p->ry=y; out->replace_xy|=2; }
        else { p->lx=x; p->ly=y; out->replace_xy|=1; }
        if (stick != STICK_BOTH) p->buttons &= ~DIRECTIONS;
    }
    /* Gatilhos de placas de luta são chaves digitais. */
    p->l2 = (p->buttons & L2) ? 255 : 0;
    p->r2 = (p->buttons & R2) ? 255 : 0;
}

/* Atalho automático dos controles sem botão Home: segurar SELECT + START.
 * Age na saída já remapeada, então segue a função que o jogador deu ao
 * botão e não a posição do fio.
 *   LIVRE   nada pendente
 *   SOZINHO só o SELECT desceu e ainda não foi mostrado ao console
 *   VISTO   o SELECT passou do prazo e o console já o recebe
 *   CONTA   os dois estão presos, escondidos, contando o tempo
 *   PS      disparou e os dois continuam presos
 *   SOLTAR  disparou, falta soltar o que sobrou
 *   PASSA   não é o atalho, tudo passa até soltar os dois */
enum { HOLD_FREE, HOLD_ALONE, HOLD_SHOWN, HOLD_COUNT, HOLD_PS, HOLD_LEAVE, HOLD_PASS };

static void again(Buttons *b, uint32_t keys, int64_t length, int64_t t)
{
    b->replay = keys;
    b->replay_end = t + (length < REPLAY_MIN ? REPLAY_MIN : length);
}

static void held_home(Buttons *b, uint32_t mask, int64_t t, Mapped *out)
{
    Pad *p = &out->pad;
    if (!mask) {
        /* Perdeu a permissão no meio, por exemplo porque o PS apareceu. */
        b->replay = 0;
        b->replay_end = b->pulse_end = b->first_down = b->hold_at = 0;
        b->hold = HOLD_FREE;
        return;
    }
    uint32_t now = p->buttons & mask;
    int other = !!(p->buttons & ALL_KEYS & ~(mask | DIRECTIONS));
    if (b->replay_end && t >= b->replay_end) {
        b->replay = 0;
        b->replay_end = 0;
    }
    if (b->pulse_end && t >= b->pulse_end) b->pulse_end = 0;
    if (b->wait_up) {
        /* Os botões já estavam presos quando o perfil recomeçou. */
        b->wait_up = 0;
        b->hold = HOLD_PASS;
    }
    if (b->hold == HOLD_ALONE) {
        if (!(now & CREATE)) {
            again(b,CREATE,t - b->first_down,t);
            b->hold = HOLD_FREE;
        } else if (other || t >= b->hold_at) b->hold = HOLD_SHOWN;
    } else if (b->hold == HOLD_COUNT) {
        if (now != mask) {
            /* Soltou antes da hora. Devolver o toque dos dois juntos. */
            int64_t length = t - b->first_down;
            again(b,mask,length < CHORD_GRACE ? length : CHORD_GRACE,t);
            b->hold = HOLD_PASS;
        } else if (other) b->hold = HOLD_PASS;
        else if (t >= b->hold_at) {
            b->hold = HOLD_PS;
            b->pulse_end = t + SHORT_HOME;
            b->replay = 0;
            b->replay_end = 0;
            b->activations++;
        }
    } else if (b->hold == HOLD_PS && now != mask) b->hold = HOLD_LEAVE;
    if (!now || (b->hold == HOLD_SHOWN && !(now & CREATE))) b->hold = HOLD_FREE;
    if (b->hold <= HOLD_SHOWN && now == mask) {
        b->hold = other ? HOLD_PASS : HOLD_COUNT;
        b->first_down = t;
        b->hold_at = t + HOLD_TIME;
    } else if (b->hold == HOLD_FREE && now == CREATE) {
        /* O console abre o menu Criar em um toque deste botão. */
        b->hold = other ? HOLD_SHOWN : HOLD_ALONE;
        b->first_down = t;
        b->hold_at = t + ALONE_GRACE;
    }
    if (b->hold != HOLD_ALONE && b->hold != HOLD_COUNT) b->first_down = b->hold_at = 0;
    uint32_t hide = b->hold == HOLD_ALONE ? (uint32_t)CREATE :
                    b->hold >= HOLD_COUNT && b->hold <= HOLD_LEAVE ? mask : 0;
    p->buttons = (p->buttons & ~hide) | (uint32_t)b->replay;
    out->home_down = b->pulse_end || b->hold == HOLD_PS;
    if (out->home_down) p->buttons |= PS;
}

void buttons_map(Buttons *b, const Config *cfg, const Pad *input, const RawKeys *hid,
                 int64_t t, Mapped *out)
{
    translate(b,cfg,input,hid,t,out);
    if (cfg->home == HOME_AUTO) held_home(b,hid->hold,t,out);
}

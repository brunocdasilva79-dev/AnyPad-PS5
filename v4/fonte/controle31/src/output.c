/* SPDX-License-Identifier: GPL-3.0-or-later
 * Perfil → botões → modo de teste/touchpad → fila do usuário → quadro virtual.
 * As medições da aba Precisão recebem o relatório físico intacto.
 */
#include "profile.h"

Profile profiles[PLAYERS];
static uint32_t sequence;

static void shortcuts(int slot)
{
    Profile *p=&profiles[slot];
    Slot301 *v=&legacy_slots[slot];
    /* O código de origem usa esta propriedade para habilitar os atalhos
     * antigos. Um PS nativo ou um novo Home assume o lugar desses atalhos. */
    v->native=!!(p->native || p->config.home!=HOME_AUTO);
}

/* O atalho automático só existe enquanto nada prova que há um Home. Os
 * controles oficiais sempre têm o botão. Nos demais o protocolo pode prever
 * um bit que a placa não ligou, então vale o primeiro PS recebido. */
static int may_lack_home(const Profile *p)
{
    return p->active && !p->ps_seen && !p->own_home;
}

/* Teclas que o modo automático usa neste controle, ou 0 quando não cabe. */
uint32_t hold_offer(const Profile *p)
{
    if (!may_lack_home(p)) return 0;
    /* O GameCube não tem SELECT, L3 nem R3. Usar Z + START. */
    if (p->protocol==USB_GC) return R1 | OPTIONS;
    return legacy_touch_mode==2 ? 0 : (uint32_t)(CREATE | OPTIONS);
}

/* O modo touchpad 2 já dá outra função a SELECT + START. */
int hold_taken(const Profile *p)
{
    return may_lack_home(p) && p->protocol!=USB_GC && legacy_touch_mode==2;
}

static void refresh_hold(Profile *p)
{
    p->keys.hold=p->config.home==HOME_AUTO ? hold_offer(p) : 0;
}

void reset_inputs(int slot, int wait)
{
    Profile *p=&profiles[slot];
    Slot301 *v=&legacy_slots[slot];
    buttons_clear(&p->buttons,wait);
    p->mapped=(Mapped){.pad={.lx=128,.ly=128,.rx=128,.ry=128}};
    p->accepted=0;
    v->shortcut_until=0;
    v->shortcut=v->hidden=v->ignore_ps=0;
    legacy_tp_clear(slot);
    reset_pending(p->owner);
}

static int add(int slot, const Device *dev, int usb)
{
    int ok=usb_returns(slot) || legacy_add(slot,dev);
    if (!ok || !in_range(slot) || !dev) return ok;
    Profile *p=&profiles[slot];
    reset_pending(p->owner);
    *p=(Profile){.active=1, .revision=1,
                 .original={.lx=128,.ly=128,.rx=128,.ry=128},
                 .mapped={.pad={.lx=128,.ly=128,.rx=128,.ry=128}}};
    if (!sequence) sequence=(uint32_t)legacy_now();
    p->session=++sequence;
    if (!p->session) p->session=++sequence;
    unpack_identity(&p->id,dev,usb,usb?legacy_usb_sub[slot]:0,slot);
    p->native=legacy_slots[slot].native || device_home(dev->vid,dev->pid,dev->name);
    p->arcade=known_arcade(dev->vid,dev->pid);
    /* No cabo o nome é só o do protocolo. Um clone de Xbox ou uma placa de
     * fliperama também recebe "Xbox 360 USB" e pode não ter o botão. */
    p->own_home=!p->arcade && (usb ? report_format(dev->vid,dev->pid)!=SOURCE_NONE :
                               device_home(dev->vid,dev->pid,dev->name));
    p->read_error=profile_load(p)<0;
    if (usb) attach_usb(p,slot);
    else attach_bt(p,slot);
    reset_pending(p->owner);
    motion_reset(&p->imu);
    shortcuts(slot);
    return ok;
}

int ap_add_usb(int slot, const Device *dev) { return add(slot,dev,1); }
int ap_add_bt(int slot, const Device *dev) { return add(slot,dev,0); }

void ap_remove(int slot)
{
    if (in_range(slot)) {
        reset_pending(profiles[slot].owner);
        profiles[slot]=(Profile){0};
        if (usb_waits(slot)) return;
    }
    legacy_remove(slot);
}

void ap_quiet(int slot, const Pad *idle)
{
    if (in_range(slot) && profiles[slot].active) {
        Profile *p=&profiles[slot];
        reset_inputs(slot,1);
        motion_reset(&p->imu);
        p->original=(Pad){.lx=128,.ly=128,.rx=128,.ry=128};
        p->last_buttons=p->last_raw=p->keys.held=0;
        p->clear_hid=1;
    }
    legacy_update(slot,idle);
}

static void remember(Profile *p)
{
    uint32_t b=p->original.buttons;
    if (p->mapped.stick!=STICK_OFF) b |= p->mapped.axis;
    uint32_t physical=p->keys.held;
    uint32_t down=b & ~p->last_buttons, numbered=physical & ~p->last_raw;
    p->last_raw=physical;
    p->last_buttons=b;
    if (!(down | numbered)) return;
    Edge *e=&p->recent[p->downs%INPUT_HISTORY];
    e->seq=++p->downs;
    e->buttons=down;
    e->raw=numbered;
}

/* Uma alavanca de fliperama ligada a um eixo comum só aparece em três
 * posições: centro e os dois fins de curso. Um analógico sempre passa pelo
 * meio. Reconhecer pelo movimento dispensa uma lista de VID e PID, que
 * placas e controles comuns compartilham. */
enum { LEVER_UNKNOWN, LEVER_REST, LEVER_END, LEVER_ANALOG, LEVER_MOVES = 4 };

static int axis_third(uint8_t v)
{
    if (v<=4 || v>=251) return LEVER_END;
    return v>=120 && v<=136 ? LEVER_REST : LEVER_ANALOG;
}

static void watch_lever(Profile *p)
{
    if (!p->keys.available || p->own_home || p->lever_at==LEVER_ANALOG) return;
    /* Já declarada pelo aparelho ou pela lista de modelos. */
    if (p->arcade && p->lever_ends<LEVER_MOVES) return;
    int x=axis_third(p->original.lx), y=axis_third(p->original.ly);
    int now=x>y ? x : y;
    /* Controles com botão ANALOG imitam uma alavanca enquanto ele está
     * desligado. Um valor do meio, mesmo depois, devolve o analógico. */
    if (now==LEVER_ANALOG) p->arcade=0;
    else if (now==LEVER_END && p->lever_at==LEVER_REST && p->lever_ends<LEVER_MOVES &&
             ++p->lever_ends==LEVER_MOVES) p->arcade=1;
    /* Preso em um fim de curso desde o começo não conta como movimento. */
    if (now!=LEVER_END || p->lever_at!=LEVER_UNKNOWN) p->lever_at=(uint8_t)now;
}

void ap_prec(int slot, const Pad *st, int64_t t)
{
    legacy_prec(slot,st,t);
    if (!in_range(slot) || !st) return;
    Profile *p=&profiles[slot];
    if (!p->active) return;
    if (!p->owner) p->owner=st;
    p->original=*st;
    p->last=t;
    ++p->reports;
    ingest(p,st,t);
    watch_lever(p);
    p->keys.arcade=p->arcade;
    refresh_hold(p);
    shortcuts(slot);
}

static int lever_active(const Profile *p)
{
    const Config *c=&p->config;
    uint8_t stick=c->stick==STICK_AUTO ? ((p->arcade || c->lever) ? STICK_DPAD : STICK_OFF) : c->stick;
    if (stick==STICK_OFF) return 0;
    int left=c->lever==LEVER_LEFT || c->lever==LEVER_AUTO;
    int right=c->lever==LEVER_RIGHT || (c->lever==LEVER_AUTO && p->arcade && p->buttons.seen_right);
    const Pad *o=&p->original;
    if (left && (o->lx<=87 || o->lx>=169 || o->ly<=87 || o->ly>=169)) return 1;
    if (right && (o->rx<=87 || o->rx>=169 || o->ry<=87 || o->ry>=169)) return 1;
    return 0;
}

/* Uma placa sem PS, L3 e R3 também precisa conseguir sair do teste. */
static int leaving_test(int slot)
{
    const Profile *p=&profiles[slot];
    return p->active && p->accepted && legacy_test[slot] &&
           p->config.home==HOME_AUTO && p->mapped.home_down;
}

int ap_mute(int slot, uint32_t buttons, int64_t t)
{
    Profile *p=&profiles[slot];
    uint32_t drain_btn=buttons;
    /* Ao sair do teste, a alavanca e os botões além do 16 também precisam ser
     * soltos. Se o tempo acabou, quem encerra o teste é a chamada abaixo. */
    int64_t until=legacy_test[slot];
    int leaving=until ? until<t : legacy_drain[slot]!=0;
    if (p->active && leaving && (p->keys.held || lever_active(p))) drain_btn |= 1u;
    if (leaving_test(slot)) drain_btn |= PS;
    int muted=legacy_mute(slot,drain_btn,t);
    if (!p->active) return muted;
    if (p->muted!=muted) {
        int wait=!muted && (p->last_buttons || p->last_raw);
        reset_inputs(slot,wait);
        p->muted=!!muted;
    }
    /* No teste, reconhecer o atalho apenas para mostrar a prévia no painel.
     * Uma vez encerrado, nenhum pulso do teste acompanha o próximo quadro. */
    buttons_map(&p->buttons,&p->config,&p->original,&p->keys,t,&p->mapped);
    if ((p->mapped.pad.buttons & PS) && !p->mapped.home_down) {
        /* Sem Home no descritor, o PS veio de um botão numerado, um palpite
         * do mapa genérico que o jogador ainda pode trocar de função. */
        p->native=1;
        p->ps_seen=p->keys.available && !p->keys.home ? PS_GUESSED : PS_REAL;
        shortcuts(slot);
    }
    p->accepted=1;
    remember(p);
    return muted;
}

uint32_t ap_tp(int slot, uint32_t raw, int64_t t)
{
    Profile *p=&profiles[slot];
    if (p->active && p->accepted)
        raw=p->muted ? 0 : p->mapped.pad.buttons;
    return legacy_tp_map(slot,raw,t);
}

static void apply_axes(const Mapped *m, Pad *out)
{
    out->l2=m->pad.l2;
    out->r2=m->pad.r2;
    if (m->replace_xy&1) {
        out->lx=m->pad.lx;
        out->ly=m->pad.ly;
    }
    if (m->replace_xy&2) {
        out->rx=m->pad.rx;
        out->ry=m->pad.ry;
    }
}

static uint8_t recenter_axis(uint8_t raw, int off)
{
    if (!off) return raw;
    int c=128+off, v;
    if (raw>=c) {
        int hi=255-c;
        v=hi>0 ? 128+((int)(raw-c)*127+hi/2)/hi : 255;
    } else {
        v=c>0 ? 128-((int)(c-raw)*128+c/2)/c : 0;
    }
    return (uint8_t)(v<0 ? 0 : v>255 ? 255 : v);
}

static void filter_stick(uint8_t *x, uint8_t *y, const int *st)
{
    int dz=st[0]>=0 && st[0]<=30 ? st[0] : 0;
    int adz=st[1]>=0 && st[1]<=30 ? st[1] : 0;
    int reach=st[2]>=50 && st[2]<=100 ? st[2] : 100;
    legacy_stick_filter(x,y,dz,adz,reach);
}

void ap_out(int slot, Pad *out, int64_t t)
{
    Profile *p=&profiles[slot];
    if (p->active && p->accepted && !p->muted) {
        if (!(p->mapped.replace_xy&1) && (p->stick_off[0] || p->stick_off[1])) {
            uint8_t x=recenter_axis(p->original.lx,p->stick_off[0]);
            uint8_t y=recenter_axis(p->original.ly,p->stick_off[1]);
            filter_stick(&x,&y,legacy_sticks);
            out->lx=x;
            out->ly=y;
        }
        if (!(p->mapped.replace_xy&2) && (p->stick_off[2] || p->stick_off[3])) {
            uint8_t x=recenter_axis(p->original.rx,p->stick_off[2]);
            uint8_t y=recenter_axis(p->original.ry,p->stick_off[3]);
            filter_stick(&x,&y,legacy_sticks+3);
            out->rx=x;
            out->ry=y;
        }
        apply_axes(&p->mapped,out);
        out->has_motion=motion_fresh(&p->imu,t);
    }
    legacy_out_put(slot,out,t);
}

static void release(int slot, int64_t t)
{
    Out301 *o=&legacy_out[slot];
    o->state=(Pad){.lx=128,.ly=128,.rx=128,.ry=128,
                   .has_battery=o->state.has_battery,.battery_pct=o->state.battery_pct,
                   .charging=o->state.charging};
    o->arrived=t;
    legacy_out_send(slot,o,t);
    legacy_overlay(slot,&o->state,t);
}

static int button_changes(const Config *a, const Config *b)
{
    if (a->home!=b->home || a->count!=b->count || a->long_press!=b->long_press ||
        a->stick!=b->stick || a->lever!=b->lever || a->interval!=b->interval) return 1;
    for (int i=0; i<a->count; ++i) if (a->keys[i]!=b->keys[i]) return 1;
    for (int i=0; i<INPUTS; ++i) if (a->map[i]!=b->map[i]) return 1;
    return 0;
}

void apply_config(int slot, const Config *next, int64_t t)
{
    Profile *p=&profiles[slot];
    int controls=button_changes(&p->config,next);
    int format=p->config.mode!=next->mode;
    if (p->config.auto_zero!=next->auto_zero) p->imu.still=(Still){0};
    p->config=*next;
    ++p->revision;
    p->read_error=0;
    shortcuts(slot);
    if (format) {
        motion_reset(&p->imu);
        if (p->id.usb) usb_motion_mode(p,slot);
    } else p->imu.cal=(Calibration){0};
    if (controls) {
        if (p->ps_seen==PS_GUESSED) p->ps_seen=0;
        refresh_hold(p);
        int wait=p->original.buttons || p->keys.held || p->mapped.axis;
        reset_inputs(slot,wait);
        release(slot,t);
    } else if (format && legacy_out[slot].state.has_motion) {
        legacy_out[slot].state.has_motion=0;
        legacy_out[slot].arrived=t;
        legacy_out_send(slot,&legacy_out[slot],t);
    }
}

void ap_tick(int slot, int64_t t)
{
    Profile *p=&profiles[slot];
    Out301 *o=&legacy_out[slot];
    if (!p->active) {
        legacy_tp_tick(slot,t);
        return;
    }
    calibration_expire(&p->imu,t);
    if (p->protocol==USB_SWITCH) usb_late_init(p,slot,t);
    if ((legacy_test[slot] || legacy_drain[slot]) && !p->muted) {
        /* Há placas HID que só enviam relatório se algo mudou. */
        p->muted=1;
        uint8_t prev_axis=p->mapped.axis;
        int wait=p->original.buttons || p->keys.held || prev_axis;
        reset_inputs(slot,wait);
        p->mapped.axis=prev_axis;
        release(slot,t);
        return;
    }
    if (!p->accepted) return;
    int due=buttons_due(&p->buttons,t);
    if (due) buttons_map(&p->buttons,&p->config,&p->original,&p->keys,t,&p->mapped);
    if (leaving_test(slot)) legacy_mute(slot,PS,t);
    if (p->muted) return;
    int stale=o->state.has_motion && !motion_fresh(&p->imu,t);
    if (!due && !stale) {
        legacy_tp_tick(slot,t);
        return;
    }
    Pad next=o->state;
    if (stale) next.has_motion=0;
    if (due) {
        next.buttons=legacy_tp_map(slot,p->mapped.pad.buttons,t);
        apply_axes(&p->mapped,&next);
    }
    Pad *old=&o->state;
    if (next.buttons==old->buttons && next.lx==old->lx && next.ly==old->ly &&
        next.rx==old->rx && next.ry==old->ry && next.l2==old->l2 &&
        next.r2==old->r2 && !stale) return;
    o->state=next;
    o->arrived=t;
    legacy_out_send(slot,o,t);
    legacy_overlay(slot,&o->state,t);
}

int ap_insert(int handle, void *frame)
{
    /* O chamador já preencheu o quadro de 120 bytes, incluindo o relógio
     * monotônico. Só substituir os 40 bytes reservados ao movimento. */
    for (int slot=0; slot<PLAYERS && frame; ++slot) {
        const Slot301 *v=&legacy_slots[slot];
        if (v->status!=3 || v->handle!=handle) continue;
        const Profile *p=&profiles[slot];
        if (p->active && p->accepted && !p->muted && p->imu.tracking &&
            p->config.mode!=IMU_OFF && !legacy_test[slot] && !legacy_drain[slot]) {
            uint8_t *data=frame;
            int64_t timestamp;
            __builtin_memcpy(&timestamp,data+80,8);
            Pose pose=p->imu.pose;
            /* Se o último pacote se perdeu, manter inclinação e gravidade.
             * Nenhum valor de velocidade residual é reenviado ao jogo. */
            if (!v->state.has_motion || !motion_fresh(&p->imu,timestamp))
                pose.rad[0]=pose.rad[1]=pose.rad[2]=0.f;
            __builtin_memcpy(data+12,&pose,sizeof pose);
        }
        break;
    }
    return os_insert(handle,frame);
}

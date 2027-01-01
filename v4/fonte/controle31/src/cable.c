/* SPDX-License-Identifier: GPL-3.0-or-later
 * Aparelho USB que sai e volta. Muitos receptores sem fio reiniciam sozinhos, e
 * nos registros do console voltaram em 1 a 3,5 s. O jogo via o controle sumir e
 * depois entrar outro. Agora o controle virtual espera, com tudo solto, e o
 * mesmo aparelho volta para ele.
 */
#include "profile.h"

enum { KEPT=5000000, LOOK=250000 };        /* microssegundos */
typedef struct { int64_t until; uint16_t vid, pid; uint8_t sub, native; } Absent;
static Absent absent[PLAYERS];
static int leaving, back;                  /* back: vaga reencontrada mais um */

static uint16_t half(const uint8_t *d, int at) { return *(const uint16_t *)(d+at); }

/* O aparelho parou de responder. */
void ap_usb_gone(int index)
{
    enum { VID=6, PID=8, SEATS=0x14, PLAYING=3 };
    uint8_t *d=legacy_usb_devices[index];
    int64_t t=legacy_now();
    for (int i=0; i<*(const int *)(d+SEATS) && i<PLAYERS; ++i) {
        const uint8_t *s=seat_at(d,i);
        int slot=s[1];
        if (!s[0] || !in_range(slot) || legacy_slots[slot].status!=PLAYING) continue;
        legacy_usb_fault(d,i,t);
        absent[slot]=(Absent){.until=t+KEPT, .vid=half(d,VID), .pid=half(d,PID),
                              .sub=(uint8_t)i, .native=profiles[slot].native};
        legacy_log("usb pad %d: device gone, virtual pad kept for %d s",slot+1,KEPT/1000000);
    }
    leaving=1;
    legacy_usb_close(index);
    leaving=0;
}
/* Verdadeiro quando o controle virtual desta vaga fica esperando. */
int usb_waits(int slot)
{
    if (leaving && absent[slot].until) return 1;
    absent[slot].until=0;
    return 0;
}

/* Vaga para um aparelho novo. O que voltou usa a dele. */
int ap_usb_slot(int index, int sub)
{
    const uint8_t *d=legacy_usb_devices[index];
    int oldest=-1;
    for (int s=0; s<PLAYERS; ++s) {
        const Absent *a=&absent[s];
        if (!a->until) continue;
        if (a->vid==half(d,6) && a->pid==half(d,8) && a->sub==sub) {
            legacy_usb_index[s]=(uint8_t)(index+1);
            legacy_usb_sub[s]=(uint8_t)sub;
            back=s+1;
            return s;
        }
        if (oldest<0 || a->until<absent[oldest].until) oldest=s;
    }
    int slot=legacy_usb_slot(index,sub);
    if (slot>=0 || oldest<0) return slot;
    absent[oldest].until=0;
    legacy_remove(oldest);
    return legacy_usb_slot(index,sub);
}
/* Verdadeiro quando o controle virtual que esperava é deste aparelho. */
int usb_returns(int slot)
{
    int same=back==slot+1;
    back=0;
    if (!in_range(slot) || !absent[slot].until) return 0;
    int ms=(int)((legacy_now()-absent[slot].until+KEPT)/1000);
    absent[slot].until=0;
    if (!same) {
        legacy_remove(slot);
        return 0;
    }
    legacy_slots[slot].native=absent[slot].native;
    legacy_log("usb pad %d: same device back after %d ms",slot+1,ms);
    return 1;
}

/* Com alguém ausente, procurar quatro vezes por segundo, e não a cada 1,5 s. */
void ap_usb_scan(int64_t t)
{
    int waiting=0;
    for (int s=0; s<PLAYERS; ++s) {
        if (!absent[s].until) continue;
        if (t<absent[s].until) { waiting=1; continue; }
        absent[s].until=0;
        legacy_remove(s);
    }
    if (waiting && !legacy_scanning && legacy_next_scan>t+LOOK) legacy_next_scan=t+LOOK;
    legacy_usb_scan(t);
}

/* A cada controle novo, a 3.0.1 lê o registro do sistema e copiava tudo, linha
 * por linha. Eram centenas, e o laço parava por até 0,6 s. Ficam as de USB. */
void ap_system_line(const char *fmt, const char *line)
{
    for (const char *c=line; *c; ++c)
        if (!os_ncmp(c,"usb",3) || !os_ncmp(c,"ugen",4)) {
            legacy_log(fmt,line);
            return;
        }
}

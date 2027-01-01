/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef AP31_PROFILE_H
#define AP31_PROFILE_H
#include "base301.h"

/* Campos explícitos para disco e HTTP, independentes do alinhamento do C. */
enum { OFFSET_SIZE = 12, INPUT_HISTORY = 12 };
enum { PS_GUESSED = 1, PS_REAL };

typedef struct {
    uint16_t vid, pid;
    uint8_t usb, sub, copy;
    uint32_t unit;
} Identity;

typedef struct {
    uint32_t seq, buttons, raw;
} Edge;

typedef struct {
    Identity id;
    Config config;
    uint32_t session, revision;
    const Pad *owner;
    Pad original;
    RawKeys keys;
    Buttons buttons;
    Mapped mapped;
    Factory factory;
    SwitchSticks sticks;
    Motion imu;
    uint32_t reports, downs, last_raw, last_buttons;
    int64_t last;
    Edge recent[INPUT_HISTORY];
    uint8_t active, protocol, native, arcade, muted, read_error, accepted;
    uint8_t switch_attempts, switch_sent, switch_cal, clear_hid, steam_started;
    uint8_t own_home, ps_seen;  /* oficial com botão PS, PS já recebido nesta conexão */
    uint8_t lever_at, lever_ends, switch_bad_cal;
    int8_t stick_off[4];        /* deslocamento de centro salvo por controle (LX,LY,RX,RY) */
} Profile;

extern Profile profiles[PLAYERS];
static inline int in_range(int slot) { return (unsigned)slot < PLAYERS; }

void unpack_identity(Identity *id, const Device *pad, int usb, int sub, int slot);
int profile_load(Profile *p);
int profile_write(const Profile *p, const Config *c);
void stick_center_load(Profile *p);
int stick_center_save(const Profile *p);
void apply_config(int slot, const Config *next, int64_t t);
void reset_inputs(int slot, int wait);
void reset_pending(const Pad *owner);
uint32_t hold_offer(const Profile *p);
int hold_taken(const Profile *p);
void ingest(Profile *p, const Pad *st, int64_t t);
uint8_t *usb_device(int slot);
void attach_usb(Profile *p, int slot);
void attach_bt(Profile *p, int slot);
void usb_motion_mode(Profile *p, int slot);
void usb_late_init(Profile *p, int slot, int64_t t);
int ap_usb_next(uint8_t *d, unsigned transfer, uint32_t size);
void ap_usb_push(uint8_t *seat);
/* Aparelho USB que saiu: a vaga espera, ou o mesmo aparelho voltou. */
int usb_waits(int slot);
int usb_returns(int slot);
void board_report(const Hid *ctx, const uint8_t *d, int n);
uint8_t *board_other(const Hid *ctx, int id);
int board_seats(int slot);
int board_stick(int slot);
#endif

/* SPDX-License-Identifier: GPL-3.0-or-later
 * Interface privada da versão fornecida. Nunca usar com outro ELF.
 * Os endereços são resolvidos pelo linker. As declarações são RIP-relative. */
#ifndef AP31_BASE_H
#define AP31_BASE_H
#include "hid.h"

typedef struct {
    int status, reserved, handle, reserved2;
    uint64_t device;
    Pad state;
    uint32_t pad;
    int64_t shortcut_until;
    int shortcut, native, hidden, ignore_ps, seen, sent;
} Slot301;
typedef struct {
    Pad state;
    uint8_t spare[20];
    int pending, moving;
    uint32_t buttons, reserved;
    int64_t arrived, sent, next, due;
} Out301;
/* Resultado da leitura do descritor de configuração, até quatro interfaces. */
typedef struct {
    int protocol;
    uint8_t iface, in, out, spare;
    uint16_t in_size, out_size;
    int count;
    uint8_t hid, external;
    uint8_t ifaces[PLAYERS], ins[PLAYERS], outs[PLAYERS];
    uint16_t in_sizes[PLAYERS], out_sizes[PLAYERS];
} Match;
_Static_assert(sizeof(Match)==0x30 && offsetof(Match,count)==0xc && offsetof(Match,hid)==0x10 &&
               offsetof(Match,ifaces)==0x12 && offsetof(Match,ins)==0x16 &&
               offsetof(Match,outs)==0x1a && offsetof(Match,in_sizes)==0x1e &&
               offsetof(Match,out_sizes)==0x26, "interfaces escolhidas na 3.0.1");
_Static_assert(sizeof(Slot301)==0x68 && offsetof(Slot301,native)==0x54 &&
               offsetof(Slot301,state)==0x18 && offsetof(Slot301,hidden)==0x58, "vpad 3.0.1");
_Static_assert(sizeof(Out301)==0x70 && offsetof(Out301,arrived)==0x50, "fila 3.0.1");

extern Slot301 legacy_slots[PLAYERS];
extern Out301 legacy_out[PLAYERS];
extern int64_t legacy_test[PLAYERS];
extern int legacy_drain[PLAYERS];
extern int legacy_touch_mode;   /* 0 desligado, 1 SELECT, 2 SELECT + START */
extern int legacy_sticks[6];
extern uint8_t legacy_usb_index[PLAYERS], legacy_usb_sub[PLAYERS];
extern uint8_t *legacy_host;
extern const uint8_t legacy_bt_generic[];
extern uint8_t legacy_usb_devices[PLAYERS][0x2728];
/* Áreas do aparelho USB: cabeçalho e quatro jogadores em seguida. */
enum { HEAD = 0x5c8, SEAT = 0x858 };
_Static_assert(HEAD+PLAYERS*SEAT==sizeof legacy_usb_devices[0], "aparelho USB da 3.0.1");
static inline uint8_t *seat_at(uint8_t *device, int seat) { return device + HEAD + SEAT*seat; }
extern int legacy_scanning;
extern int64_t legacy_next_scan;
extern int64_t legacy_now(void);
extern void legacy_log(const char *fmt, ...);
extern int legacy_add(int slot, const Device *dev);
extern void legacy_remove(int slot);
extern void legacy_update(int slot, const Pad *p);
extern void legacy_prec(int slot, const Pad *p, int64_t t);
extern int legacy_mute(int slot, uint32_t buttons, int64_t t);
extern void legacy_tp_clear(int slot);
extern uint32_t legacy_tp_map(int slot, uint32_t buttons, int64_t t);
extern void legacy_tp_tick(int slot, int64_t t);
extern void legacy_out_put(int slot, const Pad *p, int64_t t);
extern void legacy_out_send(int slot, Out301 *out, int64_t t);
extern void legacy_overlay(int slot, const Pad *p, int64_t t);
extern void legacy_stick_filter(uint8_t *x, uint8_t *y, int dz, int adz, int reach);
extern int legacy_setup(Hid *, const uint8_t *, int, unsigned, unsigned, const char *);
extern int legacy_parse(Hid *, const uint8_t *, int, Pad *);
extern int legacy_bt4(void *, const uint8_t *, int, Pad *);
extern int legacy_bt5(void *, const uint8_t *, int, Pad *);
extern int legacy_bt_switch(void *, const uint8_t *, int, Pad *);
extern int legacy_usb4(const uint8_t *, int, Pad *);
extern int legacy_usb3(const uint8_t *, int, Pad *);
extern int legacy_usb_switch(const uint8_t *, int, Pad *);
extern int legacy_usb_steam(const uint8_t *, int, Pad *);
extern void legacy_usb_init(uint8_t *, int sub, int64_t t);
extern int legacy_usb_send(uint8_t *, uint8_t *, const uint8_t *, int n);
extern int legacy_usb_match(const uint8_t *device, const uint8_t *config, int n, Match *);
extern int legacy_usb_hid(int fd, const uint8_t *device, Match *, Hid *);
extern int legacy_usb_open(int index, int fd, int bus, int address, const uint8_t *device, Match *);
extern int legacy_usb_start(uint8_t *, unsigned transfer, uint32_t n);
extern void legacy_usb_register(uint8_t *, int index, int seat);
extern void legacy_usb_push(uint8_t *seat);
extern void legacy_usb_report(uint8_t *, int index, int lane, const uint8_t *, int n);
extern void legacy_usb_fault(uint8_t *, int seat, int64_t t);
extern void legacy_usb_close(int index);
extern int legacy_usb_slot(int index, int sub);
extern void legacy_usb_scan(int64_t t);
extern int legacy_control(int fd, uint8_t type, uint8_t req, uint16_t value,
                          uint16_t index, void *buf, uint16_t n);
extern void legacy_route(void *client,int status,const char *ctype,const char *body,
                         long n,const char *frame);
extern void legacy_respond(void *, int, const char *, const char *, long);

/* Bluetooth dividido com o console. */
typedef struct {
    int64_t begin, until;
    int count, repeated;
    uint8_t spare[5], released, spare2[2];
} Stream301;
_Static_assert(sizeof(Stream301)==0x20 && offsetof(Stream301,released)==0x1d, "ritmo dos relatórios 3.0.1");
typedef struct {
    const struct { int (*command)(void *,int,const void *,int); } *calls;
    void *device;
} Transport301;
enum { PROFILE_DS4, PROFILE_DS5, PROFILE_XBOX, PROFILE_SWITCH, PROFILE_GENERIC, PROFILE_SIZE=64 };
extern const uint8_t legacy_profiles[][PROFILE_SIZE];
extern int legacy_mode, legacy_scan_kind, legacy_shared;
extern int64_t legacy_pause_end;
extern uint8_t *legacy_scan_host;
extern Stream301 legacy_stream[PLAYERS];
extern int64_t legacy_ms(void);
extern int legacy_send_cmd(void *host, int op, const void *, int n);
extern void legacy_le_poll(void *host, int64_t now);
extern void legacy_le_meta(uint8_t *host, const uint8_t *d, int n);
extern void legacy_le_frame(uint8_t *host, uint8_t *link, int cid, const uint8_t *d, int n);
extern void legacy_le_step(void *host, uint8_t *link, int64_t now);
extern void legacy_smp_step(uint8_t *host, uint8_t *link, int64_t now);
extern void legacy_event(void *stream, const uint8_t *, int n, int64_t now, const void *done, void *usb);
extern int legacy_data(void *usb, uint8_t *, int size);
extern int legacy_scan_wanted(void *host);
extern void legacy_silence(uint8_t *host, int64_t now);
extern void legacy_init_tick(void *host, uint8_t *link, int64_t now);
extern int legacy_l2_send(void *host, uint8_t *link, int channel, const uint8_t *, int n);
extern uint8_t *legacy_link_by_addr(void *host, const uint8_t *address);
extern const void *legacy_profile_find(int vid, int pid);
extern void legacy_notify(const char *fmt, ...);
extern const char *legacy_text(int);
extern int legacy_bt_state(void *host);
extern void legacy_bt_stop(void *usb, int base, int count);
extern int legacy_bt_start(void *usb, int xfer, int len);
extern void legacy_profile_switch(const char *line, int64_t now);
extern int legacy_bt_idle_ok(const uint8_t *host);
extern void legacy_bt_stats(void *usb, int64_t now);
extern int legacy_bt_wait(int64_t us);

typedef struct APFile APFile;
extern int (*const os_insert)(int,void *);
extern int (*const os_print)(char *,size_t,const char *,...);
extern APFile *(*const os_open)(const char *, const char *);
extern int (*const os_close)(APFile *);
extern size_t (*const os_read)(void *,size_t,size_t,APFile *);
extern size_t (*const os_write)(const void *,size_t,size_t,APFile *);
extern int (*const os_seek)(APFile *,long,int);
extern void *(*const os_alloc)(size_t);
extern void (*const os_free)(void *);
extern int (*const os_rename)(const char *, const char *);
extern int (*const os_remove)(const char *);
extern int (*const os_cmp)(const char *, const char *);
extern int (*const os_ncmp)(const char *, const char *,size_t);
extern size_t (*const os_len)(const char *);
extern void *(*const os_copy)(void *,const void *,size_t);
extern void *(*const os_fill)(void *,int,size_t);
#endif

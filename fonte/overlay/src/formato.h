/*
 * AnyPad: the controller on the screen, over any game.
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * What the three parts say to each other, always inside the console (127.0.0.1, UDP):
 *   AnyPad (the panel and the controllers)  -> drawing part : PadMsg, one per change
 *   overlay program (reads overlay.cfg)     -> drawing part : CfgMsg, twice a second
 *   drawing part (lives in the system UI)   -> program      : StatMsg, once a second
 * inject.c has its own copy of PadMsg (test_v2.c compares both, so this file is C and C++).
 */
#pragma once

#include <assert.h>
#include <stdint.h>

#define OV_VERSION "v4"
#define OV_DRAW_PORT 39140
#define OV_CTL_PORT 39141

#define OV_PAD_MAGIC 0x31645041u   /* "APd1" */
#define OV_CFG_MAGIC 0x31635041u   /* "APc1" */
#define OV_STAT_MAGIC 0x31735041u  /* "APs1" */
#define OV_READY_MAGIC 0x31725041u /* "APr1": drawing part ready in SceShellUI */
#define OV_STAGE_MAGIC 0x31675041u /* "APg1": drawing part stage update */
#define OV_LOG_MAGIC 0x316c5041u   /* "APl1": drawing part log line */
#define OV_HEALTH_MAGIC 0x31685041u /* "APh1": como vai o desenho, uma vez por segundo */
/* AnyPad to the program, these four bytes alone */
#define OV_BYE_MAGIC 0x31625041u  /* "APb1": AnyPad closes, and the overlay with it */
#define OV_STAY_MAGIC 0x31735942u /* "BYs1": another AnyPad is here: never mind the goodbye */

/* the PC tests put these two somewhere else */
#ifndef OV_DATA_DIR
#define OV_DATA_DIR "/data/anypad"
#define OV_TMP_DIR "/system_tmp"
#endif
#ifndef OV_CFG_FILE
#define OV_CFG_FILE OV_DATA_DIR "/overlay.cfg"
#endif
#define OV_TRY_FILE OV_DATA_DIR "/overlay.try"
#define OV_LOG_FILE OV_DATA_DIR "/anypad.log"
#ifndef OV_STATUS_FILE
#define OV_STATUS_FILE OV_DATA_DIR "/overlay.st"
#endif
#define OV_MARKER_FILE OV_TMP_DIR "/anypad_overlay.pid"
#define OV_DRAW_LOG OV_TMP_DIR "/anypad_overlay.log"
#define OV_STAGE_FILE OV_TMP_DIR "/anypad_overlay.stage"
#define OV_DIR_FILE OV_TMP_DIR "/anypad_overlay.dir"

/* the buttons, with the same bits as the PS5's own controller library */
enum {
    OB_CREATE = 0x1, OB_L3 = 0x2, OB_R3 = 0x4, OB_OPTIONS = 0x8,
    OB_UP = 0x10, OB_RIGHT = 0x20, OB_DOWN = 0x40, OB_LEFT = 0x80,
    OB_L2 = 0x100, OB_R2 = 0x200, OB_L1 = 0x400, OB_R1 = 0x800,
    OB_TRIANGLE = 0x1000, OB_CIRCLE = 0x2000, OB_CROSS = 0x4000, OB_SQUARE = 0x8000,
    OB_PS = 0x10000, OB_TOUCH = 0x100000,
};

typedef struct PadMsg {
    uint32_t magic;
    uint8_t slot;          /* 0 to 3 */
    uint8_t on;            /* 0: this controller left */
    uint8_t touch;         /* bit 0 and bit 1: a finger on the touchpad */
    uint8_t home;          /* 1: AnyPad turns this controller's L3 + R3 into the PS button */
    uint32_t buttons;
    uint8_t lx, ly, rx, ry, l2, r2, zero2[2];
    uint16_t x[2], y[2];   /* the fingers, on 1920 x 1080 */
} PadMsg;
static_assert(sizeof(PadMsg) == 28, "PadMsg");

/* where the controller stays: the order of the page's little screen */
enum { OV_TL, OV_T, OV_TR, OV_L, OV_R, OV_BL, OV_B, OV_BR, OV_POSITIONS };

typedef struct CfgMsg {
    uint32_t magic;
    uint8_t on, pos, size, opacity; /* size 0 to 2; opacity 20 to 100 */
    uint32_t stamp;                 /* changes each time the settings are saved */
} CfgMsg;
static_assert(sizeof(CfgMsg) == 12, "CfgMsg");

/* os dois ultimos: o desenho saiu da tela sozinho, por pesar demais ou porque a interface recusou */
enum { OV_ST_NOGAME, OV_ST_SHOWN, OV_ST_HIDDEN, OV_ST_LOADING, OV_ST_HEAVY, OV_ST_REFUSED };

/* onde o desenho está neste momento. Zero: fora dele, a interface está cuidando da vida dela */
enum { OV_STEP_OUT, OV_STEP_SCENE, OV_STEP_PAD, OV_STEP_PICTURES, OV_STEP_MOVE, OV_STEPS };

typedef struct StatMsg {
    uint32_t magic;
    int32_t pid;           /* the system UI's */
    uint8_t state;         /* OV_ST_* */
    uint8_t source;        /* 0 to 3: AnyPad's controller; 4: the PS5's; 255: none yet */
    uint8_t direct;        /* 1: drawn from the UI's own update; a v2 também usava 0, de outra thread */
    uint8_t zero;
    uint32_t frames;
    uint16_t width, height;
} StatMsg;
static_assert(sizeof(StatMsg) == 20, "StatMsg");

/*
 * A caixa-preta. O programa fica fora da interface: se ela travar, é ele quem conta onde. Estes
 * números dizem se ela parou dentro do nosso desenho e quanto ele custa.
 */
typedef struct HealthMsg {
    uint32_t magic;
    int32_t pid;           /* a interface */
    uint32_t frames;       /* desenhos feitos até agora */
    uint32_t spent_us;     /* tempo gasto neles desde a última mensagem, somado */
    uint32_t worst_us;     /* e o mais demorado */
    uint16_t builds;       /* quantas vezes as figuras foram postas na tela */
    uint16_t refused;      /* quantas vezes a interface recusou algo */
    uint8_t step;          /* OV_STEP_*: onde está agora */
    uint8_t worst_step;    /* onde estava no mais demorado */
    uint8_t zero[2];
} HealthMsg;
static_assert(sizeof(HealthMsg) == 28, "HealthMsg");

typedef struct ReadyMsg {
    uint32_t magic;
    int32_t pid;
} ReadyMsg;
static_assert(sizeof(ReadyMsg) == 8, "ReadyMsg");

typedef struct StageMsg {
    uint32_t magic;
    int32_t pid;
    char stage[48];
} StageMsg;
static_assert(sizeof(StageMsg) == 56, "StageMsg");

typedef struct LogMsg {
    uint32_t magic;
    int32_t pid;
    char line[240];
} LogMsg;
static_assert(sizeof(LogMsg) == 248, "LogMsg");

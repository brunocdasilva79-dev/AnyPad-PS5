#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#ifndef DZ_FILE
#define DZ_FILE "/tmp/deadzone"
#endif
#ifndef TP_FILE
#define TP_FILE "/tmp/touchpad"
#endif
#ifndef DS4_FILE
#define DS4_FILE "/tmp/ds4_ms"
#endif
#ifndef ST_FILE
#define ST_FILE "/tmp/sticks"
#endif
typedef struct {
    uint32_t buttons; uint8_t lx, ly, rx, ry; uint8_t l2, r2; uint8_t has_motion;
    int16_t gyro[3], accel[3]; uint8_t has_touch; struct { uint8_t down; uint16_t x, y; } touch[2];
    uint8_t has_battery; uint8_t battery_pct, charging;
} pad_state;
int fx_generic_setup(void *ctx, const uint8_t *desc, int len, uint16_t vid, uint16_t pid, const char *map_dir);
int fx_generic_parse(void *ctx, const uint8_t *rep, int len, pad_state *st);
int fx_scan_enable(void *h, unsigned op, const uint8_t *p, int len);
void fx_le_poll(void *h, long now);
extern long g_now; extern int g_ncmd, g_cmds[64][2], g_classic, g_lepoll; extern unsigned char g_cmdp[64][8];
static int g_fail;
#define CHECK(c) do { if (!(c)) { printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); g_fail++; } } while (0)
static void reset(pad_state *s){ memset(s,0,sizeof *s); s->lx=s->ly=s->rx=s->ry=128; }
enum { PAD_CREATE=1, PAD_OPTIONS=8, PAD_UP=0x10, PAD_RIGHT=0x20, PAD_DOWN=0x40, PAD_LEFT=0x80, PAD_L2=0x100, PAD_R2=0x200, PAD_L1=0x400, PAD_R1=0x800, PAD_TRIANGLE=0x1000, PAD_CIRCLE=0x2000, PAD_CROSS=0x4000, PAD_SQUARE=0x8000, PAD_PS=0x10000 };
static void put16(unsigned char *p, unsigned v){ p[0]=v; p[1]=v>>8; }
static const unsigned char k_desc[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01,
    0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x04,
    0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35, 0x81, 0x02,
    0x15, 0x00, 0x25, 0x07, 0x75, 0x04, 0x95, 0x01, 0x09, 0x39, 0x81, 0x42,
    0x75, 0x04, 0x95, 0x01, 0x81, 0x03,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0F, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0F, 0x81, 0x02,
    0x75, 0x01, 0x95, 0x01, 0x81, 0x03,
    0x05, 0x02, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x02, 0x09, 0xC5, 0x09, 0xC4, 0x81, 0x02,
    0x85, 0x02, 0x05, 0x0C, 0x0A, 0x23, 0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,
    0x75, 0x07, 0x95, 0x01, 0x81, 0x03, 0xC0,
};
static const unsigned char k_desc_cheap[] = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x03,
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0xC0,
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01, 0x09, 0x01, 0xA1, 0x00,
    0x15, 0x00, 0x25, 0x00, 0x75, 0x08, 0x95, 0x02, 0x09, 0x30, 0x09, 0x31, 0x81, 0x02, 0xC0,
    0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x04, 0x09, 0x90, 0x09, 0x91, 0x09, 0x92, 0x09, 0x93, 0x81, 0x02,
    0x75, 0x04, 0x95, 0x01, 0x81, 0x03,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x10, 0x15, 0x01, 0x25, 0x10, 0x75, 0x08, 0x95, 0x02, 0x81, 0x00,
    0x85, 0x02, 0x05, 0x0C, 0x19, 0x00, 0x2A, 0xFF, 0x03, 0x15, 0x00, 0x26, 0xFF, 0x03, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00,
    0xC0,
};
/* 4-way hat with logical 0..3, Menu key, 16-bit signed axes */
static const unsigned char k_desc_hat4[] = {
    0x05, 0x01, 0x09, 0x04, 0xA1, 0x01,
    0x16, 0x00, 0x80, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x02, 0x09, 0x30, 0x09, 0x31, 0x81, 0x02,
    0x15, 0x00, 0x25, 0x03, 0x75, 0x02, 0x95, 0x01, 0x09, 0x39, 0x81, 0x42,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x04, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x04, 0x81, 0x02,
    0x05, 0x0C, 0x09, 0x40, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x75, 0x01, 0x95, 0x01, 0x81, 0x03,
    0xC0,
};
int32_t fx_bind(uint64_t dev, int32_t user);
void fx_route(void *client, int status, const char *ctype, const char *body, long len, char *frame);
extern int32_t g_bind_ret, g_bind_user, g_main_user; extern uint64_t g_bind_dev; extern int g_nbind;
extern int g_resp_status; extern char g_resp_body[16384]; extern long g_resp_len;
void req(const char *method, const char *path)
{
    static char fr[0x400]; char *frame = fr + 0x300;
    memset(fr, 0, sizeof fr); strcpy(frame - 0x1d0, path); strcpy(frame - 0x48, method);
    g_resp_status = 0; fx_route((void *)1, 404, "application/json", "{\"error\":\"not found\"}", 21, frame);
}
void fx_on_state(void *ud, int slot, const pad_state *st);
void fx_stick(uint8_t *x, uint8_t *y, int dz, int adz, int reach);
static void fx_deadzone(uint8_t *x, uint8_t *y, int pct) { fx_stick(x, y, pct, 0, 100); }
extern long g_us; extern int g_vp_slot, g_nvp; extern unsigned char g_vp_st[0x30];
static int json_count(const char *b) { const char *p = strchr(b, '['); int n = 0; if (!p) return -1; if (p[1] == ']') return 0; for (; *p && *p != ']'; p++) if (*p == ',') n++; return n + 1; }
int main(void)
{
    unsigned char ctx[2048]; pad_state st; unsigned char r[10]; FILE *f;
    /* fix13-fix18 checks: every report goes to the PS5 as it comes (fix19's send=3) */
    f = fopen(SEND_FILE, "w"); fputs("3\n", f); fclose(f);
    CHECK(fx_generic_setup(ctx, k_desc, sizeof k_desc, 0x1234, 0x5678, NULL));
    memset(r,0,sizeof r); r[0]=1; r[1]=0; r[2]=0xFF; r[3]=0x80; r[4]=0x80; r[5]=2; r[6]=0x11; r[7]=0x10; r[8]=0; r[9]=0xFF;
    reset(&st);
    CHECK(fx_generic_parse(ctx, r, sizeof r, &st) == 1);
    CHECK(st.lx == 0 && st.ly == 255 && st.rx == 128 && st.ry == 128);
    CHECK(st.buttons & PAD_RIGHT);
    CHECK((st.buttons & PAD_CROSS) && (st.buttons & PAD_TRIANGLE));
    CHECK(st.buttons & PAD_PS);
    CHECK(st.l2 == 0 && st.r2 == 255 && (st.buttons & PAD_R2));
    { unsigned char home[2] = {2,1}; CHECK(fx_generic_parse(ctx, home, 2, &st) == 1 && (st.buttons & PAD_PS)); }
    f = fopen("1234_5678.map", "w"); fputs("# test\nbutton1 = circle\nbutton5 = none\nrx = rz\nry = z\ninvert ly\nbogus line\n", f); fclose(f);
    CHECK(fx_generic_setup(ctx, k_desc, sizeof k_desc, 0x1234, 0x5678, "."));
    r[3]=0x10; r[4]=0x20; reset(&st);
    CHECK(fx_generic_parse(ctx, r, sizeof r, &st) == 1);
    CHECK((st.buttons & PAD_CIRCLE) && !(st.buttons & PAD_CROSS) && !(st.buttons & PAD_TRIANGLE));
    CHECK(st.ly == 0); CHECK(st.rx == 0x20 && st.ry == 0x10);
    CHECK(fx_generic_setup(ctx, k_desc, sizeof k_desc, 0x0955, 0x7214, NULL));
    memset(r+5,0,3); r[5]=8; r[7]=1; reset(&st);
    CHECK(fx_generic_parse(ctx, r, sizeof r, &st) == 1);
    CHECK((st.buttons & PAD_OPTIONS) && !(st.buttons & PAD_L2));
    /* iPega 9-series builtin: android order with button3 = l3 */
    CHECK(fx_generic_setup(ctx, k_desc, sizeof k_desc, 0x1949, 0x0403, NULL));
    memset(r+5,0,3); r[5]=8; r[6]=0x04; reset(&st);
    CHECK(fx_generic_parse(ctx, r, sizeof r, &st) == 1 && (st.buttons & 2));
    { static const unsigned char huge[] = { 0x05,0x09,0x19,0x01,0x29,0x10,0x75,0x01,0x97,0xFF,0xFF,0xFF,0xFF,0x81,0x02 };
      CHECK(!fx_generic_setup(ctx, huge, sizeof huge, 1, 2, NULL)); }
    { static const unsigned char junk[] = { 0x05, 0x01, 0x09 }; CHECK(!fx_generic_setup(ctx, junk, sizeof junk, 1, 2, NULL)); }
    CHECK(!fx_generic_setup(ctx, NULL, 0, 1, 2, NULL));
    /* cheap pad */
    CHECK(fx_generic_setup(ctx, k_desc_cheap, sizeof k_desc_cheap, 0x1111, 0x2222, NULL));
    { unsigned char c[6] = { 1, 0, 0xFF, 0x09, 2, 5 }; reset(&st);
      CHECK(fx_generic_parse(ctx, c, 6, &st) == 1);
      CHECK(st.lx == 0 && st.ly == 255);
      CHECK((st.buttons & PAD_UP) && (st.buttons & PAD_LEFT) && !(st.buttons & PAD_DOWN));
      CHECK((st.buttons & PAD_CIRCLE) && (st.buttons & PAD_TRIANGLE));
      c[3]=c[4]=c[5]=0; CHECK(fx_generic_parse(ctx, c, 6, &st) == 1);
      CHECK(!(st.buttons & (PAD_CIRCLE|PAD_TRIANGLE|PAD_UP|PAD_LEFT))); }
    { unsigned char h[3] = {2, 0x23, 0x02}; CHECK(fx_generic_parse(ctx, h, 3, &st) == 1 && (st.buttons & PAD_PS));
      h[1]=h[2]=0; CHECK(fx_generic_parse(ctx, h, 3, &st) == 1 && !(st.buttons & PAD_PS)); }
    { unsigned char kb[2] = {3, 0xFF}; CHECK(fx_generic_parse(ctx, kb, 2, &st) == 0); }
    { unsigned char s2[2] = {1, 0x10}; st.lx = 77; fx_generic_parse(ctx, s2, 2, &st); CHECK(st.lx == 77 || st.lx == 0x10); }
    /* 4-way hat, menu, signed 16-bit */
    CHECK(fx_generic_setup(ctx, k_desc_hat4, sizeof k_desc_hat4, 0x3333, 0x4444, NULL));
    { unsigned char c[5]; put16(c, 0x8000); put16(c+2, 0x7FFF); c[4] = 0x01 | 0x04 | (0x1<<6); reset(&st);
      CHECK(fx_generic_parse(ctx, c, 5, &st) == 1);
      CHECK(st.lx == 0 && st.ly == 255);
      CHECK((st.buttons & PAD_RIGHT) && !(st.buttons & PAD_UP));
      CHECK(st.buttons & PAD_OPTIONS);
      CHECK(st.buttons & PAD_SQUARE); /* button 1, dinput order */ }
    /* fuzz: random descriptors and reports must not crash */
    { unsigned char dsc[300], rep[64]; int it; srand(1);
      for (it = 0; it < 200000; it++) { int n = rand()%300, k; for (k=0;k<n;k++) dsc[k]=rand();
        if (fx_generic_setup(ctx, dsc, n, 1, 2, NULL)) { for (k=0;k<20;k++){ int m=rand()%64, j; for(j=0;j<m;j++) rep[j]=rand(); fx_generic_parse(ctx, rep, m, &st);} } } }
    /* LE scan mode switching */
    { static unsigned char host[0x8000]; uint8_t en[2] = {1,0}, dis[2] = {0,0};
      *(long*)(host+0x73f8) = 0; g_now = 10000; g_ncmd = 0;
      fx_scan_enable(host, 0x200C, en, 2);
      CHECK(g_ncmd == 3 && g_cmds[1][0] == 0x200B && g_cmdp[1][0] == 0 && g_cmdp[1][2] == 0x02 && g_cmds[2][0] == 0x200C);
      *(int*)(host+0x725c) = 1; *(long*)(host+0x7268) = 10000;
      g_ncmd = 0; fx_scan_enable(host, 0x200C, en, 2); CHECK(g_ncmd == 1);   /* refresh: no param change */
      *(long*)(host+0x73f8) = 70000;                                         /* pairing starts */
      fx_le_poll(host, 10001); CHECK(*(long*)(host+0x7268) == 0 && g_lepoll == 1);
      g_ncmd = 0; fx_scan_enable(host, 0x200C, en, 2);
      CHECK(g_ncmd == 3 && g_cmdp[1][0] == 1 && g_cmdp[1][1] == 0x60 && g_cmdp[1][3] == 0x30);
      g_classic = 1; *(long*)(host+0x7268) = 5; fx_le_poll(host, 10002); CHECK(*(long*)(host+0x7268) == 0);
      g_ncmd = 0; fx_scan_enable(host, 0x200C, dis, 2); CHECK(g_ncmd == 1);  /* disabling: as asked */
    }

    /* who uses the pad */
    remove(BIND_FILE);
    g_bind_ret = 0x809b0001; g_nbind = 0;
    CHECK(fx_bind(0xABC, 0x1000) == 0 && g_nbind == 1 && g_bind_dev == 0xABC);   /* failed bind: pad kept */
    req("GET", "/api/bind"); CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"mode\":\"auto\"}") == 0);
    req("POST", "/api/bind?mode=ask"); CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"mode\":\"ask\"}") == 0);
    g_nbind = 0; CHECK(fx_bind(0xABC, 0x1000) == 0 && g_nbind == 0);               /* ask: never bound */
    req("POST", "/api/bind?mode=other"); CHECK(strcmp(g_resp_body, "{\"mode\":\"other\"}") == 0);
    g_bind_ret = 0; g_main_user = 0x2000; g_nbind = 0;
    CHECK(fx_bind(0xABC, 0x1000) == 0 && g_nbind == 1 && g_bind_user == 0x2000);
    req("POST", "/api/bind?mode=bogus"); CHECK(g_resp_status == 400);
    req("POST", "/api/bind?mode=auto"); CHECK(strcmp(g_resp_body, "{\"mode\":\"auto\"}") == 0);
    { FILE *b = fopen(BIND_FILE, "r"); CHECK(b == NULL); if (b) fclose(b); }
    req("GET", "/nada"); CHECK(g_resp_status == 404 && g_resp_len == 21);
    req("GET", "/api/bind?mode=ask"); CHECK(g_resp_status == 404);                 /* GET cannot change it */
    req("POST", "/api/bindx"); CHECK(g_resp_status == 404);

    /* fix18: the old single dead zone file counts for both sticks until the page sets them */
    { FILE *d = fopen(DZ_FILE, "w"); remove(ST_FILE); if (d) { fputs("7\n", d); fclose(d); }
      req("GET", "/api/sticks"); CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"st\":[7,0,100,7,0,100]}") == 0); }
    /* per stick: dead zone, anti-dead zone, reach */
    { int i, j, k, a, m;                              /* 0, 0, 100 leaves every position as it is */
      for (i = 0; i < 256; i++) for (j = 0; j < 256; j++) { uint8_t x = (uint8_t)i, y = (uint8_t)j;
          fx_stick(&x, &y, 0, 0, 100); if (x != i || y != j) { CHECK(0); i = j = 256; } }
      for (k = 0; k <= 30; k += 6) for (a = 0; a <= 30; a += 6) for (m = 50; m <= 100; m += 10) {
          int last = 128, mono = 1;                    /* along +x: never goes back, ends at the edge */
          for (i = 128; i < 256; i++) { uint8_t x = (uint8_t)i, y = 128; fx_stick(&x, &y, k, a, m);
              if (x < last || y != 128) mono = 0; last = x; }
          if (!mono || last < 254) { printf("stick %d %d %d: mono %d last %d\n", k, a, m, mono, last); CHECK(0); }
          for (i = 0; i < 256; i += 5) for (j = 0; j < 256; j += 5) { uint8_t x = (uint8_t)i, y = (uint8_t)j;
              fx_stick(&x, &y, k, a, m); } } }
    { uint8_t x = 136, y = 128; fx_stick(&x, &y, 5, 10, 100); CHECK(x >= 140 && x <= 142 && y == 128); }   /* just past 5 %: already ~10 % */
    { uint8_t x = 129, y = 127; fx_stick(&x, &y, 0, 10, 100); CHECK(x == 128 && y == 128); }   /* anti-dead zone keeps 2 % of rest */
    { uint8_t x = 131, y = 128; fx_stick(&x, &y, 0, 10, 100); CHECK(x >= 139 && x <= 141); }
    { uint8_t x = 230, y = 128; fx_stick(&x, &y, 0, 0, 80); CHECK(x == 255); }        /* 80 % reach: 102 out is the edge */
    { uint8_t x = 26, y = 128; fx_stick(&x, &y, 0, 0, 80); CHECK(x == 0); }
    { uint8_t x = 179, y = 128; fx_stick(&x, &y, 0, 0, 80); CHECK(x >= 191 && x <= 193); }  /* halfway to 80 %: 62.5 % */
    { uint8_t x = 218, y = 218; fx_stick(&x, &y, 0, 0, 100); CHECK(x == 218 && y == 218); } /* square corners stay */
    /* dead zone */
    { uint8_t x = 130, y = 126; fx_deadzone(&x, &y, 10); CHECK(x == 128 && y == 128); }
    { uint8_t x = 255, y = 128; fx_deadzone(&x, &y, 10); CHECK(x >= 254); }
    { uint8_t x = 0, y = 128; fx_deadzone(&x, &y, 10); CHECK(x <= 1); }
    { uint8_t x = 200, y = 60; uint8_t x0 = x, y0 = y; fx_deadzone(&x, &y, 0); CHECK(x == x0 && y == y0); }
    { int i, j, k; for (k = 0; k <= 30; k += 5) for (i = 0; i < 256; i += 3) for (j = 0; j < 256; j += 3) {
        uint8_t x = (uint8_t)i, y = (uint8_t)j; fx_deadzone(&x, &y, k); } }
    /* precision: 250 Hz for 1.2 s */
    remove(DZ_FILE);
    { pad_state ps; int i; memset(&ps, 0, sizeof ps); g_nvp = 0;
      for (i = 0; i < 300; i++) { ps.lx = (uint8_t)i; ps.ly = 128; ps.rx = 1; ps.ry = 2; ps.l2 = 3; ps.r2 = 4;
          g_us += 4000; fx_on_state(NULL, 1, &ps); }
      CHECK(g_nvp == 300 && g_vp_slot == 1);
      req("GET", "/api/precision?slot=1&since=0");
      CHECK(g_resp_status == 200);
      CHECK(strstr(g_resp_body, "\"hz\":250") != NULL);
      CHECK(strstr(g_resp_body, "\"seq\":300") != NULL);
      CHECK(json_count(g_resp_body) == 400 * 0 + 300 * 6 || json_count(g_resp_body) == 6 * 300);
      req("GET", "/api/precision?slot=1&since=290"); CHECK(json_count(g_resp_body) == 60);
      req("GET", "/api/precision?slot=1&since=300"); CHECK(json_count(g_resp_body) == 0);
      req("GET", "/api/precision?slot=9"); CHECK(g_resp_status == 400);
      req("POST", "/api/deadzone?v=12"); CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"dz\":12}") == 0);
      ps.lx = 129; ps.ly = 127; fx_on_state(NULL, 0, &ps); CHECK(g_vp_st[4] == 128 && g_vp_st[5] == 128);
      req("GET", "/api/precision?slot=0&since=0"); CHECK(strstr(g_resp_body, "\"dz\":12") != NULL && json_count(g_resp_body) == 6);
      CHECK(strstr(g_resp_body, "[129,127,") != NULL);   /* the page sees raw values */
      req("POST", "/api/deadzone?v=31"); CHECK(g_resp_status == 400);
      req("POST", "/api/deadzone?v=0"); CHECK(g_resp_status == 200);
      { FILE *d = fopen(DZ_FILE, "r"); CHECK(d == NULL); if (d) fclose(d); }      /* the old file goes */
      req("GET", "/api/sticks"); CHECK(strcmp(g_resp_body, "{\"st\":[0,0,100,0,0,100]}") == 0);
      { FILE *d = fopen(ST_FILE, "r"); CHECK(d == NULL); if (d) fclose(d); }      /* all off: no file */
      req("POST", "/api/sticks?v=12,0,100,0,15,85"); CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"st\":[12,0,100,0,15,85]}") == 0);
      { FILE *d = fopen(ST_FILE, "r"); char l[64] = ""; CHECK(d && fgets(l, sizeof l, d) && strcmp(l, "12 0 100 0 15 85\n") == 0); if (d) fclose(d); }
      ps.lx = 135; ps.ly = 128; ps.rx = 135; ps.ry = 128; fx_on_state(NULL, 0, &ps);
      CHECK(g_vp_st[4] == 128 && g_vp_st[6] > 147);            /* left: still in 12 %; right: past 2 %, starts at 15 % */
      req("GET", "/api/precision?slot=0&since=999999"); CHECK(strstr(g_resp_body, "\"st\":[12,0,100,0,15,85],\"sm\":") && strstr(g_resp_body, "\"dz\":12,"));
      req("POST", "/api/sticks?v=12,0,100,0,15,40"); CHECK(g_resp_status == 400);
      req("POST", "/api/sticks?v=31,0,100,0,0,100"); CHECK(g_resp_status == 400);
      req("POST", "/api/sticks?v=1,2,100,0,0"); CHECK(g_resp_status == 400);
      req("POST", "/api/sticks?v=1,2,100,0,0,100x"); CHECK(g_resp_status == 400);
      req("GET", "/api/sticks?v=1,2,100,0,0,100"); CHECK(g_resp_status == 404);
      req("POST", "/api/deadzone?v=4"); CHECK(strcmp(g_resp_body, "{\"dz\":4}") == 0);
      req("GET", "/api/sticks"); CHECK(strcmp(g_resp_body, "{\"st\":[4,0,100,4,15,85]}") == 0);   /* old route: both dead zones */
      req("POST", "/api/sticks?v=0,0,100,0,0,100");
      { FILE *d = fopen(ST_FILE, "r"); CHECK(d == NULL); if (d) fclose(d); }
      ps.lx = 129; fx_on_state(NULL, 0, &ps); CHECK(g_vp_st[4] == 129);
      { int i2; for (i2 = 0; i2 < 2000; i2++) { g_us += 4000; fx_on_state(NULL, 2, &ps); } }
      req("GET", "/api/precision?slot=2&since=0"); CHECK(g_resp_status == 200 && json_count(g_resp_body) == 400 * 6);
    }
    /* test mode: the PS5 gets an idle pad while the page holds it */
    { pad_state ps; uint32_t b0; memset(&ps, 0, sizeof ps);
#define VP_BTN() (b0 = (uint32_t)g_vp_st[0] | (uint32_t)g_vp_st[1] << 8 | (uint32_t)g_vp_st[2] << 16 | (uint32_t)g_vp_st[3] << 24)
      ps.buttons = 0x1000; ps.lx = 10; ps.ly = 250; ps.rx = 3; ps.ry = 200; ps.l2 = 255; ps.r2 = 90; ps.has_motion = 1; ps.battery_pct = 70;
      g_us += 4000; fx_on_state(NULL, 0, &ps); VP_BTN(); CHECK(b0 == 0x1000 && g_vp_st[4] == 10);   /* not in test mode */
      req("POST", "/api/testmode?slot=0&on=1"); CHECK(g_resp_status == 200 && strstr(g_resp_body, "\"on\":0"));   /* renew does not start */
      req("POST", "/api/testmode?slot=0&on=2"); CHECK(g_resp_status == 200 && strstr(g_resp_body, "\"on\":1"));
      g_us += 4000; fx_on_state(NULL, 0, &ps); VP_BTN();
      CHECK(b0 == 0 && g_vp_st[4] == 128 && g_vp_st[5] == 128 && g_vp_st[6] == 128 && g_vp_st[7] == 128);
      CHECK(g_vp_st[8] == 0 && g_vp_st[9] == 0 && g_vp_st[10] == 0);
      CHECK(((pad_state *)g_vp_st)->battery_pct == 70);                                  /* battery kept */
      req("GET", "/api/precision?slot=0&since=0"); CHECK(strstr(g_resp_body, "10,250,3,200,255,90") != NULL);   /* page sees it */
      CHECK(strstr(g_resp_body, "\"b\":4096,\"bs\":4096,\"test\":1,") != NULL);                /* and its buttons */
      g_us += 4000; fx_on_state(NULL, 1, &ps); VP_BTN(); CHECK(b0 == 0x1000);            /* other slots untouched */
      /* renewals keep it on past 4 s */
      { int i; for (i = 0; i < 10; i++) { g_us += 1000000; req("POST", "/api/testmode?slot=0&on=1"); fx_on_state(NULL, 0, &ps); VP_BTN(); CHECK(b0 == 0); } }
      CHECK(strstr(g_resp_body, "\"on\":1") != NULL);
      /* PS held 1.5 s on the pad ends it; the PS5 sees nothing until all buttons are up */
      ps.buttons = 0x10000;
      { int i; for (i = 0; i < 100; i++) { g_us += 20000; fx_on_state(NULL, 0, &ps); VP_BTN(); CHECK(b0 == 0); } }
      req("POST", "/api/testmode?slot=0&on=1"); CHECK(strstr(g_resp_body, "\"on\":0,\"why\":2") != NULL);
      g_us += 4000; fx_on_state(NULL, 0, &ps); VP_BTN(); CHECK(b0 == 0);                  /* PS still held: drained */
      ps.buttons = 0; ps.lx = 50; g_us += 4000; fx_on_state(NULL, 0, &ps); CHECK(g_vp_st[4] == 50);
      ps.buttons = 0x4000; g_us += 4000; fx_on_state(NULL, 0, &ps); VP_BTN(); CHECK(b0 == 0x4000);   /* back to normal */
      /* a short PS tap does not end it */
      req("POST", "/api/testmode?slot=0&on=2");
      ps.buttons = 0x10000; g_us += 4000; fx_on_state(NULL, 0, &ps); g_us += 300000; fx_on_state(NULL, 0, &ps);
      ps.buttons = 0; g_us += 4000; fx_on_state(NULL, 0, &ps);
      req("POST", "/api/testmode?slot=0&on=1"); CHECK(strstr(g_resp_body, "\"on\":1") != NULL);
      /* L3+R3 held also ends it */
      ps.buttons = 0x6; { int i; for (i = 0; i < 80; i++) { g_us += 20000; fx_on_state(NULL, 0, &ps); } }
      req("POST", "/api/testmode?slot=0&on=1"); CHECK(strstr(g_resp_body, "\"why\":2") != NULL);
      ps.buttons = 0; g_us += 4000; fx_on_state(NULL, 0, &ps);
      /* no renewal for 4 s: ends by itself */
      req("POST", "/api/testmode?slot=0&on=2"); g_us += 4100000;
      ps.buttons = 0; ps.lx = 77; fx_on_state(NULL, 0, &ps); CHECK(g_vp_st[4] == 77);
      req("POST", "/api/testmode?slot=0&on=1"); CHECK(strstr(g_resp_body, "\"on\":0,\"why\":1") != NULL);
      /* the page ends it */
      req("POST", "/api/testmode?slot=0&on=2"); req("POST", "/api/testmode?slot=0&on=0");
      CHECK(strstr(g_resp_body, "\"on\":0,\"why\":3") != NULL);
      g_us += 4000; fx_on_state(NULL, 0, &ps); CHECK(g_vp_st[4] == 77);
      /* bad requests */
      req("POST", "/api/testmode?slot=4&on=1"); CHECK(g_resp_status == 400);
      req("POST", "/api/testmode?slot=0&on=3"); CHECK(g_resp_status == 400);
      req("POST", "/api/testmode?slot=0"); CHECK(g_resp_status == 400);
      req("GET", "/api/testmode?slot=0&on=2"); CHECK(g_resp_status == 404);
      { int n = g_nvp; fx_on_state(NULL, 0, NULL); CHECK(g_nvp == n); }                    /* no state: nothing */
    }
    /* touchpad button for pads without one (mode in TP_FILE) */
    { pad_state ps; uint32_t b0; FILE *f; char buf[16] = "";
#define TPB() (b0 = (uint32_t)g_vp_st[0] | (uint32_t)g_vp_st[1] << 8 | (uint32_t)g_vp_st[2] << 16 | (uint32_t)g_vp_st[3] << 24)
#define SEND(slot, b) do { ps.buttons = (b); g_us += 4000; fx_on_state(NULL, slot, &ps); TPB(); } while (0)
      memset(&ps, 0, sizeof ps); ps.lx = ps.ly = ps.rx = ps.ry = 128;
      req("GET", "/api/touchpad"); CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"tp\":0}") == 0);
      SEND(2, 0x1); CHECK(b0 == 0x1);                                    /* off: Create is Create */
      SEND(2, 0x100000); CHECK(b0 == 0x100000);                          /* a real touchpad passes */
      req("POST", "/api/touchpad?mode=1"); CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"tp\":1}") == 0);
      f = fopen(TP_FILE, "r"); CHECK(f != NULL); if (f) { CHECK(fgets(buf, sizeof buf, f) && strcmp(buf, "1\n") == 0); fclose(f); }
      req("GET", "/api/touchpad"); CHECK(strcmp(g_resp_body, "{\"tp\":1}") == 0);
      SEND(2, 0x1); CHECK(b0 == 0x100000);                               /* Create -> touchpad */
      SEND(2, 0x4001); CHECK(b0 == 0x104000);                            /* with X held too */
      SEND(2, 0x8); CHECK(b0 == 0x8);                                    /* Options untouched */
      { int i; for (i = 0; i < 300; i++) { SEND(2, 0x1); CHECK(b0 == 0x100000); } }   /* holding = holding the touchpad */
      SEND(2, 0); CHECK(b0 == 0);
      req("GET", "/api/precision?slot=2&since=0"); CHECK(strstr(g_resp_body, "\"b\":0,") != NULL);
      SEND(2, 0x1); req("GET", "/api/precision?slot=2&since=0"); CHECK(strstr(g_resp_body, "\"b\":1,") != NULL);   /* page sees Create */
      /* test mode still wins */
      req("POST", "/api/testmode?slot=2&on=2"); SEND(2, 0x1); CHECK(b0 == 0);
      req("POST", "/api/testmode?slot=2&on=0"); SEND(2, 0); SEND(2, 0x1); CHECK(b0 == 0x100000);
      SEND(2, 0);
      /* mode 2: Create + Options together; slot 2 streams at 250 Hz */
      req("POST", "/api/touchpad?mode=2"); CHECK(strcmp(g_resp_body, "{\"tp\":2}") == 0);
      SEND(2, 0x9); CHECK(b0 == 0x100000);                               /* both in one report */
      SEND(2, 0x1); CHECK(b0 == 0x100000);                               /* one let go first: still the touchpad */
      SEND(2, 0); CHECK(b0 == 0);
      SEND(2, 0x8); CHECK(b0 == 0);                                      /* Options waits for Create... */
      SEND(2, 0x9); CHECK(b0 == 0x100000);                               /* ...which comes 4 ms later */
      SEND(2, 0); SEND(2, 0x8); CHECK(b0 == 0);                          /* Options alone */
      { int i; for (i = 0; i < 20; i++) SEND(2, 0x8); } CHECK(b0 == 0x8);   /* goes through after 50 ms */
      SEND(2, 0x9); CHECK(b0 == 0x100000);                               /* both held = touchpad, whatever came first */
      SEND(2, 0); SEND(2, 0x1); CHECK(b0 == 0);
      { int i; for (i = 0; i < 13; i++) SEND(2, 0x1); } CHECK(b0 == 0x1);
      SEND(2, 0); CHECK(b0 == 0x1); { int i; for (i = 0; i < 13; i++) SEND(2, 0); } CHECK(b0 == 0);   /* 1.0.2: let go 50 ms later too */
      /* slot 3 reports only on change: the pump moves the waiting button on (1.0.2) */
      SEND(3, 0x8); CHECK(b0 == 0); { void fx_pump_sleep(void); g_us += 50000; fx_pump_sleep(); TPB(); CHECK(b0 == 0x8 && g_vp_slot == 3); }
      g_us += 2000000; SEND(3, 0x9); CHECK(b0 == 0x100000);
      g_us += 2000000; SEND(3, 0); CHECK(b0 == 0);
      /* bad values, wrong method, back to off */
      req("POST", "/api/touchpad?mode=3"); CHECK(g_resp_status == 400);
      req("POST", "/api/touchpad?mode=x"); CHECK(g_resp_status == 400);
      req("GET", "/api/touchpad?mode=1"); CHECK(g_resp_status == 404);
      req("POST", "/api/touchpad"); CHECK(g_resp_status == 404);
      req("GET", "/api/touchpad"); CHECK(strcmp(g_resp_body, "{\"tp\":2}") == 0);
      req("POST", "/api/touchpad?mode=0"); CHECK(strcmp(g_resp_body, "{\"tp\":0}") == 0);
      f = fopen(TP_FILE, "r"); CHECK(f == NULL); if (f) fclose(f);
      SEND(2, 0x9); CHECK(b0 == 0x9);
      SEND(2, 0);
    }
    /* fix17: DS4 report interval, LE connection interval, USB pump waits */
    { extern int g_nseal, g_seal_len, g_nset, g_ncmd, g_nmeta, g_nusleep; extern unsigned char g_seal_b1;
      extern unsigned g_usleep_last; extern char g_last_log[512]; extern int g_cmds[64][2]; extern unsigned char g_cmdp[64][8];
      void fx_ds4_seal(uint8_t *b, int len); int fx_le_send_cmd(void *h, unsigned op, uint8_t *p, int len);
      void fx_le_meta(void *h, const unsigned char *ev, int len); void fx_pump_sleep(void);
      uint8_t b[78]; int n0, k; FILE *f; char line[16];
      memset(b, 0, sizeof b); b[0] = 0x11; b[1] = 0xC8;
      fx_ds4_seal(b, 78); CHECK(b[1] == 0xC4 && g_nseal == 1 && g_seal_len == 78 && g_seal_b1 == 0xC4);   /* 250 Hz by default */
      req("GET", "/api/ds4rate"); CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"ds4\":0}") == 0);
      n0 = g_nset;
      req("POST", "/api/ds4rate?v=1"); CHECK(strcmp(g_resp_body, "{\"ds4\":1}") == 0);
      CHECK(g_nset == n0 + 4);                                          /* sent again to the 4 slots at once */
      f = fopen(DS4_FILE, "r"); CHECK(f && fgets(line, sizeof line, f) && strcmp(line, "1\n") == 0); if (f) fclose(f);
      fx_ds4_seal(b, 78); CHECK(b[1] == 0xC1);                          /* 1000 Hz */
      req("POST", "/api/ds4rate?v=8"); fx_ds4_seal(b, 78); CHECK(b[1] == 0xC8);   /* back to fix6's 125 Hz */
      req("POST", "/api/ds4rate?v=9"); CHECK(g_resp_status == 400);
      req("POST", "/api/ds4rate?v=x"); CHECK(g_resp_status == 400);
      req("GET", "/api/ds4rate?v=1"); CHECK(g_resp_status == 404);
      req("POST", "/api/ds4rate?v=0"); CHECK(strcmp(g_resp_body, "{\"ds4\":0}") == 0);
      f = fopen(DS4_FILE, "r"); CHECK(f == NULL); if (f) fclose(f);
      fx_ds4_seal(b, 78); CHECK(b[1] == 0xC4);
      /* LE: a pad asks for 7.5..15 ms: 7.5 ms; other ranges and commands untouched */
      { uint8_t p[14] = { 0x41, 0x00, 6, 0, 12, 0, 0, 0, 200, 0, 0, 0, 0, 0 };
        k = g_ncmd; fx_le_send_cmd(NULL, 0x2013, p, 14);
        CHECK(g_ncmd == k + 1 && g_cmds[k][0] == 0x2013 && g_cmds[k][1] == 14 && g_cmdp[k][4] == 6 && g_cmdp[k][5] == 0 && g_cmdp[k][2] == 6);
        CHECK(strstr(g_last_log, "7.50..15.00 ms") && strstr(g_last_log, "using 7.50 ms"));
        { uint8_t q[14] = { 0x41, 0x00, 24, 0, 24, 0, 4, 0, 200, 0, 0, 0, 0, 0 };
          fx_le_send_cmd(NULL, 0x2013, q, 14); CHECK(q[4] == 24 && q[6] == 4); }
        { uint8_t q[14] = { 0x41, 0x00, 12, 0, 6, 0, 0, 0, 200, 0, 0, 0, 0, 0 };   /* nonsense range: as it came */
          fx_le_send_cmd(NULL, 0x2013, q, 14); CHECK(q[4] == 6 && q[2] == 12); }
        { uint8_t q[14] = { 0x41, 0x00, 6, 0, 12, 0, 0, 0, 200, 0, 0, 0, 0, 0 };
          fx_le_send_cmd(NULL, 0x200C, q, 2); CHECK(q[4] == 12); } }
      { unsigned char ev[19] = { 0x01, 0x00, 0x41, 0x00, 0, 0, 1, 2, 3, 4, 5, 6, 9, 0, 0, 0, 200, 0, 0 };
        k = g_nmeta; fx_le_meta(NULL, ev, 19); CHECK(g_nmeta == k + 1 && strstr(g_last_log, "le 0x041: connected, 11.25 ms"));
        { unsigned char up[10] = { 0x03, 0x00, 0x41, 0x00, 6, 0, 0, 0, 200, 0 };
          fx_le_meta(NULL, up, 10); CHECK(strstr(g_last_log, "interval changed, 7.50 ms")); }
        { unsigned char bad[19] = { 0x01, 0x3e };                       /* a failed connection: nothing logged here */
          strcpy(g_last_log, "-"); fx_le_meta(NULL, bad, 19); CHECK(strcmp(g_last_log, "-") == 0 && g_nmeta == k + 3); } }
      /* the pump: 0.25 ms waits while reports come, back to 1 ms after about a second without */
      { pad_state ps; int i;
        memset(&ps, 0, sizeof ps); ps.lx = ps.ly = ps.rx = ps.ry = 128;
        fx_on_state(NULL, 1, &ps); fx_pump_sleep(); CHECK(g_usleep_last == 250);
        for (i = 0; i < 40; i++) { g_us += 25001; fx_pump_sleep(); }     /* 1.0.3: a second by the clock */
        CHECK(g_usleep_last == 1000);
        fx_on_state(NULL, 1, &ps); fx_pump_sleep(); CHECK(g_usleep_last == 250); }
    }
    /* the page's own errors go to the log (POST /api/note?text) */
    { extern char g_last_log[512]; int i, ok = 0;
      req("POST", "/api/note?js%20erro%3A%20x%20is%20undefined%0A%25bad%ZZ+fim%");
      CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"ok\":1}") == 0);
      CHECK(strcmp(g_last_log, "page: js erro: x is undefined %bad%ZZ fim%") == 0);
      req("POST", "/api/note?caf%C3%A9%00depois");                          /* UTF-8 kept, NUL -> space */
      CHECK(strcmp(g_last_log, "page: caf\xc3\xa9 depois") == 0);
      req("GET", "/api/note?x"); CHECK(g_resp_status == 404);                /* POST only */
      { char big[300]; memset(big, 0, sizeof big); strcpy(big, "/api/note?");  /* a long note is cut, not overrun */
        memset(big + 10, 'a', 245); req("POST", big); CHECK(strlen(g_last_log) == 6 + 199); }
      for (i = 0; i < 30; i++) { req("POST", "/api/note?n"); if (strcmp(g_resp_body, "{\"ok\":1}") == 0) ok++; }
      CHECK(ok == 17);                                                       /* 20 a minute (3 used above) */
      g_us += 61000000; req("POST", "/api/note?depois"); CHECK(strcmp(g_resp_body, "{\"ok\":1}") == 0);
    }
    /* buttons pressed between two requests are reported once ("bs") */
    { pad_state ps; memset(&ps, 0, sizeof ps); ps.lx = ps.ly = ps.rx = ps.ry = 128;
      req("GET", "/api/precision?slot=3&since=0");
      ps.buttons = 0x4000; g_us += 4000; fx_on_state(NULL, 3, &ps);       /* X tapped... */
      ps.buttons = 0; g_us += 4000; fx_on_state(NULL, 3, &ps);            /* ...and let go before the page asks */
      ps.buttons = 0x20; g_us += 4000; fx_on_state(NULL, 3, &ps);         /* right held */
      req("GET", "/api/precision?slot=3&since=0");
      CHECK(strstr(g_resp_body, "\"b\":32,\"bs\":16416,") != NULL);
      req("GET", "/api/precision?slot=3&since=0");
      CHECK(strstr(g_resp_body, "\"bs\":0,") != NULL);                  /* cleared after each answer */
      g_us += 4000; fx_on_state(NULL, 3, &ps);
      req("GET", "/api/precision?slot=3&since=0"); CHECK(strstr(g_resp_body, "\"bs\":32,") != NULL);
    }
    /* vibration test */
    { extern unsigned char g_host_mem[]; extern uint8_t *fx6_g_host; extern int g_set_slot, g_nset, g_set_ret; extern unsigned char g_set_out[6];
      pad_state ps; memset(&ps, 0, sizeof ps); ps.lx = ps.ly = ps.rx = ps.ry = 128;
      memcpy(g_host_mem + 1 * 0x18e8 + 0xf9c, "\x00\x00\x10\x20\x30\x02", 6);   /* J2: light 10 20 30, player 2 */
      g_nset = 0;
      req("POST", "/api/rumble?slot=1&s=200&w=90"); CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"slot\":1,\"ok\":1}") == 0);
      CHECK(g_set_slot == 1 && memcmp(g_set_out, "\xc8\x5a\x10\x20\x30\x02", 6) == 0);       /* motors set, lights kept */
      g_us += 1000000; fx_on_state(NULL, 1, &ps); CHECK(g_nset == 1);           /* still on at 1 s */
      g_us += 600000; fx_on_state(NULL, 1, &ps); CHECK(g_nset == 2 && memcmp(g_set_out, "\x00\x00\x10\x20\x30\x02", 6) == 0);   /* off by itself */
      g_us += 600000; fx_on_state(NULL, 1, &ps); CHECK(g_nset == 2);           /* only once */
      /* a pad that sends nothing while it vibrates still stops: on another pad's report... */
      req("POST", "/api/rumble?slot=1&s=90&w=90"); CHECK(g_nset == 3);
      g_us += 1600000; fx_on_state(NULL, 0, &ps); CHECK(g_nset == 4 && g_set_slot == 1 && g_set_out[0] == 0 && g_set_out[1] == 0);
      /* ...or on any request the page makes */
      req("POST", "/api/rumble?slot=1&s=90&w=90"); g_us += 1600000;
      req("GET", "/api/precision?slot=0&since=0"); CHECK(g_nset == 6 && g_set_slot == 1 && g_set_out[0] == 0);
      req("GET", "/api/precision?slot=0&since=0"); CHECK(g_nset == 6);
      req("POST", "/api/rumble?slot=1&s=255&w=0"); req("POST", "/api/rumble?slot=1&s=0&w=0");
      CHECK(g_nset == 8 && g_set_out[0] == 0 && g_set_out[1] == 0);
      g_us += 2000000; fx_on_state(NULL, 1, &ps); CHECK(g_nset == 8);           /* stopped by the page: no extra stop */
      g_set_ret = 0; req("POST", "/api/rumble?slot=2&s=100&w=100"); CHECK(strstr(g_resp_body, "\"ok\":0") != NULL);   /* pad without rumble */
      g_us += 2000000; fx_on_state(NULL, 2, &ps); CHECK(g_nset == 9);           /* nothing to stop */
      g_set_ret = 1;
      req("POST", "/api/rumble?slot=4&s=1&w=1"); CHECK(g_resp_status == 400);
      req("POST", "/api/rumble?slot=0&s=256&w=1"); CHECK(g_resp_status == 400);
      req("POST", "/api/rumble?slot=0&s=1"); CHECK(g_resp_status == 400);
      req("GET", "/api/rumble?slot=0&s=1&w=1"); CHECK(g_resp_status == 404);
      fx6_g_host = NULL; req("POST", "/api/rumble?slot=0&s=1&w=1"); CHECK(strstr(g_resp_body, "\"ok\":0") != NULL);   /* no Bluetooth */
      fx6_g_host = g_host_mem;
    }
    /* fix19: a pad that goes away leaves nothing waiting */
    { pad_state ps; extern int g_npump, g_nrm, g_rm_slot; void fx_pump(void *h, int wait_ms); void fx_pump_sleep(void); void fx_vpad_remove(int slot);
      remove(SEND_FILE); req("POST", "/api/send?v=0"); CHECK(strcmp(g_resp_body, "{\"send\":0}") == 0);
      memset(&ps, 0, sizeof ps); ps.lx = ps.ly = ps.rx = ps.ry = 128;
      g_us += 100000; g_nvp = 0;
      fx_on_state(NULL, 3, &ps); ps.lx = 1; fx_on_state(NULL, 3, &ps); ps.lx = 2; fx_on_state(NULL, 3, &ps);
      CHECK(g_nvp == 2 && g_vp_st[4] == 1);                    /* two went (1.0.3: one in advance), the newest waits */
      g_nrm = 0; fx_vpad_remove(3); CHECK(g_nrm == 1 && g_rm_slot == 3);  /* gone: fix6 told */
      g_us += 10000; fx_pump_sleep(); fx_pump(NULL,4); CHECK(g_nvp == 2 && g_npump == 1);   /* nothing left to send */
      ps.lx = 9; fx_on_state(NULL, 3, &ps); CHECK(g_nvp == 3 && g_vp_st[4] == 9);       /* back: goes at once */
      req("GET", "/api/precision?slot=9&since=0"); CHECK(g_resp_status == 400);
      req("GET", "/api/precision?slot=3&since=0");
      CHECK(strstr(g_resp_body, "\"lk\":0,\"lm\":-1,") != NULL && g_resp_body[strlen(g_resp_body) - 1] == '}');
      req("GET", "/api/btlink"); CHECK(strcmp(g_resp_body, "{\"btlink\":0}") == 0);
      req("POST", "/api/btlink?v=3"); CHECK(g_resp_status == 400);
      req("POST", "/api/btlink?v=2"); CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"btlink\":2}") == 0);   /* 1.0.1: Máximo */
      req("POST", "/api/btlink?v=0"); CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"btlink\":0}") == 0);
      /* events: too short, unknown codes, no host: nothing breaks */
      { void fx_hci_event(const uint8_t *ev, int n, uint8_t *h); extern unsigned char g_host_mem[];
        static const uint8_t e1[] = { 0x14, 0x06, 0, 0x41, 0, 2, 0x12, 0 }, e2[] = { 0x0e, 0x10, 1 }, e3[] = { 0x0f, 0x04, 0, 1, 7, 8 };
        fx_hci_event(e1, sizeof e1, NULL); fx_hci_event(e1, 3, g_host_mem); fx_hci_event(e2, sizeof e2, g_host_mem);
        fx_hci_event(e3, sizeof e3, g_host_mem); fx_hci_event(e1, sizeof e1, g_host_mem); CHECK(1); }
    }
    /* 1.0: exact timing under a simulated microsecond clock, full curve sweep. */
    {
        pad_state ps;
        int x,y,errors=0;
        void fx_pump_sleep(void);
        memset(&ps,0,sizeof ps);
        ps.rx=ps.ry=ps.lx=ps.ly=128;
        req("POST","/api/sticks?v=0,0,100,0,0,100");
        req("POST","/api/send?v=5");
        g_us+=100000; g_nvp=0;
        ps.rx=180; fx_on_state(NULL,2,&ps);
        g_us+=1; ps.rx=185; fx_on_state(NULL,2,&ps); CHECK(g_nvp==2);     /* 1.0.3: one in advance */
        g_us+=1998; ps.rx=190; fx_on_state(NULL,2,&ps); fx_pump_sleep();
        CHECK(g_nvp==2);
        g_us++; fx_pump_sleep(); CHECK(g_nvp==3); g_nvp=2;
        g_us++; ps.rx=128; fx_on_state(NULL,2,&ps);
        CHECK(g_nvp==3 && g_vp_st[6]==128);
        ps.ry=189; g_us+=2000; fx_on_state(NULL,2,&ps);
        ps.ry=128; fx_on_state(NULL,2,&ps); CHECK(g_nvp==5 && g_vp_st[7]==128);
        for (y=0;y<256;y++) {
            int prev=-1;
            for (x=0;x<256;x++) {
                int u,v,dx=x-128,dy=y-128;
                ps.rx=x; ps.ry=y; ps.lx=y; ps.ly=x; g_us+=2500;
                fx_on_state(NULL,2,&ps);
                u=g_vp_st[6]; v=g_vp_st[7];
                if(u<prev || g_vp_st[4]!=y || g_vp_st[5]!=x ||
                    (u-128)*dx<0 || (v-128)*dy<0 || abs(u-128)>abs(dx) || abs(v-128)>abs(dy) ||
                    (dx*dx+dy*dy>=16129 && (u!=x||v!=y))) errors++;
                prev=u;
            }
        }
        CHECK(errors==0);
        req("POST","/api/sticks?v=0,0,100,3,0,100");
        ps.rx=200; ps.ry=128; g_us+=2500; fx_on_state(NULL,2,&ps);
        ps.rx=130; ps.ry=127; g_us++; fx_on_state(NULL,2,&ps);
        CHECK(g_vp_st[6]==128 && g_vp_st[7]==128);
        req("POST","/api/sticks?v=0,0,100,0,0,100");
        req("POST","/api/send?v=0");
    }
    /* fix23: the half of the chip AnyPad opens, and the form of its commands to the second */
#define TWO() do { memset(f23, 0, sizeof f23); f23[4] = 0x82; f23[5] = 0x81; f23[6] = 0x01; f23[0x1c] = 2; f23[0x1c + 4] = 0x85; \
        f23[0x1c + 5] = 0x84; f23[0x1c + 6] = 0x04; f23[0x1c + 0x10] = 1; f23[0x1c + 0x14] = 0x06; } while (0)
#define CMD() (memset(ucr23, 0, sizeof ucr23), ucr23[13] = 0x20, g_nioctl = 0, fx_cmd_ioctl(7, 0xc018556fUL, ucr23))
    { extern char g_last_log[512]; extern uint8_t fx6_g_ctx[]; extern int g_nioctl, g_ioctl_rt[256], g_fail_rt;
      void fx_pick_fn(uint8_t *f, int n); int fx_cmd_ioctl(int fd, unsigned long rq, uint8_t *req);
      int fx_op_cmd(void *ctx, unsigned op, const void *p, int len);
      static uint8_t f23[2 * 0x1c], ucr23[24];
      int r;
      remove(FUNC_FILE);
      *(int *)(fx6_g_ctx + 0x340bc) = 1; fx6_g_ctx[0x340b0] = 0x86; fx6_g_ctx[0x340b1] = 0x12;      /* 1286, read */
      TWO(); fx_pick_fn(f23, 2);                                                        /* try 1: the second */
      CHECK(f23[0] == 2 && f23[4] == 0x85 && f23[5] == 0x84 && f23[6] == 0x04 && f23[0x10] == 1 && f23[0x14] == 0x06 &&
            f23[0x1c] == 0 && f23[0x1c + 4] == 0x82 && f23[0x1c + 6] == 0x01 && f23[0x1c + 0x10] == 0);
      CHECK(strcmp(g_last_log, "usb: AnyPad uses HCI function 1 of 2, interface 2 (automatic: on this chip the system uses the first)") == 0);
      r = CMD(); CHECK(r == 0 && g_nioctl == 1 && g_ioctl_rt[0] == 0x21);              /* to its interface */
      fx_op_cmd(NULL, 0x1005, NULL, 0); r = CMD(); CHECK(g_ioctl_rt[0] == 0x21);        /* sent once: as it is */
      fx_op_cmd(NULL, 0x1005, NULL, 0); r = CMD(); CHECK(g_ioctl_rt[0] == 0x20);        /* again, no reply: the other form */
      fx_op_cmd(NULL, 0x1005, NULL, 0); r = CMD(); CHECK(g_ioctl_rt[0] == 0x21);
      TWO(); fx_pick_fn(f23, 2);                                                        /* try 2: the first again */
      CHECK(f23[0] == 0 && f23[4] == 0x82 && f23[0x1c] == 2 && strstr(g_last_log, "function 0 of 2, interface 0 (automatic: the second gave no answer)"));
      g_fail_rt = 0x21; r = CMD(); CHECK(r == 0 && g_nioctl == 1 && g_ioctl_rt[0] == 0x20);  /* the first: fix6's request untouched */
      TWO(); fx_pick_fn(f23, 2); CHECK(f23[0] == 2);                                    /* try 3: the second */
      strcpy(g_last_log, "-");
      r = CMD(); CHECK(r == 0 && g_nioctl == 2 && g_ioctl_rt[0] == 0x21 && g_ioctl_rt[1] == 0x20 && ucr23[13] == 0x20);
      CHECK(strcmp(g_last_log, "usb: HCI function 1: the chip refuses commands sent to its interface (0x21); they go to the device (0x20)") == 0);
      fx_op_cmd(NULL, 0x1005, NULL, 0); fx_op_cmd(NULL, 0x1005, NULL, 0);
      strcpy(g_last_log, "-");
      r = CMD(); CHECK(r == 0 && g_nioctl == 1 && g_ioctl_rt[0] == 0x20 && strcmp(g_last_log, "-") == 0);   /* then 0x20 only */
      g_fail_rt = 0x20; r = CMD(); CHECK(r == -1 && g_nioctl == 1);                     /* refused too: fix6 sees the error */
      g_fail_rt = -1;
      /* chosen on the page */
      req("GET", "/api/btfunc"); CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"btfunc\":0}") == 0);
      req("POST", "/api/btfunc?v=3"); CHECK(g_resp_status == 400);
      req("POST", "/api/btfunc?v=1"); CHECK(g_resp_status == 200 && strcmp(g_resp_body, "{\"btfunc\":1}") == 0);
      TWO(); fx_pick_fn(f23, 2); CHECK(f23[0] == 0 && strstr(g_last_log, "function 0 of 2, interface 0 (chosen on the page)"));
      r = CMD(); CHECK(g_ioctl_rt[0] == 0x20);
      req("POST", "/api/btfunc?v=2"); CHECK(strcmp(g_resp_body, "{\"btfunc\":2}") == 0);
      fx6_g_ctx[0x340b0] = 0x8d; fx6_g_ctx[0x340b1] = 0x0e;                           /* another chip: the setting still counts */
      TWO(); fx_pick_fn(f23, 2); CHECK(f23[0] == 2 && strstr(g_last_log, "function 1 of 2, interface 2 (chosen on the page)"));
      TWO(); fx_pick_fn(f23, 1); CHECK(f23[0] == 0 && strstr(g_last_log, "function 0 of 1, interface 0 (automatic)"));   /* only one */
      req("POST", "/api/btfunc?v=0"); { FILE *g = fopen(FUNC_FILE, "r"); CHECK(g == NULL); if (g) fclose(g); }
      TWO(); fx_pick_fn(f23, 2);                                                        /* 0e8d: the first, as fix6 */
      CHECK(f23[0] == 0 && strcmp(g_last_log, "usb: AnyPad uses HCI function 0 of 2, interface 0 (automatic)") == 0);
      *(int *)(fx6_g_ctx + 0x340bc) = 0; fx6_g_ctx[0x340b0] = 0x86; fx6_g_ctx[0x340b1] = 0x12;
      TWO(); fx_pick_fn(f23, 2); CHECK(f23[0] == 0);                                    /* descriptor not read: the first */
      *(int *)(fx6_g_ctx + 0x340bc) = 1;
      TWO(); fx_pick_fn(f23, 2); CHECK(f23[0] == 2);                                    /* try 9: the second */
      TWO(); fx_pick_fn(f23, 2); CHECK(f23[0] == 0);                                    /* try 10: the first; fix22's checks below */
    }
    /* fix22: the system's traffic on AnyPad's half of the chip, and the 30 s pause */
    { extern unsigned char g_host_mem[]; extern char g_last_log[512]; extern uint8_t *fx6_g_host;
      extern int g_nopcmd, g_ev_len, g_acl_len, g_nxs, g_xs_ix[256], g_xs_len[256], g_db_n, g_nioctl, g_ioctl_ix[256], g_ioctl_fd;
      extern unsigned g_opcmd[64]; extern uint8_t g_ev[300], g_acl[64], g_db[4][0x3a]; extern unsigned long g_ioctl_req[256];
      extern uint8_t g_opcmd_p[64][8]; extern int g_opcmd_len[64];
      int fx_op_cmd(void *ctx, unsigned op, const void *p, int len); int fx_op_next_event(void *ctx, uint8_t *out, int max);
      int fx_op_next_acl(void *ctx, uint8_t *out, int max); void fx_pump(void *h, int wait_ms);
      static uint8_t ctx[0x34000];
      uint8_t *h = g_host_mem, out[300], *L0 = h + 0x5e0, *L1 = h + 0x5e0 + 0x18e8, one = 1;
      static const uint8_t pad[6] = { 4, 5, 6, 7, 8, 9 };
      int i, ok, n;
#define EV(...) do { static const uint8_t e_[] = { __VA_ARGS__ }; memcpy(g_ev, e_, sizeof e_); g_ev_len = (int)sizeof e_; \
        CHECK(fx_op_next_event(ctx, out, 300) == (int)sizeof e_ && memcmp(out, e_, sizeof e_) == 0); } while (0)
#define NEV  (*(int *)(ctx + 0x11748))
#define NACL (*(int *)(ctx + 0x1174c))
#define PENDING() do { for (i = 0; i < 60; i++) ctx[0x11708 + i] = 1; } while (0)
#define REAPED()  do { for (i = 0; i < 60; i++) ctx[0x11708 + i] = 0; } while (0)
      remove(YIELD_FILE);
      memset(ctx, 0, sizeof ctx); *(int *)ctx = 7;
      NEV = 40; NACL = 20; *(int *)(ctx + 0x33f78) = 0x104; PENDING();
      *(uint8_t **)(h + 8) = ctx; *(long *)(h + 0x73f8) = 0;
      for (i = 0; i < 4; i++) *(int *)(h + 0x5e0 + i * 0x18e8) = 0;
      *(int *)L0 = 1; memcpy(L0 + 4, pad, 6); *(int *)(L0 + 0xc) = 1; *(int *)(L0 + 0x10) = 2; *(int *)(L0 + 0x580) = 1;  /* J1 up */
      /* the saved pads: a DS4 (AnyPad's) and the PS5's own DualSense */
      memset(g_db, 0, sizeof g_db); g_db_n = 2;
      memcpy(g_db[0], "\x01\x02\x03\x04\x05\x06", 6); g_db[0][0x18] = 0x4c; g_db[0][0x19] = 0x05; g_db[0][0x1a] = 0xcc; g_db[0][0x1b] = 0x09;
      memcpy(g_db[1], "\x11\x22\x33\x44\x55\x66", 6); g_db[1][0x18] = 0x4c; g_db[1][0x19] = 0x05; g_db[1][0x1a] = 0xe6; g_db[1][0x1b] = 0x0c;
      g_now = 1000000; g_nioctl = 0; g_nxs = 0; g_nopcmd = 0;
      /* AnyPad's own traffic: its command, the reply, its pad's events and data */
      CHECK(fx_op_cmd(ctx, 0x0c1a, "\x03", 1) == 1 && g_nopcmd == 1 && g_opcmd[0] == 0x0c1a);
      EV(0x0e, 0x04, 0x01, 0x1a, 0x0c, 0x00);                                  /* Command Complete 0x0c1a */
      EV(0x13, 0x05, 0x01, 0x02, 0x00, 0x01, 0x00);                            /* NOCP for J1's handle */
      EV(0x04, 0x0a, 1, 2, 3, 4, 5, 6, 0x08, 0x05, 0x00, 0x01);                 /* the DS4 reconnecting: AnyPad's */
      EV(0x0e, 0x04, 0x01, 0x00, 0x00, 0x00);                                  /* "ready" (opcode 0) */
      EV(0x05, 0x04, 0x00, 0x02, 0x00, 0x13);                                  /* J1's disconnection: AnyPad's */
      EV(0x0e);                                                                /* too short: nothing */
      memcpy(g_ev, "\x04\x0a\x11\x22", 4); g_ev_len = 4; CHECK(fx_op_next_event(ctx, out, 300) == 4);   /* cut short */
      memcpy(g_acl, "\x02\x20\x04\x00\xa1\x01\x00\x00", 8); g_acl_len = 8; CHECK(fx_op_next_acl(ctx, out, 64) == 8);
      CHECK(NEV == 40 && NACL == 20 && g_nioctl == 0);
      req("GET", "/api/btsys");
      CHECK(strcmp(g_resp_body, "{\"btyield\":0,\"pauses\":0,\"left\":0,\"sys_ev\":0,\"sys_acl\":0,\"own_ev\":5,\"own_acl\":1,\"func\":0,\"nfunc\":2}") == 0);
      /* the PS5 reconnecting its DualSense through this function: logged, and a pause */
      EV(0x04, 0x0a, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x08, 0x05, 0x00, 0x01);
      CHECK(NEV == 0 && NACL == 20);                                           /* J1 is up: its data stays */
      CHECK(g_nioctl == 40 && g_ioctl_fd == 7);
      for (ok = 1, i = 0; i < 40; i++) if (g_ioctl_req[i] != 0x800155c1UL || g_ioctl_ix[i] != i) ok = 0;
      CHECK(ok);
      CHECK(strstr(g_last_log, "bt: pause 1 (system's event 0x0004): for 30 s") && !strstr(g_last_log, "and data"));
      req("GET", "/api/btsys"); CHECK(strstr(g_resp_body, "\"pauses\":1,\"left\":30,\"sys_ev\":1,"));
      /* during the pause: fix6's silent-controller probe stays quiet, no second pause, LE refresh keeps it */
      REAPED(); g_now += 5000; *(long *)(h + 0x7438) = 0; fx_pump(h,4);
      CHECK(*(long *)(h + 0x7438) == g_now && NEV == 0);
      EV(0x05, 0x04, 0x00, 0x0b, 0x00, 0x13);                                  /* the DualSense's old link going */
      CHECK(strstr(g_last_log, "bt system: disconnection, handle 0x00b, reason 0x13"));
      CHECK(fx_op_cmd(ctx, 0x200c, "\x01\x00", 2) == 1 && NEV == 0 && g_nxs == 0);
      CHECK(fx_op_cmd(ctx, 0x1005, NULL, 0) == 1 && NEV == 0);
      req("GET", "/api/btsys"); CHECK(strstr(g_resp_body, "\"pauses\":1,\"left\":25,\"sys_ev\":2,"));
      /* a command of AnyPad's ends it: the event reads are back at once */
      n = g_nopcmd; CHECK(fx_op_cmd(ctx, 0x0409, "\x01\x02\x03\x04\x05\x06\x00", 7) == 1 && g_nopcmd == n + 2);
      CHECK(NEV == 40 && NACL == 20 && g_nxs == 40);
      for (ok = 1, i = 0; i < 40; i++) if (g_xs_ix[i] != i || g_xs_len[i] != 0x104) ok = 0;
      CHECK(ok);
      CHECK(strstr(g_last_log, "bt: pause 1 over (AnyPad sends a command): AnyPad reads the chip again; asking the chip about its pads' links"));
      /* J1's link is asked about first (Read RSSI, handle 2), then the command goes */
      CHECK(g_opcmd[n] == 0x1405 && g_opcmd_len[n] == 2 && g_opcmd_p[n][0] == 2 && g_opcmd_p[n][1] == 0 && g_opcmd[n + 1] == 0x0409);
      /* J1 left during the pause (its disconnection went to the system): the reply
       * "unknown connection" becomes J1's Disconnection Complete for fix6, once */
      EV(0x0e, 0x07, 0x01, 0x05, 0x14, 0x02, 0x02, 0x00, 0x00);
      CHECK(strstr(g_last_log, "bt: pad link 0x002 (slot 0) is gone; its disconnection went to the system during the pause"));
      g_ev_len = 0; CHECK(fx_op_next_event(ctx, out, 300) == 6 && memcmp(out, "\x05\x04\x00\x02\x00\x08", 6) == 0);
      g_ev_len = 0; CHECK(fx_op_next_event(ctx, out, 300) == 0);
      /* the same reply again (J1 not asked about any more), a reply to a Read RSSI that was
       * not a pause's check: nothing made (a link still there: run_vpad.c) */
      strcpy(g_last_log, "-");
      EV(0x0e, 0x07, 0x01, 0x05, 0x14, 0x02, 0x02, 0x00, 0x00);
      CHECK(fx_op_cmd(ctx, 0x1405, "\x02\x00", 2) == 1);                     /* not from a pause's end */
      EV(0x0e, 0x07, 0x01, 0x05, 0x14, 0x02, 0x02, 0x00, 0x00);
      g_ev_len = 0; CHECK(fx_op_next_event(ctx, out, 300) == 0 && strcmp(g_last_log, "-") == 0);
      /* no pad of AnyPad's: the data reads go too, and come back after 30 s */
      *(int *)L0 = 0; PENDING(); g_nioctl = 0; g_nxs = 0;
      EV(0x03, 0x0b, 0x00, 0x0c, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x01, 0x00);
      CHECK(NEV == 0 && NACL == 0 && g_nioctl == 60 && g_ioctl_ix[59] == 59);
      CHECK(strstr(g_last_log, "bt: pause 2 (system's event 0x0003)") && strstr(g_last_log, "events and data"));
      REAPED(); g_now += 29999; fx_pump(h,4); CHECK(NEV == 0 && NACL == 0);
      g_now += 1; fx_pump(h,4); CHECK(NEV == 40 && NACL == 20 && g_nxs == 60 && g_xs_ix[40] == 40 && g_xs_len[40] == 0x44c);
      CHECK(strstr(g_last_log, "bt: pause 2 over (30 s)"));
      /* AnyPad needs the chip: no pause while pairing; a pause ends when a pad of its own is not ready */
      *(long *)(h + 0x73f8) = g_now + 10000; g_nioctl = 0;
      EV(0x04, 0x0a, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x08, 0x05, 0x00, 0x01);
      CHECK(NEV == 40 && g_nioctl == 0);
      *(long *)(h + 0x73f8) = 0;
      EV(0x17, 0x06, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66);                     /* the DualSense's link key request */
      CHECK(NEV == 0 && strstr(g_last_log, "bt: pause 3 (system's event 0x0017)"));
      memset(L1, 0, 0x20); *(int *)(L1 + 0x580) = 0;
      *(int *)L1 = 1; memcpy(L1 + 4, "\x01\x02\x03\x04\x05\x06", 6);           /* the DS4 connecting */
      REAPED(); fx_pump(h,4); CHECK(NEV == 40 && NACL == 20 && strstr(g_last_log, "bt: pause 3 over (AnyPad needs it)"));
      *(int *)L1 = 0;
      /* replies to commands AnyPad did not send: a link control one pauses, others are only counted */
      EV(0x0f, 0x04, 0x00, 0x01, 0x05, 0x04);                                  /* Command Status, Create Connection */
      CHECK(NEV == 0 && strstr(g_last_log, "bt: pause 4 (system's reply 0x0405)"));
      REAPED(); g_now += 30000; fx_pump(h,4); CHECK(NEV == 40);
      EV(0x0e, 0x07, 0x01, 0x05, 0x14, 0x00, 0x0b, 0x00, 0xd8);                /* Read RSSI (OGF 5) */
      CHECK(NEV == 40);
      /* the PS5's DualSense (054c:0ce6, saved by AnyPad once) is the PS5's; a saved LE pad too */
      g_db[0][0x1c] = 1;
      EV(0x04, 0x0a, 1, 2, 3, 4, 5, 6, 0x08, 0x05, 0x00, 0x01);
      CHECK(NEV == 0 && strstr(g_last_log, "bt: pause 5"));
      g_db[0][0x1c] = 0; REAPED(); g_now += 30000; fx_pump(h,4);
      /* the PS5's data and a minute's sum */
      memcpy(g_acl, "\x0b\x20\x04\x00\xa1\x01\x00\x00", 8); g_acl_len = 8; CHECK(fx_op_next_acl(ctx, out, 64) == 8);
      g_now += 60000; fx_pump(h,4);
      CHECK(strstr(g_last_log, "bt system, a minute's sum: 9 events (connection 1, request 3, disconnection 1, security 1, replies 3, completed 0), 1 ACL (handle:count 00b:1 000:0 000:0)")
            && strstr(g_last_log, "replies to op:count 1405:2 0405:1 0000:0 0000:0;") && strstr(g_last_log, "5 pauses"));
      strcpy(g_last_log, "-"); g_now += 60000; g_us += 2000000; fx_pump(h,4); CHECK(strcmp(g_last_log, "-") == 0);   /* nothing new: no line */
      /* btyield = 1: counted and logged, never a pause; a pause running ends */
      EV(0x04, 0x0a, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x08, 0x05, 0x00, 0x01);
      CHECK(NEV == 0);
      req("POST", "/api/btyield?v=1"); CHECK(strcmp(g_resp_body, "{\"btyield\":1}") == 0 && NEV == 40);
      CHECK(strstr(g_last_log, "bt: pause 6 over (turned off)"));
      EV(0x04, 0x0a, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x08, 0x05, 0x00, 0x01);
      CHECK(NEV == 40 && strstr(g_last_log, "bt system: connection request from 66:55:44:33:22:11, class 000508, type 1"));
      req("GET", "/api/btsys"); CHECK(strstr(g_resp_body, "{\"btyield\":1,\"pauses\":6,\"left\":0,"));
      req("POST", "/api/btyield?v=2"); CHECK(g_resp_status == 400);
      req("GET", "/api/btyield?v=1"); CHECK(g_resp_status == 404);
      req("POST", "/api/btyield?v=0"); CHECK(strcmp(g_resp_body, "{\"btyield\":0}") == 0);
      { FILE *f = fopen(YIELD_FILE, "r"); CHECK(f == NULL); if (f) fclose(f); }
      /* the transport lost: the pause ends without starting transfers */
      EV(0x04, 0x0a, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x08, 0x05, 0x00, 0x01);
      CHECK(NEV == 0); REAPED(); *(int *)(ctx + 0x11750) = 1; n = g_nxs; g_now += 30000;
      *(int *)L0 = 1; ok = g_nopcmd; fx_pump(h,4); *(int *)L0 = 0;
      CHECK(NEV == 40 && NACL == 20 && g_nxs == n);
      for (i = ok; i < g_nopcmd && i < 64; i++) if (g_opcmd[i] == 0x1405) ok = -1;
      CHECK(ok != -1);                                                         /* J1 up, but no Read RSSI */
      *(int *)(ctx + 0x11750) = 0;
      /* at most 30 lines a minute */
      g_now += 60000;
      for (ok = 0, i = 0; i < 40; i++) { strcpy(g_last_log, "-");
        EV(0x05, 0x04, 0x00, 0x0b, 0x00, 0x13); if (strstr(g_last_log, "bt system: disconnection")) ok++; }
      CHECK(ok == 29);                                                          /* the pause took one line */
      g_now += 30000; fx_pump(h,4);
      fx6_g_host = NULL; EV(0x04, 0x0a, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x08, 0x05, 0x00, 0x01); fx6_g_host = g_host_mem;
      *(uint8_t **)(h + 8) = NULL; EV(0x04, 0x0a, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x08, 0x05, 0x00, 0x01);   /* no ctx: no pause */
      req("GET", "/api/btsys"); CHECK(strstr(g_resp_body, "\"pauses\":8,"));
#undef EV
#undef NEV
#undef NACL
#undef PENDING
#undef REAPED
    }
    /* fix23: Bluetooth came up above (fix22's pump): fix6's diag ran once and that function
     * stays; the reply that shows which form reaches the second function; scan enable */
    { extern char g_last_log[512]; extern uint8_t g_ev[300], g_host_mem[]; extern uint8_t *fx6_g_host; extern int g_ev_len, g_nioctl, g_ioctl_rt[256], g_ndiag;
      void fx_pick_fn(uint8_t *f, int n); int fx_cmd_ioctl(int fd, unsigned long rq, uint8_t *req);
      int fx_op_cmd(void *ctx, unsigned op, const void *p, int len); int fx_op_next_event(void *ctx, uint8_t *out, int max);
      static uint8_t f23[2 * 0x1c], ucr23[24], out[64];
      static const uint8_t cc1005[] = { 0x0e, 0x0b, 0x01, 0x05, 0x10, 0x00, 0xfd, 0x03, 0x40, 0x07, 0x00, 0x00, 0x00 };
      static const uint8_t cc0c19[] = { 0x0e, 0x05, 0x01, 0x19, 0x0c, 0x00, 0x03 };
      int r;
      CHECK(g_ndiag == 1);
      TWO(); fx_pick_fn(f23, 2);                                                        /* try 11 would be the second */
      CHECK(f23[0] == 0 && strstr(g_last_log, "function 0 of 2, interface 0 (Bluetooth worked on it)"));
      req("POST", "/api/btfunc?v=2"); TWO(); fx_pick_fn(f23, 2); CHECK(f23[0] == 2 && strstr(g_last_log, "(chosen on the page)"));
      req("POST", "/api/btfunc?v=0");
      fx_op_cmd(NULL, 0x1005, NULL, 0); fx_op_cmd(NULL, 0x1005, NULL, 0);             /* no reply to the first: 0x20 */
      fx6_g_host = NULL;                                                                /* fix6's host_open: no g_host yet */
      memcpy(g_ev, cc1005, sizeof cc1005); g_ev_len = (int)sizeof cc1005;
      CHECK(fx_op_next_event(NULL, out, sizeof out) == (int)sizeof cc1005);
      CHECK(strcmp(g_last_log, "usb: HCI function 1 answers commands sent to the device (0x20)") == 0);
      fx_op_cmd(NULL, 0x1005, NULL, 0); fx_op_cmd(NULL, 0x1005, NULL, 0);
      r = CMD(); CHECK(r == 0 && g_nioctl == 1 && g_ioctl_rt[0] == 0x20);              /* answered: that form stays */
      fx_op_cmd(NULL, 0x0c19, NULL, 0); memcpy(g_ev, cc0c19, sizeof cc0c19); g_ev_len = (int)sizeof cc0c19;
      CHECK(fx_op_next_event(NULL, out, sizeof out) == (int)sizeof cc0c19 && strcmp(g_last_log, "controller: scan enable at start 0x3 (status 0)") == 0);
      strcpy(g_last_log, "-"); fx_op_cmd(NULL, 0x0c19, NULL, 0); memcpy(g_ev, cc0c19, sizeof cc0c19); g_ev_len = (int)sizeof cc0c19;
      CHECK(fx_op_next_event(NULL, out, sizeof out) == (int)sizeof cc0c19 && strcmp(g_last_log, "-") == 0);   /* once */
      req("GET", "/api/btsys"); CHECK(strstr(g_resp_body, "\"own_ev\":" ) && strstr(g_resp_body, ",\"func\":1,\"nfunc\":2}") != NULL);
      { char before[64]; const char *q = strstr(g_resp_body, "\"own_ev\":"); snprintf(before, sizeof before, "%.20s", q);
        fx_op_cmd(NULL, 0x1009, NULL, 0); memcpy(g_ev, "\x0e\x0a\x01\x09\x10\x00\x01\x02\x03\x04\x05\x06", 12); g_ev_len = 12;
        CHECK(fx_op_next_event(NULL, out, sizeof out) == 12);                       /* no host: an own reply counts nothing */
        req("GET", "/api/btsys"); CHECK(strncmp(strstr(g_resp_body, "\"own_ev\":"), before, strlen(before)) == 0); }
      fx6_g_host = g_host_mem;
    }
    /* fix26: separate DS4 basic and full reports, once a minute; the system's
     * ACL packets in the log (handle, boundary flags, length, channel, 8 bytes) */
    { extern char g_last_log[512], g_all_log[]; extern size_t g_all_len; extern uint8_t g_acl[64], g_host_mem[];
      extern uint8_t *fx6_g_host; extern int g_acl_len;
      int fx_op_next_acl(void *ctx, uint8_t *out, int max); void fx_pump(void *h, int wait_ms);
      static const uint8_t r11[20] = { 0x02, 0x20, 0x10, 0x00, 0x0c, 0x00, 0x41, 0x00, 0xa1, 0x11, 0xc0, 0x00, 128, 128, 128, 128, 0x08, 0, 0, 0 };
      static const uint8_t r01[19] = { 0x02, 0x20, 0x0f, 0x00, 0x0b, 0x00, 0x41, 0x00, 0xa1, 0x01, 128, 128, 128, 128, 0x08, 0, 0, 0, 0 };
      static const uint8_t c11[] = { 62, 63, 0, 3, 3 }, c01[] = { 0, 0, 0, 0 };
      uint8_t *h = g_host_mem, out[64], *L0 = h + 0x5e0, p[20];
      size_t mark;
      int i;
      fx6_g_host = h;
      g_now += 120000; fx_pump(h, 4);                                   /* earlier minutes' lines out of the way */
      g_all_len = 0; g_all_log[0] = 0;                                  /* the 1 MiB of lines is full by now */
      memset(L0, 0, 0x20); *(int *)L0 = 1; *(int *)(L0 + 0xc) = 1; *(int *)(L0 + 0x10) = 2;
      memcpy(L0 + 0x64, "\x4c\x05\xcc\x09", 4);                       /* a DS4 (054c:09cc) on handle 2 */
      for (i = 0; i < 5; i++) {                                         /* report 0x11: the counter in its 9th byte */
          memcpy(p, r11, 20); p[18] = (uint8_t)(c11[i] << 2 | 1);
          memcpy(g_acl, p, 20); g_acl_len = 20; CHECK(fx_op_next_acl(NULL, out, 64) == 20);
      }
      for (i = 0; i < 4; i++) {                                         /* report 0x01: in its 7th */
          memcpy(p, r01, 19); p[16] = (uint8_t)(c01[i] << 2 | 2);
          memcpy(g_acl, p, 19); g_acl_len = 19; CHECK(fx_op_next_acl(NULL, out, 64) == 19);
      }
      memcpy(g_acl, r11, 10); g_acl_len = 10; CHECK(fx_op_next_acl(NULL, out, 64) == 10);   /* too short: not counted */
      memcpy(L0 + 0x64, "\x5e\x04\xe0\x02", 4);                       /* another kind of pad: not counted */
      memcpy(g_acl, p, 19); g_acl_len = 19; CHECK(fx_op_next_acl(NULL, out, 64) == 19);
      memcpy(L0 + 0x64, "\x4c\x05\xc4\x05", 4);                       /* the first DS4 (05c4): counted */
      p[16] = 4 << 2; memcpy(g_acl, p, 19); g_acl_len = 19; CHECK(fx_op_next_acl(NULL, out, 64) == 19);
      mark = g_all_len; g_now += 60000; fx_pump(h, 4);
      CHECK(strstr(g_all_log + mark, "bt: 1.0 DS4 reports in a minute: basic 5, full 5, full counter gaps 2\n") != NULL);
      mark = g_all_len; g_now += 60000; fx_pump(h, 4);
      CHECK(strstr(g_all_log + mark, "DS4 reports") == NULL);         /* none this minute: no line */
      /* the system's packets: not AnyPad's handle */
      memset(L0, 0, 0x20); memset(L0 + 0x64, 0, 4);
      memcpy(g_acl, "\x01\x20\x0c\x00\x08\x00\x01\x00\x02\x05\x04\x00\x11\x00\x41\x00", 16); g_acl_len = 16;
      CHECK(fx_op_next_acl(NULL, out, 64) == 16);
      CHECK(strcmp(g_last_log, "bt system ACL: handle 0x001 pb 2, 16 bytes, channel 0x0001: 0205040011004100") == 0);
      memcpy(g_acl, "\x04\x10\x03\x00\x41\x00\x01", 7); g_acl_len = 7;                       /* short continuation */
      CHECK(fx_op_next_acl(NULL, out, 64) == 7);
      CHECK(strcmp(g_last_log, "bt system ACL: handle 0x004 pb 1, 7 bytes, channel 000000: 0000000000000000") == 0);
      memcpy(g_acl, "\x0b\x20\x0c\x00\x08\x00\x40\x00\xa2\x01\x02\x03\x04\x05\x06\x07", 16); g_acl_len = 16;
      CHECK(fx_op_next_acl(NULL, out, 64) == 16);
      CHECK(strcmp(g_last_log, "bt system ACL: handle 0x00b pb 2, 16 bytes, channel 0x0040: a201020304050607") == 0);
    }
#undef TWO
#undef CMD
    printf(g_fail ? "%d check(s) failed\n" : "all fx checks passed\n", g_fail);
    return g_fail != 0;
}

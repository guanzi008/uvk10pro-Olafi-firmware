/*
 * SW Radio - overlay app for the UV-K10 Pro's Si4732 (AM / shortwave / SSB,
 * plus FM). Needs the K10 port's API extension (si_io / si_patch / si_refclk,
 * app_api.h). Power-up, tuning and RSQ follow stock 8.02.16 (0x8019cac,
 * 0x801a060, 0x8019e5c, 0x8019bdc); the SSB patch is stock's, in external
 * flash at 0xA0000.
 *
 * The receiver screen uses losehu app/si.c controls. 0 changes mode, # swaps
 * sidebands, 5 enters kHz. MENU confirms entry and EXIT backs out or closes.
 * SSB below 1 kHz is the BFO (property 0x0100), the display shows the sum.
 */

#include "../../ui/language.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "../app_api.h"

#include "station_assets.h"
#include "receiver.h"

typedef struct {
    uint8_t  mode, step[3], bw[2];   /* step: FM, AM, SSB · bw: AM, SSB */
    uint32_t hz[M_N];
} cfg_t;

typedef struct __attribute__((packed)) {   /* saved: within the 16-byte local config */
    uint16_t fm10k, amk;
    uint32_t lsb, usb;
    uint8_t  mode, st, bwv;
} saved_t;

struct globals {
    struct app_si_receiver rx;
    uint8_t inLen;
    bool     running, entry;
    bool meter;
    char     in[6];
    cfg_t    c;
    const app_api_t *A;
};
static struct globals g;
#define A (g.A)

uint64_t __aeabi_uidivmod(uint32_t n, uint32_t d){ return A->uidivmod(n, d); }
uint64_t __aeabi_uidiv(uint32_t n, uint32_t d) __attribute__((alias("__aeabi_uidivmod")));
uint64_t __aeabi_idivmod(int32_t n, int32_t d){ return A->idivmod(n, d); }
uint64_t __aeabi_idiv(int32_t n, int32_t d) __attribute__((alias("__aeabi_idivmod")));

static const char     kMode[M_N][4] = { "FM", "AM", "LSB", "USB" };
static const uint32_t kLo[M_N] = { 64000000u, 150000u, 150000u, 150000u };
static const uint32_t kHi[M_N] = { 108000000u, 30000000u, 30000000u, 30000000u };
/* AM_CHANNEL_FILTER codes 0..6 = 6/4/3/2/1/1.8/2.5 kHz; SSB AUDIOBW 0..5 = 1.2/2.2/3/4/0.5/1 kHz */
static const char kBwAm[7][4]  = { "6k", "4k", "3k", "2k", "1k", "1.8", "2.5" };
static const char kBwSsb[6][4] = { "1.2", "2.2", "3k", "4k", ".5k", "1k" };
static void clearLine(uint8_t l) { for (uint8_t x = 0; x < 128; x++) A->fb[l][x] = 0; }

/* ---------------------------------------------------------------- Si4732 */
static bool isSsb(void) { return g.c.mode>=M_LSB; }
static unsigned si(void) { return isSsb()?2:g.c.mode; }
static void readStep(void)
{
    A->asset_read(STEP_OFFSET + 4u*(8u*si()+g.c.step[si()]),&g.rx.spacing,4);
    if (!g.rx.spacing) g.rx.spacing=1000;
}
static void control(unsigned op)
{
    g.rx.mode=g.c.mode; g.rx.hz=g.c.hz[g.c.mode]; g.rx.bandwidth=g.c.bw[isSsb()];
    A->si_control(op,&g.rx);
}
static void clearRds(void)
{
    g.rx.rds=false; g.rx.scroll=0; g.rx.ab=0; g.rx.clock[0]=0;
    for (unsigned i=0;i<8;++i) g.rx.ps[i]=' ';
    for (unsigned i=0;i<64;++i) g.rx.text[i]=' ';
}
static void tune(void) { clearRds(); control(SI_RX_TUNE); }
static void powerUp(void)
{
    readStep(); clearRds();
    if (isSsb()) {
        A->display_clear();
        A->print_normal(LCD_STR("Loading SSB patch...", "加载单边带补丁"),0,127,2);
        A->blit_full();
    }
    control(SI_RX_OPEN);
}

/* ------------------------------------------------------------------- UI */
static char *put(char *o, const char *s) { while (*s) *o++ = *s++; return o; }
__attribute__((noinline)) static char *putu(char *o, uint32_t v) { return A->append_u32(o, v); }

static void stepText(char *o, uint32_t s)
{
    if (s >= 1000u) { o = putu(o, s / 1000u); *o++ = 'k'; }
    else o = putu(o, s);
    *o = 0;
}

/* losehu app/si.c, SI4732_Display. The K10 LCD API numbers its seven
 * content pages separately from the top status page. */
static void drawStatus(void)
{
    A->status_clear();
    A->draw_battery();
    A->print_tiny(g.rx.seeking ? "SEEK" : "Si4732",2,1,true,true);
    A->blit_status();
}

static void centered(const char *s, uint8_t y)
{
    unsigned n=0; while (s[n] && n<31) ++n;
    A->print_tiny(s,(128-n*4)/2,y,false,true);
}

static void drawFreq(void)
{
    clearLine(2); clearLine(3);
    unsigned khz=g.c.hz[g.c.mode]/1000u;
    char b[10], *o=putu(b,khz/1000);
    *o++='.'; *o++='0'+khz/100%10; *o++='0'+khz/10%10; *o++='0'+khz%10; *o=0;
    A->display_freq(b,64-((o-b-1)*13+3)/2,2,false);
    A->print_tiny(kMode[g.c.mode],115,20,false,true);
    if (isSsb()) {
        *A->append_i32(b,g.rx.bfo)=0;
        A->print_tiny(b,100,30,false,true);
    }
    A->blit_page(3); A->blit_page(4);
}

static void readRds(void)
{
    for (unsigned i=0;i<12;++i) {
        control(SI_RX_RDS);
        if (!g.rx.has_group) break;
    }
}

static void drawRsq(bool blit)
{
    char b[32], *o;
    clearLine(0); clearLine(1);
    if (g.meter) {
        for (unsigned i=0;i<128 && i<2u*g.rx.rssi;++i) A->fb[0][i]=0x3c;
        *putu(put(b,"SNR "),g.rx.snr)=0;
        A->print_tiny(b,0,8,false,true);
    }
    if (g.rx.rds && g.c.mode==M_FM) {
        A->asset_read(GENRE_OFFSET + 24u*g.rx.pty,b,24); b[24]=0;
        centered(b,8);
        clearLine(5);
        A->print_tiny(g.rx.ps,0,42,false,true);
        A->print_tiny(g.rx.clock,53,42,false,true);
        if (blit) A->blit_page(6);
        A->print_tiny("RDS",114,8,false,true);
        clearLine(6);
        unsigned n=0; while(n<64 && g.rx.text[n]) ++n;
        if (g.rx.scroll>=n || n<31) g.rx.scroll=0;
        o=b;
        for (unsigned i=g.rx.scroll;i<n && o<b+31;++i) *o++=g.rx.text[i];
        *o=0;
        A->print_tiny(b,0,48,false,true);
        if (n>31) g.rx.scroll=(g.rx.scroll+1)%(n-30);
        if (blit) A->blit_page(7);
    }
    if (blit) { A->blit_page(1); A->blit_page(2); }
}

static void draw(void)
{
    char b[40], *o;
    A->display_clear(); drawStatus();
    if (!g.rx.ok || g.entry) {
        if (!g.rx.ok) A->print_normal(LCD_STR("Si4732 not ready","芯片未就绪"),0,127,2);
        else {
            o=put(b,"> ");
            for (unsigned i=0;i<g.inLen;++i) *o++=g.in[i];
            *put(o," kHz")=0; A->print_normal(b,2,0,1);
        }
        A->blit_full(); return;
    }
    drawFreq();
    o=put(b,"STP "); stepText(o,g.rx.spacing);
    while (*o) ++o;
    o=putu(put(o," ATT "),g.rx.att);
    if (g.c.mode!=M_FM) o=put(put(o," BW "),isSsb()?kBwSsb[g.c.bw[1]]:kBwAm[g.c.bw[0]]);
    *o=0; centered(b,36);
    if (g.c.mode!=M_FM) {
        struct {uint16_t low, high; char name[28];} band;
        unsigned khz=g.c.hz[g.c.mode]/1000;
        for (unsigned i=0;i<GENRE_OFFSET;i+=sizeof(band)) {
            if (A->asset_read(i,&band,sizeof(band))!=sizeof(band)) break;
            if (khz>=band.low && khz<=band.high) { band.name[27]=0; centered(band.name,50); break; }
        }
    }
    drawRsq(false); A->blit_full();
}
/* ------------------------------------------------------------------ keys */
static void clampHz(void)
{
    uint32_t *h = &g.c.hz[g.c.mode];
    if (*h < kLo[g.c.mode]) *h = kHi[g.c.mode];
    else if (*h > kHi[g.c.mode]) *h = kLo[g.c.mode];
}

static void stepTune(int8_t d)
{
    const uint32_t s = g.rx.spacing;
    uint32_t *h = &g.c.hz[g.c.mode];
    if (d > 0) *h = (*h / s + 1u) * s;                 /* snap to the step grid */
    else if (d < 0) *h = (*h % s) ? (*h / s) * s : *h - s;
    clampHz();
    tune();
}

static void mode(uint8_t next)
{
    uint8_t old=g.c.mode; g.c.mode=next; g.rx.bfo=0; g.rx.seeking=false;
    if (old>=M_LSB && next>=M_LSB && g.rx.ok) {
        g.c.hz[next]=g.c.hz[old]; tune();
    } else powerUp();
}

static void onKey(uint8_t k)
{
    if (g.entry) {
        if (k<=APP_KEY_9 && g.inLen<sizeof(g.in)) g.in[g.inLen++]='0'+k;
        else if (k==APP_KEY_EXIT) { if (g.inLen) --g.inLen; else g.entry=false; }
        else if (k==APP_KEY_MENU) {
            unsigned khz=0;
            for (unsigned i=0;i<g.inLen;++i) khz=khz*10+g.in[i]-'0';
            if (khz>=kLo[g.c.mode]/1000 && khz<=kHi[g.c.mode]/1000) {
                g.c.hz[g.c.mode]=khz*1000; g.rx.bfo=0; tune(); g.entry=false;
            }
        }
        return;
    }
    unsigned group=si();
    switch(k) {
    case APP_KEY_UP: case APP_KEY_DOWN:
        g.rx.bfo=0; stepTune(A->nav_dir(k)); break;
    case APP_KEY_1: case APP_KEY_7:
        if (k==APP_KEY_1 && g.c.step[group]<(group?7u:6u)) ++g.c.step[group];
        if (k==APP_KEY_7 && g.c.step[group]) --g.c.step[group];
        readStep();
        break;
    case APP_KEY_2: case APP_KEY_8: {
        if (k==APP_KEY_2 && g.rx.att<37) ++g.rx.att;
        if (k==APP_KEY_8 && g.rx.att) --g.rx.att;
        control(SI_RX_ATT); break;
    }
    case APP_KEY_3: case APP_KEY_9:
        if (!isSsb()) control(k==APP_KEY_3?SI_RX_SEEK_UP:SI_RX_SEEK_DOWN);
        break;
    case APP_KEY_4: g.meter=!g.meter; break;
    case APP_KEY_5: g.entry=true; g.inLen=0; break;
    case APP_KEY_6:
        if (g.c.mode!=M_FM) { unsigned ssb=isSsb(); g.c.bw[ssb]=(g.c.bw[ssb]+1)%(ssb?6:7); control(SI_RX_BW); }
        break;
    case APP_KEY_SIDE1: case APP_KEY_SIDE2:
        if (isSsb()) {
            int b=g.rx.bfo+(k==APP_KEY_SIDE1?10:-10);
            if (b>=-32000 && b<=32000) { g.rx.bfo=b; tune(); }
        } break;
    case APP_KEY_0: mode(g.c.mode==M_FM?M_AM:g.c.mode==M_AM?M_LSB:M_FM); break;
    case APP_KEY_F: if (isSsb()) mode(g.c.mode==M_LSB?M_USB:M_LSB); break;
    case APP_KEY_EXIT:
        if (g.rx.seeking) { g.rx.seeking=false; tune(); }
        else g.running=false;
        break;
    }
}
static void defaults(void)
{
    g.c.mode = M_AM;
    g.c.hz[M_FM] = 98000000u; g.c.hz[M_AM] = 9650000u;
    g.c.hz[M_LSB] = 7100000u; g.c.hz[M_USB] = 14200000u;
    g.c.step[0] = 2; g.c.step[1] = 1; g.c.step[2] = 2;
    g.c.bw[0] = 0; g.c.bw[1] = 2;
}

static void load(void)
{
    saved_t v;
    A->cfg_load((uint8_t *)&v, sizeof(v));
    defaults();
    if (v.mode >= M_N) return;
    g.c.mode = v.mode;
    g.c.hz[M_FM] = v.fm10k * 10000u; g.c.hz[M_AM] = v.amk * 1000u;
    g.c.hz[M_LSB] = v.lsb; g.c.hz[M_USB] = v.usb;
    g.c.step[0] = v.st & 3u; g.c.step[1] = (v.st >> 2) & 7u; g.c.step[2] = (uint8_t)(v.st >> 5);
    if (v.bwv & 0x80u) g.c.step[0] |= (v.bwv >> 1) & 4u;
    else {
        if (g.c.step[0]==3) g.c.step[0]=4;
        if (g.c.step[1]==4) g.c.step[1]=5;
    }
    g.c.bw[0] = v.bwv & 7u; g.c.bw[1] = (v.bwv >> 4) & 7u;
    for (uint8_t m = 0; m < M_N; m++)
        if (g.c.hz[m] < kLo[m] || g.c.hz[m] > kHi[m]) { defaults(); return; }
    if (g.c.step[0] > 6 || g.c.bw[0] > 6 || g.c.bw[1] > 5) defaults();
}

static void save(void)
{
    saved_t v;
    v.fm10k = (uint16_t)(g.c.hz[M_FM] / 10000u); v.amk = (uint16_t)(g.c.hz[M_AM] / 1000u);
    v.lsb = g.c.hz[M_LSB]; v.usb = g.c.hz[M_USB];
    v.mode = g.c.mode;
    v.st = (uint8_t)((g.c.step[0] & 3u) | (g.c.step[1] << 2) | (g.c.step[2] << 5));
    v.bwv = (uint8_t)(0x80u | ((g.c.step[0]&4u)<<1) | g.c.bw[0] | (g.c.bw[1] << 4));
    A->cfg_save((const uint8_t *)&v, sizeof(v));
}

__attribute__((section(".text.entry"), used))
void app_main(const app_api_t *api)
{
    A = api;
    A->backlight_on();
    if (A->api_size < APP_API_SIZE_OLAFI_SI || !A->si_control) {
        A->display_clear();
        A->print_normal(LCD_STR("No Si4732 / K10 FW", "需K10短波固件"), 0, 127, 3);
        A->blit_full();
        A->delay_ms(1500);
        return;
    }
    load();
    if (A->api_size >= offsetof(app_api_t, fm_shortcut) + sizeof(A->fm_shortcut) &&
        A->fm_shortcut && *A->fm_shortcut)
        g.c.mode = M_FM;

    A->set_af(APP_AF_MUTE);                 /* BK4829 quiet, Si4732 owns the speaker */
    A->audio_path(true);
    powerUp();

    g.running = g.meter = true;
    uint8_t held = APP_KEY_INVALID, t = 0;
    uint16_t heldMs = 0;
    bool ignore = true, dirty = true;
    while (g.running) {
        const uint8_t key = A->get_key();
        if (ignore) {
            if (key == APP_KEY_INVALID) ignore = false;
        } else if (key == APP_KEY_SAVER) {
            held = APP_KEY_INVALID;
        } else if (key == APP_KEY_INVALID || key == APP_KEY_WAKE || key == APP_KEY_PTT) {
            held = APP_KEY_INVALID; heldMs = 0;
            if (key == APP_KEY_WAKE) dirty = true;
        } else if (key != held) {
            A->backlight_on();
            held = key; heldMs = 0;
            onKey(key);
            dirty = true;
        } else if (!g.entry && g.rx.ok && (key == APP_KEY_UP || key == APP_KEY_DOWN)) {
            heldMs = (uint16_t)(heldMs + 50u);
            if (heldMs >= 400u) { onKey(key); dirty=true; }   /* repeat: frequency lines only */
        }
        const bool saver = key == APP_KEY_SAVER;
        if (dirty && !saver) { draw(); dirty = false; t = 0; }
        else if (++t >= 10) {                     /* RSQ every 0.5 s, lines 5-6 only */
            t=0; control(SI_RX_SIGNAL);
            if (g.rx.seeking) {
                control(SI_RX_SEEK_STATUS);
                if (!g.rx.seeking) {
                    uint32_t hz=g.rx.hz;
                    if (hz>=kLo[g.c.mode] && hz<=kHi[g.c.mode]) g.c.hz[g.c.mode]=hz;
                    tune(); dirty=true;
                }
            } else if (g.c.mode==M_FM && g.rx.ok) readRds();
            if (!saver && !g.entry && g.rx.ok) drawRsq(true);
        }
        if (!g.running) break;
        for (uint8_t i = 0; i < 5; i++) { A->delay_ms(10); A->backlight_update(); }
    }

    control(SI_RX_CLOSE);
    A->audio_path(false);
    while (A->get_key() != APP_KEY_INVALID) A->delay_ms(10);
    save();
}

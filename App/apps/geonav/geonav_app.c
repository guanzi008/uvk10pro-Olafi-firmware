/* Copyright 2026 — Apache-2.0
 * GeoNav: bearing and distance from GNSS or the shared APRS point to a target
 * handed off by a receiver overlay.
 */
#include <stdint.h>
#include <stdbool.h>
#include "../app_api.h"
#include "../aprs_history.h"
#include "../../app/k10_aprs_modem.h"
#include "../geonav_handoff.h"
#include "geonav_assets.h"

#define LAT_MAX_CAS  32400000L
#define LON_MAX_CAS  64800000L
#define CIRCLE_CAS  129600000L
#define BATTERY_MS       5000u
#define LOOP_MS            20u
#define CX     ((int16_t)DIAL_R)    /* dial centre, both axes */
#define COL_X              58u     /* right column, beside the dial */
#define RULE_Y             26u
#define ROW_ALT_Y          30u
#define ROW_EL_Y           38u
#define ROW_SCALE_Y        46u
#define STATUS_RIGHT       76u
#define ICON_X             53u
#define HINT_Y             50u
#define UI(off) (ui + (off) - T_TITLE)

static const app_api_t *A;

uint64_t __aeabi_uidivmod(uint32_t n, uint32_t d) { return A->uidivmod(n, d); }
uint64_t __aeabi_uidiv(uint32_t n, uint32_t d) __attribute__((alias("__aeabi_uidivmod")));
uint64_t __aeabi_idivmod(int32_t n, int32_t d) { return A->idivmod(n, d); }
uint64_t __aeabi_idiv(int32_t n, int32_t d) __attribute__((alias("__aeabi_idivmod")));

static char *put(char *out, const char *s)
{
    while (*s) *out++ = *s++;
    return out;
}

static uint32_t abs32(int32_t value)
{
    return value < 0 ? (uint32_t)-value : (uint32_t)value;
}

static uint32_t isqrt32(uint32_t n)
{
    uint32_t root = 0u, bit = 1u << 30;
    while (bit > n) bit >>= 2;
    while (bit) {
        if (n >= root + bit) {
            n -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return root;
}

/* Compass bearing of the (east, north) vector, in whole degrees. */
static uint16_t bearing(int32_t east, int32_t north)
{
    const uint32_t ae = abs32(east), an = abs32(north);
    const uint32_t mn = ae < an ? ae : an, mx = ae < an ? an : ae;
    uint32_t t, angle;
    if (!mx) return 0u;
    t = (mn << 12) / mx;
    angle = (450u * t + ((156u * t * (4096u - t)) >> 12) + 2048u) >> 12;
    if (ae > an) angle = 900u - angle;
    if (north < 0) angle = 1800u - angle;
    if (east < 0) angle = 3600u - angle;
    angle = (angle + 5u) / 10u;
    return (uint16_t)(angle >= 360u ? 0u : angle);
}

/* Read both the saved point and the on-air DDMM.hhN/DDDMM.hhE form.
 * The separator is NUL in the saved profile and a symbol table on air. */
static bool point(const char *q, int32_t *lat, int32_t *lon)
{
    for (unsigned h=0; h<2; h++, q+=9) {
        unsigned deg=0, v=0;
        for (unsigned k=0; k<7+h; k++) {
            if (k==2+h) { deg=v; v=0; }
            if (k==4+h && q[k]=='.') continue;
            unsigned digit=(unsigned)(q[k]-'0');
            if (digit>9 || k==4+h) return false;
            v=v*10+digit;
        }
        int32_t cas=(deg*6000+v)*60;
        if (v>=6000 || cas>(LAT_MAX_CAS<<h)) return false;
        if (q[7+h]==('S'+4*h)) cas=-cas;
        else if (q[7+h]!=('N'-9*h)) return false;
        *(h ? lon : lat)=cas;
    }
    return true;
}

static unsigned home_position(int32_t *lat, int32_t *lon)
{
    char raw[19];
    unsigned source=A->aprs_read(raw,true);
    return source && point(raw,lat,lon) ? source : 0;
}

static uint8_t slen(const char *s)
{
    const char *e = s;
    while (*e) e++;
    return (uint8_t)(e - s);
}

/* Cosine of 0..90 degrees, Q1000. */
static int32_t cosine(uint32_t deg)
{
    uint16_t c = 0u;
    A->asset_read((uint16_t)(COS_Q1000 + deg * 2u), &c, sizeof(c));
    return c;
}

static bool target_valid(const geonav_handoff_t *target, int16_t n)
{
    return n >= (int16_t)sizeof(*target) &&
           (target->flags & GEONAV_HAS_POS) != 0u &&
           target->lat_cas >= -LAT_MAX_CAS && target->lat_cas <= LAT_MAX_CAS &&
           target->lon_cas >= -LON_MAX_CAS && target->lon_cas <= LON_MAX_CAS;
}

/* Equirectangular distance is accurate over radio range (a radiosonde, an APRS
 * station heard directly or through digipeaters). Scaling keeps the squared
 * vector inside uint32_t even across a hemisphere. */
static uint32_t navigation(int32_t home_lat, int32_t home_lon,
                           int32_t target_lat, int32_t target_lon,
                           uint16_t *heading)
{
    int32_t north = target_lat - home_lat;
    int32_t east = target_lon - home_lon;
    if (east > LON_MAX_CAS) east -= CIRCLE_CAS;
    else if (east < -LON_MAX_CAS) east += CIRCLE_CAS;

    const int32_t mean_lat = home_lat / 2 + target_lat / 2;
    uint32_t lat_deg = (abs32(mean_lat) + 180000u) / 360000u;
    if (lat_deg > 90u) lat_deg = 90u;
    const int32_t cos_q1000 = cosine(lat_deg);

    uint32_t unit = 1u;
    while (abs32(north) / unit > 30000u || abs32(east) / unit > 30000u)
        unit *= 10u;
    north /= (int32_t)unit;
    east /= (int32_t)unit;
    east = east * cos_q1000 / 1000;
    *heading = bearing(east, north);

    const uint32_t an = abs32(north), ae = abs32(east);
    const uint32_t root_cas = isqrt32(an * an + ae * ae) * unit;
    /* 111200 m/degree divided by 360000 centi-arcseconds/degree = 139/450. */
    return (root_cas / 450u) * 139u + ((root_cas % 450u) * 139u + 225u) / 450u;
}

static void status(const char *ui, const char *label, unsigned source)
{
    A->status_clear();
    A->print_inverse(UI(T_TITLE), 2u, 0u, true, true,
                     (uint8_t)(2u + T_TITLE_CHARS * 4u));
    A->print_tiny(label, (uint8_t)(STATUS_RIGHT - slen(label) * 4u), 1u, true, true);
    if (*A->rx_session) A->print_tiny("RX", 29u, 1u, true, true);
    if (source) A->print_tiny(source == 2 ? "GPS" : "MEM", 80u, 1u, true, true);
    A->draw_battery();
}

static void message_screen(const char *ui, uint16_t first, uint16_t second,
                           uint16_t hint)
{
    A->display_clear();
    for (uint8_t page = 0u; page < ICON_PAGES; page++)
        A->asset_read((uint16_t)(ICON + page * ICON_W), A->fb[page] + ICON_X, ICON_W);
    A->print_bold(UI(first), 0u, 127u, 4u);
    A->print_normal(UI(second), 0u, 127u, 5u);
    A->print_tiny(UI(hint), (uint8_t)((128u - slen(UI(hint)) * 4u) / 2u), HINT_Y,
                  false, true);
}

static void plot(int16_t x, int16_t y, bool black)
{
    if ((uint16_t)x >= 128u || (uint16_t)y >= 56u)
        return;
    uint8_t *b = &A->fb[y >> 3][x];
    const uint8_t mask = (uint8_t)(1u << (y & 7));
    *b = black ? (uint8_t)(*b | mask) : (uint8_t)(*b & ~mask);
}

/* Bresenham: the resident draw_line leaves gaps in steep lines. */
static void segment(int16_t x0, int16_t y0, int16_t x1, int16_t y1)
{
    const int16_t dx = x1 > x0 ? x1 - x0 : x0 - x1;
    const int16_t dy = y1 > y0 ? y0 - y1 : y1 - y0;   /* -|dy| */
    const int16_t sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int16_t err = dx + dy;
    for (;;) {
        plot(x0, y0, true);
        if (x0 == x1 && y0 == y1) return;
        const int16_t e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

/* The static compass geometry is generated alongside the dial bitmap. */
static void arrow(int8_t p[8], unsigned heading)
{
    unsigned angle=heading>180 ? 360-heading : heading;
    A->asset_read(ARROWS + (angle>90 ? 180-angle : angle)*8u, p, 8);
    for (unsigned axis=0; axis<2; axis++) {
        if (axis ? angle>90 : heading>180) {
            for (unsigned i=axis; i<6; i+=2) p[i]=2*CX-p[i];
            p[6+axis]=-p[6+axis];
        }
    }
    segment(CX, CX, p[0], p[1]);
    for (unsigned i=2; i<=4; i+=2)
        segment(p[0], p[1], p[i], p[i+1]);
}

static void row(const char *label, const char *value, uint8_t right, uint8_t y)
{
    A->print_tiny(label, COL_X + 2u, y, false, true);
    A->print_tiny(value, (uint8_t)(right - slen(value) * 4u), y, false, true);
}

static void degree_ring(uint8_t x, uint8_t y)
{
    A->draw_rect(A->fb, x, y, (int16_t)(x + 2u), (int16_t)(y + 2u), true);
}

static void draw_navigation(const char *ui, const geonav_handoff_t *target,
                            int32_t home_lat, int32_t home_lon)
{
    char line[24], table[T_DIR_STRIDE];
    char *out;
    int8_t p[8];
    uint16_t heading;
    const uint32_t distance_m = navigation(home_lat, home_lon,
                                           target->lat_cas, target->lon_cas, &heading);
    A->display_clear();

    /* Fixed dial, then the azimuth: a radial from home to the rim, ended by
     * an arrow tip on the graduation. */
    for (uint8_t page = 0u; page < DIAL_PAGES; page++)
        A->asset_read((uint16_t)(DIAL + page * DIAL_W), A->fb[page], DIAL_W);
    arrow(p, heading);

    /* 1-2-5 range ring: twice the ring covers at least 1.25 x the distance,
     * so the target never reaches the arrow tip. */
    uint32_t ring_m = 100u;
    for (uint8_t k = 0u; ring_m * 8u < distance_m * 5u; k = k == 2u ? 0u : (uint8_t)(k + 1u))
        ring_m = k == 1u ? ring_m * 5u / 2u : ring_m * 2u;
    const int radius = (int)(distance_m * DIAL_RING / ring_m);
    p[0] = CX + ((p[6]*radius + 32) >> 6);
    p[1] = CX + ((p[7]*radius + 32) >> 6);
    for (int16_t dy = -3; dy <= 3; dy++)
        for (int16_t dx = -3; dx <= 3; dx++) {
            const int16_t d = (int16_t)((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy));
            if (d <= 3) plot(p[0] + dx, p[1] + dy, d < 3);   /* blip in a white halo */
        }
    A->draw_rect(A->fb, CX - 1, CX - 1, CX + 1, CX + 1, true);

    /* Distance in big digits, its unit beside them. */
    const char *unit = UI(T_KM) + 1;
    out = line;
    if (distance_m < 1000u) {
        out = A->append_u32(out, distance_m); unit = UI(T_M) + 1;
    } else if (distance_m < 100000u) {
        out = A->append_u32(out, distance_m / 1000u); *out++ = '.';
        *out++ = (char)('0' + (distance_m % 1000u) / 100u);
    } else {
        out = A->append_u32(out, (distance_m + 500u) / 1000u);
    }
    *out = '\0';
    A->display_freq(line, COL_X, 0u, false);
    uint8_t x = COL_X;
    for (const char *c = line; *c; c++) x = (uint8_t)(x + (*c == '.' ? 3u : 13u));
    A->print_normal(unit, (uint8_t)(x + 2u), 0u, 1u);

    /* "AZ 327° NNW": tag, whole degrees, ring, 16-point direction. */
    const uint8_t direction = (uint8_t)(((uint32_t)heading * 2u + 22u) / 45u) & 15u;
    A->asset_read((uint16_t)(T_DIR + direction * T_DIR_STRIDE), table, T_DIR_STRIDE);
    A->print_inverse(UI(T_AZ), COL_X + 2u, 2u, false, true, COL_X + 10u);
    out = A->append_u32(line, heading); *out = '\0';
    A->print_bold(line, COL_X + 14u, 0u, 2u);
    x = (uint8_t)(COL_X + 14u + (uint8_t)(out - line) * 7u);
    degree_ring(x, 16u);
    A->print_normal(table, (uint8_t)(x + 5u), 0u, 2u);

    for (x = COL_X + 2u; x < 128u; x += 2u)
        A->fb[RULE_Y >> 3][x] |= (uint8_t)(1u << (RULE_Y & 7u));

    if (target->flags & GEONAV_HAS_ALT)
        out = put(A->append_i32(line, target->alt_m), UI(T_M));
    else {
        line[0] = line[1] = '-';
        out = line + 2;
    }
    *out = '\0';
    row(UI(T_ALT), line, 128u, ROW_ALT_Y);

    /* Elevation over a flat horizon, from the target altitude. */
    if (target->flags & GEONAV_HAS_ALT) {
        out = A->append_u32(line, bearing(target->alt_m > 0 ? target->alt_m : 0,
                                          (int32_t)distance_m));
        *out = '\0';
        row(UI(T_EL), line, 123u, ROW_EL_Y);
        degree_ring(124u, ROW_EL_Y);
    } else {
        row(UI(T_EL), line, 128u, ROW_EL_Y);   /* line still holds the ALT row's "--" */
    }

    out = ring_m < 1000u ? put(A->append_u32(line, ring_m), UI(T_M))
                         : put(A->append_u32(line, ring_m / 1000u), UI(T_KM));
    *out = '\0';
    row(UI(T_SCALE), line, 128u, ROW_SCALE_Y);
}

/* No libc is linked into overlays. */
void *memset(void *d, int c, size_t n)
{
    for (size_t i=0; i<n; i++) ((uint8_t *)d)[i]=c;
    return d;
}
void *memcpy(void *d, const void *s, size_t n)
{
    for (size_t i=0; i<n; i++) ((uint8_t *)d)[i]=((const uint8_t *)s)[i];
    return d;
}

/* Mic-E encodes latitude in the AX.25 destination and longitude in
 * the first three information bytes. Ignore position ambiguity. */
static bool mice(const uint8_t *f, const uint8_t *info, int32_t *lat, int32_t *lon)
{
    unsigned a=0;
    for (unsigned i=0; i<6; i++) {
        unsigned c=f[i]>>1;
        c-=c>='P' ? 'P' : c>='A' ? 'A' : '0';
        if (c>9) return false;
        a=a*10+c;
    }
    unsigned d=info[1]-28u, m=info[2]-28u, h=info[3]-28u;
    if (d>99 || m>99 || h>99 || a%10000>=6000 || a>900000) return false;
    if (f[4]>='P'*2) d+=100;
    if (d>=180) d-=d<190 ? 80 : 190;
    if (m>=60) m-=60;
    *lat=(a/10000*6000+a%10000)*(f[3]>='P'*2 ? 60 : -60);
    *lon=(d*6000+m*100+h)*(f[5]>='P'*2 ? -60 : 60);
    return true;
}

static bool update_target(geonav_handoff_t *msg, const struct aprs_packet *pkt,
                          const uint8_t *f, unsigned n)
{
    /* Full callsign including SSID. */
    for (unsigned i=0; i<sizeof(pkt->sender); i++) {
        if (pkt->sender[i]!=msg->label[i]) return false;
        if (!pkt->sender[i]) break;
    }
    /* Address list and UI/PID are already validated by aprs_unpack. */
    unsigned i=13;
    while (!(f[i]&1)) i+=7;
    i+=3;
    const uint8_t *q=f+i;
    int32_t la,lo,alt=0;
    uint8_t flags=GEONAV_HAS_POS;
    if (*q=='!' || *q=='=' || *q=='/' || *q=='@') {
        unsigned off=(*q=='/' || *q=='@') ? 8 : 1;
        if (i+off+19+2>n || !point((const char *)q+off,&la,&lo)) return false;
    } else if (i+9+2>n || !(*q=='\'' || *q=='`' || *q==28 || *q==29) ||
               !mice(f,q,&la,&lo)) return false;
    else {
        unsigned j=i+9;
        if (j<n-2 && (f[j]=='\'' || f[j]=='\x60' || f[j]=='>' || f[j]==']')) j++;
        if (j+4<=n-2 && f[j+3]=='}') {
            for (unsigned k=0; k<3; k++) {
                unsigned digit=f[j+k]-33u;
                if (digit>=91) { alt=0; break; }
                alt=alt*91+digit;
                if (k==2) { alt-=10000; flags|=GEONAV_HAS_ALT; }
            }
        }
    }
    if (!(la|lo)) return false;
    msg->lat_cas=la;
    msg->lon_cas=lo;
    msg->alt_m=alt;
    msg->flags=flags;
    return true;
}

/* While the dial owns the overlay, use the resident Bell 202 modem.
 * Yield between frames for keys/GPS. Never block EXIT on a noisy signal. */
struct listener {
    struct aprs_demodulator demod;
    int32_t dc;
};

static bool listen(struct listener *rx, struct aprs_session *s, geonav_handoff_t *msg)
{
    struct aprs_packet pkt;
    uint32_t next=A->cycles_48mhz();
    for (unsigned i=1; ; i++) {
        while ((int32_t)(A->cycles_48mhz()-next)<0) {}
        next+=48000000u/8000;
        int sample=A->af_capture_sample();
        rx->dc+=sample-(rx->dc>>8);
        unsigned n=A->aprs_sample(&rx->demod,sample-(rx->dc>>8),&pkt);
        if (n) {
            const uint8_t *f=rx->demod.frame;
            s->count=aprs_push(s->history,s->arena,s->count,f,n,A);
            s->nOk++;
            int32_t lat=msg->lat_cas, lon=msg->lon_cas, alt=msg->alt_m;
            uint8_t flags=msg->flags;
            bool matched=update_target(msg,&pkt,f,n);
            if (matched || ++s->cur>=s->count) { s->cur=0; s->top=0; }
            return matched && (lat!=msg->lat_cas || lon!=msg->lon_cas ||
                               alt!=msg->alt_m || flags!=msg->flags);
        }
        if (i>=400 && (!rx->demod.active || !rx->demod.length || i>=20000)) return false;
    }
}

__attribute__((section(".text.entry"), used))
void app_main(const app_api_t *api)
{
    /* Sonde handoffs remain snapshots. APRS sessions follow the selected source. */
    geonav_handoff_t msg;
    char from[APP_NAME_LEN + 1];
    char label[sizeof(msg.label) + 1u];
    char ui[UI_SIZE];
    int32_t home_lat = 0, home_lon = 0;
    A = api;
    const int16_t received = A->handoff_read(&msg, sizeof(msg), from);
    const bool have_target = target_valid(&msg, received);
    unsigned source = home_position(&home_lat, &home_lon);
    /* The target identifier goes to the status line: printable ASCII only. */
    uint8_t n = 0u;
    while (have_target && n < sizeof(msg.label) &&
           (uint8_t)(msg.label[n] - ' ') <= (uint8_t)('~' - ' ')) {
        label[n] = msg.label[n];
        n++;
    }
    label[n] = '\0';
    A->asset_read(T_TITLE, ui, UI_SIZE);
    A->backlight_on();
    A->battery_sample();
    status(ui, label, source);
    if (!have_target)
        message_screen(ui, T_NO_TARGET, T_OPEN_SOURCE, T_BACK);
    else if (!source)
        message_screen(ui, T_QTH_MISSING, T_SET_HOME, T_BACK);
    else
        draw_navigation(ui, &msg, home_lat, home_lon);
    A->blit_status(); A->blit_full();

    struct aprs_session *s=have_target ? *api->rx_session : NULL;
    struct listener rx={.dc=2048*256};
    if (s) {
        api->af_capture_open();
        api->set_af(APP_AF_FM);
    }
    uint8_t previous = APP_KEY_INVALID;
    uint32_t battery_at = A->ticks_ms();
    uint32_t check_at = battery_at;
    for (;;) {
        bool moved=s && listen(&rx,s,&msg);
        const uint8_t key = A->get_key();
        if (key != previous && key == APP_KEY_EXIT) {
            if (s) {
                A->af_capture_close();
                A->set_af(APP_AF_MUTE);
            }
            if (received >= 0 && from[0]) A->handoff(from, &msg, (uint8_t)received);
            return;
        }
        previous = key;
        const uint32_t now = A->ticks_ms();
        if (have_target && (moved || now - check_at >= 1000u)) {
            check_at = now;
            int32_t lat = 0, lon = 0;
            unsigned next = home_position(&lat, &lon);
            if (moved || next != source || lat != home_lat || lon != home_lon) {
                source = next;
                home_lat = lat;
                home_lon = lon;
                status(ui, label, source);
                if (source) draw_navigation(ui, &msg, lat, lon);
                else message_screen(ui, T_QTH_MISSING, T_SET_HOME, T_BACK);
                A->blit_status(); A->blit_full();
            }
        }
        if (now - battery_at >= BATTERY_MS) {
            battery_at = now;
            A->battery_sample(); status(ui, label, source); A->blit_status();
        }
        A->backlight_update();
        if (!s) A->delay_ms(LOOP_MS);
    }
}

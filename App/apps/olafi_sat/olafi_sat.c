/* UV-K10 Pro adaptation of losehu doppler/ tle/tle.c PIC_DISPLAY and SGP4. */
#include "../olafi_fsk.h"
#include "solver.h"
#include "polar.inc"

#define TLE_MAGIC 0x32454c54u
struct catalogue { uint32_t magic, count; int32_t lat, lon, altitude; };
struct radio_pair { uint32_t down, up; uint16_t tx_tone, reserved; };
struct satellite {
    char name[20];
    uint32_t epoch;
    float elements[7], epoch_fraction, gmst;
};
_Static_assert(sizeof(struct satellite)==60 && sizeof(struct catalogue)==20,"Studio format");

static const app_api_t *A;
/* Share resident soft-float operators with the 120 KiB firmware. */
float __aeabi_fmul(float a,float b) { return A->orbit_op(OP_MUL,a,b); }
float __aeabi_fadd(float a,float b) { return A->orbit_op(OP_ADD,a,b); }
float __aeabi_fsub(float a,float b) { return A->orbit_op(OP_SUB,a,b); }
float __aeabi_fdiv(float a,float b) { return A->orbit_op(OP_DIV,a,b); }

float __aeabi_i2f(int32_t i) {
    union {float f; int32_t i;} u={.i=i};
    return A->orbit_op(254,u.f,0);
}
int32_t __aeabi_f2iz(float f) {
    union {float f; int32_t i;} u={.f=A->orbit_op(255,f,0)};
    return u.i;
}
int __aeabi_fcmpeq(float a,float b) {
    union {float f; uint32_t bits;} x={.f=a}, y={.f=b};
    return x.bits==y.bits || ((x.bits|y.bits)<<1)==0;
}
uint64_t __aeabi_uidivmod(uint32_t n,uint32_t d) { return A->uidivmod(n,d); }
uint64_t __aeabi_idivmod(int32_t n,int32_t d) { return A->idivmod(n,d); }
int32_t __aeabi_idiv(int32_t n,int32_t d) { return (int32_t)A->idivmod(n,d); }

static void pixel(int x,int y,bool on)
{
    if ((unsigned)x >= 128 || (unsigned)y >= 64) return;
    uint8_t *row = y < 8 ? A->status_line : A->fb[y/8-1];
    if (on) row[x] |= 1u << (y&7);
    else row[x] &= ~(1u << (y&7));
}

static void sky(const float *v, bool visible)
{
    for (unsigned i=0;i<109;++i) {
        int x=back_point[i][0]-26, y=back_point[i][1]-26;
        pixel(40+x,32+y,true); pixel(40-x,32+y,true);
        pixel(40+x,32-y,true); pixel(40-x,32-y,true);
    }
    for (int x=1;x<=79;++x) pixel(x,32,true);
    for (int y=5;y<=59;++y) pixel(40,y,true);
    int cx=40+(int)(v[ORB_PLOT_X]*39), cy=32-(int)(v[ORB_PLOT_Y]*26);
    for (unsigned i=0;i<28;++i) pixel(cx+num_point[i][0]-5,cy+num_point[i][1]-5,true);
    for (unsigned i=0;i<39;++i) pixel(cx+fill_point[i][0]-4,cy+fill_point[i][1]-4,visible);
}

static void number(const char *label,int value,uint8_t x,uint8_t line)
{
    char b[17];
    *A->append_i32(b,value)=0;
    A->print_tiny(label,x,line*8,false,true);
    A->print_normal(b,x,0,line+1);
}

static void tune(uint32_t f)
{
    uint16_t state=A->bk_read(0x30);
    A->bk_write(0x38,(uint16_t)f); A->bk_write(0x39,(uint16_t)(f>>16));
    A->bk_write(0x30,0); A->bk_write(0x30,state);
}

static bool finite_range(float f,float lo,float hi)
{
    return A->orbit_op(OP_GE,f,lo) && A->orbit_op(OP_LE,f,hi);
}

__attribute__((section(".text.entry")))
void app_main(const app_api_t *api)
{
    A=api;
    if (api->api_size < APP_API_SIZE_OLAFI_TUNER || !A->sat_radio || !A->orbit_read || !A->orbit_op) return;
    struct catalogue cat={0};
    bool loaded=A->asset_read(0,&cat,sizeof(cat))==sizeof(cat) &&
                cat.magic==TLE_MAGIC && cat.count && cat.count<=45;
    struct satellite sat={0};
    struct radio_pair radio={0};
    float v[ORB_SLOTS]={0};
    uint8_t index=0, prev=APP_KEY_INVALID;
    uint32_t last=UINT32_MAX, tuned=0, tx_start=0, uplink=0, downlink=0;
    int elevation=0;
    bool valid=false, transmitting=false, list=false, frequencies=false, reload=true, released=false;
    const char *status="";
    app_gps_position_t gps;
    const uint32_t vfo_rx=A->rx_freq(), vfo_tx=A->tx_freq();
    A->audio_path(false);
    for (;;) {
        uint8_t key=A->get_key();
        if (key==APP_KEY_EXIT) break;
        bool draw=false;
        if (key==APP_KEY_INVALID) released=true;
        if (!transmitting && released && key!=prev && loaded) {
            if (key==APP_KEY_UP || key==APP_KEY_DOWN) {
                index=(index+cat.count+A->nav_dir(key))%cat.count;
                reload=true;
            } else if (key==APP_KEY_MENU) { list=!list; draw=true; }
            else if (key==APP_KEY_F) { frequencies=!frequencies; list=false; draw=true; }
        }
        uint32_t now=A->utc_seconds(), ms=A->ticks_ms();
        if (reload || now!=last) {
            if (loaded && reload) {
                if (A->asset_read(sizeof(cat)+index*sizeof(sat),&sat,sizeof(sat))!=sizeof(sat)) loaded=false;
                sat.name[sizeof(sat.name)-1]=0;
                unsigned pair_offset=sizeof(cat)+cat.count*sizeof(sat)+index*sizeof(radio);
                if (A->asset_read(pair_offset,&radio,sizeof(radio))!=sizeof(radio) || !radio.down)
                    radio=(struct radio_pair){vfo_rx,vfo_tx,UINT16_MAX,0};
            }
            reload=false; last=now; draw=true; valid=false;
            bool fix=A->gps_position(&gps);
            int32_t lat=fix?gps.lat_cas:cat.lat, lon=fix?gps.lon_cas:cat.lon;
            status=!loaded?"Load TLE in Studio":!now?"Set UTC":
                    lat < -32400000 || lat > 32400000 || lon < -64800000 || lon > 64800000?"Set GPS or site":"";
            if (!*status) {
                int64_t dt=(int64_t)now-sat.epoch;
                if (dt < -30*86400 || dt > 30*86400) status="Update TLE";
                else {
                    for (unsigned i=0;i<7;++i) v[i]=sat.elements[i];
                    v[ORB_MINUTES_SINCE_EPOCH]=((float)(int32_t)dt-sat.epoch_fraction)/60;
                    v[ORB_EPOCH_GMST]=sat.gmst;
                    v[ORB_LATITUDE]=(float)lat*4.84813681e-8f;
                    v[ORB_LONGITUDE]=(float)lon*4.84813681e-8f;
                    v[ORB_HEIGHT_KM]=fix?0:(float)cat.altitude/1000;
                    valid=orbit_solve(v,A->orbit_read,A->orbit_op) &&
                        finite_range(v[ORB_RATE],-12,12) && finite_range(v[ORB_RANGE],1,60000) &&
                        finite_range(v[ORB_ELEVATION],-1.571f,1.571f);
                    if (valid) {
                        elevation=(int)(v[ORB_ELEVATION]*572.9578f);
                        float ratio=v[ORB_RATE]/299792.458f;
                        downlink=radio.down-(int)(ratio*(float)(int32_t)radio.down);
                        uplink=radio.up+(int)(ratio*(float)(int32_t)radio.up);
                    } else status="Check LCD / TLE";
                }
            }
        }
        bool visible=valid && A->orbit_op(OP_GE,v[ORB_ELEVATION],0);
        bool tx_ok=visible && !list && radio.up && A->tx_frequency_allowed(uplink);
        if (transmitting && (key!=APP_KEY_PTT || !tx_ok || ms-tx_start>=30000)) {
            A->tx_end(); transmitting=false; tuned=0; draw=true;
        }
        if (released && key==APP_KEY_PTT && prev!=key && tx_ok && A->sat_radio(uplink,true,radio.tx_tone)) {
            tune(uplink); tuned=uplink; A->tx_mute(false);
            A->tx_carrier(true); transmitting=true; tx_start=ms; draw=true;
        }
        if (transmitting && tuned!=uplink) {
            A->tx_carrier(false); tune(uplink); A->tx_carrier(true); tuned=uplink;
        } else if (!transmitting) {
            uint32_t target=visible&&!list?downlink:vfo_rx;
            if (tuned!=target && A->sat_radio(target,false,0)) { tune(target); A->set_af(APP_AF_FM); tuned=target; }
            A->audio_path(tuned==target && visible && !list && (key==APP_KEY_SIDE1 || A->rssi_dbm()>-113));
        }
        if (draw) {
            A->display_clear(); A->status_clear();
            char title[12];
            for (unsigned i=0;i<11;++i) title[i]=sat.name[i];
            title[11]=0;
            A->print_tiny(loaded?title:"Sat TLE",82,1,true,true);
            if (list && loaded) {
                for (unsigned row=0;row<3 && row<cat.count;++row) {
                    unsigned slot=(index+row)%cat.count;
                    char name[20]={0};
                    A->asset_read(sizeof(cat)+slot*sizeof(sat),name,sizeof(name)-1);
                    A->print_normal(name,9,0,row*2);
                }
                A->print_tiny(">",1,2,false,true);
            } else if (valid && frequencies) {
                A->print_tiny("Downlink MHz",2,0,false,true);
                A->draw_frequency(downlink,8,1);
                A->print_tiny("Uplink MHz",2,24,false,true);
                if (radio.up) A->draw_frequency(uplink,8,4);
                else A->print_normal("RX only",8,0,4);
            } else if (valid) {
                sky(v,visible);
                number("EL deg",elevation/10,84,0);
                int az=(int)(v[ORB_AZIMUTH]*57.29578f);
                number("AZ deg",(az+360)%360,84,2);
                number(transmitting?"TX / km":"km",(int)v[ORB_RANGE],84,4);
            } else A->print_normal(status,1,0,2);
            A->blit_status(); A->blit_full();
        }
        prev=key; A->backlight_update(); A->delay_ms(10);
    }
    A->audio_path(false); A->tx_end();
}

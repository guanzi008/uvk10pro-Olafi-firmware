/* Read-only K10 layout viewer. MENU inspects the first bytes of a NOR region. */
#include "../app_api.h"

typedef struct { const char *title, *range; uint32_t base; } region_t;
static const region_t regions[] = {
    {"MCU bootloader", "08000000..08001FFF", UINT32_MAX},
    {"MCU firmware",   "08002000..0801FFFF", UINT32_MAX},
    {"Stock channels", "000000..00FFFF", UINT32_MAX},
    {"Calibration",    "020000..020FFF", 0x20000},
    {"Stock SSB patch","0A0000..0A3DD7", 0xA0000},
    {"Olafi bank 0",   "0C0000..0CFFFF", 0xC0000},
    {"App slots 0-44", "1A2000..1FBFFF", 0x1A2000},
    {"Font slot 45",   "1FC000..1FDFFF", 0x1FC000},
    {"Reserved",       "1FE000..1FEFFF", 0x1FE000},
};
__attribute__((section(".text.entry"),used))
void app_main(const app_api_t *a){
    unsigned index=0;
    uint8_t last=APP_KEY_INVALID;
    bool show=false, redraw=true;
    for (;;) {
        const region_t *r=&regions[index];
        if (redraw) {
            a->display_clear();
            a->print_bold("K10 Flash Map",0,127,0);
            a->print_normal(r->title,0,127,2);
            a->print_normal(r->range,0,127,3);
            if(show && r->base!=UINT32_MAX){
                uint8_t data[6]; char hex[18];
                static const char digits[]="0123456789ABCDEF";
                a->sys_storage_read(r->base,data,sizeof data);
                for(unsigned i=0;i<sizeof data;i++){
                    hex[3*i]=digits[data[i]>>4]; hex[3*i+1]=digits[data[i]&15];
                    hex[3*i+2]=i+1==sizeof data?'\0':' ';
                }
                a->print_normal(hex,0,127,5);
            }
            a->blit_full(); redraw=false;
        }
        uint8_t key=a->get_key();
        if(key!=last && key!=APP_KEY_INVALID){
            if(key==APP_KEY_EXIT) return;
            int dir=a->nav_dir(key);
            unsigned count=sizeof regions/sizeof regions[0];
            if(dir){index=(index+count+(dir>0?1:-1))%count;show=false;}
            if(key==APP_KEY_MENU) show=!show;
            redraw=true;
        }
        last=key; a->delay_ms(20);
    }
}

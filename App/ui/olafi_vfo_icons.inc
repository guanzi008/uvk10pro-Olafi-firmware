/* losehu bitmaps.c, Apache-2.0 */
static const uint8_t olafi_VFO_Default[7] = {
//                0b00000000,
                0b01111111,
                0b01111111,
                0b00111110,
                0b00111110,
                0b00011100,
                0b00011100,
                0b00001000
        };
static const uint8_t olafi_VFO_NotDefault[7] = {
//                0b00000000,
                0b01000001,
                0b01000001,
                0b00100010,
                0b00100010,
                0b00010100,
                0b00010100,
                0b00001000
        };
static const uint8_t olafi_SEND[13] = {
                0x03, 0x03, 0x7F, 0x7F, 0x03, 0x03,0X00, 0x63, 0x77, 0x1C, 0x1C, 0x77, 0x63
        };
static const uint8_t olafi_RECV[13] = {


                0x7F, 0x7F, 0x1B, 0x3B, 0x7F, 0x66,0X00,0x63, 0x77, 0x1C, 0x1C, 0x77, 0x63
        };

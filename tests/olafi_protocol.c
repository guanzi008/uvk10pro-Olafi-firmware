#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../App/apps/olafi_mdc/mdc_codec.h"
#include "../App/apps/olafi_sms/sms_frame.h"

int main(void)
{
    /* From the reference MDC1200 encoder comments in losehu app/mdc1200.c. */
    const uint8_t ptt_word[] = {1, 0x80, 0x12, 0x34};
    assert(mdc_crc(ptt_word) == 0x3e2e);
    uint8_t frame[MDC_FRAME], op, arg;
    uint16_t id;
    mdc_encode(frame, 1, 0x80, 0x1234);
    const uint8_t sync[] = {0xfb, 0x72, 0x40, 0x99, 0xa7};
    assert(memcmp(frame + 3, sync, sizeof(sync)) == 0);
    assert(mdc_decode(frame + 7, &op, &arg, &id));
    assert(op == 1 && arg == 0x80 && id == 0x1234);
    for (unsigned i = 7; i < sizeof(frame); ++i) frame[i] ^= 255;
    assert(mdc_decode(frame + 7, &op, &arg, &id) && id == 0x1234);
    frame[7] = 0;
    assert(!mdc_decode(frame + 7, &op, &arg, &id));

    char text[SMS_TEXT + 1];
    uint8_t sms[SMS_PACKET];
    sms_encode(sms, "012345678901234567890123456789 extra");
    assert(sms[0] == 'M' && sms[1] == 'S');
    assert(memcmp(sms + 32, "ID0", 3) == 0 && sms[51] == '#');
    assert(sms_decode(sms, sizeof(sms), text));
    assert(strcmp(text, "012345678901234567890123456789") == 0);
    assert(!sms_decode(sms, sizeof(sms) - 1, text));
    sms_encode(sms, sms_ack);
    assert(sms_decode(sms, sizeof(sms), text) && sms_is_ack(text));
    puts("losehu FFSK SMS frame and MDC1200 CRC/FEC vectors passed");
}

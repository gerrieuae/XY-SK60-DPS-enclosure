/**
 * @file gprintf.cpp
 * @brief Implementation of the gprintf logging channels (see gprintf.h).
 */
#include "gprintf.h"

#include <Arduino.h>
#include <stdarg.h>
#include <stdio.h>

/** @brief Longest formatted message gprintf() will build before truncating. */
#define GPRINTF_MESSAGE_BUFFER_SIZE (192U)

static bool gChannelEnabled[GPRINTF_CHANNEL_COUNT] = { true, true };
static const char *const gChannelTag[GPRINTF_CHANNEL_COUNT] = { "DBG", "PSU" };

void gprintfInit(void)
{
    Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
    /* Serial is the C3's native USB: drop output rather than stall loop() when no PC reads it. */
    Serial.setTxTimeoutMs(0);
#endif
}

void gprintfSetChannelEnabled(gprintf_channel_t channel, bool enabled)
{
    if (channel < GPRINTF_CHANNEL_COUNT)
    {
        gChannelEnabled[channel] = enabled;
    }
}

void gprintf(gprintf_channel_t channel, const char *format, ...)
{
    char messageBuffer[GPRINTF_MESSAGE_BUFFER_SIZE];
    va_list args;

    if ((channel >= GPRINTF_CHANNEL_COUNT) || !gChannelEnabled[channel])
    {
        return;
    }

    va_start(args, format);
    (void)vsnprintf(messageBuffer, sizeof(messageBuffer), format, args);
    va_end(args);

    /* Print the already-formatted text verbatim: never pass caller-controlled text back into
     * a *printf() format-string argument. */
    Serial.print('[');
    Serial.print(gChannelTag[channel]);
    Serial.print("] ");
    Serial.print(messageBuffer);
}

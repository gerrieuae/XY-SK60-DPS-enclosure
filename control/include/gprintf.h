/**
 * @file gprintf.h
 * @brief printf-style logging over named channels, per control/CLAUDE.md §8.
 *
 * Both channels print to the native USB serial port (Serial). UART1 (Serial1) is reserved
 * exclusively for binary Modbus traffic to the XY-SK60 and must never receive text from here.
 */
#ifndef GPRINTF_H
#define GPRINTF_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Logging channel identifiers.
 */
typedef enum
{
    GPRINTF_CHANNEL_DBG,   /**< General debug/status logging. */
    GPRINTF_CHANNEL_PSU,   /**< Human-readable Modbus transaction logging. */
    GPRINTF_CHANNEL_COUNT  /**< Number of channels; not a valid channel itself. */
} gprintf_channel_t;

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Starts the underlying debug port. Call once from setup() before any gprintf() call.
 */
void gprintfInit(void);

/**
 * @brief Enables or disables all output on one channel, independent of the other channel.
 *
 * @param[in] channel The channel to change.
 * @param[in] enabled true to print on this channel, false to silence it.
 */
void gprintfSetChannelEnabled(gprintf_channel_t channel, bool enabled);

/**
 * @brief Formats and prints one line on the given channel, tagged with its name.
 *
 * Silently does nothing if the channel is disabled or invalid. The caller supplies any
 * terminating newline; this function does not add one.
 *
 * @param[in] channel The channel to print on.
 * @param[in] format  printf-style format string.
 * @param[in] ...     Arguments for format.
 */
void gprintf(gprintf_channel_t channel, const char *format, ...);

#ifdef __cplusplus
}
#endif

/** @brief Shorthand for gprintf() on the general debug channel. */
#define gDBG(...) gprintf(GPRINTF_CHANNEL_DBG, __VA_ARGS__)

/** @brief Shorthand for gprintf() on the PSU/Modbus transaction channel. */
#define gPSU(...) gprintf(GPRINTF_CHANNEL_PSU, __VA_ARGS__)

#endif /* GPRINTF_H */

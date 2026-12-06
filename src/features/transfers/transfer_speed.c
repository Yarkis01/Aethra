#include "features/transfers/transfer_speed.h"

#include <stdio.h>

#include "shared/format.h"
#include "shared/i18n/i18n.h"

/** Weight of the newest reading in the speed shown, which smooths the jumps between two readings. */
#define SPEED_SMOOTHING 0.4
/** Speed under which a transfer that stops moving shows no speed at once, instead of slowly falling. */
#define STOPPED_SPEED (TRANSFER_SPEED_FLOOR * 64.0)

void transfer_speed_update(double *speed, uint64_t previous, uint64_t current, double seconds) {
    double instant = current > previous && seconds > 0.0 ? (double)(current - previous) / seconds : 0.0;
    *speed = *speed < TRANSFER_SPEED_FLOOR ? instant : *speed * (1.0 - SPEED_SMOOTHING) + instant * SPEED_SMOOTHING;
    if (instant == 0.0 && *speed < STOPPED_SPEED) *speed = 0.0;
}

void transfer_speed_format(const char *amount, double speed, char *out, size_t length) {
    if (speed < TRANSFER_SPEED_FLOOR) {
        snprintf(out, length, "%s", amount);
        return;
    }

    char rate[32];
    format_size(rate, sizeof(rate), (uint64_t)speed);
    snprintf(out, length, i18n_get(STR_MTP_AMOUNT_SPEED_FORMAT), amount, rate);
}

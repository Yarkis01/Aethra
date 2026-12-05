#ifndef AETHRA_SHARED_MATH_UTILS_H
#define AETHRA_SHARED_MATH_UTILS_H

#include <math.h>

/**
 * @brief Clamps a value between two bounds.
 * @param value Value to clamp.
 * @param min Lower bound.
 * @param max Upper bound.
 * @return The clamped value.
 */
static inline float math_clamp(float value, float min, float max) {
    if (value < min) return min;
    if (value > max) return max;
    return value;
}

/**
 * @brief Linearly interpolates between two values.
 * @param from Value when t is 0.
 * @param to Value when t is 1.
 * @param t Interpolation factor.
 * @return The interpolated value.
 */
static inline float math_lerp(float from, float to, float t) {
    return from + (to - from) * t;
}

/**
 * @brief Computes the factor of an exponential smoothing step, independent of the frame rate.
 * @param speed Smoothing speed, higher values converge faster.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 * @return The factor to pass to math_lerp().
 */
static inline float math_smooth_factor(float speed, float delta_time) {
    return 1.0f - expf(-speed * delta_time);
}

#endif

#include "tuner.h"

#include <math.h>
#include <stdint.h>

static const float s_freqs[] = {
    82.41f, 110.00f, 146.83f, 196.00f, 246.94f, 329.63f
};

static const char *s_names[] = {
    "E2", "A2", "D3", "G3", "B3", "E4"
};

void tuner_init(void) {}

void tuner_process(float measured, tuner_result_t *out)//遍历6根弦，找频率最接近的
{
    int best = 0;
    float best_dist = fabsf(measured - s_freqs[0]);

    for (int i = 1; i < 6; i++) {
        float d = fabsf(measured - s_freqs[i]);
        if (d < best_dist) {
            best_dist = d;
            best = i;
        }
    }

    out->active      = true;
    out->measured_hz  = measured;
    out->target_hz    = s_freqs[best];
    out->string_name  = s_names[best];
    out->string_index = best;

    float ratio = measured / s_freqs[best];
    out->cents = 1200.0f * log2f(ratio);
}

float tuner_get_target_hz(int idx)
{
    if (idx < 0 || idx >= 6) return 0.0f;
    return s_freqs[idx];
}

const char *tuner_get_name(int idx)
{
    if (idx < 0 || idx >= 6) return "??";
    return s_names[idx];
}

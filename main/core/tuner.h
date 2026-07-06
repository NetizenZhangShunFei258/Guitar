#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool active;
    float measured_hz;
    float target_hz;
    const char *string_name;
    int string_index;
    float cents;
} tuner_result_t;

void tuner_init(void);
void tuner_process(float measured_hz, tuner_result_t *out);
float tuner_get_target_hz(int idx);
const char *tuner_get_name(int idx);

#ifdef __cplusplus
}
#endif

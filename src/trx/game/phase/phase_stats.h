#pragma once

#include <trx/game/phase/types.h>

typedef struct {
    const char *background_path;
    bool show_final_stats;
    bool use_bare_style;
    bool offers_save;
    bool resets_hub;
    int32_t level_num;
} PHASE_STATS_ARGS;

PHASE *Phase_Stats_Create(PHASE_STATS_ARGS args);
void Phase_Stats_Destroy(PHASE *phase);

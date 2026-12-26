#pragma once

#include <trx/game/items.h>
#include <trx/game/objects/types.h>

typedef struct {
    int32_t damage;
    int32_t applied_damage;
} BOX_BLADE_PRIV;

void BoxBlade_Setup(OBJECT *obj, void (*control_func)(int16_t item_num));
void BoxBlade_Control(ITEM *item, bool is_damaging);

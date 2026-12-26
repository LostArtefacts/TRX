#include <trx/game/creature.h>
#include <trx/game/items.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/sound.h>

// clang-format off
#define M_HIT_POINTS  1000
#define M_RADIUS      128
#define M_PIVOT       50
// clang-format on

static ITEM_HIT_EFFECT M_GetHitEffect(const ITEM *const item)
{
    return ITEM_HIT_RICOCHET;
}

static bool M_CanTakeDamage(const ITEM *const item)
{
    return false;
}

static bool M_HandleGunHit(
    ITEM *const item, const GAME_VECTOR *const start,
    const GAME_VECTOR *const hit_pos, int32_t *const damage)
{
    Lara_TakeDamage(*damage, true);
    *damage = 0;
    return true;
}

static void M_Control(const int16_t item_num)
{
    ITEM *const item = Item_Get(item_num);
    Sound_Effect(SFX_METAL_SCRAPE_LOOP_1, &item->pos, SPM_NORMAL);
    if (!Creature_Activate(item_num)) {
        return;
    }

    Item_Animate(item);
}

static void M_Setup(OBJECT *const obj)
{
    if (!obj->loaded) {
        return;
    }

    obj->initialise_func = Creature_Initialise;
    obj->collision_func = Creature_Collision;
    obj->control_func = M_Control;
    obj->get_hit_effect_func = M_GetHitEffect;
    obj->can_take_damage_func = M_CanTakeDamage;
    obj->gun_hit_func = M_HandleGunHit;

    obj->shadow_size = UNIT_SHADOW / 2;
    obj->radius = M_RADIUS;
    obj->pivot_length = M_PIVOT;

    obj->intelligent = true;
    obj->save_anim = true;
    obj->save_hitpoints = true;
    obj->save_position = true;

    OBJECT_PROPERTIES(obj, ITEM_PROPERTY_MAX_HIT_POINTS(M_HIT_POINTS));
}

REGISTER_OBJECT(O_LARA_DOUBLE, M_Setup)

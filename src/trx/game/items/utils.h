#pragma once

#include <trx/game/items/enum.h>
#include <trx/game/items/types.h>

#define ITEM_ADJUST_ROT(source, target, rot)                                   \
    do {                                                                       \
        if ((int16_t)(target - source) > rot) {                                \
            source += rot;                                                     \
        } else if ((int16_t)(target - source) < -rot) {                        \
            source -= rot;                                                     \
        } else {                                                               \
            source = target;                                                   \
        }                                                                      \
    } while (0)

bool Item_IsTriggerActiveRO(const ITEM *item);
bool Item_IsTriggerActive(ITEM *item);

// The item's code bits, counted the way a level editor counts them: five bits,
// 1 to 31. An item runs its trigger only once every bit is set, so several
// triggers can be made to agree before anything happens.
int32_t Item_GetTriggerMask(const ITEM *item);
void Item_SetTriggerMask(ITEM *item, int32_t mask);

// Returns the item's "ocb" property, or 0 if it has none or it is not an
// integer.
int32_t Item_GetOCB(const ITEM *item);

// Fire a trigger at the item, exactly as a floordata trigger does. The kind
// selects the flag operation: a forward trigger ORs in the mask and, once every
// code bit is set, starts the item running; a switch XORs it; an antitrigger
// (ITEM_TRIGGER_ANTI) clears the code bits and leaves the item on the active
// list to stand itself down, which is how a door animates shut rather than
// freezing half open. Room_Handle builds one of these from a floordata trigger;
// the console and scripts build them directly. Use Item_Deactivate to stop an
// item outright.
void Item_Trigger(int16_t item_num, const ITEM_TRIGGER *trigger);

bool Item_IsInPlay(const ITEM *item);
bool Item_IsInactive(const ITEM *item);
bool Item_IsAlive(const ITEM *item);
bool Item_IsTargetable(const ITEM *item);
bool Item_CanTakeDamage(const ITEM *item);
bool Item_CanBeProjectileTarget(const ITEM *item);

void Item_TakeDamage(
    ITEM *item, int16_t damage, ITEM_DAMAGE_FLAGS flags, const ITEM *sender);

// Deal an item everything it has left, for the deaths that a script or a touch
// decides rather than a weapon. Does nothing to an item already at zero.
void Item_TakeFatalDamage(ITEM *item, const ITEM *sender);

// One bit per mesh index, for an ITEM mesh_bits mask.
#define ITEM_MESH(idx_) ((int32_t)(1u << (idx_)))

// Every mesh from lo_ to hi_, both included.
#define ITEM_MESH_RANGE(lo_, hi_)                                              \
    ((int32_t)((~0u >> (31 - ((hi_) - (lo_)))) << (lo_)))

bool Item_IsMeshVisible(const ITEM *item, int32_t mesh_num);
void Item_SetMeshVisible(ITEM *item, int32_t mesh_num, bool visible);
void Item_SetMeshVisibleMask(ITEM *item, uint32_t mesh_mask, bool visible);
void Item_ResetMeshBits(ITEM *item);

typedef struct {
    // Set the meshes to burst. -1 bursts every mesh. Use the complement of
    // the meshes to spare for a narrower set.
    int32_t mesh_bits;

    // Set what the flying body parts draw and what they leave where they
    // land.
    GIB_FLAGS gib_flags;

    // Set the fastest the body parts are thrown out, and the fastest they
    // drop. Zero takes the usual speed.
    int16_t speed;
    int16_t fall_speed;

    // Damage a flying body part deals to Lara. TR4 body parts deal none.
    int16_t damage;

    // Set the flame variant for flying body parts. Zero is ordinary fire.
    int16_t flame_variant;
} ITEM_SHATTER_ARGS;

int32_t Item_Shatter(int16_t item_num, ITEM_SHATTER_ARGS args);

ITEM_HIT_EFFECT Item_GetHitEffect(const ITEM *item);
bool Item_ShouldSpawnBlood(const ITEM *item);

// The first item of the given object type, or nullptr. Item_FindTypeInRoom
// narrows the search to a single room.
ITEM *Item_Find(OBJECT_ID obj_id);

int16_t Item_FindTypeInRoom(int16_t room_num, OBJECT_ID obj_id);
int16_t Item_FindTypeAtPos(int16_t room_num, XYZ_32 pos, OBJECT_ID obj_id);

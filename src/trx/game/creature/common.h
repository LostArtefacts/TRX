#pragma once

#include <trx/game/collision.h>
#include <trx/game/creature/types.h>
#include <trx/game/items/enum.h>
#include <trx/game/lara/enum.h>
#include <trx/game/sound/ids.h>

#define AI_OBJECT_FLAGS_SPENT 255

void Creature_Initialise(int16_t item_num);
bool Creature_Activate(int16_t item_num);
void Creature_AIInfo(ITEM *item, AI_INFO *info);
bool Creature_EnsureHabitat(
    int16_t item_num, int32_t *wh, const HYBRID_INFO *info);
void Creature_Mood(const ITEM *item, const AI_INFO *info, bool violent);
void Creature_UpdateMood(const ITEM *item, const AI_INFO *info, bool violent);
void Creature_ApplyMood(const ITEM *item, const AI_INFO *info, bool violent);

int16_t Creature_Turn(ITEM *item, int16_t max_turn);

// Turns the item's own facing towards an angle, by no more than max_turn.
// Creature_Turn steers a creature that is walking somewhere; this one turns
// on the spot.
void Creature_TurnTo(ITEM *item, int16_t angle, int16_t max_turn);

// Eases the item towards another's position and facing, by velocity and by no
// more than max_turn. True once it has arrived.
bool Creature_MoveTo(
    ITEM *item, const ITEM *target, int32_t velocity, int16_t angle,
    int16_t max_turn);
void Creature_Tilt(ITEM *item, int16_t angle);
void Creature_Head(ITEM *item, int16_t required);
void Creature_Neck(ITEM *item, int16_t required);
void Creature_Joint(ITEM *item, int16_t joint, int16_t required);

void Creature_Float(int16_t item_num);
void Creature_Underwater(ITEM *item, int32_t depth);

// Reports whether a candidate is worth attacking. Returning false passes over
// it, so that a turret can skip an enemy it has no shot at.
typedef bool (*CREATURE_TARGET_FILTER)(const ITEM *item, const ITEM *target);

// Points the creature's enemy at the nearest item it is willing to attack.
// An ally looks for the objects marked as ally targets, an ally target looks
// for the allies, and everything else takes Lara. An ally that finds nothing
// and holds no grudge against Lara gets no enemy at all. A null filter takes
// every candidate. TR1 and TR2 call this from Creature_AIInfo; later versions
// leave the choice to the object.
void Creature_ChooseEnemy(const ITEM *item, CREATURE_TARGET_FILTER filter);

// Reports whether a shot from the item reaches the target without hitting the
// geometry. Range and facing are not tested.
bool Creature_HasLineOfFire(const ITEM *item, const ITEM *target);

bool Creature_CanSeeEnemy(const ITEM *item, const AI_INFO *info);
bool Creature_CanTargetEnemy(const ITEM *item, const AI_INFO *info);
// Whether a step ahead of the creature, towards the angle in the AI info,
// is high enough to duck behind, and the enemy is far enough away.
bool Creature_IsNearCover(const ITEM *item, const AI_INFO *info);
// Whether a creature that was just hit near cover ducks behind it.
bool Creature_ShouldDuck(const ITEM *item, bool near_cover);
void Creature_Collision(int16_t item_num, ITEM *lara_item, COLL_INFO *coll);
bool Creature_Animate(int16_t item_num, int16_t angle, int16_t tilt);

void Creature_SpecialKill(
    ITEM *item, int32_t kill_anim, int32_t kill_state, int32_t lara_kill_state);

// Kills Lara in the creature's grip, as TR4 does. The creature plays its kill
// animation, and Lara plays hers from the creature's position and facing.
void Creature_KillLara(
    ITEM *item, int32_t kill_anim, int32_t kill_state,
    LARA_ANIMATION_ID lara_anim);

// Watches the creature from a fixed camera two sectors in front of it and one
// sector above it, as TR4 does while a creature kills Lara. The camera holds
// for one frame.
void Creature_WatchKill(const ITEM *item);
void Creature_TestBoxDamage(int16_t item_num);

typedef struct {
    // Burst the creature's meshes into flying body parts. Without this, the
    // corpse stays.
    bool explode;

    // Set what the flying body parts draw and what they leave where they
    // land.
    GIB_FLAGS gib_flags;

    // Set the flame variant for flying body parts. Zero is ordinary fire.
    int16_t flame_variant;

    // Credits the death to an item for the kill statistics.
    const ITEM *sender;
} CREATURE_DIE_ARGS;

// Kills the creature and removes it from play.
void Creature_Die(int16_t item_num, CREATURE_DIE_ARGS args);

int32_t Creature_Vault(
    int16_t item_num, int16_t angle, int32_t vault, int32_t shift);

void Creature_Reset(void);
bool Creature_AreAlliesHostile(void);
void Creature_SetAlliesHostile(bool enable);
void Creature_Hurt(ITEM *item, int32_t damage);
bool Creature_IsHostile(const ITEM *item);
bool Creature_IsAlly(const ITEM *item);
bool Creature_IsAllyTargetingEnemy(const ITEM *item);
void Creature_AddAlly(OBJECT_ID obj_id);
void Creature_AddAllyTargetingEnemy(OBJECT_ID obj_id);

int16_t Creature_Effect(
    const ITEM *item, const BITE *bite,
    int16_t (*spawn)(
        int32_t x, int32_t y, int32_t z, int16_t speed, int16_t y_rot,
        int16_t room_num));
int16_t Creature_EffectEx(
    const ITEM *item, const BITE *bite, int16_t speed, int16_t angle,
    int16_t (*spawn)(
        int32_t x, int32_t y, int32_t z, int16_t speed, int16_t y_rot,
        int16_t room_num));

bool Creature_Shoot(
    ITEM *item, const AI_INFO *info, const CREATURE_GUN *gun,
    int16_t extra_rotation, int32_t damage);
// Fires a dying creature's last shot at an enemy within 45 degrees ahead, and
// turns its head and torso to it. The caller picks the frames it fires on.
void Creature_FireFinalShot(
    ITEM *item, const CREATURE_GUN *gun, int32_t damage, SAMPLE_ID sfx,
    int16_t *head, int16_t *torso_y);

// Shatters the statics that stand in the sector at the position and shatter on
// impact, if a stopper blocks that sector.
void Creature_ShatterStatics(const ITEM *item, XYZ_32 pos);

int16_t Creature_AIGuard(CREATURE *creature);
void Creature_GetAITarget(CREATURE *creature);

// The AI object a TR4 level marks with this OCB, or nullptr where it places
// none. Where a level places several with the same OCB, the last one answers.
ITEM *Creature_FindAIObjectByOCB(int32_t ocb);

// The AI object a creature walks to: one of the given object, carrying the
// given OCB, still placed, and in a ground zone the creature can reach. Points
// the creature's enemy at it and hands it back, or leaves the enemy alone and
// answers nullptr where the level places none.
//
// TR1-3 match an AI object by the tag in its rotation; TR4 matches by the OCB.
ITEM *Creature_FindAITargetObject(
    CREATURE *creature, OBJECT_ID object_id, int32_t ocb);

bool Creature_IsAIObject(OBJECT_ID object_id);

// The flags word the level gave an AI object, which TR4 uses as a mode rather
// than as the bitfield an item's own flags are. Anything that is not an AI
// object answers 0, because a creature's enemy is as often Lara or a live
// item, and their flags mean something else entirely. A spent one answers 255,
// the value the original writes over its flags with.
int32_t Creature_GetAIObjectFlags(const ITEM *item);

// Whether an AI object has been used up, so the search passes over it. The
// original says so by writing over the object's own flags word, which is level
// data rather than somewhere to keep a latch.
bool Creature_IsAIObjectSpent(const ITEM *item);
void Creature_SetAIObjectSpent(const ITEM *item);
void Creature_ResetAIObjectsSpent(void);

// Samples the path ahead three times, moving the provided distance each time,
// based on the item's yaw. The provided CREATURE_PROBE has its jump values and
// encountered heights on each pass determined.
void Creature_ProbeAhead(
    const ITEM *item, int32_t distance, CREATURE_PROBE *probe);

bool Creature_SameZone(const CREATURE *creature, ITEM *target_item);

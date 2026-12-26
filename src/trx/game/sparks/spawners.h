#pragma once

#include <trx/game/items/types.h>
#include <trx/game/lara/enum.h>
#include <trx/game/types.h>

void Sparks_TriggerBubble(
    int32_t x, int32_t y, int32_t z, int32_t size, int32_t size_range,
    int16_t effect_num);

void Sparks_TriggerWaterfallMist(int32_t x, int32_t y, int32_t z, int32_t ang);

void Sparks_TriggerSmallSplash(XYZ_32 pos, int32_t count);
// Throws up a few tiny drops where rain hits the ground or the water.
void Sparks_TriggerRainSplash(XYZ_32 pos);

void Sparks_TriggerBreath(XYZ_32 pos, XYZ_32 vel, int16_t room_num);

void Sparks_TriggerUnderwaterExplosion(const ITEM *item);
void Sparks_TriggerUnderwaterExplosionAt(XYZ_32 pos, int16_t room_num);
void Sparks_TriggerExplosionBubble(XYZ_32 pos, int16_t room_num);
void Sparks_TriggerExplosionSparks(
    XYZ_32 pos, int32_t extras, int32_t dynamic, int32_t uw, int16_t room_num);
// Starts one of the smaller explosions that an explosion spark releases as it
// burns. Unlike Sparks_TriggerExplosionSparks, it is never reflected in a
// mirror, because the reflected spark releases its own.
void Sparks_TriggerChildExplosion(
    XYZ_32 pos, int32_t extras, int32_t dynamic, int32_t uw, int16_t room_num);
void Sparks_TriggerExplosionSmoke(XYZ_32 pos, bool uw, int16_t room_num);
// Releases a puff of the bright smoke that a TR4 flash grenade gives off, or
// a burst of bubbles under water.
void Sparks_TriggerFlashSmoke(XYZ_32 pos, int16_t room_num);
// Releases a ring of smoke puffs that spread out from a point, as a TR4 demigod
// does when its hammer hits the floor.
void Sparks_TriggerHammerSmoke(XYZ_32 pos, int32_t count, int16_t room_num);
void Sparks_TriggerExplosionSmokeEnd(XYZ_32 pos, bool uw, int16_t room_num);

void Sparks_TriggerFireFlame(XYZ_32 pos, int32_t body_part, int32_t type);
void Sparks_TriggerStaticFlame(XYZ_32 pos, int32_t size);
void Sparks_TriggerFireSmoke(XYZ_32 pos, int32_t body_part, int32_t type);
// Spawns one particle of a super-jet flame. A deadly particle sets Lara on fire
// when it touches her.
void Sparks_TriggerSuperJetFlame(
    XYZ_32 pos, int16_t rot_y, int32_t y_vel, bool is_upright, bool is_deadly);
void Sparks_TriggerSideFlame(
    XYZ_32 pos, int32_t angle, int32_t speed, bool pilot);

void Sparks_TriggerDartSmoke(XYZ_32 pos, XZ_32 vel, bool hit);

void Sparks_TriggerPickupAid(XYZ_32 pos, XZ_32 vel);

void Sparks_TriggerFlareSparks(XYZ_32 pos, XYZ_32 vel, bool smoke);
// Lets off a flame from a burning TR4 torch that follows the node of the item.
void Sparks_TriggerTorchFlame(int16_t item_num, int32_t node);

void Sparks_TriggerRicochetTR3(GAME_VECTOR pos, int32_t angle, int32_t size);
void Sparks_TriggerRicochetTR4(
    GAME_VECTOR pos, int32_t angle, int32_t count, bool smoke_only);

void Sparks_TriggerGunSmoke(
    GAME_VECTOR pos, bool initial, LARA_GUN_TYPE weapon, int32_t shade);
void Sparks_TriggerGunSmokeDirected(
    GAME_VECTOR pos, XYZ_32 vel, bool initial, LARA_GUN_TYPE weapon,
    int32_t shade);

void Sparks_TriggerShotgunSparks(XYZ_32 pos, XYZ_32 vel);

void Sparks_TriggerRocketSmoke(XYZ_32 pos, int32_t c, int16_t room_num);
void Sparks_TriggerRocketFlame(
    XYZ_32 pos, XYZ_32 vel, int16_t item_num, int16_t room_num);

void Sparks_TriggerBloodTR3(XYZ_32 pos, int32_t angle_12, int32_t count);
void Sparks_TriggerBloodTR3D(XYZ_32 pos, int32_t angle_12, int32_t count);
void Sparks_TriggerBloodTR4(XYZ_32 pos, int32_t angle_12, int32_t count);

void Sparks_TriggerFlamethrowerHitFlame(XYZ_32 pos);
void Sparks_TriggerFlamethrowerSmoke(XYZ_32 pos, bool uw);

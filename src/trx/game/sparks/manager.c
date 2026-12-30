#include <trx/game/sparks/manager.h>

#include <trx/config.h>
#include <trx/core/handle.h>
#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/core/utils.h>
#include <trx/debug.h>
#include <trx/game/camera.h>
#include <trx/game/camera/binoculars.h>
#include <trx/game/effects.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/output/lights.h>
#include <trx/game/output/sources/poly_fx.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/version.h>

#define M_MAX_SPARKS 400
#define M_MAX_SPARK_DYNAMICS 32
#define M_NO_SLOT (-1)

// Half a turn in the 4096-unit angle space of the TR3 wind.
#define M_TR3_WIND_START_ANGLE 2048

typedef struct {
    bool on;
    uint8_t falloff;
    RGB_888 color;
    uint8_t flags;
} M_SPARK_DYNAMIC;

// Ranks the sparks for their slots when the pool is full. Each level below
// M_PRIORITY_NORMAL keeps a queue of its sparks, oldest first.
typedef enum {
    M_PRIORITY_LOW,
    M_PRIORITY_NORMAL,
} M_PRIORITY;

static SPARK m_Sparks[M_MAX_SPARKS];
static uint32_t m_SparkGens[M_MAX_SPARKS];
static HANDLE_REGISTRY m_SparkHandles = {
    .gens = m_SparkGens,
    .capacity = M_MAX_SPARKS,
};
static M_SPARK_DYNAMIC m_Dynamics[M_MAX_SPARK_DYNAMICS];
// The slots from m_FreshSlot up have never held a spark, so the pool works
// before its first reset.
static int32_t m_FreshSlot = 0;
static int16_t m_FreeSlots[M_MAX_SPARKS];
static int32_t m_FreeCount = 0;
static bool m_IsQueued[M_MAX_SPARKS];
static M_PRIORITY m_SlotPriority[M_MAX_SPARKS];
static int16_t m_QueuePrev[M_MAX_SPARKS];
static int16_t m_QueueNext[M_MAX_SPARKS];
static int32_t m_QueueCount[M_PRIORITY_NORMAL];
static int16_t m_QueueHead[M_PRIORITY_NORMAL];
static int16_t m_QueueTail[M_PRIORITY_NORMAL];
static XZ_32 m_SmokeWind = {};
static int32_t m_HairWindZ = 0;
static int32_t m_TR3Wind = 0;
static int32_t m_TR3WindAngle = M_TR3_WIND_START_ANGLE;
static int32_t m_TR3DWindAngle = M_TR3_WIND_START_ANGLE;
static bool m_TR3WindHeld = false;

static const BITE m_NodeOffsets[16] = {
    { .pos = { 0, 340, 64 }, .mesh_num = 7 },
    { .pos = { 0, 0, -96 }, .mesh_num = 10 },
    { .pos = { 16, 48, 320 }, .mesh_num = 13 },
    { .pos = { 0, -256, 0 }, .mesh_num = 5 },
    { .pos = { 0, 64, 0 }, .mesh_num = 10 },
    { .pos = { 0, 64, 0 }, .mesh_num = 13 },
    { .pos = { -32, -16, -192 }, .mesh_num = 13 },
    { .pos = { -64, 410, 0 }, .mesh_num = 20 },
    { .pos = { 64, 410, 0 }, .mesh_num = 23 },
    { .pos = { -160, -8, 16 }, .mesh_num = 5 },
    { .pos = { -160, -8, 16 }, .mesh_num = 9 },
    { .pos = { -160, -8, 16 }, .mesh_num = 13 },
    [SPARK_NODE_LARA_TORCH] = { .pos = { -16, 40, 160 }, .mesh_num = 13 },
    [SPARK_NODE_TORCH_ITEM] = { .pos = { -16, -8, 160 }, .mesh_num = 0 },
    [SPARK_NODE_HORUS_LEFT_HAND] = { .pos = { 16, 200, 32 }, .mesh_num = 17 },
    [SPARK_NODE_HORUS_RIGHT_HAND] = { .pos = { -16, 200, 32 }, .mesh_num = 13 },
};

// Returns whether a spark that follows a node stays behind in the world, after
// a short random delay. TR4 lets every such spark go; TR3 lets go only those
// at nodes 2 and 3.
static bool M_ShouldDetachFromNode(
    const SPARK *const spark, const int32_t lived)
{
    if ((spark->flags & (SPARK_F_ITEM | SPARK_F_ATTACHED_NODE))
        != (SPARK_F_ITEM | SPARK_F_ATTACHED_NODE)) {
        return false;
    }
    if (g_TRVersion == 4) {
        return lived > (Random_GetDraw() & 3) + 8;
    }
    if (spark->node_num == 2 || spark->node_num == 3) {
        const int32_t delay = spark->node_num == 3 ? (Random_GetDraw() & 3) + 12
                                                   : (Random_GetDraw() & 3) + 8;
        return lived > delay;
    }
    return false;
}

// Stacks the free slots so that the lowest index comes off first.
static void M_RebuildFreeSlots(void)
{
    m_FreshSlot = M_MAX_SPARKS;
    m_FreeCount = 0;
    for (int32_t i = M_MAX_SPARKS - 1; i >= 0; i--) {
        if (!m_Sparks[i].on) {
            m_FreeSlots[m_FreeCount++] = (int16_t)i;
        }
    }
}

// Rain floods the pool, so a rain spark only ever takes the slot of another
// rain spark.
static M_PRIORITY M_GetPriority(const SPARK_CONTEXT context)
{
    switch (context) {
    case SPARK_CONTEXT_RAIN:
        return M_PRIORITY_LOW;
    default:
        return M_PRIORITY_NORMAL;
    }
}

static void M_Enqueue(const int32_t idx, const M_PRIORITY priority)
{
    if (priority == M_PRIORITY_NORMAL) {
        return;
    }

    m_IsQueued[idx] = true;
    m_SlotPriority[idx] = priority;
    m_QueueNext[idx] = M_NO_SLOT;
    if (m_QueueCount[priority] == 0) {
        m_QueuePrev[idx] = M_NO_SLOT;
        m_QueueHead[priority] = (int16_t)idx;
    } else {
        m_QueuePrev[idx] = m_QueueTail[priority];
        m_QueueNext[m_QueueTail[priority]] = (int16_t)idx;
    }
    m_QueueTail[priority] = (int16_t)idx;
    m_QueueCount[priority]++;
}

static void M_Dequeue(const int32_t idx)
{
    if (!m_IsQueued[idx]) {
        return;
    }
    m_IsQueued[idx] = false;

    const M_PRIORITY priority = m_SlotPriority[idx];
    const int16_t prev = m_QueuePrev[idx];
    const int16_t next = m_QueueNext[idx];
    if (prev == M_NO_SLOT) {
        m_QueueHead[priority] = next;
    } else {
        m_QueueNext[prev] = next;
    }
    if (next == M_NO_SLOT) {
        m_QueueTail[priority] = prev;
    } else {
        m_QueuePrev[next] = prev;
    }
    m_QueueCount[priority]--;
}

static void M_RebuildQueues(void)
{
    for (int32_t i = 0; i < M_PRIORITY_NORMAL; i++) {
        m_QueueCount[i] = 0;
    }
    for (int32_t i = 0; i < M_MAX_SPARKS; i++) {
        m_IsQueued[i] = false;
        if (m_Sparks[i].on) {
            M_Enqueue(i, M_GetPriority(m_Sparks[i].context));
        }
    }
}

// Returns the oldest queued spark of the given priority or lower, lowest
// priority first, or nullptr where there is none.
static SPARK *M_GetQueuedSpark(const M_PRIORITY max_priority)
{
    for (int32_t i = 0; i <= (int32_t)max_priority && i < M_PRIORITY_NORMAL;
         i++) {
        if (m_QueueCount[i] > 0) {
            return &m_Sparks[m_QueueHead[i]];
        }
    }
    return nullptr;
}

static SPARK *M_GetEvictedSpark(void)
{
    SPARK *const queued = M_GetQueuedSpark(M_PRIORITY_NORMAL);
    if (queued != nullptr) {
        return queued;
    }

    int32_t free = 0;
    int32_t min_life = INT32_MAX;
    for (int32_t i = 0; i < M_MAX_SPARKS; i++) {
        const SPARK *const spark = &m_Sparks[i];
        if ((int32_t)spark->life < min_life && spark->dynamic == -1
            && ((spark->flags & SPARK_F_BLOOD) == 0U || (i & 1) != 0)) {
            free = i;
            min_life = (int32_t)spark->life;
        }
    }
    return &m_Sparks[free];
}

static int32_t M_GetFreeSparkIndex(void)
{
    if (m_FreeCount == 0 && m_FreshSlot == M_MAX_SPARKS) {
        Sparks_Kill(M_GetEvictedSpark());
    }
    const int32_t idx =
        m_FreeCount > 0 ? m_FreeSlots[--m_FreeCount] : m_FreshSlot++;
    Handle_RegistryBump(&m_SparkHandles, idx);
    return idx;
}

static SPARK *M_GetFreeSpark(void)
{
    const int32_t idx = M_GetFreeSparkIndex();
    return &m_Sparks[idx];
}

static void M_UpdateWind(void)
{
    if (g_Config.visuals.breeze_mode == BREEZE_MODE_OFF) {
        m_SmokeWind = (XZ_32) {};
        m_HairWindZ = 0;
        return;
    }

    if (g_Config.visuals.breeze_mode == BREEZE_MODE_TR2) {
        const ITEM *const lara_item = Lara_GetItem();
        if (lara_item == nullptr) {
            m_HairWindZ = 0;
            return;
        }

        const ROOM *const room = Room_Get(lara_item->room_num);
        if (room == nullptr || !room->flags.wind) {
            m_HairWindZ = 0;
            return;
        }

        const int32_t random = Random_GetDraw() & 7;
        if (random != 0) {
            m_HairWindZ += random - 4;
            if (m_HairWindZ < 0) {
                m_HairWindZ = 0;
            } else if (m_HairWindZ >= 8) {
                m_HairWindZ--;
            }
        }
        m_SmokeWind = (XZ_32) {
            .x = 0,
            .z = m_HairWindZ << 1,
        };
        return;
    }

    if (m_TR3WindHeld) {
        m_TR3WindHeld = false;
        m_SmokeWind = (XZ_32) {};
        m_HairWindZ = 0;
        return;
    }

    // TR3 wind logic: a small random wind magnitude with a slowly-changing
    // direction, biased to the [90°, 270°] range.
    m_TR3Wind += (Random_GetControl() & 7) - 3;
    if (m_TR3Wind <= -2) {
        m_TR3Wind++;
    } else if (m_TR3Wind >= 9) {
        m_TR3Wind--;
    }

    // Original TR3 uses a 0..4095 angle space; keep the calculations faithful.
    m_TR3DWindAngle =
        (m_TR3DWindAngle + (((Random_GetControl() & 0x3F) - 32) * 2)) & 0x1FFE;

    if (m_TR3DWindAngle < 1024) { // DEG_90
        m_TR3DWindAngle += (1024 - m_TR3DWindAngle) << 1;
    } else if (m_TR3DWindAngle > 3072) { // DEG_270
        m_TR3DWindAngle -= (m_TR3DWindAngle - 3072) << 1;
    }
    m_TR3DWindAngle &= 0x1FFE;
    m_TR3WindAngle =
        (m_TR3WindAngle + ((m_TR3DWindAngle - m_TR3WindAngle) >> 3)) & 0x1FFE;

    // Promote to DEG_360 for Math_Sin/Cos just at the end.
    const XYZ_32 wind =
        XYZ_32_RotateYaw((XYZ_32) { .z = m_TR3Wind }, m_TR3WindAngle << 3);
    m_SmokeWind = (XZ_32) { .x = wind.x, .z = wind.z };

    m_HairWindZ = 0;
}

static bool M_IsDarkerThan(const SPARK *const spark, const uint8_t value)
{
    return spark->color.r < value && spark->color.g < value
        && spark->color.b < value;
}

// Picks a sparser smoke sprite as the spark grows darker. TR4 uses fewer
// steps than TR3 and changes later, so its smoke keeps the soft sprites for
// longer. In TR4, only the sparks marked as smoke change sprite; the others
// keep the first sprite, as the plain sparks of the original game do.
static void M_UpdateAltSprite(SPARK *const spark)
{
    const int32_t base = Sparks_GetSpriteIndex(SPARK_TYPE_EXPLOSION);
    if (base == NO_ITEM) {
        return;
    }

    spark->sprite_obj_id = O_SPARKS_GFX;
    if (g_TRVersion >= 4) {
        if ((spark->flags & SPARK_F_SMOKE) == 0U) {
            spark->sprite_idx = base;
        } else if (M_IsDarkerThan(spark, 24)) {
            spark->sprite_idx = base + 2;
        } else if (M_IsDarkerThan(spark, 80)) {
            spark->sprite_idx = base + 1;
        } else {
            spark->sprite_idx = base;
        }
    } else if (M_IsDarkerThan(spark, 16)) {
        spark->sprite_idx = base + 3;
    } else if (M_IsDarkerThan(spark, 64)) {
        spark->sprite_idx = base + 2;
    } else if (M_IsDarkerThan(spark, 96)) {
        spark->sprite_idx = base + 1;
    } else {
        spark->sprite_idx = base;
    }
}

// Returns a copy of the spark moved across the mirror plane. A spark attached
// to an item or an effect turns into a free spark at its current position.
static SPARK M_GetReflection(const SPARK *const spark)
{
    SPARK reflection = *spark;
    const bool is_attached = (spark->flags & (SPARK_F_ITEM | SPARK_F_FX)) != 0U;
    if (is_attached) {
        XYZ_32 world_pos;
        if (Sparks_GetDrawnNodePos(spark, &world_pos)) {
            world_pos = XYZ_32_Add(world_pos, spark->pos);
        } else {
            world_pos = Sparks_GetWorldPos(spark);
        }
        reflection.pos = Room_ReflectInMirror(world_pos);
        reflection.prev_pos = Room_ReflectInMirror(spark->prev_world_pos);
        reflection.flags &=
            ~(SPARK_F_ITEM | SPARK_F_FX | SPARK_F_ATTACHED_POS
              | SPARK_F_ATTACHED_NODE);
    } else {
        reflection.pos = Room_ReflectInMirror(spark->pos);
        reflection.prev_pos = Room_ReflectInMirror(spark->prev_pos);
    }
    reflection.prev_world_pos = Room_ReflectInMirror(spark->prev_world_pos);
    reflection.vel.z = -spark->vel.z;
    return reflection;
}

// Returns whether the spark draws a second time across the mirror wall. A
// spark that follows an item does so only while the item is in the mirror
// room.
static bool M_IsReflected(const SPARK *const spark)
{
    if ((spark->flags & SPARK_F_MIRROR) == 0U) {
        return false;
    }
    if ((spark->flags & SPARK_F_ITEM) != 0U) {
        return Room_IsMirror(Item_Get(spark->item_num)->room_num);
    }
    return true;
}

static void M_BurnLaraIfTouched(const SPARK *const spark)
{
    if (Lara_GetLaraInfo()->burn) {
        return;
    }

    const ITEM *const lara_item = Lara_GetItem();
    const BOUNDS_16 *const bounds = Item_GetBoundsAccurate(lara_item);
    const XYZ_32 pos = Sparks_GetWorldPos(spark);
    const int32_t rad = (spark->size.width << spark->scalar) >> 1;
    if (pos.x + rad > lara_item->pos.x + bounds->min.x
        && pos.x - rad < lara_item->pos.x + bounds->max.x
        && pos.y + rad > lara_item->pos.y + bounds->min.y
        && pos.y - rad < lara_item->pos.y + bounds->max.y
        && pos.z + rad > lara_item->pos.z + bounds->min.z
        && pos.z - rad < lara_item->pos.z + bounds->max.z) {
        Lara_CatchFire();
    }
}

void Sparks_SaveSpark(JSON_WRITE_IO *const io, const SPARK *const spark)
{
    JSONW_WRITE(io, "s_life", spark->s_life);
    JSONW_WRITE(io, "life", spark->life);
    JSONW_WRITE(io, "pos", spark->pos);
    JSONW_WRITE(io, "vel", spark->vel);
    JSONW_WRITE(io, "src_width", spark->src_size.width);
    JSONW_WRITE(io, "src_height", spark->src_size.height);
    JSONW_WRITE(io, "dst_width", spark->dst_size.width);
    JSONW_WRITE(io, "dst_height", spark->dst_size.height);
    JSONW_WRITE(io, "width", spark->size.width);
    JSONW_WRITE(io, "height", spark->size.height);
    JSONW_WRITE(io, "src_color", spark->src_color);
    JSONW_WRITE(io, "dst_color", spark->dst_color);
    JSONW_WRITE(io, "color", spark->color);
    JSONW_WRITE(io, "scalar", spark->scalar);
    JSONW_WRITE(io, "col_fade_speed", spark->col_fade_speed);
    JSONW_WRITE(io, "fade_to_black", spark->fade_to_black);
    JSONW_WRITE(io, "gravity", spark->gravity);
    JSONW_WRITE(io, "max_y_vel", spark->max_y_vel);
    JSONW_WRITE(io, "friction", spark->friction);
    JSONW_WRITE(io, "flags", spark->flags);
    JSONW_WRITE(io, "room_num", spark->room_num);
    JSONW_WRITE(io, "node_num", spark->node_num);
    JSONW_WRITE(io, "extras", spark->extras);
    JSONW_WRITE(io, "dynamic", spark->dynamic);
    JSONW_WRITE(io, "rot_angle", spark->rot_angle);
    JSONW_WRITE(io, "rot_add", spark->rot_add);
    JSONW_WRITE(io, "draw_type", (int32_t)spark->draw_type);
    JSONW_WRITE(io, "context", (int32_t)spark->context);

    if ((spark->flags & SPARK_F_SPRITE) != 0U) {
        const OBJECT *const obj = Object_Get(spark->sprite_obj_id);
        JSONW_WRITE(io, "sprite_obj_id", Object_IDToSlot(spark->sprite_obj_id));
        JSONW_WRITE(io, "sprite_offset", spark->sprite_idx - obj->mesh_idx);
    }

    if ((spark->flags & SPARK_F_ITEM) != 0U) {
        JSONW_WRITE(io, "item_num", spark->item_num);
    } else if ((spark->flags & SPARK_F_FX) != 0U) {
        JSONW_WRITE(io, "effect_num", Effect_GetInOrderNum(spark->effect_num));
    }
}

RESULT Sparks_LoadSpark(JSON_READ_IO *const io, SPARK *const spark)
{
    MUST(JSON_READ(io, "s_life", &spark->s_life));
    MUST(JSON_READ(io, "life", &spark->life));
    MUST(JSON_READ(io, "pos", &spark->pos));
    MUST(JSON_READ(io, "vel", &spark->vel));
    MUST(JSON_READ(io, "src_width", &spark->src_size.width));
    MUST(JSON_READ(io, "src_height", &spark->src_size.height));
    MUST(JSON_READ(io, "dst_width", &spark->dst_size.width));
    MUST(JSON_READ(io, "dst_height", &spark->dst_size.height));
    MUST(JSON_READ(io, "width", &spark->size.width));
    MUST(JSON_READ(io, "height", &spark->size.height));
    MUST(JSON_READ(io, "src_color", &spark->src_color));
    MUST(JSON_READ(io, "dst_color", &spark->dst_color));
    MUST(JSON_READ(io, "color", &spark->color));
    MUST(JSON_READ(io, "scalar", &spark->scalar));
    MUST(JSON_READ(io, "col_fade_speed", &spark->col_fade_speed));
    MUST(JSON_READ(io, "fade_to_black", &spark->fade_to_black));
    MUST(JSON_READ(io, "gravity", &spark->gravity));
    MUST(JSON_READ(io, "max_y_vel", &spark->max_y_vel));
    MUST(JSON_READ(io, "friction", &spark->friction));
    MUST(JSON_READ(io, "flags", &spark->flags));
    MUST(JSON_READ(io, "room_num", &spark->room_num));
    MUST(JSON_READ(io, "node_num", &spark->node_num));
    MUST(JSON_READ(io, "extras", &spark->extras));
    MUST(JSON_READ(io, "dynamic", &spark->dynamic));
    MUST(JSON_READ(io, "rot_angle", &spark->rot_angle));
    MUST(JSON_READ(io, "rot_add", &spark->rot_add));
    SHOULD(JSON_READ(io, "context", &spark->context));

    int32_t draw_type = 0;
    MUST(JSON_READ(io, "draw_type", &draw_type));
    spark->draw_type = (DRAW_TYPE)draw_type;

    spark->sprite_obj_id = NO_OBJECT;
    spark->sprite_idx = 0;
    if ((spark->flags & SPARK_F_SPRITE) != 0U) {
        int32_t game_id = 0;
        int32_t sprite_offset = 0;
        MUST(JSON_READ(io, "sprite_obj_id", &game_id));
        MUST(JSON_READ(io, "sprite_offset", &sprite_offset));
        spark->sprite_obj_id = Object_SlotToID(game_id);
        if (spark->sprite_obj_id == NO_OBJECT) {
            return JSON_ReadIO_Fail(io, "unsupported object #%d", game_id);
        }
        const OBJECT *const obj = Object_Get(spark->sprite_obj_id);
        if (!obj->loaded || sprite_offset < 0
            || sprite_offset >= ABS(obj->mesh_count)) {
            return JSON_ReadIO_Fail(
                io, "sprite #%d is not in object #%d", sprite_offset, game_id);
        }
        spark->sprite_idx = obj->mesh_idx + sprite_offset;
    }

    if ((spark->flags & SPARK_F_ITEM) != 0U) {
        MUST(JSON_READ(io, "item_num", &spark->item_num));
    } else if ((spark->flags & SPARK_F_FX) != 0U) {
        MUST(JSON_READ(io, "effect_num", &spark->effect_num));
        if (Effect_GetInOrderNum(spark->effect_num) == NO_EFFECT) {
            return JSON_ReadIO_Fail(
                io, "no effect #%d to attach to", spark->effect_num);
        }
    }

    return OK;
}

bool Sparks_GetDrawnNodePos(const SPARK *const spark, XYZ_32 *const out_pos)
{
    if ((spark->flags & (SPARK_F_ITEM | SPARK_F_ATTACHED_NODE))
            != (SPARK_F_ITEM | SPARK_F_ATTACHED_NODE)
        || spark->node_num != SPARK_NODE_LARA_TORCH) {
        return false;
    }

    const BITE *const node = &m_NodeOffsets[spark->node_num];
    *out_pos = node->pos;
    return Lara_GetMeshPos(node->mesh_num, out_pos);
}

XYZ_32 Sparks_GetWorldPos(const SPARK *const spark)
{
    if (spark == nullptr) {
        return (XYZ_32) { 0, 0, 0 };
    }

    if ((spark->flags & SPARK_F_FX) != 0U) {
        const EFFECT *const effect = Effect_Get(spark->effect_num);
        if ((spark->flags & SPARK_F_ATTACHED_POS) != 0U) {
            return effect->pos;
        }
        return (XYZ_32) {
            .x = effect->pos.x + spark->pos.x,
            .y = effect->pos.y + spark->pos.y,
            .z = effect->pos.z + spark->pos.z,
        };
    }

    if ((spark->flags & SPARK_F_ITEM) != 0U) {
        const ITEM *const item = Item_Get(spark->item_num);
        if ((spark->flags & SPARK_F_ATTACHED_POS) != 0U) {
            return item->pos;
        }

        if ((spark->flags & SPARK_F_ATTACHED_NODE) != 0U) {
            XYZ_32 node_pos;
            if (!Sparks_GetDrawnNodePos(spark, &node_pos)) {
                const BITE *const node = &m_NodeOffsets[spark->node_num & 0xF];
                node_pos = node->pos;
                Collide_GetJointAbsPosition(item, &node_pos, node->mesh_num);
            }
            return XYZ_32_Add(node_pos, spark->pos);
        }

        return (XYZ_32) {
            .x = item->pos.x + spark->pos.x,
            .y = item->pos.y + spark->pos.y,
            .z = item->pos.z + spark->pos.z,
        };
    }

    return spark->pos;
}

SPARK *Sparks_GetSpark(const int32_t idx)
{
    ASSERT(idx >= 0 && idx < M_MAX_SPARKS);
    return &m_Sparks[idx];
}

int32_t Sparks_GetMaxCount(void)
{
    return M_MAX_SPARKS;
}

TRX_HANDLE Sparks_GetHandle(const SPARK *const spark)
{
    if (spark == nullptr) {
        return (TRX_HANDLE) { .id = -1 };
    }
    return Handle_RegistryMint(&m_SparkHandles, (int32_t)(spark - m_Sparks));
}

SPARK *Sparks_FromHandle(const TRX_HANDLE handle)
{
    if (!Handle_RegistryIsLive(&m_SparkHandles, handle)) {
        return nullptr;
    }
    SPARK *const spark = &m_Sparks[handle.id];
    return spark->on ? spark : nullptr;
}

SPARK *Sparks_InitialiseSpark(const SPARK_CONTEXT context)
{
    const M_PRIORITY priority = M_GetPriority(context);
    if (m_FreeCount == 0 && m_FreshSlot == M_MAX_SPARKS
        && priority != M_PRIORITY_NORMAL) {
        SPARK *const queued = M_GetQueuedSpark(priority);
        if (queued == nullptr) {
            return nullptr;
        }
        Sparks_Kill(queued);
    }

    SPARK *const spark = M_GetFreeSpark();
    spark->on = true;
    spark->context = context;
    M_Enqueue((int32_t)(spark - m_Sparks), priority);
    return spark;
}

void Sparks_Kill(SPARK *const spark)
{
    if (!spark->on) {
        return;
    }
    if (spark->dynamic != -1) {
        Sparks_FreeDynamic(spark->dynamic);
        spark->dynamic = -1;
    }
    spark->on = false;
    spark->life = 0;
    M_Dequeue((int32_t)(spark - m_Sparks));
    m_FreeSlots[m_FreeCount++] = (int16_t)(spark - m_Sparks);
}

SPARK *Sparks_InitialiseSpriteSpark(
    const SPARK_SPRITE_TYPE type, const SPARK_CONTEXT context)
{
    const int32_t sprite_idx = Sparks_GetSpriteIndex(type);
    if (sprite_idx == NO_ITEM) {
        return nullptr;
    }

    SPARK *const spark = Sparks_InitialiseSpark(context);
    spark->sprite_idx = sprite_idx;
    spark->sprite_obj_id = O_SPARKS_GFX;
    return spark;
}

int32_t Sparks_GetSpriteIndex(const SPARK_SPRITE_TYPE type)
{
    OBJECT *const obj = Object_Get(O_SPARKS_GFX);
    if (obj == nullptr || !obj->loaded) {
        return NO_ITEM;
    }
    if (type < 0 || (int32_t)type >= ABS(obj->mesh_count)) {
        return NO_ITEM;
    }
    return obj->mesh_idx + type;
}

void Sparks_Save(JSON_WRITE_IO *const io)
{
    if (!g_Config.gameplay.enable_enhanced_saves) {
        return;
    }

    JSONW_PUSH_ARRAY(io);
    for (int32_t i = 0; i < M_MAX_SPARKS; i++) {
        const SPARK *const spark = &m_Sparks[i];
        if (!spark->on) {
            continue;
        }
        if ((spark->flags & SPARK_F_FX) != 0U
            && Effect_GetInOrderNum(spark->effect_num) == NO_EFFECT) {
            continue;
        }
        JSONW_PUSH_OBJECT(io);
        Sparks_SaveSpark(io, spark);
        JSONW_POP_AND_APPEND(io);
    }
    JSONW_POP_AND_SET(io, "sparks");
}

RESULT Sparks_Load(JSON_READ_IO *const io)
{
    if (!g_Config.gameplay.enable_enhanced_saves) {
        return OK;
    }

    if (!JSON_ReadIO_HasKey(io, "sparks")) {
        return OK;
    }
    MUST(JSON_PUSH(io, "sparks"));

    const int32_t count = JSON_ARRAY_LEN(io);
    for (int32_t i = 0; i < count; i++) {
        if (i >= M_MAX_SPARKS) {
            LOG_WARNING(
                "Malformed save: too many sparks. Extra sparks will be "
                "ignored.");
            break;
        }
        SPARK *const spark = &m_Sparks[i];
        MUST(JSON_PUSH_INDEX(io, i));
        MUST(Sparks_LoadSpark(io, spark));
        MUST(JSON_POP(io));
        spark->on = true;
        Sparks_Sync(spark);
    }
    M_RebuildFreeSlots();
    M_RebuildQueues();

    MUST(JSON_POP(io));
    return OK;
}

void Sparks_Sync(SPARK *const spark)
{
    if (spark == nullptr) {
        return;
    }

    const XYZ_32 world_pos = Sparks_GetWorldPos(spark);
    spark->prev_pos = spark->pos;
    spark->prev_world_pos = world_pos;
    spark->prev_color = spark->color;
    spark->prev_size = spark->size;
    spark->prev_rot_angle = spark->rot_angle;
}

void Sparks_FinishSetup(SPARK *const spark)
{
    if (spark == nullptr) {
        return;
    }

    spark->color = spark->src_color;
    Sparks_Sync(spark);
}

int8_t Sparks_AllocDynamic(const uint8_t flags)
{
    for (int32_t i = 0; i < M_MAX_SPARK_DYNAMICS; i++) {
        if (!m_Dynamics[i].on) {
            m_Dynamics[i].on = true;
            m_Dynamics[i].falloff = 4;
            m_Dynamics[i].flags = flags;
            m_Dynamics[i].color = COLOR_RGB_888_BLACK;
            return (int8_t)i;
        }
    }
    return -1;
}

void Sparks_FreeDynamic(const int8_t idx)
{
    if (idx < 0 || idx >= M_MAX_SPARK_DYNAMICS) {
        return;
    }
    m_Dynamics[idx].on = false;
}

void Sparks_Reset(void)
{
    for (int32_t i = 0; i < M_MAX_SPARKS; i++) {
        m_Sparks[i] = (SPARK) {};
        m_Sparks[i].dynamic = -1;
    }
    for (int32_t i = 0; i < M_MAX_SPARK_DYNAMICS; i++) {
        m_Dynamics[i] = (M_SPARK_DYNAMIC) {};
    }
    Handle_RegistryBumpAll(&m_SparkHandles);
    M_RebuildFreeSlots();
    M_RebuildQueues();
    m_SmokeWind = (XZ_32) {};
    m_HairWindZ = 0;
    Sparks_ResetWind();
}

void Sparks_ResetWind(void)
{
    m_TR3Wind = 0;
    m_TR3WindAngle = M_TR3_WIND_START_ANGLE;
    m_TR3DWindAngle = M_TR3_WIND_START_ANGLE;
    m_TR3WindHeld = true;
}

XZ_32 Sparks_GetSmokeWind(void)
{
    return m_SmokeWind;
}

void Sparks_SetSmokeWind(const XZ_32 wind)
{
    m_SmokeWind = wind;
}

int32_t Sparks_GetHairWindZ(void)
{
    return m_HairWindZ;
}

void Sparks_UpdateWind(void)
{
    M_UpdateWind();
}

void Sparks_Control(void)
{
    if (g_TRVersion != 3) {
        M_UpdateWind();
    }

    for (int32_t i = 0; i < M_MAX_SPARKS; i++) {
        SPARK *const spark = &m_Sparks[i];
        if (!spark->on) {
            continue;
        }

        if ((spark->flags & SPARK_F_ATTACHED_POS) == 0U || spark->life > 16) {
            if (spark->life > 0) {
                spark->life--;
            }
        }

        if (spark->life == 0) {
            Sparks_Kill(spark);
            continue;
        }

        const int32_t lived = (int32_t)spark->s_life - (int32_t)spark->life;

        spark->prev_pos = spark->pos;
        spark->prev_world_pos = Sparks_GetWorldPos(spark);
        spark->prev_color = spark->color;
        spark->prev_size = spark->size;
        spark->prev_rot_angle = spark->rot_angle;

        // Color fade: src -> dst, then fade-to-black.
        if (lived < (int32_t)spark->col_fade_speed
            && spark->col_fade_speed != 0U) {
            const float fade = lived / (float)spark->col_fade_speed;
            spark->color.r = LERP(
                (int32_t)spark->src_color.r, (int32_t)spark->dst_color.r, fade);
            spark->color.g = LERP(
                (int32_t)spark->src_color.g, (int32_t)spark->dst_color.g, fade);
            spark->color.b = LERP(
                (int32_t)spark->src_color.b, (int32_t)spark->dst_color.b, fade);
        } else if (
            spark->life < spark->fade_to_black && spark->fade_to_black != 0U) {
            const float fade = spark->life / (float)spark->fade_to_black;
            spark->color.r = spark->dst_color.r * fade;
            spark->color.g = spark->dst_color.g * fade;
            spark->color.b = spark->dst_color.b * fade;
        } else {
            spark->color = spark->dst_color;
        }

        if (spark->life == spark->fade_to_black
            && (spark->flags & SPARK_F_UNDERWATER) != 0U) {
            spark->dst_size.width >>= 2;
            spark->dst_size.height >>= 2;
        }

        if ((spark->flags & SPARK_F_ROTATE) != 0U) {
            spark->rot_angle = (spark->rot_angle + spark->rot_add) & 0xFFF;
        }

        if ((spark->flags & SPARK_F_ALT_SPRITE) != 0U) {
            M_UpdateAltSprite(spark);
        }

        if (lived == (int32_t)(spark->extras >> 3)
            && (spark->extras & 7U) != 0U) {
            int32_t uw = 0;
            if ((spark->flags & SPARK_F_UNDERWATER) != 0U) {
                uw = 1;
            } else if ((spark->flags & SPARK_F_GREEN) != 0U) {
                uw = 2;
            }

            const XYZ_32 spark_pos = Sparks_GetWorldPos(spark);

            for (int32_t j = 0; j < (int32_t)(spark->extras & 7U); j++) {
                Sparks_TriggerChildExplosion(
                    spark_pos, (int32_t)(spark->extras & 7U) - 1,
                    spark->dynamic, uw, spark->room_num);
                spark->dynamic = -1;
            }

            if ((spark->flags & SPARK_F_UNDERWATER) != 0U) {
                Sparks_TriggerExplosionBubble(spark_pos, spark->room_num);
            }

            spark->extras = 0;
        }

        // Physics
        spark->vel.y += spark->gravity;
        if (spark->max_y_vel != 0) {
            const int32_t limit = (int32_t)spark->max_y_vel * (1 << 5);
            if ((spark->vel.y < 0 && spark->vel.y < limit)
                || (spark->vel.y > 0 && spark->vel.y > limit)) {
                spark->vel.y = limit;
            }
        }

        if ((spark->friction & 0x0FU) != 0U) {
            spark->vel.x -= spark->vel.x >> (spark->friction & 0x0FU);
            spark->vel.z -= spark->vel.z >> (spark->friction & 0x0FU);
        }

        if ((spark->friction & 0xF0U) != 0U) {
            spark->vel.y -= spark->vel.y >> (spark->friction >> 4);
        }

        spark->pos.x += spark->vel.x >> 5;
        spark->pos.y += spark->vel.y >> 5;
        spark->pos.z += spark->vel.z >> 5;

        if ((spark->flags & SPARK_F_OUTSIDE) != 0U) {
            spark->pos.x += m_SmokeWind.x >> 1;
            spark->pos.z += m_SmokeWind.z >> 1;
        }

        // Size lerp across lifetime.
        if (spark->s_life != 0U) {
            const float fade = lived / (float)spark->s_life;
            spark->size.width = LERP(
                (int32_t)spark->src_size.width, (int32_t)spark->dst_size.width,
                fade);
            spark->size.height = LERP(
                (int32_t)spark->src_size.height,
                (int32_t)spark->dst_size.height, fade);
        } else {
            spark->size = spark->src_size;
        }

        if ((spark->flags & SPARK_F_DEADLY) != 0) {
            M_BurnLaraIfTouched(spark);
        }

        if (M_ShouldDetachFromNode(spark, lived)) {
            spark->pos = Sparks_GetWorldPos(spark);
            spark->prev_pos = spark->prev_world_pos;
            spark->flags &= ~(SPARK_F_ATTACHED_NODE | SPARK_F_ITEM);
        }
    }

    // Dynamic light pass.
    for (int32_t i = 0; i < M_MAX_SPARKS; i++) {
        const SPARK *const spark = &m_Sparks[i];
        if (!spark->on || spark->dynamic == -1) {
            continue;
        }

        M_SPARK_DYNAMIC *const dl = &m_Dynamics[(uint8_t)spark->dynamic];
        if (!dl->on) {
            continue;
        }

        const XYZ_32 world_pos = Sparks_GetWorldPos(spark);
        const int32_t rnd = Random_GetControl();
        XYZ_32 pos = {
            .x = world_pos.x + ((rnd & 0xF) << 4),
            .y = world_pos.y + (rnd & 0xF0),
            .z = world_pos.z + ((rnd >> 4) & 0xF0),
        };

        int32_t falloff = (int32_t)spark->s_life - (int32_t)spark->life - 1;
        int32_t r = 0;
        int32_t g = 0;
        int32_t b = 0;

        if (falloff < 2) {
            if (dl->falloff < 28) {
                dl->falloff = (uint8_t)MIN((int32_t)dl->falloff + 6, 255);
            }
            r = 255 - (rnd & 0x1F) - (falloff << 3);
            g = 255 - (rnd & 0x1F) - (falloff << 4);
            b = 255 - (rnd & 0x1F) - (falloff << 6);
        } else if (falloff < 4) {
            if (dl->falloff < 28) {
                dl->falloff = (uint8_t)MIN((int32_t)dl->falloff + 6, 255);
            }
            r = 255 - (rnd & 0x1F) - (falloff << 3);
            g = 128 - (falloff << 3);
            b = (4 - falloff) << 2;
            if (b < 0) {
                b = 0;
            } else {
                b <<= 3;
            }
        } else {
            if (dl->falloff != 0U) {
                dl->falloff--;
            }
            r = (rnd & 0x1F) + 224;
            g = ((rnd >> 4) & 0x1F) + 128;
            b = (rnd >> 8) & 0x3F;
        }

        falloff = (int32_t)dl->falloff;
        if (falloff > 31) {
            falloff = 31;
        }

        if ((spark->flags & SPARK_F_GREEN) != 0U) {
            Output_AddDynamicLightRGB(pos, falloff, (RGB_888) { b, r, g });
        } else {
            Output_AddDynamicLightRGB(pos, falloff, (RGB_888) { r, g, b });
        }
    }
}

void Sparks_DrawAll(void)
{
    for (int32_t i = 0; i < M_MAX_SPARKS; i++) {
        SPARK *const spark = &m_Sparks[i];
        if (!spark->on) {
            continue;
        }

        OutputSource_PolyFX_StageSpark(spark);
        if (M_IsReflected(spark)) {
            const SPARK reflection = M_GetReflection(spark);
            OutputSource_PolyFX_StageSpark(&reflection);
        }
    }
}

void Sparks_DetachEffect(const int16_t effect_num)
{
    for (int32_t i = 0; i < M_MAX_SPARKS; i++) {
        SPARK *const spark = &m_Sparks[i];
        if (!spark->on) {
            continue;
        }

        if ((spark->flags & SPARK_F_FX) != 0U
            && spark->effect_num == effect_num) {
            if ((spark->flags & SPARK_F_ATTACHED_POS) != 0U) {
                Sparks_Kill(spark);
                continue;
            }

            const EFFECT *const effect = Effect_Get(effect_num);
            spark->pos.x += effect->pos.x;
            spark->pos.y += effect->pos.y;
            spark->pos.z += effect->pos.z;
            spark->flags &= ~SPARK_F_FX;
        }
    }
}

void Sparks_DetachItem(const int16_t item_num)
{
    for (int32_t i = 0; i < M_MAX_SPARKS; i++) {
        SPARK *const spark = &m_Sparks[i];
        if (!spark->on) {
            continue;
        }

        if ((spark->flags & SPARK_F_ITEM) != 0U
            && spark->item_num == item_num) {
            if ((spark->flags & SPARK_F_ATTACHED_POS) != 0U) {
                Sparks_Kill(spark);
                continue;
            }

            spark->pos = Sparks_GetWorldPos(spark);
            spark->prev_pos = spark->prev_world_pos;
            spark->flags &= ~SPARK_F_ITEM;
            spark->flags &= ~SPARK_F_ATTACHED_NODE;
        }
    }
}

bool Sparks_IsPosInRange(const XYZ_32 pos, const int32_t num_sectors)
{
    // The binocular camera targets a point far ahead of Lara, so the range is
    // measured from Lara instead.
    const ITEM *const lara_item = Lara_GetItem();
    const XYZ_32 base_pos = Camera_Binoculars_IsActive() && lara_item != nullptr
        ? lara_item->pos
        : g_Camera.target.pos;
    const XYZ_32 delta = XYZ_32_Subtract(base_pos, pos);
    const int32_t range = num_sectors * WALL_L;
    return ABS(delta.x) <= range && ABS(delta.z) <= range;
}

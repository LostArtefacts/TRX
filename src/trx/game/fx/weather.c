#include <trx/game/fx/weather.h>

#include <trx/config.h>
#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/core/math.h>
#include <trx/core/utils.h>
#include <trx/game/camera.h>
#include <trx/game/fx/common.h>
#include <trx/game/game/state.h>
#include <trx/game/interpolation.h>
#include <trx/game/lara.h>
#include <trx/game/objects.h>
#include <trx/game/objects/families.h>
#include <trx/game/output.h>
#include <trx/game/output/shaders/mesh.h>
#include <trx/game/output/sky.h>
#include <trx/game/output/sources/poly_fx.h>
#include <trx/game/output/state.h>
#include <trx/game/output/vars.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/game/sparks.h>
#include <trx/game/viewport.h>
#include <trx/version.h>

#include <math.h>
#include <string.h>

#define M_BASE_WEATHER 256
#define M_BASE_WEATHER_ALIVE 16
#define M_MAX_WEATHER (M_BASE_WEATHER * WEATHER_SEVERITY_MAX)
#define M_MAX_RAIN (M_MAX_WEATHER * 4)

#define M_RAIN_MAX_DISTANCE 6000
#define M_RAIN_NEAR 4096
#define M_RAIN_MAX_REACH (32 * WALL_L)
#define M_RAIN_TURN_MARGIN (DEG_45 / 2)
#define M_RAIN_BASE_Y_OFF (-WALL_L)
#define M_RAIN_BASE_YV 16
#define M_RAIN_YV_RND_MASK 7
#define M_RAIN_Y_RND_MASK 0x7FF
#define M_RAIN_LIFE_BASE 88

#define M_MAX_SPLASHES 1024
#define M_BASE_SPLASHES 8
#define M_SPLASH_SCALE 0.3f
#define M_MAX_SPARK_SPLASHES 12
#define M_MAX_SPARK_SPLASH_SPOTS (M_MAX_SPARK_SPLASHES * 2)
#define M_SPARK_SPLASH_REACH (8 * WALL_L)

#define M_SNOW_SPAWN_DIST_MASK 0xFFF
#define M_SNOW_SPAWN_ANGLE_MASK 0x1FFE
#define M_SNOW_LIFE_BASE 96
#define M_SNOW_YV_MIN 8
#define M_SNOW_YV_RANGE 24

typedef struct {
    XYZ_32 pos;
    XYZ_32 prev_pos;
    int32_t prev_yv;
    XYZ_32 vel;
    uint8_t life;
} M_RAINDROP;

typedef struct {
    XYZ_32 pos;
    int16_t room_num;
    int16_t frame_num;
    bool on;
} M_SPLASH;

typedef struct {
    XYZ_32 pos;
    float depth;
} M_SPLASH_SPOT;

typedef struct {
    XYZ_32 pos;
    XYZ_32 prev_pos;
    bool stopped;
    int32_t prev_yv;
    int32_t prev_life;
    XYZ_32 vel;
    uint8_t life;
} M_SNOWFLAKE;

// A zero pos.x marks a free slot.
static M_RAINDROP m_Raindrops[M_MAX_RAIN];
static M_SNOWFLAKE m_Snowflakes[M_MAX_WEATHER];
static M_SPLASH m_Splashes[M_MAX_SPLASHES];
static int32_t m_NextSplash = 0;
static WEATHER_TYPE m_WeatherType = WEATHER_NONE;
static float m_Severity = 1.0f;

static void M_ClearWeather(void)
{
    memset(m_Raindrops, 0, sizeof(m_Raindrops));
    memset(m_Snowflakes, 0, sizeof(m_Snowflakes));
    memset(m_Splashes, 0, sizeof(m_Splashes));
}

// A slot past the count is left alone rather than emptied, so lowering the
// severity lets the particles already falling finish their lives.
static int32_t M_GetParticleCount(void)
{
    return (int32_t)(M_BASE_WEATHER * m_Severity);
}

static int32_t M_GetSpawnCount(void)
{
    return (int32_t)(M_BASE_WEATHER_ALIVE * m_Severity);
}

// Returns how far the rain reaches: to the fog end, where it fades out with
// everything else.
static int32_t M_GetRainReach(void)
{
    int32_t reach = Output_GetFogEnd();
    CLAMP(reach, M_RAIN_NEAR, M_RAIN_MAX_REACH);
    return reach;
}

// Returns half the angle of the wedge in front of the camera that rain fills
// beyond the circle near Lara: half the horizontal field of view, with a
// margin for the camera to turn into.
static int32_t M_GetRainWedge(void)
{
    int32_t half_fov = DEG_45;
    if (g_PhdPersp > 0) {
        half_fov = Math_Atan(g_PhdPersp, Viewport_GetWidth(VIEWPORT_GAME) / 2);
    }
    int32_t wedge = half_fov + M_RAIN_TURN_MARGIN;
    CLAMP(wedge, DEG_45, DEG_180);
    return wedge;
}

// Returns how many times more drops the rain takes than the circle near Lara
// alone. Within that circle the drops fall evenly. Beyond it they fall only in
// the wedge, and thin out with distance from the same density at its edge.
static float M_GetRainSpread(const int32_t reach, const int32_t wedge)
{
    return 1.0f
        + 2.0f * (reach - M_RAIN_NEAR) / M_RAIN_NEAR * (2 * wedge) / DEG_360;
}

static int64_t M_GetViewDepth(const XYZ_32 pos)
{
    // clang-format off
    return
        g_ViewMatrix._20 * pos.x +
        g_ViewMatrix._21 * pos.y +
        g_ViewMatrix._22 * pos.z +
        g_ViewMatrix._23;
    // clang-format on
}

// Returns the position that weather spawns around: the camera where it is fixed
// or flies, and a block above Lara otherwise.
static bool M_GetBasePos(XYZ_32 *const out_pos)
{
    const ITEM *const lara_item = Lara_GetItem();
    if (lara_item == nullptr) {
        return false;
    }

    XYZ_32 base_pos = {};
    if (g_Camera.type == CAM_FIXED || g_Camera.type == CAM_FLYBY_MODE) {
        base_pos = g_Camera.pos.pos;
        if (g_Camera.target.y < g_Camera.pos.y) {
            base_pos.y += M_RAIN_BASE_Y_OFF;
        }
    } else {
        if (!Lara_GetMeshPos(LM_HIPS, &base_pos)) {
            base_pos = lara_item->pos;
        }
        base_pos.y += M_RAIN_BASE_Y_OFF;
    }
    *out_pos = base_pos;
    return true;
}

// Returns a random point of the rain, spread as M_GetRainSpread describes.
static XYZ_32 M_GetSpreadPos(
    const XYZ_32 base_pos, const int32_t reach, const int32_t wedge)
{
    const float spread = M_GetRainSpread(reach, wedge);
    if (Random_GetDraw() * spread < 32768.0f) {
        const float t = Random_GetDraw() / 32768.0f;
        const int32_t dist = (int32_t)(M_RAIN_NEAR * sqrtf(t));
        return XYZ_32_OffsetYaw(
            base_pos, (int16_t)(Random_GetDraw() * 2), dist);
    }

    const int32_t dist =
        M_RAIN_NEAR + ((Random_GetDraw() * (reach - M_RAIN_NEAR)) >> 15);
    const int32_t yaw = Math_Atan(
        g_Camera.target.z - g_Camera.pos.z, g_Camera.target.x - g_Camera.pos.x);
    const int32_t angle = yaw - wedge + ((Random_GetDraw() * 2 * wedge) >> 15);
    return XYZ_32_OffsetYaw(base_pos, (int16_t)angle, dist);
}

static bool M_SpawnParticle(XYZ_32 *const pos)
{
    XYZ_32 base_pos;
    if (!M_GetBasePos(&base_pos)) {
        return false;
    }

    const int32_t dist = Random_GetDraw() & M_SNOW_SPAWN_DIST_MASK;
    const int32_t angle = (Random_GetDraw() & M_SNOW_SPAWN_ANGLE_MASK) * 8;
    *pos = XYZ_32_OffsetYaw(base_pos, angle, dist);
    pos->y -= (Random_GetDraw() & M_RAIN_Y_RND_MASK);

    int16_t room_num = NO_ROOM;
    if (Room_GetOutsideStatusUntracked(*pos, &room_num, nullptr) != 1) {
        pos->x = 0;
        return false;
    }

    return true;
}

// Finds where rain falling through a point lands: the floor below it, or the
// water surface where the floor is under water. Reports failure where the
// landing is not in an outside room, or where no drop that spawns around the
// base position can fall to it.
static bool M_FindLanding(
    const XYZ_32 base_pos, const XYZ_32 pos, XYZ_32 *const out_pos,
    int16_t *const out_room_num)
{
    int32_t ceiling;
    int32_t floor;
    if (!Room_GetOutsideColumn(pos.x, pos.z, &ceiling, &floor)) {
        return false;
    }

    const int32_t top = MAX(ceiling + 1, base_pos.y - M_RAIN_Y_RND_MASK);
    if (top > base_pos.y || top >= floor
        || Room_GetOutsideStatusUntracked(
               (XYZ_32) { pos.x, top, pos.z }, nullptr, nullptr)
            != 1) {
        return false;
    }

    int16_t room_num = NO_ROOM;
    const XYZ_32 above = { pos.x, floor - 1, pos.z };
    if (Room_GetOutsideStatusUntracked(above, &room_num, nullptr) != 1) {
        return false;
    }
    int32_t height = floor;
    if (Room_Get(room_num)->flags.underwater) {
        height = Room_GetWaterHeight(above, room_num);
        if (height == NO_HEIGHT) {
            return false;
        }
    }
    *out_pos = (XYZ_32) { pos.x, height, pos.z };
    *out_room_num = room_num;
    return true;
}

// Starts a drop over a random spot of the rain, up to two blocks above the
// base position, where that spot is in an outside room.
static void M_SpawnRainDrop(
    M_RAINDROP *const drop, const int32_t reach, const int32_t wedge)
{
    XYZ_32 base_pos;
    if (!M_GetBasePos(&base_pos)) {
        return;
    }

    XYZ_32 pos = M_GetSpreadPos(base_pos, reach, wedge);
    pos.y -= Random_GetDraw() & M_RAIN_Y_RND_MASK;
    if (pos.x == 0
        || Room_GetOutsideStatusUntracked(pos, nullptr, nullptr) != 1) {
        return;
    }
    drop->pos = pos;

    drop->vel.y =
        (uint8_t)((Random_GetDraw() & M_RAIN_YV_RND_MASK) + M_RAIN_BASE_YV);
    drop->vel.x = (int8_t)((Random_GetDraw() & 7) - 4);
    drop->vel.z = (int8_t)((Random_GetDraw() & 7) - 4);
    drop->life = (uint8_t)(M_RAIN_LIFE_BASE - ((int32_t)drop->vel.y << 1));
    drop->prev_pos = drop->pos;
    drop->prev_yv = drop->vel.y;
}

static void M_AddSplash(const XYZ_32 pos, const int16_t room_num)
{
    for (int32_t i = 0; i < M_MAX_SPLASHES; i++) {
        M_SPLASH *const splash = &m_Splashes[m_NextSplash];
        m_NextSplash = (m_NextSplash + 1) % M_MAX_SPLASHES;
        if (!splash->on) {
            splash->pos = pos;
            splash->room_num = room_num;
            splash->frame_num = 0;
            splash->on = true;
            return;
        }
    }
}

// Returns how far the spot lies ahead of the camera along the view direction
// in the horizontal plane, or a negative value where the spot lies outside the
// wedge in view.
static float M_GetSplashDepth(
    const XYZ_32 pos, const float dir_x, const float dir_z,
    const float cos_wedge)
{
    const float dx = (float)(pos.x - g_Camera.pos.pos.x);
    const float dz = (float)(pos.z - g_Camera.pos.pos.z);
    const float depth = dx * dir_x + dz * dir_z;
    if (depth <= 0.0f || depth < sqrtf(dx * dx + dz * dz) * cos_wedge) {
        return -1.0f;
    }
    return depth;
}

// Keeps the nearest spots in the list, nearest first, and returns the new
// length of the list.
static int32_t M_AddSplashSpot(
    M_SPLASH_SPOT *const spots, const int32_t num_spots, const XYZ_32 pos,
    const float depth)
{
    int32_t i = MIN(num_spots, M_MAX_SPARK_SPLASH_SPOTS - 1);
    if (num_spots == M_MAX_SPARK_SPLASH_SPOTS && depth >= spots[i].depth) {
        return num_spots;
    }
    while (i > 0 && spots[i - 1].depth > depth) {
        spots[i] = spots[i - 1];
        i--;
    }
    spots[i] = (M_SPLASH_SPOT) { .pos = pos, .depth = depth };
    return MIN(num_spots + 1, M_MAX_SPARK_SPLASH_SPOTS);
}

// Starts splashes at random spots on the floor that the rain reaches, spread
// as the drops are. They are not made where the drops land, so that a drop
// costs no floor test.
// Where the game has no splash sprites, the splash is a few tiny sparks. They
// share the pool with every other spark, so they come only near enough to be
// seen, and only a few at a time, from the nearest spots in view.
static void M_SpawnSplashes(int32_t reach, int32_t wedge)
{
    if (!g_Config.visuals.enable_rain_splashes) {
        return;
    }

    XYZ_32 base_pos;
    if (!M_GetBasePos(&base_pos)) {
        return;
    }

    const bool has_sprites = Object_Get(O_SPLASH_1)->loaded;
    if (!has_sprites) {
        reach = MIN(reach, M_SPARK_SPLASH_REACH);
    }
    const int32_t count =
        (int32_t)(M_BASE_SPLASHES * m_Severity * M_GetRainSpread(reach, wedge));
    if (has_sprites) {
        for (int32_t i = 0; i < count; i++) {
            const XYZ_32 pos = M_GetSpreadPos(base_pos, reach, wedge);
            XYZ_32 landing;
            int16_t room_num;
            if (M_FindLanding(base_pos, pos, &landing, &room_num)) {
                M_AddSplash(landing, room_num);
            }
        }
        return;
    }

    float dir_x = (float)(g_Camera.target.x - g_Camera.pos.x);
    float dir_z = (float)(g_Camera.target.z - g_Camera.pos.z);
    const float dir_len = sqrtf(dir_x * dir_x + dir_z * dir_z);
    if (dir_len == 0.0f) {
        return;
    }
    dir_x /= dir_len;
    dir_z /= dir_len;
    const float cos_wedge = Math_Cos(wedge) / (float)(1 << W2V_SHIFT);

    M_SPLASH_SPOT spots[M_MAX_SPARK_SPLASH_SPOTS];
    int32_t num_spots = 0;
    for (int32_t i = 0; i < count; i++) {
        const XYZ_32 pos = M_GetSpreadPos(base_pos, reach, wedge);
        const float depth = M_GetSplashDepth(pos, dir_x, dir_z, cos_wedge);
        if (depth >= 0.0f) {
            num_spots = M_AddSplashSpot(spots, num_spots, pos, depth);
        }
    }

    int32_t num_splashes = 0;
    for (int32_t i = 0; i < num_spots && num_splashes < M_MAX_SPARK_SPLASHES;
         i++) {
        XYZ_32 landing;
        int16_t room_num;
        if (M_FindLanding(base_pos, spots[i].pos, &landing, &room_num)) {
            Sparks_TriggerRainSplash(landing);
            num_splashes++;
        }
    }
}

static void M_UpdateSplashes(void)
{
    for (int32_t i = 0; i < M_MAX_SPLASHES; i++) {
        M_SPLASH *const splash = &m_Splashes[i];
        if (!splash->on) {
            continue;
        }
        splash->frame_num--;
        if (splash->frame_num <= Object_Get(O_SPLASH_1)->mesh_count) {
            splash->on = false;
        }
    }
}

static void M_DrawSplashes(void)
{
    const OBJECT *const obj = Object_Get(O_SPLASH_1);
    if (!obj->loaded) {
        return;
    }

    const RGBA_F tint = ObjectFamily_Has(O_SPLASH_1, OBJ_FAMILY_WATER_SPRITE)
        ? COLOR_RGBA_F_WHITE
        : Output_GetTint();
    for (int32_t i = 0; i < M_MAX_SPLASHES; i++) {
        const M_SPLASH *const splash = &m_Splashes[i];
        if (!splash->on) {
            continue;
        }
        Output_CalculateLight(splash->pos, splash->room_num);
        Output_DrawSprite(
            splash->pos.x, splash->pos.y, splash->pos.z,
            obj->mesh_idx - splash->frame_num, Output_GetLightAdder(), tint,
            Output_GetSpriteDrawType(obj), M_SPLASH_SCALE);
    }
}

static void M_UpdateRain(void)
{
    const XZ_32 wind = Sparks_GetSmokeWind();
    const int32_t reach = M_GetRainReach();
    const int32_t wedge = M_GetRainWedge();
    const float spread = M_GetRainSpread(reach, wedge);
    const int32_t count =
        MIN((int32_t)(M_GetParticleCount() * spread), M_MAX_RAIN);
    const int32_t spawn_count = (int32_t)(M_GetSpawnCount() * spread);
    const int32_t max_distance = reach + WALL_L;

    M_SpawnSplashes(reach, wedge);

    int32_t num_alive = 0;
    for (int32_t i = 0; i < M_MAX_RAIN; i++) {
        M_RAINDROP *const drop = &m_Raindrops[i];

        if (drop->pos.x == 0 && i < count && num_alive < spawn_count) {
            num_alive++;
            M_SpawnRainDrop(drop, reach, wedge);
        }

        if (drop->pos.x == 0) {
            continue;
        }

        drop->prev_pos = drop->pos;
        drop->prev_yv = drop->vel.y;

        int16_t room_num = NO_ROOM;
        const int32_t outside =
            Room_GetOutsideStatusUntracked(drop->pos, nullptr, &room_num);
        if (outside == -2
            || (room_num != NO_ROOM && Room_Get(room_num)->flags.underwater)
            || drop->life > 240
            || ABS(g_Camera.pos.x - drop->pos.x) > max_distance
            || ABS(g_Camera.pos.z - drop->pos.z) > max_distance) {
            drop->pos.x = 0;
            continue;
        }

        drop->pos.x += (int32_t)drop->vel.x + 4 * wind.x;
        drop->pos.y += (int32_t)drop->vel.y * 8;
        drop->pos.z += (int32_t)drop->vel.z + 4 * wind.z;

        int32_t rnd = Random_GetDraw();
        if ((rnd & 3) != 3) {
            drop->vel.x += (int8_t)((rnd & 3) - 1);
            if (drop->vel.x < -4) {
                drop->vel.x = -4;
            } else if (drop->vel.x > 4) {
                drop->vel.x = 4;
            }
        }

        rnd = (rnd >> 2) & 3;
        if (rnd != 3) {
            drop->vel.z += (int8_t)(rnd - 1);
            if (drop->vel.z < -4) {
                drop->vel.z = -4;
            } else if (drop->vel.z > 4) {
                drop->vel.z = 4;
            }
        }

        drop->life -= 2;
        if (drop->life > 240) {
            drop->pos.x = 0;
        }
    }
}

static void M_DrawRain(void)
{
    const XZ_32 wind = Sparks_GetSmokeWind();
    const double ratio = Interpolation_GetWorldRate();
    const bool do_interp =
        Interpolation_IsActive() && ratio > 0.0 && ratio < 1.0;

    // The PS1 adds its drops to the scene rather than blending them into it,
    // which is what makes them read as pale rather than blue.
    const bool ps1 = g_Config.visuals.enable_ps1_rain;
    const RGBA_8888 from_color =
        ps1 ? (RGBA_8888) { 0, 0, 0, 0xFF } : (RGBA_8888) { 0, 0, 0x20, 0x00 };
    const RGBA_8888 to_color = ps1 ? (RGBA_8888) { 0x30, 0x40, 0x40, 0xFF }
                                   : (RGBA_8888) { 0x30, 0x40, 0x60, 0x80 };
    const DRAW_TYPE draw_type = ps1 ? DRAW_BLEND_ADD : DRAW_BLEND;

    for (int32_t i = 0; i < M_MAX_RAIN; i++) {
        const M_RAINDROP *const drop = &m_Raindrops[i];
        if (drop->pos.x == 0) {
            continue;
        }

        const int32_t yv = do_interp
            ? (int32_t)LERP(drop->prev_yv, drop->vel.y, ratio)
            : (int32_t)drop->vel.y;
        const XYZ_32 to = do_interp
            ? (XYZ_32) {
                  .x = (int32_t)LERP(drop->prev_pos.x, drop->pos.x, ratio),
                  .y = (int32_t)LERP(drop->prev_pos.y, drop->pos.y, ratio),
                  .z = (int32_t)LERP(drop->prev_pos.z, drop->pos.z, ratio),
              }
            : drop->pos;
        const XYZ_32 from = {
            to.x - (wind.x * 4),
            to.y - (yv * 8),
            to.z - (wind.z * 4),
        };

        OutputSource_PolyFX_StageLineSegment(
            from, from_color, to, to_color, 1.0f, draw_type);
    }
}

static void M_SpawnSnowflake(M_SNOWFLAKE *const snow)
{
    if (!M_SpawnParticle(&snow->pos)) {
        return;
    }

    snow->stopped = false;
    snow->vel.x = (int8_t)((Random_GetDraw() & 7) - 4);
    snow->vel.y =
        (uint8_t)(((Random_GetDraw() % M_SNOW_YV_RANGE) + M_SNOW_YV_MIN) * 8);
    snow->vel.z = (int8_t)((Random_GetDraw() & 7) - 4);
    snow->life = (uint8_t)(M_SNOW_LIFE_BASE - ((int32_t)snow->vel.y << 1));
    snow->prev_pos = snow->pos;
    snow->prev_yv = snow->vel.y;
    snow->prev_life = snow->life;
}

static void M_UpdateSnow(void)
{
    const int32_t count = M_GetParticleCount();
    const int32_t spawn_count = M_GetSpawnCount();

    int32_t num_alive = 0;
    for (int32_t i = 0; i < M_MAX_WEATHER; i++) {
        M_SNOWFLAKE *const snow = &m_Snowflakes[i];

        if (snow->pos.x == 0 && i < count && num_alive < spawn_count) {
            num_alive++;
            M_SpawnSnowflake(snow);
        }

        if (snow->pos.x == 0) {
            continue;
        }

        snow->prev_pos = snow->pos;
        snow->prev_yv = snow->vel.y;
        snow->prev_life = snow->life;

        const XYZ_32 old_pos = snow->pos;

        int16_t room_num = NO_ROOM;
        int32_t outside = 1;
        if (!snow->stopped) {
            snow->pos.x += snow->vel.x;
            snow->pos.y += (snow->vel.y & 0xF8) >> 2;
            snow->pos.z += snow->vel.z;

            outside =
                Room_GetOutsideStatusUntracked(snow->pos, &room_num, nullptr);
            if (outside == -3) {
                snow->pos.x = 0;
                continue;
            }

            if (outside == -2
                || (room_num != NO_ROOM
                    && Room_Get(room_num)->flags.underwater)) {
                snow->stopped = true;
                snow->pos = old_pos;

                if (snow->life > 16) {
                    snow->life = 16;
                }
                if (snow->vel.y > 16) {
                    snow->vel.y -= 16;
                }
            }
        }

        if (snow->life == 0) {
            snow->pos.x = 0;
            continue;
        }

        if ((ABS(g_Camera.pos.x - snow->pos.x) > M_RAIN_MAX_DISTANCE
             || ABS(g_Camera.pos.z - snow->pos.z) > M_RAIN_MAX_DISTANCE)
            && snow->life > 16) {
            snow->life = 16;
        }

        const XZ_32 wind = Sparks_GetSmokeWind();

        if (snow->vel.x < (wind.x * 2)) {
            snow->vel.x++;
        } else if (snow->vel.x > (wind.x * 2)) {
            snow->vel.x--;
        }

        if (snow->vel.z < (wind.z * 2)) {
            snow->vel.z++;
        } else if (snow->vel.z > (wind.z * 2)) {
            snow->vel.z--;
        }

        snow->life -= 2;
        if ((snow->vel.y & 7) != 7) {
            snow->vel.y++;
        }
    }
}

static void M_DrawSnow(void)
{
    const OBJECT *const obj = Object_Get(O_SNOWFLAKE);
    if (!obj->loaded) {
        return;
    }

    const int32_t sprite_idx = obj->mesh_idx;
    const double ratio = Interpolation_GetWorldRate();
    const bool do_interp =
        Interpolation_IsActive() && ratio > 0.0 && ratio < 1.0;
    for (int32_t i = 0; i < M_MAX_WEATHER; i++) {
        M_SNOWFLAKE *const snow = &m_Snowflakes[i];
        if (snow->pos.x == 0) {
            continue;
        }

        const XYZ_32 center = do_interp
            ? (XYZ_32) {
                  .x = (int32_t)LERP(snow->prev_pos.x, snow->pos.x, ratio),
                  .y = (int32_t)LERP(snow->prev_pos.y, snow->pos.y, ratio),
                  .z = (int32_t)LERP(snow->prev_pos.z, snow->pos.z, ratio),
              }
            : snow->pos;
        const int64_t zv = M_GetViewDepth(center);
        const int64_t near_z = Output_GetNearZ();
        const int64_t far_z = Output_GetFarZ();
        const int32_t vpos_z = (int32_t)(zv >> W2V_SHIFT);

        if (vpos_z < 128 && snow->life > 16) {
            snow->life = 16;
        }

        if (zv <= near_z || zv >= far_z) {
            continue;
        }

        if (vpos_z < 128 || g_PhdPersp <= 0) {
            continue;
        }

        const int32_t yv = do_interp
            ? (int32_t)LERP(snow->prev_yv, snow->vel.y, ratio)
            : (int32_t)snow->vel.y;
        const int32_t life = do_interp
            ? (int32_t)LERP(snow->prev_life, snow->life, ratio)
            : (int32_t)snow->life;

        const XYZ_32 world_pos[4] = { center, center, center, center };
        const float s = 8.0f;
        const float disp[4][2] = {
            { -s, -s },
            { s, -s },
            { s, s },
            { -s, s },
        };

        uint32_t c;
        if ((yv & 7) < 7) {
            c = (uint32_t)(yv & 7);
        } else if (life > 18) {
            c = 15;
        } else {
            c = (uint32_t)life;
        }
        c <<= 3;
        CLAMPG(c, 255);

        {
            const int32_t fog_start = Output_GetFogStart();
            const int32_t fog_end = Output_GetFogEnd();
            float fade = 1.0f;
            if (fog_end > fog_start && vpos_z > fog_start) {
                float t = (vpos_z - fog_start) / (float)(fog_end - fog_start);
                CLAMP(t, 0.0f, 1.0f);
                fade = 1.0f - t;
            }
            c = (uint32_t)(c * fade);
        }

        const RGBA_8888 color = { c, c, c, 255 };
        const RGBA_8888 colors[4] = { color, color, color, color };

        OutputSource_PolyFX_StageQuadExt(
            sprite_idx, world_pos, disp, colors,
            VERT_NO_LIGHTING | VERT_NO_WIBBLE | VERT_BILLBOARD
                | VERT_ABS_SPRITE,
            DRAW_BLEND_ADD);
    }
}

static void M_SaveRain(JSON_WRITE_IO *const io)
{
    JSONW_PUSH_ARRAY(io);
    for (int32_t i = 0; i < M_MAX_RAIN; i++) {
        const M_RAINDROP *const drop = &m_Raindrops[i];
        if (drop->pos.x == 0) {
            continue;
        }

        JSONW_PUSH_OBJECT(io);
        JSONW_WRITE(io, "pos", drop->pos);
        JSONW_WRITE(io, "vel", drop->vel);
        JSONW_WRITE(io, "life", drop->life);
        JSONW_POP_AND_APPEND(io);
    }
    JSONW_POP_AND_SET_NZ(io, "rain");
}

static void M_SaveSnow(JSON_WRITE_IO *const io)
{
    JSONW_PUSH_ARRAY(io);
    for (int32_t i = 0; i < M_MAX_WEATHER; i++) {
        const M_SNOWFLAKE *const snow = &m_Snowflakes[i];
        if (snow->pos.x == 0) {
            continue;
        }

        JSONW_PUSH_OBJECT(io);
        JSONW_WRITE(io, "pos", snow->pos);
        JSONW_WRITE(io, "vel", snow->vel);
        JSONW_WRITE(io, "life", snow->life);
        JSONW_WRITE(io, "stopped", snow->stopped);
        JSONW_POP_AND_APPEND(io);
    }
    JSONW_POP_AND_SET_NZ(io, "snow");
}

static void M_Save(JSON_WRITE_IO *const io)
{
    JSONW_WRITE(io, "severity", m_Severity);

    // Particles of the inactive type are neither updated nor drawn.
    if (m_WeatherType == WEATHER_RAIN) {
        M_SaveRain(io);
    } else if (m_WeatherType == WEATHER_SNOW) {
        M_SaveSnow(io);
    }
}

static RESULT M_LoadVelocity(JSON_READ_IO *const io, XYZ_32 *const vel)
{
    if (JSON_ReadIO_HasKey(io, "vel")) {
        return JSON_READ(io, "vel", vel);
    }
    MUST(JSON_READ(io, "xv", &vel->x));
    MUST(JSON_READ(io, "yv", &vel->y));
    MUST(JSON_READ(io, "zv", &vel->z));
    return OK;
}

static RESULT M_LoadRain(JSON_READ_IO *const io)
{
    const int32_t count = JSON_ARRAY_LEN(io);
    for (int32_t i = 0; i < count; i++) {
        if (i >= M_MAX_RAIN) {
            LOG_WARNING(
                "Malformed save: too many raindrops. Extra raindrops will be "
                "ignored.");
            break;
        }

        M_RAINDROP *const drop = &m_Raindrops[i];
        MUST(JSON_PUSH_INDEX(io, i));
        MUST(JSON_READ(io, "pos", &drop->pos));
        MUST(M_LoadVelocity(io, &drop->vel));
        MUST(JSON_READ(io, "life", &drop->life));
        MUST(JSON_POP(io));
        drop->prev_pos = drop->pos;
        drop->prev_yv = drop->vel.y;
    }
    return OK;
}

static RESULT M_LoadSnow(JSON_READ_IO *const io)
{
    const int32_t count = JSON_ARRAY_LEN(io);
    for (int32_t i = 0; i < count; i++) {
        if (i >= M_MAX_WEATHER) {
            LOG_WARNING(
                "Malformed save: too many snowflakes. Extra snowflakes will "
                "be ignored.");
            break;
        }

        M_SNOWFLAKE *const snow = &m_Snowflakes[i];
        MUST(JSON_PUSH_INDEX(io, i));
        MUST(JSON_READ(io, "pos", &snow->pos));
        MUST(M_LoadVelocity(io, &snow->vel));
        MUST(JSON_READ(io, "life", &snow->life));
        MUST(JSON_READ(io, "stopped", &snow->stopped));
        MUST(JSON_POP(io));
        snow->prev_pos = snow->pos;
        snow->prev_yv = snow->vel.y;
        snow->prev_life = snow->life;
    }
    return OK;
}

static RESULT M_Load(JSON_READ_IO *const io)
{
    float severity = 1.0f;
    MUST(JSON_READ_D(io, "severity", &severity, 1.0f));
    FX_Weather_SetSeverity(severity);

    if (JSON_ReadIO_HasKey(io, "rain")) {
        MUST(JSON_PUSH(io, "rain"));
        MUST(M_LoadRain(io));
        MUST(JSON_POP(io));
    }
    if (JSON_ReadIO_HasKey(io, "snow")) {
        MUST(JSON_PUSH(io, "snow"));
        MUST(M_LoadSnow(io));
        MUST(JSON_POP(io));
    }
    return OK;
}

static void M_Control(void)
{
    if (!g_Config.visuals.enable_weather) {
        return;
    }
    M_UpdateSplashes();
    const WEATHER_TYPE weather_type = m_WeatherType;
    if (weather_type == WEATHER_RAIN) {
        M_UpdateRain();
    } else if (weather_type == WEATHER_SNOW) {
        M_UpdateSnow();
    }
}

static void M_Draw(void)
{
    if (!g_Config.visuals.enable_weather) {
        return;
    }
    M_DrawSplashes();
    switch (m_WeatherType) {
    case WEATHER_RAIN:
        M_DrawRain();
        break;
    case WEATHER_SNOW:
        M_DrawSnow();
        break;
    default:
        break;
    }
}

static void M_Reset(void)
{
    M_ClearWeather();
    m_Severity = 1.0f;
}

WEATHER_TYPE FX_Weather_GetWeather(void)
{
    return m_WeatherType;
}

void FX_Weather_SetWeather(const WEATHER_TYPE weather_type)
{
    m_WeatherType = weather_type;
}

float FX_Weather_GetSeverity(void)
{
    return m_Severity;
}

void FX_Weather_SetSeverity(const float severity)
{
    m_Severity = severity;
    CLAMP(m_Severity, 0.0f, (float)WEATHER_SEVERITY_MAX);
}

void FX_Weather_StrikeLightning(void)
{
    Output_Sky_StrikeLightning();
}

static const FX_MODULE m_Module = {
    .control_func = M_Control,
    .draw_func = M_Draw,
    .reset_func = M_Reset,
    .save_key = "weather",
    .save_func = M_Save,
    .load_func = M_Load,
};

REGISTER_FX(m_Module)

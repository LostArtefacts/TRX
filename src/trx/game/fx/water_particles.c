#include <trx/game/fx/water_particles.h>

#include <trx/config.h>
#include <trx/core/json/util/read_io.h>
#include <trx/core/json/util/write_io.h>
#include <trx/core/math.h>
#include <trx/core/utils.h>
#include <trx/game/camera/vars.h>
#include <trx/game/fx/common.h>
#include <trx/game/game_flow/common.h>
#include <trx/game/interpolation.h>
#include <trx/game/objects.h>
#include <trx/game/output/const.h>
#include <trx/game/output/sources/poly_fx.h>
#include <trx/game/output/state.h>
#include <trx/game/output/vars.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/version.h>

#include <string.h>

#define M_MAX_WATER_PARTICLES 256
#define M_MAX_WATER_PARTICLES_ALIVE 16
#define M_SPAWN_DIST_MASK 0xFFF
#define M_SPAWN_ANGLE_MASK 0x1FFE
#define M_SPAWN_Y_MASK 0x7FF
#define M_BASE_Y_OFF (-1024)
#define M_SMALL_SIZE 6.0f
#define M_MAX_SIZE 12.0f
#define M_SIZE_DIV 3.0f

typedef struct {
    XYZ_32 pos;
    XYZ_32 prev_pos;
    uint8_t life;
    XYZ_32 vel;
} M_WATER_PARTICLE;

static M_WATER_PARTICLE m_WaterParticles[M_MAX_WATER_PARTICLES];

static bool M_IsEnabled(void)
{
    if (!g_Config.visuals.enable_weather) {
        return false;
    }

    if (g_TRVersion == 4) {
        return true;
    }

    const GF_LEVEL *const level = GF_GetCurrentLevel();
    return level != nullptr && level->water_particles;
}

static void M_Clear(void)
{
    memset(m_WaterParticles, 0, sizeof(m_WaterParticles));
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

static void M_Spawn(M_WATER_PARTICLE *const particle)
{
    const int32_t dist = Random_GetDraw() & M_SPAWN_DIST_MASK;
    const int32_t angle = (Random_GetDraw() & M_SPAWN_ANGLE_MASK) * 8;
    particle->pos = XYZ_32_OffsetYaw(g_Camera.pos.pos, angle, dist);
    particle->pos.y += (Random_GetDraw() & M_SPAWN_Y_MASK) + M_BASE_Y_OFF;

    int16_t room_num = NO_ROOM;
    Room_GetOutsideStatusUntracked(particle->pos, &room_num, nullptr);
    if (room_num == NO_ROOM || !Room_Get(room_num)->flags.underwater) {
        particle->pos.x = 0;
        return;
    }

    particle->life = (uint8_t)((Random_GetDraw() & 7) + 16);
    particle->vel.x = Random_GetDraw() & 3;
    if (particle->vel.x == 2) {
        particle->vel.x = -1;
    }

    particle->vel.y = ((Random_GetDraw() & 7) + 8) << 3;
    particle->vel.z = Random_GetDraw() & 3;
    if (particle->vel.z == 2) {
        particle->vel.z = -1;
    }

    particle->prev_pos = particle->pos;
}

static void M_Reset(void)
{
    M_Clear();
}

static void M_Control(void)
{
    if (!M_IsEnabled()) {
        M_Clear();
        return;
    }

    int32_t num_alive = 0;
    for (int32_t i = 0; i < M_MAX_WATER_PARTICLES; i++) {
        M_WATER_PARTICLE *const particle = &m_WaterParticles[i];

        if (particle->pos.x == 0 && num_alive < M_MAX_WATER_PARTICLES_ALIVE) {
            num_alive++;
            M_Spawn(particle);
        }

        if (particle->pos.x == 0) {
            continue;
        }

        particle->prev_pos = particle->pos;
        particle->pos.x += particle->vel.x;
        particle->pos.y += (particle->vel.y & 0xF8) >> 6;
        particle->pos.z += particle->vel.z;

        if (particle->life == 0) {
            particle->pos.x = 0;
            continue;
        }

        particle->life--;
        if ((particle->vel.y & 7) != 7) {
            particle->vel.y++;
        }
    }
}

static void M_Draw(void)
{
    if (!M_IsEnabled()) {
        return;
    }

    const int32_t sprite_idx = Sparks_GetSpriteIndex(SPARK_TYPE_PARTICLE);
    if (sprite_idx == NO_ITEM) {
        return;
    }

    const int32_t atlas_idx = Output_Textures_GetSpriteUVWIndex(sprite_idx, 0);
    const OUTPUT_TEXTURE_SIZE atlas_size =
        Output_Textures_GetAtlasSize(atlas_idx / 4);
    const OUTPUT_TEXTURE_SIZE tri_size[3] = { atlas_size, atlas_size,
                                              atlas_size };
    const OUTPUT_UVW tri_uvw[3] = {
        Output_Textures_GetUVW(
            Output_Textures_GetSpriteUVWIndex(sprite_idx, 1)),
        Output_Textures_GetUVW(
            Output_Textures_GetSpriteUVWIndex(sprite_idx, 2)),
        Output_Textures_GetUVW(
            Output_Textures_GetSpriteUVWIndex(sprite_idx, 3)),
    };

    const double ratio = Interpolation_GetWorldRate();
    const bool do_interp =
        Interpolation_IsActive() && ratio > 0.0 && ratio < 1.0;

    for (int32_t i = 0; i < M_MAX_WATER_PARTICLES; i++) {
        M_WATER_PARTICLE *const particle = &m_WaterParticles[i];
        if (particle->pos.x == 0) {
            continue;
        }

        const XYZ_32 center = do_interp
            ? (XYZ_32) {
                  .x = (int32_t)LERP(
                      particle->prev_pos.x, particle->pos.x, ratio),
                  .y = (int32_t)LERP(
                      particle->prev_pos.y, particle->pos.y, ratio),
                  .z = (int32_t)LERP(
                      particle->prev_pos.z, particle->pos.z, ratio),
              }
            : particle->pos;

        const int64_t zv = M_GetViewDepth(center);
        const int64_t near_z = Output_GetNearZ();
        const int64_t far_z = Output_GetFarZ();
        const int32_t vpos_z = (int32_t)(zv >> W2V_SHIFT);

        if (vpos_z < 128) {
            if (particle->life > 16) {
                particle->life = 16;
            }
            continue;
        }

        if (zv <= near_z || zv >= far_z) {
            continue;
        }

        // The original sizes the speck in the screen pixels of its reference
        // viewport, so the clamp is applied there and the result taken back
        // into world units - a size in pixels of the rasterized picture would
        // follow the resolution and the supersampling factor.
        float size = (float)((REF_PERSP * (particle->vel.y >> 3)) / vpos_z);
        if (size < 1.0f) {
            size = M_SMALL_SIZE;
        } else {
            CLAMPG(size, M_MAX_SIZE);
        }
        size = (size * vpos_z) / (REF_PERSP * M_SIZE_DIV);

        uint32_t c;
        if ((particle->vel.y & 7) < 7) {
            c = (uint32_t)(particle->vel.y & 7) << (g_TRVersion == 4 ? 3 : 2);
        } else if (particle->life > 18) {
            c = g_TRVersion == 4 ? 64 : 60;
        } else {
            c = particle->life << 2;
        }
        CLAMPG(c, 255);

        const RGBA_8888 color = { c, c, c, 255 };
        const RGBA_8888 colors[3] = { color, color, color };
        const XYZ_32 world_pos[3] = { center, center, center };
        const float disp[3][2] = {
            { size, -2.0f * size },
            { size, size },
            { -2.0f * size, size },
        };

        OutputSource_PolyFX_StageTriExtUV(
            world_pos, tri_uvw, tri_size, disp, colors,
            VERT_NO_LIGHTING | VERT_NO_WIBBLE | VERT_BILLBOARD
                | VERT_ABS_SPRITE,
            DRAW_BLEND_ADD);
    }
}

static void M_Save(JSON_WRITE_IO *const io)
{
    JSONW_PUSH_ARRAY(io);
    for (int32_t i = 0; i < M_MAX_WATER_PARTICLES; i++) {
        const M_WATER_PARTICLE *const particle = &m_WaterParticles[i];
        if (particle->life == 0) {
            continue;
        }
        JSONW_PUSH_OBJECT(io);
        JSONW_WRITE(io, "pos", particle->pos);
        JSONW_WRITE(io, "life", particle->life);
        JSONW_WRITE(io, "vel", particle->vel);
        JSONW_POP_AND_APPEND(io);
    }
    JSONW_POP_AND_SET_NZ(io, "particles");
}

static RESULT M_Load(JSON_READ_IO *const io)
{
    if (!JSON_ReadIO_HasKey(io, "particles")) {
        return OK;
    }
    MUST(JSON_PUSH(io, "particles"));

    const int32_t count = JSON_ARRAY_LEN(io);
    for (int32_t i = 0; i < count; i++) {
        if (i >= M_MAX_WATER_PARTICLES) {
            LOG_WARNING(
                "Malformed save: too many water particles. Extra particles "
                "will be ignored.");
            break;
        }

        M_WATER_PARTICLE *const particle = &m_WaterParticles[i];
        MUST(JSON_PUSH_INDEX(io, i));
        MUST(JSON_READ(io, "pos", &particle->pos));
        MUST(JSON_READ(io, "life", &particle->life));
        MUST(JSON_READ(io, "vel", &particle->vel));
        MUST(JSON_POP(io));
        particle->prev_pos = particle->pos;
    }

    MUST(JSON_POP(io));
    return OK;
}

static const FX_MODULE m_Module = {
    .control_func = M_Control,
    .draw_func = M_Draw,
    .reset_func = M_Reset,
    .save_key = "water_particles",
    .save_func = M_Save,
    .load_func = M_Load,
};

void FX_WaterParticles_ProbeRemoteTriggers(void)
{
    for (int32_t i = 0; i < M_MAX_WATER_PARTICLES_ALIVE; i++) {
        const int32_t dist = Random_GetDraw() & M_SPAWN_DIST_MASK;
        const int32_t angle = (Random_GetDraw() & M_SPAWN_ANGLE_MASK) * 8;
        XYZ_32 pos = XYZ_32_OffsetYaw(g_Camera.pos.pos, angle, dist);
        pos.y += (Random_GetDraw() & M_SPAWN_Y_MASK) + M_BASE_Y_OFF;
        Room_GetOutsideStatus(pos, nullptr, nullptr);
    }
}

REGISTER_FX(m_Module)

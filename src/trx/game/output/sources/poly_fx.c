#include <trx/game/output/sources/poly_fx.h>

#include <trx/config.h>
#include <trx/core/math/geom.h>
#include <trx/core/utils.h>
#include <trx/core/vector.h>
#include <trx/debug.h>
#include <trx/game/camera.h>
#include <trx/game/effects.h>
#include <trx/game/interpolation.h>
#include <trx/game/items.h>
#include <trx/game/output.h>
#include <trx/game/output/const.h>
#include <trx/game/output/lights/priv.h>
#include <trx/game/output/scene_compositor.h>
#include <trx/game/output/shaders/mesh.h>
#include <trx/game/output/textures.h>
#include <trx/game/output/utils.h>
#include <trx/game/sparks.h>
#include <trx/gl/fbo.h>
#include <trx/gl/renderer.h>
#include <trx/gl/utils.h>
#include <trx/version.h>

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

// The smallest size a blood drop shrinks to as it falls, in the size units of
// the spark. It matches the smallest size a TR4 drop spawns at.
#define M_BLOOD_MIN_SIZE 8
#define M_SOFT_DEPTH_FADE 256.0f

typedef struct {
    XYZW_F pos;
    XYZW_F normal;
    OUTPUT_UVW uvw;
    OUTPUT_TEXTURE_SIZE texture_size;
    float trapezoid_ratio[2];
    OUTPUT_USHORT flags;
    RGBA_8888 color;
    float shade;
} M_VERTEX;

typedef struct {
    int32_t sprite_idx;
    bool use_custom_uv;
    bool use_own_light;
    uint8_t corner_count;
    float z_depth_adjust;
    float soft_depth;
    float shade;
    RGBA_F tint;
    XYZ_32 world_pos[4];
    OUTPUT_UVW uvw[4];
    OUTPUT_TEXTURE_SIZE texture_size[4];
    float disp[4][2];
    RGBA_8888 color[4];
    uint16_t flags;
    OUTPUT_LIGHT_INFO light_info;
} M_PRIM;

typedef struct {
    int32_t sort_key;
    const M_PRIM *prim;
} M_PRIM_SORT;

typedef struct {
    SCENE_SOURCE source;
    OUTPUT_MESH_SHADER *shader;
    VECTOR *scheduled_transparent; // M_PRIM
    VECTOR *scheduled_blend_add; // M_PRIM
    VECTOR *scheduled_blend_sub; // M_PRIM
    VECTOR *sorted; // M_PRIM_SORT
    VECTOR *vertices; // M_VERTEX
    GLuint vao;
    GLuint vbo;
    // Scene-resolution buffer the blend passes accumulate in while the scene
    // is supersampled, so a prim close to the camera does not cover the
    // supersampled pixel count many times over.
    TRX_GL_FBO fx_fbo;
    OUTPUT_SHADER *fx_blit_shader;
    GLuint fx_blit_vao;
    bool fx_depth_stale;
    // Copy of the scene depth that soft prims fade against.
    GLuint soft_depth_fbo;
    GLuint soft_depth_texture;
    int32_t soft_depth_width;
    int32_t soft_depth_height;
    bool soft_depth_stale;
    // The size of the framebuffer that the pass in progress draws to.
    int32_t target_width;
    int32_t target_height;
} M_PRIV;

static M_PRIV m_Priv;

static int M_ComparePrimDepth(const void *const a, const void *const b)
{
    const M_PRIM_SORT *const prim_a = a;
    const M_PRIM_SORT *const prim_b = b;
    if (prim_b->sort_key == prim_a->sort_key) {
        return (prim_b->prim > prim_a->prim) - (prim_b->prim < prim_a->prim);
    }
    return prim_b->sort_key - prim_a->sort_key;
}

static int32_t M_GetViewDepth(const XYZ_32 pos)
{
    // clang-format off
    return
        g_ViewMatrix._20 * pos.x +
        g_ViewMatrix._21 * pos.y +
        g_ViewMatrix._22 * pos.z +
        g_ViewMatrix._23;
    // clang-format on
}

static XYZ_32 M_GetSparkRenderPos(const SPARK *const spark, const float ratio)
{
    const bool use_current_state =
        (int32_t)spark->s_life - (int32_t)spark->life <= 1;
    if (use_current_state) {
        return Sparks_GetWorldPos(spark);
    }

    const XYZ_32 local_pos = {
        .x = (int32_t)LERP(spark->prev_pos.x, spark->pos.x, ratio),
        .y = (int32_t)LERP(spark->prev_pos.y, spark->pos.y, ratio),
        .z = (int32_t)LERP(spark->prev_pos.z, spark->pos.z, ratio),
    };

    XYZ_32 node_pos;
    if (Sparks_GetDrawnNodePos(spark, &node_pos)) {
        return XYZ_32_Add(node_pos, local_pos);
    }

    if ((spark->flags & SPARK_F_ATTACHED_NODE) != 0U) {
        const XYZ_32 current_pos = Sparks_GetWorldPos(spark);
        return (XYZ_32) {
            .x = (int32_t)LERP(spark->prev_world_pos.x, current_pos.x, ratio),
            .y = (int32_t)LERP(spark->prev_world_pos.y, current_pos.y, ratio),
            .z = (int32_t)LERP(spark->prev_world_pos.z, current_pos.z, ratio),
        };
    }

    if ((spark->flags & SPARK_F_FX) != 0U) {
        const EFFECT *const effect = Effect_Get(spark->effect_num);
        if ((spark->flags & SPARK_F_ATTACHED_POS) != 0U) {
            return effect->interp.result.pos;
        }
        return (XYZ_32) {
            .x = effect->interp.result.pos.x + local_pos.x,
            .y = effect->interp.result.pos.y + local_pos.y,
            .z = effect->interp.result.pos.z + local_pos.z,
        };
    }

    if ((spark->flags & SPARK_F_ITEM) != 0U) {
        const ITEM *const item = Item_Get(spark->item_num);
        if ((spark->flags & SPARK_F_ATTACHED_POS) != 0U) {
            return item->interp.result.pos;
        }
        return (XYZ_32) {
            .x = item->interp.result.pos.x + local_pos.x,
            .y = item->interp.result.pos.y + local_pos.y,
            .z = item->interp.result.pos.z + local_pos.z,
        };
    }

    return local_pos;
}

static XYZ_32 M_GetPrimCentroid(const M_PRIM *const prim)
{
    XYZ_32 centroid = { 0, 0, 0 };
    for (uint8_t i = 0; i < prim->corner_count; i++) {
        centroid.x += prim->world_pos[i].x;
        centroid.y += prim->world_pos[i].y;
        centroid.z += prim->world_pos[i].z;
    }
    centroid.x /= (int32_t)prim->corner_count;
    centroid.y /= (int32_t)prim->corner_count;
    centroid.z /= (int32_t)prim->corner_count;
    return centroid;
}

static VECTOR *M_GetScheduledVectorForPass(
    M_PRIV *const p, const SCENE_PASS pass)
{
    if (pass == SCENE_PASS_BLEND_ADD) {
        return p->scheduled_blend_add;
    }
    if (pass == SCENE_PASS_BLEND_SUB) {
        return p->scheduled_blend_sub;
    }
    return p->scheduled_transparent;
}

static void M_SortPrims(M_PRIV *const p, const SCENE_PASS pass)
{
    Vector_Clear(p->sorted);

    const VECTOR *const prims = M_GetScheduledVectorForPass(p, pass);
    for (int32_t i = 0; i < prims->count; i++) {
        const M_PRIM *const prim = Vector_Get(prims, i);
        const XYZ_32 centroid = M_GetPrimCentroid(prim);
        const M_PRIM_SORT sort = {
            .sort_key = M_GetViewDepth(centroid),
            .prim = prim,
        };
        Vector_Add(p->sorted, &sort);
    }

    if (p->sorted->count > 1) {
        qsort(
            Vector_GetData(p->sorted), p->sorted->count, sizeof(M_PRIM_SORT),
            M_ComparePrimDepth);
    }
}

static void M_EmitPrimVertices(M_PRIV *const p, const M_PRIM *const prim)
{
    const uint16_t flags = prim->flags;
    const uint8_t corner_count = prim->corner_count;

    const int32_t sprite_corner_map_quad[4] = { 0, 1, 2, 3 };
    const int32_t sprite_corner_map_tri[3] = { 0, 1, 3 };
    const int32_t *sprite_corner_map = sprite_corner_map_quad;
    if (corner_count == 3U) {
        sprite_corner_map = sprite_corner_map_tri;
    }

    OUTPUT_UVW uvw[4];
    OUTPUT_TEXTURE_SIZE texture_size[4];
    for (uint8_t i = 0; i < corner_count; i++) {
        if (prim->use_custom_uv) {
            uvw[i] = prim->uvw[i];
            texture_size[i] = prim->texture_size[i];
        } else if (prim->sprite_idx >= 0) {
            const int32_t sprite_corner = sprite_corner_map[i];
            const int32_t uvw_idx = Output_Textures_GetSpriteUVWIndex(
                prim->sprite_idx, (int16_t)sprite_corner);
            uvw[i] = Output_Textures_GetUVW(uvw_idx);
            texture_size[i] = Output_Textures_GetAtlasSize(uvw_idx / 4);
        } else {
            uvw[i] = (OUTPUT_UVW) { 0.0f, 0.0f, 0.0f };
            texture_size[i] = (OUTPUT_TEXTURE_SIZE) { 0.0f, 0.0f, 0.0f, 0.0f };
        }
    }

    const int32_t idx_quad[2][OUTPUT_QUAD_VERTICES] = {
        { 0, 1, 2, 0, 2, 3 }, // front
        { 0, 2, 1, 0, 3, 2 }, // back
    };
    const int32_t idx_tri[2][3] = {
        { 0, 1, 2 }, // front
        { 0, 2, 1 }, // back
    };

    const int32_t *idx = (const int32_t *)idx_quad;
    int32_t vertex_count = OUTPUT_QUAD_VERTICES;
    if (corner_count == 3U) {
        idx = (const int32_t *)idx_tri;
        vertex_count = 3;
    }

    for (int32_t side = 0; side < 2; side++) {
        for (int32_t i = 0; i < vertex_count; i++) {
            const int32_t corner = idx[side * vertex_count + i];
            const int32_t uv_idx = corner;
            const M_VERTEX v = {
                .pos = {
                    .x = (float)prim->world_pos[corner].x,
                    .y = (float)prim->world_pos[corner].y,
                    .z = (float)prim->world_pos[corner].z,
                    .w = prim->z_depth_adjust,
                },
                .normal = {
                    .x = prim->disp[corner][0],
                    .y = prim->disp[corner][1],
                    .z = 0.0f,
                    .w = 0.0f,
                },
                .uvw = uvw[uv_idx],
                .texture_size = texture_size[uv_idx],
                .trapezoid_ratio = { 1.0f, 1.0f },
                .flags = flags,
                .color = prim->color[corner],
                .shade = prim->shade,
            };
            Vector_Add(p->vertices, &v);
        }
    }
}

static void M_UploadPrimLight(const M_PRIM *const prim)
{
    if (prim->use_own_light) {
        Output_Lights_UploadOwnLight(&prim->light_info);
    }
}

static bool M_HasMatchingLightState(
    const M_PRIM *const prim_1, const M_PRIM *const prim_2)
{
    if (prim_1->use_own_light != prim_2->use_own_light) {
        return false;
    }
    if (!prim_1->use_own_light) {
        return true;
    }

    return memcmp(
               &prim_1->light_info, &prim_2->light_info,
               sizeof(prim_1->light_info))
        == 0;
}

static bool M_HasMatchingTintState(
    const M_PRIM *const prim_1, const M_PRIM *const prim_2)
{
    return prim_1->tint.r == prim_2->tint.r && prim_1->tint.g == prim_2->tint.g
        && prim_1->tint.b == prim_2->tint.b && prim_1->tint.a == prim_2->tint.a;
}

static bool M_HasMatchingRenderState(
    const M_PRIM *const prim_1, const M_PRIM *const prim_2)
{
    return M_HasMatchingLightState(prim_1, prim_2)
        && M_HasMatchingTintState(prim_1, prim_2)
        && prim_1->soft_depth == prim_2->soft_depth;
}

static void M_DrawVertices(M_PRIV *const p, const M_PRIM *const prim)
{
    M_UploadPrimLight(prim);

    glBindVertexArray(p->vao);
    glBindBuffer(GL_ARRAY_BUFFER, p->vbo);

    TRX_GL_TRACK_DATA(
        glBufferData, GL_ARRAY_BUFFER, p->vertices->count * sizeof(M_VERTEX),
        Vector_GetData(p->vertices), GL_DYNAMIC_DRAW);

    Output_MeshShader_UploadTint(p->shader, prim->tint);
    Output_MeshShader_UploadSoftDepth(
        p->shader, prim->soft_depth, p->target_width, p->target_height);
    Output_MeshShader_UploadWaterEffect(p->shader, 0);
    Output_MeshShader_UploadWibbleEffect(p->shader, false);
    Output_MeshShader_UploadModelMatrix(p->shader, &g_IDMatrix);
    glDrawArrays(GL_TRIANGLES, 0, p->vertices->count);
    if (prim->soft_depth > 0.0f) {
        Output_MeshShader_UploadSoftDepth(
            p->shader, 0.0f, p->target_width, p->target_height);
    }
    TRX_GL_CheckError();
}

// Finds the part of the game viewport that the soft prims of the frame can
// cover, in pixels, and returns false where that is nothing on screen.
static bool M_GetSoftArea(const M_PRIV *const p, VIEWPORT_RECT *const out)
{
    const VIEWPORT_RECT game = Viewport_GetRect(VIEWPORT_GAME);
    GLfloat proj[4][4];
    Output_GetPerspProjectionMatrix(proj);

    float min_x = 1e9f;
    float max_x = -1e9f;
    float min_y = 1e9f;
    float max_y = -1e9f;
    const float near = (float)Output_GetNearZ() / (float)(1 << W2V_SHIFT);
    bool is_any = false;
    VECTOR *const lists[] = { p->scheduled_transparent, p->scheduled_blend_add,
                              p->scheduled_blend_sub };
    for (int32_t l = 0; l < 3; l++) {
        for (int32_t i = 0; i < lists[l]->count; i++) {
            const M_PRIM *const prim = Vector_Get(lists[l], i);
            if (prim->soft_depth <= 0.0f) {
                continue;
            }
            const bool is_billboard = (prim->flags & VERT_BILLBOARD) != 0;
            for (int32_t j = 0; j < prim->corner_count; j++) {
                const XYZ_32 pos = prim->world_pos[j];
                // The view matrix is scaled by 1 << W2V_SHIFT.
                const float scale = 1.0f / (float)(1 << W2V_SHIFT);
                float x = scale
                    * (g_ViewMatrix._00 * pos.x + g_ViewMatrix._01 * pos.y
                       + g_ViewMatrix._02 * pos.z + g_ViewMatrix._03);
                float y = scale
                    * (g_ViewMatrix._10 * pos.x + g_ViewMatrix._11 * pos.y
                       + g_ViewMatrix._12 * pos.z + g_ViewMatrix._13);
                const float z = scale
                    * (g_ViewMatrix._20 * pos.x + g_ViewMatrix._21 * pos.y
                       + g_ViewMatrix._22 * pos.z + g_ViewMatrix._23);
                if (is_billboard) {
                    x += prim->disp[j][0];
                    y += prim->disp[j][1];
                }
                // A quad that crosses the near plane is clipped, so its
                // projected corners no longer bound what is drawn.
                if (z <= near) {
                    *out = game;
                    return true;
                }
                const float nx = proj[0][0] * x / z;
                const float ny = proj[1][1] * y / z;
                min_x = MIN(min_x, nx);
                max_x = MAX(max_x, nx);
                min_y = MIN(min_y, ny);
                max_y = MAX(max_y, ny);
                is_any = true;
            }
        }
    }
    if (!is_any || max_x < -1.0f || min_x > 1.0f || max_y < -1.0f
        || min_y > 1.0f) {
        return false;
    }

    const float pad = 0.1f;
    const int32_t x0 =
        (int32_t)floorf((MAX(min_x - pad, -1.0f) * 0.5f + 0.5f) * game.width);
    const int32_t x1 =
        (int32_t)ceilf((MIN(max_x + pad, 1.0f) * 0.5f + 0.5f) * game.width);
    const int32_t y0 =
        (int32_t)floorf((MAX(min_y - pad, -1.0f) * 0.5f + 0.5f) * game.height);
    const int32_t y1 =
        (int32_t)ceilf((MIN(max_y + pad, 1.0f) * 0.5f + 0.5f) * game.height);
    *out = (VIEWPORT_RECT) {
        .x = x0, .y = y0, .width = x1 - x0, .height = y1 - y0
    };
    return out->width > 0 && out->height > 0;
}

// Copies the scene depth into a texture that the fragment shader can sample,
// since the depth buffer cannot be read while it is bound for depth testing.
static void M_CopySceneDepth(M_PRIV *const p, const VIEWPORT_RECT area)
{
    const VIEWPORT_RECT game = Viewport_GetRect(VIEWPORT_GAME);
    if (p->soft_depth_fbo == 0) {
        glGenTextures(1, &p->soft_depth_texture);
        glGenFramebuffers(1, &p->soft_depth_fbo);
    }
    if (p->soft_depth_width != game.width
        || p->soft_depth_height != game.height) {
        glActiveTexture(Output_MeshShader_GetSoftDepthUnit());
        glBindTexture(GL_TEXTURE_2D, p->soft_depth_texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(
            GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, game.width, game.height, 0,
            GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, nullptr);
        glActiveTexture(GL_TEXTURE0);
        glBindFramebuffer(GL_FRAMEBUFFER, p->soft_depth_fbo);
        glFramebufferTexture2D(
            GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D,
            p->soft_depth_texture, 0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        p->soft_depth_width = game.width;
        p->soft_depth_height = game.height;
    }

    glBindFramebuffer(GL_READ_FRAMEBUFFER, TRX_GL_Renderer_GetGeometryFboId());
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, p->soft_depth_fbo);
    glBlitFramebuffer(
        area.x, area.y, area.x + area.width, area.y + area.height, area.x,
        area.y, area.x + area.width, area.y + area.height, GL_DEPTH_BUFFER_BIT,
        GL_NEAREST);
    TRX_GL_Renderer_BindGeometryFbo();

    glActiveTexture(Output_MeshShader_GetSoftDepthUnit());
    glBindTexture(GL_TEXTURE_2D, p->soft_depth_texture);
    glActiveTexture(GL_TEXTURE0);
    p->soft_depth_stale = false;
    TRX_GL_CheckError();
}

static bool M_UsesFxBuffer(const M_PRIV *const p)
{
    return p->fx_blit_shader != nullptr && Viewport_GetSupersamplingFactor() > 1
        && !g_Config.rendering.enable_wireframe;
}

// Redirects rendering into the FX buffer, with the geometry depth brought
// down to its resolution so occlusion still applies. The buffer starts white
// for a multiplying subtractive pass and black otherwise. With the pass blend
// functions left in place, it accumulates the product of the subtractive
// prims, or the sum of the additive ones, which is what the pass would have
// multiplied into or added onto the scene. Under PlayStation blending the
// subtractive prims are summed as well, and the sum is subtracted from the
// scene.
static void M_BeginFxBuffer(M_PRIV *const p, const SCENE_PASS pass)
{
    const VIEWPORT_RECT scene = Viewport_GetRect(VIEWPORT_SCENE);
    if (p->fx_fbo.fbo == 0) {
        TRX_GL_FBO_Init(
            &p->fx_fbo, scene.width, scene.height, 1, GL_RGBA8, GL_RGBA, true);
    } else {
        TRX_GL_FBO_ResizeIfNeeded(&p->fx_fbo, scene.width, scene.height, 1);
    }

    if (p->fx_depth_stale) {
        const VIEWPORT_RECT game = Viewport_GetRect(VIEWPORT_GAME);
        glBindFramebuffer(
            GL_READ_FRAMEBUFFER, TRX_GL_Renderer_GetGeometryFboId());
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, p->fx_fbo.fbo);
        glBlitFramebuffer(
            0, 0, game.width, game.height, 0, 0, scene.width, scene.height,
            GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        p->fx_depth_stale = false;
    }

    TRX_GL_FBO_Bind(&p->fx_fbo);
    glViewport(0, 0, scene.width, scene.height);
    const bool ps1_blending = g_Config.rendering.enable_ps1_blending;
    if (pass == SCENE_PASS_BLEND_SUB && !ps1_blending) {
        glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    } else {
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    }
    glClear(GL_COLOR_BUFFER_BIT);
    if (pass == SCENE_PASS_BLEND_SUB && ps1_blending) {
        glBlendEquation(GL_FUNC_ADD);
        glBlendFunc(GL_ONE, GL_ONE);
    }
    TRX_GL_CheckError();
}

// Folds the FX buffer back onto the scene as one full-screen quad, then
// restores the pass state for the sources that render after this one.
static void M_EndFxBuffer(M_PRIV *const p, const SCENE_PASS pass)
{
    TRX_GL_Renderer_BindGeometryFbo();
    TRX_GL_Context_SwitchToViewport(VIEWPORT_GAME);

    GLint prev_active_texture = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active_texture);
    glActiveTexture(GL_TEXTURE0);
    GLint prev_sampler = 0;
    glGetIntegerv(GL_SAMPLER_BINDING, &prev_sampler);
    glBindSampler(0, 0);
    glBindTexture(GL_TEXTURE_2D, p->fx_fbo.texture.id);

    Output_Shader_Bind(p->fx_blit_shader);
    glBindVertexArray(p->fx_blit_vao);
    glDisable(GL_DEPTH_TEST);
    if (pass == SCENE_PASS_BLEND_SUB
        && g_Config.rendering.enable_ps1_blending) {
        glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
        glBlendFunc(GL_ONE, GL_ONE);
    } else if (pass == SCENE_PASS_BLEND_SUB) {
        glBlendFunc(GL_ZERO, GL_SRC_COLOR);
    } else {
        glBlendFunc(GL_ONE, GL_ONE);
    }
    glDrawArrays(GL_TRIANGLES, 0, 3);

    if (pass == SCENE_PASS_BLEND_SUB) {
        SceneCompositor_SetSubtractiveBlend();
    } else {
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    }
    glEnable(GL_DEPTH_TEST);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindSampler(0, (GLuint)prev_sampler);
    glActiveTexture((GLenum)prev_active_texture);
    Output_MeshShader_Bind(p->shader);
    TRX_GL_CheckError();
}

static void M_RenderBegin(const SCENE_SOURCE *const source)
{
    M_PRIV *const p = &m_Priv;
    p->fx_depth_stale = true;
    p->soft_depth_stale = true;
    Vector_Clear(p->scheduled_transparent);
    Vector_Clear(p->scheduled_blend_add);
    Vector_Clear(p->scheduled_blend_sub);
    Vector_Clear(p->vertices);
    Vector_Clear(p->sorted);
}

static void M_RenderPass(const SCENE_SOURCE *const source, SCENE_PASS pass)
{
    M_PRIV *const p = &m_Priv;
    if (pass != SCENE_PASS_OPAQUE && pass != SCENE_PASS_TRANSPARENT
        && pass != SCENE_PASS_BLEND_SUB && pass != SCENE_PASS_BLEND_ADD) {
        return;
    }

    if (pass == SCENE_PASS_OPAQUE) {
        pass = SCENE_PASS_TRANSPARENT;
    } else {
        Vector_Clear(p->vertices);
        Vector_Clear(p->sorted);
    }

    M_SortPrims(p, pass);

    if (p->soft_depth_stale) {
        VIEWPORT_RECT area;
        if (M_GetSoftArea(p, &area)) {
            M_CopySceneDepth(p, area);
        }
    }

    const bool use_fx_buffer =
        (pass == SCENE_PASS_BLEND_SUB || pass == SCENE_PASS_BLEND_ADD)
        && p->sorted->count > 0 && M_UsesFxBuffer(p);
    const VIEWPORT_RECT target_rect =
        Viewport_GetRect(use_fx_buffer ? VIEWPORT_SCENE : VIEWPORT_GAME);
    p->target_width = target_rect.width;
    p->target_height = target_rect.height;
    if (use_fx_buffer) {
        M_BeginFxBuffer(p, pass);
    }

    const M_PRIM *batch_prim = nullptr;
    for (int32_t i = 0; i < p->sorted->count; i++) {
        const M_PRIM_SORT *const sort = Vector_Get(p->sorted, i);
        if (batch_prim != nullptr
            && !M_HasMatchingRenderState(batch_prim, sort->prim)) {
            M_DrawVertices(p, batch_prim);
            Vector_Clear(p->vertices);
            batch_prim = nullptr;
        }

        if (batch_prim == nullptr) {
            batch_prim = sort->prim;
        }

        M_EmitPrimVertices(p, sort->prim);
    }

    if (batch_prim != nullptr) {
        M_DrawVertices(p, batch_prim);
    }

    if (use_fx_buffer) {
        M_EndFxBuffer(p, pass);
    }
}

static bool M_IsDirty(const SCENE_SOURCE *const source, const SCENE_PASS pass)
{
    const M_PRIV *const p = &m_Priv;
    if (pass == SCENE_PASS_TRANSPARENT || pass == SCENE_PASS_OPAQUE) {
        return p->scheduled_transparent->count > 0;
    }
    if (pass == SCENE_PASS_BLEND_SUB) {
        return p->scheduled_blend_sub->count > 0;
    }
    if (pass == SCENE_PASS_BLEND_ADD) {
        return p->scheduled_blend_add->count > 0;
    }
    return false;
}

static void M_StagePrim(
    const int32_t sprite_idx, const uint8_t corner_count,
    const XYZ_32 *const world_pos, const float (*disp)[2],
    const RGBA_8888 *const color, const uint16_t flags,
    const float z_depth_adjust, const float soft_depth, const float shade,
    const OUTPUT_LIGHT_INFO *const light_info, VECTOR *const target)
{
    M_PRIM prim;
    prim.sprite_idx = sprite_idx;
    prim.use_custom_uv = false;
    prim.use_own_light = light_info != nullptr;
    prim.corner_count = corner_count;
    prim.z_depth_adjust = z_depth_adjust;
    prim.soft_depth = soft_depth;
    prim.shade = shade;
    prim.tint = Output_GetTint();
    memset(prim.world_pos, 0, sizeof(prim.world_pos));
    memcpy(prim.world_pos, world_pos, sizeof(prim.world_pos[0]) * corner_count);
    memset(prim.uvw, 0, sizeof(prim.uvw));
    memset(prim.texture_size, 0, sizeof(prim.texture_size));
    if (disp != nullptr) {
        memset(prim.disp, 0, sizeof(prim.disp));
        memcpy(prim.disp, disp, sizeof(prim.disp[0]) * corner_count);
    } else {
        memset(prim.disp, 0, sizeof(prim.disp));
    }
    memset(prim.color, 0, sizeof(prim.color));
    memcpy(prim.color, color, sizeof(prim.color[0]) * corner_count);
    prim.flags = flags;
    // The OG draws additive polys with specular disabled (HWR_DrawSortList
    // drawtype 2); the flag tells the shader to drop the overbright excess,
    // as the mesh batcher does for its blend-add pass.
    if (target == m_Priv.scheduled_blend_add) {
        prim.flags |= VERT_ADDITIVE;
    }
    if (light_info != nullptr) {
        prim.light_info = *light_info;
    } else {
        prim.light_info = (OUTPUT_LIGHT_INFO) {};
    }
    Vector_Add(target, &prim);
}

static VECTOR *M_GetScheduledVectorForDrawType(
    M_PRIV *const p, const DRAW_TYPE draw_type)
{
    if (draw_type == DRAW_BLEND_ADD || draw_type == DRAW_REFLECTIVE_BLEND_ADD) {
        return p->scheduled_blend_add;
    }
    if (draw_type == DRAW_BLEND_SUB) {
        return p->scheduled_blend_sub;
    }
    return p->scheduled_transparent;
}

// Darkens a TR4 spark across the fog range, so that it is black where the
// fog ends, as the original game does.
static RGB_888 M_FadeSparkColor(const RGB_888 color, const int32_t depth)
{
    const int32_t fog_start = Output_GetFogStart();
    const int32_t fog_end = Output_GetFogEnd();
    if (fog_end <= fog_start || depth <= fog_start) {
        return color;
    }
    const int32_t keep = MAX(fog_end - depth, 0);
    const int32_t range = fog_end - fog_start;
    return (RGB_888) {
        .r = (uint8_t)(color.r * keep / range),
        .g = (uint8_t)(color.g * keep / range),
        .b = (uint8_t)(color.b * keep / range),
    };
}

static void M_StageQuadExtSoft(
    const int32_t sprite_idx, const XYZ_32 world_pos[4], const float disp[4][2],
    const RGBA_8888 color[4], const uint16_t flags, const float soft_depth,
    const DRAW_TYPE draw_type)
{
    M_PRIV *const p = &m_Priv;
    VECTOR *const target = M_GetScheduledVectorForDrawType(p, draw_type);
    M_StagePrim(
        sprite_idx, 4, &world_pos[0], disp, &color[0], flags, 0.0f, soft_depth,
        (float)SHADE_NEUTRAL, nullptr, target);
}

void OutputSource_PolyFX_Init(void)
{
    M_PRIV *const p = &m_Priv;
    p->shader = Output_GetMeshShader();
    p->scheduled_transparent = Vector_Create(sizeof(M_PRIM));
    p->scheduled_blend_add = Vector_Create(sizeof(M_PRIM));
    p->scheduled_blend_sub = Vector_Create(sizeof(M_PRIM));
    p->sorted = Vector_Create(sizeof(M_PRIM_SORT));
    p->vertices = Vector_Create(sizeof(M_VERTEX));
    p->source.render_begin = M_RenderBegin;
    p->source.render_pass = M_RenderPass;
    p->source.is_dirty = M_IsDirty;
    SceneCompositor_AddSource(&p->source);

    SHOULD(Output_Shader_Create("fx_blit.glsl", &p->fx_blit_shader));
    if (p->fx_blit_shader != nullptr) {
        Output_Shader_Bind(p->fx_blit_shader);
        TRX_GL_TRACK_UNIFORM(
            glUniform1i,
            Output_Shader_LookupUniform(p->fx_blit_shader, "uTex0"), 0);
        glGenVertexArrays(1, &p->fx_blit_vao);
    }

    glGenVertexArrays(1, &p->vao);
    glBindVertexArray(p->vao);

    glGenBuffers(1, &p->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, p->vbo);

    glEnableVertexAttribArray(OUTPUT_MESH_ATTR_POS);
    glEnableVertexAttribArray(OUTPUT_MESH_ATTR_NORMAL);
    glEnableVertexAttribArray(OUTPUT_MESH_ATTR_UVW);
    glEnableVertexAttribArray(OUTPUT_MESH_ATTR_TEXTURE_SIZE);
    glEnableVertexAttribArray(OUTPUT_MESH_ATTR_TRAPEZOID_RATIO);
    glEnableVertexAttribArray(OUTPUT_MESH_ATTR_FLAGS);
    glEnableVertexAttribArray(OUTPUT_MESH_ATTR_COLOR);
    glEnableVertexAttribArray(OUTPUT_MESH_ATTR_SHADE);
    glDisableVertexAttribArray(OUTPUT_MESH_ATTR_REFLECTIVITY);

    glVertexAttribPointer(
        OUTPUT_MESH_ATTR_POS, 4, GL_FLOAT, GL_FALSE, sizeof(M_VERTEX),
        (void *)(intptr_t)offsetof(M_VERTEX, pos));
    glVertexAttribPointer(
        OUTPUT_MESH_ATTR_NORMAL, 4, GL_FLOAT, GL_FALSE, sizeof(M_VERTEX),
        (void *)(intptr_t)offsetof(M_VERTEX, normal));
    glVertexAttribPointer(
        OUTPUT_MESH_ATTR_UVW, 3, GL_FLOAT, GL_FALSE, sizeof(M_VERTEX),
        (void *)(intptr_t)offsetof(M_VERTEX, uvw));
    glVertexAttribPointer(
        OUTPUT_MESH_ATTR_TEXTURE_SIZE, 4, GL_FLOAT, GL_FALSE, sizeof(M_VERTEX),
        (void *)(intptr_t)offsetof(M_VERTEX, texture_size));
    glVertexAttribPointer(
        OUTPUT_MESH_ATTR_TRAPEZOID_RATIO, 2, GL_FLOAT, GL_FALSE,
        sizeof(M_VERTEX),
        (void *)(intptr_t)offsetof(M_VERTEX, trapezoid_ratio));
    glVertexAttribIPointer(
        OUTPUT_MESH_ATTR_FLAGS, 1, OUTPUT_USHORT_GL, sizeof(M_VERTEX),
        (void *)(intptr_t)offsetof(M_VERTEX, flags));
    glVertexAttribPointer(
        OUTPUT_MESH_ATTR_COLOR, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(M_VERTEX),
        (void *)(intptr_t)offsetof(M_VERTEX, color));
    glVertexAttribPointer(
        OUTPUT_MESH_ATTR_SHADE, 1, GL_FLOAT, GL_FALSE, sizeof(M_VERTEX),
        (void *)(intptr_t)offsetof(M_VERTEX, shade));
    glVertexAttrib1f(OUTPUT_MESH_ATTR_REFLECTIVITY, 1.0f);
}

void OutputSource_PolyFX_Shutdown(void)
{
    M_PRIV *const p = &m_Priv;
    if (p->scheduled_transparent != nullptr) {
        Vector_Free(p->scheduled_transparent);
        p->scheduled_transparent = nullptr;
    }
    if (p->scheduled_blend_add != nullptr) {
        Vector_Free(p->scheduled_blend_add);
        p->scheduled_blend_add = nullptr;
    }
    if (p->scheduled_blend_sub != nullptr) {
        Vector_Free(p->scheduled_blend_sub);
        p->scheduled_blend_sub = nullptr;
    }
    if (p->sorted != nullptr) {
        Vector_Free(p->sorted);
        p->sorted = nullptr;
    }
    if (p->vertices != nullptr) {
        Vector_Free(p->vertices);
        p->vertices = nullptr;
    }
    if (p->vao != 0) {
        glDeleteVertexArrays(1, &p->vao);
        p->vao = 0;
    }
    if (p->vbo != 0) {
        glDeleteBuffers(1, &p->vbo);
        p->vbo = 0;
    }
    if (p->fx_fbo.fbo != 0) {
        TRX_GL_FBO_Close(&p->fx_fbo);
    }
    if (p->soft_depth_fbo != 0) {
        glDeleteFramebuffers(1, &p->soft_depth_fbo);
        glDeleteTextures(1, &p->soft_depth_texture);
        p->soft_depth_fbo = 0;
        p->soft_depth_texture = 0;
        p->soft_depth_width = 0;
        p->soft_depth_height = 0;
    }
    if (p->fx_blit_shader != nullptr) {
        Output_Shader_Free(p->fx_blit_shader);
        p->fx_blit_shader = nullptr;
    }
    if (p->fx_blit_vao != 0) {
        glDeleteVertexArrays(1, &p->fx_blit_vao);
        p->fx_blit_vao = 0;
    }
}

void OutputSource_PolyFX_StageSpriteQuadWorld(
    const int32_t sprite_idx, const XYZ_32 world_pos[4],
    const RGBA_8888 color[4], const DRAW_TYPE draw_type)
{
    OutputSource_PolyFX_StageSpriteQuadWorldDepth(
        sprite_idx, world_pos, color, 0.0f, draw_type);
}

void OutputSource_PolyFX_StageSpriteQuadWorldDepth(
    const int32_t sprite_idx, const XYZ_32 world_pos[4],
    const RGBA_8888 color[4], const float z_depth_adjust,
    const DRAW_TYPE draw_type)
{
    M_PRIV *const p = &m_Priv;
    VECTOR *const target = M_GetScheduledVectorForDrawType(p, draw_type);
    M_StagePrim(
        sprite_idx, 4, &world_pos[0], nullptr, &color[0],
        VERT_NO_LIGHTING | VERT_NO_WIBBLE, z_depth_adjust, 0.0f,
        (float)SHADE_NEUTRAL, nullptr, target);
}

void OutputSource_PolyFX_StageSpriteTriWorld(
    const int32_t sprite_idx, const XYZ_32 world_pos[3],
    const RGBA_8888 color[3], const DRAW_TYPE draw_type)
{
    OutputSource_PolyFX_StageSpriteTriWorldDepth(
        sprite_idx, world_pos, color, 0, 0.0f, draw_type);
}

void OutputSource_PolyFX_StageSpriteTriWorldDepth(
    const int32_t sprite_idx, const XYZ_32 world_pos[3],
    const RGBA_8888 color[3], const uint16_t flags, const float z_depth_adjust,
    const DRAW_TYPE draw_type)
{
    M_PRIV *const p = &m_Priv;
    VECTOR *const target = M_GetScheduledVectorForDrawType(p, draw_type);
    M_StagePrim(
        sprite_idx, 3, &world_pos[0], nullptr, &color[0],
        VERT_NO_LIGHTING | VERT_NO_WIBBLE | flags, z_depth_adjust, 0.0f,
        (float)SHADE_NEUTRAL, nullptr, target);
}

void OutputSource_PolyFX_StageSpriteTriWorldLight(
    const int32_t sprite_idx, const XYZ_32 world_pos[3],
    const RGBA_8888 color[3], const OUTPUT_LIGHT_INFO light_info,
    const DRAW_TYPE draw_type)
{
    M_PRIV *const p = &m_Priv;
    VECTOR *const target = M_GetScheduledVectorForDrawType(p, draw_type);
    M_StagePrim(
        sprite_idx, 3, &world_pos[0], nullptr, &color[0],
        VERT_USE_OWN_LIGHT | VERT_NO_WIBBLE, 0.0f, 0.0f, 0.0f, &light_info,
        target);
}

void OutputSource_PolyFX_StageQuadExt(
    const int32_t sprite_idx, const XYZ_32 world_pos[4], const float disp[4][2],
    const RGBA_8888 color[4], const uint16_t flags, const DRAW_TYPE draw_type)
{
    M_StageQuadExtSoft(
        sprite_idx, world_pos, disp, color, flags, 0.0f, draw_type);
}

void OutputSource_PolyFX_StageQuadExtDepth(
    const int32_t sprite_idx, const XYZ_32 world_pos[4], const float disp[4][2],
    const RGBA_8888 color[4], const uint16_t flags, const float z_depth_adjust,
    const DRAW_TYPE draw_type)
{
    M_PRIV *const p = &m_Priv;
    VECTOR *const target = M_GetScheduledVectorForDrawType(p, draw_type);
    M_StagePrim(
        sprite_idx, 4, &world_pos[0], disp, &color[0], flags, z_depth_adjust,
        0.0f, (float)SHADE_NEUTRAL, nullptr, target);
}

void OutputSource_PolyFX_StageQuadExtUV(
    const XYZ_32 world_pos[4], const OUTPUT_UVW uvw[4],
    const OUTPUT_TEXTURE_SIZE texture_size[4], const float disp[4][2],
    const RGBA_8888 color[4], const uint16_t flags, const DRAW_TYPE draw_type)
{
    M_PRIV *const p = &m_Priv;
    VECTOR *const target = M_GetScheduledVectorForDrawType(p, draw_type);

    M_PRIM prim;
    prim.sprite_idx = -1;
    prim.use_custom_uv = true;
    prim.use_own_light = false;
    prim.corner_count = 4;
    prim.z_depth_adjust = 0.0f;
    prim.soft_depth = 0.0f;
    prim.shade = (float)SHADE_NEUTRAL;
    prim.tint = Output_GetTint();
    memcpy(prim.world_pos, world_pos, sizeof(prim.world_pos));
    memcpy(prim.uvw, uvw, sizeof(prim.uvw));
    memcpy(prim.texture_size, texture_size, sizeof(prim.texture_size));
    if (disp != nullptr) {
        memcpy(prim.disp, disp, sizeof(prim.disp));
    } else {
        memset(prim.disp, 0, sizeof(prim.disp));
    }
    memcpy(prim.color, color, sizeof(prim.color));
    prim.flags = flags;
    prim.light_info = (OUTPUT_LIGHT_INFO) {};
    Vector_Add(target, &prim);
}

void OutputSource_PolyFX_StageTriExtUV(
    const XYZ_32 world_pos[3], const OUTPUT_UVW uvw[3],
    const OUTPUT_TEXTURE_SIZE texture_size[3], const float disp[3][2],
    const RGBA_8888 color[3], const uint16_t flags, const DRAW_TYPE draw_type)
{
    OutputSource_PolyFX_StageTriExtUVDepth(
        world_pos, uvw, texture_size, disp, color, flags, 0.0f, draw_type);
}

void OutputSource_PolyFX_StageTriExtUVDepth(
    const XYZ_32 world_pos[3], const OUTPUT_UVW uvw[3],
    const OUTPUT_TEXTURE_SIZE texture_size[3], const float disp[3][2],
    const RGBA_8888 color[3], const uint16_t flags, const float z_depth_adjust,
    const DRAW_TYPE draw_type)
{
    M_PRIV *const p = &m_Priv;
    VECTOR *const target = M_GetScheduledVectorForDrawType(p, draw_type);

    M_PRIM prim;
    prim.sprite_idx = -1;
    prim.use_custom_uv = true;
    prim.use_own_light = false;
    prim.corner_count = 3;
    prim.z_depth_adjust = z_depth_adjust;
    prim.shade = (float)SHADE_NEUTRAL;
    prim.tint = Output_GetTint();
    memset(prim.world_pos, 0, sizeof(prim.world_pos));
    memcpy(prim.world_pos, world_pos, sizeof(world_pos[0]) * 3);
    memset(prim.uvw, 0, sizeof(prim.uvw));
    memcpy(prim.uvw, uvw, sizeof(uvw[0]) * 3);
    memset(prim.texture_size, 0, sizeof(prim.texture_size));
    memcpy(prim.texture_size, texture_size, sizeof(texture_size[0]) * 3);
    if (disp != nullptr) {
        memset(prim.disp, 0, sizeof(prim.disp));
        memcpy(prim.disp, disp, sizeof(disp[0]) * 3);
    } else {
        memset(prim.disp, 0, sizeof(prim.disp));
    }
    memset(prim.color, 0, sizeof(prim.color));
    memcpy(prim.color, color, sizeof(color[0]) * 3);
    prim.flags = flags;
    prim.light_info = (OUTPUT_LIGHT_INFO) {};
    Vector_Add(target, &prim);
}

void OutputSource_PolyFX_StageLineSegment(
    const XYZ_32 from, const RGBA_8888 from_color, const XYZ_32 to,
    const RGBA_8888 to_color, const float half_width, const DRAW_TYPE draw_type)
{
    OutputSource_PolyFX_StageSpriteLineSegment(
        -1, from, from_color, to, to_color, half_width, POLY_FX_EDGE_HARD,
        draw_type);
}

void OutputSource_PolyFX_StageSpriteLineSegment(
    const int32_t sprite_idx, const XYZ_32 from, const RGBA_8888 from_color,
    const XYZ_32 to, const RGBA_8888 to_color, const float half_width,
    const POLY_FX_EDGE edge, const DRAW_TYPE draw_type)
{
    const int64_t zv_mid = (M_GetViewDepth(from) + M_GetViewDepth(to)) / 2;
    const int64_t near_z = Output_GetNearZ();
    const int64_t far_z = Output_GetFarZ();
    if (zv_mid <= near_z || zv_mid >= far_z) {
        return;
    }

    const float delta_x = (float)(to.x - from.x);
    const float delta_y = (float)(to.y - from.y);
    const float delta_z = (float)(to.z - from.z);
    float dir_len =
        sqrtf(delta_x * delta_x + delta_y * delta_y + delta_z * delta_z);
    if (dir_len <= 0.00001f) {
        return;
    }
    dir_len = 1.0f / dir_len;

    const float dir_x = delta_x * dir_len;
    const float dir_y = delta_y * dir_len;
    const float dir_z = delta_z * dir_len;

    const XYZ_32 mid = {
        (from.x + to.x) / 2,
        (from.y + to.y) / 2,
        (from.z + to.z) / 2,
    };
    const float vx = (float)(mid.x - g_Camera.pos.x);
    const float vy = (float)(mid.y - g_Camera.pos.y);
    const float vz = (float)(mid.z - g_Camera.pos.z);
    float v_len = sqrtf(vx * vx + vy * vy + vz * vz);
    if (v_len <= 0.00001f) {
        return;
    }
    v_len = 1.0f / v_len;
    const float view_x = vx * v_len;
    const float view_y = vy * v_len;
    const float view_z = vz * v_len;

    float side_x = dir_y * view_z - dir_z * view_y;
    float side_y = dir_z * view_x - dir_x * view_z;
    float side_z = dir_x * view_y - dir_y * view_x;
    float side_len = sqrtf(side_x * side_x + side_y * side_y + side_z * side_z);
    if (side_len <= 0.00001f) {
        side_x = dir_y * 0.0f - dir_z * 1.0f;
        side_y = dir_z * 0.0f - dir_x * 0.0f;
        side_z = dir_x * 1.0f - dir_y * 0.0f;
        side_len = sqrtf(side_x * side_x + side_y * side_y + side_z * side_z);
        if (side_len <= 0.00001f) {
            return;
        }
    }
    side_len = 1.0f / side_len;
    side_x *= side_len;
    side_y *= side_len;
    side_z *= side_len;

    const XYZ_32 offset = {
        (int32_t)lrintf(side_x * half_width),
        (int32_t)lrintf(side_y * half_width),
        (int32_t)lrintf(side_z * half_width),
    };
    const XYZ_32 world_pos[4] = {
        XYZ_32_Add(from, offset),
        XYZ_32_Add(to, offset),
        XYZ_32_Subtract(to, offset),
        XYZ_32_Subtract(from, offset),
    };
    const RGBA_8888 color[4] = { from_color, to_color, to_color, from_color };
    const float disp[4][2] = {};
    uint16_t flags = VERT_NO_LIGHTING | VERT_NO_WIBBLE;
    if (sprite_idx < 0) {
        flags |= VERT_FLAT_SHADED;
    }

    M_StageQuadExtSoft(
        sprite_idx, world_pos, disp, color, flags,
        edge == POLY_FX_EDGE_SOFT ? M_SOFT_DEPTH_FADE : 0.0f, draw_type);
}

void OutputSource_PolyFX_StageSpark(const SPARK *const spark)
{
    if (spark == nullptr || !spark->on) {
        return;
    }

    DRAW_TYPE draw_type = spark->draw_type;
    const float ratio = Interpolation_GetWorldRate();
    const bool use_current_state =
        (int32_t)spark->s_life - (int32_t)spark->life <= 1;
    const XYZ_32 pos = M_GetSparkRenderPos(spark, ratio);
    const XYZ_32 world_pos[4] = { pos, pos, pos, pos };

    const int64_t zv = M_GetViewDepth(pos);
    const int64_t near_z = Output_GetNearZ();
    const int64_t far_z = Output_GetFarZ();
    if (zv <= near_z || zv >= far_z) {
        return;
    }

    int32_t vpos_z = (int32_t)(zv >> W2V_SHIFT);
    if (vpos_z == 0) {
        vpos_z = 1;
    }

    RGB_888 render_color = use_current_state
        ? spark->color
        : (RGB_888) {
              .r = (uint8_t)LERP(
                  (int32_t)spark->prev_color.r, (int32_t)spark->color.r, ratio),
              .g = (uint8_t)LERP(
                  (int32_t)spark->prev_color.g, (int32_t)spark->color.g, ratio),
              .b = (uint8_t)LERP(
                  (int32_t)spark->prev_color.b, (int32_t)spark->color.b, ratio),
          };
    if (g_TRVersion == 4) {
        render_color = M_FadeSparkColor(render_color, vpos_z);
    }

    // TR4 draws non-sprite sparks as short line streaks trailing behind the
    // velocity; TR3 draws them as flat quads.
    if (g_TRVersion == 4 && (spark->flags & SPARK_F_SPRITE) == 0U) {
        const XYZ_32 tail = {
            .x = pos.x - (spark->vel.x >> 4),
            .y = pos.y - (spark->vel.y >> 4),
            .z = pos.z - (spark->vel.z >> 4),
        };
        const RGBA_8888 head_color = { render_color.r, render_color.g,
                                       render_color.b, 255 };
        const RGBA_8888 tail_color = { render_color.r >> 1, render_color.g >> 1,
                                       render_color.b >> 1, 255 };
        OutputSource_PolyFX_StageLineSegment(
            tail, tail_color, pos, head_color, 1.0f, draw_type);
        return;
    }

    const int32_t render_width = use_current_state
        ? (int32_t)spark->size.width
        : (int32_t)LERP(
              (int32_t)spark->prev_size.width, (int32_t)spark->size.width,
              ratio);
    const int32_t render_height = use_current_state
        ? (int32_t)spark->size.height
        : (int32_t)LERP(
              (int32_t)spark->prev_size.height, (int32_t)spark->size.height,
              ratio);
    int32_t sw = render_width;
    int32_t sh = render_height;

    // The original clamps blood drops in screen pixels, which makes them grow
    // with distance and shrink close up. The floor is applied to the size of
    // the drop instead, so that it keeps a fixed size in the world.
    if (g_TRVersion == 4 && (spark->flags & SPARK_F_BLOOD) != 0U) {
        CLAMPL(sw, M_BLOOD_MIN_SIZE);
        CLAMPL(sh, M_BLOOD_MIN_SIZE);
    }

    const bool use_sprite = (spark->flags & SPARK_F_SPRITE) != 0U;
    if ((spark->flags & SPARK_F_SCALE) != 0U) {
        const int32_t scalar = spark->scalar;
        sw = (int32_t)(((((int64_t)sw * REF_PERSP) << scalar) / vpos_z));
        sh = (int32_t)(((((int64_t)sh * REF_PERSP) << scalar) / vpos_z));
    }

    // A spark that does not scale keeps the size the original gave it in the
    // screen pixels of its reference viewport, so the size is taken back into
    // world units against the same reference - the pixels of the rasterized
    // picture would shrink it as the supersampling factor goes up.
    const float w = ((sw / 2.0f) * (float)vpos_z) / (float)REF_PERSP;
    const float h = ((sh / 2.0f) * (float)vpos_z) / (float)REF_PERSP;
    float disp[4][2] = {
        { -w, -h },
        { -w, h },
        { w, h },
        { w, -h },
    };

    RGBA_8888 color = { render_color.r, render_color.g, render_color.b, 255 };

    if ((spark->flags & SPARK_F_ROTATE) != 0U) {
        const int32_t rot_angle = use_current_state
            ? (int32_t)spark->rot_angle
            : Math_AngleMean(
                  (int32_t)spark->prev_rot_angle, (int32_t)spark->rot_angle,
                  ratio);
        const int32_t angle = rot_angle * DEG_360 / 0xFFF.p0;
        const float s = Math_Sin(angle) / (float)(1 << W2V_SHIFT);
        const float c = Math_Cos(angle) / (float)(1 << W2V_SHIFT);
        for (int32_t i = 0; i < 4; i++) {
            const float x = disp[i][0];
            const float y = disp[i][1];
            disp[i][0] = x * c - y * s;
            disp[i][1] = x * s + y * c;
        }
    }

    uint16_t flags =
        VERT_NO_LIGHTING | VERT_NO_WIBBLE | VERT_BILLBOARD | VERT_ABS_SPRITE;
    int32_t sprite_idx = spark->sprite_idx;
    if ((spark->flags & SPARK_F_SPRITE) == 0U) {
        flags |= VERT_FLAT_SHADED;
        sprite_idx = -1;
        if (draw_type == DRAW_BLEND_ADD
            || draw_type == DRAW_REFLECTIVE_BLEND_ADD) {
            color.a = 128;
        } else if (
            spark->context == SPARK_CONTEXT_BLOOD
            && g_Config.rendering.enable_ps1_blending) {
            // The PlayStation mixes blood half and half with the scene. The
            // framebuffer blend is premultiplied, so the color is halved too.
            color.r >>= 1;
            color.g >>= 1;
            color.b >>= 1;
            color.a = 128;
        }
        draw_type = DRAW_BLEND;
    }
    M_PRIV *const p = &m_Priv;
    VECTOR *const target = M_GetScheduledVectorForDrawType(p, draw_type);

    const RGBA_8888 world_color[4] = { color, color, color, color };
    M_StagePrim(
        sprite_idx, 4, &world_pos[0], disp, &world_color[0], flags, 0.0f,
        (spark->flags & SPARK_F_SOFT) != 0U ? M_SOFT_DEPTH_FADE : 0.0f,
        (float)SHADE_NEUTRAL, nullptr, target);
}

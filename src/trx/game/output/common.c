#include <trx/game/output/common.h>

#include <trx/config.h>
#include <trx/core/subsystem.h>
#include <trx/game/clock/timer.h>
#include <trx/game/level.h>
#include <trx/game/output/binocular_mask.h>
#include <trx/game/output/func.h>
#include <trx/game/output/lights.h>
#include <trx/game/output/lights/priv.h>
#include <trx/game/output/mesh_batcher/batcher.h>
#include <trx/game/output/overlay.h>
#include <trx/game/output/scene_compositor.h>
#include <trx/game/output/sky.h>
#include <trx/game/output/sources/lightnings.h>
#include <trx/game/output/sources/misc.h>
#include <trx/game/output/sources/objects.h>
#include <trx/game/output/sources/overlay.h>
#include <trx/game/output/sources/poly_fx.h>
#include <trx/game/output/sources/rooms.h>
#include <trx/game/output/sources/rooms_debug.h>
#include <trx/game/output/sources/shadows.h>
#include <trx/game/output/sources/sky.h>
#include <trx/game/output/sources/sprites.h>
#include <trx/game/output/sources/train_floor.h>
#include <trx/game/output/sources/ui.h>
#include <trx/game/output/state.h>
#include <trx/game/output/textures.h>
#include <trx/game/output/train_floor.h>
#include <trx/game/shell.h>
#include <trx/gl/context.h>
#include <trx/gl/renderer.h>
#include <trx/gl/track.h>
#include <trx/version.h>

static MESH_BATCHER *m_Batcher = nullptr;
static OUTPUT_UNIFORMS *m_Uniforms = nullptr;
static OUTPUT_MESH_SHADER *m_ShaderWorld = nullptr;
static OUTPUT_UI_SHADER *m_ShaderUI = nullptr;

// Counts presented frames, not game ticks.
static int32_t m_DrawnFrames = 0;
static int32_t m_FPS = 0;
static CLOCK_TIMER m_FPSTimer = { .type = CLOCK_TIMER_REAL };

// Holds back the clear of the game viewport until something draws into it, so
// that the room drawing can keep the previous frame behind the scene instead.
static bool m_IsClearPending = false;

static void M_ClearGameViewport(void)
{
    if (g_Config.rendering.enable_hall_of_mirrors) {
        m_IsClearPending = true;
    } else {
        TRX_GL_Context_Clear();
    }
}

static void M_Shutdown(void)
{
    SceneCompositor_Shutdown();
    OutputSource_Rooms_Shutdown();
    OutputSource_RoomsDebug_Shutdown();
    OutputSource_Objects_Shutdown();
    OutputSource_Sprites_Shutdown();
    OutputSource_TrainFloor_Shutdown();
    OutputSource_Lightnings_Shutdown();
    OutputSource_Sky_Shutdown();
    OutputSource_PolyFX_Shutdown();
    OutputSource_Shadows_Shutdown();
    OutputSource_Misc_Shutdown();
    OutputSource_Overlay_Shutdown();
    OutputSource_UI_Shutdown();

    if (m_ShaderWorld != nullptr) {
        Output_MeshShader_Free(m_ShaderWorld);
        m_ShaderWorld = nullptr;
    }
    if (m_ShaderUI != nullptr) {
        Output_UIShader_Free(m_ShaderUI);
        m_ShaderUI = nullptr;
    }
    if (m_Uniforms != nullptr) {
        Output_Uniforms_Free(m_Uniforms);
        m_Uniforms = nullptr;
    }
    if (m_Batcher != nullptr) {
        MeshBatcher_Destroy(m_Batcher);
        m_Batcher = nullptr;
    }

    Output_Textures_Shutdown();
    Output_Lights_Shutdown();
}

RESULT Output_Init(void)
{
    SceneCompositor_Init();
    Output_Textures_Init();

    m_Uniforms = Output_Uniforms_Create();
    MUST(Output_MeshShader_Create(&m_ShaderWorld));
    MUST(Output_UIShader_Create(&m_ShaderUI));
    m_Batcher = MeshBatcher_Create();
    OutputSource_Sky_Init();
    SceneCompositor_AddSource(MeshBatcher_AsSource(m_Batcher));
    OutputSource_Rooms_Init(m_Batcher);
    OutputSource_RoomsDebug_Init();
    OutputSource_Objects_Init(m_Batcher);
    OutputSource_Sprites_Init(m_Batcher);
    OutputSource_TrainFloor_Init(m_Batcher);
    OutputSource_Lightnings_Init();
    OutputSource_PolyFX_Init();
    OutputSource_Shadows_Init(m_Batcher);
    OutputSource_Misc_Init();
    OutputSource_Overlay_Init();

    Output_Lights_Init();
    OutputSource_UI_Init();

    Output_ApplyRenderSettings();
    return OK;
}

bool Output_IsHeadless(void)
{
    return Shell_GetArgs()->headless || Shell_IsDrawingSkipped();
}

const OUTPUT_UNIFORMS *Output_GetUniforms(void)
{
    return m_Uniforms;
}

OUTPUT_MESH_SHADER *Output_GetMeshShader(void)
{
    return m_ShaderWorld;
}

OUTPUT_UI_SHADER *Output_GetUIShader(void)
{
    return m_ShaderUI;
}

void Output_ApplyPendingClear(void)
{
    if (!m_IsClearPending) {
        return;
    }
    m_IsClearPending = false;
    TRX_GL_Renderer_BindGeometryFbo();
    TRX_GL_Context_SwitchToViewport(VIEWPORT_GAME);
    TRX_GL_Context_Clear();
}

void Output_KeepPreviousFrame(void)
{
    if (!g_Config.rendering.enable_wireframe) {
        m_IsClearPending = false;
    }
}

void Output_BeginScene(void)
{
    Output_ApplyFOV();
    // Resize framebuffers before the first frame draws into them.
    TRX_GL_Renderer_SyncFboSizes();
    // The frame that was presented is still in the framebuffers until this
    // point, so that a snapshot can be composited from it between frames.
    TRX_GL_Renderer_BindGeometryFbo();
    TRX_GL_Context_SwitchToViewport(VIEWPORT_GAME);
    M_ClearGameViewport();
    TRX_GL_Track_Reset();
    TRX_GL_Context_SetWireframeMode(g_Config.rendering.enable_wireframe);
    SceneCompositor_BeginScene();
    Output_Lights_BeginScene();
    // Reads the water color for each frame, because a script can change its
    // rule at any time.
    Output_SetWaterColor(Level_GetWaterColor());
}

void Output_EndScene(void)
{
    SceneCompositor_EndScene();
    Output_ApplyPendingClear();
    m_DrawnFrames++;
    if (ClockTimer_CheckElapsedAndTake(&m_FPSTimer, 1.0)) {
        m_FPS = m_DrawnFrames;
        m_DrawnFrames = 0;
    }
}

int32_t Output_GetMeasuredFPS(void)
{
    return m_FPS;
}

void Output_Flush(void)
{
    SceneCompositor_Flush();
}

void Output_FlipScreen(void)
{
    TRX_GL_Context_SwapBuffers();
}

void Output_SwitchViewport(const VIEWPORT_SPACE space)
{
    if (space == VIEWPORT_GAME) {
        TRX_GL_Renderer_BindGeometryFbo();
    } else {
        Output_ApplyPendingClear();
        if (space == VIEWPORT_UI) {
            TRX_GL_Renderer_BindUiFbo();
        }
    }
    TRX_GL_Context_SwitchToViewport(space);
    if (space == VIEWPORT_GAME) {
        M_ClearGameViewport();
    } else {
        TRX_GL_Context_Clear();
    }
    glClear(GL_DEPTH_BUFFER_BIT);
}

void Output_SetSupersamplingEnabled(const bool enabled)
{
    // Sizes the supersampled framebuffers before they are suspended. After a
    // game switch, they still have the size the previous game's settings gave
    // them, and they would otherwise be rebuilt only when supersampling
    // resumes.
    if (!enabled) {
        TRX_GL_Renderer_SyncFboSizes();
    }
    Viewport_SetSupersamplingEnabled(enabled);
    TRX_GL_Renderer_SyncFboSizes();
}

void Output_ApplyRenderSettings(void)
{
    Output_Textures_ApplyRenderSettings();
    Output_ApplyLevelSettings();

    if (m_ShaderWorld == nullptr) {
        return;
    }

    TRX_GL_Context_SetVSync(g_Config.rendering.enable_vsync);
    TRX_GL_Context_SetDisplayFilter(g_Config.rendering.upscaling_filter);
    TRX_GL_Context_SetMultisamplingFactor(
        g_Config.rendering.multisampling_factor);
    TRX_GL_Context_SetDitherMode(g_Config.rendering.dither_mode);
    TRX_GL_Context_SetWireframeMode(g_Config.rendering.enable_wireframe);
    TRX_GL_Context_SetLineWidth(g_Config.rendering.wireframe_width);
}

void Output_ApplyLevelSettings(void)
{
    Output_SetWaterColor(Level_GetWaterColor());
    Output_SetFogColor(Level_GetFogColor());
    Output_SetBackgroundColor(Level_GetBackgroundColor());
    Output_SetFogStart(Level_GetFogStart() * WALL_L);
    Output_SetFogEnd(Level_GetFogEnd() * WALL_L);
}

void Output_DispatchLevelLoad(void)
{
    Output_Textures_ObserveLevelLoad();
    Output_Lights_ObserveLevelLoad();
    Output_Sky_ObserveLevelLoad();
    Output_TrainFloor_ObserveLevelLoad();
    Output_BinocularMask_ObserveLevelLoad();

    OutputSource_Objects_ObserveLevelLoad();
    OutputSource_Rooms_ObserveLevelLoad();
    OutputSource_RoomsDebug_ObserveLevelLoad();
    OutputSource_Sprites_ObserveLevelLoad();
    OutputSource_TrainFloor_ObserveLevelLoad();

    MeshBatcher_Seal(m_Batcher);

    Output_ApplyLevelSettings();
}

void Output_DispatchLevelUnload(void)
{
    Output_Sky_ObserveLevelUnload();
    Output_TrainFloor_ObserveLevelUnload();
    Output_BinocularMask_ObserveLevelUnload();
    OutputSource_Objects_ObserveLevelUnload();
    OutputSource_Rooms_ObserveLevelUnload();
    OutputSource_RoomsDebug_ObserveLevelUnload();
    OutputSource_Sprites_ObserveLevelUnload();
    OutputSource_TrainFloor_ObserveLevelUnload();
}

void Output_RefreshObjectMeshes(void)
{
    if (!OutputSource_Objects_HasMeshes()) {
        return;
    }
    OutputSource_Objects_ObserveLevelLoad();
    MeshBatcher_Seal(m_Batcher);
}

void Output_RefreshRoomMeshes(void)
{
    if (!OutputSource_Rooms_HasMeshes()) {
        return;
    }
    OutputSource_Rooms_ObserveLevelLoad();
    MeshBatcher_Seal(m_Batcher);
}

bool Output_IsFaceSemiTransparent(const FACE *const face)
{
    return face->ps1_semi_transparent && g_Config.rendering.enable_ps1_blending;
}

DRAW_TYPE Output_GetSpriteDrawType(const OBJECT *const obj)
{
    if (g_TRVersion <= 2 && obj->semi_transparent
        && g_Config.rendering.enable_ps1_blending) {
        return DRAW_BLEND;
    }
    return DRAW_OPAQUE;
}

void Output_DispatchRoomFlip(const ROOM *room)
{
    OutputSource_Rooms_ObserveRoomFlip(room);
    OutputSource_RoomsDebug_ObserveRoomFlip(room);
    Output_Lights_ObserveRoomFlip(room);
}

void Output_DispatchObjectMeshSwap(
    const int32_t mesh_idx_1, const int32_t mesh_idx_2)
{
    OutputSource_Objects_ObserveObjectMeshSwap(mesh_idx_1, mesh_idx_2);
}

void Output_DispatchObjectMeshUpdate(const int32_t mesh_idx)
{
    OutputSource_Objects_ObserveObjectMeshUpdate(mesh_idx);
}

void Output_DispatchObjectMeshGeometry(
    const int32_t mesh_idx, const XYZ_F *const positions,
    const XYZ_F *const normals, const float *const tint_factors)
{
    OutputSource_Objects_ObserveObjectMeshGeometry(
        mesh_idx, positions, normals, tint_factors);
}

REGISTER_SUBSYSTEM(.shutdown = M_Shutdown)

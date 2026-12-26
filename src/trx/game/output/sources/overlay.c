#include <trx/game/output/sources/overlay.h>

#include <trx/av/image.h>
#include <trx/config.h>
#include <trx/core/file.h>
#include <trx/core/filesystem.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/utils.h>
#include <trx/core/vector.h>
#include <trx/core/vfs.h>
#include <trx/debug.h>
#include <trx/game/fader.h>
#include <trx/game/fmv.h>
#include <trx/game/game.h>
#include <trx/game/interpolation.h>
#include <trx/game/objects.h>
#include <trx/game/output.h>
#include <trx/game/output/common.h>
#include <trx/game/output/const.h>
#include <trx/game/output/overlay.h>
#include <trx/game/output/quad.h>
#include <trx/game/output/scene_compositor.h>
#include <trx/game/output/scene_source.h>
#include <trx/game/output/state.h>
#include <trx/game/output/textures.h>
#include <trx/game/viewport.h>
#include <trx/gl/context.h>
#include <trx/gl/fbo.h>
#include <trx/gl/renderer.h>
#include <trx/gl/texture.h>
#include <trx/gl/utils.h>

#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define M_SCHEDULE_OP(draw_func, inst)                                         \
    M_ScheduleOpHelper(                                                        \
        &m_Priv, draw_func, sizeof(inst), (const M_DRAW_OP *)&inst);

#define M_IMAGE_CACHE_CAPACITY 5
#define M_RELATIVE_ERROR(a, b) ABS((a) - (b)) / (b)
// The OG moves the cinematic bars one line of a 480-line screen per frame.
#define M_LETTERBOX_SPEED (1.0f / 480.0f)

struct M_DRAW_OP;
typedef void (*M_DRAW_OP_FUNC)(const struct M_DRAW_OP *);

typedef struct M_DRAW_OP {
    M_DRAW_OP_FUNC draw;
} M_DRAW_OP;

typedef struct {
    M_DRAW_OP base;
    float opacity;
} M_DRAW_OP_BLACK_RECTANGLE;

typedef struct {
    M_DRAW_OP base;
    GLuint texture_id;
    int32_t width;
    int32_t height;
    float opacity;
    float desaturation;
    bool flip_y;
    bool use_fit;
    bool use_box;
    OUTPUT_OVERLAY_BOX box;
    TEXTURE_FILTER texture_filter;
} M_DRAW_OP_IMAGE;

typedef struct {
    M_DRAW_OP base;
    GLuint texture_id;
    int32_t width;
    int32_t height;
    float opacity;
    float desaturation;
    RGB_F tint;
    float blur;
} M_DRAW_OP_SNAPSHOT;

typedef struct {
    M_DRAW_OP base;
    bool wave;
    float opacity;
} M_DRAW_OP_PATTERN;

typedef struct {
    char *path;
    int32_t width;
    int32_t height;
} M_IMAGE_CANDIDATE;

typedef struct {
    bool in_use;
    uint64_t last_used_token;
    char *file_name;

    char *scan_path;
    VECTOR *candidates;

    char *loaded_path;
    float loaded_for_screen_ratio;
    TRX_GL_TEXTURE texture;
    int32_t texture_width;
    int32_t texture_height;
} M_IMAGE_CACHE_ENTRY;

typedef struct {
    bool has_content;
    TRX_GL_TEXTURE texture;
    int32_t width;
    int32_t height;
} M_SNAPSHOT_STATE;

typedef struct {
    SCENE_SOURCE source;
    MEMORY_ARENA_ALLOCATOR alloc;
    VECTOR *ops;
    OUTPUT_QUAD *renderer;
    TRX_GL_TEXTURE solid_black_texture;
    struct {
        OUTPUT_QUAD *renderer;
        uint64_t next_use_token;
        M_IMAGE_CACHE_ENTRY entries[M_IMAGE_CACHE_CAPACITY];
    } image;
    struct {
        OUTPUT_QUAD *renderer;
        M_SNAPSHOT_STATE state;
        M_SNAPSHOT_STATE slots[OUTPUT_OVERLAY_SNAPSHOT_SLOTS];
        bool slot_in_use[OUTPUT_OVERLAY_SNAPSHOT_SLOTS];
        // Counts the captures of the snapshot, so that its blur is redrawn
        // only once the snapshot changes.
        uint32_t generation;
        // The snapshot blurred as far as the player's setting takes it, and
        // the capture and the setting it was blurred for.
        TRX_GL_FBO blurred;
        uint32_t blurred_generation;
        float blurred_amount;
    } snapshot;
    struct {
        OUTPUT_QUAD *renderer;
        bool uploaded;
        int32_t texture_idx;
        int32_t tex_page;
        OUTPUT_QUAD_SURFACE_DESC desc;
        OUTPUT_TEXTURE_SIZE atlas_size;
    } pattern;
} M_PRIV;

static M_PRIV m_Priv = {
    .alloc = {
        .default_chunk_size = 1024 * 4,
    },
};

static float m_Letterbox = 0.0f;
static float m_LetterboxTarget = 0.0f;
static float m_Fade = 0.0f;

// Creates an 8-bit-per-channel texture, with an alpha channel where the
// pixels carry one.
static bool M_CreateTexture(
    TRX_GL_TEXTURE *const texture, const int32_t width, const int32_t height,
    const void *const data, const bool with_alpha)
{
    if (texture == nullptr || width <= 0 || height <= 0) {
        return false;
    }
    if (!texture->initialized) {
        TRX_GL_Texture_Init(texture, GL_TEXTURE_2D);
    }
    TRX_GL_Texture_Bind(texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

    // RGB8 rows are tightly packed (3 bytes per pixel). With the default
    // unpack alignment of 4, OpenGL will assume padding at the end of each row
    // when width * 3 is not a multiple of 4, which looks like an incorrect
    // source stride.
    GLint prev_unpack_alignment = 0;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_unpack_alignment);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    TRX_GL_CheckError();
    glTexImage2D(
        GL_TEXTURE_2D, 0, with_alpha ? GL_RGBA8 : GL_RGB8, width, height, 0,
        with_alpha ? GL_RGBA : GL_RGB, GL_UNSIGNED_BYTE, data);
    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_unpack_alignment);
    TRX_GL_CheckError();
    return true;
}

static void M_CloseTexture(TRX_GL_TEXTURE *const texture)
{
    if (texture != nullptr && texture->initialized) {
        TRX_GL_Texture_Close(texture);
        texture->initialized = false;
    }
}

static float M_GetScreenAspectRatio(void)
{
    const int32_t w = Viewport_GetWidth(VIEWPORT_GAME);
    const int32_t h = Viewport_GetHeight(VIEWPORT_GAME);
    if (w <= 0 || h <= 0) {
        return 1.0f;
    }
    return w * Viewport_GetPixelAspect(VIEWPORT_GAME) / (float)h;
}

static bool M_PrepareViewportCopy(
    const VIEWPORT_SPACE viewport, const int32_t desired_width,
    const int32_t desired_height, VIEWPORT_RECT *const rect,
    int32_t *const copy_width, int32_t *const copy_height)
{
    if (rect == nullptr || copy_width == nullptr || copy_height == nullptr) {
        return false;
    }

    const VIEWPORT_RECT viewport_rect = Viewport_GetRect(viewport);
    if (viewport_rect.width <= 0 || viewport_rect.height <= 0) {
        return false;
    }

    *rect = viewport_rect;
    *copy_width = desired_width;
    *copy_height = desired_height;
    CLAMPG(*copy_width, viewport_rect.width);
    CLAMPG(*copy_height, viewport_rect.height);
    return *copy_width > 0 && *copy_height > 0;
}

static void M_CopyFboToTexture(
    const VIEWPORT_SPACE viewport, const GLuint src_fbo,
    TRX_GL_TEXTURE *const texture, const int32_t width, const int32_t height)
{
    if (texture == nullptr || !texture->initialized || width <= 0
        || height <= 0) {
        return;
    }

    VIEWPORT_RECT rect;
    int32_t copy_width = 0;
    int32_t copy_height = 0;
    if (!M_PrepareViewportCopy(
            viewport, width, height, &rect, &copy_width, &copy_height)) {
        return;
    }

    GLint prev_read_fbo = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read_fbo);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, src_fbo);
    TRX_GL_Texture_Bind(texture);
    glCopyTexSubImage2D(
        GL_TEXTURE_2D, 0, 0, 0, rect.x, rect.y, copy_width, copy_height);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)prev_read_fbo);
    TRX_GL_CheckError();
}

static void M_EnsureSolidBlackTexture(void)
{
    if (m_Priv.solid_black_texture.initialized) {
        return;
    }
    const uint8_t pixel[3] = { 0, 0, 0 };
    M_CreateTexture(&m_Priv.solid_black_texture, 1, 1, &pixel[0], false);
}

static void M_ImageCandidates_Free(M_IMAGE_CACHE_ENTRY *const e)
{
    if (e->candidates == nullptr) {
        Memory_FreePointer(&e->scan_path);
        return;
    }

    for (int32_t i = 0; i < e->candidates->count; i++) {
        M_IMAGE_CANDIDATE *const candidate = Vector_Get(e->candidates, i);
        Memory_FreePointer(&candidate->path);
    }
    Vector_Free(e->candidates);
    e->candidates = nullptr;
    Memory_FreePointer(&e->scan_path);
}

static char *M_JoinPath(const char *const dir, const char *const name)
{
    return dir[0] == '\0' ? Memory_DupStr(name)
                          : String_Format("%s/%s", dir, name);
}

static void M_ImageCandidates_Scan(
    M_IMAGE_CACHE_ENTRY *const e, const char *const base_image_path)
{
    ASSERT(e != nullptr);
    ASSERT(base_image_path != nullptr);

    M_ImageCandidates_Free(e);

    LOG_INFO("Searching for overlay images");
    VECTOR *candidates = nullptr;

    char *dir_path = FS_GetParentDirectory(base_image_path);
    if (dir_path == nullptr) {
        dir_path = Memory_DupStr("");
    }
    const char *const file_name = FS_GetBaseName(base_image_path);

    VECTOR *const entries = Vfs_List(dir_path);
    if (entries == nullptr) {
        e->scan_path = dir_path;
        return;
    }

    candidates = Vector_Create(sizeof(M_IMAGE_CANDIDATE));
    for (int32_t i = 0; i < entries->count; i++) {
        const char *const entry =
            ((const VFS_ENTRY *)Vector_Get(entries, i))->name;
        // Match the file itself, and assume it's of 16:9 aspect ratio.
        if (String_Equivalent(entry, file_name)) {
            Vector_Add(
                candidates,
                &(M_IMAGE_CANDIDATE) {
                    .path = M_JoinPath(dir_path, file_name),
                    .width = 16,
                    .height = 9,
                });
        }

        // Match directories with pattern: <width>x<height>
        int32_t w = 0;
        int32_t h = 0;
        if (sscanf(entry, "%dx%d", &w, &h) == 2) {
            char *const sized_dir = M_JoinPath(dir_path, entry);
            char *const candidate_path = M_JoinPath(sized_dir, file_name);
            Memory_Free(sized_dir);
            if (Vfs_Exists(candidate_path)) {
                Vector_Add(
                    candidates,
                    &(M_IMAGE_CANDIDATE) {
                        .path = candidate_path,
                        .width = w,
                        .height = h,
                    });
            } else {
                Memory_Free(candidate_path);
            }
        }
    }
    Vfs_FreeListing(entries);

    for (int32_t i = 0; i < candidates->count; i++) {
        const M_IMAGE_CANDIDATE *const candidate = Vector_Get(candidates, i);
        LOG_INFO(
            "%d. %s (%d:%d)", i + 1, candidate->path, candidate->width,
            candidate->height);
    }

    e->scan_path = dir_path;
    e->candidates = candidates;
}

static const M_IMAGE_CANDIDATE *M_ImageCandidates_PickBest(
    const M_IMAGE_CACHE_ENTRY *const e, const float screen_ratio)
{
    if (e->candidates == nullptr) {
        return nullptr;
    }
    int32_t best_idx = -1;
    float best_err = FLT_MAX;
    const M_IMAGE_CANDIDATE *const raw = Vector_GetData(e->candidates);
    for (int32_t i = 0; i < e->candidates->count; i++) {
        const float candidate_ratio = raw[i].width / (float)raw[i].height;
        const float err = M_RELATIVE_ERROR(candidate_ratio, screen_ratio);
        if (err < best_err) {
            best_err = err;
            best_idx = i;
        }
    }
    return best_idx >= 0 ? &raw[best_idx] : nullptr;
}

static bool M_Image_LoadIntoTexture(
    M_IMAGE_CACHE_ENTRY *const e, const char *const path)
{
    ASSERT(e != nullptr);
    ASSERT(path != nullptr);

    IMAGE *img = nullptr;
    if (!SHOULD(Image_CreateFromFile(path, &img))) {
        return false;
    }

    const int32_t width = img->width;
    const int32_t height = img->height;
    if (width <= 0 || height <= 0 || img->data == nullptr) {
        Image_Free(img);
        return false;
    }

    const bool ok =
        M_CreateTexture(&e->texture, width, height, img->data, true);
    Image_Free(img);
    if (!ok) {
        return false;
    }

    e->texture_width = width;
    e->texture_height = height;
    return true;
}

static void M_ImageCacheEntry_Reset(M_IMAGE_CACHE_ENTRY *const e)
{
    ASSERT(e != nullptr);

    M_CloseTexture(&e->texture);
    Memory_FreePointer(&e->file_name);
    Memory_FreePointer(&e->loaded_path);
    M_ImageCandidates_Free(e);
    *e = (M_IMAGE_CACHE_ENTRY) { 0 };
}

static M_IMAGE_CACHE_ENTRY *M_ImageCache_GetEntry(
    M_PRIV *const p, const char *const file_name)
{
    ASSERT(p != nullptr);
    ASSERT(file_name != nullptr);

    for (int32_t i = 0; i < M_IMAGE_CACHE_CAPACITY; i++) {
        M_IMAGE_CACHE_ENTRY *const e = &p->image.entries[i];
        if (e->in_use && e->file_name != nullptr
            && String_Equivalent(e->file_name, file_name)) {
            return e;
        }
    }

    for (int32_t i = 0; i < M_IMAGE_CACHE_CAPACITY; i++) {
        M_IMAGE_CACHE_ENTRY *const e = &p->image.entries[i];
        if (!e->in_use) {
            e->in_use = true;
            e->file_name = Memory_DupStr(file_name);
            return e;
        }
    }

    int32_t evict_idx = 0;
    uint64_t best_token = p->image.entries[0].last_used_token;
    for (int32_t i = 1; i < M_IMAGE_CACHE_CAPACITY; i++) {
        if (p->image.entries[i].last_used_token < best_token) {
            best_token = p->image.entries[i].last_used_token;
            evict_idx = i;
        }
    }

    M_ImageCacheEntry_Reset(&p->image.entries[evict_idx]);
    p->image.entries[evict_idx].in_use = true;
    p->image.entries[evict_idx].file_name = Memory_DupStr(file_name);
    return &p->image.entries[evict_idx];
}

static bool M_ImageCache_Load(M_IMAGE_CACHE_ENTRY *const e)
{
    ASSERT(e != nullptr);
    ASSERT(e->file_name != nullptr);

    if (e->candidates == nullptr && e->scan_path == nullptr) {
        M_ImageCandidates_Scan(e, e->file_name);
    }

    const float screen_ratio = M_GetScreenAspectRatio();
    const bool should_reselect =
        e->loaded_path == nullptr || e->loaded_for_screen_ratio != screen_ratio;

    if (e->texture.initialized && !should_reselect) {
        return true;
    }

    const M_IMAGE_CANDIDATE *const best =
        M_ImageCandidates_PickBest(e, screen_ratio);
    if (best != nullptr) {
        const bool already_loaded = e->loaded_path != nullptr
            && String_Equivalent(best->path, e->loaded_path);
        if (!already_loaded || !e->texture.initialized) {
            if (M_Image_LoadIntoTexture(e, best->path)) {
                char *prev = e->loaded_path;
                e->loaded_path = Memory_DupStr(best->path);
                Memory_FreePointer(&prev);
                e->loaded_for_screen_ratio = screen_ratio;
                return true;
            }
        } else {
            e->loaded_for_screen_ratio = screen_ratio;
            return true;
        }
    }

    const bool already_loaded = e->loaded_path != nullptr
        && String_Equivalent(e->file_name, e->loaded_path);
    if (!already_loaded || !e->texture.initialized) {
        if (M_Image_LoadIntoTexture(e, e->file_name)) {
            char *prev = e->loaded_path;
            e->loaded_path = Memory_DupStr(e->file_name);
            Memory_FreePointer(&prev);
            e->loaded_for_screen_ratio = screen_ratio;
            return true;
        }
    }

    M_CloseTexture(&e->texture);
    e->texture_width = 0;
    e->texture_height = 0;
    Memory_FreePointer(&e->loaded_path);
    e->loaded_for_screen_ratio = 0.0f;
    return false;
}

static inline void *M_ArenaAlloc(M_PRIV *const p, const size_t sz)
{
    void *const mem = Memory_ArenaAlloc(&p->alloc, sz);
    memset(mem, 0, sz);
    return mem;
}

static inline void M_ScheduleOp(M_PRIV *const p, M_DRAW_OP *const op)
{
    Vector_Add(p->ops, &op);
}

static void M_ScheduleOpHelper(
    M_PRIV *const p, const M_DRAW_OP_FUNC draw_func, const size_t size,
    const M_DRAW_OP *const op_src)
{
    M_DRAW_OP *const op = M_ArenaAlloc(&m_Priv, size);
    memcpy(op, op_src, size);
    op->draw = draw_func;
    M_ScheduleOp(p, op);
}

static void M_DrawOp_BlackRectangle(const M_DRAW_OP *const base)
{
    const M_DRAW_OP_BLACK_RECTANGLE *const op =
        (const M_DRAW_OP_BLACK_RECTANGLE *)base;
    const M_PRIV *const p = &m_Priv;
    if (op->opacity <= 0.0f) {
        return;
    }
    M_EnsureSolidBlackTexture();
    Output_Quad_SetExternalTexture(
        p->renderer, p->solid_black_texture.id, 1, 1, false);
    Output_Quad_SetEffect(p->renderer, OUTPUT_QUAD_EFFECT_NONE);
    Output_Quad_SetRepeat(p->renderer, 1, 1);
    Output_Quad_SetTextureSize(p->renderer, nullptr);
    Output_Quad_SetOpacity(p->renderer, op->opacity);
    Output_Quad_RenderWithBlend(p->renderer);
}

static void M_DrawOp_Image(const M_DRAW_OP *const base)
{
    const M_DRAW_OP_IMAGE *const op = (const M_DRAW_OP_IMAGE *)base;
    const M_PRIV *const p = &m_Priv;
    if (op->texture_id == 0 || op->width <= 0 || op->height <= 0) {
        return;
    }

    if (op->use_box) {
        Output_Quad_SetDestRect(
            p->image.renderer, op->box.x0, op->box.y0, op->box.x1, op->box.y1);
    } else {
        Output_Quad_ClearDestRect(p->image.renderer);
    }

    Output_Quad_SetExternalTexture(
        p->image.renderer, op->texture_id, op->width, op->height, op->flip_y);
    Output_Quad_SetEffect(p->image.renderer, OUTPUT_QUAD_EFFECT_NONE);
    Output_Quad_SetRepeat(p->image.renderer, 1, 1);
    Output_Quad_SetTextureSize(p->image.renderer, nullptr);
    Output_Quad_SetFilter(p->image.renderer, op->texture_filter);
    Output_Quad_SetDesaturation(p->image.renderer, op->desaturation);
    Output_Quad_SetBrightnessScale(
        p->image.renderer, g_Config.visuals.background_brightness);
    if (op->use_fit) {
        Output_Quad_SetFit(
            p->image.renderer, OUTPUT_QUAD_FIT_SMART, (float)op->width,
            (float)op->height);
    } else {
        Output_Quad_ClearFit(p->image.renderer);
    }
    Output_Quad_SetOpacity(p->image.renderer, op->opacity);
    if (op->opacity >= 1.0f && !op->use_box) {
        Output_Quad_Render(p->image.renderer);
    } else {
        Output_Quad_RenderWithBlend(p->image.renderer);
    }
}

static void M_DrawImageImpl(
    const char *const file_name, const float intensity,
    const TEXTURE_FILTER texture_filter, const M_DRAW_OP_IMAGE *const settings)
{
    if (!Output_Overlay_LoadImage(file_name)) {
        return;
    }

    const M_PRIV *const p = &m_Priv;
    for (int32_t i = 0; i < M_IMAGE_CACHE_CAPACITY; i++) {
        const M_IMAGE_CACHE_ENTRY *const e = &p->image.entries[i];
        if (e->in_use && e->file_name != nullptr
            && String_Equivalent(e->file_name, file_name)
            && e->texture.initialized) {
            M_DRAW_OP_IMAGE op = *settings;
            op.texture_id = e->texture.id;
            op.width = e->texture_width;
            op.height = e->texture_height;
            op.desaturation = intensity;
            op.texture_filter = texture_filter;
            M_SCHEDULE_OP(M_DrawOp_Image, op);
            return;
        }
    }
}

static void M_SetUpSnapshot(
    const M_PRIV *const p, const GLuint texture_id, const int32_t width,
    const int32_t height)
{
    Output_Quad_SetExternalTexture(
        p->snapshot.renderer, texture_id, width, height, true);
    Output_Quad_SetEffect(p->snapshot.renderer, OUTPUT_QUAD_EFFECT_NONE);
    Output_Quad_SetRepeat(p->snapshot.renderer, 1, 1);
    Output_Quad_SetTextureSize(p->snapshot.renderer, nullptr);
    Output_Quad_SetFilter(
        p->snapshot.renderer, g_Config.rendering.upscaling_filter);
    Output_Quad_ClearFit(p->snapshot.renderer);
}

// Blurs the snapshot as far as the player's setting takes it, once for each
// capture and setting, and returns whether the blur is ready to draw. A blur
// drawn anew for every frame costs dozens of reads for each pixel.
static bool M_EnsureBlurredSnapshot(M_PRIV *const p)
{
    const M_SNAPSHOT_STATE *const s = &p->snapshot.state;
    const float amount = g_Config.ui.background_blur;
    if (amount <= 0.0f || !s->has_content || !s->texture.initialized) {
        return false;
    }
    TRX_GL_FBO *const blurred = &p->snapshot.blurred;
    if (blurred->fbo != 0 && blurred->width == s->width
        && blurred->height == s->height
        && p->snapshot.blurred_generation == p->snapshot.generation
        && p->snapshot.blurred_amount == amount) {
        return true;
    }

    // Read before the framebuffer is made, which binds it.
    GLint prev_fbo = 0;
    GLint viewport[4];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_fbo);
    glGetIntegerv(GL_VIEWPORT, viewport);

    if (blurred->fbo == 0) {
        TRX_GL_FBO_Init(
            blurred, s->width, s->height, 1, GL_RGBA8, GL_RGBA, false);
    } else {
        TRX_GL_FBO_ResizeIfNeeded(blurred, s->width, s->height, 1);
    }

    TRX_GL_FBO_Bind(blurred);
    glViewport(0, 0, s->width, s->height);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    M_SetUpSnapshot(p, s->texture.id, s->width, s->height);
    Output_Quad_SetOpacity(p->snapshot.renderer, 1.0f);
    Output_Quad_SetDesaturation(p->snapshot.renderer, 0.0f);
    Output_Quad_SetGlobalTint(p->snapshot.renderer, COLOR_RGB_F_WHITE);
    Output_Quad_SetBlur(p->snapshot.renderer, amount);
    Output_Quad_Render(p->snapshot.renderer);
    Output_Quad_SetBlur(p->snapshot.renderer, 0.0f);

    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prev_fbo);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    TRX_GL_CheckError();
    p->snapshot.blurred_generation = p->snapshot.generation;
    p->snapshot.blurred_amount = amount;
    return true;
}

static void M_DrawSnapshotTexture(
    const M_PRIV *const p, const M_DRAW_OP_SNAPSHOT *const op,
    const GLuint texture_id, const float opacity)
{
    M_SetUpSnapshot(p, texture_id, op->width, op->height);
    Output_Quad_SetOpacity(p->snapshot.renderer, opacity);
    Output_Quad_SetDesaturation(p->snapshot.renderer, op->desaturation);
    Output_Quad_SetGlobalTint(p->snapshot.renderer, op->tint);
    Output_Quad_SetBlur(p->snapshot.renderer, 0.0f);
    Output_Quad_RenderWithBlend(p->snapshot.renderer);
}

// A snapshot holds the pixels as they were presented, brightness included, so
// it is drawn without a scale of its own. The blur fades in over the sharp
// snapshot by how far it has come.
static void M_DrawOp_Snapshot(const M_DRAW_OP *const base)
{
    const M_DRAW_OP_SNAPSHOT *const op = (const M_DRAW_OP_SNAPSHOT *)base;
    M_PRIV *const p = &m_Priv;
    if (op->opacity <= 0.0f) {
        return;
    }
    if (op->texture_id == 0 || op->width <= 0 || op->height <= 0) {
        return;
    }

    const bool blurs = op->blur > 0.0f
        && op->texture_id == p->snapshot.state.texture.id
        && M_EnsureBlurredSnapshot(p);
    const float share =
        blurs ? MIN(op->blur / p->snapshot.blurred_amount, 1.0f) : 0.0f;
    if (share < 1.0f) {
        M_DrawSnapshotTexture(p, op, op->texture_id, op->opacity);
    }
    if (share > 0.0f) {
        M_DrawSnapshotTexture(
            p, op, p->snapshot.blurred.texture.id,
            share < 1.0f ? op->opacity * share : op->opacity);
    }
}

static bool M_EnsurePatternUploaded(M_PRIV *const p)
{
    if (p->pattern.renderer == nullptr) {
        return false;
    }

    const OBJECT *const obj = Object_Get(O_INV_BACKGROUND);
    if (obj == nullptr || !obj->loaded) {
        return false;
    }

    const OBJECT_MESH *const mesh = Object_GetMesh(obj->mesh_idx);
    if (mesh == nullptr || mesh->tex_face4s.count < 1) {
        return false;
    }

    const int32_t texture_idx = mesh->tex_face4s.data[0].texture_idx;
    const OBJECT_TEXTURE *const texture = Output_GetObjectTexture(texture_idx);
    if (texture == nullptr) {
        return false;
    }

    const RGBA_8888 *const page = Output_GetTexturePage32(texture->tex_page);
    if (page == nullptr) {
        return false;
    }

    const OUTPUT_QUAD_SURFACE_DESC desc = {
        .width = TEXTURE_PAGE_WIDTH,
        .height = TEXTURE_PAGE_HEIGHT,
        .bit_count = 32,
        .tex_format = GL_RGBA,
        .tex_type = GL_UNSIGNED_INT_8_8_8_8_REV,
        .uv = {
            {
                texture->uv[0].u / 256.0f / TEXTURE_PAGE_WIDTH,
                texture->uv[0].v / 256.0f / TEXTURE_PAGE_HEIGHT
            },
            {
                texture->uv[1].u / 256.0f / TEXTURE_PAGE_WIDTH,
                texture->uv[1].v / 256.0f / TEXTURE_PAGE_HEIGHT
            },
            {
                texture->uv[2].u / 256.0f / TEXTURE_PAGE_WIDTH,
                texture->uv[2].v / 256.0f / TEXTURE_PAGE_HEIGHT
            },
            {
                texture->uv[3].u / 256.0f / TEXTURE_PAGE_WIDTH,
                texture->uv[3].v / 256.0f / TEXTURE_PAGE_HEIGHT
            },
        },
        .pitch = TEXTURE_PAGE_WIDTH * 2,
    };

    if (!p->pattern.uploaded || p->pattern.texture_idx != texture_idx
        || p->pattern.tex_page != texture->tex_page
        || memcmp(&p->pattern.desc, &desc, sizeof(desc)) != 0) {
        OUTPUT_QUAD_SURFACE_DESC tmp_desc = desc;
        Output_Quad_Upload(p->pattern.renderer, &tmp_desc, (uint8_t *)page);
        p->pattern.uploaded = true;
        p->pattern.texture_idx = texture_idx;
        p->pattern.tex_page = texture->tex_page;
        p->pattern.desc = desc;
        p->pattern.atlas_size = Output_Textures_GetAtlasSize(texture_idx);
    }

    return true;
}

static void M_DrawOp_Pattern(const M_DRAW_OP *const base)
{
    const M_DRAW_OP_PATTERN *const op = (const M_DRAW_OP_PATTERN *)base;
    M_PRIV *const p = &m_Priv;
    if (!M_EnsurePatternUploaded(p)) {
        return;
    }
    if (op->opacity <= 0.0f) {
        return;
    }

    const int32_t repeat_y = 6;
    const float screen_ratio = M_GetScreenAspectRatio();
    const int32_t repeat_x = (int32_t)roundf(repeat_y * screen_ratio);

    Output_Quad_SetRepeat(p->pattern.renderer, repeat_x, repeat_y);
    Output_Quad_SetTextureSize(
        p->pattern.renderer,
        &(OUTPUT_QUAD_TEXTURE_SIZE) {
            .x0 = p->pattern.atlas_size.x0,
            .y0 = p->pattern.atlas_size.y0,
            .x1 = p->pattern.atlas_size.x1,
            .y1 = p->pattern.atlas_size.y1,
        });
    Output_Quad_SetEffect(
        p->pattern.renderer,
        op->wave ? OUTPUT_QUAD_EFFECT_WAVE : OUTPUT_QUAD_EFFECT_VIGNETTE);
    Output_Quad_SetFilter(
        p->pattern.renderer, g_Config.rendering.texture_filter);
    Output_Quad_SetBrightnessScale(
        p->pattern.renderer, g_Config.visuals.background_brightness);
    Output_Quad_ClearFit(p->pattern.renderer);
    Output_Quad_SetOpacity(p->pattern.renderer, op->opacity);
    if (op->opacity >= 1.0f) {
        Output_Quad_Render(p->pattern.renderer);
    } else {
        Output_Quad_RenderWithBlend(p->pattern.renderer);
    }
}

static void M_EnsureSnapshotTexture(
    M_PRIV *const p, M_SNAPSHOT_STATE *const s, const VIEWPORT_SPACE viewport)
{
    const int32_t w = Viewport_GetWidth(viewport);
    const int32_t h = Viewport_GetHeight(viewport);
    if (w <= 0 || h <= 0) {
        return;
    }

    if (s->texture.initialized && s->width == w && s->height == h) {
        return;
    }

    s->width = w;
    s->height = h;
    M_CreateTexture(&s->texture, s->width, s->height, nullptr, false);
    Output_Quad_ClearFit(p->snapshot.renderer);
}

static void M_RunQueue(const VECTOR *const queue)
{
    for (int32_t i = 0; i < queue->count; i++) {
        M_DRAW_OP *const op = *(M_DRAW_OP **)Vector_Get(queue, i);
        op->draw(op);
    }
}

static void M_RenderBegin(const SCENE_SOURCE *const source)
{
    M_PRIV *const p = &m_Priv;
    Vector_Clear(p->ops);
    Memory_ArenaReset(&p->alloc);
}

static void M_RenderPass(const SCENE_SOURCE *const src, const SCENE_PASS pass)
{
    M_PRIV *const p = &m_Priv;
    if (pass == SCENE_PASS_OVERLAY) {
        M_RunQueue(p->ops);
    }
}

static bool M_IsDirty(const SCENE_SOURCE *const src, const SCENE_PASS pass)
{
    M_PRIV *const p = &m_Priv;
    if (pass == SCENE_PASS_OVERLAY) {
        return p->ops->count > 0;
    }
    return false;
}

bool Output_Overlay_LoadImage(const char *const file_name)
{
    if (file_name == nullptr || file_name[0] == '\0') {
        return false;
    }

    M_PRIV *const p = &m_Priv;
    M_IMAGE_CACHE_ENTRY *const e = M_ImageCache_GetEntry(p, file_name);
    if (p->image.next_use_token == 0) {
        p->image.next_use_token = 1;
    }
    e->last_used_token = p->image.next_use_token++;
    return M_ImageCache_Load(e);
}

RESULT Output_Overlay_GetImageSize(
    const char *const file_name, int32_t *const out_width,
    int32_t *const out_height)
{
    if (!Output_Overlay_LoadImage(file_name)) {
        return FAIL("%s: cannot load the image", file_name);
    }
    const M_IMAGE_CACHE_ENTRY *const e =
        M_ImageCache_GetEntry(&m_Priv, file_name);
    *out_width = e->texture_width;
    *out_height = e->texture_height;
    return OK;
}

void Output_Overlay_DrawImage(const char *const file_name)
{
    M_DrawImageImpl(
        file_name, 0.0f, g_Config.rendering.upscaling_filter,
        &(M_DRAW_OP_IMAGE) {
            .opacity = 1.0f,
            .flip_y = false,
            .use_fit = true,
        });
}

void Output_Overlay_DrawImageBilinear(const char *const file_name)
{
    M_DrawImageImpl(
        file_name, 0.0f, TEXTURE_FILTER_BILINEAR,
        &(M_DRAW_OP_IMAGE) {
            .opacity = 1.0f,
            .flip_y = false,
            .use_fit = true,
        });
}

void Output_Overlay_DrawImageMono(
    const char *const file_name, const float intensity)
{
    M_DrawImageImpl(
        file_name, intensity, g_Config.rendering.upscaling_filter,
        &(M_DRAW_OP_IMAGE) {
            .opacity = 1.0f,
            .flip_y = false,
            .use_fit = true,
        });
}

void Output_Overlay_DrawImageInBox(
    const char *const file_name, const OUTPUT_OVERLAY_BOX box,
    const float opacity)
{
    M_DrawImageImpl(
        file_name, 0.0f, g_Config.rendering.ui_filter,
        &(M_DRAW_OP_IMAGE) {
            .opacity = opacity,
            .flip_y = false,
            .use_fit = false,
            .use_box = true,
            .box = box,
        });
}

void Output_Overlay_CaptureSnapshot(void)
{
    M_PRIV *const p = &m_Priv;
    p->snapshot.state.has_content = false;

    M_EnsureSnapshotTexture(p, &p->snapshot.state, VIEWPORT_TARGET);
    if (!p->snapshot.state.texture.initialized) {
        return;
    }

    // The scene and the UI still hold the frame the player is looking at, so
    // it is put together a second time rather than read back from the window.
    // A driver does not have to keep the presented pixels readable, and on
    // Mesa with Intel graphics it did not.
    TRX_GL_Renderer_CompositeToTexture(
        &p->snapshot.state.texture, p->snapshot.state.width,
        p->snapshot.state.height);
    p->snapshot.state.has_content = true;
    p->snapshot.generation++;
}

void Output_Overlay_CaptureGameSnapshot(void)
{
    // An FMV has no scene to draw again, so the snapshot keeps its frame as
    // it is on screen.
    if (FMV_IsPlaying()) {
        Output_Overlay_CaptureSnapshot();
        return;
    }

    M_PRIV *const p = &m_Priv;
    p->snapshot.state.has_content = false;

    // The scene is resolved at VIEWPORT_SCENE's resolution, which is lower
    // than VIEWPORT_TARGET whenever an upscaling factor is active; size the
    // snapshot texture to match so the capture isn't clamped into a corner of
    // an oversized texture.
    M_EnsureSnapshotTexture(p, &p->snapshot.state, VIEWPORT_SCENE);
    if (!p->snapshot.state.texture.initialized) {
        return;
    }

    Interpolation_Disable();
    Output_SwitchViewport(VIEWPORT_GAME);

    SceneCompositor_BeginCapture();
    SceneCompositor_BeginScene();
    Game_Draw(false);
    SceneCompositor_EndScene();
    SceneCompositor_EndCapture();
    Interpolation_Enable();

    M_CopyFboToTexture(
        VIEWPORT_SCENE, TRX_GL_Renderer_ResolveSceneFbo(),
        &p->snapshot.state.texture, p->snapshot.state.width,
        p->snapshot.state.height);
    p->snapshot.state.has_content = true;
    p->snapshot.generation++;
}

int32_t Output_Overlay_CaptureSnapshotSlot(void)
{
    M_PRIV *const p = &m_Priv;
    for (int32_t i = 0; i < OUTPUT_OVERLAY_SNAPSHOT_SLOTS; i++) {
        if (p->snapshot.slot_in_use[i]) {
            continue;
        }
        M_SNAPSHOT_STATE *const s = &p->snapshot.slots[i];
        M_EnsureSnapshotTexture(p, s, VIEWPORT_TARGET);
        if (!s->texture.initialized) {
            return -1;
        }
        TRX_GL_Renderer_CompositeToTexture(&s->texture, s->width, s->height);
        s->has_content = true;
        p->snapshot.slot_in_use[i] = true;
        return i;
    }
    return -1;
}

void Output_Overlay_DrawSnapshotSlot(const int32_t slot, const float opacity)
{
    const M_PRIV *const p = &m_Priv;
    if (slot < 0 || slot >= OUTPUT_OVERLAY_SNAPSHOT_SLOTS
        || !p->snapshot.slot_in_use[slot] || opacity <= 0.0f) {
        return;
    }
    const M_SNAPSHOT_STATE *const s = &p->snapshot.slots[slot];
    if (!s->has_content || !s->texture.initialized) {
        return;
    }
    M_SCHEDULE_OP(
        M_DrawOp_Snapshot,
        ((M_DRAW_OP_SNAPSHOT) {
            .texture_id = s->texture.id,
            .width = s->width,
            .height = s->height,
            .opacity = opacity,
            .tint = COLOR_RGB_F_WHITE,
        }));
}

void Output_Overlay_FreeSnapshotSlot(const int32_t slot)
{
    M_PRIV *const p = &m_Priv;
    if (slot < 0 || slot >= OUTPUT_OVERLAY_SNAPSHOT_SLOTS) {
        return;
    }
    p->snapshot.slot_in_use[slot] = false;
    p->snapshot.slots[slot].has_content = false;
}

void Output_Overlay_DrawSnapshot(const float opacity)
{
    Output_Overlay_DrawSnapshotEx(&(OUTPUT_SNAPSHOT_SETTINGS) {
        .opacity = opacity, .tint = COLOR_RGB_F_WHITE });
}

void Output_Overlay_DrawSnapshotEx(
    const OUTPUT_SNAPSHOT_SETTINGS *const settings)
{
    const M_PRIV *const p = &m_Priv;
    if (!p->snapshot.state.has_content
        || !p->snapshot.state.texture.initialized) {
        return;
    }
    if (settings->opacity <= 0.0f) {
        return;
    }

    M_SCHEDULE_OP(
        M_DrawOp_Snapshot,
        ((M_DRAW_OP_SNAPSHOT) {
            .texture_id = p->snapshot.state.texture.id,
            .width = p->snapshot.state.width,
            .height = p->snapshot.state.height,
            .opacity = settings->opacity,
            .desaturation = settings->desaturation,
            .tint = settings->tint,
            .blur = settings->blur,
        }));
}

void Output_Overlay_DrawPattern(const bool wave)
{
    Output_Overlay_DrawPatternOpacity(wave, 1.0f);
}

void Output_Overlay_DrawPatternOpacity(const bool wave, const float opacity)
{
    M_SCHEDULE_OP(
        M_DrawOp_Pattern,
        ((M_DRAW_OP_PATTERN) { .wave = wave, .opacity = opacity }));
}

bool Output_Overlay_HasPending(void)
{
    return m_Priv.ops->count > 0;
}

OUTPUT_BACKGROUND_TINT Output_Overlay_GetBackgroundTint(
    const BACKGROUND_TYPE style, const float opacity)
{
    OUTPUT_BACKGROUND_TINT tint = {
        .black_opacity = 0.0f,
        .desaturation = 0.0f,
        .tint = COLOR_RGB_F_WHITE,
        .blur = style == BK_NONE ? 0.0f : g_Config.ui.background_blur * opacity,
    };

    switch (style) {
    case BK_TRANSPARENT_MEDIUM:
        tint.black_opacity = opacity * 0.5f;
        break;

    case BK_BLACK:
        tint.black_opacity = opacity;
        break;

    case BK_MONOCHROME:
        tint.desaturation = opacity;
        break;

    case BK_MONOCHROME_COOL:
        tint.desaturation = opacity;
        tint.tint = Color_Mix(
            COLOR_RGB_F_WHITE, ((RGB_F) { 0.666f, 0.666f, 1.0f }), opacity);
        break;

    case BK_MONOCHROME_WARM:
        tint.desaturation = opacity;
        tint.tint = Color_Mix(
            COLOR_RGB_F_WHITE, ((RGB_F) { 1.0f, 0.666f, 0.666f }), opacity);
        break;

    case BK_NONE:
        break;

    default:
        tint.black_opacity = opacity * 0.8f;
        break;
    }

    return tint;
}

void Output_Overlay_DrawBackground(
    const BACKGROUND_TYPE style, const float opacity,
    const char *const image_path)
{
    switch (style) {
    case BK_PATTERN_STATIC:
    case BK_PATTERN_WAVE:
        if (opacity < 1.0f) {
            Output_Overlay_DrawSnapshot(1.0f);
        }
        Output_Overlay_DrawPatternOpacity(style == BK_PATTERN_WAVE, opacity);
        break;

    case BK_IMAGE:
        if (image_path == nullptr) {
            // Use the dark style when no image is configured.
            Output_Overlay_DrawSnapshot(1.0f);
            Output_Overlay_DrawBlackRectangle(opacity * 0.8f);
        } else if (Output_Overlay_LoadImage(image_path)) {
            Output_Overlay_DrawImageBilinear(image_path);
            Output_Overlay_DrawBlackRectangle(opacity);
        } else {
            // Hide the background when the image fails to load.
            Output_Overlay_DrawBlackRectangle(1.0f);
        }
        break;

    default: {
        const OUTPUT_BACKGROUND_TINT tint =
            Output_Overlay_GetBackgroundTint(style, opacity);
        Output_Overlay_DrawSnapshotEx(&(OUTPUT_SNAPSHOT_SETTINGS) {
            .opacity = 1.0f,
            .desaturation = tint.desaturation,
            .tint = tint.tint,
            .blur = tint.blur,
        });
        Output_Overlay_DrawBlackRectangle(tint.black_opacity);
        break;
    }
    }
}

void Output_Overlay_DrawBlackRectangle(const float opacity)
{
    if (opacity > 0.0f) {
        M_SCHEDULE_OP(
            M_DrawOp_BlackRectangle,
            ((M_DRAW_OP_BLACK_RECTANGLE) { .opacity = opacity }));
    }
}

void Output_Overlay_SetLetterbox(const float ratio)
{
    m_Letterbox = ratio;
    m_LetterboxTarget = ratio;
}

void Output_Overlay_SlideLetterbox(const float ratio)
{
    m_LetterboxTarget = ratio;
}

void Output_Overlay_UpdateLetterbox(void)
{
    if (m_Letterbox < m_LetterboxTarget) {
        m_Letterbox = MIN(m_Letterbox + M_LETTERBOX_SPEED, m_LetterboxTarget);
    } else if (m_Letterbox > m_LetterboxTarget) {
        m_Letterbox = MAX(m_Letterbox - M_LETTERBOX_SPEED, m_LetterboxTarget);
    }
}

float Output_Overlay_GetLetterbox(void)
{
    return m_Letterbox;
}

float Output_Overlay_GetLetterboxTarget(void)
{
    return m_LetterboxTarget;
}

bool Output_Overlay_HasLetterbox(void)
{
    return m_Letterbox > 0.0f;
}

void Output_Overlay_SetFade(const float opacity)
{
    m_Fade = opacity;
}

float Output_Overlay_GetFade(void)
{
    return m_Fade;
}

void Output_Overlay_DrawLetterbox(void)
{
    Output_DrawScreenBlack(m_Fade);
    if (m_Letterbox <= 0.0f) {
        return;
    }
    const int32_t height = Viewport_GetHeight(VIEWPORT_UI);
    const int32_t width = Viewport_GetWidth(VIEWPORT_UI);
    const int32_t bar_height = (int32_t)(height * m_Letterbox);
    const RGBA_8888 black = { 0, 0, 0, 255 };
    Output_DrawScreenFlatQuad(0, 0, 0, width, bar_height, black);
    Output_DrawScreenFlatQuad(
        0, height - bar_height, 0, width, bar_height, black);
}

void OutputSource_Overlay_Init(void)
{
    M_PRIV *const p = &m_Priv;
    SHOULD(Output_Quad_Create(&p->renderer), "the overlay cannot be drawn");
    SHOULD(
        Output_Quad_Create(&p->image.renderer),
        "the overlay image cannot be drawn");
    SHOULD(
        Output_Quad_Create(&p->snapshot.renderer),
        "the overlay snapshot cannot be drawn");
    SHOULD(
        Output_Quad_Create(&p->pattern.renderer),
        "the overlay pattern cannot be drawn");
    p->pattern.uploaded = false;
    M_EnsureSolidBlackTexture();

    p->source.render_begin = M_RenderBegin;
    p->source.render_pass = M_RenderPass;
    p->source.is_dirty = M_IsDirty;
    p->ops = Vector_Create(sizeof(M_DRAW_OP *));
    SceneCompositor_AddSource(&p->source);
}

void OutputSource_Overlay_Shutdown(void)
{
    M_PRIV *const p = &m_Priv;
    TRX_GL_FBO_Close(&p->snapshot.blurred);
    if (p->renderer != nullptr) {
        Output_Quad_Destroy(p->renderer);
        p->renderer = nullptr;
    }
    if (p->image.renderer != nullptr) {
        Output_Quad_Destroy(p->image.renderer);
        p->image.renderer = nullptr;
    }
    if (p->snapshot.renderer != nullptr) {
        Output_Quad_Destroy(p->snapshot.renderer);
        p->snapshot.renderer = nullptr;
    }
    if (p->pattern.renderer != nullptr) {
        Output_Quad_Destroy(p->pattern.renderer);
        p->pattern.renderer = nullptr;
    }
    for (int32_t i = 0; i < M_IMAGE_CACHE_CAPACITY; i++) {
        if (p->image.entries[i].in_use) {
            M_ImageCacheEntry_Reset(&p->image.entries[i]);
        }
    }
    p->pattern.uploaded = false;
    M_CloseTexture(&p->snapshot.state.texture);
    p->snapshot.state.has_content = false;
    for (int32_t i = 0; i < OUTPUT_OVERLAY_SNAPSHOT_SLOTS; i++) {
        M_CloseTexture(&p->snapshot.slots[i].texture);
        p->snapshot.slots[i].has_content = false;
        p->snapshot.slot_in_use[i] = false;
    }
    M_CloseTexture(&p->solid_black_texture);

    if (p->ops != nullptr) {
        Vector_Free(p->ops);
        p->ops = nullptr;
    }
    Memory_ArenaFree(&p->alloc);
}

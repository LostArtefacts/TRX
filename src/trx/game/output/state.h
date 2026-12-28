#pragma once

#include <trx/core/colors.h>
#include <trx/core/math/types.h>
#include <trx/game/output/uniforms.h>
#include <trx/game/rooms.h>
#include <trx/game/viewport.h>
#include <trx/gl/api.h>

void Output_SetSkyboxEnabled(bool enabled);
bool Output_IsSkyboxEnabled(void);

// Returns half the angle the game viewport spans vertically, for the given
// field of view and formula. The angle depends on the viewport shape, so a
// narrow window sees more of the scene above and below the center than a wide
// one does.
int16_t Output_GetVerticalHalfFOV(int16_t fov_angle, FOV_MODE fov_mode);

void Output_GetPerspProjectionMatrix(GLfloat output[][4]);
void Output_GetOrthoProjectionMatrix(GLfloat output[][4]);

void Output_SetTime(float time);
float Output_GetTime(void);
float Output_GetTimeInGame(void);
void Output_SetTimeInGame(float time);
bool Output_IsControlFrame(void);
void Output_SetControlFrame(bool is_control_frame);

RGB_F Output_GetWaterColor(void);
void Output_SetWaterColor(RGB_888 color);

// Returns the tint for objects and static meshes. TR1 to TR3 tint objects in
// water and dry rooms seen from below the surface. TR4 tints only dry rooms
// seen from below the surface.
RGBA_F Output_GetTint(void);
// Returns the tint for room geometry. TR4 tints wet and dry rooms while the
// camera is below the surface.
RGBA_F Output_GetRoomTint(void);
// Describes the water surface cutting the current meshes, and how the part
// below it is shaded.
typedef struct {
    bool is_enabled;
    float world_y;
    // Shifts the ambient light below the surface by this much, in place of
    // tinting that part.
    bool has_submerged_ambient;
    RGB_F submerged_ambient_delta;
} OUTPUT_WATER_LINE;

// Sets the water surface for subsequent meshes so only the submerged part
// takes the water color; without a surface, the whole mesh takes it.
void Output_PushWaterLine(OUTPUT_WATER_LINE line);
void Output_PopWaterLine(void);
// Reports whether a water surface intersects the current meshes and returns
// it.
bool Output_GetWaterLine(OUTPUT_WATER_LINE *out_line);

void Output_PushTintOverride(RGBA_F tint);
void Output_PopTintOverride(void);
RGBA_F Output_GetFogColor(void);

// The color the game view is cleared to, behind everything the world draws.
RGBA_F Output_GetBackgroundColor(void);
void Output_SetBackgroundColor(RGB_888 color);
int32_t Output_GetFogStart(void);
int32_t Output_GetFogEnd(void);
// Returns how much distance fog covers a point at the given world position,
// from 0 for none to 1 for full fog, by the same curve that the mesh shader
// uses.
float Output_GetFogAmount(XYZ_32 pos);

void Output_SetFogColor(RGBA_8888 color);
void Output_SetFogStart(int32_t dist);
void Output_SetFogEnd(int32_t dist);

int32_t Output_GetNearZ(void);
int32_t Output_GetFarZ(void);

void Output_SetCurrentRoom(const ROOM *room_num);
const ROOM *Output_GetCurrentRoom(void);

// Reflects the meshes staged until Output_EndMirror across the plane at the
// given world z position, as a mirror shows them.
void Output_BeginMirror(int32_t z_plane);
void Output_EndMirror(void);
bool Output_IsMirrored(void);
// Applies the reflection in force, if any, to the matrices of a mesh.
void Output_ApplyMirror(MATRIX *cwmatrix, MATRIX *wmatrix);

// Clips object meshes staged after this call to the given game viewport
// rectangle. Passing nullptr disables the object clip.
void Output_SetObjectScissor(const VIEWPORT_RECT *rect);
const VIEWPORT_RECT *Output_GetObjectScissor(void);

int32_t Output_GetLightAdder(void);
int32_t Output_GetLightDivider(void);
XYZ_32 Output_GetLightVectorView(void);
OUTPUT_LIGHT_INFO Output_GetLightInfo(void);
void Output_SetLightAdder(int32_t adder);
void Output_SetLightDivider(int32_t divider);
// Sets the direction a model is lit from, as the view sees it.
void Output_SetLightVectorView(XYZ_32 dir);
void Output_RotateLight(int16_t pitch, int16_t yaw);
void Output_SetTR3Light(
    RGB_F ambient, const RGB_F colors[3], const XYZ_32 dirs_view[3]);

void Output_EnableScissor(float x, float y, float w, float h);
void Output_DisableScissor(void);

void Output_AdjustDepth(float factor, float units);

void Output_AnimateTextures(int32_t num_frames);

// TR4 UV rotate: scroll speed for the UV-rotating animated texture ranges.
// Sign controls direction; 0 disables (the ranges frame-swap instead).
// Must be set before the level data loads to take effect.
void Output_SetUVRotateSpeed(int32_t speed);
int32_t Output_GetUVRotateSpeed(void);
// The scroll is measured in game frames and wraps at a period the level's
// scrolling textures share, so that the tick stays exact however long the
// level runs.
void Output_SetUVScrollTickPeriod(int32_t period);
float Output_GetUVScrollTick(void);

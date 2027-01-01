#include <trx/game/lara/draw.h>

#include <trx/config.h>
#include <trx/core/math/geom.h>
#include <trx/core/utils.h>
#include <trx/game/camera.h>
#include <trx/game/cutseq/playback.h>
#include <trx/game/gun.h>
#include <trx/game/gun/common.h>
#include <trx/game/gun/registry.h>
#include <trx/game/input.h>
#include <trx/game/items/utils.h>
#include <trx/game/lara.h>
#include <trx/game/lara/electric.h>
#include <trx/game/lara/pose.h>
#include <trx/game/matrix.h>
#include <trx/game/output.h>
#include <trx/game/output/sources/shadows.h>
#include <trx/game/output/state.h>
#include <trx/game/output/vars.h>
#include <trx/game/output/water.h>
#include <trx/game/random.h>
#include <trx/game/rooms.h>
#include <trx/version.h>

#define M_LOOK_HEAD_HEIGHT 512
#define M_LOOK_FADE_IN_STEP 8

typedef enum {
    M_ARMS_EMPTY,
    M_ARMS_PISTOLS,
    M_ARMS_RIFLE,
    M_ARMS_OTHER,
} M_ARMS;

static bool m_CacheMatrices = false;
static GAME_VECTOR m_LightSamplePos;
static bool m_HasLightSamplePos = false;
static bool m_IsLara = true;
// Lara's opacity, out of 255. TR4 makes her translucent while the look key is
// held, by how close the camera is to her head, and fades her back in after.
// Her reflection in a mirror measures the distance to its own reflected head,
// so it stays almost opaque.
static int32_t m_LookAlpha = 255;
static int32_t m_MirrorLookAlpha = 255;

static M_ARMS M_GetArms(const LARA_GUN_TYPE gun_type)
{
    if (!Gun_Registry_Get(gun_type)->is_declared) {
        return M_ARMS_EMPTY;
    }
    switch (Gun_Registry_Get(gun_type)->type) {
    case WEAPON_TYPE_DUAL_PISTOLS:
    case WEAPON_TYPE_SINGLE_PISTOL:
        return M_ARMS_PISTOLS;
    case WEAPON_TYPE_RIFLE:
        return M_ARMS_RIFLE;
    case WEAPON_TYPE_FLARE:
    case WEAPON_TYPE_TORCH:
        return M_ARMS_EMPTY;
    default:
        return M_ARMS_OTHER;
    }
}

// Returns the position of Lara's torso in the pose that overrides her
// animation, such as the pose a cutscene gives her.
static XYZ_32 M_GetPosedTorsoPos(
    const ITEM *const item, const LARA_POSE *const pose)
{
    const ANIM_BONE *const bone = Lara_Skin_GetBoneBase();
    Matrix_PushUnit();
    Matrix_Rot16(item->interp.result.rot);
    Matrix_TranslateRel16(pose->offset);
    Matrix_Rot16(pose->rots[LM_HIPS]);
    Matrix_TranslateRel32(bone[LM_TORSO - 1].pos);
    const XYZ_32 pos = {
        .x = item->interp.result.pos.x + (g_MatrixPtr->_03 >> W2V_SHIFT),
        .y = item->interp.result.pos.y + (g_MatrixPtr->_13 >> W2V_SHIFT),
        .z = item->interp.result.pos.z + (g_MatrixPtr->_23 >> W2V_SHIFT),
    };
    Matrix_Pop();
    return pos;
}

// Returns the position of Lara's torso in the blend of two animation frames,
// as the meshes are drawn.
static XYZ_32 M_GetTorsoPos(
    const ITEM *const item, const ANIM_FRAME *const frame1,
    const ANIM_FRAME *const frame2, const int32_t frac, const int32_t rate)
{
    const ANIM_BONE *const bone = Lara_Skin_GetBoneBase();
    Matrix_PushUnit();
    Matrix_Rot16(item->interp.result.rot);
    Matrix_InitInterpolate(frac, rate);
    Matrix_TranslateRel16_ID(frame1->offset, frame2->offset);
    Matrix_Rot16_ID(frame1->mesh_rots[LM_HIPS], frame2->mesh_rots[LM_HIPS]);
    Matrix_TranslateRel32_I(bone[LM_TORSO - 1].pos);
    Matrix_Interpolate();
    const XYZ_32 pos = {
        .x = item->interp.result.pos.x + (g_MatrixPtr->_03 >> W2V_SHIFT),
        .y = item->interp.result.pos.y + (g_MatrixPtr->_13 >> W2V_SHIFT),
        .z = item->interp.result.pos.z + (g_MatrixPtr->_23 >> W2V_SHIFT),
    };
    Matrix_Pop();
    return pos;
}

// Returns how far above her position TR4 takes Lara's light while she stands,
// crouches or crawls still, or 0 where it takes the light at her torso.
static int32_t M_GetIdleLightHeight(const ITEM *const item)
{
    if (g_TRVersion != 4) {
        return 0;
    }
    if (Item_TestAnimEqual(item, LA(LA_STAND_IDLE))) {
        return 512;
    }
    if (Item_TestAnimEqual(item, LA(LA_CROUCH_IDLE))
        || Item_TestAnimEqual(item, LA(LA_CRAWL_IDLE))) {
        return 192;
    }
    return 0;
}

static void M_CalculateLight(
    const ITEM *const item, const ANIM_FRAME *const frame1,
    const ANIM_FRAME *const frame2, const int32_t frac, const int32_t rate)
{
    if (g_TRVersion >= 3) {
        GAME_VECTOR sample_pos = {
            .pos = { 0, 0, 0 },
            .room_num = item->room_num,
        };
        // Takes a posed Lara's position from her pose, because the cached mesh
        // positions still hold the last frame, which can be far away on the
        // frame a cutscene moves her.
        const LARA_POSE *const pose = Lara_Pose_Get();
        if (pose != nullptr) {
            sample_pos.pos = M_GetPosedTorsoPos(item, pose);
        } else {
            sample_pos.pos = M_GetTorsoPos(item, frame1, frame2, frac, rate);
        }

        // Lights Lara in a cutscene from the room her torso is in. Her item
        // stays at the origin of the cutscene, which can be in another room.
        if (CutSeq_IsPlaying()) {
            const int16_t room_num = Room_GetIndexFromPos(sample_pos.pos);
            if (room_num != NO_ROOM) {
                sample_pos.room_num = room_num;
            }
            m_HasLightSamplePos = false;
            Output_CalculateActorLightingAt(item, sample_pos);
            return;
        }

        const int32_t idle_height = M_GetIdleLightHeight(item);
        if (idle_height != 0) {
            sample_pos.pos = item->interp.result.pos;
            sample_pos.pos.y -= idle_height;
        }
        Room_GetSector(sample_pos.pos, &sample_pos.room_num);
        m_LightSamplePos = sample_pos;
        m_HasLightSamplePos = true;
        Output_CalculateObjectLightingAt(item, sample_pos);
    } else {
        Output_CalculateObjectLighting(item, &frame1->bounds);
    }
}

static int32_t *M_GetLookAlpha(void)
{
    return Output_IsMirrored() ? &m_MirrorLookAlpha : &m_LookAlpha;
}

static void M_UpdateLookAlpha(const ITEM *const item)
{
    if (g_TRVersion != 4) {
        return;
    }

    // The original game clears the input while a cutscene and its fades run,
    // so look does not fade Lara until the cutscene is over.
    int32_t *const alpha = M_GetLookAlpha();
    if (g_Input.look && !CutSeq_IsActive()) {
        XYZ_32 head = {
            .x = item->pos.x,
            .y = item->pos.y - M_LOOK_HEAD_HEIGHT,
            .z = item->pos.z,
        };
        if (Output_IsMirrored()) {
            head = Room_ReflectInMirror(head);
        }
        *alpha = XYZ_32_GetDistance(head, g_Camera.pos.pos) >> 2;
        CLAMP(*alpha, 0, 255);
    } else if (Output_IsControlFrame() && *alpha < 255) {
        *alpha = MIN(*alpha + M_LOOK_FADE_IN_STEP, 255);
    }
}

static bool M_PushLookAlpha(void)
{
    const int32_t alpha = *M_GetLookAlpha();
    if (!m_IsLara || alpha >= 255) {
        return false;
    }
    RGBA_F tint = Output_GetTint();
    tint.a *= alpha / 255.0f;
    Output_PushTintOverride(tint);
    return true;
}

static void M_CacheMatrix(const LARA_MESH mesh, const bool interpolated)
{
    if (!m_CacheMatrices) {
        return;
    }

    LARA_INFO *const lara = Lara_GetLaraInfo();
    Matrix_Push();
    if (interpolated) {
        Matrix_Interpolate();
    }
    lara->mesh_pos_matrices[mesh] = *g_WMatrixPtr;
    Matrix_Pop();
}

static void M_DrawEquipmentMesh(
    const LARA_SKIN_EQUIPMENT *const equipment, const CLIP clip,
    const bool interpolated)
{
    const OBJECT_MESH *const mesh = equipment->mesh;
    const GAME_VECTOR pos = {
        .room_num = Lara_GetItem()->room_num,
        .pos = Matrix_MulVec32_M(
            g_WMatrixPtr,
            (XYZ_32) {
                mesh->center.x,
                mesh->center.y - 24,
                mesh->center.z,
            }),
    };
    Output_Water_PushLaraMesh(WATER_LARA_MESH_OTHER, pos, mesh->radius);
    if (interpolated) {
        Matrix_Push_I();
        Matrix_TranslateRel16_I(equipment->offset);
        Output_DrawObjectMesh_I(mesh, clip);
        Matrix_Pop_I();
    } else {
        Matrix_Push();
        Matrix_TranslateRel16(equipment->offset);
        Output_DrawObjectMesh(mesh, clip);
        Matrix_Pop();
    }
    Output_Water_PopLaraMesh();
}

// Returns whether the mesh bits hide a mesh of Lara. Her reflection ignores
// them, as in the original game.
static bool M_IsMeshHidden(const ITEM *const item, const int32_t mesh_num)
{
    return m_IsLara && !Output_IsMirrored()
        && !Item_IsMeshVisible(item, mesh_num);
}

static void M_DrawLaraMesh(
    const ITEM *const item, const LARA_MESH mesh_num, const CLIP clip,
    const bool interpolated)
{
    if (M_IsMeshHidden(item, mesh_num)) {
        return;
    }

    const OBJECT_MESH *const mesh = Lara_Mesh_Get(mesh_num);
    XYZ_32 origin = XYZ_32_From16(mesh->center);
    switch (mesh_num) {
    case LM_TORSO:
    case LM_CALF_L:
    case LM_CALF_R:
    case LM_FOOT_L:
    case LM_FOOT_R:
        origin.y -= 24;
        break;
    case LM_HEAD:
        origin.y -= 8;
        break;
    default:
        break;
    }
    // Takes the matrix the mesh is drawn with, which for a blended frame is
    // the blend rather than either end of it.
    MATRIX wmatrix = *g_WMatrixPtr;
    if (interpolated) {
        Matrix_Push();
        Matrix_Interpolate();
        wmatrix = *g_WMatrixPtr;
        Matrix_Pop();
    }

    const GAME_VECTOR pos = {
        .room_num = item->room_num,
        .pos = Matrix_MulVec32_M(&wmatrix, origin),
    };
    // Reads the water state from the joint the mesh hangs off, as the
    // original does, and for every mesh drawn rather than for the few the
    // matrix cache covers.
    Output_Water_ObserveLaraMesh(
        mesh_num,
        (GAME_VECTOR) {
            .room_num = item->room_num,
            .pos = Matrix_MulVec32_M(&wmatrix, (XYZ_32) {}),
        });
    Output_Water_PushLaraMesh(mesh_num, pos, mesh->radius);
    if (m_IsLara) {
        Lara_Joints_StashMatrix(mesh_num, interpolated);
    }
    if (interpolated) {
        Output_DrawObjectMesh_I(mesh, clip);
    } else {
        Output_DrawObjectMesh(mesh, clip);
    }

    if (m_IsLara) {
        Lara_Joints_Draw(mesh_num, clip, interpolated);
    }
    Output_Water_PopLaraMesh();
}

static void M_DrawBodyPart(
    const LARA_MESH mesh, const ANIM_BONE *const bone,
    const XYZ_16 *mesh_rots_1, const XYZ_16 *mesh_rots_2, const CLIP clip)
{
    const LARA_INFO *const lara = Lara_GetLaraInfo();
    if (mesh_rots_2 != nullptr) {
        Matrix_TranslateRel32_I(bone[mesh - 1].pos);
        Matrix_Rot16_ID(mesh_rots_1[mesh], mesh_rots_2[mesh]);
        M_CacheMatrix(mesh, true);
        M_DrawLaraMesh(Lara_GetItem(), mesh, clip, true);
    } else {
        Matrix_TranslateRel32(bone[mesh - 1].pos);
        Matrix_Rot16(mesh_rots_1[mesh]);
        M_CacheMatrix(mesh, false);
        M_DrawLaraMesh(Lara_GetItem(), mesh, clip, false);
    }
}

static inline void M_DrawEquipment(
    const LARA_MESH mesh, const CLIP clip, const bool interpolated)
{
    if (!m_IsLara) {
        return;
    }

    if (M_IsMeshHidden(Lara_GetItem(), mesh)) {
        return;
    }

    const LARA_SKIN_EQUIPMENT *const equipment = Lara_Skin_GetEquipment(mesh);
    if (!equipment->visible || equipment->mesh == nullptr) {
        return;
    }

    M_DrawEquipmentMesh(equipment, clip, interpolated);
}

static bool M_Draw_I(
    const ITEM *const item, const ANIM_FRAME *const frame1,
    const ANIM_FRAME *const frame2, const int32_t frac, const int32_t rate)
{
    const OBJECT *const obj = Object_Get(item->object_id);
    LARA_INFO *const lara = Lara_GetLaraInfo();
    const BOUNDS_16 *const shadow_bounds = Item_GetBoundsAccurate(item);

    if (!Lara_Vehicle_IsMounted()) {
        OutputSource_Shadows_Draw(obj->shadow_size, shadow_bounds, item);
    }
    const bool is_faded = M_PushLookAlpha();

    MATRIX saved_matrix = *g_MatrixPtr;
    MATRIX wsaved_matrix = *g_WMatrixPtr;

    Matrix_Push();
    Matrix_TranslateAbs32(item->interp.result.pos);
    Matrix_Rot16(item->interp.result.rot);

    const CLIP clip = Output_CheckBoundsClip(&frame1->bounds);
    if (clip == CLIP_NOT_VISIBLE && !m_IsLara) {
        m_CacheMatrices = false;
        Matrix_Pop();
        return false;
    }

    if (g_Config.debug.enable_debug_bounding_boxes) {
        const BOUNDS_32 bounds = BOUNDS_32_From16(&frame1->bounds);
        Output_DrawCuboid(&bounds);
    }

    m_CacheMatrices = m_IsLara && !Output_IsMirrored();
    Matrix_Push();
    M_CalculateLight(item, frame1, frame2, frac, rate);
    if (m_CacheMatrices) {
        lara->mesh_pos_matrices_valid = false;
    }

    const ANIM_BONE *const bone =
        m_IsLara ? Lara_Skin_GetBoneBase() : Object_GetBone(obj, 0);
    const XYZ_16 *mesh_rots_1 = frame1->mesh_rots;
    const XYZ_16 *mesh_rots_2 = frame2->mesh_rots;

    Matrix_InitInterpolate(frac, rate);
    Matrix_TranslateRel16_ID(frame1->offset, frame2->offset);
    Matrix_Rot16_ID(mesh_rots_1[LM_HIPS], mesh_rots_2[LM_HIPS]);
    M_CacheMatrix(LM_HIPS, true);
    M_DrawLaraMesh(item, LM_HIPS, clip, true);
    M_DrawEquipment(LM_HIPS, clip, true);

    Matrix_Push_I();
    M_DrawBodyPart(LM_THIGH_L, bone, mesh_rots_1, mesh_rots_2, clip);
    M_DrawEquipment(LM_THIGH_L, clip, true);
    M_DrawBodyPart(LM_CALF_L, bone, mesh_rots_1, mesh_rots_2, clip);
    M_DrawBodyPart(LM_FOOT_L, bone, mesh_rots_1, mesh_rots_2, clip);
    Matrix_Pop_I();

    Matrix_Push_I();
    M_DrawBodyPart(LM_THIGH_R, bone, mesh_rots_1, mesh_rots_2, clip);
    M_DrawEquipment(LM_THIGH_R, clip, true);
    M_DrawBodyPart(LM_CALF_R, bone, mesh_rots_1, mesh_rots_2, clip);
    M_DrawBodyPart(LM_FOOT_R, bone, mesh_rots_1, mesh_rots_2, clip);
    Matrix_Pop_I();

    Matrix_TranslateRel32_I(bone[LM_TORSO - 1].pos);
    if (Lara_IsMachineGunActive()) {
        mesh_rots_2 =
            lara->right_arm.frame_base[lara->right_arm.frame_num].mesh_rots;
        mesh_rots_1 = mesh_rots_2;
    }

    Matrix_Rot16_ID(mesh_rots_1[LM_TORSO], mesh_rots_2[LM_TORSO]);
    Matrix_Rot16_I(lara->interp.result.torso_rot);
    M_CacheMatrix(LM_TORSO, true);
    M_DrawLaraMesh(item, LM_TORSO, clip, true);
    M_DrawEquipment(LM_TORSO, clip, true);

    Matrix_Push_I();
    Matrix_TranslateRel32_I(bone[LM_HEAD - 1].pos);
    Matrix_Rot16_ID(mesh_rots_1[LM_HEAD], mesh_rots_2[LM_HEAD]);
    Matrix_Rot16_I(lara->interp.result.head_rot);
    M_CacheMatrix(LM_HEAD, true);
    M_DrawLaraMesh(item, LM_HEAD, clip, true);
    M_DrawEquipment(LM_HEAD, clip, true);

    *g_MatrixPtr = saved_matrix;
    *g_WMatrixPtr = wsaved_matrix;
    if (m_IsLara) {
        Lara_Hair_Draw();
    }
    Matrix_Pop_I();

    LARA_GUN_TYPE gun_type = LGT_UNARMED;
    if (lara->gun_status == LGS_READY || lara->gun_status == LGS_SPECIAL
        || lara->gun_status == LGS_DRAW || lara->gun_status == LGS_UNDRAW) {
        gun_type = lara->gun_type;
    }

    switch (M_GetArms(gun_type)) {
    case M_ARMS_EMPTY:
        Matrix_Push_I();
        M_DrawBodyPart(LM_UARM_R, bone, mesh_rots_1, mesh_rots_2, clip);
        M_DrawBodyPart(LM_LARM_R, bone, mesh_rots_1, mesh_rots_2, clip);
        M_DrawBodyPart(LM_HAND_R, bone, mesh_rots_1, mesh_rots_2, clip);
        M_DrawEquipment(LM_HAND_R, clip, true);
        Matrix_Pop_I();

        Matrix_Push_I();
        Matrix_TranslateRel32_I(bone[LM_UARM_L - 1].pos);
        if (lara->flare.control) {
            const ANIM *const anim = Anim_GetAnim(lara->left_arm.anim_num);
            mesh_rots_1 =
                lara->left_arm
                    .frame_base[lara->left_arm.frame_num - anim->frame_base]
                    .mesh_rots;
            mesh_rots_2 = mesh_rots_1;
        }

        Matrix_Rot16_ID(mesh_rots_1[LM_UARM_L], mesh_rots_2[LM_UARM_L]);
        M_CacheMatrix(LM_UARM_L, true);
        M_DrawLaraMesh(item, LM_UARM_L, clip, true);

        M_DrawBodyPart(LM_LARM_L, bone, mesh_rots_1, mesh_rots_2, clip);
        M_DrawBodyPart(LM_HAND_L, bone, mesh_rots_1, mesh_rots_2, clip);
        M_DrawEquipment(LM_HAND_L, clip, true);

        if (g_TRVersion < 3 && Gun_IsFlareType(lara->gun_type)
            && lara->left_arm.flash_gun) {
            Gun_DrawFlash(lara->gun_type, clip, true);
        }
        Matrix_Pop();
        break;

    case M_ARMS_PISTOLS: {
        Matrix_Push_I();
        Matrix_TranslateRel32_I(bone[LM_UARM_R - 1].pos);
        Matrix_InterpolateArm();
        if (Gun_IsSinglePistolType(gun_type)) {
            Matrix_Rot16(lara->interp.result.torso_rot);
        } else {
            Matrix_Rot16(lara->right_arm.interp.result.rot);
        }

        const ANIM *anim = Anim_GetAnim(lara->right_arm.anim_num);
        mesh_rots_1 =
            lara->right_arm
                .frame_base[lara->right_arm.frame_num - anim->frame_base]
                .mesh_rots;
        Matrix_Rot16(mesh_rots_1[LM_UARM_R]);
        M_CacheMatrix(LM_UARM_R, false);
        M_DrawLaraMesh(item, LM_UARM_R, clip, false);

        M_DrawBodyPart(LM_LARM_R, bone, mesh_rots_1, nullptr, clip);
        M_DrawBodyPart(LM_HAND_R, bone, mesh_rots_1, nullptr, clip);
        M_DrawEquipment(LM_HAND_R, clip, false);
        if (lara->right_arm.flash_gun) {
            saved_matrix = *g_MatrixPtr;
            wsaved_matrix = *g_WMatrixPtr;
        }
        Matrix_Pop_I();

        Matrix_Push_I();
        Matrix_TranslateRel32_I(bone[LM_UARM_L - 1].pos);
        Matrix_InterpolateArm();
        if (Gun_IsSinglePistolType(gun_type)) {
            Matrix_Rot16(lara->interp.result.torso_rot);
        } else {
            Matrix_Rot16(lara->left_arm.interp.result.rot);
        }

        anim = Anim_GetAnim(lara->left_arm.anim_num);
        mesh_rots_1 =
            lara->left_arm
                .frame_base[lara->left_arm.frame_num - anim->frame_base]
                .mesh_rots;
        Matrix_Rot16(mesh_rots_1[LM_UARM_L]);
        M_CacheMatrix(LM_UARM_L, false);
        M_DrawLaraMesh(item, LM_UARM_L, clip, false);

        M_DrawBodyPart(LM_LARM_L, bone, mesh_rots_1, nullptr, clip);
        M_DrawBodyPart(LM_HAND_L, bone, mesh_rots_1, nullptr, clip);
        M_DrawEquipment(LM_HAND_L, clip, false);

        if (lara->left_arm.flash_gun) {
            Gun_DrawFlash(gun_type, clip, false);
        }
        if (lara->right_arm.flash_gun) {
            *g_MatrixPtr = saved_matrix;
            *g_WMatrixPtr = wsaved_matrix;
            Gun_DrawFlash(gun_type, clip, false);
        }
        Matrix_Pop();
        break;
    }

    case M_ARMS_RIFLE: {
        Matrix_Push_I();
        Matrix_TranslateRel32_I(bone[LM_UARM_R - 1].pos);
        mesh_rots_1 =
            lara->right_arm.frame_base[lara->right_arm.frame_num].mesh_rots;
        mesh_rots_2 = mesh_rots_1;
        Matrix_Rot16_ID(mesh_rots_1[LM_UARM_R], mesh_rots_2[LM_UARM_R]);
        M_CacheMatrix(LM_UARM_R, true);
        M_DrawLaraMesh(item, LM_UARM_R, clip, true);

// NOTE: gcc wrongly complains about mesh_rots_1 possibly being nullptr.
// While this is not the case, it's curious how the pistols subtract the
// frame_base from lara->*_arm.frame_num to access the mesh_rots, and the
// rifles do not.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Warray-bounds"

        M_DrawBodyPart(LM_LARM_R, bone, mesh_rots_1, mesh_rots_2, clip);
        M_DrawBodyPart(LM_HAND_R, bone, mesh_rots_1, mesh_rots_2, clip);
        M_DrawEquipment(LM_HAND_R, clip, true);

        if (lara->right_arm.flash_gun) {
            saved_matrix = *g_MatrixPtr;
            wsaved_matrix = *g_WMatrixPtr;
        }
        Matrix_Pop_I();

        Matrix_Push_I();
        M_DrawBodyPart(LM_UARM_L, bone, mesh_rots_1, mesh_rots_2, clip);
        M_DrawBodyPart(LM_LARM_L, bone, mesh_rots_1, mesh_rots_2, clip);
        M_DrawBodyPart(LM_HAND_L, bone, mesh_rots_1, mesh_rots_2, clip);

#pragma GCC diagnostic pop

        if (lara->right_arm.flash_gun) {
            *g_MatrixPtr = saved_matrix;
            *g_WMatrixPtr = wsaved_matrix;
            Gun_DrawFlash(gun_type, clip, false);
        }
        Matrix_Pop();
        break;
    }

    default:
        break;
    }

    if (m_CacheMatrices) {
        lara->mesh_pos_matrices_valid = true;
    }
    m_CacheMatrices = false;

    Matrix_Pop();
    Matrix_Pop();
    if (is_faded) {
        Output_PopTintOverride();
    }
    return true;
}

void Lara_ResetLightSamplePos(void)
{
    m_HasLightSamplePos = false;
}

bool Lara_GetLightSamplePos(GAME_VECTOR *const out_pos)
{
    if (!m_HasLightSamplePos) {
        return false;
    }
    *out_pos = m_LightSamplePos;
    return true;
}

bool Lara_Draw(const ITEM *const item)
{
    const ITEM *const lara_item = Lara_GetItem();
    m_IsLara = item == lara_item;
    if (m_IsLara) {
        if (!Output_IsMirrored()) {
            Output_Water_ObserveLaraFrame();
        }
        M_UpdateLookAlpha(item);
    }
    if (m_IsLara
        && (!item->is_visible || item->trigger.spent
            || (item->mesh_bits == 0 && !Output_IsMirrored()))) {
        return false;
    }

    const int32_t top = g_PhdTop;
    const int32_t left = g_PhdLeft;
    const int32_t right = g_PhdRight;
    const int32_t bottom = g_PhdBottom;

    g_PhdLeft = Viewport_GetMinX(VIEWPORT_GAME);
    g_PhdRight = Viewport_GetMaxX(VIEWPORT_GAME);
    g_PhdTop = Viewport_GetMinY(VIEWPORT_GAME);
    g_PhdBottom = Viewport_GetMaxY(VIEWPORT_GAME);

    LARA_INFO *const lara = Lara_GetLaraInfo();
    ANIM_FRAME *frames[2];
    if (lara->hit_direction < 0) {
        int32_t rate;
        const int32_t frac = Item_GetFrames(lara_item, frames, &rate);
        if (frac != 0 && Lara_Pose_Get() == nullptr) {
            M_Draw_I(item, frames[0], frames[1], frac, rate);
            goto finish;
        }
    }

    const ANIM_FRAME *const hit_frame = Lara_GetHitFrame(item);
    const ANIM_FRAME *const frame =
        hit_frame == nullptr ? frames[0] : hit_frame;

    // A cutscene poses her with no animation behind it, so there is no frame
    // to take her bounds from until she is animating again.
    if (frame == nullptr) {
        goto finish;
    }

    const OBJECT *const obj = Object_Get(item->object_id);
    const BOUNDS_16 *const shadow_bounds = Item_GetBoundsAccurate(item);
    if (!Lara_Vehicle_IsMounted()) {
        OutputSource_Shadows_Draw(obj->shadow_size, shadow_bounds, item);
    }
    const bool is_faded = M_PushLookAlpha();

    MATRIX saved_matrix = *g_MatrixPtr;
    MATRIX wsaved_matrix = *g_WMatrixPtr;

    Matrix_Push();
    Matrix_TranslateAbs32(item->interp.result.pos);
    Matrix_Rot16(item->interp.result.rot);
    const MATRIX item_matrix = *g_MatrixPtr;
    const MATRIX item_wmatrix = *g_WMatrixPtr;
    const CLIP clip = Output_CheckBoundsClip(&frame->bounds);
    if (clip == CLIP_NOT_VISIBLE && !m_IsLara) {
        m_CacheMatrices = false;
        Matrix_Pop();
        return false;
    }

    if (g_Config.debug.enable_debug_bounding_boxes) {
        const BOUNDS_32 bounds = BOUNDS_32_From16(&frame->bounds);
        Output_DrawCuboid(&bounds);
    }

    m_CacheMatrices = m_IsLara && !Output_IsMirrored();
    Matrix_Push();
    M_CalculateLight(item, frame, frame, 0, 1);
    if (m_CacheMatrices) {
        lara->mesh_pos_matrices_valid = false;
    }

    const ANIM_BONE *const bone =
        m_IsLara ? Lara_Skin_GetBoneBase() : Object_GetBone(obj, 0);
    const LARA_POSE *const pose = Lara_Pose_Get();
    const XYZ_16 *mesh_rots = pose != nullptr ? pose->rots : frame->mesh_rots;

    Matrix_TranslateRel16(pose != nullptr ? pose->offset : frame->offset);
    Matrix_Rot16(mesh_rots[LM_HIPS]);
    M_CacheMatrix(LM_HIPS, false);
    M_DrawLaraMesh(item, LM_HIPS, clip, false);
    M_DrawEquipment(LM_HIPS, clip, false);

    Matrix_Push();
    M_DrawBodyPart(LM_THIGH_L, bone, mesh_rots, nullptr, clip);
    M_DrawEquipment(LM_THIGH_L, clip, false);
    M_DrawBodyPart(LM_CALF_L, bone, mesh_rots, nullptr, clip);
    M_DrawBodyPart(LM_FOOT_L, bone, mesh_rots, nullptr, clip);
    Matrix_Pop();

    Matrix_Push();
    M_DrawBodyPart(LM_THIGH_R, bone, mesh_rots, nullptr, clip);
    M_DrawEquipment(LM_THIGH_R, clip, false);
    M_DrawBodyPart(LM_CALF_R, bone, mesh_rots, nullptr, clip);
    M_DrawBodyPart(LM_FOOT_R, bone, mesh_rots, nullptr, clip);
    Matrix_Pop();

    Matrix_TranslateRel32(bone[LM_TORSO - 1].pos);
    if (Lara_IsMachineGunActive() && pose == nullptr) {
        mesh_rots =
            lara->right_arm.frame_base[lara->right_arm.frame_num].mesh_rots;
    }

    Matrix_Rot16(mesh_rots[LM_TORSO]);
    Matrix_Rot16(lara->interp.result.torso_rot);
    M_CacheMatrix(LM_TORSO, false);
    M_DrawLaraMesh(item, LM_TORSO, clip, false);
    M_DrawEquipment(LM_TORSO, clip, false);

    Matrix_Push();
    Matrix_TranslateRel32(bone[LM_HEAD - 1].pos);
    Matrix_Rot16(mesh_rots[LM_HEAD]);
    Matrix_Rot16(lara->interp.result.head_rot);
    M_CacheMatrix(LM_HEAD, false);
    M_DrawLaraMesh(item, LM_HEAD, clip, false);
    M_DrawEquipment(LM_HEAD, clip, false);

    *g_MatrixPtr = saved_matrix;
    *g_WMatrixPtr = wsaved_matrix;
    if (m_IsLara) {
        Lara_Hair_Draw();
    }

    Matrix_Pop();

    LARA_GUN_TYPE gun_type = LGT_UNARMED;
    if (pose == nullptr
        && (lara->gun_status == LGS_READY || lara->gun_status == LGS_SPECIAL
            || lara->gun_status == LGS_DRAW
            || lara->gun_status == LGS_UNDRAW)) {
        gun_type = lara->gun_type;
    }

    switch (M_GetArms(gun_type)) {
    case M_ARMS_EMPTY:
        Matrix_Push();
        M_DrawBodyPart(LM_UARM_R, bone, mesh_rots, nullptr, clip);
        M_DrawBodyPart(LM_LARM_R, bone, mesh_rots, nullptr, clip);
        M_DrawBodyPart(LM_HAND_R, bone, mesh_rots, nullptr, clip);
        M_DrawEquipment(LM_HAND_R, clip, false);
        Matrix_Pop();

        Matrix_Push();
        Matrix_TranslateRel32(bone[LM_UARM_L - 1].pos);
        if (lara->flare.control && pose == nullptr) {
            const ANIM *const anim = Anim_GetAnim(lara->left_arm.anim_num);
            mesh_rots =
                lara->left_arm
                    .frame_base[lara->left_arm.frame_num - anim->frame_base]
                    .mesh_rots;
        }

        Matrix_Rot16(mesh_rots[LM_UARM_L]);
        M_DrawLaraMesh(item, LM_UARM_L, clip, false);

        M_DrawBodyPart(LM_LARM_L, bone, mesh_rots, nullptr, clip);
        M_DrawBodyPart(LM_HAND_L, bone, mesh_rots, nullptr, clip);
        M_DrawEquipment(LM_HAND_L, clip, false);

        if (g_TRVersion < 3 && Gun_IsFlareType(lara->gun_type)
            && lara->left_arm.flash_gun) {
            Gun_DrawFlash(lara->gun_type, clip, false);
        }

        Matrix_Pop();
        break;

    case M_ARMS_PISTOLS: {
        Matrix_Push();
        Matrix_TranslateRel32(bone[LM_UARM_R - 1].pos);
        g_MatrixPtr->_00 = item_matrix._00;
        g_MatrixPtr->_01 = item_matrix._01;
        g_MatrixPtr->_02 = item_matrix._02;
        g_MatrixPtr->_10 = item_matrix._10;
        g_MatrixPtr->_11 = item_matrix._11;
        g_MatrixPtr->_12 = item_matrix._12;
        g_MatrixPtr->_20 = item_matrix._20;
        g_MatrixPtr->_21 = item_matrix._21;
        g_MatrixPtr->_22 = item_matrix._22;
        g_WMatrixPtr->_00 = item_wmatrix._00;
        g_WMatrixPtr->_01 = item_wmatrix._01;
        g_WMatrixPtr->_02 = item_wmatrix._02;
        g_WMatrixPtr->_10 = item_wmatrix._10;
        g_WMatrixPtr->_11 = item_wmatrix._11;
        g_WMatrixPtr->_12 = item_wmatrix._12;
        g_WMatrixPtr->_20 = item_wmatrix._20;
        g_WMatrixPtr->_21 = item_wmatrix._21;
        g_WMatrixPtr->_22 = item_wmatrix._22;

        if (Gun_IsSinglePistolType(gun_type)) {
            Matrix_Rot16(lara->interp.result.torso_rot);
        } else {
            Matrix_Rot16(lara->right_arm.interp.result.rot);
        }
        if (pose == nullptr) {
            const ANIM *const anim = Anim_GetAnim(lara->right_arm.anim_num);
            mesh_rots =
                lara->right_arm
                    .frame_base[lara->right_arm.frame_num - anim->frame_base]
                    .mesh_rots;
        }
        Matrix_Rot16(mesh_rots[LM_UARM_R]);
        M_DrawLaraMesh(item, LM_UARM_R, clip, false);

        M_DrawBodyPart(LM_LARM_R, bone, mesh_rots, nullptr, clip);
        M_DrawBodyPart(LM_HAND_R, bone, mesh_rots, nullptr, clip);
        M_DrawEquipment(LM_HAND_R, clip, false);

        if (lara->right_arm.flash_gun) {
            saved_matrix = *g_MatrixPtr;
            wsaved_matrix = *g_WMatrixPtr;
        }
        Matrix_Pop();

        Matrix_Push();
        Matrix_TranslateRel32(bone[LM_UARM_L - 1].pos);
        g_MatrixPtr->_00 = item_matrix._00;
        g_MatrixPtr->_01 = item_matrix._01;
        g_MatrixPtr->_02 = item_matrix._02;
        g_MatrixPtr->_10 = item_matrix._10;
        g_MatrixPtr->_11 = item_matrix._11;
        g_MatrixPtr->_12 = item_matrix._12;
        g_MatrixPtr->_20 = item_matrix._20;
        g_MatrixPtr->_21 = item_matrix._21;
        g_MatrixPtr->_22 = item_matrix._22;
        g_WMatrixPtr->_00 = item_wmatrix._00;
        g_WMatrixPtr->_01 = item_wmatrix._01;
        g_WMatrixPtr->_02 = item_wmatrix._02;
        g_WMatrixPtr->_10 = item_wmatrix._10;
        g_WMatrixPtr->_11 = item_wmatrix._11;
        g_WMatrixPtr->_12 = item_wmatrix._12;
        g_WMatrixPtr->_20 = item_wmatrix._20;
        g_WMatrixPtr->_21 = item_wmatrix._21;
        g_WMatrixPtr->_22 = item_wmatrix._22;

        if (Gun_IsSinglePistolType(gun_type)) {
            Matrix_Rot16(lara->interp.result.torso_rot);
        } else {
            Matrix_Rot16(lara->left_arm.interp.result.rot);
        }
        if (pose == nullptr) {
            const ANIM *const anim = Anim_GetAnim(lara->left_arm.anim_num);
            mesh_rots =
                lara->left_arm
                    .frame_base[lara->left_arm.frame_num - anim->frame_base]
                    .mesh_rots;
        }
        Matrix_Rot16(mesh_rots[LM_UARM_L]);
        M_CacheMatrix(LM_UARM_L, false);
        M_DrawLaraMesh(item, LM_UARM_L, clip, false);

        M_DrawBodyPart(LM_LARM_L, bone, mesh_rots, nullptr, clip);
        M_DrawBodyPart(LM_HAND_L, bone, mesh_rots, nullptr, clip);
        M_DrawEquipment(LM_HAND_L, clip, false);

        if (lara->left_arm.flash_gun) {
            Gun_DrawFlash(gun_type, clip, false);
        }
        if (lara->right_arm.flash_gun) {
            *g_MatrixPtr = saved_matrix;
            *g_WMatrixPtr = wsaved_matrix;
            Gun_DrawFlash(gun_type, clip, false);
        }

        Matrix_Pop();
        break;
    }

    case M_ARMS_RIFLE: {
        Matrix_Push();
        Matrix_TranslateRel32(bone[LM_UARM_R - 1].pos);
        if (pose == nullptr) {
            mesh_rots =
                lara->right_arm.frame_base[lara->right_arm.frame_num].mesh_rots;
        }
        Matrix_Rot16(mesh_rots[LM_UARM_R]);
        M_CacheMatrix(LM_UARM_R, false);
        M_DrawLaraMesh(item, LM_UARM_R, clip, false);

        M_DrawBodyPart(LM_LARM_R, bone, mesh_rots, nullptr, clip);
        M_DrawBodyPart(LM_HAND_R, bone, mesh_rots, nullptr, clip);
        M_DrawEquipment(LM_HAND_R, clip, false);

        if (lara->right_arm.flash_gun) {
            saved_matrix = *g_MatrixPtr;
            wsaved_matrix = *g_WMatrixPtr;
        }
        Matrix_Pop();

        Matrix_Push();
        M_DrawBodyPart(LM_UARM_L, bone, mesh_rots, nullptr, clip);
        M_DrawBodyPart(LM_LARM_L, bone, mesh_rots, nullptr, clip);
        M_DrawBodyPart(LM_HAND_L, bone, mesh_rots, nullptr, clip);

        if (lara->right_arm.flash_gun) {
            *g_MatrixPtr = saved_matrix;
            *g_WMatrixPtr = wsaved_matrix;
            Gun_DrawFlash(gun_type, clip, false);
        }

        Matrix_Pop();
        break;
    }

    default:
        break;
    }

    if (m_CacheMatrices) {
        lara->mesh_pos_matrices_valid = true;
    }
    m_CacheMatrices = false;

    Matrix_Pop();
    Matrix_Pop();
    if (is_faded) {
        Output_PopTintOverride();
    }

finish:
    if (m_IsLara && lara->electric != 0) {
        Lara_Electricity_Draw(0, lara_item);
        Lara_Electricity_Draw(1, lara_item);
    }

    g_PhdLeft = left;
    g_PhdRight = right;
    g_PhdTop = top;
    g_PhdBottom = bottom;
    return true;
}

#pragma once

#include <trx/core/result.h>
#include <trx/game/anims/types.h>
#include <trx/game/collision.h>
#include <trx/game/effects/types.h>
#include <trx/game/items/types.h>
#include <trx/game/pathing/types.h>
#include <trx/game/rooms/types.h>
#include <trx/game/savegame/enum.h>
#include <trx/game/types.h>

#include <stddef.h>
#include <stdint.h>

typedef struct {
    const OBJECT_ID key_id;
    const OBJECT_ID value_id;
} GAME_OBJECT_PAIR;

typedef struct {
    void *priv;
    XYZ_16 center;
    int32_t radius;
    int16_t num_lights;
    int16_t num_vertices;
    union {
        XYZ_16 *normals;
        int16_t *lights;
    } lighting;
    XYZ_16 *vertices;

    struct {
        int16_t count;
        FACE *data;
    } all_faces, tex_faces, tex_face4s, tex_face3s, flat_faces, flat_face4s,
        flat_face3s;

    float depth_adjustment;
    bool enable_reflections;
    // Excludes the mesh from reflections, even when the mesh or its faces are
    // reflective.
    bool suppress_reflections;
    bool enable_caustics;
    // Draws every face in solid_color, texture and all.
    bool enable_solid_color;
    RGB_888 solid_color;
} OBJECT_MESH;

typedef struct {
    struct {
        XYZ_16 min;
        XYZ_16 max;
    } shift, rot;
    bool ignore_rot;
} OBJECT_BOUNDS;

// What a vehicle shows on its dashboard: how fast it goes, the speed its
// dial marks red from, the most its dial shows, and whether it is in reverse.
typedef struct {
    int32_t speed;
    int32_t top_speed;
    int32_t turbo_speed;
    bool reverse;
} VEHICLE_DASHBOARD;

typedef struct JSON_READ_IO JSON_READ_IO;
typedef struct JSON_WRITE_IO JSON_WRITE_IO;

typedef enum {
    OBJECT_EVENT_ALERT,
    OBJECT_EVENT_BURNT,
    OBJECT_EVENT_FLOOR_MOVED,
} OBJECT_EVENT;

typedef struct OBJECT {
    int16_t mesh_count;
    int16_t mesh_idx;
    int32_t bone_idx;
    uint32_t frame_ofs;
    ANIM_FRAME *frame_base;

    void (*setup_func)(struct OBJECT *obj);
    void (*initialise_func)(int16_t item_num);

    void (*control_func)(int16_t item_num);
    bool (*draw_func)(const ITEM *item);
    bool (*can_clip_func)(void);

    // Effects are counted in their own pool and drawn from their own struct,
    // so neither of these can be the item's: the number a control takes would
    // name another item, and the default draw is Item_DrawAnimating,
    // which takes an ITEM.
    void (*effect_initialise_func)(int16_t effect_num);
    void (*effect_control_func)(int16_t effect_num);
    bool (*effect_draw_func)(const EFFECT *effect);

    void (*collision_func)(int16_t item_num, ITEM *lara_item, COLL_INFO *coll);
    int32_t (*floor_height_func)(
        const ITEM *item, XYZ_32 pos, int32_t height,
        const ROOM_HEIGHT_CTX *ctx);
    int32_t (*ceiling_height_func)(
        const ITEM *item, XYZ_32 pos, int32_t height,
        const ROOM_HEIGHT_CTX *ctx);
    // Whether the item bars the way from one place to another, for an item
    // that stands between sectors rather than filling one - a pane of glass, a
    // grate. The floor data has no way to say so, since it speaks of whole
    // sectors, so a caller that needs to know asks through
    // Room_IsPathBlocked.
    // height is how tall the mover is, for judging what it passes under, and
    // reach how near the item the way may end before it counts as barred.
    bool (*block_func)(
        const ITEM *item, XYZ_32 from, XYZ_32 to, const ROOM_BLOCK_MOVER mover,
        int32_t height, int32_t reach);
    void (*activate_func)(ITEM *item);
    void (*event_func)(ITEM *item, OBJECT_EVENT event, const void *data);
    bool (*trigger_func)(ITEM *item, const ITEM_TRIGGER *trigger);
    bool (*gun_hit_func)(
        ITEM *item, const GAME_VECTOR *start, const GAME_VECTOR *hit_pos,
        int32_t *damage);
    void (*handle_flip_func)(ITEM *item, ROOM_FLIP_STATUS flip_status);
    void (*handle_save_func)(ITEM *item, SAVEGAME_STAGE stage);
    RESULT (*priv_load_func)(ITEM *item, JSON_READ_IO *io);
    void (*priv_save_func)(const ITEM *item, JSON_WRITE_IO *io);
    RESULT (*effect_priv_load_func)(EFFECT *effect, JSON_READ_IO *io);
    void (*effect_priv_save_func)(const EFFECT *effect, JSON_WRITE_IO *io);
    OBJECT_BOUNDS (*bounds_func)(const ITEM *item);
    bool (*is_usable_func)(int16_t item_num);
    void (*add_walkable_func)(int16_t item_num);
    int16_t (*carrier_item_num_func)(const ITEM *item);
    // Returns the one room the item is drawn from. NO_ROOM draws the item
    // from its own room and from every neighbour that its bounds reach.
    int16_t (*draw_room_num_func)(const ITEM *item);
    bool (*can_drop_items_func)(const ITEM *item);
    // Returns the point a carried item drops from, in place of the carrier's
    // own position.
    XYZ_32 (*drop_pos_func)(const ITEM *item);
    bool (*can_interpolate_func)(
        const ITEM *item, int32_t frame_a, int32_t frame_b);
    ITEM_HIT_EFFECT (*get_hit_effect_func)(const ITEM *item);
    bool (*is_alive_func)(const ITEM *item);
    bool (*is_targetable_func)(const ITEM *item);
    bool (*can_take_damage_func)(const ITEM *item);
    bool (*can_be_projectile_target_func)(const ITEM *item);
    bool (*can_be_exploded_func)(const ITEM *item);
    int32_t (*get_mesh_index_func)(const ITEM *item, int32_t mesh_idx);
    // Returns the factor that the TR4 ambient light of the item is scaled by,
    // after the lights of its rooms have changed it. 1 keeps the light.
    float (*get_ambient_scale_func)(const ITEM *item);
    // Reads the dashboard of a vehicle that has one.
    void (*dashboard_func)(const ITEM *item, VEHICLE_DASHBOARD *out);

    int16_t anim_idx;
    int16_t anim_count;
    // The widest box any of the object's frames reaches. Unlike the box of
    // the frame being drawn, it does not change as the object animates, so a
    // decision taken from it holds for the whole level.
    BOUNDS_16 anim_bounds;
    int16_t pivot_length;
    int16_t radius;
    int16_t shadow_size;
    // The meshes, one bit each, that a shot aimed with the laser sight or a
    // crossbow bolt can break off the item.
    uint32_t explodable_meshbits;
    int16_t smartness;
    OBJECT_PROPERTY_SET properties;
    XYZ_BOOL base_rot;
    LOT_SETUP lot_setup;

    size_t priv_size;

    bool enable_interpolation;
    bool loaded;
    bool intelligent;
    // Whether the object leaves a body behind when it dies, which the rules
    // may then fade away. Set for every intelligent object; an object that is
    // not one of those, such as the mummy, says so itself.
    bool leaves_corpse;
    bool save_position;
    bool save_hitpoints;
    bool save_flags;
    bool save_anim;
    bool load_floor;
    bool semi_transparent;
    // Whether the object is drawn a second time, reflected, while it is in
    // the mirror room.
    bool shows_in_mirror;
} OBJECT;

typedef struct {
    bool loaded;
    int16_t mesh_idx;
    bool collidable;
    bool visible;
    struct {
        bool by_impact;
        bool by_shot;
    } shatter;
    BOUNDS_16 draw_bounds;
    BOUNDS_16 collision_bounds;
} STATIC_OBJECT_3D;

typedef struct {
    bool loaded;
    int16_t frame_count;
    int16_t texture_idx;
} STATIC_OBJECT_2D;

typedef enum {
    TRAP_SET = 0,
    TRAP_ACTIVATE = 1,
    TRAP_WORKING = 2,
    TRAP_FINISHED = 3,
} TRAP_ANIM;

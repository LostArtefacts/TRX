#pragma once

#include <trx/core/handle.h>
#include <trx/game/lua/field.h>
#include <trx/game/objects.h>

#include <lauxlib.h>
#include <lualib.h>

// Generic Lua bridge over FIELD_DESC.
//
// Registering a type creates its metatable with EMPTY public tables: no field,
// method or computed member is reachable until a script exposes it (see
// h.handle in data/trx/ship/lua/trx/internal/helpers.lua). Exposing is what
// populates the metatable, so the public API is coined in Lua, while dispatch
// stays in C
// - routing field reads through Lua costs ~1.5x on the hottest path scripts
// have.

typedef struct LUA_STRUCT_REF {
    const TYPE_DESC *type;
    // Resolves the handle to a live pointer, or nullptr if it went stale (the
    // slot was recycled, the level was unloaded, the index went out of range).
    void *(*resolve)(const struct LUA_STRUCT_REF *ref);
    // Identity: the entity id and the generation that pins its occupant. What
    // id means, and how staleness is decided, is the owning module's business.
    TRX_HANDLE handle;
} LUA_STRUCT_REF;

// Creates the type's metatable. `methods` is the full set of C methods the type
// *can* offer; none of them is exposed until a script names it. Terminate with
// {nullptr, nullptr}.
void LUA_Struct_Register(
    lua_State *L, const TYPE_DESC *type, const luaL_Reg *methods);

// Push a handle userdata for an instance of a registered type.
void LUA_Struct_Push(
    lua_State *L, const TYPE_DESC *type,
    void *(*resolve)(const LUA_STRUCT_REF *), TRX_HANDLE handle);

// Fetch and typecheck a handle at the given stack index.
LUA_STRUCT_REF *LUA_Struct_CheckRef(
    lua_State *L, int idx, const TYPE_DESC *type);

// Resolve a handle to a live pointer, raising a Lua error if it is stale.
void *LUA_Struct_Deref(lua_State *L, LUA_STRUCT_REF *ref);

// The object property overlay, which items and objects both carry. Fields
// address the C struct; a property is what the object declares about itself,
// plus - for an item - that item's own override. Only the struct the overlay
// hangs off differs between the two, so the three bridges are written once and
// each type says how to reach its own.
typedef struct {
    const TYPE_DESC *type;
    // What a property is called back to the script.
    const char *what;
    bool (*get)(const void *self, const char *name, TRX_VALUE *out);
    // Returns nullptr once the value is stored, or why it was refused - an
    // unknown name, or a value the property will not take. As Field_Set.
    const char *(*set)(void *self, const char *name, TRX_VALUE value);
    int32_t (*name_count)(const void *self);
    const char *(*name_at)(const void *self, int32_t idx);
} LUA_PROPERTY_DESC;

// Installs get_property/set_property/get_property_names on the type's method
// set, bound to `desc`. Call after LUA_Struct_Register; a declaration exposes
// them by name.
void LUA_Property_Register(lua_State *L, const LUA_PROPERTY_DESC *desc);

// Make a member reachable from a script under `public_name`, as the type's
// declaration in Lua states it. A field is writable only where `writable` is
// set; the function at `fn_idx` is exposed as a method, or as a computed member
// read through it.
void LUA_Struct_ExposeField(
    lua_State *L, const TYPE_DESC *type, const char *public_name,
    const FIELD_DESC *field, bool writable);
void LUA_Struct_ExposeMethod(
    lua_State *L, const TYPE_DESC *type, const char *public_name, int fn_idx);
void LUA_Struct_ExposeComputed(
    lua_State *L, const TYPE_DESC *type, const char *public_name, int fn_idx);

// Push one of the C methods the type offers by its C name, or nil where it
// offers none, and answer whether it does.
bool LUA_Struct_PushRawMethod(
    lua_State *L, const TYPE_DESC *type, const char *c_name);

# The unit tests are their own project, deliberately.
#
# They need no game data, no level, no replay and no TRX binary - and building
# them apart from the engine is what keeps that true. The engine needs SDL, the
# ffmpeg libraries, GLEW and PCRE2 to configure at all; none of that is required
# to exercise a leaf module, so none of it is here. If a test ever does need the
# engine, it will fail to configure rather than quietly grow a dependency on it.
#
# `meson test` needs only an exit code, so the harness is a header, not a
# dependency.
#
# Each test is one `unit_tests +=` stanza at the bottom of this file, naming the
# engine sources it needs and nothing more. A link error is the signal that a
# leaf module stopped being one, so the closures are listed by hand rather than
# taken from a library of everything. Each source still compiles only once, and
# each test links only the objects its list names.

project(
  'TRX unit tests',
  'c',
  default_options: ['c_std=c2x', 'warning_level=3'],
  meson_version: '>=1.3.0',
)

c_compiler = meson.get_compiler('c')
dep_mathlibrary = c_compiler.find_library('m', required: false)

# We compile engine sources, so hold them to the engine's warning policy - see
# common_build_opts in src/meson.build. Otherwise code that builds clean in the
# game warns only here.
add_project_arguments(
  ['-Wno-unused', '-Wno-unused-parameter', '-fms-extensions'],
  language: 'c',
)

# Engine sources built here answer what they measured themselves against, so a
# test can name the wording that holds a dialog to its size without piloting
# the dialog to find it.
add_project_arguments('-DTESTING', language: 'c')

# The engine takes the dependency name from -Dlua_dep; standing alone, this
# project has to find Lua itself, and distributions disagree on the name.
dep_lua = dependency('lua5.4', 'lua-5.4', 'lua54', 'lua')

# core/strings does its regex with PCRE2.
dep_pcre2 = dependency('libpcre2-8')

# The injection files the UI layout test reads its font metrics from are zlib
# compressed, the same as the game finds them, and so is the cutseq pak.
dep_zlib = dependency('zlib')

# enum_map.c hashes with uthash, which is headers only.
c_compiler.check_header('uthash.h', required: true)

# <trx/...> resolves against src/, and <harness/...> and <fakes/...> against
# src/tests. src/ comes first, so an engine header wins over a same-named file
# in the mirror below - and the mirror holds test sources only, no headers.
src_inc = include_directories('..')
test_inc = include_directories('.')
test_stubs = 'harness/stubs.c'

# The tests that read from the tree - the Lua declarations, the shipped config -
# are two levels up from this project.
repo_root = meson.current_source_dir() / '../..'

# trx.internal.signatures is generated from the annotations in data/trx/ship/lua/trx, so the
# harness reads it from here rather than from the tree.
lua_signatures = custom_target(
  'lua_signatures',
  output: 'internal.signatures.lua',
  command: [
    find_program('python3'),
    repo_root / 'tools/gen_lua_signatures.py',
    '--module-root',
    repo_root / 'data/trx/ship/lua/trx',
    '--output',
    '@OUTPUT@',
  ],
  depend_files: files('../../tools/shared/luaannot.py'),
  build_always_stale: true,
)

# The public Lua surface, driven the way a level script drives it. Everything
# below the assertions is real - the FIELD_DESC tables, the struct and enum
# bridges, the trxc modules, and data/trx/ship/lua/trx/*.lua read from the tree - and only
# the engine underneath is faked. The modules are read from disk rather than from
# the embedded copy, so the tests need to know where the tree is.
b_lua_surface = {
  'engine': [
    'core/dynamic_enum.c',
    'core/enum_map.c',
    'core/handle.c',
    'core/memory.c',
    'core/result.c',
    'core/subsystem.c',
    'core/value.c',
    'core/vector.c',
    'game/catalog/keys.c',
    'game/enum.c',
    'game/lua/api.c',
    'game/lua/capi/api.c',
    'game/lua/capi/enum.c',
    'game/lua/capi/hooks.c',
    'game/lua/capi/struct.c',
    'game/lua/field.c',
    'game/lua/hooks/common.c',
    'game/lua/registry.c',
    'game/lua/sandbox.c',
    'game/lua/struct.c',
    'game/lua/utils/args.c',
    'game/lua/utils/caller.c',
    'game/lua/utils/module.c',
    'game/lua/utils/value.c',
  ],
  'src': [
    'fakes/catalog.c',
    'harness/fake_calls.c',
    'harness/lua_surface.c',
    'harness/stubs_console.c',
    'harness/stubs_enum_map.c',
    'harness/stubs_lua_context.c',
    'harness/stubs_result.c',
  ],
  'deps': [dep_lua],
  'args': [
    '-DREPO_ROOT="' + repo_root + '"',
    '-DLUA_GEN_ROOT="' + meson.current_build_dir() + '"',
  ],
}

# The primitive value taxonomy and the two registries it reads names out of.
# Its formatting helper and the localized game strings behind enum labels are
# stubbed: the real ones live in translation units that want PCRE2 and the game
# string table, and neither is what a value is being tested for.
b_value = {
  'engine': [
    'core/dynamic_enum.c',
    'core/enum_map.c',
    'core/memory.c',
    'core/value.c',
    'core/vector.c',
  ],
  'src': ['harness/stubs_enum_map.c'],
}

# The config layer as the game has it: the registry, the options, the change
# report. The settings file is stubbed - what the file holds is not what a
# binding is tested for - and fakes/config.c says which options exist.
b_config = {
  'engine': [
    'config/common.c',
    'config/legacy.c',
    'config/option.c',
    'config/priv.c',
    'config/registry.c',
    'config/section.c',
    'core/event_manager.c',
    'core/json/base.c',
    'core/json/parse.c',
  ],
  'src': ['fakes/config.c', 'harness/stubs_config_file.c'],
}

# The string bridge, with the real fuzzy matcher and the real regex underneath
# it. PCRE2 comes with them, so a test cannot take the sources and forget the
# code unit width the headers insist on.
b_lua_strings = {
  'engine': [
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/strings/fuzzy_match.c',
    'game/lua/capi/strings.c',
  ],
  'deps': [dep_pcre2],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8'],
}

# What it takes to dispatch a console command, on top of b_lua_surface: the
# console itself, the strings it prints and the log it prints them through.
# The strings tell scripts when they reload through the event bridge.
b_console = {
  'engine': [
    'core/completion.c',
    'core/event_manager.c',
    'game/events.c',
    'game/lua/capi/console.c',
    'game/lua/capi/events.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/log.c',
    'game/lua/events/manager.c',
    'game/lua/utils/game_flow.c',
  ],
  'src': ['fakes/console.c', 'fakes/locale.c'],
}

# The event bridge, which trx.signal listens to for its tick. A module offering
# signals needs it. The item action interceptor it installs does nothing here,
# because no test that only wants the tick exercises flipeffects.
b_lua_events = {
  'engine': ['game/lua/capi/events.c', 'game/lua/events/manager.c'],
  'src': ['harness/stubs_item_action.c'],
}

# The trig bridge. A module that hands back a math.Box needs trx.math loaded,
# and loading it means its own declarations resolve, so the bridge comes along.
# The engine's matrices, for what turns an inventory entry by hand.
b_matrix = {
  'engine': [
    'core/math/func.c',
    'core/math/geom.c',
    'core/math/trig.c',
    'game/matrix.c',
  ],
  'deps': [dep_mathlibrary],
}

b_lua_math = {
  'engine': [
    'core/math/func.c',
    'core/math/geom.c',
    'core/math/trig.c',
    'game/lua/capi/math.c',
  ],
  'deps': [dep_mathlibrary],
}

# What a shipped screen module runs on: the screen harness, the fakes of the
# game it reads, and the engine's dialog and widget code under trx.ui. It does
# not include the surface, the math or the strings, which a test lists beside it.
b_screen_module = {
  'src': [
    'harness/screen_module.c',
    'harness/takeover_args.c',
    'harness/stubs_config_file.c',
    'fakes/assault.c',
    'fakes/camera.c',
    'fakes/creatures.c',
    'fakes/cutseq.c',
    'fakes/game.c',
    'fakes/input.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/level.c',
    'fakes/locale.c',
    'fakes/overlay.c',
    'fakes/savegame.c',
    'fakes/snapshot_slots.c',
    'fakes/sound.c',
    'fakes/stats.c',
    'fakes/rooms.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/ui_menu.c',
  ],
  'engine': [
    'config/common.c',
    'config/enum.c',
    'config/legacy.c',
    'config/map.c',
    'config/option.c',
    'config/option_text.c',
    'config/priv.c',
    'config/registry.c',
    'config/section.c',
    'core/colors.c',
    'core/event_manager.c',
    'core/file.c',
    'core/filesystem.c',
    'core/handle.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/util/read_io.c',
    'core/json/util/value.c',
    'core/json/util/write_io.c',
    'core/json/write.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/memory.c',
    'core/vfs/zip.c',
    'game/lua/capi/assault.c',
    'game/lua/capi/camera.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/config.c',
    'game/lua/capi/cutscenes.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/games.c',
    'game/lua/capi/input.c',
    'game/lua/capi/inventory.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/overlay.c',
    'game/lua/capi/rooms.c',
    'game/lua/capi/rules.c',
    'game/lua/capi/screens.c',
    'game/lua/capi/sound.c',
    'game/lua/capi/stats.c',
    'game/lua/capi/store.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
    'game/lua/events/manager.c',
    'game/lua/hooks/screens.c',
    'game/lua/store.c',
    'game/lua/events/ui.c',
    'game/rules.c',
    'game/ui/common.c',
    'game/ui/takeover.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
  'args': ['-D_DEFAULT_SOURCE'],
  'deps': [dep_zlib],
}

# One stanza per test. `name` is the test source, minus its .c, and mirrors what
# the test exercises: src/tests/trx/core/vector.c tests src/trx/core/vector.c,
# and src/tests/lua/trx/music.c stands trx.music up out of data/trx/ship/lua/trx/music.lua.
# The same name with dots for slashes is what `meson test` calls it.
#
# The rest says what the test needs on top of the harness:
#
#   bundles - shared source groups, unioned into the target. They do not nest,
#             so a test that wants the console names the surface as well
#   src     - further test-side sources, relative to src/tests
#   engine  - engine sources under test, relative to src/trx
#   deps    - dependencies beyond the ones a bundle brings
#   args    - c_args beyond the ones a bundle brings
#   stubs   - false to leave harness/stubs.c out
unit_tests = []

unit_tests += {
  'name': 'trx/core/vector',
  'engine': ['core/vector.c', 'core/memory.c'],
}

unit_tests += {
  'name': 'trx/core/math/func',
  'engine': ['core/math/func.c', 'core/math/geom.c', 'core/math/trig.c'],
  'deps': [dep_mathlibrary],
}

unit_tests += {
  'name': 'trx/core/math/geom',
  'engine': [
    'core/math/func.c',
    'core/math/geom.c',
    'core/math/trig.c',
    'game/matrix.c',
  ],
  'deps': [dep_mathlibrary],
}

unit_tests += {
  'name': 'trx/game/matrix',
  'engine': [
    'game/matrix.c',
    'core/math/func.c',
    'core/math/geom.c',
    'core/math/trig.c',
  ],
  'deps': [dep_mathlibrary],
}

unit_tests += {
  'name': 'trx/game/cutseq/decoder',
  'engine': ['game/cutseq/decoder.c'],
}

unit_tests += {
  'name': 'trx/game/cutseq/pak',
  'engine': [
    'game/cutseq/pak.c',
    'core/memory.c',
    'core/result.c',
    'core/subsystem.c',
  ],
  'src': ['harness/stubs_result.c'],
  'deps': [dep_zlib],
}

unit_tests += {
  'name': 'trx/core/hash',
  'engine': ['core/hash.c'],
}

unit_tests += {
  'name': 'trx/game/game_strings/entries',
  'src': ['harness/stubs_result.c'],
  'engine': [
    'core/memory.c',
    'core/result.c',
    'core/subsystem.c',
    'game/game_strings/entries.c',
  ],
}

unit_tests += {
  'name': 'trx/game/game_strings/layers',
  'src': ['harness/stubs_paths.c', 'harness/stubs_result.c'],
  'engine': [
    'core/file.c',
    'core/filesystem.c',
    'core/hash.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/write.c',
    'core/memory.c',
    'core/result.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/zip.c',
    'game/game_strings/layers.c',
    'game/game_strings/text.c',
    'game/mods.c',
    'game/paths.c',
  ],
  'deps': [dep_pcre2, dep_zlib],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8', '-D_DEFAULT_SOURCE'],
}

unit_tests += {
  'name': 'trx/game/game_strings/lang_match',
  'engine': [
    'core/memory.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/strings/fuzzy_match.c',
    'core/vector.c',
    'game/game_strings/lang_match.c',
  ],
  'deps': [dep_pcre2],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8'],
}

unit_tests += {
  'name': 'trx/game/game_strings/text',
  'engine': [
    'core/memory.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/strings/fuzzy_match.c',
    'core/vector.c',
    'game/game_strings/text.c',
  ],
  'deps': [dep_pcre2],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8'],
}

unit_tests += {
  'name': 'trx/core/bson',
  'engine': [
    'core/bson/parse.c',
    'core/bson/write.c',
    'core/json/base.c',
    'core/memory.c',
    'core/result.c',
  ],
  'src': ['harness/stubs_result.c'],
}

unit_tests += {
  'name': 'trx/core/json',
  'engine': [
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/write.c',
    'core/memory.c',
  ],
}

unit_tests += {
  'name': 'trx/core/json/util/read_io',
  'engine': [
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/read_io.c',
    'core/json/write.c',
    'core/memory.c',
    'core/result.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
  ],
  'src': ['harness/stubs_result.c'],
  'deps': [dep_pcre2],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8'],
}

unit_tests += {
  'name': 'trx/core/handle',
  'engine': ['core/handle.c'],
}

# core/filesystem formats paths with core/strings, so PCRE2 comes along, and it
# stats open files through POSIX, which -std=c2x alone hides.
# The TRXI canonical transcoders parse the game-neutral records and rebuild
# them per game; they lean on core/file for the parse and core/vector for the
# mesh pointer remap, and on nothing of the engine.
unit_tests += {
  'name': 'trx/game/inject/canonical',
  'engine': [
    'core/result.c',
    'core/file.c',
    'core/filesystem.c',
    'core/memory.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
    'game/inject/canonical.c',
  ],
  'src': ['harness/stubs_result.c'],
  'deps': [dep_pcre2],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8', '-D_DEFAULT_SOURCE'],
}

# The pathing chunk widens the overlap index of the boxes the level loaded,
# which are faked here.
unit_tests += {
  'name': 'trx/game/inject/data/pathing',
  'engine': [
    'core/result.c',
    'core/file.c',
    'core/filesystem.c',
    'core/memory.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
    'game/inject/data/pathing.c',
  ],
  'src': ['harness/stubs_result.c'],
  'deps': [dep_pcre2],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8', '-D_DEFAULT_SOURCE'],
}

# The mesh face edits rotate and add the faces of a mesh, which is faked here
# with the object lookups that lead to it.
unit_tests += {
  'name': 'trx/game/inject/editors/meshes',
  'engine': [
    'core/result.c',
    'core/file.c',
    'core/filesystem.c',
    'core/memory.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
    'game/inject/editors/meshes.c',
  ],
  'src': ['harness/stubs_result.c'],
  'deps': [dep_pcre2],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8', '-D_DEFAULT_SOURCE'],
}

unit_tests += {
  'name': 'trx/core/file',
  'engine': [
    'core/result.c',
    'core/file.c',
    'core/filesystem.c',
    'core/memory.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
  ],
  'src': ['harness/stubs_result.c'],
  'deps': [dep_pcre2],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8', '-D_DEFAULT_SOURCE'],
}

unit_tests += {
  'name': 'trx/core/filesystem',
  'engine': [
    'core/result.c',
    'core/file.c',
    'core/filesystem.c',
    'core/memory.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
  ],
  'src': ['harness/stubs_result.c'],
  'deps': [dep_pcre2],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8', '-D_DEFAULT_SOURCE'],
}

unit_tests += {
  'name': 'trx/core/vfs',
  'engine': [
    'core/result.c',
    'core/file.c',
    'core/filesystem.c',
    'core/memory.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/memory.c',
  ],
  'src': ['harness/stubs_result.c'],
  'deps': [dep_pcre2],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8', '-D_DEFAULT_SOURCE'],
}

unit_tests += {
  'name': 'trx/core/vfs/zip',
  'engine': [
    'core/result.c',
    'core/file.c',
    'core/filesystem.c',
    'core/memory.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/zip.c',
  ],
  'src': ['harness/stubs_result.c'],
  'deps': [dep_pcre2, dep_zlib],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8', '-D_DEFAULT_SOURCE'],
}

unit_tests += {
  'name': 'trx/game/items/actions',
  'engine': ['core/memory.c', 'game/catalog/table.c', 'game/items/actions/common.c'],
  'src': ['harness/stubs_catalog.c'],
}

unit_tests += {
  'name': 'trx/game/items/trigger',
  'engine': ['game/items/trigger.c', 'version.c'],
  'deps': [dep_mathlibrary],
}

unit_tests += {
  'name': 'trx/game/game_flow/inventory',
  'engine': ['core/memory.c', 'game/catalog/table.c', 'game/game_flow/inventory.c'],
  'src': ['harness/stubs_catalog.c'],
}

unit_tests += {
  'name': 'trx/game/savegame/resume',
  'src': ['fakes/lua_store.c'],
  'engine': [
    'game/savegame/resume.c',
    'game/savegame/vars.c',
    'game/waypoint.c',
    'core/memory.c',
  ],
}

unit_tests += {
  'name': 'trx/game/console/completion',
  'engine': [
    'core/completion.c',
    'game/console/completion.c',
    'game/console/registry.c',
    'core/memory.c',
    'core/result.c',
    'core/subsystem.c',
    'core/vector.c',
  ],
  'src': ['harness/stubs_result.c'],
}

unit_tests += {
  'name': 'trx/core/completion',
  'engine': ['core/completion.c', 'core/memory.c', 'core/vector.c'],
}

unit_tests += {
  'name': 'trx/core/strings/common',
  'engine': [
    'core/memory.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
  ],
  'deps': [dep_pcre2],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8'],
}

unit_tests += {
  'name': 'trx/core/strings/fuzzy_match',
  'engine': [
    'core/memory.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/strings/fuzzy_match.c',
    'core/vector.c',
  ],
  'deps': [dep_pcre2],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8'],
}

unit_tests += {
  'name': 'trx/game/lua/field',
  'bundles': [b_value],
  'engine': ['game/lua/field.c'],
}

# One option: what it holds, and the stack that holds it away from that. What is
# not here is everything around it - no registry, no settings file, no game.
unit_tests += {
  'name': 'trx/config/option',
  'bundles': [b_value],
  'engine': ['config/option.c'],
}

# Writing a setting through the value it is stated as. The registry and the
# options are real; the settings file and the sections are not reached.
unit_tests += {
  'name': 'trx/config/common',
  'bundles': [b_value],
  'engine': [
    'config/common.c',
    'config/option.c',
    'config/priv.c',
    'config/registry.c',
    'config/legacy.c',
    'config/section.c',
    'core/event_manager.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/result.c',
    'core/subsystem.c',
    'version.c',
  ],
  'src': ['harness/stubs_config_file.c', 'harness/stubs_result.c'],
}

# The migrations that carry an older release's settings file forward. They
# write to g_Config and to nothing else, so the config layer above them is not
# here - no option map, no settings file.
unit_tests += {
  'name': 'trx/config/legacy',
  'engine': [
    'config/legacy.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/memory.c',
    'version.c',
  ],
}

unit_tests += {
  'name': 'trx/game/mods/switch',
  'engine': [
    'core/json/base.c',
    'core/json/parse.c',
    'core/memory.c',
    'game/mods/switch.c',
  ],
}

# How the settings file carries the options that sit at their whole path. The
# registry, the sections and the file reader are stood up by the test.
unit_tests += {
  'name': 'trx/config/file',
  'bundles': [b_value],
  'engine': [
    'config/file.c',
    'config/option.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/value.c',
    'core/json/write.c',
    'core/result.c',
    'core/subsystem.c',
  ],
  'src': ['harness/stubs_result.c'],
}

# The name<->value registry the Lua enum bridge reflects, and the dynamic
# registry keyed on an opaque token. Both are narrower than b_value, so they
# stand up only the half they are named for.
unit_tests += {
  'name': 'trx/core/enum_map',
  'engine': ['core/enum_map.c', 'core/memory.c', 'core/vector.c'],
  'src': ['harness/stubs_enum_map.c'],
}

unit_tests += {
  'name': 'trx/core/dynamic_enum',
  'engine': ['core/dynamic_enum.c', 'core/memory.c', 'core/vector.c'],
  'src': ['harness/stubs_enum_map.c'],
}

unit_tests += {
  'name': 'trx/core/value',
  'bundles': [b_value],
}

unit_tests += {
  'name': 'trx/game/lua/capi/enum',
  'bundles': [b_value],
  'src': ['harness/stubs_catalog.c'],
  'engine': [
    'game/lua/capi/enum.c',
    'game/lua/registry.c',
    'game/lua/utils/args.c',
    'game/lua/utils/caller.c',
    'game/lua/utils/module.c',
    'game/lua/utils/value.c',
  ],
  'deps': [dep_lua],
}

unit_tests += {
  'name': 'trx/game/lua/common',
  'engine': [
    'core/dynamic_enum.c',
    'core/enum_map.c',
    'core/memory.c',
    'core/result.c',
    'core/value.c',
    'core/vector.c',
    'game/lua/capi/events.c',
    'game/lua/common.c',
    'game/lua/events/manager.c',
    'game/lua/registry.c',
    'game/lua/scripts.c',
    'game/lua/utils/args.c',
    'game/lua/utils/caller.c',
    'game/lua/utils/module.c',
    'game/lua/utils/value.c',
  ],
  'src': [
    'harness/stubs_catalog.c',
    'harness/stubs_console.c',
    'harness/stubs_enum_map.c',
    'harness/stubs_game_script.c',
    'harness/stubs_result.c',
  ],
  'deps': [dep_lua],
}

unit_tests += {
  'name': 'trx/game/lua/startup',
  'src': ['harness/stubs_result.c'],
  'engine': [
    'core/file.c',
    'core/filesystem.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/write.c',
    'core/memory.c',
    'core/result.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/zip.c',
    'game/game_strings/text.c',
    'game/lua/startup.c',
    'game/mods.c',
  ],
  'deps': [dep_lua, dep_pcre2, dep_zlib],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8', '-D_DEFAULT_SOURCE'],
}

# The sandbox depends on nothing but Lua, so the wall the engine stands up at
# boot stands up here against a bare state - no modules, no engine.
unit_tests += {
  'name': 'trx/game/lua/sandbox',
  'engine': ['game/lua/sandbox.c'],
  'deps': [dep_lua],
}

# The guard reads nothing but Lua and the clock, and the test supplies the
# clock itself, stepped by hand, so the budget runs out deterministically.
unit_tests += {
  'name': 'trx/game/lua/guard',
  'engine': ['game/lua/guard.c'],
  'deps': [dep_lua],
}

# field.c and lua/struct.c are leaf modules, so the reflection layer and the
# Lua bridge can be exercised against a synthetic struct type.
unit_tests += {
  'name': 'trx/game/lua/capi/struct',
  'bundles': [b_value],
  'src': ['harness/stubs_catalog.c'],
  'engine': [
    'core/handle.c',
    'game/lua/capi/struct.c',
    'game/lua/field.c',
    'game/lua/registry.c',
    'game/lua/struct.c',
    'game/lua/utils/args.c',
    'game/lua/utils/caller.c',
    'game/lua/utils/module.c',
    'game/lua/utils/value.c',
  ],
  'deps': [dep_lua],
}

unit_tests += {
  'name': 'lua/trx/rooms',
  'bundles': [b_lua_surface, b_lua_math],
  'src': [
    'harness/stubs_console.c',
    'fakes/level.c',
    'fakes/rooms.c',
    'fakes/items.c',
    'fakes/lara.c',
  ],
  'engine': [
    'game/lua/capi/events.c',
    'game/lua/capi/items.c',
    'game/lua/capi/rooms.c',
    'game/lua/events/manager.c',
  ],
}

unit_tests += {
  'name': 'lua/trx/items',
  'bundles': [b_lua_surface, b_lua_strings, b_lua_math],
  'src': ['harness/stubs_console.c', 'fakes/items.c', 'fakes/lara.c'],
  'engine': [
    'game/lua/capi/catalog.c',
    'game/lua/capi/events.c',
    'game/lua/capi/items.c',
    'game/lua/capi/objects.c',
    'game/lua/events/manager.c',
  ],
}

# The same surface, taken through the two boot steps the other suites stop
# short of: the seal, and hardening the globals.
unit_tests += {
  'name': 'lua/boot',
  'bundles': [b_lua_surface, b_lua_math],
  'src': ['fakes/items.c', 'fakes/lara.c'],
  'engine': ['game/lua/capi/items.c'],
}

# No fake engine: the real trig tables are the thing under test.
unit_tests += {
  'name': 'lua/trx/math',
  'bundles': [b_lua_surface, b_lua_math],
}

# Signals: what they hold and when they say so. The config layer stands here
# because a setting speaks through a signal of its own, and that is what it
# speaks with.
unit_tests += {
  'name': 'lua/trx/signal',
  'bundles': [b_lua_surface, b_config, b_lua_math, b_lua_strings],
  'src': ['fakes/level.c', 'harness/stubs_console.c', 'fakes/locale.c', 'fakes/rooms.c'],
  'engine': [
    'game/lua/capi/config.c',
    'game/lua/capi/events.c',
    'game/lua/capi/locale.c',
    'game/lua/events/manager.c',
  ],
}

# No fake engine either: the real generator is the thing under test. trx.math
# comes along for the angle unit that trx.random.angle reports in.
unit_tests += {
  'name': 'lua/trx/random',
  'bundles': [b_lua_surface, b_lua_math],
  'engine': [
    'core/result.c',
    'core/subsystem.c',
    'game/lua/capi/random.c',
    'game/random.c',
  ],
  'src': ['harness/stubs_result.c'],
}

unit_tests += {
  'name': 'lua/trx/store',
  'bundles': [b_lua_surface, b_lua_strings],
  'src': ['lua/trx/store.c'],
  'engine': [
    'core/colors.c',
    'core/json/base.c',
    'core/json/util/read_io.c',
    'core/json/util/value.c',
    'core/json/util/write_io.c',
    'game/lua/capi/store.c',
    'game/lua/store.c',
  ],
  'deps': [dep_mathlibrary],
}

unit_tests += {
  'name': 'lua/trx/ui',
  'bundles': [b_lua_surface, b_lua_math, b_config],
  'src': [
    'fakes/camera.c',
    'fakes/game.c',
    'fakes/level.c',
    'lua/trx/ui.c',
    'fakes/objects.c',
    'fakes/snapshot_slots.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/vfs.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/locale.c',
    'fakes/rooms.c',
  ],
  'engine': [
    'config/enum.c',
    'core/event_manager.c',
    'core/handle.c',
    'game/lua/capi/config.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/events/manager.c',
    'game/lua/events/ui.c',
    'game/ui/common.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
}

unit_tests += {
  'name': 'lua/trx/assault',
  'bundles': [b_lua_surface],
  'src': ['fakes/assault.c'],
  'engine': ['game/lua/capi/assault.c'],
}

# rooms rides along: trx.camera.room hands back a trx.rooms.Room.
unit_tests += {
  'name': 'lua/trx/camera',
  'bundles': [b_lua_surface, b_lua_math],
  'src': [
    'harness/stubs_console.c',
    'fakes/camera.c',
    'fakes/level.c',
    'fakes/rooms.c',
    # for Room_GetIndexFromPos, which rooms.c reaches for
    'fakes/items.c',
  ],
  'engine': [
    'game/lua/capi/camera.c',
    'game/lua/capi/rooms.c',
  ],
}

unit_tests += {
  'name': 'lua/trx/music',
  'bundles': [b_lua_surface],
  'src': ['fakes/music.c'],
  'engine': ['game/lua/capi/music.c'],
}

unit_tests += {
  'name': 'lua/trx/strings',
  'bundles': [b_lua_surface, b_lua_strings],
}

unit_tests += {
  'name': 'lua/trx/files',
  'bundles': [b_lua_surface],
  'src': ['fakes/files.c', 'fakes/path.c'],
}

unit_tests += {
  'name': 'lua/trx/path',
  'bundles': [b_lua_surface],
  'src': ['fakes/path.c'],
}

# The encoder is pure Lua, but decoding is the engine's own reader, and a file
# is named with a path, so the two are stood up together.
unit_tests += {
  'name': 'lua/trx/json',
  'bundles': [b_lua_surface],
  'src': ['fakes/files.c', 'fakes/path.c'],
  'engine': [
    'core/json/base.c',
    'core/json/parse.c',
    'game/lua/capi/json.c',
  ],
}

# The parser is pure Lua, but it leans on the real fuzzy matcher out of
# trx.strings, so the two are stood up together.
unit_tests += {
  'name': 'lua/trx/argparse',
  'bundles': [b_lua_surface, b_lua_strings, b_lua_events],
  'src': ['fakes/locale.c'],
  'engine': ['game/lua/capi/locale.c'],
}

unit_tests += {
  'name': 'lua/trx/sound',
  'bundles': [b_lua_surface],
  'src': ['fakes/sound.c'],
  'engine': ['game/lua/capi/sound.c'],
}

unit_tests += {
  'name': 'lua/trx/stats',
  'bundles': [b_lua_surface, b_lua_events],
  'src': ['harness/stubs_console.c', 'fakes/camera.c', 'fakes/game.c', 'fakes/stats.c'],
  'engine': ['game/lua/capi/game.c', 'game/lua/capi/stats.c'],
}

unit_tests += {
  'name': 'lua/trx/locale',
  'bundles': [b_lua_surface, b_lua_events, b_lua_strings],
  'src': ['fakes/locale.c'],
  'engine': ['game/lua/capi/locale.c'],
}

unit_tests += {
  'name': 'lua/trx/lua',
  'bundles': [b_lua_surface],
  'src': ['fakes/lua.c'],
  'engine': ['game/lua/capi/lua.c'],
}

# The engine under the bridge is the real spatial query and the real event
# registry, so the suite says whether the zones work rather than whether the
# module repeats what we meant.
unit_tests += {
  'name': 'lua/trx/zones',
  'bundles': [b_lua_surface, b_lua_math],
  'src': ['fakes/level.c',
    'harness/stubs_console.c',
    'fakes/items.c',
    'fakes/rooms.c',
    'fakes/lara.c',
    'fakes/camera.c',
  ],
  'engine': [
    'game/lua/capi/camera.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/events.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/rooms.c',
    'game/lua/events/manager.c',
  ],
}

unit_tests += {
  'name': 'lua/trx/weather',
  'bundles': [b_lua_surface],
  'src': ['fakes/weather.c'],
  'engine': ['game/lua/capi/weather.c'],
}

unit_tests += {
  'name': 'lua/trx/games',
  'bundles': [b_lua_surface],
  'engine': ['game/lua/capi/games.c'],
}

unit_tests += {
  'name': 'lua/trx/mods',
  'bundles': [b_lua_surface, b_config, b_lua_math, b_lua_strings],
  'src': ['fakes/level.c', 'harness/stubs_console.c', 'fakes/locale.c', 'fakes/rooms.c'],
  'engine': [
    'game/lua/capi/config.c',
    'game/lua/capi/events.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/mods.c',
    'game/lua/events/manager.c',
  ],
}

unit_tests += {
  'name': 'lua/trx/savegame',
  'bundles': [b_lua_surface],
  'engine': ['game/lua/capi/savegame.c'],
}

unit_tests += {
  'name': 'lua/trx/ui/layers',
  'bundles': [b_lua_surface, b_lua_math, b_config],
  'src': [
    'fakes/input.c',
    'fakes/camera.c',
    'fakes/game.c',
    'fakes/level.c',
    'fakes/objects.c',
    'fakes/snapshot_slots.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/vfs.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/locale.c',
    'fakes/rooms.c',
  ],
  'engine': [
    'config/enum.c',
    'core/event_manager.c',
    'core/handle.c',
    'game/lua/capi/config.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/input.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/events/manager.c',
    'game/lua/events/ui.c',
    'game/ui/common.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
}

unit_tests += {
  'name': 'lua/trx/ui/screens',
  'bundles': [b_lua_surface, b_lua_math, b_config],
  'src': [
    'harness/takeover_args.c',
    'fakes/input.c',
    'fakes/camera.c',
    'fakes/game.c',
    'fakes/level.c',
    'fakes/objects.c',
    'fakes/snapshot_slots.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/vfs.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/locale.c',
    'fakes/rooms.c',
  ],
  'engine': [
    'config/enum.c',
    'core/event_manager.c',
    'core/handle.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/config.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/input.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/screens.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/events/manager.c',
    'game/lua/events/ui.c',
    'game/lua/hooks/screens.c',
    'game/ui/common.c',
    'game/ui/takeover.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
}

unit_tests += {
  'name': 'lua/trx/input',
  'bundles': [b_lua_surface, b_lua_events],
  'src': ['harness/stubs_console.c'],
  'engine': ['config/enum.c', 'game/lua/capi/input.c'],
}

# No stubs: fakes/log.c provides Log_Message itself, because which line
# the log blames is the thing under test.
unit_tests += {
  'name': 'lua/trx/log',
  'bundles': [b_lua_surface],
  'src': ['fakes/log.c'],
  'engine': ['game/lua/capi/log.c'],
  'stubs': false,
}

unit_tests += {
  'name': 'lua/trx/game',
  'bundles': [b_lua_surface, b_lua_events],
  'src': ['harness/stubs_console.c', 'fakes/camera.c', 'fakes/game.c'],
  'engine': [
    'core/json/base.c',
    'core/json/parse.c',
    'game/lua/capi/game.c',
    'game/lua/capi/json.c',
  ],
}

unit_tests += {
  'name': 'lua/trx/objects',
  'bundles': [b_lua_surface, b_lua_strings],
  'src': ['fakes/items.c', 'fakes/lara.c', 'harness/stubs_console.c'],
  'engine': [
    'game/lua/capi/catalog.c',
    'game/lua/capi/items.c',
    'game/lua/capi/objects.c',
    'game/lua/hooks/objects.c',
  ],
}

# The catalog rides along: the weapons a script names are its enum.
unit_tests += {
  'name': 'lua/trx/inventory',
  'bundles': [b_lua_surface, b_lua_events, b_lua_math, b_matrix],
  'src': ['harness/stubs_console.c', 'fakes/game.c', 'fakes/lara.c', 'fakes/items.c'],
  'engine': [
    'game/lua/capi/catalog.c',
    'game/lua/capi/inventory.c',
    'game/lua/capi/items.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
  ],
}

# The weapon table is the engine's own; the fake stands in for the gun code the
# bridges ask which pickup a weapon is and what it is drawn from.
unit_tests += {
  'name': 'lua/trx/weapons',
  'bundles': [b_lua_surface, b_lua_math],
  'src': ['harness/stubs_console.c', 'fakes/lara.c', 'fakes/items.c'],
  'engine': [
    'game/lua/capi/catalog.c',
    'game/lua/capi/items.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
  ],
}

unit_tests += {
  'name': 'lua/trx/lara',
  'bundles': [b_lua_surface, b_lua_math, b_lua_events],
  'src': [
    'harness/stubs_console.c',
    'fakes/level.c',
    'fakes/lara.c',
    'fakes/items.c',
  ],
  'engine': [
    'game/lua/capi/catalog.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
  ],
}

# The catalogs are real ENUM_MAP enums out of the real trx/game/enum.c. Only
# the slot mapping, which a game loads from a CSV, is faked.
unit_tests += {
  'name': 'lua/trx/catalog',
  'bundles': [b_lua_surface],
  'engine': ['game/lua/capi/catalog.c'],
}

unit_tests += {
  'name': 'lua/trx/config',
  'bundles': [b_lua_surface, b_config, b_lua_math, b_lua_strings],
  'src': [
    'fakes/level.c',
    'harness/stubs_console.c',
    'harness/stubs_item_action.c',
    'fakes/locale.c',
  ],
  'engine': [
    'game/lua/capi/config.c',
    'game/lua/capi/events.c',
    'game/lua/capi/locale.c',
    'game/lua/events/manager.c',
  ],
}

unit_tests += {
  'name': 'lua/trx/console',
  'bundles': [b_lua_surface, b_console, b_lua_strings, b_lua_events],
}

# The help command, which the console module registers and composes from the
# same parser a command answers --help from. It needs nothing the console
# itself does not.
unit_tests += {
  'name': 'lua/commands/help',
  'bundles': [b_lua_surface, b_console, b_lua_strings, b_lua_events],
}

# The copy command, which runs another command and copies what it prints. It
# needs nothing the console itself does not.
unit_tests += {
  'name': 'lua/commands/copy',
  'bundles': [b_lua_surface, b_console, b_lua_strings, b_lua_events],
}

# A console command written in Lua, exercised through the console that
# dispatches it. Everything the command touches is a real bridge, so the test
# says whether the command works, not whether it was written the way we
# expected.
# The version command, exercised through the console that dispatches it. It
# reads what the build calls itself and logs it, so the test watches the log.
unit_tests += {
  'name': 'lua/commands/version',
  'bundles': [b_lua_surface, b_console, b_lua_events],
  'src': ['fakes/camera.c', 'fakes/game.c'],
  'engine': ['game/lua/capi/game.c'],
}

unit_tests += {
  'name': 'lua/commands/heal',
  'bundles': [b_lua_surface, b_console, b_lua_math, b_lua_events],
  'src': ['fakes/level.c', 'fakes/camera.c', 'fakes/game.c', 'fakes/items.c', 'fakes/lara.c'],
  'engine': [
    'game/lua/capi/game.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
  ],
}

# The commands with non-trivial arguments, exercised through the console. Name
# matching goes through fakes/strings.c, a pcre2-free stand-in, so these
# stay light: the real matcher is covered by lua_strings and lua_argparse.
unit_tests += {
  'name': 'lua/commands/play_level',
  'bundles': [b_lua_surface, b_console, b_lua_events],
  'src': ['fakes/camera.c', 'fakes/game.c', 'fakes/strings.c'],
  'engine': ['game/lua/capi/game.c'],
}

unit_tests += {
  'name': 'lua/commands/restart_level',
  'bundles': [b_lua_surface, b_console, b_lua_events],
  'src': ['fakes/camera.c', 'fakes/game.c', 'fakes/savegame.c'],
  'engine': ['game/lua/capi/game.c'],
}

unit_tests += {
  'name': 'lua/commands/music',
  'bundles': [b_lua_surface, b_console, b_lua_events],
  'src': ['fakes/music.c', 'fakes/strings.c'],
  'engine': ['game/lua/capi/music.c'],
}

unit_tests += {
  'name': 'lua/commands/load_game',
  'bundles': [b_lua_surface, b_console, b_lua_events],
  'src': ['fakes/savegame.c'],
}

unit_tests += {
  'name': 'lua/commands/rule',
  'bundles': [b_lua_surface, b_console, b_lua_strings, b_lua_events],
  'engine': ['game/lua/capi/rules.c', 'game/rules.c'],
}

unit_tests += {
  'name': 'lua/commands/secret',
  'bundles': [b_lua_surface, b_console, b_lua_strings, b_lua_events],
  'src': ['fakes/camera.c', 'fakes/game.c', 'fakes/stats.c'],
  'engine': ['game/lua/capi/game.c', 'game/lua/capi/stats.c'],
}

unit_tests += {
  'name': 'lua/commands/kill',
  'bundles': [b_lua_surface, b_console, b_lua_math, b_lua_strings, b_lua_events],
  'src': [
    'fakes/level.c',
    'fakes/camera.c',
    'fakes/creatures.c',
    'fakes/game.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/sound.c',
  ],
  'engine': [
    'game/lua/capi/catalog.c',
    'game/lua/capi/creatures.c',
    'game/lua/capi/game.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/sound.c',
  ],
}

unit_tests += {
  'name': 'lua/commands/give',
  'bundles': [
    b_lua_surface, b_console, b_lua_math, b_lua_strings, b_lua_events,
    b_matrix,
  ],
  'src': [
    'fakes/level.c',
    'fakes/camera.c',
    'fakes/game.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/overlay.c',
    'fakes/sound.c',
    'fakes/ui_menu.c',
  ],
  'engine': [
    'game/lua/capi/catalog.c',
    'game/lua/capi/game.c',
    'game/lua/capi/inventory.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/overlay.c',
    'game/lua/capi/sound.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
  ],
}

unit_tests += {
  'name': 'modules/timer',
  'bundles': [b_lua_surface, b_lua_math, b_lua_strings, b_matrix],
  'src': [
    'harness/screen_module.c',
    'harness/takeover_args.c',
    'harness/stubs_config_file.c',
    'fakes/camera.c',
    'fakes/creatures.c',
    'fakes/cutseq.c',
    'fakes/game.c',
    'fakes/input.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/level.c',
    'fakes/locale.c',
    'fakes/overlay.c',
    'fakes/savegame.c',
    'fakes/snapshot_slots.c',
    'fakes/sound.c',
    'fakes/rooms.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/ui_menu.c',
  ],
  'engine': [
    'config/common.c',
    'config/enum.c',
    'config/legacy.c',
    'config/map.c',
    'config/option.c',
    'config/option_text.c',
    'config/priv.c',
    'config/registry.c',
    'config/section.c',
    'core/colors.c',
    'core/event_manager.c',
    'core/file.c',
    'core/filesystem.c',
    'core/handle.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/util/read_io.c',
    'core/json/write.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/memory.c',
    'core/vfs/zip.c',
    'game/lua/capi/camera.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/config.c',
    'game/lua/capi/cutscenes.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/games.c',
    'game/lua/capi/input.c',
    'game/lua/capi/inventory.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/overlay.c',
    'game/lua/capi/rooms.c',
    'game/lua/capi/rules.c',
    'game/lua/capi/screens.c',
    'game/lua/capi/sound.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
    'game/lua/events/manager.c',
    'game/lua/hooks/screens.c',
    'game/lua/events/ui.c',
    'game/rules.c',
    'game/ui/common.c',
    'game/ui/takeover.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
  'args': ['-D_DEFAULT_SOURCE'],
  'stubs': false,
  'deps': [dep_zlib],
}

unit_tests += {
  'name': 'modules/ui/hud/assault',
  'bundles': [b_lua_surface, b_lua_math, b_lua_strings],
  'runs': [
    {'suffix': '', 'env': []},
    {'suffix': '.tr2', 'env': ['TRX_TEST_TR_VERSION=2']},
  ],
  'src': [
    'harness/stubs_config_file.c',
    'harness/stubs_console.c',
    'fakes/assault.c',
    'fakes/camera.c',
    'fakes/game.c',
    'fakes/level.c',
    'fakes/locale.c',
    'fakes/objects.c',
    'fakes/rooms.c',
    'fakes/snapshot_slots.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
  ],
  'engine': [
    'config/common.c',
    'config/enum.c',
    'config/legacy.c',
    'config/map.c',
    'config/option.c',
    'config/option_text.c',
    'config/priv.c',
    'config/registry.c',
    'config/section.c',
    'core/colors.c',
    'core/event_manager.c',
    'core/file.c',
    'core/filesystem.c',
    'core/handle.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/util/read_io.c',
    'core/json/write.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/zip.c',
    'game/lua/capi/assault.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/config.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/events/manager.c',
    'game/lua/events/ui.c',
    'game/ui/common.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
  'args': ['-D_DEFAULT_SOURCE'],
  'stubs': false,
  'deps': [dep_zlib],
}

unit_tests += {
  'name': 'modules/ui/hud/overlay',
  'bundles': [b_lua_surface, b_lua_math, b_lua_strings, b_matrix],
  'src': [
    'harness/stubs_config_file.c',
    'harness/stubs_console.c',
    'fakes/camera.c',
    'fakes/creatures.c',
    'fakes/cutseq.c',
    'fakes/game.c',
    'fakes/input.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/level.c',
    'fakes/locale.c',
    'fakes/overlay.c',
    'fakes/rooms.c',
    'fakes/snapshot_slots.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/ui_menu.c',
  ],
  'engine': [
    'config/common.c',
    'config/enum.c',
    'config/legacy.c',
    'config/map.c',
    'config/option.c',
    'config/option_text.c',
    'config/priv.c',
    'config/registry.c',
    'config/section.c',
    'core/colors.c',
    'core/event_manager.c',
    'core/file.c',
    'core/filesystem.c',
    'core/handle.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/util/read_io.c',
    'core/json/write.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/zip.c',
    'game/lua/capi/camera.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/config.c',
    'game/lua/capi/cutscenes.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/input.c',
    'game/lua/capi/inventory.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/overlay.c',
    'game/lua/capi/rooms.c',
    'game/lua/capi/rules.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
    'game/lua/events/manager.c',
    'game/lua/events/ui.c',
    'game/rules.c',
    'game/ui/common.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
  'args': ['-D_DEFAULT_SOURCE'],
  'stubs': false,
  'deps': [dep_zlib],
}

unit_tests += {
  'name': 'modules/ui/screens/passport',
  'bundles': [b_lua_surface, b_lua_math, b_lua_strings, b_matrix],
  'src': [
    'harness/screen_module.c',
    'harness/takeover_args.c',
    'harness/stubs_config_file.c',
    'fakes/camera.c',
    'fakes/creatures.c',
    'fakes/cutseq.c',
    'fakes/game.c',
    'fakes/input.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/level.c',
    'fakes/locale.c',
    'fakes/overlay.c',
    'fakes/savegame.c',
    'fakes/snapshot_slots.c',
    'fakes/sound.c',
    'fakes/rooms.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/ui_menu.c',
  ],
  'engine': [
    'config/common.c',
    'config/enum.c',
    'config/legacy.c',
    'config/map.c',
    'config/option.c',
    'config/option_text.c',
    'config/priv.c',
    'config/registry.c',
    'config/section.c',
    'core/colors.c',
    'core/event_manager.c',
    'core/file.c',
    'core/filesystem.c',
    'core/handle.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/util/read_io.c',
    'core/json/write.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/memory.c',
    'core/vfs/zip.c',
    'game/lua/capi/camera.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/config.c',
    'game/lua/capi/cutscenes.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/games.c',
    'game/lua/capi/input.c',
    'game/lua/capi/inventory.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/overlay.c',
    'game/lua/capi/rooms.c',
    'game/lua/capi/rules.c',
    'game/lua/capi/screens.c',
    'game/lua/capi/sound.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
    'game/lua/events/manager.c',
    'game/lua/hooks/screens.c',
    'game/lua/events/ui.c',
    'game/rules.c',
    'game/ui/common.c',
    'game/ui/takeover.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
  'args': ['-D_DEFAULT_SOURCE'],
  'stubs': false,
  'deps': [dep_zlib],
}

unit_tests += {
  'name': 'modules/ui/screens/pause',
  'bundles': [b_lua_surface, b_lua_math, b_lua_strings, b_matrix],
  'src': [
    'harness/screen_module.c',
    'harness/takeover_args.c',
    'harness/stubs_config_file.c',
    'fakes/camera.c',
    'fakes/creatures.c',
    'fakes/cutseq.c',
    'fakes/game.c',
    'fakes/input.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/level.c',
    'fakes/locale.c',
    'fakes/overlay.c',
    'fakes/savegame.c',
    'fakes/snapshot_slots.c',
    'fakes/sound.c',
    'fakes/rooms.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/ui_menu.c',
  ],
  'engine': [
    'config/common.c',
    'config/enum.c',
    'config/legacy.c',
    'config/map.c',
    'config/option.c',
    'config/option_text.c',
    'config/priv.c',
    'config/registry.c',
    'config/section.c',
    'core/colors.c',
    'core/event_manager.c',
    'core/file.c',
    'core/filesystem.c',
    'core/handle.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/util/read_io.c',
    'core/json/write.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/memory.c',
    'core/vfs/zip.c',
    'game/lua/capi/camera.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/config.c',
    'game/lua/capi/cutscenes.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/games.c',
    'game/lua/capi/input.c',
    'game/lua/capi/inventory.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/overlay.c',
    'game/lua/capi/rooms.c',
    'game/lua/capi/rules.c',
    'game/lua/capi/screens.c',
    'game/lua/capi/sound.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
    'game/lua/events/manager.c',
    'game/lua/hooks/screens.c',
    'game/lua/events/ui.c',
    'game/rules.c',
    'game/ui/common.c',
    'game/ui/takeover.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
  'args': ['-D_DEFAULT_SOURCE'],
  'stubs': false,
  'deps': [dep_zlib],
}

# The cookbook in docs/trx/lua/examples, run as the level scripts it shows,
# so that every example the guide prints is one that works.
unit_tests += {
  'name': 'docs/examples',
  'bundles': [b_lua_surface, b_lua_math, b_lua_strings, b_matrix],
  'src': [
    'harness/screen_module.c',
    'harness/takeover_args.c',
    'harness/stubs_config_file.c',
    'fakes/camera.c',
    'fakes/creatures.c',
    'fakes/cutseq.c',
    'fakes/game.c',
    'fakes/input.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/level.c',
    'fakes/locale.c',
    'fakes/overlay.c',
    'fakes/savegame.c',
    'fakes/snapshot_slots.c',
    'fakes/sound.c',
    'fakes/rooms.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/ui_menu.c',
  ],
  'engine': [
    'config/common.c',
    'config/enum.c',
    'config/legacy.c',
    'config/map.c',
    'config/option.c',
    'config/option_text.c',
    'config/priv.c',
    'config/registry.c',
    'config/section.c',
    'core/colors.c',
    'core/event_manager.c',
    'core/file.c',
    'core/filesystem.c',
    'core/handle.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/util/read_io.c',
    'core/json/write.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/memory.c',
    'core/vfs/zip.c',
    'game/lua/capi/camera.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/config.c',
    'game/lua/capi/cutscenes.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/games.c',
    'game/lua/capi/input.c',
    'game/lua/capi/inventory.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/overlay.c',
    'game/lua/capi/rooms.c',
    'game/lua/capi/rules.c',
    'game/lua/capi/screens.c',
    'game/lua/capi/sound.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
    'game/lua/events/manager.c',
    'game/lua/hooks/screens.c',
    'game/lua/events/ui.c',
    'game/rules.c',
    'game/ui/common.c',
    'game/ui/takeover.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
  'args': ['-D_DEFAULT_SOURCE'],
  'stubs': false,
  'deps': [dep_zlib],
}

unit_tests += {
  'name': 'modules/ui/screens/stats',
  'bundles': [b_lua_surface, b_lua_math, b_lua_strings, b_matrix],
  'src': [
    'harness/screen_module.c',
    'harness/takeover_args.c',
    'harness/stubs_config_file.c',
    'fakes/assault.c',
    'fakes/camera.c',
    'fakes/creatures.c',
    'fakes/cutseq.c',
    'fakes/game.c',
    'fakes/input.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/level.c',
    'fakes/locale.c',
    'fakes/overlay.c',
    'fakes/savegame.c',
    'fakes/snapshot_slots.c',
    'fakes/sound.c',
    'fakes/stats.c',
    'fakes/rooms.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/ui_menu.c',
  ],
  'engine': [
    'config/common.c',
    'config/enum.c',
    'config/legacy.c',
    'config/map.c',
    'config/option.c',
    'config/option_text.c',
    'config/priv.c',
    'config/registry.c',
    'config/section.c',
    'core/colors.c',
    'core/event_manager.c',
    'core/file.c',
    'core/filesystem.c',
    'core/handle.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/util/read_io.c',
    'core/json/write.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/memory.c',
    'core/vfs/zip.c',
    'game/lua/capi/assault.c',
    'game/lua/capi/camera.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/config.c',
    'game/lua/capi/cutscenes.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/games.c',
    'game/lua/capi/input.c',
    'game/lua/capi/inventory.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/overlay.c',
    'game/lua/capi/rooms.c',
    'game/lua/capi/rules.c',
    'game/lua/capi/screens.c',
    'game/lua/capi/sound.c',
    'game/lua/capi/stats.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
    'game/lua/events/manager.c',
    'game/lua/hooks/screens.c',
    'game/lua/events/ui.c',
    'game/rules.c',
    'game/ui/common.c',
    'game/ui/takeover.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
  'args': ['-D_DEFAULT_SOURCE'],
  'stubs': false,
  'deps': [dep_zlib],
}

unit_tests += {
  'name': 'modules/ui/screens/globe',
  'bundles': [b_lua_surface, b_lua_math, b_lua_strings, b_matrix],
  'src': [
    'harness/screen_module.c',
    'harness/takeover_args.c',
    'harness/stubs_config_file.c',
    'fakes/assault.c',
    'fakes/camera.c',
    'fakes/creatures.c',
    'fakes/cutseq.c',
    'fakes/game.c',
    'fakes/input.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/level.c',
    'fakes/locale.c',
    'fakes/overlay.c',
    'fakes/savegame.c',
    'fakes/snapshot_slots.c',
    'fakes/sound.c',
    'fakes/stats.c',
    'fakes/rooms.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/ui_menu.c',
  ],
  'engine': [
    'config/common.c',
    'config/enum.c',
    'config/legacy.c',
    'config/map.c',
    'config/option.c',
    'config/option_text.c',
    'config/priv.c',
    'config/registry.c',
    'config/section.c',
    'core/colors.c',
    'core/event_manager.c',
    'core/file.c',
    'core/filesystem.c',
    'core/handle.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/util/read_io.c',
    'core/json/write.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/memory.c',
    'core/vfs/zip.c',
    'game/lua/capi/assault.c',
    'game/lua/capi/camera.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/config.c',
    'game/lua/capi/cutscenes.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/games.c',
    'game/lua/capi/input.c',
    'game/lua/capi/inventory.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/overlay.c',
    'game/lua/capi/rooms.c',
    'game/lua/capi/rules.c',
    'game/lua/capi/screens.c',
    'game/lua/capi/sound.c',
    'game/lua/capi/stats.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
    'game/lua/events/manager.c',
    'game/lua/hooks/screens.c',
    'game/lua/events/ui.c',
    'game/rules.c',
    'game/ui/common.c',
    'game/ui/takeover.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
  'args': ['-D_DEFAULT_SOURCE'],
  'stubs': false,
  'deps': [dep_zlib],
}

unit_tests += {
  'name': 'modules/ui/screens/level_view',
  'bundles': [b_lua_surface, b_lua_math, b_lua_strings, b_matrix],
  'src': [
    'harness/screen_module.c',
    'harness/takeover_args.c',
    'harness/stubs_config_file.c',
    'fakes/assault.c',
    'fakes/camera.c',
    'fakes/creatures.c',
    'fakes/cutseq.c',
    'fakes/game.c',
    'fakes/input.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/level.c',
    'fakes/locale.c',
    'fakes/overlay.c',
    'fakes/savegame.c',
    'fakes/snapshot_slots.c',
    'fakes/sound.c',
    'fakes/stats.c',
    'fakes/rooms.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/ui_menu.c',
  ],
  'engine': [
    'config/common.c',
    'config/enum.c',
    'config/legacy.c',
    'config/map.c',
    'config/option.c',
    'config/option_text.c',
    'config/priv.c',
    'config/registry.c',
    'config/section.c',
    'core/colors.c',
    'core/event_manager.c',
    'core/file.c',
    'core/filesystem.c',
    'core/handle.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/util/read_io.c',
    'core/json/write.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/memory.c',
    'core/vfs/zip.c',
    'game/lua/capi/assault.c',
    'game/lua/capi/camera.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/config.c',
    'game/lua/capi/cutscenes.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/games.c',
    'game/lua/capi/input.c',
    'game/lua/capi/inventory.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/overlay.c',
    'game/lua/capi/rooms.c',
    'game/lua/capi/rules.c',
    'game/lua/capi/screens.c',
    'game/lua/capi/sound.c',
    'game/lua/capi/stats.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
    'game/lua/events/manager.c',
    'game/lua/hooks/screens.c',
    'game/lua/events/ui.c',
    'game/rules.c',
    'game/ui/common.c',
    'game/ui/takeover.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
  'args': ['-D_DEFAULT_SOURCE'],
  'stubs': false,
  'deps': [dep_zlib],
}

unit_tests += {
  'name': 'modules/ui/controls_model',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/fade',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/screens/settings',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'src': ['fakes/files.c', 'fakes/mods.c', 'fakes/path.c'],
  'engine': ['game/lua/capi/json.c', 'game/lua/capi/mods.c', 'gl/enum.c'],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/ring/motion',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/scroll',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/settings/color_editor',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/settings/controls',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'src': ['fakes/path.c'],
  'engine': ['game/lua/capi/json.c', 'gl/enum.c'],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/settings/dialog',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'engine': ['gl/enum.c'],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/settings/editor',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/settings/preset_tab',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'src': ['fakes/files.c', 'fakes/path.c'],
  'engine': ['game/lua/capi/json.c'],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/settings/presets',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'src': ['fakes/files.c', 'fakes/path.c'],
  'engine': ['game/lua/capi/json.c'],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/ring/entries',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/flat_menu',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'src': ['fakes/path.c'],
  'engine': ['game/lua/capi/json.c', 'gl/enum.c'],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/flat_menu/death',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'src': ['fakes/path.c'],
  'engine': ['game/lua/capi/json.c', 'gl/enum.c'],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/flat_menu/pause',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'src': ['fakes/mods.c', 'fakes/path.c'],
  'engine': ['game/lua/capi/json.c', 'game/lua/capi/mods.c', 'gl/enum.c'],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/flat_menu/title',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'src': ['fakes/path.c'],
  'engine': ['game/lua/capi/json.c', 'gl/enum.c'],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/ring/screen',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/settings/rows',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/settings/tabs',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/value',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/widgets/color',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/widgets/row_arrows',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/widgets/tab_switch',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/widgets/text_dialog',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/widgets/window',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/screens/picture',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/ring/weapon',
  'bundles': [
    b_lua_surface,
    b_lua_math,
    b_lua_strings,
    b_matrix,
    b_screen_module,
  ],
  'stubs': false,
}

unit_tests += {
  'name': 'modules/ui/screens/combine',
  'bundles': [b_lua_surface, b_lua_math, b_lua_strings, b_matrix],
  'src': [
    'harness/screen_module.c',
    'harness/takeover_args.c',
    'harness/stubs_config_file.c',
    'fakes/assault.c',
    'fakes/camera.c',
    'fakes/creatures.c',
    'fakes/cutseq.c',
    'fakes/game.c',
    'fakes/input.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/level.c',
    'fakes/locale.c',
    'fakes/overlay.c',
    'fakes/savegame.c',
    'fakes/snapshot_slots.c',
    'fakes/sound.c',
    'fakes/stats.c',
    'fakes/rooms.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/ui_menu.c',
  ],
  'engine': [
    'config/common.c',
    'config/enum.c',
    'config/legacy.c',
    'config/map.c',
    'config/option.c',
    'config/option_text.c',
    'config/priv.c',
    'config/registry.c',
    'config/section.c',
    'core/colors.c',
    'core/event_manager.c',
    'core/file.c',
    'core/filesystem.c',
    'core/handle.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/util/read_io.c',
    'core/json/write.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/memory.c',
    'core/vfs/zip.c',
    'game/lua/capi/assault.c',
    'game/lua/capi/camera.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/config.c',
    'game/lua/capi/cutscenes.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/games.c',
    'game/lua/capi/input.c',
    'game/lua/capi/inventory.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/overlay.c',
    'game/lua/capi/rooms.c',
    'game/lua/capi/rules.c',
    'game/lua/capi/screens.c',
    'game/lua/capi/sound.c',
    'game/lua/capi/stats.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
    'game/lua/events/manager.c',
    'game/lua/hooks/screens.c',
    'game/lua/events/ui.c',
    'game/rules.c',
    'game/ui/common.c',
    'game/ui/takeover.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
  'args': ['-D_DEFAULT_SOURCE'],
  'stubs': false,
  'deps': [dep_zlib],
}

unit_tests += {
  'name': 'modules/ui/screens/examine',
  'bundles': [b_lua_surface, b_lua_math, b_lua_strings, b_matrix],
  'src': [
    'harness/screen_module.c',
    'harness/takeover_args.c',
    'harness/stubs_config_file.c',
    'fakes/assault.c',
    'fakes/camera.c',
    'fakes/creatures.c',
    'fakes/cutseq.c',
    'fakes/game.c',
    'fakes/input.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/level.c',
    'fakes/locale.c',
    'fakes/overlay.c',
    'fakes/savegame.c',
    'fakes/snapshot_slots.c',
    'fakes/sound.c',
    'fakes/stats.c',
    'fakes/rooms.c',
    'fakes/sprites.c',
    'fakes/paths.c',
    'fakes/text_wrap.c',
    'fakes/ui_draw.c',
    'fakes/ui_menu.c',
  ],
  'engine': [
    'config/common.c',
    'config/enum.c',
    'config/legacy.c',
    'config/map.c',
    'config/option.c',
    'config/option_text.c',
    'config/priv.c',
    'config/registry.c',
    'config/section.c',
    'core/colors.c',
    'core/event_manager.c',
    'core/file.c',
    'core/filesystem.c',
    'core/handle.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/util/read_io.c',
    'core/json/write.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/memory.c',
    'core/vfs/zip.c',
    'game/lua/capi/assault.c',
    'game/lua/capi/camera.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/config.c',
    'game/lua/capi/cutscenes.c',
    'game/lua/capi/events.c',
    'game/lua/capi/fade.c',
    'game/lua/capi/game.c',
    'game/lua/capi/games.c',
    'game/lua/capi/input.c',
    'game/lua/capi/inventory.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/locale.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/overlay.c',
    'game/lua/capi/rooms.c',
    'game/lua/capi/rules.c',
    'game/lua/capi/screens.c',
    'game/lua/capi/sound.c',
    'game/lua/capi/stats.c',
    'game/lua/capi/tween.c',
    'game/lua/capi/ui.c',
    'game/lua/capi/weapons.c',
    'game/lua/capi/weapons_spec.c',
    'game/lua/events/manager.c',
    'game/lua/hooks/screens.c',
    'game/lua/events/ui.c',
    'game/rules.c',
    'game/ui/common.c',
    'game/ui/takeover.c',
    'game/ui/events.c',
    'game/ui/regions.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
  'args': ['-D_DEFAULT_SOURCE'],
  'stubs': false,
  'deps': [dep_zlib],
}

unit_tests += {
  'name': 'lua/commands/teleport',
  'bundles': [b_lua_surface, b_console, b_lua_strings, b_lua_math],
  'src': ['fakes/level.c',
    'fakes/camera.c',
    'fakes/game.c',
    'fakes/items.c',
    'fakes/lara.c',
    'fakes/rooms.c',
  ],
  'engine': [
    'core/math/trig.c',
    'game/lua/capi/camera.c',
    'game/lua/capi/catalog.c',
    'game/lua/capi/events.c',
    'game/lua/capi/game.c',
    'game/lua/capi/items.c',
    'game/lua/capi/lara.c',
    'game/lua/capi/objects.c',
    'game/lua/capi/rooms.c',
    'game/lua/events/manager.c',
  ],
  'deps': [dep_mathlibrary],
}

unit_tests += {
  'name': 'lua/commands/save_game',
  'bundles': [b_lua_surface, b_console, b_lua_events],
  'src': ['fakes/camera.c', 'fakes/game.c', 'fakes/savegame.c'],
  'engine': ['game/lua/capi/game.c'],
}

unit_tests += {
  'name': 'lua/commands/weather',
  'bundles': [b_lua_surface, b_console, b_lua_events],
  'src': ['fakes/camera.c', 'fakes/game.c', 'fakes/strings.c', 'fakes/weather.c'],
  'engine': ['game/lua/capi/game.c', 'game/lua/capi/weather.c'],
}

unit_tests += {
  'name': 'lua/commands/set',

  'src': ['fakes/level.c'],  'bundles': [b_lua_surface, b_config, b_lua_math, b_lua_strings, b_console, b_lua_events],
  'engine': ['game/lua/capi/config.c'],
}

unit_tests += {
  'name': 'lua/trx/creatures',
  'bundles': [b_lua_surface],
  'src': ['fakes/creatures.c'],
  'engine': ['game/lua/capi/creatures.c'],
}

unit_tests += {
  'name': 'lua/trx/events',
  'bundles': [b_lua_surface],
  'src': ['fakes/log.c', 'fakes/rooms.c'],
  'engine': ['game/lua/capi/events.c', 'game/lua/events/manager.c'],
  'stubs': false,
}

unit_tests += {
  'name': 'lua/seal',
  'bundles': [b_lua_surface, b_lua_math],
  'src': ['fakes/items.c', 'fakes/lara.c'],
  'engine': ['game/lua/capi/items.c'],
}

# Where the game reads and writes, over the shipped tree. The executable's own
# directory is stubbed, so a test says which paths follow the install root and
# which one a variable of its own moves.
unit_tests += {
  'name': 'trx/game/paths',
  'src': [
    'harness/stubs_paths.c',
    'harness/stubs_result.c',
  ],
  'engine': [
    'core/file.c',
    'core/filesystem.c',
    'core/hash.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/write.c',
    'core/memory.c',
    'core/result.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/memory.c',
    'core/vfs/zip.c',
    'game/game_strings/text.c',
    'game/mods.c',
    'game/paths.c',
  ],
  'deps': [dep_pcre2, dep_zlib],
  'args': [
    '-DPCRE2_CODE_UNIT_WIDTH=8',
    '-D_DEFAULT_SOURCE',
    '-DTEST_SHIP_DIR="' + repo_root / 'data/trx/ship' + '"',
  ],
}

unit_tests += {
  'name': 'trx/game/mods',
  'src': ['harness/stubs_result.c'],
  'engine': [
    'core/file.c',
    'core/filesystem.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/write.c',
    'core/memory.c',
    'core/result.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/subsystem.c',
    'core/vector.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/zip.c',
    'game/game_strings/entries.c',
    'game/game_strings/text.c',
    'game/mods.c',
    'game/mods/description.c',
  ],
  'deps': [dep_pcre2, dep_zlib],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8', '-D_DEFAULT_SOURCE'],
}

unit_tests += {
  'name': 'trx/game/locale/chain',
  'src': ['harness/stubs_paths.c', 'harness/stubs_result.c'],
  'engine': [
    'core/file.c',
    'core/filesystem.c',
    'core/hash.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/write.c',
    'core/memory.c',
    'core/result.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/zip.c',
    'game/game_strings/text.c',
    'game/locale/chain.c',
    'game/mods.c',
    'game/paths.c',
  ],
  'deps': [dep_pcre2, dep_zlib],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8', '-D_DEFAULT_SOURCE'],
}

unit_tests += {
  'name': 'trx/game/locale/common',
  'src': ['harness/stubs_paths.c', 'harness/stubs_result.c'],
  'engine': [
    'core/event_manager.c',
    'core/file.c',
    'core/filesystem.c',
    'core/hash.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/write.c',
    'core/memory.c',
    'core/result.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/zip.c',
    'game/game_strings/text.c',
    'game/locale/chain.c',
    'game/locale/common.c',
    'game/locale/path.c',
    'game/mods.c',
    'game/paths.c',
  ],
  'deps': [dep_pcre2, dep_zlib],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8', '-D_DEFAULT_SOURCE'],
}

unit_tests += {
  'name': 'trx/game/locale/path',
  'src': ['harness/stubs_paths.c', 'harness/stubs_result.c'],
  'engine': [
    'core/file.c',
    'core/filesystem.c',
    'core/hash.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/write.c',
    'core/memory.c',
    'core/result.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/vector.c',
    'core/vfs.c',
    'core/vfs/dir.c',
    'core/vfs/file.c',
    'core/vfs/zip.c',
    'game/game_strings/text.c',
    'game/locale/chain.c',
    'game/locale/path.c',
    'game/mods.c',
    'game/paths.c',
  ],
  'deps': [dep_pcre2, dep_zlib],
  'args': ['-DPCRE2_CODE_UNIT_WIDTH=8', '-D_DEFAULT_SOURCE'],
}

# The text a binding reads as. It knows nothing of SDL, so no backend comes
# along.
unit_tests += {
  'name': 'trx/game/input/names',
  'engine': ['game/input/names.c'],
}

# What a key or a button is doing, apart from the device that says so. Naming
# a key is SDL's business and stays in game/input/raw.c, which is why the
# bookkeeping sits in a module of its own and can be tested here at all.
unit_tests += {
  'name': 'trx/game/input/raw_state',
  'engine': ['game/input/raw_state.c'],
}

unit_tests += {
  'name': 'trx/game/ui/takeover',
  'engine': ['game/ui/takeover.c'],
}

unit_tests += {
  'name': 'trx/game/ui/tween',
  'engine': ['game/ui/tween.c'],
}

# Word wrapping, over the shipped font.bin of a single game: what the wrapper
# decides rests on glyph widths, so a stub font would agree with anything.
unit_tests += {
  'name': 'trx/game/ui/text',
  'src': [
    'fakes/ui.c',
    'fakes/paths.c',
    'fakes/ui_draw.c',
    'fakes/ui_layer.c',
    'harness/font_bin.c',
    'harness/stubs_result.c',
  ],
  'engine': [
    'core/enum_map.c',
    'core/handle.c',
    'core/memory.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/result.c',
    'core/subsystem.c',
    'core/vector.c',
    'game/enum.c',
    'game/game_strings/entries.c',
    'game/ui/scaler.c',
    'game/ui/text.c',
    'version.c',
  ],
  'deps': [dep_pcre2, dep_zlib],
  'args': [
    '-DPCRE2_CODE_UNIT_WIDTH=8',
    '-DTEST_SHIP_GAMES_DIR="' + repo_root / 'data/trx/ship/games' + '"',
  ],
}

# The UI layout test lays the regions out for real and measures text with the
# shipped font.bin, which is versioned in this repository, so it needs no
# window and no build of the game.
unit_tests += {
  'name': 'trx/game/ui',
  'src': [
    'fakes/catalog.c',
    'harness/stubs_result.c',
    'fakes/lua_tick.c',
    'fakes/settings.c',
    'fakes/snapshot_slots.c',
    'fakes/ui.c',
    'fakes/paths.c',
    'fakes/ui_draw.c',
    'harness/font_bin.c',
  ],
  'engine': [
    'config/common.c',
    'config/enum.c',
    'config/map.c',
    'config/option.c',
    'config/option_text.c',
    'config/registry.c',
    'config/section.c',
    'core/colors.c',
    'core/completion.c',
    'core/dynamic_enum.c',
    'core/enum_map.c',
    'core/event_manager.c',
    'core/handle.c',
    'core/json/base.c',
    'core/json/parse.c',
    'core/json/util/file.c',
    'core/json/util/read_io.c',
    'core/json/write.c',
    'core/memory.c',
    'core/result.c',
    'core/strings/case_funcs.c',
    'core/strings/common.c',
    'core/strings/fuzzy_match.c',
    'core/subsystem.c',
    'core/value.c',
    'core/vector.c',
    'game/catalog/table.c',
    'game/enum.c',
    'game/game_strings/entries.c',
    'game/gun/registry.c',
    'game/gun/routines.c',
    'game/catalog/keys.c',
    'game/objects/names.c',
    'game/rules.c',
    'game/ui/common.c',
    'game/ui/regions.c',
    'game/ui/events.c',
    'game/ui/scaler.c',
    'game/ui/scaler.c',
    'game/ui/text.c',
    'version.c',
    'gl/enum.c',
    'game/ui/scaler.c',
    'game/ui/tween.c',
  ],
  'deps': [dep_mathlibrary, dep_pcre2, dep_zlib],
  'args': [
    '-DPCRE2_CODE_UNIT_WIDTH=8',
    '-DTEST_SHIP_CFG_DIR="' + repo_root / 'data/trx/ship/cfg' + '"',
    '-DTEST_SHIP_GAMES_DIR="' + repo_root / 'data/trx/ship/games' + '"',
  ],
}

# Compiles each source once for all the tests that list it. Tests that build
# with the same arguments form a group, and each group
# compiles the union of their sources into one library. A test links the
# objects of its own list only, never the whole library, so a source missing
# from the list is still a link error. The objects link in the order of the
# list, and that order decides which of two weak definitions of a symbol wins.
resolved = []
group_keys = []
group_sources = {}
group_args = {}
group_deps = {}
group_dep_names = {}
foreach spec : unit_tests
  name = spec['name']
  test_src = spec.get('src', [])
  test_engine = []
  test_deps = spec.get('deps', [])
  test_args = spec.get('args', [])

  foreach bundle : spec.get('bundles', [])
    test_src += bundle.get('src', [])
    test_engine += bundle.get('engine', [])
    test_deps += bundle.get('deps', [])
    test_args += bundle.get('args', [])
  endforeach
  test_engine += spec.get('engine', [])

  # Sorts the arguments, so that two tests that give the same arguments in a
  # different order form one group. Meson has no sort function.
  sorted_args = []
  foreach arg : test_args
    head = []
    tail = []
    foreach other : sorted_args
      if other <= arg
        head += other
      else
        tail += other
      endif
    endforeach
    sorted_args = head + [arg] + tail
  endforeach
  test_args = sorted_args

  paths = [name + '.c']
  if spec.get('stubs', true)
    paths += test_stubs
  endif
# Bundles are listed side by side rather than nested, so two of them may name
# the same source. Take it once: a target that lists one bundle too many
# should be no harder to fix than deleting the bundle again.
  foreach source : test_src
    if source not in paths
      paths += source
    endif
  endforeach
  foreach source : test_engine
    path = '..' / 'trx' / source
    if path not in paths
      paths += path
    endif
  endforeach

  group = ' '.join(test_args)
  if group not in group_keys
    group_keys += group
    group_sources += {group: []}
    group_args += {group: test_args}
    group_deps += {group: []}
    group_dep_names += {group: []}
  endif
  # Gives each group the include paths and compile flags of every dependency
  # that one of its tests lists. These flags serve the headers of the
  # dependency only, so they leave other sources unchanged. Each test still
  # links only the dependencies it lists. A library found by name, such as
  # libm, has no compile flags, and a dependency listed twice counts once.
  compile_deps = group_deps[group]
  dep_names = group_dep_names[group]
  foreach dep : test_deps
    if dep.type_name() != 'library' and dep.name() not in dep_names
      compile_deps += dep.partial_dependency(compile_args: true, includes: true)
      dep_names += dep.name()
    endif
  endforeach
  group_deps += {group: compile_deps}
  group_dep_names += {group: dep_names}
  group_paths = group_sources[group]
  foreach path : paths
    if path not in group_paths
      group_paths += path
    endif
  endforeach
  group_sources += {group: group_paths}

  resolved += {
    'name': name,
    'group': group,
    'paths': paths,
    'deps': test_deps,
    'runs': spec.get('runs', [{'suffix': '', 'env': []}]),
  }
endforeach

group_libs = {}
foreach group : group_keys
  group_libs += {
    group: static_library(
      'unit_group_@0@'.format(group_libs.keys().length()),
      group_sources[group],
      include_directories: [src_inc, test_inc],
      dependencies: group_deps[group],
      c_args: group_args[group],
      pic: false,
      build_by_default: false,
    ),
  }
endforeach

foreach spec : resolved
  name = spec['name']
  group = spec['group']
  test_id = '.'.join(name.split('/'))
  exe = executable(
    test_id,
    objects: group_libs[group].extract_objects(spec['paths']),
    dependencies: spec['deps'],
    build_by_default: false,
  )
  # Runs a test once for each entry in `runs`. A module reads the game
  # version once per process, so each game needs a run of its own.
  foreach run : spec['runs']
    test(
      test_id + run['suffix'],
      exe,
      suite: 'unit',
      env: run['env'],
      depends: lua_signatures,
    )
  endforeach
endforeach

# data/trx/ship/lua/trx/api.lua under a plain interpreter, with the C bridge stubbed in
# Lua. It is the one suite with no runner to build.
lua_exe = find_program('lua', 'lua5.4', 'lua5.5', required: false)
if lua_exe.found()
  test(
    'lua.trx.api',
    lua_exe,
    args: [files('lua/trx/api.lua'), repo_root],
    suite: 'unit',
  )
endif

# The checks over tools/ and over src/meson.build itself. They exercise no
# engine code, so they mirror nothing under trx/.
python_exe = find_program('python3', required: false)
if python_exe.found()
  foreach name : ['lua_sources', 'update_lua_docs', 'lua_annot', 'game_strings', 'cfuncs', 'cdecls', 'cforwards', 'object_taxonomy', 'tombstones']
    test(
      'tools.' + name,
      python_exe,
      args: [files('tools' / name + '.py')],
      suite: 'unit',
    )
  endforeach
endif

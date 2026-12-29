-- The statistics screen: what the player found in a level when it ends, the
-- totals when the game ends, and the same from the compass or the stopwatch
-- in the inventory ring. In the gym, the stopwatch shows the best times on the
-- assault course instead, and a held key clears them.

local book = require("common.ui.screens.passport.book")
local box = require("common.ui.screens.stats.box")
local counts = require("common.ui.screens.stats.counts")
local fade = require("common.ui.fade")
local listing = require("common.ui.screens.stats.rows")
local metrics = require("common.ui.metrics")
local requester = require("common.ui.widgets.requester")
local ring = require("common.ui.ring")
local scroll = require("common.ui.scroll")

local M = {}

trx.config.declare({
  key = "ui.stats_fade_effects",
  kind = "boolean",
  default = true,
})

local Mode = listing.Mode

-- Fallback text for the screen's own strings. The strings files and their
-- translations take precedence.
trx.locale.declare({
  ["general/stats/basic_fmt"] = "%d",
  ["general/stats/detail_fmt"] = "%d of %d",
  ["general/stats/final_statistics"] = "Final Statistics",
  ["general/stats/bonus_statistics"] = "Bonus Statistics",
  ["general/stats/hub_statistics"] = "Hub Statistics",
  ["general/stats/level_statistics"] = "Level Statistics",
  ["general/stats/assault_title"] = "BEST TIMES",
  ["general/stats/assault_no_times_set"] = "No Times Set",
  ["general/stats/assault_finish"] = "Finish",
  ["general/stats/gym_assault_course"] = "Assault Course",
  ["general/stats/gym_racetrack_course"] = "Race Track Course",
  ["general/stats/assault_reset_times"] = "Reset",
  ["general/stats/level"] = "Level",
  ["general/stats/time_taken"] = "Time Taken",
  ["general/stats/ammo"] = "Ammo Hits/Used",
  ["general/stats/ammo_used"] = "Ammo Used",
  ["general/stats/ammo_fmt"] = "%d / %d",
  ["general/stats/ammo_hits"] = "Hits",
  ["general/stats/kills"] = "Kills",
  ["general/stats/crystals"] = "Crystals",
  ["general/stats/pickups"] = "Pickups",
  ["general/stats/deaths"] = "Deaths",
  ["general/stats/medipacks_used"] = "Health Packs Used",
  ["general/stats/distance_travelled"] = "Distance Traveled",
  ["general/stats/secrets"] = "Secrets Found",
  ["general/stats/none"] = "None",
  ["general/stats/save_offer"] = "Do you want to save now?",
  ["general/stats/save_offer_yes"] = "Yes",
  ["general/stats/save_offer_no"] = "No",
  ["settings/ui.stats_fade_effects/title"] = "Stats fade effects",
  ["settings/ui.stats_fade_effects/description"] = "Fine-tunes the fade effects to be enabled or disabled in the end of "
    .. "the level statistics screen. Needs the Fade Effects option to be "
    .. "enabled to work.",
})

-- The settings that decide which rows the screen lists.
local ROW_SETTINGS = {
  "gameplay.save_crystal_mode",
  "ui.stats.show_ammo",
  "ui.stats.show_crystals",
  "ui.stats.show_deaths",
  "ui.stats.show_distance_travelled",
  "ui.stats.show_kills",
  "ui.stats.show_level_header",
  "ui.stats.show_medipacks_used",
  "ui.stats.show_pickups",
  "ui.stats.show_secrets",
  "ui.stats.show_time_taken",
  "ui.stats.show_totals",
}

-- Reads the counters. They hold still while the screen is up, except for the
-- level clock in the inventory ring, which runs on and which its row follows.
local function count(state, live)
  if state.mode == Mode.LEVEL then
    state.totals = counts.level_totals(state.level)
    state.floor_secrets = counts.has_floor_secrets(state.level)
  elseif state.mode == Mode.HUB then
    state.totals = counts.hub_totals(state.hub)
  elseif state.mode == Mode.FINAL then
    state.totals =
      counts.final_totals(state.level.type == trx.game.LevelType.BONUS)
  else
    return
  end
  if live then
    local stats = state.level.stats
    local others = state.hub ~= nil
        and counts.hub_timer_without(state.hub, state.level)
      or 0
    state.clock = trx.signal.polled(function()
      return (others + stats.timer) // trx.game.LOGIC_FPS
    end)
    state.time_text = state.clock:map(function(seconds)
      return counts.format_time(state, seconds * trx.game.LOGIC_FPS)
    end)
  else
    state.time_text = counts.format_time(state, state.totals.timer)
  end
end

-- The box with what it lists now. The ring hides it until the entry is open,
-- and the save offer takes its place.
local function box_of(state)
  if state.offering or state.hidden then
    return trx.ui.widgets.Spacer()
  end
  state.rows = listing.all_rows(state)
  return box.build(state)
end

-- Builds the box again whenever what it lists or the room for it changes: the
-- settings, the room that the rest of the interface leaves, and for the best
-- times, how many rows the box shows and the times themselves. The scroll
-- moves the rows on show without building the box again. The screen ending
-- stops it, and so does the box closing.
local function follow(ctx, state)
  local sources = { trx.ui.signals.layout }
  for _, key in ipairs(ROW_SETTINGS) do
    sources[#sources + 1] = trx.signal.config(key)
  end
  if state.mode == Mode.ASSAULT then
    sources[#sources + 1] = state.visible
    sources[#sources + 1] = state.records
  end
  local function rebuild()
    state.layer:set_root(box_of(state), box.place(state))
  end
  local listeners = {}
  for _, source in ipairs(sources) do
    listeners[#listeners + 1] = source:on(rebuild)
  end
  local function stop()
    for _, listener in ipairs(listeners) do
      listener:detach()
    end
    listeners = {}
    if state.clock ~= nil then
      state.time_text:stop()
      state.clock:stop()
      state.clock = nil
    end
    if state.resting ~= nil then
      state.resting:stop()
      state.resting = nil
    end
  end
  ctx:on_end(stop)
  state.stop_following = stop
end

-- Picks the level's screen, which is the hub's for a level that shares one:
-- always from the ring, and from the end of a level only where the move to the
-- next level resets the hub.
local function level_mode(level, resets_hub)
  if counts.hub_of(level) ~= nil and (resets_hub == nil or resets_hub) then
    return Mode.HUB
  end
  return Mode.LEVEL
end

local function new_state(level, mode, bare, live)
  local state = {
    level = level,
    mode = mode,
    hub = mode == Mode.HUB and counts.hub_of(level) or nil,
    bare = bare,
    look = listing.look(),
  }
  if mode == Mode.ASSAULT then
    state.first = trx.signal.new(1)
    state.visible = trx.signal.new(listing.assault_visible_rows())
    state.records = trx.signal.new(0)
  end
  count(state, live)
  state.rows = listing.all_rows(state)
  return state
end

local function push(ctx, state, on_input)
  state.layer = ctx:push({
    root = box_of(state),
    place = box.place(state),
    on_input = on_input,
    on_close = function()
      if state.stop_following ~= nil then
        state.stop_following()
      end
    end,
  })
  follow(ctx, state)
  return state.layer
end

-- How long the backdrop takes to come in: a picture from black, any other
-- style from the game behind it. A pattern shows at once.
local BACKDROP_TICKS = { image = 30, default = 15 }
local PATTERNS = { pattern_static = true, pattern_wave = true }

-- How long the screen takes to fade to black as it leaves, and then how long
-- it stays black, before the next screen starts.
local LEAVE_TICKS = 15
local LEAVE_HOLD_TICKS = 3

-- Whether the screen fades: always at the end of the game, and otherwise as
-- the player picked.
local function fades_run(ctx)
  return ctx.is_final or trx.config.get("ui.stats_fade_effects")
end

-- Brings in the backdrop the screen stands on: the picture that ends the
-- game, or the style the player picked.
local function enter_backdrop(ctx, on_done)
  local style = ctx.is_final and "image"
    or trx.config.get("ui.stats_background_style")
  local fades = fade.screen(ctx, {
    enabled = function()
      return fades_run(ctx)
    end,
  })
  fades:enter({
    layer = { backdrop = style, path = ctx.background },
    from = PATTERNS[style] and 1 or 0,
    to = 1,
    ticks = BACKDROP_TICKS[style] or BACKDROP_TICKS.default,
    on_done = on_done,
  })
end

local function leave_level_end(ctx)
  if fades_run(ctx) then
    fade.hand_over({ ticks = LEAVE_TICKS, hold = LEAVE_HOLD_TICKS })
  end
  ctx:confirm()
end

-- Asks whether to save before the screen ends, in place of the box. The
-- player has to answer, so backing out does nothing. Yes opens the passport's
-- save page, and backing out of the page asks again.
local function offer_save(ctx, state)
  state.offering = true
  state.layer:set_root(box_of(state))
  local req = requester.new({
    title = trx.locale.text("general/stats/save_offer"),
    rows = {
      { text = trx.locale.text("general/stats/save_offer_yes") },
      { text = trx.locale.text("general/stats/save_offer_no") },
    },
    row_pad = metrics.CHOICE_ROW_PAD,
    row_spacing = 3.0,
    arrows = false,
  })
  ctx:push({
    root = req.widget,
    place = book.place_on_page(req),
    on_input = function(layer, keys)
      local picked = req.list:control(keys)
      if picked == 1 then
        layer:close()
        local opened = trx.ui.screens.open(
          trx.ui.Screen.SAVE_LOAD,
          { mode = trx.ui.MenuMode.SAVE_CRYSTAL },
          function(saved)
            if saved then
              leave_level_end(ctx)
            else
              offer_save(ctx, state)
            end
          end
        )
        if opened == nil then
          leave_level_end(ctx)
          return
        end
        -- The page names itself, so the quick save screen's caption at the
        -- foot of the screen comes down.
        trx.overlay.set_caption()
      elseif picked == 2 then
        layer:close()
        leave_level_end(ctx)
      end
    end,
  })
end

-- The screen between levels and at the end of the game. A skip ends it, or
-- moves on to the save offer first, and the next screen starts once the
-- screen has faded to black.
---@param ctx trx.ui.StatsContext
local function open_level_end(ctx)
  local mode = ctx.is_final and Mode.FINAL
    or level_mode(ctx.level, ctx.resets_hub)
  local state = new_state(ctx.level, mode, ctx.is_bare, false)
  if mode == Mode.FINAL and #state.rows == 0 then
    return nil
  end
  local delay_music = trx.config.get("ui.stats_transition_style") == "tr2"
  local music_paused = delay_music and trx.music.current_track ~= nil
  if music_paused then
    trx.music.pause()
  end
  local function resume_music()
    if not music_paused then
      return
    end
    music_paused = false
    trx.music.unpause()
  end
  ctx:on_end(resume_music)
  local wait_for_fade = trx.config.get("ui.stats_transition_style")
    ~= "immediate"
  state.hidden = wait_for_fade
  enter_backdrop(ctx, function()
    if not wait_for_fade then
      return
    end
    state.hidden = false
    if state.layer ~= nil then
      state.layer:set_root(box_of(state), box.place(state))
    end
    resume_music()
  end)
  return push(ctx, state, function(_, keys)
    if
      state.offering
      or state.hidden
      or not keys:pressed(trx.input.Role.MENU_SKIP)
    then
      return
    end
    trx.input.hold_off_skip(trx.input.SkipContext.TO_SCREEN)
    if ctx.offers_save then
      offer_save(ctx, state)
    else
      leave_level_end(ctx)
    end
  end)
end

local function scroll_by(state, step)
  ---@type integer
  local visible = state.visible:get()
  ---@type integer
  local first = state.first:get()
  first = first + step
  local last_first = math.max(#state.rows - visible + 1, 1)
  if first < 1 or first > last_first then
    if not scroll.wraps() then
      return
    end
    first = first < 1 and last_first or 1
  end
  state.first:set(first)
end

-- Reads the reset button. A completed hold clears the times.
local function control_reset(state, keys)
  if not state.reset:control(keys, counts.has_any_time()) then
    return
  end
  for _, track in ipairs(counts.tracks()) do
    trx.assault.stats.clear(track)
  end
  state.first:set(1)
  state.records:set(state.records:get() + 1)
end

local function in_gym()
  local level = trx.game.current_level
  return level ~= nil and level.type == trx.game.LevelType.GYM
end

local function close(ctx, object, confirmed)
  local anim = ring.selection_anim()
  if anim ~= nil then
    ring.animate_selection(anim.frame_count - 1, 1)
  end
  if object == trx.catalog.objects.STOPWATCH_OPTION then
    trx.sound.stop(trx.catalog.samples.MENU_STOPWATCH)
  end
  if confirmed then
    ctx:confirm()
  else
    ctx:cancel()
  end
end

-- The compass and the stopwatch in the inventory ring. The compass shows the
-- statistics only where the player asks it to, and is otherwise just put
-- away again.
---@param ctx trx.ui.EntryContext
local function open_ring_entry(ctx)
  local object = ctx.object
  local level = trx.game.current_level
  if level == nil then
    return nil
  end
  local shows_stats = object ~= trx.catalog.objects.COMPASS_OPTION
    or trx.config.get("gameplay.enable_compass_stats")

  local mode = level_mode(level)
  if in_gym() and trx.game.tr_version >= 2 then
    mode = Mode.ASSAULT
  end
  local state =
    new_state(level, mode, trx.config.get("ui.stats.style") == "bare", true)
  state.resting = ring.resting()
  state.shown = shows_stats and state.resting or false

  return push(
    ctx,
    state,
    ring.while_resting(function(_, keys)
      -- The rows the best times show are counted once the entry rests open,
      -- against the room the ring leaves then.
      if mode == Mode.ASSAULT and not state.counted_rows then
        state.counted_rows = true
        state.visible:set(listing.assault_visible_rows())
      end
      if mode == Mode.ASSAULT then
        control_reset(state, keys)
        if keys:pressed(trx.input.Role.MENU_DOWN) then
          scroll_by(state, 1)
        elseif keys:pressed(trx.input.Role.MENU_UP) then
          scroll_by(state, -1)
        end
      end
      if keys:pressed(trx.input.Role.MENU_CONFIRM) then
        close(ctx, object, true)
        return
      elseif keys:pressed(trx.input.Role.MENU_BACK) then
        close(ctx, object, false)
        return
      elseif object == trx.catalog.objects.STOPWATCH_OPTION then
        trx.sound.play(trx.catalog.samples.MENU_STOPWATCH)
      end
    end)
  )
end

-- Returns the name of the level being played and the rows of its
-- statistics as the screen lists them, or nil outside a level. A row names a
-- counter in `key` and gives its value in `value`, or holds a line of `text`.
-- In a hub, the rows add up the whole hub, or count the level alone when
-- `level_only` is set. The third value tells whether the level is in a hub.
---@param level_only boolean?
---@return trx.locale.Text?, table[]?, boolean
function M.level_rows(level_only)
  local level = trx.game.current_level
  if level == nil then
    return nil, nil, false
  end
  local in_hub = counts.hub_of(level) ~= nil
  local mode = (in_hub and not level_only) and Mode.HUB or Mode.LEVEL
  local state = new_state(level, mode, false, false)
  return listing.title_of(state), state.rows, in_hub
end

function M.setup()
  trx.ui.screens.define(trx.ui.Screen.STATS, open_level_end)
  trx.ui.screens.define(
    trx.ui.Screen.RING_ENTRY,
    open_ring_entry,
    { object = trx.catalog.objects.COMPASS_OPTION }
  )
  trx.ui.screens.define(
    trx.ui.Screen.RING_ENTRY,
    open_ring_entry,
    { object = trx.catalog.objects.STOPWATCH_OPTION }
  )
end

return M

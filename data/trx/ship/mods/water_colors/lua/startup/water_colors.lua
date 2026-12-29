-- The underwater tints that the releases of each game shipped with, keyed by
-- the name of the game. A set is one color for the whole game or, where a
-- release tinted the water per level as the PS1 ones did, a table of colors
-- keyed by trx.game.Level.key. The first set in order is the look of the
-- original PC release, which the rule trx.rules.water.color starts with.

local PRESET = "mods.water_colors.preset"
local COLOR = "mods.water_colors.color"
local CUSTOM = "custom"

local TR1 = {
  order = { "tombati", "dos" },
  sets = {
    tombati = "72FFFF",
    dos = "99B2FF",
  },
}

local GAMES = {
  tr1 = TR1,
  ["tr1-ub"] = TR1,
  tr2 = {
    order = { "pc_hardware", "pc_software", "ps1" },
    sets = {
      pc_hardware = "80E0FF",
      pc_software = "AAAAFF",
      -- stylua: ignore
      ps1 = {
        assault  = "80FFFF", -- Lara's Home
        wall     = "B2E5E5", -- The Great Wall
        boat     = "CCFF80", -- Venice
        venice   = "CCFF80", -- Bartoli's Hideout
        opera    = "CCFF80", -- Opera House
        rig      = "80FFFF", -- Offshore Rig
        platform = "80FFFF", -- Diving Area
        unwater  = "80FFFF", -- 40 Fathoms
        keel     = "80FFFF", -- Wreck of the Maria Doria
        living   = "80FFFF", -- Living Quarters
        deck     = "80FFFF", -- The Deck
        skidoo   = "B2E5E5", -- Tibetan Foothills
        monastry = "80FFFF", -- Barkhang Monastery
        catacomb = "80FFFF", -- Catacombs of the Talion
        icecave  = "80FFFF", -- Ice Palace
        emprtomb = "CCFF99", -- Temple of Xian
        floating = "CCFFCC", -- Floating Islands
        xian     = "CCFFCC", -- Dragon's Lair
        house    = "80FFFF", -- Home Sweet Home
      },
    },
  },
  ["tr2-gm"] = {
    order = { "pc_hardware", "pc_software" },
    sets = {
      pc_hardware = "80E0FF",
      pc_software = "AAAAFF",
    },
  },
  tr3 = {
    order = { "pc", "ps1" },
    sets = {
      pc = "80E0FF",
      -- stylua: ignore
      ps1 = {
        house    = "CCFF80", -- Lara's Home
        jungle   = "CCFF80", -- Jungle
        temple   = "CCFF80", -- Temple Ruins
        quadchas = "CCFF80", -- The River Ganges
        tonyboss = "CCFF80", -- Caves of Kaliya
        shore    = "80FFFF", -- Coastal Village
        crash    = "FFFFFF", -- Crash Site
        rapids   = "FFFFFF", -- Madubu Gorge
        triboss  = "80E0FF", -- Temple of Puna
        roofs    = "FFFFFF", -- Thames Wharf
        sewer    = "CCFF80", -- Aldwych
        tower    = "CCFF80", -- Lud's Gate
        office   = "CCFF80", -- City
        nevada   = "FFFFFF", -- Nevada Desert
        compound = "FFFFFF", -- High Security Compound
        area51   = "FFFFFF", -- Area 51
        antarc   = "80FFFF", -- Antarctica
        mines    = "CCFFCC", -- RX-Tech Mines
        city     = "80E0FF", -- Lost City of Tinnos
        chamber  = "80E0FF", -- Meteorite Cavern
        stpaul   = "B2E6E6", -- All Hallows
      },
    },
  },
  ["tr3-la"] = {
    order = { "pc" },
    sets = {
      pc = "80E0FF",
    },
  },
}

local function at(set, level_key)
  if type(set) ~= "table" then
    return set
  end
  return level_key ~= nil and set[level_key] or nil
end

-- Returns the color of the named set for the level with this key. A level
-- that the set leaves out, and a name that is not a set, take the color of the
-- first set.
---@param game { order: string[], sets: table<string, string|table<string, string>> }
---@param name string?
---@param level_key string?
---@return string
local function pick(game, name, level_key)
  return at(game.sets[name], level_key)
    or at(game.sets[game.order[1]], level_key)
end

local game = GAMES[trx.games.current.name]
if game == nil then
  return
end

local values = { table.unpack(game.order) }
values[#values + 1] = CUSTOM

trx.config.declare({
  key = PRESET,
  old = "water_color_mode",
  kind = "dynamic_enum",
  values = values,
  default = game.order[1],
  ui = {
    tab = "graphic_visuals",
    after = "visuals.enable_fog_bulbs",
  },
})
trx.config.declare({
  key = COLOR,
  old = "water_color",
  kind = "color",
  default = trx.math.color(pick(game, nil, nil)),
  ui = {
    tab = "graphic_visuals",
    after = PRESET,
    is_visible = function()
      return trx.config.get(PRESET) == CUSTOM
    end,
  },
})

local function apply()
  local level = trx.game.current_level
  if level == nil then
    return
  end
  local preset = trx.config.get(PRESET)
  if preset == CUSTOM then
    trx.rules.water.color = trx.config.get(COLOR)
  else
    trx.rules.water.color = trx.math.color(pick(game, preset, level.key))
  end
end

trx.events.on_game_start(apply)
trx.config.on_change(PRESET, apply)
trx.config.on_change(COLOR, apply)

require("common.ui.hud.overlay").setup()
require("tr4.fog")
require("tr4.logo")
require("tr4.start_screen")
local enemies = require("tr4.enemies")
require("common.ngplus").initialise()

-- How far along a level Lara has got, which its guides follow. TR4 marks the
-- points with two flip effects and carries the number in the trigger's timer.
local LOCATION_EFFECT = 30
local LOCATION_PAD_EFFECT = 45

-- Plays a sound with no position, as the original game does for the Temple of
-- Poseidon.
local POSEIDON_SOUND_EFFECT = 2

-- Takes every running enemy out of the level.
local KILL_ACTIVE_ENEMIES_EFFECT = 46

trx.events.on_flip_effect(LOCATION_EFFECT, function(timer)
  trx.waypoints.current = timer
end)

trx.events.on_flip_effect(LOCATION_PAD_EFFECT, function(timer)
  trx.waypoints.pad = timer
end)

trx.events.on_flip_effect(POSEIDON_SOUND_EFFECT, function()
  trx.sound.play(trx.catalog.samples.water_flushes)
end)

trx.events.on_flip_effect(KILL_ACTIVE_ENEMIES_EFFECT, enemies.remove_active)

---@type trx.items.Item?
local helicopter = nil

trx.events.on_game_start(function(is_save)
  trx.items[4].properties.crowbar = true
  trx.items[57].properties.crowbar = true

  helicopter = trx.items[26]
  if not is_save then
    -- Fix enemy 41 clipping down to the track when activated.
    local enemy = trx.items[41]
    enemy.pos = { x = enemy.pos.x, y = -1536, z = enemy.pos.z }

    if helicopter ~= nil then
      helicopter.is_visible = false
    end
  end
end)

trx.events.after_control(function()
  if helicopter ~= nil and helicopter.frame_num >= 381 then
    helicopter.is_visible = false
    helicopter = nil
  end
end)

-- Runs on the last frame of Lara's train death roll, when the fog has hidden
-- her.
trx.events.on_flip_effect(200, function(timer, item_num)
  trx.lara.item.mesh_bits = 0
end)

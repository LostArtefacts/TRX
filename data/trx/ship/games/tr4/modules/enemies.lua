-- Scripting helpers for the enemies of TR4 levels.

local M = {}

-- Takes every running enemy out of the level, as the original game does for
-- the flip effect that clears a level of enemies and when a cutscene starts.
-- Each one turns invisible and stops, does not count as killed, and no
-- trigger can bring it back.
function M.remove_active()
  for _, item in ipairs(trx.items.query:simulated():matches()) do
    if trx.objects[item.object_id].is_intelligent then
      item.is_visible = false
      item:deactivate()
      item.is_one_shot = true
    end
  end
end

return M

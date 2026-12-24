-- Declares the inventory-ring items from the game's ring file.

local ring = require("common.ui.ring")

local specs = trx.json.read_file("inv_ring.json5")
if specs == nil then
  error("inv_ring.json5 is missing; the game directory is incomplete")
end

for _, spec in ipairs(specs) do
  ring.declare_item(spec)
end

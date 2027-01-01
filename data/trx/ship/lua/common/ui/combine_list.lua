-- The entries a combine menu offers for the picked entry, in the order the
-- original TR4 lists them: each weapon Lara carries that can take an
-- attachment, the attachments she carries, then the item halves.

local M = {}

-- The order the original lists the weapons in. Any other weapon follows by its
-- catalog number.
local function weapon_rank(weapon)
  local catalog = trx.catalog.weapons
  if weapon.id == catalog.REVOLVER then
    return 1
  elseif weapon.id == catalog.CROSSBOW then
    return 2
  end
  return 3 + weapon.id
end

local function entry_of(object)
  return trx.inventory.icon_of(object) or object
end

-- Returns the weapons Lara carries that take an attachment, in the order
-- the original lists them, then the attachments she carries loose.
---@return integer[]
function M.weapons()
  local result = {}
  local carried = {}
  if trx.weapons == nil then
    return result
  end
  for _, weapon in ipairs(trx.weapons.all) do
    if
      weapon.object ~= nil
      and weapon.attachment ~= nil
      and trx.inventory.has_weapon(weapon.id)
    then
      carried[#carried + 1] = weapon
    end
  end
  table.sort(carried, function(a, b)
    return weapon_rank(a) < weapon_rank(b)
  end)
  for _, weapon in ipairs(carried) do
    result[#result + 1] = entry_of(weapon.object)
  end
  local seen = {}
  for _, weapon in ipairs(carried) do
    local attachment = entry_of(weapon.attachment.object)
    if not seen[attachment] and trx.inventory.has(attachment) then
      seen[attachment] = true
      result[#result + 1] = attachment
    end
  end
  return result
end

-- Returns the entries to offer for the picked entry. `partners` are what it
-- combines with. Where `carried` lists the entries Lara carries in the order
-- the menu shows them, the halves follow that order, and those that combine
-- with anything are offered as well.
---@param picked integer
---@param partners integer[]
---@param carried? integer[]
---@return integer[]
function M.list(picked, partners, carried)
  local result = {}
  local listed = { [picked] = true }
  local function add(object)
    if not listed[object] then
      listed[object] = true
      result[#result + 1] = object
    end
  end
  for _, object in ipairs(M.weapons()) do
    add(object)
  end
  if carried == nil then
    for _, object in ipairs(partners) do
      add(object)
    end
    return result
  end
  local is_partner = {}
  for _, object in ipairs(partners) do
    is_partner[object] = true
  end
  for _, object in ipairs(carried) do
    local actions = trx.inventory.actions(object)
    if is_partner[object] or (actions ~= nil and actions.combine) then
      add(object)
    end
  end
  return result
end

return M

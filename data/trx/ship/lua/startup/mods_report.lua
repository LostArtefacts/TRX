-- Reports each mod without a switch that does not apply or whose startup
-- scripts stopped, and why.

trx.locale.declare({
  ["console/mods/does_not_apply"] = "The mod %s does not apply. %s",
  ["console/mods/scripts_stopped"] = "The startup scripts of the mod %s stopped. %s",
})

trx.events.on_startup_end(function()
  for _, mod in ipairs(trx.mods.list) do
    if not mod.has_switch and mod.reason ~= nil then
      trx.console.log.warn(
        trx.locale.format(
          mod.enabled and "console/mods/scripts_stopped"
            or "console/mods/does_not_apply",
          mod.name,
          mod.reason_text
        )
      )
    end
  end
end)

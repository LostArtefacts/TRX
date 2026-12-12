-- Applies electric effects on Lara, rendering her immune to certain electric traps.
--
-- Usages:
--   /electric       toggle
--   /electric on    activates electricity effects
--   /electric off   deactivates electricity effects

trx.locale.declare({
  ["console/cmd/electric/already_off"] = "Lara is not electrified currently",
  ["console/cmd/electric/already_on"] = "Lara is already electrified",
  ["console/cmd/electric/help"] = "Toggles electricity effects on Lara",
  ["console/cmd/electric/off"] = "Lara is not electric anymore",
  ["console/cmd/electric/on"] = "Lara is feeling electric",
})

trx.console.register({
  name = "electric",
  help = "console/cmd/electric/help",
  args = function(parser)
    parser:positional("state", { type = "boolean", optional = true })
  end,
  run = function(args)
    if not trx.game.is_playable then
      return trx.console.Result.UNAVAILABLE
    end

    local is_on = trx.lara.electric ~= 0
    local target = args.state
    if target == nil then
      target = not is_on
    end

    if is_on == target then
      if target then
        trx.console.log.warning(
          trx.locale.get("console/cmd/electric/already_on")
        )
      else
        trx.console.log.warning(
          trx.locale.get("console/cmd/electric/already_off")
        )
      end
      return trx.console.Result.OK
    end

    trx.lara.electric = target and 1 or 0
    if target then
      return trx.console.Result.OK, trx.locale.get("console/cmd/electric/on")
    end
    return trx.console.Result.OK, trx.locale.get("console/cmd/electric/off")
  end,
})

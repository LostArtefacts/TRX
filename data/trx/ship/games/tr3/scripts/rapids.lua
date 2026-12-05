trx.events.on_game_start(function()
  -- Setup shoals
  trx.items[15].properties.range = { x = 6, y = 5, z = 10 }
  trx.items[51].properties.range = { x = 18, y = 8, z = 18 }

  trx.objects.flame_emitter_side.properties.interval = 4
end)

trx.events.on_flip_effect(5, function(timer, item_num)
  -- The OG flip effect repeatedly plays the sample and fades it out, which
  -- was the effect inherited from TR1/2. The TR3 sample itself contains the
  -- fade so needs to be played only once.
  trx.sound.play(trx.catalog.samples.FLOOD)
end)

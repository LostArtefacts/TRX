---
title: Regular levels
order: 0
---

## Regular levels

The `levels` section of the document defines how the game plays out. This is an
array of objects and can be defined in any order. The flow is controlled using
the correct [sequencing](../SEQUENCES.md) within each level itself.

Following are each of the properties available within a level.

<details>
<summary>Show snippet</summary>

```json5
{
    "path": "levels/example.phd",
    "music_track": 57,
    "lara_outfit": "tr2_classic",
    "weather_type": "rain",
    "water_particles": true,
    "death_tile": "rapids",
    "water_color": [0.7, 0.5, 0.85],
    "fog_transparency": false,
    "fog_color": [0, 0, 0],
    "fog_start": 34.0,
    "fog_end": 50.0,
    "unobtainable_pickups": 1,
    "unobtainable_kills": 1,
    "inherit_injections": false,
    "injections": [
        "injections/level_injection1.bin",
        "injections/level_injection2.bin",
    ],
    "item_drops": [
        {"enemy_num": 17, "object_ids": [86]},
        {"enemy_num": 50, "object_ids": [87]},
        // etc
    ],
    "sequence": [
        {"type": "play_fmv", "fmv_id": 0},
        // etc
    ],
},
```
</details>

<table>
  <tr valign="top" align="left">
    <th>Property</th>
    <th>Type</th>
    <th colspan="2">Description</th>
  </tr>
  <tr valign="top">
    <td><code>path</code></td>
    <td>String<strong>*</strong></td>
    <td colspan="2">
      The path to the level's data file. Its name is also what the level's Lua
      script is called: <code>wall.tr2</code> runs
      <code>scripts/wall.lua</code> where the game ships one.
    </td>
  </tr>
  <tr valign="top">
    <td rowspan="7">
      <code>type</code>
    </td>
    <td rowspan="7">String</td>
    <td colspan="2">
      The level type, which must be one of the following values.
      Defaults to normal level.
    </td>
  </tr>
  <tr valign="top">
    <td><strong>Type</strong></td>
    <td><strong>Description</strong></td>
  </tr>
  <tr valign="top">
    <td><code>normal</code></td>
    <td>A standard level.</td>
  </tr>
  <tr valign="top">
    <td><code>gym</code></td>
    <td>
      At most one of these can be defined. Accessed from the photo option
      (object ID 73) on the title screen. If omitted, the photo option is not
      displayed.
    </td>
  </tr>
  <tr valign="top">
    <td><code>bonus</code></td>
    <td>
      Only playable when all secrets are collected. See
      <a href="./BONUS_LEVELS.md">Bonus levels</a> for full details.
    </td>
  </tr>
  <tr valign="top">
    <td><code>current</code></td>
    <td>
      One level of this type is necessary to read TombATI's save files. OG has a
      special level called <code>LV_CURRENT</code> to handle save/load logic.
      TRX does away with this hack. However, the existing save games expect the
      level count to match, otherwise the game will crash.
    </td>
  </tr>
  <tr valign="top">
    <td><code>dummy</code></td>
    <td>A placeholder level necessary to read TombATI's save files.</td>
  </tr>
  <tr valign="top">
    <td><code>sequence</code></td>
    <td>Object array<strong>*</strong></td>
    <td colspan="2">
      Instructions to define how a level plays out. See
      <a href="../SEQUENCES.md">Sequences</a> for full details.
    </td>
  </tr>
  <tr valign="top">
    <td><code>music_track</code></td>
    <td>Integer<strong>*</strong></td>
    <td colspan="2">The ambient music track ID.</td>
  </tr>
  <tr valign="top">
    <td><code>lara_outfit</code></td>
    <td>string</td>
    <td colspan="2">
      Defines the outfit to use for Lara, unless overridden by player choice.
      Optional; a level that names none, or names one the game does not offer,
      dresses Lara in the default outfit.
      See <a href="../../OUTFITS.md">Outfits</a> for full details.
    </td>
  </tr>
  <tr valign="top">
    <td><code>weather_type</code></td>
    <td>String</td>
    <td colspan="2">
      Enables per-level weather.
      Valid values: <code>rain</code>, <code>snow</code>.
      Omit for none.
    </td>
  </tr>
  <tr valign="top">
    <td><code>water_particles</code></td>
    <td>Boolean</td>
    <td colspan="2">
      Enables PSX-style underwater water particles for this level. These follow
      the weather effects toggle. Requires `sparks_gfx`. TR4 shows the
      particles in every water room and ignores this property.
    </td>
  </tr>
  <tr valign="top">
    <td><code>train_ground</code></td>
    <td>Integer</td>
    <td colspan="2">
      Marks the level as set on a moving train, like Desert Railroad, and
      gives the height of the ground beside the train in world units (256 is
      one click). The game draws the ground and the track at this height,
      with the rocks and cliffs of Desert Railroad beside them, and moves them
      at the <code>setup_uv_rotate</code> speed. Enemies do not walk onto the
      ground, and Lara and henchmen that fall onto it die. Omit for a level
      without a train.
    </td>
  </tr>
  <tr valign="top">
    <td rowspan="6"><code>train_death_camera</code></td>
    <td rowspan="6">Object</td>
    <td colspan="2">
      Places the camera that watches Lara die on the ground beside a train
      (see <code>train_ground</code>). The camera follows Lara along the X
      axis. Its Z position depends on where Lara lands. Omit to keep the
      normal camera when Lara dies there.
    </td>
  </tr>
  <tr valign="top">
    <td><code>min_z</code></td>
    <td>
      The start of the track along the Z axis, in world units.
    </td>
  </tr>
  <tr valign="top">
    <td><code>max_z</code></td>
    <td>
      The end of the track along the Z axis. Must be more than
      <code>min_z</code>.
    </td>
  </tr>
  <tr valign="top">
    <td><code>near_z</code></td>
    <td>
      The camera position when Lara is at or below <code>min_z</code>. The
      camera is one sector above the ground.
    </td>
  </tr>
  <tr valign="top">
    <td><code>mid_z</code></td>
    <td>
      The camera position when Lara is between <code>min_z</code> and
      <code>max_z</code>. The camera is 384 units above the ground.
    </td>
  </tr>
  <tr valign="top">
    <td><code>far_z</code></td>
    <td>
      The camera position when Lara is at or above <code>max_z</code>. The
      camera is one sector above the ground.
    </td>
  </tr>
  <tr valign="top">
    <td><code>pulse_flip_group</code></td>
    <td>Integer</td>
    <td colspan="2">
      Keeps the TR4 amber lights dark until the given flip group (0 to 9) is
      flipped, as in Inside the Great Pyramid. Omit for amber lights that
      pulse as soon as they are triggered.
    </td>
  </tr>
  <tr valign="top">
    <td><code>death_tile</code></td>
    <td>String</td>
    <td colspan="2">
      Controls the per-level death tile behavior.
      Valid values: <code>lava</code>, <code>rapids</code>, <code>electric</code>.
      Omit for lava.
    </td>
  </tr>
  <tr valign="top">
    <td><code>fog_transparency</code></td>
    <td>Boolean</td>
    <td colspan="2">
      Can be customized per level. See <a href="../GLOBAL_PROPERTIES.md#fog-transparency">the global property</a>
      for details.
    </td>
  </tr>
  <tr valign="top">
    <td><code>fog_color</code></td>
    <td>Float array or hex string</td>
    <td colspan="2">
      Can be customized per level. See <a href="../GLOBAL_PROPERTIES.md#fog-color">the global property</a>
      for details.
    </td>
  </tr>
  <tr valign="top">
    <td><code>fog_start</code></td>
    <td>Double</td>
    <td colspan="2">
      Can be customized per level. See <a href="../GLOBAL_PROPERTIES.md#draw-distance-fade">the global property</a>
      for details.
    </td>
  </tr>
  <tr valign="top">
    <td><code>fog_end</code></td>
    <td>Double</td>
    <td colspan="2">
      Can be customized per level. See <a href="../GLOBAL_PROPERTIES.md#draw-distance-max">the global property</a>
      for details.
    </td>
  </tr>
  <tr valign="top">
    <td><code>injections</code></td>
    <td>String array</td>
    <td colspan="2">
      Injection file paths. See <a href="../../INJECTIONS.md">Injections</a> for full
      details.
    </td>
  </tr>
  <tr valign="top">
    <td><code>inherit_injections</code></td>
    <td>Boolean</td>
    <td colspan="2">
      A flag to indicate whether or not the level should use the globally
      defined injections. See <a href="../../INJECTIONS.md">Injections</a> for full
      details.
    </td>
  </tr>
  <tr valign="top">
    <td><code>item_drops</code></td>
    <td>Object array</td>
    <td colspan="2">
      Instructions to allocate items to enemies who will drop those items when
      killed. See <a href="./ITEM_DROPS.md">Item drops</a> for full details.
    </td>
  </tr>
  <tr valign="top">
    <td><code>sfx_path</code><strong>²</strong></td>
    <td>String</td>
    <td colspan="2">
      The path to the sound effects (.sfx) file to use in this level. If this
      property is not defined, the default global file will be used.
    </td>
  </tr>
  <tr valign="top">
    <td><code>unobtainable_kills</code></td>
    <td>Integer</td>
    <td colspan="2">
      A count of enemies that will be excluded from kill statistics.
    </td>
  </tr>
  <tr valign="top">
    <td><code>unobtainable_pickups</code></td>
    <td>Integer</td>
    <td colspan="2">
      A count of items that will be excluded from pickup statistics.
    </td>
  </tr>
  <tr valign="top">
    <td><code>unobtainable_secrets</code></td>
    <td>Integer</td>
    <td colspan="2">
      A count of secrets that will be excluded from secret statistics. Useful for level demos.
    </td>
  </tr>
  <tr valign="top">
    <td><code>water_color</code></td>
    <td>Float array or hex string</td>
    <td colspan="2">
      Can be customized per level. See <a href="../GLOBAL_PROPERTIES.md#water-color">the global property</a> for
      details.
    </td>
  </tr>
</table>

**\*** Required property.  
**²** Tomb Raider 2 only.

A level and the title can hold other properties too. The engine does not read
them, and mods read them from the game flow file.

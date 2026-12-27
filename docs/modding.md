# Changing the game

Balance, maps and effects are plain files. Nothing has to be recompiled.

## Balance

All values are commented JSON files in `data/balance`:

| File | Content |
| --- | --- |
| `elements.json` | damage and healing of each element |
| `forms.json` | projectiles, beams (`maxReflections` = bounces off barriers, `healScale` and `structureScale` = healing and damage to walls), sprays, lightning, walls (`touchReach` = how far the elements in a solid wall reach, `otherDamage` = how much more everything but Earth harms it, `beamScale` = how much of a beam wears a barrier down), shields on yourself (`ward`), mines (`types` = what each kind of mine does), area and self casts (`burstRadius`, `burstScale` = what neighbours get, `healReserve` and `healRecovery` = how soon healing oneself gets weaker, and for how long). `castCooldown` and the `cooldown` of lightning, area and self are the pauses between casts |
| `statuses.json` | wet (`lightningMultiplier`), burning, chilled, frozen (`earthMultiplier` = how much more Earth hurts) |
| `magicks.json` | recipes, cooldowns, effects, and `slots`: how many a wizard can take into a fight |
| `match.json` | rules of the modes, sandbox |
| `bots.json` | how strong the bots are, see below |
| `night.json` | The Long Night: enemies and waves, see below |

Edit the copy **next to the server program** (`build/<preset>/bin/data`); the files in the source folder are copied there on every build. Nothing has to be recompiled. The server reads the files again after each match and sends them to all players, so only the host needs the changed files. If a file has a mistake, the server says where and keeps the old values.

## Maps

Maps are in `data/maps`. They are written once for one half (or quarter) and mirrored, which keeps them fair.

A new map is one new JSON file, no program change: start with a copy of the map closest to your idea. Put it into `data/maps` next to the game and you can try it at once under **Practice** or with bots under **Play**. To play it with others, add its name to `mapRotation` in `data/server.json`. The server only picks maps that fit the number of players; `"fitMapsToPlayers": false` turns that off. Players get the map from the server when a match starts; if their own copy differs, the lobby says so.

| Field | Meaning |
| --- | --- |
| `bounds` | `{"rect": [half width, half depth]}` or `{"circle": radius}` |
| `symmetry` | everything below is repeated this many times around the centre (2 or 4), unless an entry has `"mirror": false` |
| `border` | kind and height `h` of the wall around the map |
| `blocks` | obstacles: `kind` (for the look), `box` [half width, half depth] or `circle` radius, `pos` [x, z], `rot` in degrees, `h`; `"low": true` stops walking but not spells |
| `water` | shallow, makes wizards Wet |
| `ice` | slippery; starting, stopping and pushes take longer |
| `gaps` | holes with `"fill"`: `void` (the default), `water` or `lava`. Gaps that touch become one hole |
| `graves` | only for The Long Night: 8 to 40 places [x, z] where the dead climb out, on all sides |
| `altar` | only for The Long Night: [x, z] where the Lich appears |
| `points` | places to hold in Capture, 1 or 3, each repeated copy listed |
| `teamSpawns`, `ffaSpawns` | [x, z, direction in degrees]; `sandbox` and `dummies` are for practice |
| `safeEnd` | where the shrinking circle closes |
| `mode`, `size`, `players` | the mode without a vote (`tdm`, `lws`, `capture`, `night`; a map for the night is used for nothing else), and how many players the map is made for |

The look of a map is separate, in `data/effects/arenas.json`: a style for every kind of block (`bricks`, `rock`, `crystal`, `hedge`, `pillar`, `rubble`, `tree`, `beacon`, `well` or `model`), painted ground in layers, plants, small things, scenery, landmarks behind the edge, light, weather and ambient sound (`wind`, `water`, `garden`, `cave`, `heights`, `lava`, `snow`, `field`). The top of that file explains every entry. The look is generated inside the collision shapes, so the two always match. Two entries decide how things shine: `"material"` of a style (`dull`, `stone`, `metal`, `ice` or `cloth`, otherwise chosen by the kind of block) and `"gloss"` of a ground layer (0 to 1). A map without an entry there is playable in plain colours.

**F5** in the spell gallery, in practice or in the sandbox shows what the rules know about a map: collision, then also spawns, camera limits and the end of the circle, then also what can be seen from the cursor. F5 also shows gaps, ice and points. `WZ_MAP=my_map build/linux/bin/wizzwar_tests map` checks a map for dead ends, unreachable places, spots that are too safe, spawns in sight of each other and more.

The lobby shows a picture of each map from `assets/maps`. `scripts/map_pictures.sh my_map` takes one, then build again. A map without a picture gets a small drawn plan.

## Bots

`data/balance/bots.json` holds what makes a bot easy, normal or hard: how late it notices something, how far it aims past its target, how quickly it queues elements, how often it uses combinations and magicks, how often it dodges and how well it chooses. Bots use the same spells, health and cooldowns as players, so there is nothing else to change. They work out which spell to use from the balance files, so they adapt to your numbers.

## The Long Night

`data/balance/night.json` holds the enemies and the waves. A wave is one line, for example `{ "thrower": [4, 2], "sapper": [2, 1.5] }`: four Throwers for one wizard and two more for each further one. Add or remove lines for a longer or shorter night. For every enemy there are its health, speed and size, how long it shows a spell before it casts, the pause between two spells and how well it aims. Its spells do exactly what the same spells of a wizard do, so their damage is in the other files.

## Look, feel and sound of spells

`data/effects/effects.json` holds the light, particles, camera shake, hit reactions and sound volumes of the spells, `data/effects/arenas.json` the mood of the arenas (moonlight, mist, colours, torches). Both are commented and only change the presentation, never the rules, so every player can have their own.

The section `camera` in `effects.json` sets how the camera leans, follows and stops at the edge of the map, `moments` the low health warning, the time for multi-kills and the slow motion after the last kill. How wizards start, stop and slide around corners (`accelTime`, `stopTime`, `slideBoost`, `cornerAssist`) and how long an early button press is remembered (`inputBuffer`) are rules, so they are in `data/balance/match.json` on the server.

Every screen shows the same part of the battle, the 16:9 picture. Wider or taller screens get dark borders.

Press **F4** in the main menu, in training or in the sandbox for the **spell gallery**: it repeats any spell at any strength, in slow motion if you like, with a free camera. While it is open, the files next to the program are read again whenever you save them. `--effects DIR` watches another folder during normal play, for example `--effects data/effects` for the source files. The example buttons cover every element, walls, mines, the ward and all magicks. You can also look at the eight wizards and their victory dance. F3 shows the CPU and GPU time of every render pass.

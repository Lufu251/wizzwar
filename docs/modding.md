# Changing the game

Balance, maps and effects are commented JSON files in `data`. Which copy to edit:

- **You have the launcher:** `game/data` in `%LOCALAPPDATA%\Wizzwar` (Windows) or `~/.local/share/Wizzwar` (Linux). An update keeps the files that you added or changed. A new version may expect something that is missing in your changed file, and the release notes say so. **Repair** in the launcher puts the originals back and copies yours to `my changes`.
- **You downloaded a package:** the folder `data` next to the program. Nothing has to be built.
- **You built it yourself:** the folder `data` of the source code, and then build again. Nothing is compiled, but every build copies this folder next to the program (`build/<preset>/bin/data`) and overwrites what you changed there. The checks and scripts below read the folder of the source code too.

## Balance

| File in `data/balance` | Content |
| --- | --- |
| `elements.json` | damage and healing of each element |
| `forms.json` | projectiles, beams, sprays, lightning, walls, shields, mines, area and self casts |
| `statuses.json` | wet, burning, chilled, frozen |
| `magicks.json` | recipes, cooldowns, effects, and how many a wizard can take along (`slots`) |
| `match.json` | rules of the modes, and how wizards move. `killCreditTime`: whoever dies or leaves this many seconds after a hit counts as defeated by that enemy |
| `bots.json` | how fast, precise and clever bots are. They work out their spells from the other files, so they adapt to your numbers |
| `night.json` | The Long Night: enemies, the Lich, waves, champions and special waves |

Only the host needs the changed files: the server reads them again after each match and sends them to all players. If a file has a mistake, the server says where and keeps the old values.

A wave of The Long Night is one line, for example `{ "thrower": [4, 2], "sapper": [2, 1.5] }`: four Throwers for one wizard and two more for each further one. These lines are the beginning of the night. After the last one come the `mixes` of `endless`, again and again, with a Lich every `lichEvery` waves. `endless` also says how much stronger every wave is and when champions come; `twists` holds the special waves. Health and damage have to grow, otherwise a night might never be over.

## Maps

A new map is one new file in `data/maps`: start with a copy of the map closest to your idea. You can try it at once under **Learn > Practice** or **Play**. To play it with others, add its name to `mapRotation` in `data/server.json`. Players get it from the server.

| Field | Meaning |
| --- | --- |
| `bounds` | `{"rect": [half width, half depth]}` or `{"circle": radius}` |
| `symmetry` | `blocks`, `water`, `ice`, `gaps`, `props` and `ffaSpawns` are repeated this many times around the centre (2 or 4). An entry with `"mirror": false` is not, except for spawns. `teamSpawns` are listed for one team, the other gets them on the opposite side. Everything else is placed as it is listed |
| `border` | kind and height `h` of the wall around the map |
| `blocks` | obstacles: `kind` (for the look), `box` [half width, half depth] or `circle` radius, `pos` [x, z], `rot` in degrees, `h`; `"low": true` stops walking but not spells |
| `water` | shallow, makes wizards Wet |
| `ice` | slippery |
| `gaps` | holes with `"fill"`: `void` (the default), `water` or `lava`. Gaps that touch become one hole |
| `graves`, `altar` | only for The Long Night: 8 to 40 places [x, z] where the dead climb out, and the place where the Lich appears |
| `points` | places to hold in Capture, 1 or 3, each repeated copy listed |
| `teamSpawns`, `ffaSpawns` | [x, z, direction in degrees]; `sandbox` and `dummies` are for practice |
| `safeEnd` | where the shrinking circle closes |
| `mode`, `size`, `players` | the mode without a vote (`tdm`, `lws`, `capture`, `night`), and how many players the map is made for |

- **Look:** an entry in `data/effects/arenas.json`. The top of that file explains everything. Without an entry the map is playable in plain colours, but the check below asks for one.
- **Check:** F5 in practice shows collision, spawns, points and more. `WZ_MAP=my_map build/linux/bin/wizzwar_tests map` finds dead ends, unreachable places and unfair spawns.
- **Picture for the menus:** `scripts/map_pictures.sh my_map`, then build again.

## Look, feel and sound

`data/effects/effects.json` holds light, particles, camera, hit reactions and the volume of every sound, `data/effects/arenas.json` the look of the maps. They never change the rules, so every player can have their own.

- **Spells must stay easy to tell apart.** Every element has a colour and a sign of its own. `scripts/pictures.sh NAME spells` photographs all spells, then `scripts/pictures.sh --sheets NAME` puts all of one kind side by side: in colour, in grey, and as somebody sees them who cannot tell red from green.
- **No sound may be much louder than others of its kind.** `build/linux/bin/wizzwar_sounds` measures how loud each one seems and marks those that stick out. A new sound belongs into the list in `tests/loudness.hpp`.

**F4** in the main menu or in practice opens the **spell gallery**. It repeats any spell, in slow motion if you like, with a free camera. While it is open, the effect files are read again whenever you save them. `--effects data/effects` does the same with the source files during normal play.

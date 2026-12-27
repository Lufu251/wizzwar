# Performance

What was done to make Wizzwar start, load and run faster, how much each step gained, and what did not help.

All numbers come from one computer: RTX 4070 (driver 620.85.02), Ryzen 7 3700X, Linux, 1920x1080. "Before" is version 1.1.0. A change to the drawing only stayed if it saved at least 3 % of the graphics card's time in one of the scenes and more than the measurement varies. Slower cards may gain more or less.

## Result

| | Before | After (1.1.1) | 2.0.0 |
| --- | --- | --- | --- |
| Start until the first picture | 2342 ms | 639 ms | 670 ms |
| The very first start (the driver knows no pipelines yet) | 3090 ms | 851 ms | 913 ms |
| Longest frame while a map loads, depending on the map | 115 - 465 ms | 3 - 10 ms | 2 - 4 ms |
| Longest frame when returning to a map in memory | | 2 ms | 3 ms |
| Fight with eight wizards on High, slowest frames (p99), Ember Rift / Harvest Vale | 1.55 / 1.91 ms | 1.19 / 1.44 ms | 1.17 / 1.44 ms |
| The same fights, graphics card on average, High | 1.13 / 1.26 ms | 0.92 / 1.04 ms | 0.96 / 1.08 ms |
| Medium | 1.03 / 1.12 ms | 0.82 / 0.88 ms | 0.85 / 0.92 ms |
| Low | 0.69 / 0.72 ms | 0.50 / 0.51 ms | 0.51 / 0.54 ms |
| Memory of the program on High | 810 MB | 330 MB | 333 MB |
| Graphics memory on High | 292 MB | 386 MB | 393 MB |

2.0.0 has new light, materials, water, lava, scenery and wizards for about 4 % more time of the graphics card.

A real match with a server and seven bots stays at 1.1 ms (p99), with no frame longer than 2.8 ms. After 50 matches in a row the program uses 387 MB, after 20 it was 385 MB.

Two things cost more than before. The last maps stay in graphics memory, and the processor needs about 0.05 ms more per frame to decide what has to be drawn.

## Start and loading

| Change | Gain |
| --- | --- |
| Models are read in parallel, and a texture that many models share is unpacked only once | models 1259 -> 50 ms, 450 MB less memory |
| Sounds are made in parallel. Each has its own random numbers, so noisy ones differ a little from before (at most 1.4 dB) | sounds 640 -> 151 ms |
| Pipelines are created in parallel | very first start: 677 -> 191 ms |
| A map is prepared in a second thread (`client/src/maplook.cpp`), already in the lobby. The main thread only sends it to the graphics card. The last three maps and the one behind the menu are kept | longest frame 115 - 465 -> 3 - 10 ms |
| The second thread also fills the memory from which the card copies the map, in pieces of 4 MB, and a thread gives it back. The driver lets nobody draw while it makes or frees such memory, so one large piece cost 11 ms (2.0.0) | longest frame 3 - 12 -> 3 - 5 ms |

If a map is not ready in time, its name is shown on a dark screen and the countdown runs on top.

## Drawing

Each gain is the time of the graphics card for a whole frame on High, compared with the state just before the change.

| Change | Gain |
| --- | --- |
| The ground is drawn after what stands on it, so hidden ground is not shaded | up to 5 % (Forgotten Citadel), otherwise about 0 |
| Things are left out one by one if neither the camera nor the light in question can see them | 2 - 4 %, shadows of spells 28 - 38 % |
| One pipeline per kind of surface. Only what can be cut open in front of a hidden wizard uses `discard` | 2 - 6 % |
| Lights are assigned to 48 x 27 instead of 24 x 14 parts of the screen, and only where their circle reaches | 5 - 7 % |
| Image barriers wait only for the steps that use the image | 6 - 8 % |
| Everything below the ground (water in canals, lava, the walls of a chasm) has its own pipeline without `discard`. The card skips what the ground covers (2.0.0) | Frostmere: High 8 - 11 %, Low 33 % |
| Low only: colours with 32 instead of 64 bits, and 4 instead of 9 samples for the edges of shadows | 4 - 5 % on Low |

Low needs about 40 % less time than Medium and still shows every spell, danger zone and mark. On the first start the game measures the menu for about two seconds. If the card looks too slow for High, it suggests Medium or Low.

## What did not help

| Attempt | Result |
| --- | --- |
| Own pipeline cache on disk | nothing: the driver already keeps one, and it cannot help the very first start |
| Smaller colour format only for the glow | -0.7 to +1.8 %, within the noise |
| Smaller colour format for everything on High | 4 - 6 % faster, but with fewer steps in soft gradients. Only Low uses it |
| Not drawing the back of solid things | 0.5 - 2.6 % faster, too little for the risk of holes |
| Mipmaps for textures and ground | no gain, and the picture changes slightly |
| Even smaller parts of the screen for lights (80 x 45, 120 x 68) | 0.5 - 2 % faster, but two to four times the work for the processor |
| Contact shading with a cheaper blur | about 1 % |

Not tried: keeping the shadows of the moon from one frame to the next. They follow the player, so this would need a fixed grid and change the picture. They take 3 - 9 % of the time.

## Measure it yourself

```sh
scripts/benchmark.sh before           # about a minute and a half, close other programs first
# ... change something ...
scripts/benchmark.sh after
scripts/benchmark.sh --compare before after

scripts/pictures.sh before            # the same with pictures, to see whether the look has changed
scripts/pictures.sh --compare before after
```

The results are in `build/benchmark`. The scenes are the same in every run. The benchmark stops if there is only a software renderer, because its numbers say nothing about a graphics card. In the game, F3 shows the times of the current frame.

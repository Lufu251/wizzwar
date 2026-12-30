WIZZWAR @VERSION@

You need a graphics card and driver with Vulkan 1.3.

HOW TO PLAY
New here? Choose Tutorial in the main menu: twelve short lessons, then a first
match against easy bots.
Alone: Play starts a match with and against bots, or a duel against one. The Long
Night sends wave after wave of the dead: how far do you get? In Practice you try out
spells on dummies, and nothing counts. None of them needs a network.
With friends:
1. One of you chooses Host a game. The game runs on that computer and ends when
   its owner leaves.
2. Everyone else chooses Join a game. Games in the same network are in the list;
   otherwise enter the address of the host.
3. For friends over the internet, the host has to open UDP port 27500 in the
   router. "Not in your network?" in the lobby explains it.
A game that keeps running without you: start wizzwar_server instead, see
docs/hosting.md.
Lost the connection? The game brings you back by itself. After a crash, start it
again and choose Return to match.
Everybody needs the same version of the game. The Wizzwar Launcher always gets the
newest one by itself: https://github.com/Lufu251/wizzwar/releases/latest
Linux: ./install-menu-entry.sh puts the game into the menu of your desktop, for
your user only. With --remove it takes it away again.
The volume of the music is under Settings > Sound.

CONTROLS (can be changed under Settings > Controls)
Hold left mouse        walk towards the cursor
Q W E R                Water, Life, Shield, Cold
A S D F                Lightning, Arcane, Earth, Fire
Right mouse            cast forward (hold to charge or to keep a beam going)
Shift + right mouse    cast around yourself
Middle mouse           cast on yourself
Space                  cast a magick, if the elements match one that you took along
C                      clear all elements that are not cast yet
Tab                    scoreboard
Mouse wheel            zoom
Esc, F3, F11           menu, network statistics, fullscreen

Keep all files of this folder together, the game needs them. If the launcher has put
them here: an update keeps the maps you added and the files in data that you changed.
Repair in the launcher puts the original files back.
The settings of wizzwar_server are in data/server.json. It writes one small file per
match without names into the folder matches; wizzwar_stats matches adds them up.
The best nights of The Long Night are kept with names in records/nights.json;
"nightRecords": "" turns that off.

More: https://github.com/Lufu251/wizzwar
Sources and licences: ASSETS.md, assets/licenses, assets/fonts and licenses

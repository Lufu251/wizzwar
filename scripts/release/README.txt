WIZZWAR @VERSION@

You need a graphics card and driver with Vulkan 1.3.

HOW TO PLAY
1. One of you hosts: start wizzwar_server and open UDP port 27500 in the router.
2. Everyone else starts wizzwar, chooses Play and enters the host's address.
New here? Choose Tutorial in the main menu, it takes about five minutes. To play
alone, choose Training. Neither needs a server.
Lost the connection? The game brings you back by itself. After a crash, start it
again and choose Return to match.
Everybody needs the same version of the game.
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

Keep all files of this folder together, the game needs them.
The settings of the server are in data/server.json. It writes one small file per
match without names into the folder matches; wizzwar_stats matches adds them up.

More: https://github.com/Lufu251/wizzwar
Sources and licences: ASSETS.md, assets/licenses, assets/fonts and licenses

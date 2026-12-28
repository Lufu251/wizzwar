# Hosting

There are two ways: open a game from the menu when you play yourself, or run the separate server program on a machine that is always on.

## From the menu

**Host a game** asks for the mode, the map, a password if you want one, the number of places and bots. The name of the game and the port are under **More options**. **Open the game** starts the server inside the game and brings you to its lobby. It ends when you leave, and the others are told so.

- **Friends in your network** find the game by themselves under **Join a game**. If a firewall hides it, they type the address that your lobby shows under **Invite friends**.
- **Friends over the internet** need three steps. The button **Not in your network?** in the lobby shows them with your own numbers filled in:
  1. Tell your router to forward **UDP port 27500** to your computer ("port forwarding", "NAT" or "virtual server" on the page of the router).
  2. Allow the game in the firewall of your computer.
  3. Send your friends your public address. Searching for "what is my IP" shows it.

  The game cannot check whether this worked: ask a friend to try. Some providers share one address between many homes. Then forwarding does not help, and somebody else has to host, or you use a server.
- **Host settings** in the lobby and in the menu (Esc) changes bots, mode and map for the next match. The cross next to a name in the lobby, or in these settings during a match, removes a player: click it twice. Only the host can do that. Whoever was removed can come back, so set a password if you do not want them to.
- "UDP port 27500 is in use already" means that another game or server is open on this computer. Close it, or choose another port under **More options**. Friends then need the port as well.

A match on your own computer costs little: eight wizards need less than 0.1 ms per step.

## How games are found in the network

**Join a game** asks everyone in the local network once a second, on UDP port 27500, for as long as the screen is open. Games that you host and the server program both answer, as long as they use that port. An answer holds the name, places, mode, map, version and whether there is a password, never the password itself, and goes only to addresses in private networks. Nothing is sent to the internet.

## The server program

It is a console program without any graphics, window or audio dependency. Open or forward **UDP port 27500** and give your friends your public address.

```sh
cmake --preset server && cmake --build --preset server
build/server/bin/wizzwar_server --config my-server.json
```

Or with Docker:

```sh
docker build -t wizzwar-server .
docker run -d --name wizzwar -p 27500:27500/udp \
  -v "$PWD/data/server.json:/app/data/server.json:ro" \
  -v wizzwar-matches:/app/matches wizzwar-server
```

`data/server.json` holds the name, port, password, maximum players, mode, voting, map rotation and match limits; every entry is commented. Note that the password keeps strangers out but travels unencrypted, so do not reuse a real one.

Players vote in the lobby for one of the maps in the rotation that fit their number (the one just played is left out) and for the mode. The most votes win, a tie goes to the option listed first, and without votes the rotation and the map's own mode decide. `"voting": false` turns this off; a fixed `"mode"` leaves only the map to vote on.

After a match the first card is the **rematch**: the same map and mode once more. It needs more votes than any other map. It is gone when everybody has left the server.

The match starts at once when everybody in the lobby is ready. When more than half are (and at least two), a countdown of `lobbyCountdownSeconds` starts (30 by default, at most 60, 0 = off). It only stops if ready players leave or change their mind; players who come in meanwhile cannot stop it. If a team has no ready wizard at the end, the lobby says so and waits for one. Whoever was not ready stays in the lobby, sees the score of the running match and can enter with **Join match**, always into the smaller team.

**Mix teams** deals out the teams at random, ready players first. It works with three or more players, once every 5 seconds for the whole lobby, and not in the last 5 seconds of the countdown.

Whoever joins a running Team Deathmatch or Capture first waits as long as after a death; in Last Wizard Standing they wait for the next round, in The Long Night for the end of the wave.

**The Long Night** needs a map of its own, `ruined_chapel`, which no other mode uses. If it is in the `mapRotation`, players can vote for the mode, and it can be begun alone. `"mode": "night"` plays nothing else. Bots count as wizards there: more of them bring more enemies.

Players can send **pings** to their team and **emotes** to everyone, never free text. The server passes on a few at once and then one every two seconds for each player; more are dropped without a penalty. There is nothing to set up.

To play or practise alone you need none of this: choose **Play** or **Practice** in the game.

## Bots

`"bots"` in `data/server.json` is the number of places that bots fill up to, `"botStrength"` is `easy`, `normal` or `hard`. With `"bots": 4`, one player gets three bots and three players get one. `0` turns them off, and a player who is alone gets a sandbox.

- Bots never keep anybody out. Whoever joins a running match takes over the wizard of a bot with everything: team, score, place and health. If the bot is down, they come back when it would have.
- When a player leaves, a bot goes on with their wizard. While the connection of a player is lost, a bot stands in until they are back.
- Bots do not vote and are always ready. When the last person leaves, the match ends.
- The strengths differ in reaction, aim, combinations and choice of spells, never in health or damage. The numbers are in `data/balance/bots.json`.

## Match statistics

The server writes one small file per match into the folder `matches`, next to its `data` folder. `"matchLog"` in `data/server.json` changes the folder, `""` turns it off. The files hold what is needed for balancing: which spells were cast, hit, did damage and killed, the result, the length and the map. They hold no names and no addresses; players are only numbers. Matches in the game itself and the sandbox write nothing. Bots are marked, and `wizzwar_stats` leaves matches with bots out unless you add `--bots`. If a file cannot be written, the server says so and the game goes on.

`wizzwar_stats` adds them up:

```sh
wizzwar_stats matches                      # everything
wizzwar_stats matches --groups             # beams, rocks, mines ... instead of every single mix
wizzwar_stats matches --map ember_rift --mode capture --since 2026-12-01
```

In Docker: `docker exec wizzwar /app/wizzwar_stats /app/matches`.

- **Hits** count every wizard once per cast. **Damage** is what a spell really took, so it is never more than the health that was left. The share of kills covers enemies only.
- A wizard who is pushed into a gap is a kill of the spell that hit them last.
- Matches that ended because players left or the server was stopped are left out. `--early` counts them too.
- Every file holds a number for the balance files. If it changed between matches, the tool says so; `--balance ID` shows one version alone.
- Below 20 matches the differences are mostly chance.

## When someone loses the connection

- The server notices after 3 to 8 seconds. Then the wizard leaves the field, but the place, team and score stay reserved for `reconnectSeconds` (60 by default, at most 600, 0 = off). The scoreboard shows the others how long.
- The game reconnects by itself. After a crash, **Return to match** in the main menu does it. The server recognises players by a random key it gave them, never by name or address. The password is needed as well.
- A reserved place counts as taken, and it keeps a team from being empty, so the match goes on. If nobody is connected any more, the match ends at once. Last Wizard Standing starts no new round while fewer than two players are connected.
- If the match ends first, the place stays reserved in the lobby. The next match does not wait for it.
- Leaving through the menu, closing the game or being kicked frees the place at once.
- A wizard who leaves the field within 6 seconds after an enemy's hit (`killCreditTime` in `data/balance/match.json`) counts as defeated by that enemy, however they left.

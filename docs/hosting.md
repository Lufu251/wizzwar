# Hosting a server

The server is a console program without any graphics, window or audio dependency. Open or forward **UDP port 27500** and give your friends your public address.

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

Whoever joins a running Team Deathmatch or Capture first waits as long as after a death; in Last Wizard Standing they wait for the next round.

Players can send **pings** to their team and **emotes** to everyone, never free text. The server passes on a few at once and then one every two seconds for each player; more are dropped without a penalty. There is nothing to set up.

To practise alone you need no server: choose **Training** in the game.

## Match statistics

The server writes one small file per match into the folder `matches`, next to its `data` folder. `"matchLog"` in `data/server.json` changes the folder, `""` turns it off. The files hold what is needed for balancing: which spells were cast, hit, did damage and killed, the result, the length and the map. They hold no names and no addresses; players are only numbers. Training and a server with one player write nothing. If a file cannot be written, the server says so and the game goes on.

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

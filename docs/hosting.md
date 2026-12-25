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
  -v "$PWD/data/server.json:/app/data/server.json:ro" wizzwar-server
```

`data/server.json` holds the name, port, password, maximum players, mode, voting, map rotation and match limits; every entry is commented. Note that the password keeps strangers out but travels unencrypted, so do not reuse a real one.

Players vote in the lobby for one of the maps in the rotation that fit their number (the one just played is left out) and for the mode. The most votes win, a tie goes to the option listed first, and without votes the rotation and the map's own mode decide. `"voting": false` turns this off; a fixed `"mode"` leaves only the map to vote on.

The match starts once everybody in the lobby is ready. Whoever joins a running Team Deathmatch or Capture first waits as long as after a death; in Last Wizard Standing they wait for the next round.

To practise alone you need no server: choose **Training** in the game.

## When someone loses the connection

- The server notices after 3 to 8 seconds. Then the wizard leaves the field, but the place, team and score stay reserved for `reconnectSeconds` (60 by default, at most 600, 0 = off). The scoreboard shows the others how long.
- The game reconnects by itself. After a crash, **Return to match** in the main menu does it. The server recognises players by a random key it gave them, never by name or address. The password is needed as well.
- A reserved place counts as taken, and it keeps a team from being empty, so the match goes on. If nobody is connected any more, the match ends at once. Last Wizard Standing starts no new round while fewer than two players are connected.
- If the match ends first, the place stays reserved in the lobby. The next match does not wait for it.
- Leaving through the menu, closing the game or being kicked frees the place at once.
- A wizard who leaves the field within 6 seconds after an enemy's hit (`killCreditTime` in `data/balance/match.json`) counts as defeated by that enemy, however they left.

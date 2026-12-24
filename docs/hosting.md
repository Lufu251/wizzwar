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

The match starts once everybody in the lobby is ready. Joining a running Team Deathmatch or Capture puts you straight in; in Last Wizard Standing you wait for the next round.

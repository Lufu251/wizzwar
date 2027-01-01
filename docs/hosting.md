# Hosting

Open a game from the menu when you play yourself, or run the server program on a machine that is always on.

## From the menu

**With friends > Host a game** first asks for the settings, on three pages: **Game**, **Players and bots** and **Rules**. If you change nothing, just open the game. The settings are those that `server.json` has for the server program: name, password, port, places, votes, bots, mode, maps, and when a match is won. **Open the game** then starts the server inside the game and takes you to its lobby, where the address for your friends stands at the top left. From there on it is like any other server: you have one vote like everybody, and the settings stay as they are. To change them, leave and open the game again. It ends when you leave.

The settings are remembered for the next time, except for the password. Without one, everybody in your network can join.

- **Friends in your network** find the game under **With friends > Join a game**. If a firewall hides it, they type the address that stands under the settings, next to **Invite friends**.
- **Friends over the internet** need three steps. **Not in your network?** under the settings shows them with your own numbers:
  1. Forward **UDP port 27500** to your computer in your router ("port forwarding", "NAT" or "virtual server").
  2. Allow the game in the firewall of your computer.
  3. Send your friends your public address. Searching for "what is my IP" shows it.

  The game cannot check whether this worked, so ask a friend to try. Some providers share one address between many homes. Then somebody else has to host, or you use a server.
- **Port in use already?** Another game or server is open on this computer. Close it, or choose another port on the page **Game** and tell your friends.
- **Somebody is there who should not be?** Leave, set a password and open the game again.

## The server program

`wizzwar_server` is in every package and needs no graphics card. Open or forward **UDP port 27500** and give your friends your public address.

```sh
wizzwar_server --config my-server.json        # without --config it uses data/server.json
```

**Docker**, in the folder of the source code:

```sh
docker build -t wizzwar-server .
docker run -d --name wizzwar -p 27500:27500/udp \
  -v "$PWD/data/server.json:/app/data/server.json:ro" \
  -v wizzwar-matches:/app/matches -v wizzwar-records:/app/records wizzwar-server
```

**Linux with systemd**, so that it starts with the computer and again after a crash: unpack the game so that `/opt/wizzwar/wizzwar_server` exists, copy `data/server.json` to `/etc/wizzwar/main.json` and change it there. Then take [`wizzwar@.service`](https://github.com/Lufu251/wizzwar/blob/main/scripts/release/wizzwar@.service) and run

```sh
sudo cp wizzwar@.service /etc/systemd/system/
sudo systemctl enable --now wizzwar@main      # reads /etc/wizzwar/main.json
```

## Settings

Every entry in `data/server.json` is commented there. Good to know:

- The **password** travels unencrypted, so do not reuse a real one.
- **Voting:** the most votes win, and without votes the `mapRotation` decides. A fixed `"mode"` leaves only the map to vote on.
- **Bots** fill the game up to the number in `"bots"` and make room for everyone who joins. With `0`, a match needs two people, and only The Long Night can be played alone. `"botStrength"` sets how good they are.
- **Bots per team:** in modes with two teams, `"blueBots"` and `"redBots"` set how many each team has, and `"blueStrength"` and `"redStrength"` how good they are: for example 3 normal ones against 2 hard ones. If only one number is given, the other team gets as many bots as it needs for equal teams.
- **Votes on the bots:** in the lobby the players vote on number and strength, for each team. The most votes win, and a tie goes to fewer and to easier bots. A vote counts until its player leaves. There are never more wizards than places: people come first, and the larger team gives up a bot first. To play together against bots, vote for none on your own team. `"voteBots": false` turns the votes off.
- **The Long Night** needs the map `ruined_chapel` in the `mapRotation`. Bots count as wizards there: more of them bring more enemies.
- **Best nights:** the server keeps the five best nights for every size of group in `records/nights.json`, **with the names of the players**, and shows them to everybody who joins. It holds no addresses. Delete the file to start again, or set `"nightRecords": ""` to keep none. Whoever hosts from the menu finds the switch in the settings.
- **Watching:** up to `"watchers"` people (0 to 4) can watch. In the lobby they are a third group, next to the teams, and everybody can change between them. They have places of their own, so they take none from the players, and nobody waits for them. Whoever joins a full game watches too. If only bots play, those who watch start the match.
- **Lost connections:** place, team and score stay reserved for `reconnectSeconds`. Leaving through the menu frees the place at once.
- Players in the same network see the server under **Join a game** only if it uses port 27500.

## Match statistics

The server writes one small file per match into the folder `matches`: spells, hits, damage, kills, result and map, never names or addresses. `wizzwar_stats` adds them up:

```sh
wizzwar_stats matches                      # everything
wizzwar_stats matches --groups             # beams, rocks, mines ... instead of every single mix
wizzwar_stats matches --map ember_rift --mode capture --since 2026-12-01
docker exec wizzwar /app/wizzwar_stats /app/matches
```

- Matches with bots are left out unless you add `--bots`, and matches that ended early unless you add `--early`.
- If the balance files changed between matches, it says so. `--balance ID` shows one version alone.
- Below 20 matches the differences are mostly chance.

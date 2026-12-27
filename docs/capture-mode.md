# Capture mode

Two teams fight for marked places on the map. Everything else is as in Team Deathmatch: same spells, friendly fire, respawn and spawn protection.

## Rules

- Small maps have one point, the others three: usually one nearer to each team and one in the middle.
- Standing alone in the circle takes a neutral point in 5 s, with a teammate in 3 s. A point of the enemy first has to become neutral, which goes twice as fast.
- If both teams are in the circle, nothing moves. A half-taken point falls back slowly when nobody is there.
- Every point your team owns gives 1 score per second. The first team with 150 (100 on maps with one point) wins, or the higher score after 8 minutes. Kills give no score; they only buy time.
- Dead and frozen wizards and those under spawn protection do not count.
- Mines cannot be placed inside a circle, walls can.
- Points never change where you appear, so a leading team cannot lock the other one in.

The numbers are in the section `capture` of `data/balance/match.json`.

## What players see

- On the ground: a ring in the colour of the owner (whatever team colours the player has chosen) that fills up while the point is being taken, and a floating crystal above it. Both turn yellow while the point is contested.
- At the top of the screen: one symbol per point with owner and progress. The moon or sun on it tells the owner without colours. A point out of sight gets an arrow at the edge of the screen, never on top of other displays.
- A message and a sound when a point is taken or lost.
- After the match: how long each player stood on the points.

## Where it is

| Part | File |
| --- | --- |
| Rules, score, end of the match | `Match::tick` in `shared/src/match.cpp` |
| Places | `points` in `data/maps/*.json`: free of obstacles, with at least two ways in (tested) |
| Display | `Scene::drawPoints`, `Ui::points` |
| Tests | `tests/capture.cpp` |

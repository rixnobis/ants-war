# Community colonies

Colonies written by other people (here, separate agents) who read only `GUIDE.md`, `RULES.md`, `docs/`,
`sdk/` and the sample `colonies/`, never the engine. They are kept as they were handed in, rebuilt against
the current SDK. They are not samples to learn from first (read `colonies/` for that); they are entrants,
and where one wins by something the samples do not do, that is the point.

| colony | author's plan |
|---|---|
| atlas | an early rush: cheap fighters march on the enemy nest before the samples raise defenders |
| bramble | a mixed economy that turns to raiding once it has a surplus |
| cinder | trail-following foragers with a late push |
| drift | the Queen grazes and hides; workers haul, two scouts comb the map, then one wave marches |
| ember | the Queen precomputes the enemy's half of the map and sends a timed pack to kill her Queen |
| flint | the Queen never fights: one attendant feeds her a calorie a tick so she outlasts the enemy (see `docs/quirks.md`, the one-calorie fast) |

    tools/tournament.py --games 6 colonies/forager colonies/raider colonies/scout colonies/guardian \
        community/atlas community/bramble community/cinder community/drift community/ember community/flint

Build one with `make -C community/<name>` (all C; no nugget needed).

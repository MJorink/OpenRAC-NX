# Mission rules (example)

An example for mod authors, for Ratchet: Deadlocked: a script mod that needs no
compiler. Missions pay more bolts and Dread Points, weapons earn more XP, and
firing can cost no ammo, each by a setting the launcher and the game's menu
show.

It wraps four of the game's [hook points](../../docs/reference/hooks-rac4.md):

- `rac4.mission.bolt_reward` and `rac4.mission.points_reward`: the result
  changed;
- `rac4.weapon.add_experience`: an argument changed before the game's own runs;
- `rac4.weapon.take_ammo`: taken only when its setting is on.

Copy the folder, change the id and the name in `openrac-mod.json`, and package
it with `tools/package_mod.py` ([packaging](../../docs/packaging-and-releases.md)).

# OpenRAC's changes to rac2-decomp

Applied to [rac2-decomp](https://github.com/OpenRAC/rac2-decomp) (`games/rac2/decomp`) by `python3 tools/sources.py apply`; how to change them: [docs/SOURCES.md](../../../docs/SOURCES.md).

<!-- patches:begin -->
<!-- Written by tools/sources.py save; do not edit. -->
| Patch | What |
|---|---|
| [0001-bolt-pickup-limit-of-the-loaded-level.patch](0001-bolt-pickup-limit-of-the-loaded-level.patch) | Under OPENRAC_HOSTGEN, moby_spawn_bolt_pickups and part_spawn_bolt_pickups (both releases) take their bolt pickup limit from openrac_rac2_bolt_pickup_limit(). |
| [0002-collision-points-turned-by-the-port.patch](0002-collision-points-turned-by-the-port.patch) | Under OPENRAC_HOSTGEN, CollLine and CollSphere (func_002761F8, func_00277258) hand the loop over a moby's collision points to openrac_rac2_turn_points() (port/game/rac2/host/collision_points.c), which computes the same bits three lanes at a time. |
<!-- patches:end -->

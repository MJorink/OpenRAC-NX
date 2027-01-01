# Game checks

Each game has its own folder. Most checks run a built game by script and check the pages it
prints and the pictures it draws. Those need the player's disc, so CI does not run them.

| Script | What it checks |
| --- | --- |
| `hidden_run.py` | Any game: no check of its own; plays one hidden, muted run of under a minute with scripted presses and puts its pictures on one sheet. Checks may call its `run()`. |
| `pace.py` | Any game: the same presses in real time at the original, 60 and unlimited frame rates; fails unless the ticks a second and the hero's path are the same, and tables the frame times. |
| `rac3/menus.py` | Up Your Arsenal: walks every front-end page and checks each one prints, responds and keeps running. |
| `rac3/online.py` | Up Your Arsenal: hosts and joins a game through the online menus with two clients and a server on this computer, and fails unless both players are in the match. Also runs one client by script. |
| `rac3/netlab.py` | Up Your Arsenal: plays online matches with two clients on bad connections and slow computers, and fails when a player is shown too late, jumps, stops, or the game loses ticks. No screen needed. |
| `rac3/netmany.py` | Up Your Arsenal: one match of many real clients spread over several computers, with a server on another; measures bytes, server and client processor time, and how late and wrong every console showed every player. |
| `rac3/badlink.py` | No check of its own: a bad connection to play through, by hand or in `netlab.py`. |
| `rac3/widgets.py` | Up Your Arsenal: no check of its own; lists the widgets of a match's HUD from a memory dump. |
| `rac3/flashes.py` | Up Your Arsenal (NTSC-U): fires the Nitro Launcher and fails on a flat picture or a flash that does not brighten the frame. |
| `rac4/ctests.py` | Builds and runs Deadlocked's C tests and shared C and C++ checks without CMake, a window or a disc. Needs Clang, ar and the SDL3 and xxHash headers. Use `--list` for names, `--jobs N` to set parallelism, `--sanitize` for address and undefined behaviour checks and `--luau SOURCE` to include the script binding. |
| `rac4/online.py` | Deadlocked: plays an online match with two or more hidden consoles and a server on this computer, prints how late and how far off each console sees the others, and fails unless everybody is in the match and moves. `--link` puts them on a bad connection. |
| `rac4/sweep.py` | Deadlocked: starts every level, mission and local match with seeded players who walk, shoot, pause and die, and tables what crashed, hung, grew in memory or showed one colour. `--headless` needs no graphics card. |
| `rac4/menus.py` | Deadlocked: walks the title, a new game, saving and loading, the pause menu and every page of its options at 4:3, 16:9 and 21:9, and checks each page prints, responds and is the same at every aspect. |
| `rac5/memory_sums.py` | Size Matters: no run of its own; compares the memory of two runs, blank by blank, from what `OPENRAC_MEMORY_SUMS` wrote. Two computers can play in step only while there is no difference. |

## The network lab

```sh
python3 port/tools/game_checks/rac3/netlab.py run quick \
  --server-jar server.jar --exe port/build/release/openrac-rac3-pal --data build/data/rac3pal
```

`netlab.py list` shows every case: distance, loss, jitter, reordering, Wi-Fi holds, a slow line, no
UDP, a new address, a broken connection, slow computers and hangs. `run all` plays them all, and
`run my --guest "delay=120 loss=4"` plays your own. The table shows, for each player, how late and
how wrong the other one was shown. The weapon cases hit the guest with every weapon, and the vehicle
cases get in, drive and get out. `three` and `four` play with more players. `mines` and
`units` also compare the mines, AI units and turrets of the consoles. `flags` plays Capture the Flag:
the host takes a flag, drops it, takes it again, brings it home, and both consoles have to agree on it.

`netlab.py compare OLD NEW` puts the results of two builds side by side and fails when any number got
worse. Two runs are never the same, so play each build a few times with another `--seed` and give all
the folders: `compare old1,old2,old3 new1,new2,new3`. It uses the middle value.

Run one lab at a time, because labs use the same addresses. `--jobs N` plays N matches at once:
use at most half as many as the computer has cores, or the games lose ticks. On macOS, first run
`sudo ifconfig lo0 alias 127.0.0.2` and the same for `127.0.0.3` to `127.0.0.5`.

Run a script with `--help` for its arguments. A new check for any game goes in `<game>/` here,
with a row in this table.

Shared harnesses stay in their own folders: `port/tools/regress` (level tours for every game),
`port/tools/perf`, `port/tools/interface_runs`.

#!/usr/bin/env python3
"""Classic mode's sprites that are not where they belong on the table.

    check_classic_sprites.py [-v] [NAME...]

Plays every special moment of both tables and of the bonus boards, with the
ball thrown all over so that the GBA's camera goes up and down, and reads the
sprites of each frame (PINBALL_CLASSIC_LOG, bridge/nx_classic_bridge.h). About
a minute, without a window. NAME: only the plays whose name starts so (-l lists
them). GAME=PATH: another build than build/host's. KEEP=FOLDER keeps the logs.

It fails with a sprite outside the GBA's view that keeps its place on the
screen while the camera moves: the game holds it at an edge of the view, and
the picture of the whole table shows it following the ball.

-v also lists what is to be looked at, and may be the game's own doing:
  jumps    out of the GBA's view, it moves by more than 12 pixels in a frame
  blinks   out of the GBA's view, it is away for 1 to 3 frames
  outside  it is past the table's edges
  twice    it is drawn in two places at once
"""
import argparse
import collections
import concurrent.futures
import os
import pathlib
import random
import re
import subprocess
import sys
import tempfile

PORT = pathlib.Path(__file__).resolve().parent.parent
GAME = pathlib.Path(os.environ.get("GAME", PORT / "build/host/pinballnx")).resolve()
FIELDS = ["RUBY", "SAPPHIRE", "DUSCLOPS", "KECLEON", "KYOGRE", "GROUDON", "RAYQUAZA", "SPHEAL"]
WIDTH, HEIGHT = 240, 160
START = 2100  # the table's opening is over: a ball moved before it sends the camera where it never is
BALLS = {(0, 70), (1, 74), (0, 40), (1, 39)}  # the camera goes after them
EDGES = {(0, 81), (1, 85)}  # the board's right edge, drawn past it

# NAME: last frame, the ball thrown from and to (0: not), actions (nx_game_bridge.c)
TABLES = {
    "plain": (9000, 0, 0, ""),
    "sweep": (6000, START, 6000, ""),
    "catch": (5000, START, 3000, "1800:catchmode,3060:reveal,3300:catchhit,3400:catchhit,3500:catchhit,3700:caught"),
    "catchlow": (5000, START, 5000, "1800:catchmode,2600:reveal,3500:catchhit,3700:catchhit,3900:caught"),
    "jirachi": (5000, START, 5000, "1800:jirachi,2600:jirachi,3500:catchhit,3700:catchhit,3900:caught"),
    "catchlate": (4500, 2720, 4500, "1800:catchmode,2600:reveal,2700:timeup"),
    "jirachilate": (4500, 2770, 4500, "1800:jirachi,2600:jirachi,2700:timeup"),
    "hatchlate": (4800, 2920, 4800, "2235:hatchid172,2420:ballhold,2900:timeup"),
    "evolate": (4500, 2500, 4500, "1800:evomode,2200:evoitem1.1,2480:timeup"),
    "travellate": (4500, 2620, 4500, "1800:travelmode,2600:timeup"),
    "hatch": (6000, 2300, 6000, "1800:hatchmode,4500:egghit,4800:egghit"),
    "hatchling": (4400, 2800, 4400, "2235:hatchid172,2420:ballhold"),
    "evo": (6000, START, 6000, "1800:evomode,2200:evoitem0.0,2700:evoitem1.1,3200:evoitem2.3,3700:evoitem4.5,"
                               "4200:evoitem5.7,4700:evoitem6.2,5200:evoitem7.4,5600:evoitem8.6"),
    "evolve": (4500, 0, 0, "1800:evomode,2100:evolve,3400:evowell,3500:center"),
    "evowell": (4500, START, 3000, "1800:evomode,2000:evowell,3100:center"),
    "travel": (5000, 2600, 3400, "1800:travelmode,3500:travelleft,3600:center"),
    "travelright": (4000, 0, 0, "1800:travel,2600:travelright,2700:center"),
    "shop": (4000, 3000, 4000, "1799:coins,1800:shop"),
    "egg": (4000, 2800, 4000, "1800:egg"),
    "hole": (4500, START, 2500, "1800:bonushole,2600:center"),
    "boss": (4500, START, 2500, "1790:nextkecleon,1800:bosshole,2600:center"),
    "saver": (4500, 0, 0, "1790:saver,1800:drain,2600:saver,2620:drain,3400:nosaver,3410:drain"),
    "over": (6000, 0, 0, "1790:nosaver,1791:lastball,1800:drain"),
    "kick": (5000, START, 5000, "1790:pikapair,1800:pikacharge,2200:kickleft,2800:kickright,3300:pikaright,"
                                "3301:pikacharge,3600:kickright"),
    "pichu": (5000, START, 5000, "1800:pichuwalk,3500:pichuexit"),
    "balls": (5000, START, 5000, "1800:greatball,2400:ultraball,3000:masterball,3600:pokeball"),
    "spin": (5000, START, 5000, "1800:spinner,2600:chargeup,3400:chargeup"),
    "party": (5000, 2900, 4800, "1800:evoready,1900:party,2000:shop,4400:evoover"),
}
RUBY = {
    "lotad": (6000, START, 6000, "1700:lotad"),
    "pond": (6000, START, 6000, "1800:pondswitch,2100:pondhit,2400:pondswitch,2900:pondswitch,3400:pondswitch,"
                                "3900:pondswitch,4400:pondswitch,4900:pondswitch,5400:pondswitch"),
    "whiscash": (6000, START, 6000, "1790:whiscash,1800:pondswitch,2500:fishhit,3400:whiscash,3401:pondswitch,4000:fishcatch"),
    "chikorita": (6000, START, 6000, "1800:leaf,2200:punch,2400:leafhit,2900:jab,3200:leaf,3800:leafhit,4400:bumperhit"),
    "gulpin": (6000, START, 6000, "1800:gulpin,2200:gulpin,2700:gulpin,3300:prizelife,4000:prizeoff,4500:nuzleaf,"
                                  "5000:nuzleafedge"),
    "cave": (6000, START, 6000, "1800:midguard,2200:highguard,2700:cave,3300:aerodactyl,4000:totodile,4700:hatch"),
}
SAPPHIRE = {
    "gates": (6000, START, 6000, "1800:minun,2200:plusle,2700:wallready,3300:minun,3600:plusle,4400:lift"),
    "seedot": (6000, START, 6000, "1800:shroomish,2000:seedot,2400:seedot,2900:seedot,3500:seedotleave,4300:wailmer"),
    "zigzagoon": (6000, START, 6000, "1800:zigready,2200:zigstop,3000:pelwatch,3500:pelopen"),
    "pelipper": (6000, START, 2400, "1800:pelwatch,2100:pelopen,2500:pelcatch"),
}
BONUS = {
    "": (9000, ""),
    "-lose": (6000, ",3000:nosaver,3010:drain,3600:timeup"),
    "-win": (7000, ",3000:ballsaved,3800:bonuswin"),
    "-boss": (7000, ",2600:dusclopsnow,2600:kecleonscope,2700:kecleonhit,2700:sphealnets,3000:bossbeaten"),
    "-take": (7000, ",3000:bosstaken,5500:bosscatch"),
}


def thrown(actions, start, end, seed):
    """The actions, with the ball put every 55 frames at another height."""
    chance = random.Random(seed)
    out = [a for a in actions.split(",") if a]
    if start:
        for i, frame in enumerate(range(start, end, 55)):
            out.append("%d:ball%d.%d.%d.%d" % (frame, chance.choice([110, 120, 130, 140]), [60, 350, 130, 300, 200, 380, 90, 250][i % 8],
                                               chance.randint(-60, 60), chance.randint(-100, 50)))
    return ",".join(sorted(out, key=lambda a: int(a.split(":")[0])))


def plays():
    for table, script, own in (("ruby", "soak_ruby", RUBY), ("sapphire", "play_sapphire", SAPPHIRE)):
        for name, (last, start, end, actions) in {**TABLES, **own}.items():
            yield f"{table}-{name}", script, last, thrown(actions, start, end, 1)
        yield f"{table}-sweep2", script, 6000, thrown("", START, 6000, 7)
    for board in FIELDS[2:]:
        for name, (last, actions) in BONUS.items():
            yield board.lower() + name, "soak_ruby", last, f"1700:{board.lower()}{actions}"


def group_names():
    names = {}
    for line in open(PORT.parent / "include/constants/sprite_groups.h"):
        found = re.match(r"\s*#define SG_(\w+)\s+(\d+)\b", line)
        if found and not found[1].endswith("_BASE"):
            board, _, name = found[1].partition("_")
            if board in FIELDS:
                names.setdefault((FIELDS.index(board), int(found[2])), name)
            elif found[1].startswith("BALL_SAVE"):
                for table in (0, 1):
                    names.setdefault((table, int(found[2])), found[1])
    return names


def frames(path):
    """(frame, field, cameraX, cameraY), {(group, sprite, 0; 1: its second place...): (x, y, w, h)}: the table's."""
    head = None
    for line in open(path):
        if line[0] == "F":
            if head:
                yield head, sprites
            head, sprites = tuple(map(int, line.split()[1:5])), {}
        else:
            group, index, _, screen, x, y, w, h, _ = map(int, line.split())
            if not screen:
                times = 0
                while (group, index, times) in sprites:
                    times += 1
                sprites[group, index, times] = x, y, w, h
    if head:
        yield head, sprites


def check(path):
    """{(kind, field, group): [times, first frame, detail]}, frames read."""
    found, still, last, before, count = collections.OrderedDict(), {}, {}, None, 0

    def add(kind, field, group, frame, detail):
        found.setdefault((kind, field, group), [0, frame, detail])[0] += 1

    for (frame, field, cx, cy), sprites in frames(path):
        count += 1
        if before and before[0][:2] != (frame - 1, field):
            still, last, before = {}, {}, None
        for key, (x, y, w, h) in sprites.items():
            group = field, key[0]
            sx, sy = x - cx, y - cy
            # Two rows at the top are nobody's view: the game holds things there.
            out = sx + w <= 0 or sx >= WIDTH or sy + h <= 2 or sy >= HEIGHT
            old = before and before[1].get(key)
            if group in EDGES:
                continue
            if key[2] and sprites[key[0], key[1], 0][:2] != (x, y):
                add("twice", *group, frame, f"at {x},{y}")
            if x + w <= 0 or x >= 256 or y + h <= 0 or y >= (448 if field < 2 else 256):
                add("outside", *group, frame, f"at {x},{y}")
            if old:
                ox, oy = old[0] - before[0][2], old[1] - before[0][3]
                if out and (sx, sy) == (ox, oy):
                    run = still.setdefault(key, [0, 0])
                    run[0] += 1
                    run[1] += abs(cx - before[0][2]) + abs(cy - before[0][3])
                    if (cx, cy) != before[0][2:] and run[0] >= 5 and run[1] >= 10 and group not in BALLS:
                        add("follows", *group, frame, f"at {x},{y}, {sx},{sy} from the camera")
                else:
                    still.pop(key, None)
                was_out = ox + old[2] <= 0 or ox >= WIDTH or oy + old[3] <= 2 or oy >= HEIGHT
                if (out or was_out) and abs(x - old[0]) + abs(y - old[1]) > 12:
                    add("jumps", *group, frame, f"{old[0]},{old[1]} to {x},{y}")
            else:
                still.pop(key, None)
                if key in last and out and last[key][1] and 1 < frame - last[key][0] <= 4:
                    add("blinks", *group, frame, f"at {x},{y}, away {frame - last[key][0] - 1}")
            last[key] = frame, out
        before = (frame, field, cx, cy), sprites
    return found, count


def play(job, folder):
    name, script, last, actions = job
    data = pathlib.Path(folder) / name
    data.mkdir(parents=True)
    log = data / "sprites.txt"
    env = dict(os.environ, LANG="C", PINBALL_HEADLESS="1", PINBALL_SIZE="320x200", PINBALL_DATA_DIR=str(data),
               PINBALL_CLASSIC_LOG=str(log), PINBALL_DEBUG=actions, PINBALL_EXIT_FRAME=str(last + 1))
    try:
        status = subprocess.run([GAME, "save=0", "classic=1", f"script=@{script}"], env=env, cwd=data, timeout=120,
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode
    except subprocess.TimeoutExpired:
        status = "timeout"
    found, count = check(log) if log.exists() else ({}, 0)
    if "KEEP" not in os.environ:
        log.unlink(missing_ok=True)
    # A play that ended before its time has not checked what it says.
    if status == 0 and count < (last - 1700) * 3 // 5:
        status = f"only {count} frames of the table"
    return name, status, found, count


def main():
    options = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    options.add_argument("-v", action="store_true")
    options.add_argument("-l", action="store_true")
    options.add_argument("names", nargs="*")
    options = options.parse_args()
    jobs = [j for j in plays() if not options.names or j[0].startswith(tuple(options.names))]
    if options.l:
        print("\n".join(j[0] for j in jobs))
        return 0
    if not jobs or not GAME.exists():
        sys.exit("no such play" if not jobs else f"no game at {GAME}")
    names, total, broken, count = group_names(), {}, [], 0
    with tempfile.TemporaryDirectory() as temp:
        folder = os.environ.get("KEEP", temp)
        with concurrent.futures.ProcessPoolExecutor(min(10, os.cpu_count() or 1)) as pool:
            for name, status, found, number in pool.map(play, jobs, [folder] * len(jobs)):
                count += number
                if status != 0:
                    broken.append(f"{name}: {status}")
                for key, (times, frame, detail) in found.items():
                    entry = total.setdefault(key, [0, 0, f"{name} {frame}: {detail}"])
                    entry[0] += times
                    entry[1] += 1
    for key in sorted(total):
        kind, field, group = key
        if kind == "follows" or options.v:
            times, runs, first = total[key]
            print(f"{kind:8} {FIELDS[field]:8} {group:3} {names.get((field, group), ''):28} {times:6} in {runs:2} plays, first {first}")
    for line in broken:
        print("not played:", line)
    follows = sum(v[0] for k, v in total.items() if k[0] == "follows")
    print(f"{len(jobs)} plays, {count} frames: {follows} sprites follow the camera")
    return 1 if follows or broken else 0


if __name__ == "__main__":
    sys.exit(main())

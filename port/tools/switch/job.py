# SPDX-License-Identifier: GPL-3.0-or-later
"""Runs a command as a named job, that other jobs can wait for without ever waiting for nothing.

  job run NAME [--after JOB ...] [--console] [--limit MIN] [--wait MIN] -- COMMAND...
  job status [NAME]      every job (the newest first): state, time, last line; or one job with the end of its output
  job stop NAME          ends a job and what it started (never pkill -f: it also finds the shell that calls it)

--after    starts once each JOB has ended well; a JOB that failed, or is not there within 30 s, fails this one at once.
--console  one console: waits for the job that has it.
--limit    minutes COMMAND may take (default 30): then it is ended, with what it started.
--wait     minutes --after and --console may take together (default 60).

Who is running is told by locks (flock), held by the job and its command and let go by the kernel when they end, however they end:
never by a search for a process's name, which finds the searcher, nor by a process number, which another process may get.
A name is used once, so that --after cannot take an older job's end for the new one's. Output: temp-logs/bench/jobs/NAME.log, and here.
"""
import argparse, fcntl, json, os, pathlib, re, signal, subprocess, sys, threading, time

JOBS = pathlib.Path(os.environ.get("OPENRAC_JOBS") or pathlib.Path(__file__).resolve().parents[3] / "temp-logs/bench/jobs")
APPEAR = float(os.environ.get("OPENRAC_JOB_APPEAR", 30))  # seconds


def say(text):
    print(f"job: {text}", flush=True)


def held(path):
    """Whether a live process holds the lock `path`."""
    with open(path, "a") as f:
        try:
            fcntl.flock(f, fcntl.LOCK_SH | fcntl.LOCK_NB)
        except BlockingIOError:
            return True
    return False


def state(name):
    """A job's record with its state as it is now: waiting, running, ok, failed or died (it ended without a word)."""
    try:
        record = json.loads((JOBS / f"{name}.json").read_text())
    except FileNotFoundError:
        return None
    if record["state"] in ("waiting", "running") and not held(JOBS / f"{name}.lock"):
        record = json.loads((JOBS / f"{name}.json").read_text())  # it may have ended between the two looks
        if record["state"] in ("waiting", "running"):
            record |= {"state": "died", "why": "ended without a result"}
    return record


def write(name, **fields):
    path = JOBS / f"{name}.json"
    record = json.loads(path.read_text()) if path.exists() else {}
    part = path.with_suffix(".part")
    part.write_text(json.dumps(record | fields))
    part.replace(path)


def end_group(process):
    for sig, patience in ((signal.SIGTERM, 10), (signal.SIGKILL, 5)):
        try:
            os.killpg(process.pid, sig)
            process.wait(patience)
        except (ProcessLookupError, subprocess.TimeoutExpired):
            pass


def run(a):
    JOBS.mkdir(parents=True, exist_ok=True)
    if not re.fullmatch(r"[\w.-]+", a.name):
        sys.exit("job: a name is letters, digits, . _ and -")
    if a.name in a.after:
        sys.exit("job: a job cannot wait for itself")
    lock = open(JOBS / f"{a.name}.lock", "a")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        sys.exit(f"job: {a.name} is running already")
    if (JOBS / f"{a.name}.json").exists():
        sys.exit(f"job: {a.name} has been used (job status {a.name}): take another name")
    started = time.time()
    write(a.name, state="waiting", why="", started=started, pid=os.getpid(), command=a.command, console=a.console)
    process = None

    def done(result, why="", code=1):
        write(a.name, state=result, why=why, ended=time.time())
        say(f"{a.name} {result}{': ' + why if why else ''} ({time.time() - started:.0f} s)")
        if a.console and process is not None and result != "ok":
            say("the console may still have env.txt or other clocks: once it is back in sphaira, `bench clean`")
        sys.exit(code)

    def stopped(number, _):
        for s in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
            signal.signal(s, signal.SIG_IGN)
        if process is not None:
            end_group(process)
        done("failed", f"stopped by {signal.Signals(number).name}", 128 + number)

    for s in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
        signal.signal(s, stopped)

    until = started + a.wait * 60
    for other in a.after:
        told = False
        while True:
            there = state(other)
            if there is None and time.time() - started > APPEAR:
                done("failed", f"there is no job {other} to wait for")
            if there is not None and there["state"] == "ok":
                break
            if there is not None and there["state"] in ("failed", "died"):
                done("failed", f"{other} {there['state']}: {there['why']}")
            if time.time() > until:
                done("failed", f"waited {a.wait:g} min for {other}")
            if not told:
                say(f"{a.name} waits for {other}")
                told = True
            time.sleep(0.5)
    keep = [lock]
    if a.console:
        console = open(JOBS / "console.lock_", "a+")
        told = False
        while True:
            try:
                fcntl.flock(console, fcntl.LOCK_EX | fcntl.LOCK_NB)
                break
            except BlockingIOError:
                if time.time() > until:
                    done("failed", f"waited {a.wait:g} min for the console")
                if not told:
                    console.seek(0)
                    say(f"{a.name} waits for the console ({console.read().strip() or 'in use'})")
                    told = True
                time.sleep(0.5)
        console.truncate(0)
        console.write(a.name)
        console.flush()
        keep.append(console)

    write(a.name, state="running", began=time.time())
    say(f"{a.name} starts (at most {a.limit:g} min)")
    try:
        # The command inherits the locks: should this script be killed outright, they last as long as the command does.
        process = subprocess.Popen(a.command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   start_new_session=True, pass_fds=[f.fileno() for f in keep])
    except OSError as e:
        done("failed", str(e), 127)

    def copy():
        with open(JOBS / f"{a.name}.log", "wb") as log:
            for line in process.stdout:
                log.write(line)
                log.flush()
                sys.stdout.buffer.write(line)
                sys.stdout.buffer.flush()

    copier = threading.Thread(target=copy, daemon=True)
    copier.start()
    try:
        code = process.wait(a.limit * 60)
    except subprocess.TimeoutExpired:
        end_group(process)
        copier.join(5)
        done("failed", f"over its limit of {a.limit:g} min", 124)
    copier.join(5)
    done("ok" if code == 0 else "failed", "" if code == 0 else f"exit code {code}", code if code >= 0 else 128 - code)


def status(a):
    names = [a.name] if a.name else [p.stem for p in sorted(JOBS.glob("*.json"), key=lambda p: -p.stat().st_mtime)[:15]]
    for name in names:
        r = state(name)
        if r is None:
            sys.exit(f"job: there is no job {name}")
        log = JOBS / f"{name}.log"
        lines = log.read_text(errors="replace").splitlines() if log.exists() else []
        seconds = r.get("ended", time.time()) - r["started"] if r["state"] != "died" else 0
        print(f"{name:24} {r['state']:8} {seconds:6.0f} s  {r['why'] or (lines[-1][:110] if lines and not a.name else '')}")
        if a.name:
            print(*lines[-20:], sep="\n")


def stop(a):
    r = state(a.name)
    if r is None or r["state"] not in ("waiting", "running"):
        sys.exit(f"job: {a.name} is not running")
    try:
        os.kill(r["pid"], signal.SIGTERM)  # its lock is held, so the number is still its own
    except ProcessLookupError:
        sys.exit(f"job: {a.name}'s own process is gone, what it started is not: see `ps` for {' '.join(r['command'])}")
    for _ in range(60):
        if not held(JOBS / f"{a.name}.lock"):
            return status(a)
        time.sleep(0.5)
    sys.exit(f"job: {a.name} did not end")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="what", required=True)
    r = sub.add_parser("run")
    r.add_argument("name")
    r.add_argument("--after", action="append", default=[], metavar="JOB")
    r.add_argument("--console", action="store_true")
    r.add_argument("--limit", type=float, default=30, metavar="MIN")
    r.add_argument("--wait", type=float, default=60, metavar="MIN")
    s = sub.add_parser("status")
    s.add_argument("name", nargs="?")
    sub.add_parser("stop").add_argument("name")
    words = sys.argv[1:]
    cut = words.index("--") if "--" in words else len(words)
    a = p.parse_args(words[:cut])
    if a.what == "status":
        return status(a)
    if a.what == "stop":
        return stop(a)
    a.command = words[cut + 1:]
    if not a.command:
        p.error("job run NAME [options] -- COMMAND...")
    run(a)


if __name__ == "__main__":
    main()

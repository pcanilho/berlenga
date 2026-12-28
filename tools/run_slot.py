#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Runs a list of GPU launches one after another, and checks the list beforehand without a GPU.

    python tools/run_slot.py slot.json --check --exe main=PATH --repo main=PATH
    python tools/run_slot.py slot.json --until 15:30Z --exe main=PATH --repo main=PATH --out DIR

The list is read again before every launch, so rows can be added, moved or dropped while it runs. A row that has run is
not run again (status.json in --out). What it holds against: a 25-minute timeout on a guess, arguments lost to quoting,
a switch nobody could tell was on, minutes idle between launches (GPU slot of 24 December 2026).

slot.json: {"vars": {"V": "--path . ..."}, "env": {...for every row...}, "errors_ok": [...for every row...], "rows": [{
  "id": "VR", "question": "...", "exe": "main", "dir": "docs/bench/landscape",
  "args": "$V --raster",            split at spaces; $NAME is a var, {out} the row's folder, {here} slot.json's folder
  "shots": "valley.txt",            beside slot.json; {out} in it is filled in and the copy is what runs
  "env": {"NAME": "1"},
  "settings": {"rendering/x/y": false},  project settings from the start: an override.cfg in dir while the row runs
  "minutes": 8,                     what it took last time, or a guess; the limit is 1.3 times it plus 3
  "limit": 20,                      instead of that limit
  "quiet": 240,                     seconds without a new log byte before it is stopped (300)
  "needs": ["regex"],               lines the log must hold, else the row is VOID: the proof that its switch was on
  "errors_ok": ["regex"],           error lines that do not void the row; any other line starting with ERROR: does
  "may_lose": true,                 a crash test: a lost device is an answer, not a stop
  "if": {"LC3": "lived"},           only if those rows ended so (lived, lost, void, failed, stopped)
  "stop_on_fail": true              the list ends here if the row does not live
  "min_clock_mhz": 2500             VOID if the card's median clock while busy was lower (slot.json can set it for all rows)
}]}

A program that is not there yet holds up only its own rows: they run as soon as its file appears (with --wait the script
stays for them). Unpack it under another name and rename the folder when it is whole.

Only programs this script started are ever stopped. If another godot is running, it does not start."""
import argparse
import datetime
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time

LOST = re.compile(r"DEVICE_LOST|[Dd]evice (was )?lost|GPU crash dump written")
FAIL = re.compile(r"Parse Error|Failed to load script|--shots: |OUT_OF_DEVICE_MEMORY|eWarnOutOfVRAM|SHADER ERROR|CrashHandlerException|Program crashed")
ERROR = re.compile(r"^(?:SCRIPT |USER )?ERROR: .*", re.M)
MEMORY = re.compile(r"RD memory \(frame \d+\): total ([\d.]+) MB")
MEMORY_LIMIT_MB = 22000
WINDOWS = os.name == "nt"


def load(path):
    with open(path, encoding="utf-8-sig") as f:
        return json.load(f)


def expand(text, slot, out, here):
    for name in sorted(slot.get("vars", {}), key=len, reverse=True):
        text = text.replace("$" + name, slot["vars"][name])
    return text.replace("{out}", out).replace("{here}", here)


def shot_lines(path):
    with open(path, encoding="utf-8-sig") as f:
        return [(i + 1, line.strip()) for i, line in enumerate(f) if line.strip() and not line.strip().startswith("#")]


def limit_minutes(row):
    return float(row.get("limit", float(row["minutes"]) * 1.3 + 3))


def shape_faults(row):
    """What must be right before anything else looks at a row: the list may be edited while it runs."""
    if not isinstance(row, dict):
        return ["a row is no {...}"]
    faults = ["no %s, or not text" % key for key in ("id", "question", "exe", "dir", "args") if not isinstance(row.get(key), str)]
    for key in ("minutes", "limit", "quiet", "min_clock_mhz"):
        if (key in row or key == "minutes") and (not isinstance(row.get(key), (int, float)) or isinstance(row.get(key), bool)):
            faults.append("%s is no number" % key)
    for key, kind in (("needs", list), ("errors_ok", list), ("env", dict), ("settings", dict), ("if", dict)):
        if key in row and not isinstance(row[key], kind):
            faults.append("%s is no %s" % (key, "list" if kind is list else "{...}"))
    return faults


def slashed(path):
    return os.path.abspath(path).replace("\\", "/")


# --check: everything that can be known before the card is used.
def source_text(repo, folders, suffixes):
    parts = []
    for folder in folders:
        for root, _, files in os.walk(os.path.join(repo, folder)):
            for name in files:
                if name.endswith(suffixes):
                    with open(os.path.join(root, name), encoding="utf-8", errors="replace") as f:
                        parts.append(f.read())
    return "\n".join(parts)


def check(slot, here, repos, exes):
    bad = []
    seen = set()
    sources = {}
    games = {}  # A project that is no engine tree: its own scripts are what a row is checked against.
    if not isinstance(slot.get("min_clock_mhz", 0), (int, float)):
        bad.append("min_clock_mhz is no number")
    for name, repo in repos.items():
        if not os.path.isfile(os.path.join(repo, "doc/classes/ProjectSettings.xml")):
            games[name] = source_text(repo, ["."], (".gd",))
            continue
        code = source_text(repo, ["core", "drivers", "main", "modules", "scene", "servers"], (".cpp", ".h", ".inc"))
        with open(os.path.join(repo, "doc/classes/ProjectSettings.xml"), encoding="utf-8") as f:
            code_settings = set(re.findall(r'<member name="([^"]+)"', f.read()))
        code_settings |= set(re.findall(r'"([a-z_0-9]+(?:/[a-z_0-9.]+)+)"', code))
        sources[name] = (code, code_settings)
    engines = ("\n".join(code for code, _ in sources.values()), set().union(*(known for _, known in sources.values())))
    for row in slot["rows"]:
        faults = shape_faults(row)
        if faults:
            bad += ["%s: %s" % (row.get("id", "?") if isinstance(row, dict) else "?", fault) for fault in faults]
            continue
        rid = row["id"]

        def say(text):
            bad.append("%s: %s" % (rid, text))

        if rid in seen:
            say("two rows have this id")
        for other in row.get("if", {}):
            if other not in seen:
                say("waits for %s, which does not come before it" % other)
        seen.add(rid)
        if not row.get("needs"):
            say("no needs: nothing in its log would prove what it ran")
        exe = row.get("exe", "main")
        if exe not in repos:
            say("no --repo for %s" % exe)
            continue
        code, settings = sources.get(exe, engines)
        folder = os.path.join(repos[exe], row.get("dir", ""))
        script = os.path.join(folder, "project.godot" if exe in games else "main.gd")
        if not os.path.isfile(script):
            say("no %s in %s" % (os.path.basename(script), folder))
            continue
        with open(script, encoding="utf-8") as f:
            bench = games.get(exe) or f.read()
        args = expand(row.get("args", ""), slot, "OUT", "HERE")
        # A row's own script beside slot.json ({here}/x.gd) is part of its bench.
        for name in re.findall(r"--script HERE/(\S+)", args):
            if os.path.isfile(os.path.join(here, name)):
                with open(os.path.join(here, name), encoding="utf-8") as f:
                    bench = f.read() + "\n" + bench
            else:
                say("no such script: %s" % os.path.join(here, name))
        if "$" in args or "{" in args:
            say("an unknown name is left in its arguments: %s" % args)
        user = args.split(" -- ", 1)[1].split() if " -- " in args else []
        # A bare " --" at the end says that the bench runs on its defaults on purpose.
        if not user and not args.rstrip().endswith(" --") and (row.get("shots") or (" -s " not in args and "get_cmdline_user_args" in bench)):
            say("no ' -- ' before the bench's own arguments")
        for token in user:
            key = token.lstrip("-").split("=", 1)[0]
            if not token.startswith("--"):
                say("'%s' is not an --argument" % token)
            elif not re.search(r'["\-]%s\b' % re.escape(key), bench):
                say("the bench does not know --%s" % key)
        for name in list(slot.get("env", {})) + list(row.get("env", {})):
            if name not in code and name not in bench:
                say("nothing in the build reads the variable %s" % name)
        for name in row.get("settings", {}):
            if name not in settings:
                say("the build has no setting %s" % name)
        for pattern in row.get("errors_ok", []):
            try:
                re.compile(pattern)
            except re.error as e:
                say("errors_ok: %s: %s" % (pattern, e))
        for pattern in row.get("needs", []):
            try:
                re.compile(pattern)
            except re.error as e:
                say("needs: %s: %s" % (pattern, e))
                continue
            # Its longest plain words must stand in the bench or the engine: a line nothing prints voids every run.
            for word in re.findall(r"[A-Za-z][A-Za-z_' ]{3,}[A-Za-z]", re.sub(r"\\[a-zA-Z]|\[[^]]*\]", " ", pattern)):
                if not any(part in code or part in bench for part in (word, word.split(" ")[0])) or not all(w in code or w in bench for w in word.split(" ")):
                    say("needs: nothing in the bench or the engine prints '%s'" % word)
        if row.get("shots"):
            path = os.path.join(here, row["shots"])
            if not os.path.isfile(path):
                say("no such shot list: %s" % path)
                continue
            keys = re.search(r"SHOT_KEYS := \[(.*?)\]", bench, re.S)
            known = set(re.findall(r'"([^"]+)"', keys.group(1))) if keys else set()
            pictures = set()
            for number, line in shot_lines(path):
                for token in line.split():
                    key, _, value = token.lstrip("-").partition("=")
                    if key not in known and key != "set":
                        say("shot line %d: the bench does not take --%s in a shot" % (number, key))
                    if key == "set" and value.split(":")[0] not in settings:
                        say("shot line %d: the build has no setting %s" % (number, value.split(":")[0]))
                    if key == "out":
                        if value in pictures:
                            say("shot line %d: writes %s a second time" % (number, value))
                        pictures.add(value)
    return bad


def godot_running():
    if WINDOWS:
        text = subprocess.run(["tasklist", "/fo", "csv", "/nh"], capture_output=True, text=True).stdout
        return [line.split('"')[1] for line in text.splitlines() if line.lower().startswith('"godot')]
    text = subprocess.run(["ps", "-eo", "comm"], capture_output=True, text=True).stdout
    return [line for line in text.splitlines() if line.startswith("godot")]


def stop(process):
    """Stops the program this script started, with what it started itself."""
    if WINDOWS:
        subprocess.run(["taskkill", "/pid", str(process.pid), "/t", "/f"], capture_output=True)
    else:
        os.killpg(process.pid, signal.SIGKILL)
    process.wait()


OVERRIDE_MARK = "; written by run_slot.py for one row, and removed after it\n"


def write_override(path, settings):
    """Project settings that are read at the start. Never over a file somebody else put there."""
    if os.path.isfile(path):
        with open(path, encoding="utf-8") as f:
            if f.readline() != OVERRIDE_MARK:
                raise FileExistsError("%s is there already and not this script's" % path)
        os.remove(path)
    if settings:
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(OVERRIDE_MARK)
            for name, value in settings.items():
                section, key = name.split("/", 1)
                f.write("[%s]\n%s=%s\n" % (section, key, json.dumps(value)))


def run(row, slot, here, out, repos, exes, deadline):
    override = os.path.join(repos[row["exe"]], row["dir"], "override.cfg")
    try:
        write_override(override, row.get("settings", {}))
    except FileExistsError as e:
        return {"result": "failed", "lost": False, "why": str(e), "minutes": 0}
    try:
        return launch(row, slot, here, out, repos, exes, deadline)
    finally:
        write_override(override, {})


class CardClock:
    """The card's clock while a row runs, in clocks.csv beside its log: a profiler that ends badly can leave the clock
    locked low, and every time of the row is then too long."""

    def __init__(self, folder):
        self.path = os.path.join(folder, "clocks.csv")
        self.process = None
        program = shutil.which("nvidia-smi")
        if program:
            fields = "utilization.gpu,clocks.gr,clocks.mem,pstate,clocks_event_reasons.active"
            self.file = open(self.path, "w", encoding="utf-8")
            self.process = subprocess.Popen([program, "--query-gpu=" + fields, "--format=csv,noheader,nounits", "-l", "2"], stdout=self.file, stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL)

    def busy_mhz(self):
        """Ends the watch. The median clock while the card was busy, 0 if it never was or can't be asked."""
        if self.process is None:
            return 0
        self.process.terminate()
        self.process.wait()
        self.file.close()
        return busy_clock(self.path)


def busy_clock(path):
    clocks = []
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            values = [v.strip() for v in line.split(",")]
            if len(values) >= 2 and values[0].isdigit() and values[1].isdigit() and int(values[0]) > 50:
                clocks.append(int(values[1]))
    return sorted(clocks)[len(clocks) // 2] if clocks else 0


def launch(row, slot, here, out, repos, exes, deadline):
    folder = os.path.join(out, row["id"])
    os.makedirs(folder, exist_ok=True)
    outside = slashed(folder)
    args = expand(row["args"], slot, outside, slashed(here)).split()
    if row.get("shots"):
        with open(os.path.join(here, row["shots"]), encoding="utf-8-sig") as f:
            text = f.read().replace("{out}", outside)
        with open(os.path.join(folder, "shots.txt"), "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        args.append("--shots=" + outside + "/shots.txt")
    env = dict(os.environ)
    env.update({k: str(v) for k, v in slot.get("env", {}).items()})
    env.update({k: str(v) for k, v in row.get("env", {}).items()})
    log_path = os.path.join(folder, row["id"] + ".log")
    limit = limit_minutes(row) * 60
    if deadline:
        limit = min(limit, deadline - time.time())
    begin = time.time()
    grown = begin
    size = 0
    tail = ""
    why = ""
    clock = CardClock(folder)
    with open(log_path, "wb") as log:
        options = {} if WINDOWS else {"start_new_session": True}
        process = subprocess.Popen([exes[row["exe"]]] + args, cwd=os.path.join(repos[row["exe"]], row["dir"]), env=env, stdout=log, stderr=subprocess.STDOUT, **options)
        with open(log_path, "rb") as reader:
            while True:
                ended = process.poll() is not None
                new = reader.read()
                now = time.time()
                if new:
                    grown = now
                    size += len(new)
                    tail = tail[-400:] + new.decode("utf-8", "replace")
                    for sample in MEMORY.finditer(tail):
                        if float(sample.group(1)) > MEMORY_LIMIT_MB:
                            why = "stopped: %s MB of video memory" % sample.group(1)
                if ended:
                    break
                if now - begin > limit:
                    why = "stopped: over its %.0f minutes" % (limit / 60)
                elif now - grown > float(row.get("quiet", 300)):
                    why = "stopped: silent for %.0f s" % (now - grown)
                if why:
                    stop(process)
                    break
                time.sleep(0.5)
    mhz = clock.busy_mhz()
    with open(log_path, encoding="utf-8", errors="replace") as f:
        text = f.read()
    missing = [p for p in row.get("needs", []) if not re.search(p, text, re.M)]
    lost = bool(LOST.search(text))
    if lost:
        result = "lost"
    elif why:
        result = "stopped"
    elif FAIL.search(text) or process.returncode != 0:
        result = "failed"
        found = FAIL.search(text)
        why = found.group(0) if found else "ended with %s" % process.returncode
    else:
        result = "lived"
    errors = [line for line in ERROR.findall(text) if not any(re.search(p, line) for p in slot.get("errors_ok", []) + row.get("errors_ok", []))]
    if errors and result == "lived":
        # Its figures don't count, as with a slow clock below, but the list goes on: stop_on_fail is for a row that did not live.
        result = "void"
        why = "%d error lines, the first: %s" % (len(errors), errors[0][:160])
    least = float(row.get("min_clock_mhz", slot.get("min_clock_mhz", 0)))
    if result == "lived" and 0 < mhz < least:
        result = "void"
        why = "the card ran at %d MHz, under %.0f: its times are too long" % (mhz, least)
    if result == "lived" and least > 0 and mhz == 0:
        why = "the card's clock was not read, or it was never over half busy"
    if missing:
        why = (why + "; " if why else "") + "no line like " + ", ".join(missing)
        # A row that never showed its switch was on answers nothing, however it ended.
        result = "void"
    return {"result": result, "lost": lost, "ran": not missing and result == "void", "why": why, "busy_mhz": mhz, "minutes": round((time.time() - begin) / 60, 1), "begin": datetime.datetime.fromtimestamp(begin, datetime.timezone.utc).strftime("%H:%M:%SZ")}


def pairs(values):
    return dict(v.split("=", 1) for v in values)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("slot")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--exe", action="append", default=[], metavar="NAME=PATH")
    parser.add_argument("--repo", action="append", default=[], metavar="NAME=PATH")
    parser.add_argument("--out", default="slot_out")
    parser.add_argument("--until", default="", metavar="HH:MMZ", help="no launch runs past this time (UTC)")
    parser.add_argument("--wait", action="store_true", help="stay while rows wait for a program that is not there yet")
    parser.add_argument("--only", default="", help="row ids, with commas")
    options = parser.parse_args()
    here = os.path.dirname(os.path.abspath(options.slot))
    repos, exes = pairs(options.repo), pairs(options.exe)
    slot = load(options.slot)
    bad = check(slot, here, repos, exes)
    for line in bad:
        print("BAD " + line)
    print("SLOT_CHECK %s: %d rows, about %.0f minutes, %d things to put right" % ("FAIL" if bad else "PASS", len(slot["rows"]), sum(float(r["minutes"]) for r in slot["rows"] if not shape_faults(r)), len(bad)))
    for name in sorted({r["exe"] for r in slot["rows"] if not shape_faults(r)}):
        if options.exe and not os.path.isfile(exes.get(name, "")):
            print("SLOT_CHECK program %s is not there yet: %s" % (name, exes.get(name, "no --exe for it")))
    if options.check or bad:
        return 1 if bad else 0
    deadline = 0.0
    if options.until:
        hour, minute = map(int, options.until.rstrip("Z").split(":"))
        now = datetime.datetime.now(datetime.timezone.utc)
        end = now.replace(hour=hour, minute=minute, second=0, microsecond=0)
        deadline = (end if end > now else end + datetime.timedelta(days=1)).timestamp()
    os.makedirs(options.out, exist_ok=True)
    status_path = os.path.join(options.out, "status.json")
    status = load(status_path) if os.path.isfile(status_path) else {}
    said = set()

    def skip(row, text):
        if (row["id"], text) not in said:
            said.add((row["id"], text))
            print("SLOT skip %s: %s" % (row["id"], text), flush=True)

    while True:
        try:
            changed = load(options.slot)
            if not isinstance(changed, dict) or not isinstance(changed.get("rows"), list):
                raise ValueError("no {... \"rows\": [...]}")
            slot = changed
        except (OSError, ValueError) as e:
            print("SLOT the list does not read (%s): going on with the last one" % e, flush=True)
        row = None
        waiting = False
        for r in slot["rows"]:
            faults = shape_faults(r)
            if faults:
                skip(r if isinstance(r, dict) and isinstance(r.get("id"), str) else {"id": "?"}, "; ".join(faults))
                continue
            if r["id"] in status or (options.only and r["id"] not in options.only.split(",")):
                continue
            wants = r.get("if", {})
            if any(status.get(k, {}).get("result") != v for k, v in wants.items()):
                skip(r, "waits for %s" % wants)
                continue
            if deadline and time.time() + float(r["minutes"]) * 60 > deadline:
                skip(r, "its %s minutes would end after %s" % (r["minutes"], options.until))
                continue
            if not os.path.isfile(exes.get(r["exe"], "")):
                skip(r, "its program is not there yet")
                waiting = True
                continue
            row = r
            break
        if row is None and waiting and options.wait:
            time.sleep(5)
            continue
        if row is None:
            break
        others = godot_running()
        if others:
            print("SLOT END: another godot runs (%s); nothing was stopped" % ", ".join(others))
            return 3
        # A list changed while running is checked as the first one was.
        bad = check({**slot, "rows": [dict(row, **{"if": {}})]}, here, repos, exes)
        if bad:
            status[row["id"]] = {"result": "failed", "why": "; ".join(bad), "minutes": 0}
        else:
            print("SLOT start %s: %s" % (row["id"], row["question"]), flush=True)
            status[row["id"]] = run(row, slot, here, options.out, repos, exes, deadline)
        done = status[row["id"]]
        with open(status_path + ".new", "w", encoding="utf-8") as f:
            json.dump(status, f, indent=1)
        os.replace(status_path + ".new", status_path)
        speed = " at %d MHz" % done["busy_mhz"] if done.get("busy_mhz") else ""
        print("SLOT %s %s after %s min%s %s" % (row["id"], done["result"].upper(), done["minutes"], speed, done["why"]), flush=True)
        lost = done.get("lost", False)
        if lost:
            time.sleep(float(slot.get("rest_after_loss", 20)))
        if done["result"] != "lived" and ((row.get("stop_on_fail") and not done.get("ran")) or (lost and not row.get("may_lose"))):
            print("SLOT END: %s did not live; the rest waits for a decision" % row["id"])
            return 2
    print("SLOT END: nothing left to run")
    return 0


if __name__ == "__main__":
    sys.exit(main())

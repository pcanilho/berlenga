#!/usr/bin/env python3
# This file is part of Berlenga. SPDX-License-Identifier: MPL-2.0
"""Lists what a new test tree would lose of the one before it.

A test tree is cut from main and a list of branches. Work of the previous tree that is neither on main nor on the list
falls out without a conflict or a word (24 Dec: mist nobody can see was simulated again, 5 ms a frame in the valley, and
only a run on the 4090 told). For every commit of the previous tree that main does not hold, even one the new tree has
(a merge can undo it), this asks:

- which of the lines it added, and the previous tree still has, the new tree's file does not have;
- which of the lines it removed are back.

Commits that lost most of that, or most of it in one file, are listed: LOST, or LEFT OUT when an open pull request holds
those lines, with its number (the mist was in one, but not on the list). The others were carried over, some of them
reworded since. A merge commit counts with what was changed by hand while it was resolved. A commit that was rewritten
looks like a lost one: read it, and pass it with --known, as a pull request that waits on purpose.

    python3 tools/tree_lost_work.py PREVIOUS NEW [--main=origin/main] [--known=COMMIT,PR,...] [--no-prs] [--verbose]

Fetches the open pull requests' heads (gh, refs/tree-lost/N) unless --no-prs is given. Exit 1 when it lists a
commit that is not known.
"""

import argparse
import collections
import json
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
SKIP = re.compile(r"\.(png|jpg|webp|import|uid|svg|res|bin)$|^changelog\.d/")
MIN_LINE = 10  # Characters without spaces: braces and "return;" are in every file.
MIN_LINES = 3  # A commit or file losing fewer was reworded.
SHARE = 0.6
MARKERS = ("<<<<<<< ", "||||||| ", "=======", ">>>>>>> ")


def git(*args):
    run = subprocess.run(["git", "-C", ROOT, *args], capture_output=True)
    if run.returncode != 0:
        sys.exit(f"git {' '.join(args[:3])}: {run.stderr.decode(errors='replace').strip()}")
    return run.stdout.decode("utf8", "replace")


def key(line):
    if line.startswith(MARKERS):
        return ""
    line = re.sub(r"\s+", "", line)
    return line if len(line) >= MIN_LINE else ""


class Tree:
    """The files of a commit, as sets of their lines."""

    texts = {}  # By blob: trees share most of them.

    def __init__(self, ref):
        self.blobs = {}
        for entry in git("ls-tree", "-r", "-z", ref).split("\0"):
            if entry:
                info, path = entry.split("\t", 1)
                self.blobs[path] = info.split()[2]

    def lines(self, path):
        blob = self.blobs.get(path)
        if blob is None:
            return frozenset()
        if blob not in Tree.texts:
            Tree.texts[blob] = frozenset(filter(None, map(key, git("cat-file", "blob", blob).splitlines())))
        return Tree.texts[blob]


def changes(commit):
    """{path: (lines added, lines removed)}, moved lines in neither, and the lines as written.

    A merge is compared with what git makes of it alone (--remerge-diff, git 2.36): the rest is its commits' own.
    """
    out = {}
    written = {}
    path = None
    for line in git("show", "--format=", "-U0", "--no-renames", "--no-ext-diff", "--remerge-diff", commit).splitlines():
        if line.startswith("diff --git "):
            path = line.split(" b/", 1)[-1].strip('"')
            out[path] = (set(), set())
        elif path and line[:1] in "+-" and not line.startswith(("+++ ", "--- ")):
            short = key(line[1:])
            out[path][line[0] == "-"].add(short)
            written[short] = line[1:].strip()
    return {p: (a - r - {""}, r - a - {""}) for p, (a, r) in out.items() if not SKIP.search(p)}, written


def open_pull_requests(new):
    """{number: (its tree, the tree it started from)}"""
    url = git("remote", "get-url", "origin").strip()
    repo = "/".join(re.sub(r"\.git$", "", url).split("/")[-2:])
    numbers = []
    for page in range(1, 20):
        got = subprocess.run(
            ["gh", "api", f"repos/{repo}/pulls?state=open&per_page=100&page={page}"], capture_output=True
        )
        if got.returncode != 0:
            sys.exit("gh api: " + got.stderr.decode(errors="replace").strip() + "\n--no-prs leaves them out.")
        found = [p["number"] for p in json.loads(got.stdout)]
        numbers += found
        if len(found) < 100:
            break
    if numbers:
        git("fetch", "-q", "origin", *[f"+refs/pull/{n}/head:refs/tree-lost/{n}" for n in numbers])
    trees = {}
    for n in numbers:
        base = git("merge-base", new, f"refs/tree-lost/{n}").strip()
        trees[n] = (Tree(f"refs/tree-lost/{n}"), Tree(base))
    return trees


def main():
    parser = argparse.ArgumentParser(usage=__doc__.split("\n\n")[-2].strip())
    parser.add_argument("previous")
    parser.add_argument("new")
    parser.add_argument("--main", default="origin/main")
    parser.add_argument("--known", default="")
    parser.add_argument("--no-prs", action="store_true")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()
    known = [k for k in args.known.split(",") if k]
    previous, new = Tree(args.previous), Tree(args.new)
    commits = [c.split(" ", 2) for c in git("log", "--format=%H %cs %s", f"{args.main}..{args.previous}").splitlines()]
    pull_requests = {} if args.no_prs else open_pull_requests(args.new)

    def judge(commit):
        total = gone = 0
        flagged = []  # Files that lost most of what the commit did to them.
        samples = []
        lost = {}
        files, written = changes(commit)
        for path, (added, removed) in files.items():
            alive = added & previous.lines(path)
            missing = alive - new.lines(path)
            undone = (removed - previous.lines(path)) & new.lines(path)
            effect = len(alive) + len(removed - previous.lines(path))
            count = len(missing) + len(undone)
            total += effect
            gone += count
            if count:
                lost[path] = missing
                samples += [("missing", path, written[x]) for x in missing] + [
                    ("back", path, written[x]) for x in undone
                ]
            if count >= MIN_LINES and count >= SHARE * effect:
                flagged.append(path)
        return total, gone, flagged, lost, samples

    with ThreadPoolExecutor(os.cpu_count() or 4) as pool:
        verdicts = list(pool.map(lambda c: judge(c[0]), commits))
    size = {n: len(tree.blobs.items() ^ base.blobs.items()) for n, (tree, base) in pull_requests.items()}
    failed = passed = lost_count = 0
    carried = reworded = 0
    for (commit, date, subject), (total, gone, flagged, lost, samples) in zip(commits, verdicts):
        whole = gone > 0 and gone >= SHARE * total
        if not whole and not flagged:
            carried += 1
            reworded += gone > 0
            if args.verbose and gone:
                print(f"reworded {commit[:10]} {gone} of {total}: {subject}")
            continue
        holders = collections.Counter()
        missing = sum(map(len, lost.values()))
        for n, (tree, base) in pull_requests.items():
            holders[n] = sum(
                len((lines & tree.lines(p)) - base.lines(p)) for p, lines in lost.items() if p in tree.blobs
            )
        # The smallest first: a branch cut from another tree holds its work too.
        best = sorted((n for n, k in holders.items() if missing and k >= SHARE * missing), key=size.get)[:3]
        state = f"LEFT OUT, in PR {', '.join(map(str, best))}" if best else "LOST"
        if any(commit.startswith(k) for k in known if len(k) >= 7) or (best and str(best[0]) in known):
            passed += 1
            continue
        failed += 1
        lost_count += not best
        print(f"{state}: {commit[:10]} {date} {subject}")
        print(f"    {gone} of {total} lines, mostly in: {', '.join(flagged[:4]) or 'several files'}")
        if not best:
            for what, path, line in sorted(
                samples, key=lambda s: (s[1] not in flagged, s[1].endswith(".md"), -len(s[2]))
            )[:2]:
                print(f"    {what} in {os.path.basename(path)}: {line[:100]}")
    print(
        f"tree_lost_work: {len(commits)} commits of {args.previous} not on main: {carried} are in {args.new} "
        f"({reworded} reworded in part), {passed} known, {failed - lost_count} left out in open pull requests, {lost_count} lost"
    )
    return 1 if failed else 0


sys.exit(main())

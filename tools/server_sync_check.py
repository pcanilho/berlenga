#!/usr/bin/env python3
"""Fails when a settled frame reads back from a server on its own thread (BERLENGA_SERVER_SYNC_STATS).

Such a call stops the main thread until the server has run everything queued before it. A few hundred a frame (the
weather copying its sky's parameters) turned a 45 ms frame into a 600 ms one with --render-thread separate, while the
default thread model showed nothing.

    tools/server_sync_check.py LOG [--reports N]

LOG is a launch with --render-thread separate and BERLENGA_SERVER_SYNC_STATS set. Its last N reports (10) are the
settled frames.
"""

import argparse
import re
import sys


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("log")
    parser.add_argument("--reports", type=int, default=10, help="settled reports to judge, from the end")
    args = parser.parse_args()
    reports = []  # (calls, summary line, callers)
    with open(args.log, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = re.match(r"SERVER_SYNC frames=\d+ calls=(\d+) ", line)
            if m:
                reports.append((int(m.group(1)), line.strip(), []))
            elif line.startswith("SERVER_SYNC_AT ") and reports:
                reports[-1][2].append(line.strip())
    if len(reports) <= args.reports:
        print(f"server sync FAIL: {len(reports)} reports, more than {args.reports} needed")
        return 1
    if not any(calls for calls, _, _ in reports[: -args.reports]):
        # Loading always reads something back: none means the server had no thread of its own.
        print("server sync FAIL: no call counted while loading either (is --render-thread separate set?)")
        return 1
    bad = [r for r in reports[-args.reports :] if r[0]]
    if bad:
        print(f"server sync FAIL: {len(bad)} of the last {args.reports} reports have calls that waited for a server")
        for text in [bad[-1][1], *bad[-1][2][:8]]:
            print("  " + text[:300])
        return 1
    print(f"server sync PASS: no call waited for a server in the last {args.reports} reports")
    return 0


if __name__ == "__main__":
    sys.exit(main())

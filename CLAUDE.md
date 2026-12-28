# Berlenga: notes for Claude

- **GPU runs.** Before planning, starting or judging any run on a real graphics card, read [docs/GPU-SLOTS.md](docs/GPU-SLOTS.md)
  and follow it: proof lines, controls for crash fixes, and measuring what ships. The plan for the next slot is [docs/GPU-SLOT-NEXT.md](docs/GPU-SLOT-NEXT.md).
- **A speed-up counts only with its proof:** a log line from the real scene, at default settings, showing that it ran and on how many
  of what it should reach. See "Proof" in GPU-SLOTS.md.
- **Why is this pass slow?** [docs/NSIGHT.md](docs/NSIGHT.md) goes from a slow view to what to change; `tools/nsight.py` takes the capture and prints what the shader threads wait for.
- **Before a push:** `tools/precheck.sh --quick` (static checks and clang). The full check runs on GitHub.
- **Research first.** Name the established technique before building an effect or a speed-up; notes go to [docs/ideas](docs/ideas).

### Added
- `tools/phone_test.sh` runs a bench scene as an Android app, in the iPhone simulator or through Metal on a Mac, and brings back its stills, a report (times, draws, triangles, memory) and its log. Two workflows run it on free machines with the commit's own engine.
- `docs/bench/mobile_smoke --measure` and `--heat=SECONDS` write that report: every feature between two plain shots, then the costly one for as long as asked.

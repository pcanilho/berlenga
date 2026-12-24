### Added
- `tools/phone_test.sh` runs a bench scene as an Android app or in the iPhone simulator, and brings back its stills, a report (times, draws, triangles, memory) and its log. `tools/phone_test_mac.py` runs the Mobile benches through Metal on an Apple Silicon Mac. Workflows run them on free machines, the Android and Mac ones with the commit's own engine.
- `docs/bench/mobile_smoke --measure` and `--heat=SECONDS` write that report: every feature between two plain shots, then the costly one for as long as asked.

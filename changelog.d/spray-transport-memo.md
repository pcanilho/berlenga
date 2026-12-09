### Changed
- Weather sea spray: sources are swept once per 4 s of weather time instead of a band every physics tick, the steady transport is solved again only when its sources, ground or wind change, and a moving view reads only the cells new to the spray square. The spray step falls from about 2.8 ms to a few microseconds a tick when nothing changes.

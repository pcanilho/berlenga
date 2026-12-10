### Fixed
- Path tracing: the light visibility memory is only read during a trace; its outcomes are counted aside and merged in a pass before the next trace, so light selection, and with it a still frame, no longer changes with the GPU's thread order. The memory buffer grows from 4.25 to 8.25 MiB.

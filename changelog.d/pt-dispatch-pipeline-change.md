### Fixed
- Path tracing: a new pipeline (a variant swap, or custom hit groups compiled in the background coming in) drops the measured cost a sample like a jump in traced geometry does, so the next traces use small dispatches until the new pipeline is timed instead of dispatches sized for the cheaper one.

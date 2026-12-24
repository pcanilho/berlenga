### Fixed

- The sky's screen passes keep their place on the async compute queue in the frames that also draw a band of the reflection map; every second frame they had fallen back to the main queue. (#965)

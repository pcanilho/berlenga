### Fixed
- A material that a shader uniform moves no longer leaves trails under TAA or a temporal upscaler when its `vertex()` reads last frame's value where `PREVIOUS_FRAME` is true: such a material counts as moving, and Mobile sets `PREVIOUS_FRAME` (always false there before). (#1289)

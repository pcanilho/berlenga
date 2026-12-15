### Fixed
- Resources freed by an async readback callback at the start of a frame are kept until the frame submitted just before has finished, instead of being destroyed while it may still use them.

### Changed
- Tree stands draw in far fewer calls: trees share large blocks and each one swaps form at its own distance (#714).

### Fixed
- Cached sun shadows no longer draw trees past their range or in both their near and far form (#714).
- Large groups of plants and rocks draw the level of detail asked for: rock scale and plant scale were counted twice (#714).

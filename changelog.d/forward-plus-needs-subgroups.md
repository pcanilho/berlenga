### Fixed
- Forward+ falls back to the Mobile renderer, with a warning, on iPhones and iPads with an A13 or older, which have no subgroup arithmetic. Its scene shader can't compile there.

### Fixed
- Forward+ falls back to the Mobile renderer, with a warning, on devices without subgroup arithmetic in fragment shaders, such as iPhones and iPads with an A13 or older. Its scene shader can't compile there.

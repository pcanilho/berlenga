### Changed
- Core: a `HashMap` or `HashSet` with up to three elements takes a fifth of the memory it took. Most hold no more, and a scene has hundreds of thousands (each object's metadata and signal connections, each instance's dependencies).

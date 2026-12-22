### Fixed
- Mobile renderer: the terrain virtual texture's bake pass now writes its pages, so the ground reads them as on Forward+ instead of baking pages it never used (#604).

### Added
- Mobile renderer: bake pass pipelines are compiled ahead of the first bake, as on Forward+ (#604).

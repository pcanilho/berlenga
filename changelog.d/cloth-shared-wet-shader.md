### Fixed
- `PhysXCloth3D`: cloths that get wet or burn share one shader per material and keep it, so a piece of cloth touching water no longer makes the game wait for its shader to compile again.

### Fixed

- Path tracing: walking through grass no longer makes every plant around rebuild its traced geometry each 25 cm. `GrassField3D`'s trample map is not sent again while nothing is pressed, and a trail only touches the plants beside it.
- Quitting, or freeing plants, with opacity micromaps in use no longer logs "Attempted to free invalid ID" for merged path traced MultiMeshes.
- Cached sun shadows of plants are drawn again when the prints of another grass field take over, or when the field that pressed them is removed or disabled.

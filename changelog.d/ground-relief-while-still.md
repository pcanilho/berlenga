### Fixed

- `GroundSurface3D`: the ground round a player who stands still follows a change of `Landscape3D.cliff_relief`, `bank_relief` or `terracette_relief`. Before, it kept the heights and the lack of fine triangles on ledges until the player walked off.

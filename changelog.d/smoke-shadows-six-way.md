### Added
- Soft shadows from particle smoke on the Forward+ and Mobile renderers: `GeometryInstance3D.transmittance_shadow_density` and `rendering/lights_and_shadows/smoke_shadows/*` (one layer or Fourier opacity map), off by default (#601).
- `SmokeMaterial3D`: six-way lit smoke and fire flipbooks (lit from every light's and the sky's direction), and the `SIX_WAY_RTB` and `SIX_WAY_LBF` spatial shader built-ins (#601).
- The Mobile renderer reads `PhysXFlow3D.cast_shadows`, so simulated gas shadows the scene there too (#601).

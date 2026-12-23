### Fixed

- StandardMaterial3D with `ground_deform_enabled` (ground prints) compiles again: its shader code held an `#if` that only Shader resources can use.

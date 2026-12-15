### Added
- Setting `rendering/lights_and_shadows/positional_shadow/moving_caster_min_screen_radius` (off): moving shadow casters smaller than this share of the screen are left out of positional lights' shadows, as Unreal's `r.Shadow.RadiusThreshold`. Cached still casters are kept.

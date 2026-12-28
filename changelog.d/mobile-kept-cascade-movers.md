### Changed
- Mobile: a sun's second shadow cascade is drawn on every other frame and the far ones on every fourth, as on Forward+, while what moves about is still drawn into them on every frame (`directional_shadow/kept_cascades_draw_movers`, `swaying_casters_kept_from`, `far_cascades_kept_frames`).
- Forward+ and Mobile: moving casters whose shadow nobody sees are no longer drawn into the kept cascades.

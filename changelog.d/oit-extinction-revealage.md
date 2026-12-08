### Fixed
- Forward+: `blend_oit` surfaces sum their optical depth into a float revealage target with additive blending, so they show on devices that applied the first target's blend to both, and keep precision under many layers (rendering/oit/extinction_revealage).

### Fixed
- Leaves and needles with alpha to coverage no longer show pinholes: the depth prepass and the colour pass draw them by the same clusters. Surfaces with a soft `depth_prepass_alpha` edge draw without clusters in both.

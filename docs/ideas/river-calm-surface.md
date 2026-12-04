# Calm river surface: slicks and foam lines

Status: Paulo picked "Build both" (3 Dec 2026). Built in PhysXRiver3D (slick_coverage, slick_damping, foam_line_amount); PT check on the PC before main. Applies to PhysXRiver3D's raster and path-traced surface.

## What is missing

The trunk river in the river valley template runs slowly (0.5 m/s, Froude number about 0.2), so it has no white water. From a bank, its surface reads as a uniform sky sheen. A real lowland river at that speed shows two large features that can still be seen a few hundred metres away:

1. **Slicks.** These are glassy streaks and patches where a surface film (natural surfactants from plants and microbes) damps the centimetre ripples. Next to the rippled water around them, they read as mirror-smooth bands.
   - Natural films damp capillary and short gravity waves most strongly at about 3 to 10 cm wavelength, through the Marangoni effect (Alpers & Huhnerfuss 1989, JGR 94(C5); Huhnerfuss et al. 1983, JGR 88).
   - Slicks persist in light and moderate wind and break up as the wind strengthens. Wind data at sea put the break-up around 7 to 10 m/s (Alpers & Huhnerfuss 1989).
   - The current gathers slicks into streaks along the flow, because films collect where surface water converges.
2. **Foam lines.** These are thin lines of foam and bubbles, drawn out along the current. They collect where surface water converges:
   - over the downwelling sides of the secondary-current cells in open-channel flow (Nezu & Nakagawa 1993, *Turbulence in Open-Channel Flows*, IAHR monograph; the cells are about one to two flow depths across);
   - along eddy lines behind bends, bars and obstacles;
   - at confluence mixing lines.

What the river already has:
- Wind ripples with lulls and cat's paws (river_wind_slope, the Cox & Munk variance, onset at about 1 m/s, after Kahma & Donelan 1988, JFM 192).
- Foam that damps the ripples under it.

So this proposal adds only the two features above.

## How it would work

- **Slick mask.** A film coverage field in [0, 1] with these properties:
  - It is advected with the river's own flow phases, so it rides the current.
  - It is stretched along the flow, giving streaks several channel widths long.
  - Its coverage falls with wind speed to zero at 8 m/s (the midpoint of the 7 to 10 m/s range).

  Where the mask covers the water, the capillary octaves and the wind ripples are damped by the measured film damping ratio. The hidden slope variance drops with them, so the patch turns glossy in raster and path tracing alike. There are no textures, and nothing is alpha-blended.
- **Foam lines.**
  - A narrow foam band along convergence lines, placed by streamwise lanes, with a lane spacing of 2 × depth (Nezu & Nakagawa) and a weak meander.
  - The band also follows the solver's existing eddy and shear seams, where the flow field has them.
  - Its amount is low and broken into lace by the existing foam structure (wf_structure), so it reads as thin threads, not stripes.
- **Knobs.** river slick_coverage and foam_line_amount. I have found no measured slick coverage for rivers yet. Until a source turns up, the default will be marked as a guess in the docs.
- **Cost.** A few extra noise taps per water pixel, with no new passes.

## Check

- Bank view of the river valley template (--cam=22,57.5,-95 --look=100,55,-400), raster and path traced at 100 % crop.
- A wind pair (2 vs 9 m/s): slicks must break up in the strong wind.
- No visible repetition over 300 m.

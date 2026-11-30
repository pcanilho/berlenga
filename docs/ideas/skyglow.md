# City skyglow: town light on cloud bases and the night air

Research for lighting cloud undersides and the night air by a town's lamps (30 Nov). Not built yet.

## What is measured

- **Clouds amplify urban skyglow.** Berlin, overcast vs clear, moonless: x10 in the city, x2.8 rural (Kyba et al.,
  PLoS ONE 2011, e17307). Urban overcast about 26 mcd/m2 against 2.4 clear; rural 1.4 against 0.43. Across 22 sites
  overcast ranges from a third darker to 18x brighter than clear (Kyba et al., Sci. Rep. 2015, 8409); the switch
  is about at the city edge. Far from towns clouds darken the sky (they block the natural light).
- **Snow on the ground multiplies it again:** suburban Berlin zenith 1.3 mcd/m2 clear, 7.3 overcast, 244 overcast
  with snow; ground illuminance 0.79 lx, brighter than a full moon (Jechow and Holker, J. Imaging 2019, 5:69).
- **Colour:** overcast skies under artificial light come out warmer than the lamps' mix (CCT 3400 K clear, 2600 K
  overcast, 2300 K overcast with snow; Jechow 2019). Clouds are close to spectrally neutral, so the base takes the
  lamp spectrum (Aube et al., MNRAS 2016): sodium HPS about 2000 K orange, LED 3000 to 4000 K (Aube, Roby and Kocifaj,
  PLoS ONE 2013). The clear air glow is bluer near the town (Rayleigh, about ten times more efficient for blue) and
  redder far off. Cloud amplification is higher in red than blue (Kocifaj et al., PNAS 2025).
- **Where the glow peaks:** just outside town under a high base (Jechow et al. 2017, Spain transect: x6 at 4.8 km
  from the edge with a 6 km base).

## Models

- **Garstang** ("Model for artificial night-sky illumination", PASP 1986): a town emits about 1000 lm per head;
  upward intensity I(psi) = (L P / 2 pi) (2 G (1 - F) cos psi + 0.554 F psi^4), psi the zenith angle: ground
  reflection (G = 0.15, x4 for snow) Lambertian, plus a direct share F = 10% peaking at the horizon. Molecules and
  aerosols (scale heights about 9.6 and 1.5 km) scatter it; single scattering. Away from a town the zenith glow falls
  about as d^-2.3 to d^-2.5 (Walker's law), steeper in haze. No clouds.
- **Kocifaj SkyGlow Simulator** (Kocifaj, Solano Lamphar et al., PNAS 2025, doi 10.1073/pnas.2508001122): radiance =
  scattering in the air under the cloud + scattering above it (gated by cloud fraction and opacity) + the **cloud
  base as a Lambertian reflector** of the ground's upward light transmitted to it (albedo alpha). Overcast vs clear
  zenith luminance at the city centre: x27 for a 300 m to 1 km base, x18 at 2 km, x9 at 4 km (AOD 0.1); haze cuts it
  (x7 to x15 at AOD 0.5). One town diameter out, a low base darkens the sky (x0.4), a high one brightens it (x9). Gaps
  in broken cloud can be darker than a clear sky.

## Games and engines

No published real-time method. Microsoft Flight Simulator shows orange city light on cloud bases (forum evidence
only, no Asobo talk or SDK note). Unreal's volumetric cloud lights the base from the ground's albedo under the sun and
sky (Ground Contribution), not from emissive ground; Frostbite (Hillaire 2016) and Nubis use a top/bottom ambient
with no night term. Nothing documented for GTA V/VI, RDR2 or Star Citizen.

## Recommended build

1. **Upward-light map** in WeatherMap3D, a contract: towns register as areas (centre, radius, lumens or population,
   lamp colour temperature) or a baked texture of upward exitance; about 250 m texels. Upward exitance by Garstang's
   ground-reflected term (G from the ground albedo, snow raising it through the existing snow contract).
2. **Cloud base:** the march's light from below (ambient_bottom) gets the map read at the point, blurred by the
   height above ground (a point at height H sees a disc of radius about H: E = M R^2 / (R^2 + H^2) over a lit disc),
   times the air's transmittance to it; scattered as the diffuse term, so bases glow and the light fades up into the
   cloud (the in-scattering probability already dims it inside). This is Kocifaj's cloud-base reflection term.
3. **Night air:** the froxel fog and the sky's air march add the in-scatter of the same light (Garstang's
   molecules and aerosol phase), so a town shows a dome on the horizon and the glow falls off with distance;
   above a cloud deck it is gated by the deck's transmittance.
4. **Colour** from the registered lamp temperature (2000 K sodium default, LED option).
5. **Checks:** overcast over town about 10x clear (Kyba), a dark sky one diameter out under a low base, raster and PT
   (the sky shader is shared, so parity holds).

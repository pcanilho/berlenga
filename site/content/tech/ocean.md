---
title: "Ocean and surf"
weight: 4
url: "/tech/ocean/"
area: {t: "Weather and water", u: "weather-and-water/"}
lead: "An ocean built from measured wave spectra, with swell, whitecaps set by the wind and surf that breaks and runs up the beach."
pic: true
hero:
  img: "shore-surf.jpg"
  alt: "Surf breaking in sections onto a sandy beach"
  cap: "Surf over sand ripples. Raw renderer output, no denoiser."
how:
  - "Waves come from a shallow-water spectrum with measured directional spreading, in several layers so long swell runs under the chop. Each layer is blended so its tile never repeats."
  - "Whitecap cover follows the wind speed as measured at sea. In a gale, crests throw spume downwind and the wind tears thin sheets of spray off them."
  - "Near the shore, swell turns with the seabed, grows in the shallows, breaks and runs up the sand. The tide follows a gauge's harmonic constants, and the swash and wet sand move with it."
  - "Under path tracing the water refracts, tints and scatters, with caustics on the seabed. In raster the bed shows through clear shallows and sun caustics move over it."
settings:
  - {k: "Node", v: "`PhysXWaterSurface3D`"}
  - {k: "Waves", v: "`wave_cascades`, `wave_spreading`"}
  - {k: "Shore", v: "`shore_waves`, `tide_enabled`"}
  - {k: "Foam", v: "`whitecap_auto`, `crest_sheets`"}
sources:
  - "Horvath, *Empirical Directional Wave Spectra for Computer Graphics*, DigiPro 2015"
  - "Hasselmann et al., *Directional Wave Spectra Observed during JONSWAP 1973*, J. Phys. Oceanogr. 10, 1980"
  - "Cox, Munk, *Measurement of the Roughness of the Sea Surface from Photographs of the Sun's Glitter*, JOSA 44, 1954"
  - "Heitz, Neyret, *High-Performance By-Example Noise using a Histogram-Preserving Blending Operator*, HPG 2018"
  - "Monahan, O'Muircheartaigh, *Optimal Power-Law Description of Oceanic Whitecap Coverage Dependence on Wind Speed*, J. Phys. Oceanogr. 10, 1980"
  - "Battjes, Janssen, *Energy Loss and Set-Up Due to Breaking of Random Waves*, Coastal Engineering 1978"
  - "Stockdon et al., *Empirical Parameterization of Setup, Swash, and Runup*, Coastal Engineering 53, 2006"
links:
  - {t: "Water", u: "features/water/"}
---

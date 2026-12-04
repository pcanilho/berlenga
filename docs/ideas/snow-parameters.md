# Snow: where each physical parameter comes from (audit, 30 Nov 2026)

Standing rule (30 Nov): every physical parameter comes from measured data (papers, tables, engine references),
never a hand-tuned guess. This lists the snow module's physical values with their source, or "none" and the gap.
Render and LOD knobs (mesh spacing, extents, update rates, budgets, particle counts) are not physical and are left out.

Paulo (1 Dec): where no measured data exists, the value stays, is documented here as a gap, and is skipped until data turns up.

Legend: **ok** measured source in code; **fixed** was a mismatch, now from data; **gap** no measured source yet
(what data would set it); **propose** data exists but changing it alters the look, so it waits for a yes.

## Fixed in this audit

| Value | Was | Now | Source |
|---|---|---|---|
| Snow on bodies: fresh albedo | 0.85 | 0.84 | CLASS (Verseghy 1991), the cover's value |
| Snow on bodies: albedo ageing | -0.004/h (+0.02/h wet), floor 0.55 | e-fold 100 h toward 0.70 dry / 0.50 wet | CLASS, the cover's relation (shared `SnowCover3D.aged_albedo`) |
| Snow on bodies: new snow refresh | +30 per m of snow, cap 0.88 | 10 mm SWE restores fresh | CLASS, `SnowCover3D.refreshed_albedo` |
| Snow on bodies: settling | toward 300 kg/m3 in 48 h, mass not kept | CLASS: toward the depth's maximum density, e-fold 100 h, mass kept (depth shrinks) | Verseghy 1991, `SnowCover3D.settled_density` |

The bodies had a private copy of ageing and settling with made-up rates; they now call the cover's published
relations (one snow model, per the connectivity rule). Bench: `snow --test=bodies` asserts the CLASS endpoints and
that a body's snow ages as the cover's does.

## Cover (SnowCover3D)

| Parameter | Value | Source | Status |
|---|---|---|---|
| Fresh / old dry / old wet albedo | 0.84 / 0.70 / 0.50, e-fold 100 h | CLASS (Verseghy 1991) | ok |
| Refresh snowfall | 10 mm SWE | CLASS | ok |
| Settling | rho_max 450 (700 wet) - 204.7/d (1 - e^(-d/0.673)), 0.01/h | CLASS | ok |
| New snow density | Hedstrom and Pomeroy 1998 | paper | ok |
| Wind snow density | Crocus (Vionnet et al. 2012) | paper | ok |
| Rain/snow split | Jennings et al. 2018 | paper | ok |
| Melt: temperature factor, shortwave factor, threshold | 0.05 mm/(h C), 0.0094 mm m2/(h W), 1 C | ETI model, Pellicciotti et al. 2005 | ok |
| Liquid holding capacity | 0.05 | not cited in code; within Coleou and Lesaffre 1998's measured irreducible water | ok (cite in code) |
| Lapse rate | 6.5 C/km | standard atmosphere (ICAO) | ok |
| Clear-sky beam | 1353 x 0.7^(AM^0.678) | Meinel and Meinel 1976 (their fit uses 1353, not today's 1361) | ok |
| Diffuse share | 0.1 | not cited in code; clear-sky diffuse fraction is about 0.1-0.15 | gap: take it from the sky model's own diffuse (Perez et al. 1990) rather than a share |
| Ice density, conductivity, latent heat | 917, 2.24 W/(m K), 3.34e5 J/kg | handbook (0 C) | ok |
| Ice-air transfer | 20 W/(m2 K) | Ashton 1989: 10-30 | ok |
| Salt freezing point | 0.0593 K per g/kg, eutectic -21.1 C | NaCl colligative, phase diagram | ok |
| Bare lake ice decay | 5 mm ice per C day | none | gap: Hock 2003 lists 6.6-20 mm w.e. per C day for glacier ice; a lake-ice spring decay series (Bilello 1980; Ashton 1989) should set it |
| Lake ice max | 1.5 m | none | gap: bounds from Stefan's law over a long winter; derive instead of capping |
| Hoar: clear-sky net longwave, bulk C_E, break wind | 70 W/m2, 0.0015, 5 m/s | Hachikubo and Akitaya 1997; Colbeck 1988 | ok |
| Hoar: pack heat to the surface | 5 W/(m2 K) | none | gap: from the pack's conductivity over its top layer (Sturm 1997), not a constant |
| Hoar crystal height per kg/m2 | 70 mm | none | gap: Hachikubo and Akitaya 1997 measured mass vs size |
| Crust density | 450 kg/m3 | Fierz et al. 2009 (MFcr) | ok |
| Crust gain from refreezing | 250 kg/m3 | none | gap: from the refrozen water's mass in the layer (mass balance, no constant needed) |
| Ponding at capillary barrier / on ice | 0.08 / 0.15 | Waldner et al. 2004 | ok |
| Suncups: height, rate, smoothing | 0.3 m, 0.045/mm, 40 mm air, 10 mm rain | Rhodes et al. 1987; Betterton 2001 | ok |
| Aerodynamic roughness | 0.5 mm | not cited in code; inside measured snow z0 (0.1-1 mm) | ok (cite in code) |
| Air density | 1.3 kg/m3 | at -5 C, 1 atm | ok |
| Drift threshold | 7 m/s | Li and Pomeroy 1997 (7.7 dry) | ok |
| Drift repose, saturation length | 38 deg, 2 m | snow repose 35-45; saturation length not cited | gap for the length: Andreotti et al. 2010 / Sharma 2018 snow saltation saturation lengths |
| Wind-laid snow density | 300 kg/m3 | not cited; inside wind slab densities (Crocus wind packing uses the same order) | ok (cite in code) |
| Sastrugi: hard density, scour share | 250 kg/m3, 0.02 | none for the share | gap: Amory et al. 2016 sastrugi growth rates |
| Cornice density / debris density | 450 / 500 kg/m3 | Vogel et al. 2012 for cornices; debris not cited | ok / gap (debris: Jomelli and Bertran 2001) |
| Cornice crack refill rate | "as fast as" drift | none | gap |
| Cornice crest test | edge cell exposed: Sx at or below 0 over dmax 100 m | Winstral, Elder and Davis 2002 (Sx sign: exposed vs sheltered) | ok |
| Cornice drawn only over a lee drop | fine ground 30 deg or more down to the lip | same 30 deg lee test as the world tier | ok |
| Subgrid depth spread and steep-face patches (shader) | CV 0.5; patches 6 m x 2.5 m | Liston 2004; Mott et al. 2010, Sommer et al. 2015 | ok; each noise octave counts only below the map cell (Nyquist), so a 1 m square shows its own drift and scour; and only where a pixel resolves it (lattice over two pixels), past that the patches' mean share, 1 - smoothstep(0.2, 0.8, threshold), sampled from the noise |
| Spindrift optical depth | 36 m2/kg (grain radius 46 um at 1 m) from rate / (pi r^2 v) at the source | Pomeroy and Male 1992 radius profile; Q_ext = 2 | ok (was a picked smoke amount, 0.1 per kg/s, with the avalanche front floor) |
| Snow on the cliff kit's recess (terrain material) | none where WorldGround.recess_at share is 1 (bare by the share) | Sommer, Lehning and Mott 2015 (snow accumulates at every slope angle of a very steep face, most on its flatter, smoother parts; faces over 60 deg held 10% of it); Wirz et al. 2011 | ok: the recessed face is the ground behind the pillars, seen only through their joints, so the pack lies on the pillars' tops instead. No slope cut-off: no measured angle past which faces are bare |
| Slide deposit run-out | what slides off a face spreads from its landing cells until its own surface stands at 38 deg; only the snow's own relief moves | loose dry snow's angle of repose, 35-45 deg (as the drift's slip face) | ok: before, the snow of a whole wall piled in the few foot cells, columns up to 60 m high and 1-2 m across |
| Ground material: angle the drawn pack sheds past | the material's snow_max_slope (60 deg) on a thin pack; 80 deg where the map holds 0.5 m or more (eased from 0.1 m) | Sommer, Lehning and Mott 2015 (snow at every angle of a very steep face); Wirz et al. 2011 (snow up to 80 deg) | ok: the map has already shed by its cells' slope (SnowSlide holding depth), so the material no longer sheds a held pack a second time |
| Ground material: slope a deep pack is held by | the heightfield's, eased from the drawn face's between 0.1 and 1 m of pack | Veitinger et al. 2014 (snow fills the relief under its own depth) | ok: the drawn face's beds, joints and terracettes stand up to about a metre off the heightfield |
| Ground material: exposed ribs shed by repose | where the near square's Sx is below 0 (wind exposed), the 80 deg deep-pack hold eases back to the material's snow_max_slope, fully at Sx -15 deg | Winstral, Elder and Davis 2002 (Sx sign: scour vs deposition); Mott et al. 2010 (steep-terrain snow set by wind transport); Sommer et al. 2015 (steep faces hold snow in the lee) | ok for the sign; the 15 deg ramp is the drift's own SX_FULL, a filter width, not a measured scour rate (gap: no measured snow depth against Sx on steep rock found). Near square only: the 16 m world tier has no Sx. Gap: a lee wall's own convex ribs (sheltered at Sx 100 m) keep the lee's deep pack; a short-reach Sx or curvature scour (Winstral 2002 Sb) would bare them, not built |
| Ground material: snow on the far face relief | past a pixel footprint of 0.3 to 0.6 m, held and laid by the heightfield's normal, not the relief's or the detail normal's; the steep-face patches fade to their mean share past 0.6 to 1.25 m | LEADR (Dupuy et al. 2013), the same fade as the face relief (cl_eta, RELIEF_FADE_M) | ok: no physical parameter, a filter on what the pixel resolves |

## Avalanche (SnowAvalanche3D)

| Parameter | Value | Source | Status |
|---|---|---|---|
| Voellmy mu, xi (dry) | 0.2, 1500 m/s2 | RAMMS ranges | ok |
| Flow density | 300 kg/m3 | RAMMS default | ok |
| Wet mu, xi, density, cohesion | 0.4, 1000, 450, 300 Pa | RAMMS wet snow (Bartelt et al. 2012) | ok |
| Weak layer strength | Jamieson and Johnston 2001 | paper | ok |
| Trigger loads | Foehn 1987 | paper | ok |
| Entrainment | 0.005 m per m/s per s | none | gap: Sovilla et al. 2006 measured erosion rates |
| Glide rate, release glide | 0.5 m/day, 1 m | none | gap: Ancey and Bain 2015; Feick et al. 2012 glide records |
| Powder cloud: speed, share, settle, deposit density | 10 m/s, 0.3, 6 s, 70 | none | gap: Sovilla et al. 2015 (powder cloud measurements, Vallee de la Sionne) |
| Forest friction, detrainment | 0.2, 100 Pa | Feistl et al. 2014 | ok |
| Stand damage pressure | 20 kPa | none | gap: tree breakage pressures (Feistl et al. 2015; Bartelt and Stoeckli 2001) |

## Snow on bodies (SnowBodies3D)

| Parameter | Value | Source | Status |
|---|---|---|---|
| Ageing, settling, refresh | see "Fixed" | CLASS | fixed |
| Roof shape coefficient | Eurocode EN 1991-1-3 | standard | ok |
| Slab cohesion | 250 Pa | none | gap: snow-roof adhesion (Taylor 1985) |
| Shake shed threshold, rates | 0.5 g, 3/s/g, 0.08/s per m/s | none | gap: no measured shedding rates found yet |

## Icicles (SnowIcicles3D)

| Parameter | Value | Source | Status |
|---|---|---|---|
| Growth (tip, wall), air properties | Makkonen 1988; Short et al. 2006; handbook | papers | ok |
| Spongy liquid fraction | 0.26 | Makkonen 1988 | ok |
| Tip radius | 2.5 mm | Maeno et al. 1994 | ok |
| Profile 3/4 power, root factor | Short, Baygents and Goldstein 2006; root factor holds the model's ice | paper | ok |
| Ripples: wavelength, start length | 1 cm, 0.1 m | Chen and Morris 2010 | ok |
| Wall wetted share | 0.25 | none | gap: Makkonen and Fujii 1993 length/diameter growth ratio |
| Ripple slope, bulges, lumps, flutes | various | none (shape picks) | gap: Chen and Morris 2013 profiles |
| Flexural strength | 1.7 MPa | Timco and O'Brien 1994 | ok |
| Contact time | 10 ms | none | gap: Hertz contact time for a snowball on ice |
| Root melt share, wet adhesion | 2, 20 kPa | none | gap: Jellinek 1959 measured adhesion vs temperature |
| Landing break speed | 1.5 m/s | none | gap: drop tests of ice rods |
| Impact pit depth | Uehara et al. 2003, mu = tan repose (1, the surface's loose-snow repose) | paper | ok |
| Impact pit width | 0.90 (rho_ice/rho_snow)^(1/4) D^(3/4) H^(1/4), at least the piece | Uehara et al. 2003 | fixed (was 1.3 x the piece; Paulo said yes 1 Dec) |

## Rime (SnowRime3D), clumps, surface

| Parameter | Value | Source | Status |
|---|---|---|---|
| Rime density range | 100-890 kg/m3 | Macklin 1962; Makkonen 2000 | ok |
| Rime accretion | Makkonen 2000 | paper | ok |
| Rime melt | Hock 2003 snow degree-day factor, 4 mm w.e./day/C, as depth of each point's own Macklin density (`SnowRime3D.melt_depth`) | Hock 2003; Macklin 1962 | fixed (was 4 mm/h per C, 85 mm w.e./day/C even for hard rime) |
| Rime shedding | none (rime only melts) | none | gap: no readable measured shedding rate (Mt Equinox ablation study 1997); skipped until data |
| Clump degree-day factor | 4 mm/day/C | Hock 2003 (3-6) | ok |
| Clump density | the pack it broke from (`get_density_at`) | mass balance, no constant | fixed (`SnowClumps3D.thaw_shrink`, bench asserts) |
| Bekker n, kc, kphi | 1.6, 4.37, 196.72 | Wong, Theory of Ground Vehicles (snow) | ok |
| Boot contact area, walker mass | 0.035 m2, 75 kg | anthropometric | ok |
| Compacted density | the snow's own density plus Abele and Gow's increase for the load: about +50 kg/m3 at 0.1 bar, +200 at 1 bar, +400 at 10 bar; a boot (0.21 bar) adds about 100 (`SnowSurface3D.packing_added_density`, compacted_density 0) | Abele and Gow 1975 (CRREL RR 336); Ager 1965 agrees for new snow | fixed (Paulo said yes 1 Dec; GPU contract from the ground module, ad0491ad). Each body packs by its own contact pressure (`press_pack` 0; GPU stamp d.w, ground 47205444): a boot about +100, a tyre at 2 bar about +260 |
| Rim share | 0.3 | none | gap |
| Wall stand angles | 70, 62, 38 deg | Terzaghi / Rankine, snow repose | ok |

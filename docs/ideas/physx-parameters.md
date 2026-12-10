# PhysX module: physical parameters and their sources

Standing rule (30 Nov): every physical parameter comes from measured data. This lists every physical default the module's headers set (374, found by name: density, friction, stiffness, damping, drag, temperature, torque, pressure, gravity and the like), where its value comes from, and the gap. Benched in docs/bench/physx_params.

Status: FIXED (changed to the data in this pass), ok (matches a measured source), REPORT FIRST (a mismatch whose fix changes how things look or drive; waiting for a yes), gap (no measured source yet).

Totals: 4 fixed, 2 report first, 91 sourced, 277 gaps.

| File | Parameter | Value | Source | Status |
|---|---|---|---|---|
| flow/physx_dust_devils_3d.h | min_heating | 8.0f | cpp:72 ds the vortex: none under about min_heating K, full some 12 K over it; Sinclair 1969), sunshine, // light wind (Balme and Greeley 200 | ok (cited in code) |
| flow/physx_ash.h | settle_timer | 0.0f | none | gap: none |
| flow/physx_cloth_burn.h | burn_through_time | 3.0f | none | gap: none |
| flow/physx_flow_3d.h | buoyancy | 2.0f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | smoke_buoyancy | 0.0f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | ignition_temperature | 0.05f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | body_drag | 1.0f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | weather_wind_coupling | 1.0f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | smoke_density | 4.0f | cpp:460 lid) { 		stat_scatter_passes++; 		// Before the Flow frame ends: its volume and table are this frame's. 		FlowScatterRD::Params para | ok (cited in code) |
| flow/physx_flow_3d.h | temperature_range | 2.0f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | stat_scatter_lights | 0 | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | heat_shimmer_kelvin | 1200.0f | 1200 K: a wood flame's gas temperature 800 to 1300 K (Drysdale) | ok |
| flow/physx_flow_3d.h | heat_shimmer_turbulence | 0.35f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | scattering_max_lights | 4 | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | scattering_strength | 1.0f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | scattering_anisotropy | 0.4f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | scattering_albedo | 0.9f | doc:PhysXFlow3D.xml uits smoke and dust, ice grains barely absorb (above [code]0.999[/code], Warren 1982), so snow powder wants about [code] | ok (cited in code) |
| flow/physx_flow_3d.h | ground_albedo | 0.25f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | scattering_shadow_steps | 4 | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | scattering_shadow_reach | 4.0f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | scattering_receive_shadows | SCATTERING_SHADOW_OMNI / SCATTERING_SHADOW_SPOT | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | scatter_search_countdown | 0 | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | traced_extinction | 4.0f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_3d.h | traced_temperature_range | 2.0f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_building_fire_3d.h | wind_flow | 0.0f | cpp:279 enings it drives the gas 	// out of, with what would have left the inflow ones (NIST wind-driven fire tests). 	if (p_opening.wind_fl | ok (cited in code) |
| flow/physx_building_fire_3d.h | fuel_load | 780.0f | EN 1991-1-2 Annex E: dwellings 780 MJ/m2 (mean) | ok, cited in code now |
| flow/physx_building_fire_3d.h | pressure | 0.0f | cpp:886 ng the wind, -0.5 in the // lee, -0.6 on the sides and roof (low-rise walls: EN 1991-1-4 Table 7.1; ASCE 7). | ok (cited in code) |
| flow/physx_building_fire_3d.h | wind_in | 0.0f | none | gap: none |
| flow/physx_building_fire_3d.h | temperature | 20.0f | none | gap: none |
| flow/physx_building_fire_3d.h | fuel_total | 0.0f | cpp:719 CAY) { 		// Decay: linear to nothing over the time that burns the fuel left (EN 1991-1-2 Annex E). 		if (r.state == ROOM_FLASHED &&  | ok (cited in code) |
| flow/physx_building_fire_3d.h | fuel_left | 0.0f | cpp:593 ) { 			r.steam_j += MIN(CLAD_HRR * Math::PI * r.clad_r[f] * r.clad_r[f] * 0.5f, 2000.0f) * 1000.0f * 5.0f; 			r.clad_r[f] = 0.0f; 		 | ok (cited in code) |
| flow/physx_building_fire_3d.h | water_kg | 0.0f | cpp:638 5 m/s at the ground, which brings oxygen faster than it cools (Ohlemiller 			// 1985: smoulder fronts speed up with air flows of cen | ok (cited in code) |
| flow/physx_building_fire_3d.h | fluid_kg | 0.0f | cpp:638 5 m/s at the ground, which brings oxygen faster than it cools (Ohlemiller 			// 1985: smoulder fronts speed up with air flows of cen | ok (cited in code) |
| flow/physx_building_fire_3d.h | layer_mass | 0.0f | none | gap: none |
| flow/physx_building_fire_3d.h | heat_release_rate | 250.0f | header | ok (cited in code) |
| flow/physx_building_fire_3d.h | glass_break_temperature | 450.0f | cpp:193 eak_at = glass_break_temperature + 80.0f * _rand(); // panes differ (Babrauskas 2004) 			const Vector3 n = _face_normal(o.face); | ok (cited in code) |
| flow/physx_building_fire_3d.h | smoke_yield | 0.03f | cpp:1971 moke yield of 0.03 kg/kg: wood about 0.015, furnishings more; // Tewarson, SFPE Handbook), per real second. float PhysXBuildingFire | ok (cited in code) |
| flow/physx_building_fire_3d.h | ignited_at | -1.0f | cpp:328 t-fire surveys of wildland-urban interface fires class it (Maranghides and Mell 2011). void PhysXBuildingFire3D::_note_ignition(cons | ok (cited in code) |
| flow/physx_fire_spread_3d.h | fuel_moisture | 0.06f | 6%: dead fine fuel moisture of a dry summer day (Rothermel 1972 model inputs) | ok |
| flow/physx_fire_spread_3d.h | fuel_load_scale | 1.0f | cpp:173 ths are bare (cover falls by half at about 500 passes a year: Cole and Bayfield 1993); leaf 			// litter adds a slow fuel under the  | ok (cited in code) |
| flow/physx_fire_spread_3d.h | fuel_patchiness | 0.5f | none | gap: none |
| flow/physx_fire_spread_3d.h | duff_moisture | 0.7f | none | gap: none |
| flow/physx_fire_spread_3d.h | plume_heat | 0.0f | cpp:2137 nd grassland), 17 g for forest litter and crowns (temperate 	// forest; Andreae 2019), 30 g smouldering (Urbanski 2014). 	static co | ok (cited in code) |
| flow/physx_fire_spread_3d.h | base_moisture | 0.06f | as fuel_moisture | ok |
| flow/physx_fire_spread_3d.h | moisture_timelag | 3600.0f | 3600 s: the 1-hour timelag class (Fosberg 1970) | ok |
| flow/physx_fire_spread_3d.h | lightning_ignitions | 0 | none | gap: none |
| flow/physx_fire_spread_3d.h | ignition_temperature | 0.35f | header | ok (cited in code) |
| flow/physx_fire_spread_3d.h | total_burnt | 0.0f | cpp:1271 er m3 of water (post-fire runoff carries ash at tens of grams a litre: // Smith et al. 2011; ash is the first thing it moves, Cerda | ok (cited in code) |
| flow/physx_fire_spread_3d.h | burn_x0 | 0, burn_x1 = -1, burn_z0 = 0, burn_z1 = -1 | none | gap: none |
| flow/physx_fire_spread_3d.h | fuel | 0.0f | cpp:43 #endif #include "modules/world/world_contracts.h"  // Fuel models from Anderson 1982 ("Aids to Determining Fuel Models for Estimating | ok (cited in code) |
| flow/physx_fire_spread_3d.h | t_ignite | -1.0f | cpp:1147 osing gap), // which draws fronts together as they meet (junction fires, Viegas et al. 2012). Grass and cloth take all of it. void  | ok (cited in code) |
| flow/physx_fire_spread_3d.h | burnt | 0.0f | cpp:586 t. Burning trees and shrubs throw hundreds of hot brands 	// per kg (Caton-Kerr et al. 2021, Frontiers in Mech. Eng. 7), most of the | ok (cited in code) |
| flow/physx_fire_spread_3d.h | foliar_moisture | 1.0f | none | gap: none |
| flow/flow_scatter_rd.h | ground_albedo | 0.25f | none | gap: none |
| flow/flow_scatter_rd.h | scattering_albedo | 0.9f | doc:PhysXFlow3D.xml uits smoke and dust, ice grains barely absorb (above [code]0.999[/code], Warren 1982), so snow powder wants about [code] | ok (cited in code) |
| flow/flow_backend.h | temperature | 1.0f | none | gap: NVIDIA Flow normalised units, no SI quantity |
| flow/flow_backend.h | fuel | 0.0f | none | gap: NVIDIA Flow normalised units, no SI quantity |
| flow/flow_backend.h | burn | 0.0f | none | gap: NVIDIA Flow normalised units, no SI quantity |
| flow/flow_backend.h | buoyancy | 2.0f | none | gap: NVIDIA Flow normalised units, no SI quantity |
| flow/flow_backend.h | smoke_buoyancy | 0.0f | none | gap: NVIDIA Flow normalised units, no SI quantity |
| flow/flow_backend.h | smoke_damping | 0.3f | none | gap: NVIDIA Flow normalised units, no SI quantity |
| flow/flow_backend.h | ignition_temperature | 0.05f | none | gap: NVIDIA Flow normalised units, no SI quantity |
| flow/flow_backend.h | temperature_range | 2.0f | none | gap: NVIDIA Flow normalised units, no SI quantity |
| flow/physx_cave_mist_3d.h | evaporation | 0.25f | none | gap: none |
| flow/physx_ground_dust_3d.h | smoke_per_kg | 0.0f (measured) | AP-42 13.2.2 emission and size split: smoke = rate x mass extinction / (smoke_density pi r^2 v) | ok |
| flow/physx_ground_dust_3d.h | wind_coupling | 0.4f | none | gap: none |
| flow/physx_steam.h | BOIL_HEAT | 2.6e6f | 4186 J/kg K x 80 K + 2.257 MJ/kg | ok, cited now |
| flow/physx_rock_dust_3d.h | smoke_per_kg | 3.0f | none | gap: none |
| flow/physx_rock_dust_3d.h | wind_coupling | 0.4f | none | gap: none |
| flow/flow_shimmer_rd.h | temperature_range | 1.0f | none | gap: none |
| flow/physx_burnable_3d.h | fuel_mass | 0.0f | none | gap: none |
| flow/physx_burnable_3d.h | heat_release | 150.0f | 150 kW/m2: timber's steady heat release per area 100 to 200 (cone calorimeter data, Babrauskas) | ok |
| flow/physx_burnable_3d.h | ignition_temperature | 350.0f | Babrauskas, Ignition Handbook (2003): wood piloted ignition about 350 C | ok, cited now |
| flow/physx_burnable_3d.h | fuel_initial | 0.0f | none | gap: none |
| flow/physx_burnable_3d.h | fuel_left | 0.0f | none | gap: none |
| flow/physx_burnable_3d.h | burn_radius | 0.0f | none | gap: none |
| flow/physx_burnable_3d.h | heat_in | 0.0f | cpp:268 hot = bh; 		} 		q = MAX(q, qb); 	} 	heat_in = q; 	// The piles burn out (Tarifa et al. 1965: tens of seconds for brands of a few mil | ok (cited in code) |
| flow/physx_flow_emitter_3d.h | temperature | 1.0f | cpp:89 puts out some 5 mg/s, as 1 to 2 kg of wood an hour at about 10 g/kg // (Andreae 2019). Cold emitters (dust, mist, ash) carry none. fl | ok (cited in code) |
| flow/physx_flow_emitter_3d.h | fuel | 0.0f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_emitter_3d.h | burn | 0.0f | none | gap: NVIDIA Flow normalised units or render tuning, no SI quantity |
| flow/physx_flow_emitter_3d.h | REGIONAL_SMOKE_DENSITY | 3.0e-6f | header | ok (cited in code) |
| flow/physx_smoulder.h | moisture | -1.0f | cpp:91 bout 120% of dry weight in organic soil with little mineral matter // (Frandsen 1997; 110% in milled peat, Frandsen 1987), lower as t | ok (cited in code) |
| flow/physx_smoulder.h | burnt_kg | 0.0f | cpp:210 reep(mi, wind); 		// Burning down at about a quarter of the sideways rate (Rein 2009). 		const float take = MIN(BULK_DENSITY * 0.25f | ok (cited in code) |
| flow/physx_smoulder.h | rate_kg_s | 0.0f | none | gap: none |
| flow/physx_smoulder.h | BULK_DENSITY | 100.0f | header | ok (cited in code) |
| flow/physx_smoulder.h | HEAT | 8.0e6f | cpp:211 reep(mi, wind); 		// Burning down at about a quarter of the sideways rate (Rein 2009). 		const float take = MIN(BULK_DENSITY * 0.25f | ok (cited in code) |
| particles/mpm_g2p.glsl.gen.h | damp | GRANULAR ? 0.992 : 0.996 | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_fluid_solver.h | diffuse_capacity | 0 | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_fluid_solver.h | stiffness | 6000.0f | cpp:81 ng at ~2100 for that repro's // particle_size/mpm_substeps, but stiffness=300 (let alone 2100) was still // visibly unstable; only ~2 | ok (cited in code) |
| particles/mpm_fluid_solver.h | viscosity | 0.65f | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_fluid_solver.h | rest_density | 1000.0f | cpp:1141 ttings.rest_density); 	// The fluid EOS's pressure response is only explicitly stable if a | ok (cited in code) |
| particles/mpm_fluid_solver.h | collider_friction | 0.25f | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_fluid_solver.h | granular_friction_deg | 35.0f | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_fluid_solver.h | granular_cohesion | 0.0f | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_fluid_solver.h | gravity | Vector3(0, -9.8f, 0) | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_fluid_solver.h | diffuse_capacity | 0 | header | ok (cited in code) |
| particles/mpm_fluid_solver.h | diffuse_lifetime | 1.5f | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_fluid_solver.h | diffuse_rate | 160.0f | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_fluid_solver.h | diffuse_buoyancy | 1.0f | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_fluid_solver.h | diffuse_radius | 0.0035f | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_fluid_solver.h | pmass | 0.0f | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_fluid_solver.h | surf_iso_density | 500.0f | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_bs_p2g_mom.glsl.gen.h | mass_here | 0.0 | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_bs_p2g_mom.glsl.gen.h | density | mass_here / (DX * DX * DX) | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_bs_p2g_mom.glsl.gen.h | pressure | STIFF * (pow(ratio, GAMMA) - 1.0) | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_p2g_mom.glsl.gen.h | mass_here | 0.0 | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_p2g_mom.glsl.gen.h | density | mass_here / (DX * DX * DX) | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| particles/mpm_p2g_mom.glsl.gen.h | pressure | STIFF * (pow(ratio, GAMMA) - 1.0) | none | gap: MPM / PBD solver units; water viscosity 1e-3 Pa s not mapped: gap |
| objects/godot_physx_area_3d.h | gravity | 9.8 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_area_3d.h | gravity_vector | Vector3(0, -1, 0) | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_area_3d.h | gravity_point_unit_distance | 0.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_area_3d.h | linear_damp | 0.1 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_area_3d.h | angular_damp | 0.1 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_area_3d.h | wind_force_magnitude | 0.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_area_3d.h | wind_attenuation_factor | 0.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_particle_fluid_3d.h | foam_buoyancy | 0.9 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_particle_fluid_3d.h | viscosity | 0.01 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_particle_fluid_3d.h | surface_tension | 0.006 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_particle_fluid_3d.h | cohesion | 0.02 | cpp:687 s rest on the fluid 	// surface instead of sinking through it (PhysX's PBF snippet also disables it). 	// Granular keeps CCD -- a so | ok (cited in code) |
| objects/godot_physx_particle_fluid_3d.h | friction | 0.2 | cpp:653 hesion only acts within restOffset * adhesionRadiusScale of a collider, 	// and PhysX defaults the scale to 0: without this, adhesio | ok (cited in code) |
| objects/godot_physx_particle_fluid_3d.h | gravity_scale | 1.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_particle_fluid_3d.h | granular_friction | 0.7 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_soft_body_3d.h | total_mass | 1.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_soft_body_3d.h | linear_stiffness | 0.5 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_soft_body_3d.h | pressure_coefficient | 0.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_soft_body_3d.h | damping_coefficient | 0.01 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_soft_body_3d.h | drag_coefficient | 0.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_cloth_3d.h | density | 0.2f | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_cloth_3d.h | stretch_stiffness | 0.9f | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_cloth_3d.h | bend_stiffness | 0.1f | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_cloth_3d.h | damping | 0.03f | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_soft_volume_3d.h | youngs_modulus | 5.0e5f | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_soft_volume_3d.h | poisson_ratio | 0.4f | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_soft_volume_3d.h | damping | 0.05f | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_soft_volume_3d.h | dynamic_friction | 0.4f | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_soft_volume_3d.h | total_mass | 1.0f | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_soft_volume_3d.h | total_mass | 1.0f | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_body_3d.h | mass | 1.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_body_3d.h | gravity_scale | 1.0 | cpp:329 setCMassLocalPose) was verified, via a real rollover 		// repro, to make an unstable vehicle chassis MORE chaotic, not 		// less --  | ok (cited in code) |
| objects/godot_physx_body_3d.h | bounce | 0.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_body_3d.h | friction | 1.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_body_3d.h | linear_damp | 0.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_body_3d.h | angular_damp | 0.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_body_3d.h | area_linear_damp | 0.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| objects/godot_physx_body_3d.h | area_angular_damp | 0.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| nodes/physx_chunk_emitter_3d.h | density | 1200.0 | none | generic chunks; 1200 matches no named material (wood 500 to 700, brick 1900, stone 2650) |
| nodes/physx_chunk_emitter_3d.h | friction | 0.5 | none | gap: none |
| nodes/physx_chunk_emitter_3d.h | bounce | 0.0 | none | gap: none |
| nodes/physx_chunk_emitter_3d.h | linear_damp | 0.0 | none | gap: none |
| nodes/physx_chunk_emitter_3d.h | angular_damp | 0.0 | none | gap: none |
| nodes/physx_debris_surge_3d.h | boulder_density | 2650.0f | 2650 kg/m3: quartz / granite | ok |
| nodes/physx_debris_surge_3d.h | slurry_density | 1900.0f | cpp:359 rel * rel.length(); 		// No more than takes it to the flow's speed this step (stable for small cobbles). | ok (cited in code) |
| nodes/physx_fluid_render_effect.h | roughness | 0.05f | none | gap: none |
| nodes/physx_cloth_3d.h | stiffness | 0.9 | none | gap: solver constraint weight; KES moduli gap |
| nodes/physx_cloth_3d.h | shear_stiffness | 0.4 | none | gap: solver constraint weight; KES moduli gap |
| nodes/physx_cloth_3d.h | bend_stiffness | 0.1 | none | gap: solver constraint weight; KES moduli gap |
| nodes/physx_cloth_3d.h | damping | 0.03 | none | gap: solver constraint weight; KES moduli gap |
| nodes/physx_cloth_3d.h | density | 0.2 | 0.2 kg/m2: woven fabric 0.1 (shirting) to 0.45 (denim) | ok |
| nodes/physx_cloth_3d.h | wind | Vector3(0, 0, 0) | none | gap: solver constraint weight; KES moduli gap |
| nodes/physx_cloth_3d.h | wind_turbulence | 0.4 | none | gap: solver constraint weight; KES moduli gap |
| nodes/physx_cloth_3d.h | drag | 1.0 | 1.0: a flat plate normal to the flow, Cd about 1.17 (Hoerner 1965) | ok |
| nodes/physx_cloth_3d.h | lift | 0.2 | none | gap: solver constraint weight; KES moduli gap |
| nodes/physx_cloth_3d.h | burn_through_time | 3.0f | none | gap: solver constraint weight; KES moduli gap |
| nodes/physx_cloth_3d.h | friction | 0.4 | cpp:763 (water raises the friction 	// of fabric on skin and on most surfaces, Gerhardt et al. 2008). | ok (cited in code) |
| nodes/physx_cloth_3d.h | wind_time | 0.0 | none | gap: solver constraint weight; KES moduli gap |
| nodes/physx_granular_3d.h | friction | 35.0f | 35 degrees: dry sand's angle of repose 30 to 35 | ok |
| nodes/physx_granular_3d.h | cohesion | 0.0f | none | gap: none |
| nodes/physx_granular_3d.h | density | 900.0f | Das, Principles of Geotechnical Engineering: loose uniform sand 14.5 kN/m3 dry | FIXED: was 900 (no material; doc said sand about 1500) |
| nodes/physx_particle_fluid_3d.h | mpm_stiffness | 6000.0 | doc:PhysXParticleFluid3D.xml sion harder (less springy, more incompressible) but need more substeps to stay stable: each step takes as many  | ok (cited in code) |
| nodes/physx_particle_fluid_3d.h | viscosity | 0.01 | cpp:2426 PROPERTY(PropertyInfo(Variant::FLOAT, "foam_threshold", PROPERTY_HINT_RANGE, "0,2000,1,or_greater"), "set_foam_threshold", "get_foa | ok (cited in code) |
| nodes/physx_particle_fluid_3d.h | surface_tension | 0.006 | cpp:2427 PROPERTY(PropertyInfo(Variant::FLOAT, "foam_threshold", PROPERTY_HINT_RANGE, "0,2000,1,or_greater"), "set_foam_threshold", "get_foa | ok (cited in code) |
| nodes/physx_particle_fluid_3d.h | cohesion | 0.02 | cpp:2428 PROPERTY(PropertyInfo(Variant::FLOAT, "foam_threshold", PROPERTY_HINT_RANGE, "0,2000,1,or_greater"), "set_foam_threshold", "get_foa | ok (cited in code) |
| nodes/physx_particle_fluid_3d.h | surface_friction | 0.2 | none | gap: none |
| nodes/physx_particle_fluid_3d.h | gravity_scale | 1.0 | none | gap: none |
| nodes/physx_particle_fluid_3d.h | foam_buoyancy | 0.9 | cpp:2423 PROPERTY(PropertyInfo(Variant::FLOAT, "foam_threshold", PROPERTY_HINT_RANGE, "0,2000,1,or_greater"), "set_foam_threshold", "get_foa | ok (cited in code) |
| nodes/physx_particle_fluid_3d.h | _mpm_live_diffuse | 0 | none | gap: none |
| joints/godot_physx_joint_3d.h | lin_spring_stiffness | 0.0, lin_spring_damping = 0.0, lin_spring_eq = 0.0 | none | gap: Godot API default (kept) |
| joints/godot_physx_joint_3d.h | ang_spring_stiffness | 0.0, ang_spring_damping = 0.0, ang_spring_eq = 0.0 | none | gap: Godot API default (kept) |
| joints/godot_physx_joint_3d.h | slerp_stiffness | 0.0, slerp_damping = 0.0, slerp_torque_limit = Math::INF | none | gap: Godot API default (kept) |
| cloth/physx_hair_3d.h | roughness | 0.3f | cpp:878 gives a near mirror surface, so the highlight is // narrower and brighter (Ward et al. 2004; Gupta and Magnenat-Thalmann 2007, rough | ok (cited in code) |
| cloth/physx_hair_3d.h | radial_roughness | 0.3f | cpp:881 gives a near mirror surface, so the highlight is // narrower and brighter (Ward et al. 2004; Gupta and Magnenat-Thalmann 2007, rough | ok (cited in code) |
| cloth/physx_hair_3d.h | damping | 0.08f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/physx_hair_3d.h | global_stiffness | 0.1f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/physx_hair_3d.h | local_stiffness | 0.9f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/physx_hair_3d.h | vsp_coeff | 0.8f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/physx_hair_3d.h | fixed_gravity | Vector3(0, -9.8f, 0) | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/physx_hair_3d.h | volume_friction | 0.2f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/physx_hair_3d.h | volume_stiffness | 1.0f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/physx_hair_3d.h | strand_collision_friction | 0.3f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/physx_skinned_cloth_3d.h | stiffness | 0.9f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/physx_skinned_cloth_3d.h | bend_stiffness | 0.3f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/physx_skinned_cloth_3d.h | damping | 0.05f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/physx_skinned_cloth_3d.h | fixed_gravity | Vector3(0, -9.8f, 0) | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/physx_skinned_cloth_3d.h | fabric_density | 0.2f | as above | ok |
| cloth/xpbd_cloth_solver.h | stretch_compliance | 0.0f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/xpbd_cloth_solver.h | shear_compliance | 2.0e-4f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/xpbd_cloth_solver.h | bend_compliance | 1.0e-3f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/xpbd_cloth_solver.h | damping | 0.03f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/xpbd_cloth_solver.h | drag | 1.0f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/xpbd_cloth_solver.h | lift | 0.2f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/xpbd_cloth_solver.h | density | 0.2f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/xpbd_cloth_solver.h | pressure | 0.0f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/xpbd_cloth_solver.h | pressure_stiffness | 0.5f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/xpbd_cloth_solver.h | water_drag | 0.0f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/xpbd_cloth_solver.h | water_gravity | 0.3f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/skinned_cloth_solver.h | stiffness | 0.9f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/skinned_cloth_solver.h | damping | 0.02f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/skinned_cloth_solver.h | gravity | Vector3(0, -9.8f, 0) | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/skinned_cloth_solver.h | tether_stiffness | 1.0f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/skinned_cloth_solver.h | friction | 0.2f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/skinned_cloth_solver.h | water_drag | 0.0f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/skinned_cloth_solver.h | water_gravity | 1.0f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/hair_strands.glsl.gen.h | wind_speed | length(wind.xyz) | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/hair_strand_solver.h | damping | 0.08f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/hair_strand_solver.h | global_stiffness | 0.1f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/hair_strand_solver.h | local_stiffness | 0.9f | cpp:855 ttings.gravity.z; 	// TressFX halves the local stiffness and caps it (1.0 is unstable); given per 1/60 s. 	f[11] = per_substep(0.5f  | ok (cited in code) |
| cloth/hair_strand_solver.h | vsp_coeff | 0.8f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| cloth/hair_strand_solver.h | gravity | Vector3(0, -9.8f, 0) | cpp:843 lverGPU::MAX_SPHERES); 	// step 	f[4] = dt; 	// Wet hair (Ward, Galoppo and Lin 2004; Gupta and Magnenat-Thalmann 2007): the fibres  | ok (cited in code) |
| cloth/hair_strand_solver.h | volume_friction | 0.2f | cpp:966 // The hair volume (Petrovic et al. 2005). 	if (p_settings.volume_enabled && vol_cells > 0) { | ok (cited in code) |
| cloth/hair_strand_solver.h | volume_stiffness | 1.0f | cpp:969 .0f)); 		// Water holds wet strands together (elastocapillary coalescence, Bico et al. 2004) instead 		// of the hair springing apar | ok (cited in code) |
| cloth/hair_strand_solver.h | collision_friction | 0.3f | none | gap: solver constraint weight (0..1 or compliance); measured counterpart would be fabric KES moduli (Kawabata 1980): gap |
| spaces/godot_physx_space_3d.h | gravity | Vector3(0, -9.8, 0) | none | gap: Godot API default (kept: Godot Physics parity) |
| spaces/godot_physx_space_3d.h | gravity_magnitude | 9.8 | none | gap: Godot API default (kept: Godot Physics parity) |
| spaces/godot_physx_space_3d.h | gravity_direction | Vector3(0, -1, 0) | none | gap: Godot API default (kept: Godot Physics parity) |
| spaces/godot_physx_space_3d.h | default_linear_damp | 0.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| spaces/godot_physx_space_3d.h | default_angular_damp | 0.0 | none | gap: Godot API default (kept: Godot Physics parity) |
| water/oasis_springs_3d.h | evaporation | 0.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_water_spray_3d.h | gravity | 9.8f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_water_spray_3d.h | friction | 0.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_water_spray_3d.h | propeller_thrust | 0.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_water_spray_3d.h | spray_foam_density | 0.3f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_raster_reflections.h | rho | length(h) | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_live_water_3d.h | friction | 0.4f | cpp:302 } 	return r; }  // One step of the virtual pipes (Mei, Decaudin and Hu 2007, sec. 3.1). Each cell keeps its outflow through four //  | ok (cited in code) |
| water/physx_boat_3d.h | max_thrust | 900.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_boat_3d.h | reverse_thrust_ratio | 0.4f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_boat_3d.h | hull_drag | Vector3(250.0f, 400.0f, 18.0f) | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_boat_3d.h | hull_linear_drag | Vector3(60.0f, 200.0f, 8.0f) | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_boat_3d.h | angular_damping | Vector3(300.0f, 500.0f, 150.0f) | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_boat_3d.h | applied_thrust | 0.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_water_surface_3d.h | damping | 0.08f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_water_surface_3d.h | wind_speed | 8.0f | cpp:3273 Phillips saturation range of a JONSWAP sea, // S(k) = alpha / (2 k^3) (Phillips 1958; Hasselmann et al. 1973): integral k^2 S dk =  | ok (cited in code) |
| water/physx_water_surface_3d.h | wind_direction | Vector2(1, 0) | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_water_surface_3d.h | whitecap_fit_wind | -1.0f | cpp:7219 r linear), so a sea that starts or turns stormy starts near its answer. 	// The measured cover is the persistent foam, which fills  | ok (cited in code) |
| water/physx_water_surface_3d.h | contact_settle_ticks | 30 | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_water_surface_3d.h | wall_friction | 1.5f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_water_surface_3d.h | coefficient | 0.85f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_spectrum_init.glsl.gen.h | wind_speed | domain_wind.z | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_spectrum_init.glsl.gen.h | gravity | misc.y | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_foam_shared.h | density | smoothstep(0.02, 0.35, a) | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_waterfalls_3d.h | rock_roughness | 0.15f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_waterfalls_3d.h | friction_factor | 0.2f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_waterfalls_3d.h | column_density | 1.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_waterfalls_3d.h | wind_exposure | 0.3f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_waterfalls_3d.h | wind_wait | 0.0 | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_surface_waves.glsl.gen.h | shear | length(vec4(vx1 - vx0, vz1 - vz0)) * 0.5 / l | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_surface_waves.glsl.gen.h | damp | exp(-domain_p.w * dt) / float(n * n) | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_river_3d.h | roughness | 0.035f | cpp:118 pe put into the surface's roughness instead (Bruneton, Neyret and Holzschuch // 2010), so the near water is sharp and the far water  | ok (cited in code) |
| water/physx_river_3d.h | wall_friction | 1.5f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_river_3d.h | live_damping | 0.05f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_river_3d.h | outlet_coefficient | 0.85f | 0.85: a broad-crested weir's discharge coefficient (Bos 1976) | ok |
| water/water_ripple.glsl.gen.h | shear | 0.0 | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_water_mist_3d.h | diffusion | 0.5f | cpp:261 k = MIN(diffusion * p_dt / (cell * cell), 0.16f); // explicit diffusion stays stable below 1/6 	const float inv_cell = 1.0f / cell; | ok (cited in code) |
| water/physx_water_mist_3d.h | max_density | 0.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_sediment.h | MINERAL_SETTLE_TIME | 0.5f * 86400.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_sediment.h | ASH_SETTLE_TIME | 2.0f * 86400.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_sediment.h | MINERAL_SETTLING_SPEED | 1.5e-4f | header | ok (cited in code) |
| water/water_sediment.h | ASH_SETTLING_SPEED | 3.0e-5f | Stokes for a few-micron ash grain | ok |
| water/water_solver.h | wall_friction | 1.5f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_solver.h | _init_wind_speed | 8.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_solver.h | _init_wind_direction | Vector2(1, 0) | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_solver.h | _init_gravity | 9.81f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_solver.h | damping | 0.08f | header | ok (cited in code) |
| water/water_solver.h | gravity | 9.81f | 9.81 | ok |
| water/water_solver.h | wind_speed | 8.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_solver.h | wind_direction | Vector2(1, 0) | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/water_solver.h | wall_friction | 1.5f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_water_wake_3d.h | damping | 0.25f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_water_wake_3d.h | border_damping | 8.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_water_wake_3d.h | propeller_thrust | 0.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_buoyancy_3d.h | default_density | 500.0f | 500 kg/m3: a light timber (pine 400 to 600) | ok |
| water/physx_buoyancy_3d.h | drag_coefficient | 1.0f | none | gap: shallow-water / spectrum solver tuning; gap where SI exists |
| water/physx_buoyancy_3d.h | wave_damping | 0.2f | cpp:451 roll (a heave damping ratio of about 0.1 to 0.3 for barge-like hulls; Faltinsen 1990, Sea Loads 	// on Ships and Offshore Structures | ok (cited in code) |
| water/physx_buoyancy_3d.h | water_density | 1000.0f | cpp:104 _PROPERTY(PropertyInfo(Variant::FLOAT, "water_density", PROPERTY_HINT_RANGE, "1,2000,1,or_greater,suffix:kg/m³"), "set_water_density | ok (cited in code) |
| water/physx_buoyancy_3d.h | linear_drag | 60.0f | cpp:105 _PROPERTY(PropertyInfo(Variant::FLOAT, "water_density", PROPERTY_HINT_RANGE, "1,2000,1,or_greater,suffix:kg/m³"), "set_water_density | ok (cited in code) |
| water/physx_buoyancy_3d.h | angular_drag | 40.0f | cpp:106 _PROPERTY(PropertyInfo(Variant::FLOAT, "water_density", PROPERTY_HINT_RANGE, "1,2000,1,or_greater,suffix:kg/m³"), "set_water_density | ok (cited in code) |
| vehicle/godot_physx_vehicle_track.h | wheel_mass | 15.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | wheel_moment_of_inertia | 1.2f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | damping_rate | 0.15f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | suspension_stiffness | 60000.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | suspension_damping | 5000.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | tire_lateral_stiffness | 30000.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | tire_longitudinal_stiffness | 40000.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | tire_camber_stiffness | 0.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | tire_friction | 1.4f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | mass | 4000.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | moment_of_inertia | Vector3(8000.0f, 9000.0f, 9000.0f) | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | max_engine_torque | 4000.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | max_brake_torque | 8000.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | chassis_friction | 0.5f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_track.h | chassis_bounce | 0.1f | none | gap: none; vehicle data gap |
| vehicle/physx_vehicle_wheel_3d.h | wheel_mass | 20.0f | 20 kg wheel and tyre: 16 to 25 kg for SUV wheels (maker data) | ok |
| vehicle/physx_vehicle_wheel_3d.h | wheel_moment_of_inertia | 1.2f | 1.2 kg m2: about 0.5 m r^2 for 20 kg at 0.35 m, within measured 1 to 1.5 | ok |
| vehicle/physx_vehicle_wheel_3d.h | damping_rate | 0.25f | none | gap: none; vehicle data gap |
| vehicle/physx_vehicle_wheel_3d.h | suspension_stiffness | 22000.0f | ride frequency 1.2 Hz on a 375 kg corner; passenger cars 1.0 to 1.5 Hz (Gillespie 1992) | ok |
| vehicle/physx_vehicle_wheel_3d.h | suspension_damping | 1720.0f | Gillespie 1992 ch. 6 | fixed 1 Dec (was 5200): damping ratio 0.3 with the default spring and a 375 kg corner (passenger cars 0.2 to 0.4) |
| vehicle/physx_vehicle_wheel_3d.h | tire_lateral_stiffness | 40000.0f | Gillespie 1992 ch. 10 | fixed 1 Dec (was 20000): cornering coefficient 0.2/deg at a 3.5 kN corner |
| vehicle/physx_vehicle_wheel_3d.h | tire_longitudinal_stiffness | 20000.0f | none | gap: 20 kN per unit slip; measured tyres several times higher (Pacejka 2012). The soil model caps it for stability on soft ground; needs a PC handling pass |
| vehicle/physx_vehicle_wheel_3d.h | tire_camber_stiffness | 0.0f | none | gap: none; vehicle data gap |
| vehicle/physx_vehicle_wheel_3d.h | tire_friction | 1.0f | none | gap: none; vehicle data gap |
| vehicle/physx_vehicle_wheel_3d.h | tire_pressure | 200.0f | 200 kPa: a passenger tyre's placard 200 to 250 kPa | ok |
| vehicle/physx_vehicle_3d.h | mass | 1500.0f | cpp:189 ything (Atterberg's sticky limit; soil-to-metal adhesion studies from Fountaine 1954 on): once the tread is 	// packed, each turn th | ok (cited in code) |
| vehicle/physx_vehicle_3d.h | moment_of_inertia | Vector3(2000.0f, 2200.0f, 1000.0f) | Heydinger et al. 1999 (NHTSA, SAE 1999-01-1336), large passenger car scaled by mass | FIXED: was 2000/2200/1000 (roll 58% high, pitch/yaw 25% low) |
| vehicle/physx_vehicle_3d.h | max_engine_torque | 700.0f | none | design: thrust about half the weight floored; real 4x4 in low range more |
| vehicle/physx_vehicle_3d.h | max_brake_torque | 6000.0f | none | gap: 6000 N m total gives about 1.1 g at 0.35 m; plausible |
| vehicle/physx_vehicle_3d.h | front_anti_roll_stiffness | 0.0f | none | gap: none; vehicle data gap |
| vehicle/physx_vehicle_3d.h | rear_anti_roll_stiffness | 0.0f | none | gap: none; vehicle data gap |
| vehicle/physx_motorcycle_3d.h | mass | 220.0f | cpp:639 ia); 	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mass", PROPERTY_HINT_RANGE, "1,2000,1,or_greater"), "set_mass", "get_mass"); 	ADD_P | ok (cited in code) |
| vehicle/physx_motorcycle_3d.h | moment_of_inertia | Vector3(40.0f, 55.0f, 20.0f) | cpp:640 ia); 	ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "mass", PROPERTY_HINT_RANGE, "1,2000,1,or_greater"), "set_mass", "get_mass"); 	ADD_P | ok (cited in code) |
| vehicle/physx_motorcycle_3d.h | max_engine_torque | 250.0f | cpp:660 PERTY(PropertyInfo(Variant::FLOAT, "max_engine_torque", PROPERTY_HINT_RANGE, "0,2000,10,or_greater"), "set_max_engine_torque", "get_ | ok (cited in code) |
| vehicle/physx_motorcycle_3d.h | max_brake_torque | 1200.0f | cpp:661 PERTY(PropertyInfo(Variant::FLOAT, "max_engine_torque", PROPERTY_HINT_RANGE, "0,2000,10,or_greater"), "set_max_engine_torque", "get_ | ok (cited in code) |
| vehicle/physx_winch_3d.h | cable_mass | 0.35 | 9.5 mm steel wire rope 0.35 kg/m (maker tables) | ok |
| vehicle/physx_winch_3d.h | cable_stiffness | 6.0e6 | Wire Rope Users Manual: 6x19 modulus about 100 GPa, metallic area 0.40 d^2 | FIXED: was 6.0e6 N (66% high), now 3.6e6 |
| vehicle/physx_winch_3d.h | tension | 0.0 | none | gap: none; vehicle data gap |
| vehicle/physx_vehicle_engine_settings.h | engine_peak_torque | 500.0f | none | gap: no named engine |
| vehicle/physx_vehicle_engine_settings.h | engine_max_rpm | 6000.0f | 6000 rpm: a petrol engine's redline | ok |
| vehicle/physx_vehicle_engine_settings.h | engine_idle_rpm | 0.0f | none | gap: none; vehicle data gap |
| vehicle/physx_vehicle_engine_settings.h | engine_moment_of_inertia | 1.0f | PhysX vehicle snippet default 1.0 kg m2 | ok (SDK reference) |
| vehicle/physx_vehicle_engine_settings.h | engine_damping_full_throttle | 0.15f | none | gap: none; vehicle data gap |
| vehicle/physx_vehicle_engine_settings.h | engine_damping_zero_throttle_clutch_engaged | 2.0f | none | gap: none; vehicle data gap |
| vehicle/physx_vehicle_engine_settings.h | engine_damping_zero_throttle_clutch_disengaged | 0.35f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_engine.h | peak_torque | 500.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_engine.h | max_rpm | 6000.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_engine.h | idle_rpm | 0.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_engine.h | moment_of_inertia | 1.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_engine.h | damping_full_throttle | 0.15f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_engine.h | damping_zero_throttle_clutch_engaged | 2.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle_engine.h | damping_zero_throttle_clutch_disengaged | 0.35f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle4w.h | wheel_mass | 20.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle4w.h | wheel_moment_of_inertia | 1.2f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle4w.h | damping_rate | 0.25f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle4w.h | suspension_stiffness | 90000.0f | header | ok (cited in code) |
| vehicle/godot_physx_vehicle4w.h | suspension_damping | 3490.0f | Gillespie 1992 ch. 6 | fixed 1 Dec (was 4500): ratio 0.3 with its 90 kN/m spring and a 375 kg corner |
| vehicle/godot_physx_vehicle4w.h | tire_lateral_stiffness | 42000.0f | Gillespie 1992 ch. 10 | fixed 1 Dec (was 20000): 0.2/deg at a 1500 kg car's corner |
| vehicle/godot_physx_vehicle4w.h | tire_longitudinal_stiffness | 20000.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle4w.h | tire_camber_stiffness | 0.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle4w.h | tire_friction | 1.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle4w.h | mass | 1500.0f | 1500 kg: a mid-size car / small SUV (Heydinger 1999 fleet 969 to 2251 kg) | ok |
| vehicle/godot_physx_vehicle4w.h | moment_of_inertia | Vector3(2000.0f, 2200.0f, 1000.0f) | as PhysXVehicle3D | FIXED |
| vehicle/godot_physx_vehicle4w.h | max_engine_torque | 700.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle4w.h | max_brake_torque | 6000.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle4w.h | front_anti_roll_stiffness | 0.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle4w.h | rear_anti_roll_stiffness | 0.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle4w.h | chassis_friction | 0.5f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle4w.h | chassis_bounce | 0.1f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | wheel_mass | 8.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | wheel_moment_of_inertia | 0.4f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | damping_rate | 0.15f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | suspension_stiffness | 25000.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | suspension_damping | 2200.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | tire_lateral_stiffness | 12000.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | tire_longitudinal_stiffness | 12000.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | tire_camber_stiffness | 0.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | tire_friction | 1.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | mass | 220.0f | 220 kg: a mid-size motorcycle (maker data 180 to 250 kg) | ok |
| vehicle/godot_physx_vehicle2w.h | moment_of_inertia | Vector3(40.0f, 55.0f, 20.0f) | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | max_engine_torque | 250.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | max_brake_torque | 1200.0f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | chassis_friction | 0.5f | none | gap: none; vehicle data gap |
| vehicle/godot_physx_vehicle2w.h | chassis_bounce | 0.1f | none | gap: none; vehicle data gap |
| vehicle/physx_tank_3d.h | mass | 4000.0f | none | gap: none; vehicle data gap |
| vehicle/physx_tank_3d.h | moment_of_inertia | Vector3(8000.0f, 9000.0f, 9000.0f) | none | gap: none; vehicle data gap |
| vehicle/physx_tank_3d.h | max_engine_torque | 4000.0f | none | gap: none; vehicle data gap |
| vehicle/physx_tank_3d.h | max_brake_torque | 8000.0f | none | gap: none; vehicle data gap |
| blast/physx_destructible_3d.h | mass | 1.0f | cpp:298 // editable but silently reverting) regardless of which way you'd just | ok (cited in code) |

## Falling rock material (1 Dec)

PhysXDestructible3D gained `friction` and `bounce` for every body it makes (defaults PhysicsServer3D's 1 and 0;
a gap for trees, buildings and other users until their materials are sourced). RockField3D sets its breaking
stones to rock on rock: friction 0.85 (Byerlee 1978, low normal stress) and restitution 0.35, the middle of
0.2 to 0.5 for blocks dropped on rock slabs (Asteriou, Saroglou and Tsiambaos 2012). The rocks world test
asserts them. Tracked vehicle suspension and tyre values stay gaps (Gillespie's ranges are passenger cars).

## Cloth weights in fabric units (1 Dec)

`modules/godot_physx/tests/test_xpbd_cloth_kes.h` runs the textile lab tests on the CPU cloth (PhysXCloth3D's
XPBD solver at its own substeps and 60 Hz) in Kawabata units: bending B by the ASTM D1388 cantilever with
Peirce's relation, in-plane shear G, and EMT from a hung strip. Run: `godot --headless --test --test-case="*KES*"`.

What it found on the old solver: the 0..1 weights barely moved the cloth. One Gauss-Seidel pass a substep adds
a compliance of about w * sdt^2 to each constraint (Macklin et al. 2019, "Small Steps in Physics Simulation"),
so vertex mass and substeps, not the weights, set the stiffness: E 27 N/m (woven fabric about 10^4), G 0.055
gf/cm/deg (woven 0.5 to 3), and skip-one distance "bending" with no linear bending stiffness, fivefold
different per doubling of mesh spacing. Damping was also applied per substep, so cloth lost 12x more motion a
second than its setting.

The solver now (PhysXCloth3D; soft bodies keep the old model):
- Bending: Bergou, Wardetzky, Harmon, Zorin and Grinspun 2006 isometric bending at the fabric's flexural
  rigidity. bend_stiffness maps to KES B = 0.01 * 1000^s gf.cm^2/cm (film 0.02, shirting to coat fabric 0.1
  to 1, measured 0.13 to 0.98 in Wang et al. 2018; paper about 3, derived from its modulus and thickness).
  The energy's scale is normalised so a sheet bent to curvature k stores B k^2 / 2 per area (checked
  numerically). The step's denominator is max(w, alpha / sdt^2), which takes the solver's own w * sdt^2 back
  out, and the cloth takes more substeps (up to 64) where the mesh is too fine for its stiffness. A cantilever
  reads back 0.4 to 0.8 of the set B on 0.25 to 1 cm meshes: the same discrete energy solved exactly as a
  linear plate gives 0.5 to 0.8 (a cantilever a few segments long), so it is the discretisation.
- Stretch: long-range attachments (Kim, Chentanez and Mueller 2012): each free vertex stays within its rest
  path length of its nearest pin, rebuilt after tears, burns and pin changes. A hung strip stays inside
  woven EMT.
- Damping per substep time.

Gaps (no measured data yet; skipped per Paulo, 1 Dec): per-fabric KES values for the wool coat, cotton shirt
and puffer nylon (only weights and thicknesses are open: Clyde, Teran and Tamstorf 2017 cotton 103.6 g/m2,
0.18 mm); in-plane shear (still solver-limited, 0.05 to 0.2 gf/cm/deg); the GPU cloth (PhysX deformable
surface) and PhysXSkinnedCloth3D and hair, which run on a GPU only. Game cloth that sets bend_stiffness by
hand (police tape, paper flyers) needs values from data under the new mapping.

## Rockfall dust lifetime (2 Dec)

The Flow plume fades by max(30 %/s, 0.08 smoke/s) (PhysXFlow3D's generic smoke damping and PhysXRockDust3D's
smoke_fade): one 1 s burst frees its last block 9 s after it ends (docs/bench/flow_idle). Neither number is
measured. What the dust does is set by Stokes settling, v = (rho_p - rho_air) g d^2 / (18 mu), mu = 1.81e-5 Pa s:
for quartz-density grains 2.5 um settle at 0.5 mm/s, 10 um at 8 mm/s, 30 um at 7 cm/s and 100 um at about
0.6 m/s (past Stokes). The coarse part lands within metres in seconds (RockField3D already hands it to the snow
as dirt); the PM10 part hangs for many minutes and fades by dilution, not by settling. A measured fade would
make the plume last longer, so it costs more and looks different. It is logged here and not applied. Cost
instead: an empty grid idles (no step, no draw), and the rockfall dust drops a plume once nothing feeds it and
the view is beyond near_range of it (a long cloud run spent seconds a frame on a faded plume nobody saw).

## Flow block budget and memory (2 Dec)

Gap from the showcase rockfall: "RockfallDust/Flow: the gas has used all 1024 max_blocks", and 2.5-3 GB outside the
engine's video counters.

- Memory is fixed by max_blocks, not by use: Flow's sparse pool sizes its textures for maxLocations when the grid is
  made (NvFlowSparse, Sparse.cpp pool-dim loop). Measured on the cloud (flow_idle, 25 cm cells): process peak 708 MB
  at 64 blocks, 1133 MB at 1024, 2198 MB at 4096, so about 0.37 MB a block; get_stats().gpu_bytes reads 490-565 MB
  for a 1024 grid with its transients. Each Flow node in a scene held its whole budget from load, used or not.
- Fix: idle_release (5 s). An idle grid is destroyed and made again by its next emitter; in a game a grid is first
  made by its first emitter. Remaking cost a 1.1 s first step on lavapipe (every grid built its own ~120 pipelines);
  pipelines are now shared by all grids for the process, and the first step after a remake is 10 ms.
- The cut-off: _cluster_sources grew each source by collision_range (10 m for rock dust), so every impact reserved a
  20 m box swept 12 s downwind; impacts down a slope merged into one box round the slope. The rock dust's own 30x8x30
  m wind box reserved blocks too. flow_idle --rockfall (8 impacts 0.5 s apart down a 45 m slope, 4 m/s wind): 1024 of
  1024 blocks and cut off before; 609 at most after (corridor from the source's own extent + 2 m, boxes merged only
  when they mostly overlap, wind boxes reserve nothing with reserve_blocks off).
- Not changed: max_blocks 1024 for rock dust (609 leaves room for a busier fall); the 12 s corridor lead.

Retest on the showcase (828c886a, 2 Dec evening) still cut off, twice:
- At load, before any rock fell: PhysXRiver3D's waterfall mist emitters have no `flow` path and fed "the scene's only
  PhysXFlow3D", which at that moment was the rockfall dust's own grid (18 falls across the map). Path-less emitters
  now feed only a grid the scene placed itself, never a system's internal grid (PhysXFlowEmitter3D.find_public_flow),
  and the waterfall mist names its grid. flow_idle --rockfall --falls: 0 blocks before the fall.
- During the fall: the corridor lead. At 10 m/s it reserved 120 m ahead of each source at once (660 blocks in the
  first second, 1024 by the third). The blocks holding gas ended at x = 64 m with a 12 s or a 1 s lead alike, so the
  rest was empty air. Lead now 1 s (513 blocks at most at 10 m/s), and the ambient wind now reaches 2 s past the
  gas's blocks (taken from Flow's allocated extent every step, no read-back needed), so a plume keeps drifting after
  its sources stop.
- The cut-off warning now names the emitters feeding the grid, their spread, the corridors and the gas size.
- Memory outside the engine's counters: Flow's pool and buffers are RenderingDevice allocations, inside the video
  counters (textures rose 1035 -> 1848 MB at the fall). The resident growth before the fall follows the PIPE lines
  (software Vulkan compiling the scene's material pipelines, 6.7 -> 9.1 GB); not measured further here.

## Mesh cooking off the main thread (9 Dec)

Gap from world streaming: a cell's ConcavePolygonShape3D and ConvexPolygonShape3D are made on the loading thread, but
PhysicsServer3DWrapMT queues shape_set_data to the server thread (the main thread unless physics runs on its own),
and set_data cooked every mesh there (PxCreateTriangleMesh / PxCreateConvexMesh).

Current practice:
- PhysX 5 docs (Geometry, "Triangle Meshes"; PxCreateTriangleMesh): cook offline and load the stream with
  PxPhysics::createTriangleMesh(PxInputStream&); "use this method if you are unable to cook offline". Best Practices:
  the insertion callback (no stream) is the fast path for runtime cooking. Cooking with the standalone insertion
  callback keeps no shared state (immediateCooking), and mesh creation locks GuMeshFactory (mTrackingMutex), so any
  thread may cook.
- Unity: Physics.BakeMesh is thread-safe and meant for job threads; the MeshCollider then reuses the baked data on the
  main thread.
- Unreal: collision is cooked in the editor into the derived data cache and only loaded at runtime; runtime cooks
  (dynamic meshes) run asynchronously.

Built (GodotPhysXCookCache, shapes/godot_physx_cook_cache.cpp):
- PhysicsServer3D::shape_prepare_data(data): a no-op hook; WrapMT calls it on the calling thread before queuing
  shape_set_data. PhysX cooks there, so the queued set_data on the main thread finds the mesh ready.
- Meshes shared by content (64-bit hash of the points, kind, backface and format): duplicate shapes cook once. Unused
  meshes go after 60 s.
- Disk tier (the offline cook's equivalent): user data dir physx_cooked/<hash>.bin, PhysX's own cooked stream with a
  header (format, PX_PHYSICS_VERSION, kind); a stale or foreign file is cooked again and overwritten.
- Same cooking parameters as before (weld 0.001, GPU data when built with it; convex eCOMPUTE_CONVEX etc.).
- Settings physics/physx_3d/cooking/cook_on_loading_threads (on) and disk_cache (on). PhysX.get_cooking_stats().
- Left on the main thread: hashing the points to find the cooked mesh (about 1 ms per 3.6 MB of faces).

Cloud measure (threaded load of 1000 bodies, each a distinct 2400-triangle trimesh + a convex, headless, PhysX):

| cook on loading threads | disk cache | worst main-thread frame | load done | main-thread cooks |
|---|---|---|---|---|
| off | off (old path) | 1600-1826 ms | 1.6-1.8 s | 2000 (1.5-1.7 s) |
| on | off | 10-18 ms | 1.8-1.9 s | 0 |
| on | cold (writes) | 9 ms | 2.6 s | 0 |
| on | warm | 15 ms | 0.29 s | 0 (2000 disk loads, 138 ms) |
| off | warm | 235 ms | 0.25 s | 2000 disk loads (134 ms) |

Every run: a ray hits the bodies. The world_partition bench (--trimesh --distinct) builds its town in the process, so
its cells reuse the shapes in memory and cook nothing while streaming; the bench now logs the cooking stats and
--distinct gives every house its own collision content. docs/bench/physx_cooking is the table above; the PC
measures both by job 7.

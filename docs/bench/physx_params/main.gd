extends Node3D
# The PhysX module's physical defaults against the measured data they come from (docs/ideas/physx-parameters.md).
# Each check names its source; a default changed without its data fails here.
#   godot --headless --path docs/bench/physx_params

var fails := 0


func _check(what: String, ok: bool, detail: String) -> void:
	print("%s %s (%s)" % ["PASS" if ok else "FAIL", what, detail])
	if not ok:
		fails += 1


func _make(cls: String) -> Object:
	if not ClassDB.class_exists(cls):
		print("SKIP %s (not in this build)" % cls)
		return null
	return ClassDB.instantiate(cls)


func _ready() -> void:
	var car := _make("PhysXVehicle3D")
	if car:
		# NHTSA's measured large passenger car (Heydinger et al. 1999, SAE 1999-01-1336): 1403 kg, roll 632, pitch
		# 2750, yaw 2893 kg m2; across that fleet pitch and yaw are 4.2 to 6.0 times roll.
		var m: float = car.get("mass")
		var moi: Vector3 = car.get("moment_of_inertia")
		var k := m / 1403.0
		var ref := Vector3(2750.0, 2893.0, 632.0) * k
		var err := maxf(maxf(absf(moi.x / ref.x - 1.0), absf(moi.y / ref.y - 1.0)), absf(moi.z / ref.z - 1.0))
		_check("car inertia: NHTSA's measured car scaled by mass", err < 0.1, "pitch %.0f, yaw %.0f, roll %.0f kg m2 at %.0f kg; measured %.0f, %.0f, %.0f" % [moi.x, moi.y, moi.z, m, ref.x, ref.y, ref.z])
		_check("car inertia: pitch and yaw 4.2 to 6 times roll (Heydinger 1999)", moi.x / moi.z > 4.15 and moi.x / moi.z < 5.7 and moi.y / moi.z > 4.38 and moi.y / moi.z < 6.0, "%.2f, %.2f" % [moi.x / moi.z, moi.y / moi.z])
		car.free()
	var g := _make("PhysXGranular3D")
	if g:
		_check("granular: dry loose sand's bulk density (Das: 14.5 kN/m3 dry)", absf(float(g.get("density")) - 1480.0) < 30.0, "%.0f kg/m3" % g.get("density"))
		g.free()
	var b := _make("PhysXBurnable3D")
	if b:
		_check("burnable: wood's piloted ignition about 350 C (Babrauskas 2003)", absf(float(b.get("ignition_temperature")) - 350.0) < 25.0, "%.0f C" % b.get("ignition_temperature"))
		b.free()
	var w := _make("PhysXWinch3D")
	if w:
		# 9.5 mm 6x19 steel wire rope: about 0.35 kg/m; EA with E about 100 GPa on a metallic area of 0.40 d^2 (Wire
		# Rope Users Manual): 3.6e6 N.
		_check("winch: 9.5 mm steel wire rope's mass", absf(float(w.get("cable_mass")) - 0.35) < 0.05, "%.2f kg/m" % w.get("cable_mass"))
		_check("winch: its axial stiffness EA", absf(float(w.get("cable_stiffness")) / 3.6e6 - 1.0) < 0.15, "%.2f MN" % (float(w.get("cable_stiffness")) / 1e6))
		w.free()
	var d := _make("PhysXDebrisSurge3D")
	if d:
		_check("debris: boulders at granite / quartz density", absf(float(d.get("boulder_density")) - 2650.0) < 50.0, "%.0f kg/m3" % d.get("boulder_density"))
		d.free()
	for cls in ["PhysXCloth3D", "PhysXSkinnedCloth3D"]:
		var c := _make(cls)
		if c:
			var prop := "density" if cls == "PhysXCloth3D" else "fabric_density"
			# Fabric weights: shirting 0.1 to 0.15 kg/m2, denim 0.35 to 0.45, coat wool up to 0.5.
			_check("%s: a woven fabric's weight" % cls, float(c.get(prop)) >= 0.1 and float(c.get(prop)) <= 0.5, "%.2f kg/m2" % c.get(prop))
			c.free()
	var wheel := _make("PhysXVehicleWheel3D")
	if wheel:
		# Passenger car suspension damping ratio 0.2 to 0.4 and cornering coefficient about 0.2 per degree of slip
		# (Gillespie 1992, Fundamentals of Vehicle Dynamics, ch. 6 and 10), on a 375 kg corner.
		var corner := 375.0
		var zeta := float(wheel.get("suspension_damping")) / (2.0 * sqrt(float(wheel.get("suspension_stiffness")) * corner))
		_check("wheel: suspension damping ratio 0.2 to 0.4", zeta >= 0.2 and zeta <= 0.4, "%.2f" % zeta)
		var cc := float(wheel.get("tire_lateral_stiffness")) / (corner * 9.81) * PI / 180.0
		_check("wheel: cornering coefficient 0.16 to 0.24 per degree", cc >= 0.16 and cc <= 0.24, "%.3f /deg (%.0f N/rad)" % [cc, wheel.get("tire_lateral_stiffness")])
		wheel.free()
	var rocks := _make("RockField3D")
	if rocks and ClassDB.class_exists("PhysXDestructible3D"):
		var bd: Object = ClassDB.instantiate("PhysXDestructible3D")
		_check("destructible: friction and bounce settable (defaults 1, 0)", bd.has_method("set_friction") and absf(float(bd.get("friction")) - 1.0) < 1e-4 and absf(float(bd.get("bounce"))) < 1e-4, "%.2f, %.2f" % [bd.get("friction"), bd.get("bounce")])
		bd.free()
	if rocks:
		rocks.free()
	var fdust := _make("PhysXGroundDust3D")
	if fdust:
		# 0 = measured: the Flow plume's smoke from the lifted mass and the AP-42 size split's mass extinction.
		_check("Flow ground dust: smoke from measured dust (smoke_per_kg 0)", is_zero_approx(float(fdust.get("smoke_per_kg"))), "%.2f" % fdust.get("smoke_per_kg"))
		fdust.free()
	var gdust := _make("GroundDust3D")
	if gdust:
		# Geometric optics (Q = 2) over AP-42 13.2.2's unpaved-road PM2.5 / PM10 / PM30 split: about 139 m2/kg.
		var k: float = gdust.get_mass_extinction()
		_check("ground dust: mass extinction of AP-42's size split", absf(k / 139.0 - 1.0) < 0.05, "%.1f m2/kg" % k)
		gdust.free()
	print("RESULT: %d failed" % fails)
	get_tree().quit(1 if fails > 0 else 0)

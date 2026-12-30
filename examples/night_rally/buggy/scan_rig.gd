@tool
class_name ScannedBuggyRig
extends Node3D
## Moves the scanned suspension of the off-road buggy with its PhysXVehicleWheel3D wheels.
## Front: double wishbones. Each A-arm turns about its inner pivot axis so its ball joint follows the
## wheel's travel; the upright hangs from both ball joints and steers about them (kingpin axis); the tie
## rod keeps its length by sliding its inner end along the rack. Rear: trailing arm turning about its
## front pivot, with two camber links and a half shaft that follow the hub carrier.
## Coilovers: the end pieces stay rigid on their mounts, the spring section between them compresses.
## The wheel mesh hangs from the upright / trailing arm (not from the PhysX wheel node), so every joint
## stays closed; the wheel visual can sit a few mm from the physics hub at full travel.
##
## All points are in the vehicle's local frame (X left, Y up, Z forward), captured from the scan.

@export var rig: Dictionary = {}
## Wheel node per corner (fl, fr, rl, rr), relative to the vehicle.
@export var wheel_paths: Dictionary = {"fl": NodePath("../WheelFL"), "fr": NodePath("../WheelFR"), "rl": NodePath("../WheelRL"), "rr": NodePath("../WheelRR")}
## Test pose without physics: travel per corner in metres (+ = bump) and steer in radians.
@export var preview_travel: Vector4 = Vector4.ZERO
@export var preview_steer: float = 0.0
@export var preview: bool = false

var _rest := {}

func _ready() -> void:
	for c in wheel_paths:
		var w := get_node_or_null(wheel_paths[c]) as Node3D
		if w:
			_rest[c] = w.transform

static func _v(a) -> Vector3:
	return Vector3(a[0], a[1], a[2])

static func _about(p: Vector3, k: Vector3, ang: float) -> Transform3D:
	var b := Basis(k.normalized(), ang)
	return Transform3D(b, p - b * p)

static func _arc(d0: Vector3, d1: Vector3) -> Basis:
	var a := d0.normalized()
	var b := d1.normalized()
	var ax := a.cross(b)
	var s := ax.length()
	if s < 1e-7:
		return Basis()
	return Basis(ax / s, atan2(s, a.dot(b)))

# Scale by s along unit axis u only: I + (s - 1) u u^T.
static func _stretch(u: Vector3, s: float) -> Basis:
	var k := s - 1.0
	return Basis(Vector3(1, 0, 0) + u * (k * u.x), Vector3(0, 1, 0) + u * (k * u.y), Vector3(0, 0, 1) + u * (k * u.z))

# Rod from fixed end p (rest other end q0) to moved end q1: turn and stretch along its own axis.
static func _rod(p: Vector3, q0: Vector3, q1: Vector3) -> Transform3D:
	var d0 := q0 - p
	var d1 := q1 - p
	var s := d1.length() / maxf(d0.length(), 1e-6)
	var b := _arc(d0, d1) * _stretch(d0.normalized(), s)
	return Transform3D(b, p - b * p)

# Angle about axis (p,k) that brings point q to height ty; the root nearest zero.
static func _angle_for_height(p: Vector3, k: Vector3, q: Vector3, ty: float) -> float:
	k = k.normalized()
	var v := q - p
	var vpar := k * k.dot(v)
	var vperp := v - vpar
	var w := k.cross(vperp)
	var A := vperp.y
	var B := w.y
	var R := sqrt(A * A + B * B)
	if R < 1e-6:
		return 0.0
	var D := clampf(ty - p.y - vpar.y, -R, R)
	var phi := atan2(B, A)
	var c := acos(D / R)
	var t1 := wrapf(phi + c, -PI, PI)
	var t2 := wrapf(phi - c, -PI, PI)
	return t1 if absf(t1) < absf(t2) else t2

func _place(n: String, t: Transform3D) -> void:
	var m := get_node_or_null(n) as Node3D
	if m:
		m.transform = t

func _coil(nd: Dictionary, top: Vector3, bot0: Vector3, bot1: Vector3, split: Array, pre := "coil_") -> void:
	var d0 := top - bot0
	var d1 := top - bot1
	var L0 := d0.length()
	var L1 := d1.length()
	var r := _arc(d0, d1)
	_place(nd[pre + "bot"], Transform3D(r, bot1 - r * bot0))
	_place(nd[pre + "top"], Transform3D(r, top - r * top))
	if nd.has(pre + "mid"):
		var t0: float = split[0]
		var t1: float = split[1]
		var a0 := bot0 + d0.normalized() * L0 * t0
		var a1 := bot1 + d1.normalized() * L0 * t0
		var s := (L1 - L0 * t0 - L0 * (1.0 - t1)) / maxf(L0 * (t1 - t0), 1e-6)
		var b := r * _stretch(d0.normalized(), s)
		_place(nd[pre + "mid"], Transform3D(b, a1 - b * a0))

func _wheel_state(c: String) -> Vector3:
	# x: travel (m, + = bump), y: steer (rad, + = left), z: spin (rad)
	if preview or Engine.is_editor_hint():
		var i: int = ["fl", "fr", "rl", "rr"].find(c)
		return Vector3(preview_travel[i], preview_steer if c.begins_with("f") else 0.0, 0.0)
	var w := get_node_or_null(wheel_paths.get(c, NodePath())) as Node3D
	if w == null or not _rest.has(c):
		return Vector3.ZERO
	var t: Transform3D = w.transform
	var a := t.basis.x
	var steer := atan2(-a.z, a.x)
	var b := Basis(Vector3.UP, -steer) * t.basis
	var spin := atan2(b.y.z, b.y.y)
	return Vector3(t.origin.y - _rest[c].origin.y, steer, spin)

func _process(_dt: float) -> void:
	if rig.is_empty():
		return
	var corners: Dictionary = rig["corners"]
	for c in corners:
		var C: Dictionary = corners[c]
		var nd: Dictionary = C["nodes"]
		var P: Dictionary = C["pts"]
		var st := _wheel_state(c)
		var dy := st.x
		var W := _v(P["W"])
		var axle := Vector3(1, 0, 0)
		var hub_t: Transform3D
		if C["kind"] == "front":
			var LIF := _v(P["LIF"]); var LIR := _v(P["LIR"]); var LBJ := _v(P["LBJ"])
			var UIF := _v(P["UIF"]); var UIR := _v(P["UIR"]); var UBJ := _v(P["UBJ"])
			var la := _about(LIF, LIR - LIF, _angle_for_height(LIF, LIR - LIF, LBJ, LBJ.y + dy))
			var ua := _about(UIF, UIR - UIF, _angle_for_height(UIF, UIR - UIF, UBJ, UBJ.y + dy))
			_place(nd["larm"], la)
			_place(nd["uarm"], ua)
			var L1 := la * LBJ
			var U1 := ua * UBJ
			var r1 := _arc(UBJ - LBJ, U1 - L1)
			var kp := (U1 - L1).normalized()
			var b := Basis(kp, st.y) * r1
			var kn := Transform3D(b, L1 - b * LBJ)
			_place(nd["knuckle"], kn)
			# Tie rod: outer end on the upright, inner end slides along the rack (X) to keep its length.
			var TI := _v(P["TI"]); var TO := _v(P["TO"])
			var TO1 := kn * TO
			var L := (TO - TI).length()
			var d := TO1 - TI
			var disc := L * L - (d.y * d.y + d.z * d.z)
			var s := 0.0
			if disc > 0.0:
				var s1 := d.x - sqrt(disc)
				var s2 := d.x + sqrt(disc)
				s = s1 if absf(s1) < absf(s2) else s2
			var TI1 := TI + Vector3(s, 0, 0)
			var rod := _rod(TI, TO, TO1 - Vector3(s, 0, 0))
			_place(nd["tierod"], Transform3D(Basis(), Vector3(s, 0, 0)) * rod)
			_coil(nd, _v(P["CT"]), _v(P["CB"]), la * _v(P["CB"]), C["coil_split"])
			hub_t = kn
		else:
			var TAP := _v(P["TAP"])
			var ta := _about(TAP, axle, _angle_for_height(TAP, axle, W, W.y + dy))
			_place(nd["tarm"], ta)
			_place(nd["linku"], _rod(_v(P["LUI"]), _v(P["LUO"]), ta * _v(P["LUO"])))
			_place(nd["linkl"], _rod(_v(P["LLI"]), _v(P["LLO"]), ta * _v(P["LLO"])))
			_place(nd["shaft"], _rod(_v(P["HSI"]), _v(P["HSO"]), ta * _v(P["HSO"])))
			_coil(nd, _v(P["CT"]), _v(P["CB"]), ta * _v(P["CB"]), C["coil_split"])
			_coil(nd, _v(P["BT"]), _v(P["BB"]), ta * _v(P["BB"]), [], "shock_")
			hub_t = ta
		_place(nd["wheel"], hub_t * _about(W, axle, st.z))

class_name TyreSplash
extends Node3D
## The sheet of water each wheel throws at a ford: the side wave of Weir, Strange and Heffley (1978), as much of it as the
## tyre pushes aside. The mist it leaves lights up in the lamps.

@export var buggy: PhysXVehicle3D
@export var stream: PhysXLiveWater3D
@export var wheels: Array[PhysXVehicleWheel3D] = []
@export var sheets: Array[GPUParticles3D] = []
@export var mist: FogVolume
## Cubic metres of water a second that a wheel moves for its sheet to be at its thickest.
@export var full_flow := 0.5
## How fast the sheet leaves, as shares of the wheel's speed.
@export var least_speed := 0.35
@export var most_speed := 0.8
@export var mist_density := 0.14

var _thrown := 0.0
var _mist := 0.0


## Cubic metres thrown so far.
func get_thrown_volume() -> float:
	return _thrown


func _ready() -> void:
	top_level = true
	for sheet in sheets:
		sheet.process_material = sheet.process_material.duplicate()


func _physics_process(delta: float) -> void:
	var speed := absf(buggy.get_forward_speed())
	var most := 0.0
	for i in wheels.size():
		var wheel := wheels[i]
		var foot := wheel.global_position - Vector3.UP * wheel.radius
		var depth := clampf(stream.sample_height(foot) - foot.y, 0.0, wheel.radius * 2.0) if stream.sample_depth(foot) > 0.02 else 0.0
		# The rear wheels run in the front ones' wake.
		var flow := depth * wheel.half_width * 2.0 * speed * (1.0 if i < 2 else 0.5)
		var sheet := sheets[i]
		sheet.emitting = flow > 0.02 and speed > 1.5
		if sheet.emitting:
			_thrown += flow * delta
			most = maxf(most, flow)
			sheet.global_transform = Transform3D(Basis(Vector3.UP, buggy.global_rotation.y), foot + Vector3.UP * depth)
			sheet.amount_ratio = clampf(flow / full_flow, 0.1, 1.0)
			var process: ParticleProcessMaterial = sheet.process_material
			process.initial_velocity_min = speed * least_speed
			process.initial_velocity_max = speed * most_speed
	_mist = lerpf(_mist, clampf(most / full_flow, 0.0, 1.0), 1.0 - exp(-delta * (6.0 if most > 0.0 else 0.8)))
	mist.visible = _mist > 0.01
	(mist.material as FogMaterial).density = _mist * mist_density
	mist.global_position = buggy.global_position + Vector3.UP * 0.8

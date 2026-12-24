class_name BuggySuspension
extends Node3D
## Draws the arms, rods and springs between the frame and the wheels: double wishbones in front, trailing arms with two
## links behind. One end of each is on the frame, the other rides on the hub.

@export var rods: MultiMeshInstance3D
@export var springs: MultiMeshInstance3D
@export var wheels: Array[PhysXVehicleWheel3D] = []

## Left side: the end on the frame, the end on the hub, both with the car at rest, and the thickness.
const FRONT := [
	[Vector3(0.3, 0.413, 0.955), Vector3(0.61, 0.264, 1.17), 0.016], [Vector3(0.3, 0.413, 1.25), Vector3(0.61, 0.264, 1.17), 0.016],
	[Vector3(0.31, 0.556, 1.11), Vector3(0.58, 0.498, 1.158), 0.013], [Vector3(0.31, 0.556, 1.255), Vector3(0.58, 0.498, 1.158), 0.013],
	[Vector3(0.3, 0.478, 1.052), Vector3(0.61, 0.405, 1.055), 0.01], [Vector3(0.61, 0.25, 1.175), Vector3(0.6, 0.51, 1.165), 0.03],
]
const REAR := [
	[Vector3(0.5, 0.437, -0.43), Vector3(0.62, 0.42, -1.135), 0.034], [Vector3(0.2, 0.65, -1.3), Vector3(0.675, 0.506, -1.28), 0.013],
	[Vector3(0.24, 0.44, -1.3), Vector3(0.665, 0.337, -1.276), 0.013], [Vector3(0.27, 0.53, -1.13), Vector3(0.6, 0.43, -1.13), 0.02],
	[Vector3(0.56, 0.937, -0.754), Vector3(0.59, 0.505, -0.88), 0.02], [Vector3(0.6, 0.42, -1.135), Vector3(0.76, 0.42, -1.135), 0.05],
]
const FRONT_SPRING := [Vector3(0.3927, 0.7198, 1.175), Vector3(0.517, 0.348, 1.175)]
const REAR_SPRING := [Vector3(0.5746, 0.9813, -0.8901), Vector3(0.58, 0.505, -0.997)]

var _rest: Array[Vector3] = []


func _ready() -> void:
	for wheel in wheels:
		_rest.append(wheel.position)
	rods.multimesh.instance_count = wheels.size() * FRONT.size()
	springs.multimesh.instance_count = wheels.size()


func _process(_delta: float) -> void:
	var car := (wheels[0].get_parent() as Node3D).get_global_transform_interpolated().affine_inverse()
	for w in wheels.size():
		var hub := car * wheels[w].get_global_transform_interpolated()
		# Without the wheel's own turning: only how far it has moved and steered.
		var steered := Basis(Vector3.UP, atan2(-hub.basis.x.z, hub.basis.x.x))
		var side := signf(_rest[w].x)
		var in_front := _rest[w].z > 0.0
		var links: Array = FRONT if in_front else REAR
		for k in links.size():
			var to := hub.origin + steered * (_mirror(links[k][1], side) - _rest[w])
			# The last one is the upright, on the hub at both ends.
			var from := _mirror(links[k][0], side)
			if k == links.size() - 1:
				from = hub.origin + steered * (from - _rest[w])
			rods.multimesh.set_instance_transform(w * links.size() + k, _between(from, to, links[k][2]))
		var spring: Array = FRONT_SPRING if in_front else REAR_SPRING
		springs.multimesh.set_instance_transform(w, _between(_mirror(spring[0], side), hub.origin + _mirror(spring[1], side) - _rest[w], 1.0))


func _mirror(p: Vector3, side: float) -> Vector3:
	return Vector3(p.x * side, p.y, p.z)


## A thing one metre long along Y and one thick, laid from one point to the other.
func _between(from: Vector3, to: Vector3, thick: float) -> Transform3D:
	var along := to - from
	var turned := Basis(Quaternion(Vector3.UP, along.normalized()))
	return Transform3D(turned.scaled_local(Vector3(thick, along.length(), thick)), (from + to) * 0.5)

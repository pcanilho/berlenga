extends PhysXCloth3D
## A sail lashed along its yard and at its two lower corners. The crew keep the yards square to the breeze, so the wind
## always fills it from astern.

@export var breeze := 7.0

var _blowing := Vector3.ZERO


func _init() -> void:
	# The lashings must be known before the cloth is built.
	if source_mesh is SailMesh:
		pinned_vertices = (source_mesh as SailMesh).lashed()


func _physics_process(_delta: float) -> void:
	var ship := get_parent_node_3d()
	var blow := ship.global_basis.z * breeze
	if blow.distance_to(_blowing) > 0.8: # setting it makes the cloth wait for its solver, so only when it has turned
		_blowing = blow
		wind = blow

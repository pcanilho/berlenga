class_name StoneTower
extends PhysXDestructible3D
## A stone tower that Blast cuts into pieces. Cannonballs call hit().

signal broke

static var _pieces: PhysXBlastAsset


## Cutting takes a moment, so main.gd asks for the pieces while the harbour loads. Every tower shares them.
static func pieces() -> PhysXBlastAsset:
	if _pieces == null:
		var tower := CylinderMesh.new()
		tower.top_radius = 1.6
		tower.bottom_radius = 1.9
		tower.height = 9.0
		tower.radial_segments = 20
		tower.rings = 0
		_pieces = PhysXBlastAuthoring.new().fracture_mesh(tower, 46, 5, 0)
	return _pieces


func _init() -> void:
	blast_asset = pieces()


func hit(at: Vector3, damage: float, full_radius: float, reach: float) -> void:
	if apply_radial_damage(at, damage, full_radius, reach) > 0:
		broke.emit()

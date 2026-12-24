# Levels of detail picked per MultiMesh copy on the GPU: 4096 stones 1 m wide, as copies of a mesh built that size
# (--built), or as copies a tenth the size of a 10 m mesh whose lod_record_scale says so (RockField3D's way, --scaled).
# The same stones in the same places, so both must draw the same triangles. BERLENGA_MM_CULL_STATS=1 prints them
# (MM_CULL_VIEW); tools/precheck.sh compares the two launches (tools/copy_levels.py).
extends Node3D

func _ready() -> void:
	var built := "--built" in OS.get_cmdline_user_args()
	var size := 0.5 if built else 5.0
	var sphere := SphereMesh.new()
	sphere.radius = size
	sphere.height = size * 2.0
	sphere.radial_segments = 64
	sphere.rings = 32
	var importer := ImporterMesh.new()
	importer.add_surface(Mesh.PRIMITIVE_TRIANGLES, sphere.get_mesh_arrays())
	importer.generate_lods(25.0, 60.0, [])
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = importer.get_mesh()
	mm.instance_count = 4096
	for i in mm.instance_count:
		mm.set_instance_transform(i, Transform3D(Basis.from_scale(Vector3.ONE * (0.5 / size)), Vector3((i % 32 - 15.5) * 1.5, 0.5, -(i / 32) * 1.5)))
	var stones := MultiMeshInstance3D.new()
	stones.multimesh = mm
	stones.lod_record_scale = 0.5 / size
	add_child(stones)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 40, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1.6, 3)
	cam.rotation_degrees = Vector3(-10, 0, 0)
	add_child(cam)
	for i in 130: # the counts print every 60 frames
		await get_tree().process_frame
	print("COPY_LEVELS done, %s" % ("built" if built else "scaled"))
	get_tree().quit()

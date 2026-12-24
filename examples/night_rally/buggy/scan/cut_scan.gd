extends SceneTree
## Cuts the downloaded "Off Road Buggy" into a body, wheels and suspension that move, light enough for a phone.
##
## Put the glTF zip from Sketchfab in this folder, then from the example's folder:
##   berlenga --headless --path . -s buggy/scan/cut_scan.gd
##
## The download is one sheet of 1.8 million triangles without colours. parts.json says which part each triangle
## belongs to, how the parts are painted, and where the joints are.

const HERE := "res://buggy/scan/"
## Triangles to keep. Every other part gets 1,200.
const KEEP := {"body": 90000, "wheel": 11000, "tarm": 5000, "knuckle": 4000}
## The windscreen's sheet leans back: z = 0.6 at y = 1.06, and 0.784 less for each metre up.
const SCREEN_NORMAL := Vector3(0.0, 0.617, 0.787)

var parts: Dictionary
var palette := PackedColorArray()
var points: Array[PackedVector3Array] = []
var normals: Array[PackedVector3Array] = []
## For each part, the paint of each grid cell.
var paint: Array[Dictionary] = []


func _init() -> void:
	parts = JSON.parse_string(FileAccess.get_file_as_string(HERE + "parts.json"))
	for hex: String in parts.palette:
		palette.append(Color(hex).srgb_to_linear())
	var problem := _read_download()
	if problem:
		printerr(problem)
		quit(1)
		return
	var rig := ScannedBuggyRig.new()
	rig.name = "Scan"
	rig.rig = parts.rig
	var total := 0
	for i in points.size():
		var part: String = parts.parts[i]
		var mesh := _lighten(part, i)
		total += mesh.surface_get_array_index_len(0) / 3
		ResourceSaver.save(mesh, HERE + part + ".res", ResourceSaver.FLAG_COMPRESS)
		var node := MeshInstance3D.new()
		node.name = part
		node.mesh = load(HERE + part + ".res")
		node.material_override = load("res://buggy/paint.tres")
		if part != "body" and not part.begins_with("wheel"):
			node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		rig.add_child(node)
		node.owner = rig
	var scene := PackedScene.new()
	scene.pack(rig)
	ResourceSaver.save(scene, HERE + "scan.tscn")
	rig.free()
	print("The buggy is ready: %d parts, %d triangles." % [points.size(), total])
	quit()


## Reads the zip and sorts its triangles into parts. Returns what went wrong, if anything did.
func _read_download() -> String:
	var zip := ZIPReader.new()
	var found := false
	for file in DirAccess.get_files_at(HERE):
		if file.get_extension() == "zip" and zip.open(HERE + file) == OK and zip.file_exists("scene.gltf"):
			found = true
			break
	if not found:
		return "No glTF zip in buggy/scan. Download it from the link in the README, in the glTF format."
	var gltf: Dictionary = JSON.parse_string(zip.read_file("scene.gltf").get_string_from_utf8())
	var bin := zip.read_file("scene.bin")
	for i in parts.parts.size():
		points.append(PackedVector3Array())
		normals.append(PackedVector3Array())
		paint.append({})

	var runs := _unpack(parts.runs)
	var cells := _unpack(parts.paint)
	var cell_mm: float = parts.cell_mm
	var at := 0
	var left := 0
	var part := 0
	var next_cell := 0
	var count := 0
	for mesh: Dictionary in gltf.meshes:
		for primitive: Dictionary in mesh.primitives:
			var corner := _accessor(gltf, bin, primitive.attributes.POSITION, 12).to_vector3_array()
			var normal := _accessor(gltf, bin, primitive.attributes.NORMAL, 12).to_vector3_array()
			var index := _accessor(gltf, bin, primitive.indices, 4).to_int32_array()
			count += index.size() / 3
			if count > int(parts.triangles):
				return "This is not the model parts.json was made for."
			for t in range(0, index.size(), 3):
				if left == 0:
					part = runs[at]
					at += 1
					var shift := 0
					while runs[at] > 127:
						left |= (runs[at] & 127) << shift
						shift += 7
						at += 1
					left |= runs[at] << shift
					at += 1
				left -= 1
				var p := corner[index[t]]
				var cell := Vector4i(floori(p.x / cell_mm), floori(p.y / cell_mm), floori(p.z / cell_mm), _side(normal[index[t]]))
				if not paint[part].has(cell):
					paint[part][cell] = cells[next_cell]
					next_cell += 1
				# glTF winds its triangles the other way round.
				for k: int in [0, 2, 1]:
					points[part].append(_to_car(corner[index[t + k]]))
					var n := normal[index[t + k]]
					normals[part].append(Vector3(n.z, -n.y, n.x))
	if count != int(parts.triangles) or next_cell != cells.size():
		return "This is not the model parts.json was made for."
	return ""


func _accessor(gltf: Dictionary, bin: PackedByteArray, which: int, stride: int) -> PackedByteArray:
	var accessor: Dictionary = gltf.accessors[which]
	var view: Dictionary = gltf.bufferViews[accessor.bufferView]
	var from := int(view.get("byteOffset", 0)) + int(accessor.get("byteOffset", 0))
	return bin.slice(from, from + int(accessor.count) * stride)


func _unpack(packed: Dictionary) -> PackedByteArray:
	return Marshalls.base64_to_raw(packed.data).decompress(packed.size, FileAccess.COMPRESSION_DEFLATE)


## The scan is in millimetres on its side. The vehicle wants metres, X left, Y up and Z forward, from the ground.
func _to_car(p: Vector3) -> Vector3:
	return Vector3(p.z, -p.y, p.x) * 0.001 + Vector3(0.0, 0.75, 0.0)


## Which of six ways a surface faces. Thin panels are sand outside and black inside.
func _side(n: Vector3) -> int:
	var a := n.abs()
	if a.x >= a.y and a.x >= a.z:
		return 1 if n.x < 0.0 else 0
	if a.y >= a.z:
		return 3 if n.y < 0.0 else 2
	return 5 if n.z < 0.0 else 4


func _paint_at(part: int, p: Vector3, n: Vector3) -> Color:
	var cell_mm: float = parts.cell_mm
	var g := Vector3(p.z, 0.75 - p.y, p.x) * 1000.0 / cell_mm - Vector3.ONE * 0.5
	var low := Vector3i(g.floor())
	var f := g - g.floor()
	var from := Vector3(n.z, -n.y, n.x)
	var sum := Color(0.0, 0.0, 0.0, 0.0)
	for k in 8:
		var step := Vector3i(k & 1, (k >> 1) & 1, k >> 2)
		var weight := (f.x if step.x else 1.0 - f.x) * (f.y if step.y else 1.0 - f.y) * (f.z if step.z else 1.0 - f.z) + 0.0001
		var cell := low + step
		for axis in 3:
			var facing := absf(from[axis])
			var index: int = paint[part].get(Vector4i(cell.x, cell.y, cell.z, axis * 2 + int(from[axis] < 0.0)), -1)
			if index >= 0 and facing > 0.05:
				sum += palette[index] * weight * facing * facing
	if sum.a == 0.0:
		return Color(0.05, 0.05, 0.05)
	sum /= sum.a
	return sum.linear_to_srgb()


func _lighten(part_name: String, part: int) -> ArrayMesh:
	var want := 1200
	for key: String in KEEP:
		if part_name.begins_with(key):
			want = KEEP[key]
	var arrays := _weld(points[part], normals[part])
	if part_name == "body":
		arrays[Mesh.ARRAY_INDEX] = _open_windscreen(arrays[Mesh.ARRAY_VERTEX], arrays[Mesh.ARRAY_INDEX])
	var importer := ImporterMesh.new()
	importer.add_surface(Mesh.PRIMITIVE_TRIANGLES, arrays)
	importer.generate_lods(60.0, 0.0, [])
	var pick: PackedInt32Array = arrays[Mesh.ARRAY_INDEX]
	for level in importer.get_surface_lod_count(0):
		var lighter := importer.get_surface_lod_indices(0, level)
		if lighter.size() / 3 >= want * 0.75:
			pick = lighter

	var used := {}
	var v := PackedVector3Array()
	var n := PackedVector3Array()
	var c := PackedColorArray()
	for i in pick.size():
		var old := pick[i]
		if not used.has(old):
			used[old] = v.size()
			v.append(arrays[Mesh.ARRAY_VERTEX][old])
			n.append(arrays[Mesh.ARRAY_NORMAL][old])
			c.append(_paint_at(part, v[-1], n[-1]))
		pick[i] = used[old]
	if part_name == "body":
		_frame_windscreen(v, n, c, pick)
	arrays[Mesh.ARRAY_VERTEX] = v
	arrays[Mesh.ARRAY_NORMAL] = n
	arrays[Mesh.ARRAY_COLOR] = c
	arrays[Mesh.ARRAY_INDEX] = pick
	importer = ImporterMesh.new()
	importer.add_surface(Mesh.PRIMITIVE_TRIANGLES, arrays, [], {}, null, "", Mesh.ARRAY_FLAG_COMPRESS_ATTRIBUTES)
	importer.generate_lods(60.0, 0.0, [])
	return importer.get_mesh()


## Joins corners that share a place and face the same way, so that the simplifier sees one surface.
func _weld(corners: PackedVector3Array, facing: PackedVector3Array) -> Array:
	var v := PackedVector3Array()
	var n := PackedVector3Array()
	var index := PackedInt32Array()
	index.resize(corners.size())
	var at := {}
	for i in corners.size():
		var key := Vector3i((corners[i] * 10000.0).round())
		var here: Array = at.get_or_add(key, [])
		var hit := -1
		for k: int in here:
			if n[k].dot(facing[i]) > 0.55:
				hit = k
				break
		if hit < 0:
			hit = v.size()
			v.append(corners[i])
			n.append(facing[i])
			here.append(hit)
		index[i] = hit
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = v
	arrays[Mesh.ARRAY_NORMAL] = n
	arrays[Mesh.ARRAY_INDEX] = index
	return arrays


func _on_screen(x: float, y: float, off := 0.0) -> Vector3:
	return Vector3(x, y, 0.6 - (y - 1.06) * 0.784) + SCREEN_NORMAL * off


## The scanner saw the windscreen as a solid sheet. This takes it out.
func _open_windscreen(v: PackedVector3Array, index: PackedInt32Array) -> PackedInt32Array:
	var keep := PackedInt32Array()
	for t in range(0, index.size(), 3):
		var c := (v[index[t]] + v[index[t + 1]] + v[index[t + 2]]) / 3.0
		var half := lerpf(0.42, 0.385, clampf((c.y - 1.09) / 0.235, 0.0, 1.0))
		if absf(c.x) > half or c.y < 1.09 or c.y > 1.325 or absf(c.z - _on_screen(0.0, c.y).z) > 0.045:
			keep.append_array([index[t], index[t + 1], index[t + 2]])
	return keep


## A rubber surround over the edge of the opening, on both sides of the sheet.
func _frame_windscreen(v: PackedVector3Array, n: PackedVector3Array, c: PackedColorArray, index: PackedInt32Array) -> void:
	var rubber := Color(0.12, 0.12, 0.12)
	var outer: Array[Vector2] = [Vector2(0.455, 1.04), Vector2(0.405, 1.35), Vector2(-0.405, 1.35), Vector2(-0.455, 1.04)]
	var inner: Array[Vector2] = [Vector2(0.4, 1.12), Vector2(0.365, 1.305), Vector2(-0.365, 1.305), Vector2(-0.4, 1.12)]
	for k in 4:
		var next := (k + 1) % 4
		for off: float in [0.018, -0.018]:
			var from := v.size()
			for corner: Vector2 in [outer[k], outer[next], inner[next], inner[k]]:
				v.append(_on_screen(corner.x, corner.y, off))
				n.append(SCREEN_NORMAL * signf(off))
				c.append(rubber)
			var order := [0, 1, 2, 0, 2, 3] if off < 0.0 else [0, 2, 1, 0, 3, 2]
			for o: int in order:
				index.append(from + o)
		var middle := (inner[k] + inner[next]) * 0.5
		var inward := _on_screen(middle.x, middle.y).direction_to(_on_screen(0.0, 1.2125))
		var edge := v.size()
		for corner: Array in [[inner[k], 0.018], [inner[next], 0.018], [inner[next], -0.018], [inner[k], -0.018]]:
			v.append(_on_screen(corner[0].x, corner[0].y, corner[1]))
			n.append(inward)
			c.append(rubber)
		for o: int in [0, 1, 2, 0, 2, 3]:
			index.append(edge + o)

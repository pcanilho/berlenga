extends Node3D
# Head mode of the skinning binding bench: a glTF head with ARKit-style morphs and its strand grooms
# (<name>.hair + <name>.roots), every groom bound to the head's triangles (PhysXHair3D.binding_mesh).
#
# godot --path docs/bench/hair_binding -- --head=HEAD.glb --groom=DIR [options]
#   --mesh=NAME       the head's MeshInstance3D (default: the first whose name contains "head")
#   --surface=N       its surface the roots index (default 0)
#   --meshes=a,b      draw only these meshes of the head file (by node name; the rest hidden, as when isolating a PT fault)
#   --sim=a,b         grooms that simulate (default scalp,forelock); the rest ride the skin in their groomed shape
#   --hat             load <name>_hat.hair in place of <name>.hair where there is one (same roots); <name>_hat
#                     files are never loaded as grooms of their own
#   --only=a,b        load only these grooms
#   --check           numbers, no image (each pose held 1.5 s, --settle=S): roots and second points read back at rest, talk, blink, a
#                     turned head bone and one turned further by a skeleton modifier (as a look-at does), against the deformed triangles computed on the CPU; prints BIND lines
#   --shape           no gravity, volume or strand collision: second points show the binding alone
#   --body            the head is the body the hair collides with too (one skeleton, two skins read from it)
#   --nobind          the control: the hair follows its node only
#   --pose=NAME       rest (default), talk (jaw open, smile), blink (eyes shut, brows up)
#   --view=NAME       face (default), mouth, brows: close-ups; --res=WxH (default 1920x1080)
#   --clip            a 4 s talk and blink cycle, 120 frames (record with --resolution WxH --fixed-fps 30
#                     --write-movie; the movie takes --resolution, not --res)
#   --raster          raster only; else path traced through DLSS at 1.0 (Ray Reconstruction), shot once the
#                     path tracer is ready (--spp=N default 64, --bounces=N default 12)
#   --frames=N --out=path.png  save frame N and quit (default 8)
#   --melanin=F --redness=F --grey=F  hair colour (defaults 0.9, 0.12, 0.03)
#   --set=setting:value  any project setting
# The .roots file: "ROOT", uint32 n, n x int32 triangle (glTF index order), n x 3 float32 barycentrics.
# Grooms are in the head mesh's space at rest pose, Y-up metres: load_hair_file(path, 1.0, false).

const POSES := {
	"rest": {},
	"talk": {"jawOpen": 0.6, "mouthSmileLeft": 0.5, "mouthSmileRight": 0.5},
	"blink": {"eyeBlinkLeft": 1.0, "eyeBlinkRight": 1.0, "browInnerUp": 1.0},
}

# Turns the head bone after the animation, as a look-at modifier does: only what is drawn shows it.
class Look extends SkeletonModifier3D:
	var bone := -1

	func _process_modification_with_delta(_delta: float) -> void:
		var sk := get_skeleton()
		sk.set_bone_pose_rotation(bone, sk.get_bone_pose_rotation(bone) * Quaternion(Vector3(0, 1, 0), deg_to_rad(40.0)))


var args := {}
var head: MeshInstance3D
var skel: Skeleton3D
var surface := 0
var hairs: Array[PhysXHair3D] = []
var grooms: Array[HairGroom] = []
var names: Array[String] = []
var frames := 8
var out := ""
var clip := false
var started := false
var n := 0
# CPU copy of the head surface for --check.
var verts := PackedVector3Array()
var idx := PackedInt32Array()
var bones := PackedInt32Array()
var weights := PackedFloat32Array()
var stride := 0
var shapes: Array = []
var drawn: Array[Transform3D] = [] # the bones as drawn, modifiers and all


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--set="):
			var kv := a.substr(6).split(":", true, 1)
			ProjectSettings.set_setting(kv[0], str_to_var(kv[1]))
			# What the engine will read, so a log shows the override took (a typo'd key or value would not).
			print("SET %s = %s" % [kv[0], var_to_str(ProjectSettings.get_setting(kv[0]))])
		elif a.begins_with("--"):
			var kv := a.substr(2).split("=", true, 1)
			args[kv[0]] = kv[1] if kv.size() > 1 else ""
	frames = int(args.get("frames", "8"))
	out = args.get("out", "")
	clip = args.has("clip")
	if clip and not args.has("frames"):
		frames = 120 # 4 s at 30 fps
	surface = int(args.get("surface", "0"))
	var check := args.has("check")
	var res: PackedStringArray = args.get("res", "1920x1080").split("x")
	if not check:
		get_window().size = Vector2i(int(res[0]), int(res[1]))

	var doc := GLTFDocument.new()
	var state := GLTFState.new()
	if doc.append_from_file(args["head"], state) != OK:
		push_error("cannot load " + args["head"])
		get_tree().quit(1)
		return
	var scene := doc.generate_scene(state)
	add_child(scene)
	_hide_helper_meshes(scene)
	if args.has("meshes"): # only these meshes of the head file are drawn and traced (isolates a mesh in a PT fault)
		var keep: PackedStringArray = args["meshes"].split(",")
		for n in scene.find_children("*", "MeshInstance3D", true, false):
			if not keep.has(String(n.name)):
				n.visible = false
				print("HIDE %s (--meshes)" % n.name)
	head = _find_head(scene, args.get("mesh", ""))
	if head == null:
		push_error("no head mesh")
		get_tree().quit(1)
		return
	skel = head.get_node_or_null(head.skeleton) as Skeleton3D
	print("HEAD %s: %d blend shapes, skin %s" % [head.name, head.mesh.get_blend_shape_count(), "yes" if head.skin else "no"])

	var raster := args.has("raster")
	if not raster and not check:
		# Path traced frames go through DLSS at scale 1.0 (DLAA), as the fork ships them: Ray Reconstruction
		# denoises only inside DLSS's upscale.
		get_viewport().scaling_3d_mode = Viewport.SCALING_3D_MODE_DLSS
		get_viewport().scaling_3d_scale = 1.0
	var sky_mat := ProceduralSkyMaterial.new()
	var sky := Sky.new()
	sky.sky_material = sky_mat
	var env := Environment.new()
	env.background_mode = Environment.BG_SKY
	env.sky = sky
	env.tonemap_mode = Environment.TONE_MAPPER_AGX
	env.pathtracing_enabled = not raster and not check
	env.pathtracing_samples_per_pixel = int(args.get("spp", "64"))
	env.pathtracing_max_bounces = int(args.get("bounces", "12"))
	if env.pathtracing_enabled:
		print("PT %d spp, %d bounces, %s, max_samples_per_dispatch %d, max_dispatch_time_ms %s" % [env.pathtracing_samples_per_pixel, env.pathtracing_max_bounces, args.get("res", "1920x1080"), ProjectSettings.get_setting("rendering/pathtracing/max_samples_per_dispatch"), ProjectSettings.get_setting("rendering/pathtracing/max_dispatch_time_ms")])
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-30, -35, 0) # key light from the front left, above
	sun.shadow_enabled = true
	add_child(sun)

	_attach()
	var cam := Camera3D.new()
	add_child(cam)
	var box := head.global_transform * head.mesh.get_aabb()
	var c := box.get_center()
	var front := Vector3(0, 0, 1) # glTF heads face +Z
	var face := Vector3(c.x, c.y + box.size.y * 0.05, box.end.z)
	# Close-ups aim at the grooms themselves (the mesh's box takes in the neck and shoulders).
	var brows := _groom_center("brows", face + Vector3(0, 0.03, 0))
	# The mouth: the moustache where there is one, else about 7 cm under the brows (brow to lip line).
	var mouth := _groom_center("moustache", brows + Vector3(0, -0.075, 0.005))
	match args.get("view", "face"):
		"mouth":
			cam.fov = 25
			cam.look_at_from_position(mouth + Vector3(0.05, 0.0, 0.0) + front * 0.2, mouth)
		"brows":
			cam.fov = 25
			cam.look_at_from_position(brows + Vector3(0.06, 0.01, 0.0) + front * 0.22, brows)
		_:
			cam.fov = 30
			var mid := (mouth + brows) * 0.5
			cam.look_at_from_position(mid + Vector3(0.15, 0.03, 0.0) + front * 0.5, mid)
	if check:
		# Numbers only: look away so nothing is drawn (lavapipe takes minutes on 100k strands).
		cam.look_at_from_position(c + Vector3(0, 50, 0), c + Vector3(0, 100, 1))
		_read_surface()
		_check()
		return
	_pose(POSES.get(args.get("pose", "rest"), {}))
	if not raster:
		await _wait_for_path_tracer()
	started = true


func _pt_ready() -> bool:
	var mask := RenderingServer.RENDERING_NOT_READY_PIPELINE_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_SHADER_COMPILATION | RenderingServer.RENDERING_NOT_READY_RT_PENDING_SURFACES
	return (int(RenderingServer.get_rendering_not_ready_reasons()) & mask) == 0


# Two traced frames first (nothing is pending before the first has looked at the scene), then until no
# pipeline, hit group or surface is pending; --frames counts from there.
func _wait_for_path_tracer() -> void:
	var start := Time.get_ticks_msec()
	var waited := 0
	while waited < 2 or (not _pt_ready() and Time.get_ticks_msec() - start < 600000):
		await RenderingServer.frame_post_draw
		waited += 1
	print("PT ready after %d frames, %.1f s%s" % [waited, (Time.get_ticks_msec() - start) / 1000.0, "" if _pt_ready() else " (NOT ready, shooting anyway)"])


func _groom_center(p_name: String, p_default: Vector3) -> Vector3:
	var i := names.find(p_name)
	if i < 0:
		return p_default
	var box := AABB(grooms[i].points[0], Vector3())
	for p in grooms[i].points:
		box = box.expand(p)
	return hairs[i].transform * box.get_center() # the hair nodes sit in the head's parent, as the head


# MetaHuman's card and shell meshes (lash cards, eye shells and edges, tear line, saliva) stand in for the strand
# grooms and the eye shading the head is drawn with here: hidden, as the game's MhGroom.hide_helper_meshes() does.
# Root and tip widths (m) of the facial grooms, as the game's groom set gives them (groom-v2, 9 Dec): at 0.1 mm
# brows and stubble vanish at face distance.
const WIDTHS := {
	"brows": Vector2(0.00025, 0.00008),
	"stubble": Vector2(0.0002, 0.00008),
	"lashes": Vector2(0.00016, 0.00004),
}

const HELPER_PREFIXES := ["eyelashes_", "eyeshell_", "eyeedge_", "cartilage_", "saliva_"]


func _hide_helper_meshes(p_node: Node) -> void:
	if p_node is MeshInstance3D:
		var nm := String(p_node.name).to_lower()
		for pre in HELPER_PREFIXES:
			if nm.begins_with(pre):
				p_node.visible = false
				print("HIDE %s" % p_node.name)
	for ch in p_node.get_children():
		_hide_helper_meshes(ch)


func _find_head(p_node: Node, p_name: String) -> MeshInstance3D:
	if p_node is MeshInstance3D:
		var nm := String(p_node.name)
		if (p_name != "" and nm == p_name) or (p_name == "" and nm.to_lower().contains("head")):
			return p_node
	for ch in p_node.get_children():
		var f := _find_head(ch, p_name)
		if f:
			return f
	return null


func _read_roots(p_path: String) -> Array:
	var f := FileAccess.open(p_path, FileAccess.READ)
	if f == null or f.get_buffer(4).get_string_from_ascii() != "ROOT":
		return []
	var count := f.get_32()
	var tris := PackedInt32Array()
	tris.resize(count)
	for i in count:
		tris[i] = f.get_32()
	var bary := PackedVector3Array()
	bary.resize(count)
	for i in count:
		bary[i] = Vector3(f.get_float(), f.get_float(), f.get_float())
	return [tris, bary]


func _attach() -> void:
	var dir: String = args["groom"]
	var sim: PackedStringArray = args.get("sim", "scalp,forelock").split(",")
	var only: PackedStringArray = args.get("only", "").split(",", false)
	var files := DirAccess.get_files_at(dir)
	files.sort()
	for file in files:
		if not file.ends_with(".hair"):
			continue
		var nm := file.get_basename()
		if nm.ends_with("_hat"): # a hat-on variant: loaded in place of its groom with --hat
			continue
		if not only.is_empty() and not only.has(nm):
			continue
		var hair_file := file
		if args.has("hat") and FileAccess.file_exists(dir.path_join(nm + "_hat.hair")):
			hair_file = nm + "_hat.hair" # same strands and roots, shaped under a hat
		var g := HairGroom.new()
		if g.load_hair_file(dir.path_join(hair_file), 1.0, false) != OK:
			push_error("cannot load " + file)
			continue
		var roots := _read_roots(dir.path_join(nm + ".roots"))
		if roots.is_empty():
			push_error("no roots for " + nm)
			continue
		g.root_triangles = roots[0] # after load_hair_file, which clears them
		g.root_barycentrics = roots[1]
		var h := PhysXHair3D.new()
		h.name = "Hair_" + nm
		h.groom = g
		var simulated := sim.has(nm)
		var w: Vector2 = WIDTHS.get(nm, Vector2(0.00008, 0.00002) if simulated else Vector2(0.0001, 0.00003))
		h.root_width = w.x
		h.tip_width = w.y
		h.melanin = float(args.get("melanin", "0.9"))
		h.melanin_redness = float(args.get("redness", "0.12"))
		h.grey_ratio = float(args.get("grey", "0.03"))
		if args.has("check"): # every strand in the positions texture (the camera looks away)
			h.lod_enabled = false
			h.simplify_tolerance = 0.0
		if args.has("shape"): # the groomed shape alone: no gravity, no volume or strand-strand pushes
			h.use_world_gravity = false
			h.fixed_gravity = Vector3.ZERO
			h.volume_enabled = args.get("shape") == "volume"
			h.strand_collision = args.get("shape") == "collision"
		if not simulated:
			# Short hair rides the skin only, in its groomed shape: no gravity, wind, volume pressure or
			# strand-strand pushes (with them, dense stubble and brows splay 15 to 40 degrees off the groom).
			h.wind = Vector3.ZERO
			h.weather_wind = false
			h.use_world_gravity = false
			h.fixed_gravity = Vector3.ZERO
			h.volume_enabled = false
			h.strand_collision = false
		head.get_parent().add_child(h) # the groom is in the mesh's rest space: sit where the mesh does
		h.transform = head.transform
		if not args.has("nobind"):
			h.binding_mesh = h.get_path_to(head)
			h.binding_surface = surface
		if args.has("body"):
			h.collision_body = h.get_path_to(head)
		hairs.append(h)
		grooms.append(g)
		names.append(nm)
		print("GROOM %s: %d strands, %d points%s" % [hair_file.get_basename(), g.get_strand_count(), g.points.size(), ", simulated" if simulated else ""])


func _pose(p_weights: Dictionary) -> void:
	for i in head.mesh.get_blend_shape_count():
		head.set_blend_shape_value(i, 0.0)
	for k in p_weights:
		var i := head.find_blend_shape_by_name(k)
		if i >= 0:
			head.set_blend_shape_value(i, p_weights[k])
		else:
			push_warning("no blend shape " + k)


func _process(_delta: float) -> void:
	if args.has("check") or not started:
		return
	n += 1
	if clip:
		# A talk and blink cycle: the jaw opens and closes twice a second, a smile builds, two blinks.
		var t := n / 30.0
		var jaw := 0.3 * (1.0 - cos(TAU * 2.0 * t)) * smoothstep(0.2, 0.6, t)
		var blink := 1.0 if fmod(t, 2.0) > 1.6 and fmod(t, 2.0) < 1.75 else 0.0
		_pose({"jawOpen": jaw, "mouthSmileLeft": 0.4 * smoothstep(1.0, 2.0, t), "mouthSmileRight": 0.4 * smoothstep(1.0, 2.0, t),
				"eyeBlinkLeft": blink, "eyeBlinkRight": blink, "browInnerUp": 0.6 * smoothstep(2.5, 3.0, t)})
	if n == frames:
		if out != "":
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(out)
		get_tree().quit()


# --check: the CPU side of the binding, the way the renderer deforms the head (blend shapes, then skin).
func _read_surface() -> void:
	var arr := head.mesh.surface_get_arrays(surface)
	verts = arr[Mesh.ARRAY_VERTEX]
	idx = arr[Mesh.ARRAY_INDEX]
	if arr[Mesh.ARRAY_BONES] != null and head.skin:
		bones = arr[Mesh.ARRAY_BONES]
		weights = arr[Mesh.ARRAY_WEIGHTS]
		stride = bones.size() / verts.size()
	shapes = head.mesh.surface_get_blend_shape_arrays(surface)


func _deform(p_i: int, p_shape_w: PackedFloat32Array) -> Vector3:
	var v := verts[p_i]
	if p_shape_w.is_empty(): # rest: the stored surface, no morphs, no skin
		return head.global_transform * v
	if head.mesh.blend_shape_mode == Mesh.BLEND_SHAPE_MODE_NORMALIZED:
		var sum := 0.0
		var acc := Vector3.ZERO
		for s in p_shape_w.size():
			var w := p_shape_w[s]
			if absf(w) > 0.0001:
				acc += (shapes[s][Mesh.ARRAY_VERTEX] as PackedVector3Array)[p_i] * w
				sum += w
		v = v * (1.0 - sum) + acc
	else:
		for s in p_shape_w.size():
			var w := p_shape_w[s]
			if absf(w) > 0.0001:
				v += (shapes[s][Mesh.ARRAY_VERTEX] as PackedVector3Array)[p_i] * w
	if stride == 0:
		return head.global_transform * v
	var p := Vector3.ZERO
	var ws := 0.0
	for k in stride:
		var wt := weights[p_i * stride + k]
		if wt <= 0.0:
			continue
		var bi := bones[p_i * stride + k]
		var bone := head.skin.get_bind_bone(bi)
		if bone < 0:
			bone = skel.find_bone(head.skin.get_bind_name(bi))
		p += (skel.global_transform * drawn[bone] * head.skin.get_bind_pose(bi)) * v * wt
		ws += wt
	return p / ws


func _frame(a: Vector3, b: Vector3, c: Vector3, bary: Vector3) -> Transform3D:
	var x := (b - a).normalized()
	var z := (b - a).cross(c - a).normalized()
	var y := z.cross(x)
	return Transform3D(Basis(x, y, z), a * bary.x + b * bary.y + c * bary.z)


func _check() -> void:
	var t0 := Time.get_ticks_msec()
	var rest_w := PackedFloat32Array()
	rest_w.resize(head.mesh.get_blend_shape_count())
	for i in 12:
		await get_tree().process_frame
	# The rest frames: the surface as stored (the groom's space), placed where the hair node sits.
	var rest_frames: Array = []
	for g in grooms:
		var fr: Array[Transform3D] = []
		var tris := g.root_triangles
		var bary := g.root_barycentrics
		var cache := {}
		for s in g.get_strand_count():
			fr.append(_tri_frame(tris[s], bary[s], PackedFloat32Array(), cache))
		rest_frames.append(fr)
	var turn_bone := skel.find_bone("head") if skel else -1
	if skel:
		_keep_drawn()
		skel.skeleton_updated.connect(_keep_drawn)
	for label in ["rest", "talk", "blink", "turned", "looking"]:
		var pw: Dictionary = POSES.get(label, POSES["talk"])
		_pose(pw)
		if label == "turned" and turn_bone >= 0:
			skel.set_bone_pose_rotation(turn_bone, skel.get_bone_pose_rotation(turn_bone) * Quaternion(Vector3(0, 1, 0), deg_to_rad(20.0)))
		if label == "looking" and turn_bone >= 0:
			var look := Look.new()
			look.bone = turn_bone
			skel.add_child(look)
		await _settle()
		var w := rest_w.duplicate()
		for k in pw:
			var bi := head.find_blend_shape_by_name(k)
			if bi >= 0:
				w[bi] = pw[k]
		for gi in grooms.size():
			_report(label, gi, w, rest_frames[gi])
	print("BIND check took %.1f s" % ((Time.get_ticks_msec() - t0) / 1000.0))
	get_tree().quit()


func _keep_drawn() -> void:
	drawn.resize(skel.get_bone_count())
	for b in drawn.size():
		drawn[b] = skel.get_bone_global_pose(b)


# After a pose change: at least 12 frames and 1.5 s of simulated time (--settle=S), so the strands' unpinned
# points have come to rest. Twelve frames alone is 0.1 s on a fast GPU: the jaw's jump was still ringing in the
# guides, which carry their followers' second points.
func _settle() -> void:
	var secs := float(args.get("settle", "1.5"))
	var t := 0.0
	var f := 0
	while f < 12 or t < secs:
		await get_tree().process_frame
		t += get_process_delta_time()
		f += 1


func _tri_frame(p_tri: int, p_bary: Vector3, p_w: PackedFloat32Array, p_cache: Dictionary) -> Transform3D:
	var ids := [idx[p_tri * 3], idx[p_tri * 3 + 1], idx[p_tri * 3 + 2]]
	var p: Array[Vector3] = []
	for id in ids:
		if not p_cache.has(id):
			p_cache[id] = _deform(id, p_w)
		p.append(p_cache[id])
	return _frame(p[0], p[1], p[2], p_bary)


func _report(p_label: String, p_gi: int, p_w: PackedFloat32Array, p_rest: Array) -> void:
	var h := hairs[p_gi]
	var g := grooms[p_gi]
	var ri: MeshInstance3D = null
	var tex: Texture2DRD = null
	for ch in h.get_children(true):
		if ch is MeshInstance3D and ch.material_override is ShaderMaterial and ch.material_override.get_shader_parameter("hair_positions") is Texture2DRD and ch.material_override.get_shader_parameter("hair_previous_positions") != null:
			ri = ch
			tex = ch.material_override.get_shader_parameter("hair_positions")
			break
	if tex == null:
		print("BIND %s %s: no positions texture" % [p_label, names[p_gi]])
		return
	var f := RenderingServer.get_rendering_device().texture_get_data(tex.texture_rd_rid, 0).to_float32_array()
	var to_world: Transform3D = ri.global_transform
	# Roots read back, hashed in 2 mm cells for the nearest search.
	var roots: Array[Vector3] = []
	var seconds: Array[Vector3] = []
	var grid := {}
	var texels := f.size() / 4
	for t in texels:
		if f[t * 4 + 3] == 0.0 and t + 1 < texels and not (f[t * 4] == 0.0 and f[t * 4 + 1] == 0.0 and f[t * 4 + 2] == 0.0):
			var r := to_world * Vector3(f[t * 4], f[t * 4 + 1], f[t * 4 + 2])
			var key := Vector3i((r / 0.002).floor())
			if not grid.has(key):
				grid[key] = []
			grid[key].append(roots.size())
			roots.append(r)
			seconds.append(to_world * Vector3(f[t * 4 + 4], f[t * 4 + 5], f[t * 4 + 6]))
	var tris := g.root_triangles
	var bary := g.root_barycentrics
	var counts := g.strand_point_counts
	var pts := g.points
	var cache := {}
	var at := 0
	var worst := 0.0
	var sum := 0.0
	var far := 0
	var worst_angle := 0.0
	var sum_angle := 0.0
	var strands := g.get_strand_count()
	var head_m := h.global_transform
	for s in strands:
		var m: Transform3D = _tri_frame(tris[s], bary[s], p_w, cache) * (p_rest[s] as Transform3D).affine_inverse()
		var want0 := m * (head_m * pts[at])
		var want1 := m * (head_m * pts[at + 1])
		at += counts[s]
		# The texture holds the strands sorted by depth: find this one by its two pinned points (root and
		# second point, both set by the binding alone), so wherever the simulation takes the rest of the
		# strand, a strand is found only if the binding put it right.
		var best := 1e9
		var bi := -1
		var best_score := 1e9
		var key := Vector3i((want0 / 0.002).floor())
		for dx in range(-1, 2):
			for dy in range(-1, 2):
				for dz in range(-1, 2):
					for r in grid.get(key + Vector3i(dx, dy, dz), []):
						var d: float = roots[r].distance_to(want0)
						var score: float = d + seconds[r].distance_to(want1)
						if score < best_score:
							best_score = score
							best = d
							bi = r
		if bi < 0 or best > 0.002:
			far += 1
			continue
		worst = maxf(worst, best)
		sum += best
		var ang := rad_to_deg((seconds[bi] - roots[bi]).normalized().angle_to((want1 - want0).normalized()))
		worst_angle = maxf(worst_angle, ang)
		sum_angle += ang
	var found := strands - far
	print("BIND %s %s: %d strands, %d roots read, %d over 2 mm; root error mean %.3f mm worst %.3f mm; second point angle mean %.2f worst %.2f deg" % [
			p_label, names[p_gi], strands, roots.size(), far, 1000.0 * sum / maxi(found, 1), 1000.0 * worst, sum_angle / maxi(found, 1), worst_angle])

# Ray proxy bench (docs/ideas/plant-ray-proxies-rt.md): bushes of alpha-cut leaf cards, path traced. With
# rendering/pathtracing/ray_proxies on (override.cfg, restart), diffuse bounces trace each bush's ray proxy
# (RenderingServer.mesh_set_ray_proxy_mesh) instead of its leaves; camera, shadow and specular rays stay exact.
#   [rendering]
#   pathtracing/ray_proxies=true
#
# Arguments (after --):
#   --proxy=cards   opaque cards, each scaled by sqrt(its leaf coverage) about its centre (Assassin's Creed Shadows,
#                   SIGGRAPH 2025 Advances), in the leaves' mean colour (default)
#   --proxy=box     a red box round the bush: a wiring check that only diffuse bounces see the proxy
#   --proxy=none    no proxy set
#   --proxy-size=M  ArrayMesh.ray_proxy_size (default 0: shadows stay exact); the proxy casts the shadows of bushes
#                   whose nearest point is where a camera pixel is at least M wide (rendering/pathtracing/ray_proxy_shadows)
#   --mm            the bushes as one MultiMesh instead of MeshInstance3D nodes
#   --instance-proxy  with --mm: no per-mesh proxies; each MultiMesh gets one red box round all its copies as a separate
#                   instance (RenderingServer.instance_set_ray_proxy_instance, --proxy-size its size), as a grass tile
#                   takes a sward shell (docs/ideas/grass-ray-standin.md)
#   --shared-proxy  with --instance-proxy: one box round every MultiMesh, the proxy of all of them (meadow layers
#                   sharing one shell)
#   --bounces=N     path tracing bounces (default 2); 0 leaves camera and shadow rays only
#   --bushes=N      N x N bushes (default 6), --cards=N leaf cards a bush (default 600)
#   --frames=N      frames before the still (default 200); the last half are timed
#   --out=PATH      still path (default user://ray_proxies.png)
# Checks on lavapipe (use --fixed-fps 30): setting on with --proxy=box --bounces=0 must match setting off (camera and
# shadow rays exact); setting on with --proxy=none must match setting off at any bounce count (the mask remap alone);
# setting on with --proxy=box --bounces=2 must differ (red bounce light under the bushes).
# Prints RAY_PROXY_BENCH frames=.. cpu_ms=.. gpu_ms=.. at the end.
extends Node3D

const LEAF_A := 0.6 # Leaf ellipse half axes, in card units (the card spans -1..1).
const LEAF_B := 0.975

var _args := {}
var _vp: RID

func _arg(name: String, fallback: String = "") -> String:
	return _args.get(name, fallback)

# A leaf atlas cell: an ellipse with a midrib notch, alpha 1 inside, 0 outside (about 46% of the card is leaf).
func _leaf_texture() -> Texture2D:
	var size := 256
	var img := Image.create(size, size, true, Image.FORMAT_RGBA8)
	for y in size:
		for x in size:
			var u := (x + 0.5) / size * 2.0 - 1.0
			var v := (y + 0.5) / size * 2.0 - 1.0
			var inside := u * u / (LEAF_A * LEAF_A) + v * v / (LEAF_B * LEAF_B) < 1.0 and absf(u) > 0.015
			var g := 0.35 + 0.25 * (1.0 - absf(u))
			img.set_pixel(x, y, Color(0.18, g, 0.12, 1.0 if inside else 0.0))
	img.generate_mipmaps()
	return ImageTexture.create_from_image(img)

# The bush and its card proxy from the same cards: the proxy card keeps the card's centre and orientation, scaled by
# sqrt(coverage) so its area is the leaf's.
func _bush(rng: RandomNumberGenerator, cards: int, proxy: SurfaceTool) -> ArrayMesh:
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var coverage := PI * LEAF_A * LEAF_B / 4.0
	var s := sqrt(coverage)
	for i in cards:
		var centre := Vector3(rng.randf_range(-1, 1), rng.randf_range(0, 2), rng.randf_range(-1, 1)) * Vector3(1.2, 1.0, 1.2)
		var basis := Basis.from_euler(Vector3(rng.randf_range(-1.2, 1.2), rng.randf() * TAU, rng.randf_range(-0.6, 0.6)))
		var w := 0.09
		var h := 0.16
		var corners := [Vector3(-w, -h, 0), Vector3(w, -h, 0), Vector3(w, h, 0), Vector3(-w, h, 0)]
		var uvs := [Vector2(0, 1), Vector2(1, 1), Vector2(1, 0), Vector2(0, 0)]
		var n := basis * Vector3(0, 0, 1)
		for k in [0, 1, 2, 0, 2, 3]:
			st.set_normal(n)
			st.set_uv(uvs[k])
			st.add_vertex(centre + basis * corners[k])
			if proxy:
				proxy.set_normal(n)
				proxy.add_vertex(centre + basis * (corners[k] * s))
	st.index()
	return st.commit()

func _leaf_material(tex: Texture2D) -> Material:
	var m := StandardMaterial3D.new()
	m.albedo_texture = tex
	m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	m.alpha_scissor_threshold = 0.5
	m.cull_mode = BaseMaterial3D.CULL_DISABLED
	return m

func _proxy_mesh(kind: String, cards: SurfaceTool) -> ArrayMesh:
	var m := StandardMaterial3D.new()
	m.cull_mode = BaseMaterial3D.CULL_DISABLED
	if kind == "box":
		var box := BoxMesh.new()
		box.size = Vector3(2.6, 2.2, 2.6)
		var am := ArrayMesh.new()
		var arrays := box.get_mesh_arrays()
		var verts: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
		for i in verts.size():
			verts[i] += Vector3(0, 1.1, 0)
		arrays[Mesh.ARRAY_VERTEX] = verts
		am.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		m.albedo_color = Color(0.9, 0.05, 0.05)
		am.surface_set_material(0, m)
		return am
	cards.index()
	var am2 := cards.commit()
	# The leaf texture's mean colour inside the leaf (g = 0.35 + 0.25 (1 - |u|) averaged over the ellipse).
	m.albedo_color = Color(0.18, 0.35 + 0.25 * (1.0 - 4.0 * LEAF_A / (3.0 * PI)), 0.12)
	am2.surface_set_material(0, m)
	return am2

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		_args[kv[0]] = kv[1] if kv.size() > 1 else "1"
	var proxy_kind := _arg("proxy", "cards")
	var n := int(_arg("bushes", "6"))
	var cards := int(_arg("cards", "600"))
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	var mat := _leaf_material(_leaf_texture())
	var meshes: Array[ArrayMesh] = []
	for i in 4:
		var proxy_cards := SurfaceTool.new()
		proxy_cards.begin(Mesh.PRIMITIVE_TRIANGLES)
		var bush := _bush(rng, cards, proxy_cards)
		bush.surface_set_material(0, mat)
		if proxy_kind != "none" and not _args.has("instance-proxy"):
			var proxy := _proxy_mesh(proxy_kind, proxy_cards)
			bush.ray_proxy_mesh = proxy
			bush.ray_proxy_size = float(_arg("proxy-size", "0"))
		meshes.append(bush)
	var transforms: Array[Transform3D] = []
	for z in n:
		for x in n:
			transforms.append(Transform3D(Basis(Vector3.UP, rng.randf() * TAU), Vector3((x - (n - 1) * 0.5) * 2.6, 0, -z * 2.6)))
	var shared_targets: Array[MultiMeshInstance3D] = []
	var shared_aabb := AABB()
	if _args.has("mm"):
		# One MultiMesh per bush mesh.
		for k in meshes.size():
			var mm := MultiMesh.new()
			mm.transform_format = MultiMesh.TRANSFORM_3D
			mm.mesh = meshes[k]
			var mine: Array[Transform3D] = []
			for i in transforms.size():
				if i % meshes.size() == k:
					mine.append(transforms[i])
			mm.instance_count = mine.size()
			for i in mine.size():
				mm.set_instance_transform(i, mine[i])
			var mmi := MultiMeshInstance3D.new()
			mmi.multimesh = mm
			add_child(mmi)
			if _args.has("instance-proxy"):
				if _args.has("shared-proxy"):
					shared_targets.append(mmi)
					shared_aabb = mm.get_aabb() if shared_targets.size() == 1 else shared_aabb.merge(mm.get_aabb())
					continue
				var aabb := mm.get_aabb()
				var box := BoxMesh.new()
				box.size = aabb.size
				var red := StandardMaterial3D.new()
				red.albedo_color = Color(1, 0, 0)
				box.material = red
				var shell := MeshInstance3D.new()
				shell.mesh = box
				shell.position = aabb.get_center()
				add_child(shell)
				RenderingServer.instance_set_ray_proxy_instance(mmi.get_instance(), shell.get_instance(), float(_arg("proxy-size", "0")))
		if not shared_targets.is_empty():
			var box := BoxMesh.new()
			box.size = shared_aabb.size
			var red := StandardMaterial3D.new()
			red.albedo_color = Color(1, 0, 0)
			box.material = red
			var shell := MeshInstance3D.new()
			shell.mesh = box
			shell.position = shared_aabb.get_center()
			add_child(shell)
			for target in shared_targets:
				RenderingServer.instance_set_ray_proxy_instance(target.get_instance(), shell.get_instance(), float(_arg("proxy-size", "0")))
	else:
		for i in transforms.size():
			var mi := MeshInstance3D.new()
			mi.mesh = meshes[i % meshes.size()]
			mi.transform = transforms[i]
			add_child(mi)
	var ground := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(60, 60)
	ground.mesh = pm
	add_child(ground)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.shadow_enabled = true
	add_child(sun)
	var cam := Camera3D.new()
	cam.position = Vector3(0, 1.3, 3.0)
	cam.rotation_degrees = Vector3(-6, 0, 0)
	add_child(cam)
	var env := Environment.new()
	env.background_mode = Environment.BG_COLOR
	env.background_color = Color(0.4, 0.5, 0.7)
	env.pathtracing_enabled = true
	env.pathtracing_samples_per_pixel = 1
	env.pathtracing_max_bounces = int(_arg("bounces", "2"))
	var we := WorldEnvironment.new()
	we.environment = env
	add_child(we)

	_vp = get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(_vp, true)
	var frames := int(_arg("frames", "200"))
	var cpu := 0.0
	var gpu := 0.0
	var timed := 0
	for f in frames:
		await get_tree().process_frame
		if f >= frames / 2:
			cpu += RenderingServer.viewport_get_measured_render_time_cpu(_vp)
			gpu += RenderingServer.viewport_get_measured_render_time_gpu(_vp)
			timed += 1
	var out := _arg("out", "user://ray_proxies.png")
	get_viewport().get_texture().get_image().save_png(out)
	print("RAY_PROXY_BENCH proxy=%s mm=%s frames=%d cpu_ms=%.3f gpu_ms=%.3f out=%s" % [proxy_kind, _args.has("mm"), timed, cpu / maxi(timed, 1), gpu / maxi(timed, 1), out])
	get_tree().quit()

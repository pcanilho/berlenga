extends "res://phone_scene.gd"
# The camera effects of the PhysX module on a phone: lens dirt, lens flare and light shafts, each switched on alone in
# front of a bright sun. Each must change the picture and must not darken it: these effects only add light, but for the
# shafts' occlusion half.


func _ready() -> void:
	if not stage("phone_lens"):
		return
	sun.rotation_degrees = Vector3(-12, 180, 0) # low, ahead of the camera
	sun.light_energy = 2.0
	cam.look_at_from_position(Vector3(0, 1.5, 6), Vector3(0, 2.4, 0))
	for i in 4:
		add_child(solid(Vector3(0.5, 4, 0.5), Color(0.4, 0.35, 0.3), Vector3(-3 + i * 2, 2, 0)))
	var disc := MeshInstance3D.new()
	var ball := SphereMesh.new()
	ball.radius = 1.2
	ball.height = 2.4
	disc.mesh = ball
	var glow := StandardMaterial3D.new()
	glow.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	glow.albedo_color = (Color(1, 0.95, 0.8) * 1.9).linear_to_srgb() # 1.9 in linear light: Mobile's colour buffer clips at 2
	disc.material_override = glow
	disc.position = cam.position + sun.basis.z * 30.0
	add_child(disc)
	for i in 4:
		await RenderingServer.frame_post_draw
	var plain := await shot("plain")
	for e in [["dirt", "PhysXLensDirt3D"], ["flare", "PhysXLensFlare3D"], ["shafts", "PhysXLightShafts3D"]]:
		var node := make(e[1]) as Node
		if node == null:
			continue
		if e[0] == "dirt":
			var noise := NoiseTexture2D.new()
			noise.width = 128
			noise.height = 72
			noise.generate_mipmaps = false
			var n := FastNoiseLite.new()
			n.seed = 1
			n.frequency = 0.05
			noise.noise = n
			await noise.changed
			node.set("dirt_texture", noise)
		if e[0] == "shafts":
			sun.add_child(node)
			node.set("light", node.get_path_to(sun))
		else:
			add_child(node)
		for i in 4:
			await RenderingServer.frame_post_draw
		var with := await shot(e[0])
		var share := changed(plain, with)
		number(e[0] + "_pixels_share", share)
		check(share > 0.01, "%s changes the picture (%.1f%%)" % [e[1], share * 100.0])
		number(e[0] + "_brightness", _mean(with) / maxf(_mean(plain), 0.001))
		if e[0] != "shafts":
			check(_mean(with) >= _mean(plain) - 0.005, "%s only adds light" % e[1])
		node.free()
		for i in 2:
			await RenderingServer.frame_post_draw
	finish()


func _mean(image: Image) -> float:
	var small := image.duplicate() as Image
	small.resize(1, 1, Image.INTERPOLATE_TRILINEAR)
	var c := small.get_pixel(0, 0)
	return (c.r + c.g + c.b) / 3.0

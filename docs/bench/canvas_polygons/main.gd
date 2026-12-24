extends Node2D
# 2D shapes redrawn every frame (docs/ideas/canvas-geometry-pool.md): circles, polygons with one colour, a colour per
# vertex and a texture, antialiased lines, indexed triangle arrays, one polygon too large for a shared page, some items
# that never redraw and some that hide and come back, on the screen and in a SubViewport. Everything moves by frame
# count, so two runs give the same frames; run once with the shared buffers on and once off and compare the shots.
#
#   godot --path docs/bench/canvas_polygons --rendering-driver vulkan --fixed-fps 30 -- [options]
#     --shared=0|1      rendering/2d/batching/shared_polygon_buffers (1)
#     --items=N         items redrawn each frame (200)
#     --still=N         N more items drawn once, every third freed at frame 20 (0): with --items=50, few of many change
#     --frames=N        frames drawn (240), --shots=F,F,... saved as --out=prefix: prefix_F.png (60,150,239)
#   The log ends with RESULT frame_ms=... (mean over the frames after 30). BERLENGA_FRAME_CPU_STATS=60 prints the
#   render thread's queued_calls (Separate thread model) and "RD next frame" (the frees).

const RES := Vector2i(960, 540)

var args := {}
var frame := 0
var usec := 0
var texture: Texture2D
var items: Array[Shape] = []
var still: Array[Shape] = []


class Shape extends Node2D:
	var index := 0
	var tick := 0
	var bench: Node2D

	func _draw() -> void:
		var r := 6.0 + (index * 7 + tick) % 23
		var hue := fmod(index * 0.137, 1.0)
		var color := Color.from_hsv(hue, 0.7, 0.95, 0.8)
		var points := PackedVector2Array()
		var colors := PackedColorArray()
		var uvs := PackedVector2Array()
		var corners := 3 + (index + tick) % 9
		for i in corners:
			var a := TAU * i / corners + tick * 0.02
			points.push_back(Vector2.from_angle(a) * r)
			colors.push_back(Color.from_hsv(fmod(hue + float(i) / corners, 1.0), 0.6, 1.0))
			uvs.push_back(Vector2.from_angle(a) * 0.5 + Vector2(0.5, 0.5))
		match index % 6:
			0:
				draw_circle(Vector2.ZERO, r, color)
			1:
				draw_colored_polygon(points, color)
			2:
				draw_polygon(points, colors)
			3:
				draw_polygon(points, PackedColorArray([Color.WHITE]), uvs, bench.texture)
			4:
				draw_polyline(points, color, 2.0, true)
				draw_arc(Vector2.ZERO, r * 0.5, 0.0, TAU, 24, color, 1.5, true)
			5:
				var quad := PackedVector2Array([Vector2(-r, -r), Vector2(r, -r), Vector2(r, r), Vector2(-r, r)])
				RenderingServer.canvas_item_add_triangle_array(get_canvas_item(), PackedInt32Array([0, 1, 2, 0, 2, 3]), quad,
						PackedColorArray([color, color.lightened(0.5), color, color.darkened(0.5)]))


class Large extends Node2D:
	var tick := 0

	func _draw() -> void:
		var points := PackedVector2Array()
		var colors := PackedColorArray()
		var indices := PackedInt32Array()
		var n := 6000 # 24 bytes each: over half a page of vertices.
		for i in n:
			var a := TAU * i / (n - 1)
			points.push_back(Vector2.from_angle(a) * (60.0 + 12.0 * sin(a * 9.0 + tick * 0.05)))
			colors.push_back(Color.from_hsv(float(i) / n, 0.4, 0.5))
			if i > 1:
				indices.append_array([0, i - 1, i])
		RenderingServer.canvas_item_add_triangle_array(get_canvas_item(), indices, points, colors)


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv: PackedStringArray = a.trim_prefix("--").split("=", true, 1)
		args[kv[0]] = kv[1] if kv.size() > 1 else ""
	ProjectSettings.set_setting("rendering/2d/batching/shared_polygon_buffers", args.get("shared", "1") != "0")
	get_window().size = RES
	RenderingServer.set_default_clear_color(Color(0.08, 0.09, 0.11))
	var image := Image.create(32, 32, false, Image.FORMAT_RGBA8)
	for y in 32:
		for x in 32:
			image.set_pixel(x, y, Color.WHITE if ((x / 4 + y / 4) & 1) else Color(0.2, 0.4, 0.8))
	texture = ImageTexture.create_from_image(image)
	var large := Large.new()
	large.position = Vector2(RES) * 0.5
	add_child(large)
	items.clear()
	var count := int(args.get("items", "200"))
	var view := SubViewport.new()
	view.size = Vector2i(240, 135)
	view.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	add_child(view)
	for i in count + 40:
		var s := Shape.new()
		s.index = i
		s.bench = self
		var into_view := i % 10 == 9
		var area := Vector2(view.size) if into_view else Vector2(RES)
		s.position = Vector2(fmod(i * 97.3, area.x), fmod(i * 53.7, area.y))
		(view if into_view else self).add_child(s)
		if i < count: # The last 40 are drawn once and kept.
			items.push_back(s)
	for i in int(args.get("still", "0")):
		var s := Shape.new()
		s.index = i
		s.bench = self
		s.position = Vector2(fmod(i * 61.7, RES.x), fmod(i * 37.9, RES.y))
		add_child(s)
		still.push_back(s)
	var shown := Sprite2D.new()
	shown.texture = view.get_texture()
	shown.position = Vector2(140, 90)
	add_child(shown)
	RenderingServer.frame_post_draw.connect(_drawn)


func _process(_delta: float) -> void:
	get_child(0).tick = frame
	get_child(0).queue_redraw()
	for s in items:
		s.tick = frame
		s.visible = (frame / 20 + s.index) % 7 != 0
		s.queue_redraw()


func _drawn() -> void:
	if frame == 20:
		for i in still.size():
			if i % 3 == 0:
				still[i].queue_free()
	if frame == 30:
		usec = Time.get_ticks_usec()
	var shots: PackedStringArray = args.get("shots", "60,150,239").split(",")
	if args.has("out") and shots.has(str(frame)):
		get_viewport().get_texture().get_image().save_png("%s_%d.png" % [args["out"], frame])
	frame += 1
	if frame == int(args.get("frames", "240")):
		print("RESULT frame_ms=%.3f" % ((Time.get_ticks_usec() - usec) / 1000.0 / (frame - 31)))
		get_tree().quit()

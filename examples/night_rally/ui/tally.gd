class_name Tally
extends Node
## Counts what each part of the scene really did, once a lap, and prints one line a part. A part that says 0 is not
## running on this device. The lines also go to tally.csv in the app's documents.

@export var buggy: PhysXVehicle3D
@export var course: RallyCourse
@export var mud: GroundSurface3D
@export var snow_surface: SnowSurface3D
@export var stream: PhysXLiveWater3D
@export var rain: RainFall3D
@export var spray: PhysXGroundGrains3D
@export var smoke: PhysXFlow3D
@export var splash: TyreSplash

var _most := {}
var _along := 0.0
var _driven := 0.0
var _started := 0


func _ready() -> void:
	RenderingServer.viewport_set_measure_render_time(get_viewport().get_viewport_rid(), true)


func _physics_process(_delta: float) -> void:
	_peak("mud moved, m3", mud.get_moved_volume().x)
	_peak("snow pressed, m3", snow_surface.get_moved_volume().x)
	# Wet clay and water each fly in a grains node of their own under the spray.
	var clods := spray.get_mud_grains()
	var drops := spray.get_water_grains()
	_peak("mud clods in the air", clods.get_airborne_count() if clods else 0)
	_peak("mud thrown, m3", clods.get_dug_volume() if clods else 0.0)
	_peak("puddle drops in the air", drops.get_airborne_count() if drops else 0)
	_peak("rain drops drawn", rain.get_visible_drops())
	_peak("water in the stream, m3", stream.get_total_volume())
	_peak("water the tyres threw, m3", splash.get_thrown_volume())
	_peak("mud splats on the body", buggy.get_mud_splat_count())
	_peak("smoke running", 1.0 if smoke.is_running() else 0.0)
	_peak("mud on the graphics chip", 1.0 if mud.is_gpu_active() else 0.0)
	_peak("snow on the graphics chip", 1.0 if snow_surface.is_gpu_active() else 0.0)
	for wheel in 4:
		_peak("deepest wheel in mud, m", buggy.get_wheel_sinkage(wheel))
	var along := course.curve.get_closest_offset(buggy.global_position)
	var lap := course.curve.get_baked_length()
	_driven += fposmod(along - _along + lap * 0.5, lap) - lap * 0.5 if _started > 0 else 0.0
	_along = along
	_started += 1
	if _driven >= lap:
		_driven -= lap
		write()


func write() -> void:
	var file := FileAccess.open("user://tally.csv", FileAccess.WRITE)
	for part: String in _most:
		print("TALLY %s: %.3f" % [part, _most[part]])
		file.store_line("%s,%.4f" % [part.replace(",", ""), _most[part]])
	_most.clear()


func _peak(part: String, value: float) -> void:
	_most[part] = maxf(_most.get(part, 0.0), value)

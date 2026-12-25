extends OmniLight3D
## A marshal's flare: it gutters.

@export var burn := 3.0

var _noise := FastNoiseLite.new()
var _clock := 0.0


func _ready() -> void:
	_noise.seed = int(global_position.x * 10.0)
	_clock = global_position.z


func _process(delta: float) -> void:
	_clock += delta
	light_energy = burn * (1.0 + 0.55 * _noise.get_noise_1d(_clock * 900.0))

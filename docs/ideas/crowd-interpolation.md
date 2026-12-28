# Crowds that move in steps, drawn between them

Status: 28 Dec 2026, built (issue #1245); not timed on a phone or a graphics card.

A game rarely moves a crowd every drawn frame: it thinks 10 or 20 times a second. Placed only then, the figures stutter.
Blended in a script, every figure goes through the script, the server and the bus every frame.

## What others do (read 28 Dec 2026)

The technique is fixed-timestep interpolation: keep the last two states and draw a blend, one step behind.

- **Godot** has it for a `MultiMesh`
  ([physics interpolation](https://docs.godotengine.org/en/latest/tutorials/physics/interpolation/using_physics_interpolation.html)),
  but blends every record on the CPU and uploads them each frame, and doesn't know animated instances.
- **Unity** the same: `GraphicalSmoothingUtility.Interpolate` of
  [Unity Physics](https://docs.unity3d.com/Packages/com.unity.physics@1.3/api/Unity.Physics.GraphicsIntegration.html) on the
  CPU, and snapshot interpolation in [Netcode](https://docs.unity3d.com/Packages/com.unity.netcode@6.5/manual/interpolation.html).
- **Unreal Mass**: developers compare ways to
  [send its transforms](https://forums.unrealengine.com/t/profiling-mass-representation-native-ism-vs-bulk-ism-updates-vs-ndc/2844794)
  to the renderer every frame. No documented way to blend them on the GPU was found, in any engine.

Our crowds already have a GPU pass that places each figure's bones, so the blend goes there.

## Use

```gdscript
func _on_simulation_step():                       # 15 times a second, say
	crowd.advance_animated_instances()            # Where they are becomes where they come from.
	for i in count:
		crowd.set_animated_instance_transform(i, simulation.places[i])

func _process(_delta):
	crowd.animated_instances_fraction = simulation.time_since_step / simulation.step_length
```

With a simulation in `_physics_process()`, the fraction is `Engine.get_physics_interpolation_fraction()`.

- A figure set down somewhere else: `reset_animated_instance_interpolation(i)`. All of them, and the blend off until the next
  step: `reset_animated_instances_interpolation()`.
- New figures, and ones shown or hidden by a scale of zero, jump by themselves.
- `get_animated_instance_drawn_transform(i)` is where a figure is on screen, for handing it to a live skeleton.
- Clip, rate, offset, colour and custom data change at once. The clips run on `animation_time`, smooth as before.

## How

- The server keeps the previous placements (48 bytes a figure) beside the instances. Both are sent at a step only.
- `multimesh_animation.glsl` (compute, and transform feedback on Compatibility) blends: the origin straight, each axis
  straight and brought back to its length. Half a turn has no way to go and takes the nearer end. The cards of far figures
  come from the same function; on Compatibility the CPU lists them and calls `MultiMeshPoseSchedule::blend_placement()`.
- **Motion vectors** need nothing: the last frame's records hold the last blend.
- **Culling**: the crowd's box holds every figure all the way, turns included. Single figures are culled by their records.
- **Fewer poses for far figures** still holds: the schedule counts how far a figure has gone along its step.
- A crowd that never calls `advance_animated_instances()` sends and blends nothing.

## Checked (lavapipe, llvmpipe)

- `states.tscn`, nine cases on each renderer: against figures placed by the script where the blend should be, one step and
  over two, a jump, new ones, shown and hidden ones, both ends out of view, off again, the motion vectors (Forward+), cards.
- `main.gd --steps=15`, 5,041 figures at 60 frames a second: placements sent in 32 of 128 frames. The script takes 0.18 ms a
  frame on average, against 1.96 ms when it blends itself (`--no-between`).
- Unit tests: the blend, the box around every way, and that a figure lags less than its threshold on screen.

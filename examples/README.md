# Examples

Small projects that each show how a scene is put together in Berlenga. Open one in the editor, or run it:

    berlenga --path examples/ship_harbour --import
    berlenga --path examples/ship_harbour

(The first line is needed once, before the first run.)

| Example | What it shows |
|---|---|
| [ship_harbour](ship_harbour) | PhysX, Blast and Flow on a phone: a ship sails one lap of a harbour, past ten stops |

## How an example is laid out

- `project.godot` says at its top what the example is.
- `main.tscn` holds the whole scene. Folders are named after what is in the scene (`ship/`, `harbour/`), not after file
  types.
- The engine's own nodes do the work. A script is there only for what is particular to the example, and starts with one
  line that says what.
- Shapes are made of engine primitives and materials of small shaders, so an example has no models or pictures to
  download.
- `README.md` lists the nodes to look at and what was left out, and why.

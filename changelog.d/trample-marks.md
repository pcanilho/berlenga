### Changed
- GrassField3D, VegetationField3D: a change of the trample map redraws the kept sun shadows of the plants and grass tiles near the texels that changed, and no longer those of every plant within the rect round all of them (the whole map, each frame, when walking beside water). New performance counter `plants_pressed_anew`.

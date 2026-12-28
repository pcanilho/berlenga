### Fixed
- Mobile renderer: materials with subsurface transmittance, such as ears and leaves lit from behind, failed to compile and drew white. The sun, lamps and area lights shine through them now, as on Forward+.
- Mobile renderer: past the cloud shadow map (3 km from the camera) the ground lay in full sun under any overcast, and clouds did not dim the sky's light on the ground.
- Mobile renderer: metal with negative anisotropy reflected the sky the wrong way.
- Mobile renderer: a sun projector showed a wrong rim at its border.
- Clear coat reflected the open sky under thick cloud.

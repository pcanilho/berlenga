### Fixed

- Blended surfaces no longer vanish from the alpha pass when a surface that writes motion vectors (`alpha_motion_vectors`, such as strand hair) is on screen: a render pipeline may now leave some of its pass's colour attachments unwritten, and those attachments are write-masked.

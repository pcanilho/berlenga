### Changed

- Render thread: runs everything queued for it in one go instead of taking a lock around each call, and is no longer woken for every moved object, bone, light parameter or material parameter.

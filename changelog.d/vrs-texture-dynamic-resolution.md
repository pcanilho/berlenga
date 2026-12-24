### Fixed

- Variable rate shading with a texture (`Viewport.VRS_TEXTURE`) under dynamic resolution: the texture now covers the part of the buffers a frame draws, instead of the whole buffers, and follows it when the size moves. A resized window no longer loses the rates in the Once update mode.

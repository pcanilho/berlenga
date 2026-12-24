### Fixed

- Ground pages on Mobile: hidden ground no longer asks for its pages in place of the ground you see, so the ground in view gets its page sooner.
- Mobile: a phone skips hidden surfaces before shading them again. Every streamed material reported the texture detail it needed in every frame, a buffer write that costs tile GPUs their hidden surface removal; each draw now reports when it comes into view and then in one frame of 8, and the camera cut-out is compiled out of every draw it cannot reach.
- Mobile: no holes in the ground behind plants that fade by distance, where the ground was drawn after them.

### Fixed
- Shader baker: Forward+ exports hold the shaders that temporal upscaling, and ambient occlusion over plants, ask for at run time. A first launch no longer compiles them.
- Shader baker: a Forward+ export made on a machine without a graphics card, such as a build server, holds the shaders that players' cards ask for first.

### Added
- Crowds: a project's own shader can draw the cards of far figures (`AnimatedImpostor.material`, `#include "berlenga/crowd_card.gdshaderinc"`), with baked lamps read by world position or a look per figure from `INSTANCE_CUSTOM`. `AnimatedImpostor.bake()` takes standard materials for surfaces whose shader it can't read (#1244).

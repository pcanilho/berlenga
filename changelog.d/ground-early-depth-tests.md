### Fixed

- The ground's colour shader no longer loses early depth tests to its virtual texture page feedback, so ground hidden behind other ground is not shaded. Page requests now come from visible ground only.

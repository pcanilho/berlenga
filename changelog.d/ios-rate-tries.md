### Fixed

- iPhone and iPad: a project no longer stays at 80 or 60 frames per second after a heavy scene when it could reach 120 again. The system slows the GPU down at a held rate, which made light work look too long for a faster one; the next rate is now tried, and given up within a second if it doesn't hold.

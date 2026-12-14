### Added
- Editor freeze watch: with `BERLENGA_FREEZE_WATCH=1` the editor warns about every main-thread stall over half a second (drawing left out) that showed no progress; set to a file path it also samples the stalled stack every 50 ms there (Linux).

### Fixed
- The editor froze silently while a plant field placed itself again after a terrain edit; that now shows a progress dialog, species by species.

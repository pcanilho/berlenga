### Fixed

- Two instances starting on a cold shader cache no longer switch it off for one of them ("Unable to create shader cache
  directory").
- Nor does one of them read a shader file that the other is still writing ("Condition \"header != ...\" is true").

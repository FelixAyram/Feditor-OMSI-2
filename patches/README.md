# openOMSI local changes

`third_party/openOMSI` is the upstream [openOMSI](https://github.com/openOMSI-org/openOMSI) submodule
(AGPL-3.0), pinned at commit `3cfb0ce7a63f6bd15c5e4adb97f4cc46ac422635`. Feditor builds its vehicle and AI
traffic DLL (`omsi_vehicle_ffi.dll`) from it with the changes in `openOMSI-feditor.patch`:

- AI traffic: no endless laps of a roundabout's ring, no U-turns where another way exists, ring cars follow
  each other instead of waiting for room between ring pieces, cars held long at a junction or facing a
  queue on their way take another way out (`consider_detour`), a moving body that crosses a car's way
  counts as longer ahead of it (`body_in_way`: the car brakes and goes behind it instead of driving into
  it), right-before-left at unsigned crossings, shorter accepted gaps at side roads.
- AI traffic, since 1.34: parking along the kerb and in bays, double parking (`curb.rs`), motorbikes, bicycles and electric
  scooters (`two_wheels.rs`), making way for sirens (`emergency.rs`), and the sound of traffic from where it is
  (`omsi-audio`).
- AI traffic, since 1.35: overtaking on the other half of the road, tight gaps and narrow streets (`lateral/overtake.rs`), and
  making room for a bus that turns, with two short beeps of its horn (`make_way.rs`).
- Vehicles: wheels with volume, tyre and suspension of a real bus, physics on a thread of its own (`rigid/volume.rs`,
  `rigid/thread.rs`), and the ground under a wheel taken from the road and not from a wire over it.
- `timetable_run::route` made public for the editor's timetable buses.
- Tests: `ai_traffic/feditor_ring_tests.rs` (a busy and an overloaded three-arm roundabout), `feditor_curb_tests.rs`,
  `feditor_make_way_tests.rs`, `lateral_tests.rs` and `rigid/volume_tests.rs`.

To reproduce the shipped DLL:

    git -C third_party/openOMSI checkout 3cfb0ce7a63f6bd15c5e4adb97f4cc46ac422635
    git -C third_party/openOMSI apply ../../patches/openOMSI-feditor.patch

`openOMSI-1.50-nube.patch` goes on top of the **1.49** state of `openOMSI-feditor.patch` (people and traffic of the 1.50 cloud
branch). `build.bat` applies it; by hand:

    git -C third_party/openOMSI apply ../../patches/openOMSI-1.50-nube.patch

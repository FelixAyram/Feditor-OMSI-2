# openOMSI local changes

`third_party/openOMSI` is the upstream [openOMSI](https://github.com/openOMSI-org/openOMSI) submodule
(AGPL-3.0), pinned at commit `3cfb0ce7a63f6bd15c5e4adb97f4cc46ac422635`. Feditor builds its vehicle and AI
traffic DLL (`omsi_vehicle_ffi.dll`) from it with the changes in `openOMSI-feditor.patch`:

- AI traffic: no endless laps of a roundabout's ring, no U-turns where another way exists, ring cars follow
  each other instead of waiting for room between ring pieces, cars held long at a junction or facing a
  queue on their way take another way out (`consider_detour`), a moving body that crosses a car's way
  counts as longer ahead of it (`body_in_way`: the car brakes and goes behind it instead of driving into
  it), right-before-left at unsigned crossings, shorter accepted gaps at side roads.
- `timetable_run::route` made public for the editor's timetable buses.
- Tests: `ai_traffic/feditor_ring_tests.rs` (a busy and an overloaded three-arm roundabout).

To reproduce the shipped DLL:

    git -C third_party/openOMSI checkout 3cfb0ce7a63f6bd15c5e4adb97f4cc46ac422635
    git -C third_party/openOMSI apply ../../patches/openOMSI-feditor.patch

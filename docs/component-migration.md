# Initial component migration (MAR-122)

Source reference: OpenRoadCode feature/flight-camera at fc93ea03a60c7770a8c8eb09a824b3df26c3c83e.

First slice ports the segment deduplication and maximal nonbranching path algorithm from apps/launchers/state_boundary_overlay.py and bounded snapshot validation from ui/navigation/boundary_overlay_state.py. Core inputs are WGS84 radians; no GeoJSON parsing or engine dependencies yet. Shared edges count distinct regions rather than repeated rings within a region; closed cycles are deterministic. Exact coordinate matching retains the original topology limitation (independently simplified edges may not match). No geographic datasets copied.

CMake builds a static core and synthetic boundary regression executable. Tests are authored, not executed. Pending: GeoJSON adapter and license review, original regression fixture parity, RendererIf, vehicle motion (navigation math ownership review), camera and MapLibre extraction.

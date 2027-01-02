#!/bin/bash
# The parts that do not need Windows, built and tried on Linux:   src/test/linux_tests.sh [online] [room] [mcp] [house] [tune] [clean] [elsewhere] [surface] [server]
# (sanitized: a read out of place stops them). Needs only g++ 12 or later.
cd "$(dirname "$0")/../.." || exit 1
o=${OUT:-$(mktemp -d)}; bad=0
build() { # name, extra flags, files...
  local n=$1 x=$2; shift 2; mkdir -p "$o/$n"; local l=()
  for f in "$@"; do local q="$o/$n/$(echo "$f" | tr / _).o"; l+=("$q"); [ "$q" -nt "$f" ] && [ -z "$ALL" ] && [ -z "$(find include third_party src -newer "$q" -name "*.h*" -print -quit)" ] && continue; case $f in *.c) gcc -O1 -w -c "$f" -o "$q";; *) g++ -std=c++20 -O1 -g -Wall -Wextra -fsanitize=address,undefined $x -Iinclude -c "$f" -o "$q";; esac & done; wait
  g++ -fsanitize=address,undefined "${l[@]}" -pthread -o "$o/$n/run"
}
want() { [ "$#" -eq 1 ] || [[ " ${*:2} " == *" $1 "* ]]; }
p=src/net/online; online=($p/wire.cpp $p/smooth.cpp $p/shape.cpp $p/tail.cpp $p/chat.cpp $p/lobby.cpp $p/play.cpp)
want online "$@" && { build online "" src/test/online_test.cpp "${online[@]}" && "$o/online/run" "$TABLE" || bad=1; }
want room "$@" && { build room "-Isrc/test/posix -w" src/test/coop_loop_test.cpp src/net/coop_session.cpp src/map/map_elsewhere.cpp third_party/miniz/miniz.c "${online[@]}" && timeout 110 "$o/room/run" || bad=1; }
want mcp "$@" && { build mcp "" src/test/mcp_test.cpp src/net/mcp_protocol.cpp src/beamng/bng_json.cpp && "$o/mcp/run" || bad=1; }
want house "$@" && { build house "" src/test/own_building_test.cpp src/editor/own_building.cpp src/o3d/o3d_writer.cpp src/beamng/bng_json.cpp && "$o/house/run" $HOUSES || bad=1; }
want tune "$@" && { build tune "" src/test/vehicle_tune_test.cpp src/editor/vehicle_tune.cpp && "$o/tune/run" || bad=1; }
want clean "$@" && { build clean "" src/test/omsi_cleaner_test.cpp src/editor/omsi_cleaner.cpp && "$o/clean/run" || bad=1; }
want elsewhere "$@" && { build elsewhere "" src/test/map_elsewhere_test.cpp src/map/map_elsewhere.cpp src/editor/omsi_cleaner.cpp && "$o/elsewhere/run" || bad=1; }
want surface "$@" && { build surface "-Isrc" src/test/surface_kind_test.cpp src/material/surface_kind.cpp && "$o/surface/run" || bad=1; }
want server "$@" && { build server "-Isrc/test/posix -include mcp_win.h -w" src/test/mcp_server_test.cpp src/net/mcp_server.cpp src/net/mcp_protocol.cpp src/beamng/bng_json.cpp && timeout 60 "$o/server/run" || bad=1; }
exit $bad

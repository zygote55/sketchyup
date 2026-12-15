#!/usr/bin/env bash
set -euo pipefail
if [[ $# != 1 || ! -d "$1" ]]; then
    echo "Usage: bash tests/wall_graph_spike/run.sh PATH_TO_EXISTING_BUILD" >&2
    exit 2
fi
build="$(cd -- "$1" && pwd)"
here="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"

cache_value() {
    if [[ -f "$build/CMakeCache.txt" ]]; then
        sed -n "s/^$1:[^=]*=//p" "$build/CMakeCache.txt"
    fi
}

cxx="${CXX:-$(cache_value CMAKE_CXX_COMPILER)}"
sanitizer="$(cache_value SKETCHYUP_SANITIZE)"
flags=(-pthread)
if [[ "$sanitizer" == ON || "$(cache_value SKETCHYUP_BUILD_FUZZERS)" == ON ]]; then
    flags+=(-fsanitize=address,undefined)
fi
case "$(uname -s)" in
    Darwin) shared_suffix=dylib ;;
    *) shared_suffix=so ;;
esac

project_suffix=a
core_suffix=a
if [[ "$sanitizer" == ON || "$(cache_value SKETCHYUP_SHARED_LIBS)" == ON ||
      ( ! -f "$build/libclipper2.a" && -f "$build/libclipper2.$shared_suffix" ) ]]; then
    project_suffix="$shared_suffix"
    core_suffix="$shared_suffix"
elif [[ "$(cache_value BUILD_SHARED_LIBS)" == ON ||
        ( ! -f "$build/libsketchyup_core.a" && -f "$build/libsketchyup_core.$shared_suffix" ) ]]; then
    core_suffix="$shared_suffix"
fi
if [[ "$core_suffix" == "$shared_suffix" ]]; then
    flags+=("-Wl,-rpath,$build" "-Wl,-rpath,$build/third_party/manifold")
fi

libraries=(
    "$build/libsketchyup_core.$core_suffix"
    "$build/libclipper2.$project_suffix"
    "$build/third_party/manifold/libsketchyup_manifold.$project_suffix"
    "$build/libsketchyup_terrain_triangulation.$project_suffix"
    "$build/libsketchyup_solar.$core_suffix"
    "$build/libsketchyup_geo.$core_suffix"
    "$build/libsketchyup_parameter_expression.$project_suffix"
)
for library in "${libraries[@]}"; do
    if [[ ! -f "$library" ]]; then
        echo "Missing library in existing build: $library" >&2
        exit 2
    fi
done

work="$(mktemp -d "${TMPDIR:-/tmp}/wall_graph_spike.XXXXXXXX")"
trap 'rm -rf -- "$work"' EXIT
"${cxx:-c++}" -std=c++20 -Wall -Wextra -Wpedantic -I"$repo/src" \
    "${flags[@]}" "$here/spike.cpp" "${libraries[@]}" -o "$work/wall_graph_spike"
"$work/wall_graph_spike"

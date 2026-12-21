#!/usr/bin/env bash
# Run only inside the disposable pinned Arch build container, at /work/package.
set -euo pipefail
[[ -f /.dockerenv && ${SKETCHYUP_PACKAGE_SANDBOX:-} == 1 && $EUID == 0 ]] || {
  echo 'This acceptance script requires the disposable package container.' >&2
  exit 1
}
cd /work/package
# The minimal Arch image excludes documentation. Include it in this disposable
# acceptance environment so the installed API contracts are actually verified.
sed -i '/^[[:space:]]*NoExtract[[:space:]]*=/s@usr/share/doc/\*@@g' /etc/pacman.conf
for attempt in 1 2 3; do
  pacman -S --noconfirm --needed desktop-file-utils xdg-utils perl-file-mimeinfo jq ttf-dejavu && break
  (( attempt < 3 )) || exit 1
  sleep $((attempt * 30))
done
chown -R builder:builder /work/package
# PKGBUILD is this script's one version source; package-source.sh already checked it
# against CMakeLists.txt, and the extracted source is checked again below.
package_version=$(sed -n 's/^pkgver=\([0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\)$/\1/p' PKGBUILD)
package_release=$(sed -n 's/^pkgrel=\([0-9][0-9]*\)$/\1/p' PKGBUILD)
[[ -n $package_version && $package_release =~ ^[1-9][0-9]*$ ]] || {
  echo 'Package acceptance requires an x.y.z pkgver and an integer pkgrel.' >&2
  exit 1
}
# Later pkgrels use the preceding pkgrel, patch releases use the preceding patch,
# and the first pkgrel of x.y.0 uses the newest earlier published package.
# Add each published release to this table, oldest first.
released_packages=(0.1.0-3 1.0.0-1 1.0.1-1 1.1.0-1 1.1.1-1 1.2.0-1 1.3.0-1 1.4.0-1 1.5.0-1 1.6.0-1 1.6.1-1 1.7.0-1 1.8.0-1 1.9.0-1 1.15.0-1 1.16.0-1)
for (( index = 1; index < ${#released_packages[@]}; index++ )); do
  (( $(vercmp "${released_packages[index]}" "${released_packages[index - 1]}") > 0 )) || {
    echo "released_packages is not in vercmp order at ${released_packages[index]}." >&2
    exit 1
  }
done
IFS=. read -r version_major version_minor version_patch <<< "$package_version"
if (( package_release >= 2 )); then
  prior_version=$package_version prior_release=$((package_release - 1))
elif (( version_patch >= 1 )); then
  prior_version=$version_major.$version_minor.$((version_patch - 1)) prior_release=1
else
  prior_package=
  for released in "${released_packages[@]}"; do
    if (( $(vercmp "$released" "$package_version-$package_release") < 0 )); then
      prior_package=$released
    fi
  done
  [[ -n $prior_package ]] || {
    echo "No earlier release is listed for $package_version-$package_release; extend released_packages." >&2
    exit 1
  }
  prior_version=${prior_package%-*} prior_release=${prior_package##*-}
  # A missing table entry would silently skip a release: x.y.0 (y >= 1) must upgrade
  # from the x.(y-1) series.
  IFS=. read -r prior_major prior_minor _ <<< "$prior_version"
  # The intermediate 1.10–1.14 work stayed on development branches.
  [[ $package_version == 1.15.0 && $prior_package == 1.9.0-1 ]] ||
  (( version_minor == 0 || (prior_major == version_major && prior_minor == version_minor - 1) )) || {
    echo "The newest listed release before $package_version-$package_release is $prior_package, not in $version_major.$((version_minor - 1)); extend released_packages." >&2
    exit 1
  }
fi
(( $(vercmp "$package_version-$package_release" "$prior_version-$prior_release") > 0 )) || {
  echo "Package $package_version-$package_release is not newer than $prior_version-$prior_release." >&2
  exit 1
}
source_dir=/work/package/src/sketchyup-$package_version
prior_archive=sketchyup-$prior_version-$prior_release-x86_64.pkg.tar.zst
# Keep a copy of the published CLI available to the candidate tests and to the
# downgrade checks after pacman replaces the installed prior application.
declare -A known_release_sha256=(
  [sketchyup-1.0.0-1-x86_64.pkg.tar.zst]=9405d89c87c27443527973f7637794fe73455e1d4034a71029d7b23c103d57f7
  [sketchyup-1.0.1-1-x86_64.pkg.tar.zst]=91e807851d40525ce5429814f88b59c4fef9321de121f165e9e33429b82869f5
  [sketchyup-1.1.0-1-x86_64.pkg.tar.zst]=e718b8fb0e52bb5ec40b6817b99c92a824242f4a20907a02f50f47e3f0c0d00a
  [sketchyup-1.1.1-1-x86_64.pkg.tar.zst]=58ddfed5332f57fc3cef422d91938337f136f8c5f29fa19003ccec5c9afd9c2b
  [sketchyup-1.2.0-1-x86_64.pkg.tar.zst]=b95fc18909040de68c8c8cb425f1bd01f3573249b48b4c3b61fe0be53d31295d
  [sketchyup-1.3.0-1-x86_64.pkg.tar.zst]=5f5c0cf8ca876d278e375304ff95257ac22decc8dc641096da4c62013cfa833b
  [sketchyup-1.4.0-1-x86_64.pkg.tar.zst]=0d3dd1503fae3ef372956bd40f6d8d0a176d813b4bd8e71595cc978048c4a3d7
  [sketchyup-1.5.0-1-x86_64.pkg.tar.zst]=92c36696e47eddfc5d3fba2d98f8dc56405f737779bc4fafe78f43b4951dd668
  [sketchyup-1.6.0-1-x86_64.pkg.tar.zst]=f701d61f7a45acd8efb243d56871344d0bf357f0cf0090ce0743b6c55baafcad
  [sketchyup-1.6.1-1-x86_64.pkg.tar.zst]=414e7851862af157353ccf1066acce94f4008952b86c06eaa1b7e0773fe05dc9
  [sketchyup-1.7.0-1-x86_64.pkg.tar.zst]=8b51842e3ab746b9b766f0e489d7de5e1a9f9497eea98d316a54759b4cc3170d
  [sketchyup-1.8.0-1-x86_64.pkg.tar.zst]=d44e2f6632712232d889e5deec0e8178cc670df8def1502249a8fb571e21dd34
  [sketchyup-1.9.0-1-x86_64.pkg.tar.zst]=0e1911aa38c1be66d34b5677bf7b8fc007d7713261d8e4e84c693f974f0b0ce2
  [sketchyup-1.15.0-1-x86_64.pkg.tar.zst]=3ece5a8b9e9213c406c10c6c66c64da11657b2a0499c9e35effc31238ac381e6
  [sketchyup-1.16.0-1-x86_64.pkg.tar.zst]=8211d0ac369aa132918260f727d3fa1a6de50a78cdd7c01f2b9b26def4b0e78c
)
prior_release_cli=
if [[ -n ${SKETCHYUP_PRIOR_RELEASE_PACKAGE:-} ]]; then
  release_package=$(realpath -- "$SKETCHYUP_PRIOR_RELEASE_PACKAGE")
  release_sha256=${known_release_sha256[$prior_archive]:-${SKETCHYUP_PRIOR_RELEASE_SHA256:-}}
  [[ -f $release_package && -n $release_sha256 ]] || {
    echo "Prior release package $release_package is missing or has no pinned SHA-256." >&2
    exit 1
  }
  [[ $(sha256sum "$release_package" | cut -d' ' -f1) == "$release_sha256" ]] || {
    echo "Prior release package $release_package does not match the pinned SHA-256 for $prior_archive." >&2
    exit 1
  }
  [[ $(pacman -Qp "$release_package") == "sketchyup $prior_version-$prior_release" ]] || {
    echo "Expected the sketchyup $prior_version-$prior_release application package: $release_package." >&2
    exit 1
  }
  rm -rf /work/prior-release
  install -d /work/prior-release
  bsdtar -xf "$release_package" -C /work/prior-release --exclude '.*'
  prior_release_cli=/work/prior-release/usr/bin/sketchyup-cli
  release_cli_version=$("$prior_release_cli" --version)
  printf 'Prior release %s: %s\n' "$prior_archive" "$release_cli_version"
  candidate_check=()
else
  if [[ $package_version-$package_release == 1.16.0-1 || $package_version-$package_release == 1.16.1-1 ]]; then
    echo "Set SKETCHYUP_PRIOR_RELEASE_PACKAGE to the published $prior_archive for this upgrade." >&2
    exit 1
  fi
  # Other revisions can still exercise package lifecycle hooks with a lower
  # package version built from the same source, once without the IFC helper.
  printf 'Using a same-source prior package; published-release format checks are skipped.\n'
  cp PKGBUILD PKGBUILD.current
  trap 'if [[ -f PKGBUILD.current ]]; then mv PKGBUILD.current PKGBUILD; chown builder:builder PKGBUILD; fi' EXIT
  sed -i -e "s/^pkgver=$package_version$/pkgver=$prior_version/" \
    -e "s/^pkgrel=$package_release$/pkgrel=$prior_release/" \
    -e "s/^_srcname=.*$/_srcname=sketchyup-$package_version/" PKGBUILD
  runuser -u builder -- env CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-1}" \
    SKETCHYUP_PACKAGE_WITHOUT_IFC=1 makepkg --noconfirm --force
  mv PKGBUILD.current PKGBUILD
  chown builder:builder PKGBUILD
  release_package=/work/package/$prior_archive
  candidate_check=(--nocheck)
fi
runuser -u builder -- env CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-1}" \
  SKETCHYUP_PRIOR_CLI="$prior_release_cli" makepkg --noconfirm --force "${candidate_check[@]}"
grep -qx "project(SketchyUp VERSION $package_version LANGUAGES CXX)" "$source_dir/CMakeLists.txt" || {
  echo "CMakeLists.txt in the source archive does not declare version $package_version." >&2
  exit 1
}
pacman -U --noconfirm "$release_package"
[[ $(pacman -Q sketchyup) == "sketchyup $prior_version-$prior_release" ]]
pacman -Qkk sketchyup
if [[ -n $prior_release_cli ]]; then
  cmp "$prior_release_cli" /usr/bin/sketchyup-cli
fi
desktop-file-validate /usr/share/applications/io.sketchyup.SketchyUp.desktop
update-mime-database /usr/share/mime
install -d -o builder -g builder /work/acceptance
cat > /work/acceptance/launch.sh <<'LAUNCH'
#!/usr/bin/env bash
set -euo pipefail
export PATH=/usr/bin/vendor_perl:$PATH
export XDG_CONFIG_HOME=/work/acceptance/config
export XDG_DATA_HOME=/work/acceptance/data
export XDG_CACHE_HOME=/work/acceptance/cache
export XDG_RUNTIME_DIR=/work/acceptance/runtime
mkdir -p "$XDG_CONFIG_HOME/SketchyUp" "$XDG_DATA_HOME/SketchyUp" "$XDG_CACHE_HOME/SketchyUp" "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
printf '[General]\npackageSentinel=retain\ntheme=1\ninterfaceTextPercent=150\nreducedMotion=true\nrecoverySeconds=0\nfieldOfView=67\n' > "$XDG_CONFIG_HOME/SketchyUp/SketchyUp.conf"
printf 'retain-data\n' > "$XDG_DATA_HOME/SketchyUp/sentinel"
printf 'retain-cache\n' > "$XDG_CACHE_HOME/SketchyUp/sentinel"
sketchyup-cli --script "$SKETCHYUP_SOURCE_DIR/examples/room-shell.json" --output '/work/acceptance/Room model.sketchyup' > /work/acceptance/created.json
sketchyup-cli --input '/work/acceptance/Room model.sketchyup' > /work/acceptance/expected.json
[[ $(xdg-mime query filetype '/work/acceptance/Room model.sketchyup') == application/x-sketchyup ]]
cp '/work/acceptance/Room model.sketchyup' /work/acceptance/no-extension
[[ $(xdg-mime query filetype /work/acceptance/no-extension) == application/x-sketchyup ]]
xdg-mime default io.sketchyup.SketchyUp.desktop application/x-sketchyup
[[ $(xdg-mime query default application/x-sketchyup) == io.sketchyup.SketchyUp.desktop ]]
mkdir -p /work/acceptance/bin
# Preserve the installed desktop entry and its %f expansion. The test PATH shim
# adds only capture/exit behavior to the actual installed application.
cat > /work/acceptance/bin/sketchyup <<'WRAPPER'
#!/usr/bin/env bash
printf '%s\n' "$@" > /work/acceptance/launcher-args.txt
exec /usr/bin/sketchyup "$@" --capture /work/acceptance/launcher.png > /work/acceptance/launcher.json 2> /work/acceptance/launcher.stderr
WRAPPER
chmod +x /work/acceptance/bin/sketchyup
export PATH=/work/acceptance/bin:$PATH
export QT_QPA_PLATFORM=xcb LIBGL_ALWAYS_SOFTWARE=1
: > /work/acceptance/launcher.json
gio launch /usr/share/applications/io.sketchyup.SketchyUp.desktop '/work/acceptance/Room model.sketchyup'
for attempt in {1..300}; do
  [[ -s /work/acceptance/launcher.json ]] && break
  sleep .1
done
[[ $(cat /work/acceptance/launcher-args.txt) == '/work/acceptance/Room model.sketchyup' ]]
[[ -s /work/acceptance/launcher.png ]]
jq -e --slurpfile expected /work/acceptance/expected.json \
  '.passed and .documentId == $expected[0].documentId and .revision == $expected[0].revision and .bodies == ($expected[0].bodies | length)' \
  /work/acceptance/launcher.json
LAUNCH
chmod +x /work/acceptance/launch.sh
runuser -u builder -- env SKETCHYUP_SOURCE_DIR="$source_dir" xvfb-run -a /work/acceptance/launch.sh
cp /work/acceptance/config/SketchyUp/SketchyUp.conf /work/acceptance/preferences-before-upgrade.conf
cp '/work/acceptance/Room model.sketchyup' /work/acceptance/room-before-upgrade.sketchyup
pacman -U --noconfirm "sketchyup-$package_version-$package_release-x86_64.pkg.tar.zst"
pacman -Qkk sketchyup
[[ $(pacman -Q sketchyup) == "sketchyup $package_version-$package_release" ]]
desktop-file-validate /usr/share/applications/io.sketchyup.SketchyUp.desktop
test -s /usr/share/doc/sketchyup/decisions/0029-native-mcp.md
QT_QPA_PLATFORM=offscreen sketchyup --mcp-inspection-capabilities | jq -S . > /work/package/mcp-native-installed.json
jq -S . /usr/share/doc/sketchyup/api/mcp-native-2026-07-28.json > /work/package/mcp-native-schema.json
cmp /work/package/mcp-native-installed.json /work/package/mcp-native-schema.json
test -s /usr/share/doc/sketchyup/decisions/0028-local-mcp.md
sketchyup-cli --mcp-capabilities | jq -S . > /work/package/mcp-installed.json
jq -S . /usr/share/doc/sketchyup/api/mcp-2026-07-28.json > /work/package/mcp-schema.json
cmp /work/package/mcp-installed.json /work/package/mcp-schema.json
test -s /usr/share/doc/sketchyup/decisions/0027-transaction-recipes.md
sketchyup-cli --recipe-capabilities | jq -S . > /work/package/recipe-installed.json
jq -S . /usr/share/doc/sketchyup/api/recipe-v1.json > /work/package/recipe-schema.json
cmp /work/package/recipe-installed.json /work/package/recipe-schema.json
test -s /usr/share/doc/sketchyup/decisions/0026-headless-session.md
sketchyup-cli --session-capabilities | jq -S . > /work/package/headless-installed.json
jq -S . /usr/share/doc/sketchyup/api/headless-session-v1.json > /work/package/headless-schema.json
cmp /work/package/headless-installed.json /work/package/headless-schema.json
test -s /usr/share/doc/sketchyup/api/transactions-v1.json
test -s /usr/share/doc/sketchyup/decisions/0025-transaction-dispatch.md
sketchyup-cli --capabilities | jq -S '.transactions' > /work/package/transactions-installed.json
jq -S . /usr/share/doc/sketchyup/api/transactions-v1.json > /work/package/transactions-schema.json
cmp /work/package/transactions-installed.json /work/package/transactions-schema.json
test -s /usr/share/doc/sketchyup/api/inspection-v1.json
test -s /usr/share/doc/sketchyup/api/inspection-session-v1.json
test -s /usr/share/doc/sketchyup/decisions/0019-bounded-inspection.md
sketchyup-cli --capabilities | jq -S '.inspection' > /work/package/inspection-installed.json
jq -S . /usr/share/doc/sketchyup/api/inspection-v1.json > /work/package/inspection-schema.json
cmp /work/package/inspection-installed.json /work/package/inspection-schema.json
sketchyup-cli --capabilities | jq -S '.inspectionSession' > /work/package/session-installed.json
jq -S . /usr/share/doc/sketchyup/api/inspection-session-v1.json > /work/package/session-schema.json
cmp /work/package/session-installed.json /work/package/session-schema.json
test -s /usr/share/doc/sketchyup/decisions/0021-desktop-inspection.md
QT_QPA_PLATFORM=offscreen sketchyup --inspection-capabilities | jq -S . > /work/package/desktop-inspection-installed.json
jq -S . /usr/share/doc/sketchyup/api/inspection-desktop-v1.json > /work/package/desktop-inspection-schema.json
cmp /work/package/desktop-inspection-installed.json /work/package/desktop-inspection-schema.json
runuser -u builder -- env -u DISPLAY -u WAYLAND_DISPLAY -u QT_QPA_PLATFORM \
  sketchyup-cli --recipe /usr/share/doc/sketchyup/examples/transaction-face-recipe.json \
  --new --output /work/acceptance/recipe.sketchyup --outcomes /work/acceptance/recipe-outcomes \
  > /work/acceptance/recipe.jsonl
jq -e 'select(.id == "measurement") | .ok and (.result.data.area == 6)' /work/acceptance/recipe.jsonl
runuser -u builder -- env -u DISPLAY -u WAYLAND_DISPLAY -u QT_QPA_PLATFORM \
  sketchyup-cli --recipe /usr/share/doc/sketchyup/examples/room-window-resize-recipe-v1.json \
  --new --output /work/acceptance/recipe-room.sketchyup --outcomes /work/acceptance/recipe-room-outcomes \
  > /work/acceptance/recipe-room.jsonl
jq -e 'select(.id == "resize_draw") | .ok and (.result.createdIds.recipeOperations[0].outerWidth == 1.4) and .result.createdIds.recipeOperations[0].madeUnique' /work/acceptance/recipe-room.jsonl
runuser -u builder -- env -u DISPLAY -u WAYLAND_DISPLAY -u QT_QPA_PLATFORM \
  sketchyup-cli --input /work/acceptance/recipe-room.sketchyup \
  --export-glb /work/acceptance/glb \
  --render-settings /usr/share/doc/sketchyup/examples/render-settings-v1.json \
  > /work/acceptance/glb.json
python - <<'PYGLB'
import hashlib, json
from pathlib import Path
root = Path('/work/acceptance/glb')
manifest = json.loads((root / 'manifest.json').read_text())
assert manifest['revision'] == '2' and manifest['units'] == 'm'
assert hashlib.sha256((root / 'scene.glb').read_bytes()).hexdigest() == manifest['scene']['sha256']
PYGLB
# ADR 0166 §6.1 (R094.f): the package installs the six configurable assemblies, built at
# package build time from resources/assemblies, as component bundles the desktop reads.
assemblies=(interior-door casement-window dining-table bookshelf base-cabinet straight-stair)
[[ $(find /usr/share/sketchyup/assemblies -maxdepth 1 -type f -name '*.sketchylib' | wc -l) == "${#assemblies[@]}" ]]
for assembly in "${assemblies[@]}"; do
  bundle=/usr/share/sketchyup/assemblies/$assembly.sketchylib
  [[ -s $bundle && -r $bundle && $(head -c 6 "$bundle") == SKYLIB ]]
  [[ $(pacman -Qoq "$bundle") == sketchyup ]]
  # The installed bytes are the ones the packaged CLI builds from the packaged source.
  runuser -u builder -- sketchyup-cli --build-assembly "$source_dir/resources/assemblies/$assembly.json" \
    "/work/acceptance/$assembly.sketchylib" > /dev/null
  cmp "$bundle" "/work/acceptance/$assembly.sketchylib"
done
printf 'Installed %s configurable assemblies, byte-identical to a rebuild from their sources.\n' "${#assemblies[@]}"
[[ $(runuser -u builder -- sketchyup-cli --version) == "sketchyup-cli $package_version" ]]
if [[ -n $prior_release_cli ]]; then
  # The released CLI refuses, unchanged, every retained fixture newer than it reads, opens
  # unchanged a georeferenced save, and accepts a sheet-free save from the candidate.
  prior_reads=$("$prior_release_cli" --format-capabilities | jq -e '.readDocumentVersions | max')
  if [[ $prior_version-$prior_release == 1.15.0-1 || $prior_version-$prior_release == 1.16.0-1 ]]; then
    (( prior_reads >= 37 ))
  fi
  install -d -o builder -g builder /work/acceptance/prior-release
  newer_fixtures=0
  for fixture in "$source_dir"/tests/fixtures/*.sketchyup; do
    fixture_version=$(python - "$fixture" <<'PYVERSION'
import json, struct, sys
data = open(sys.argv[1], 'rb').read()
length = struct.unpack_from('<I', data, 12)[0]
encoding = json.loads(data[16:16 + length])['chunks'][0]['encoding']
print(int(encoding.removeprefix('json-v')))
PYVERSION
)
    (( fixture_version > prior_reads )) || continue
    copy=/work/acceptance/prior-release/$(basename "$fixture")
    cp "$fixture" "$copy"
    if runuser -u builder -- "$prior_release_cli" --validate-native "$copy" > /dev/null 2> "$copy.stderr"; then
      echo "Prior release accepted newer schema $fixture_version: $fixture" >&2
      exit 1
    fi
    jq -e '.status == "failed"' "$copy.stderr" > /dev/null
    cmp "$fixture" "$copy"
    newer_fixtures=$((newer_fixtures + 1))
  done
  sheet_free=/work/acceptance/prior-release/sheet-free.sketchyup
  runuser -u builder -- sketchyup-cli --script "$source_dir/examples/saved-scenes.json" \
    --output "$sheet_free" > /dev/null
  runuser -u builder -- "$prior_release_cli" --validate-native "$sheet_free" |
    jq -e --argjson reads "$prior_reads" '.valid and .documentVersion <= $reads' > /dev/null
  # Preserve the schema-35 georeferenced reference-image regression.
  reference_save=/work/acceptance/prior-release/reference-geo.sketchyup
  runuser -u builder -- sketchyup-cli --import-reference-image "$source_dir/tests/fixtures/reference/north-up.png" \
    --reference-zone 30N --output "$reference_save" > /dev/null
  runuser -u builder -- sketchyup-cli --validate-native "$reference_save" |
    jq -e '.valid and .documentVersion == 35' > /dev/null
  cp "$reference_save" "$reference_save.before"
  runuser -u builder -- "$prior_release_cli" --validate-native "$reference_save" > /dev/null
  cmp "$reference_save" "$reference_save.before"
  # The R110 unique-geometry regression uses 17 copies of a 9,000-point face
  # to test reading a file with 153,000 unique vertices without modifying it.
  over_script=/work/acceptance/prior-release/over-unique-limit.json
  over_save=/work/acceptance/prior-release/over-unique-limit.sketchyup
  python - "$over_script" <<'PYOVER'
import json, math, sys
loop = []
for point in range(9000):
    angle = 2.0 * math.pi * point / 9000.0
    loop.append([round(100.0 * math.cos(angle), 4), round(100.0 * math.sin(angle), 4), 0])
steps = [
    {"command": "geometry.face", "name": "Dense face", "loops": [loop]},
    {"command": "geometry.array_selection", "entities": [{"body": "1", "kind": "context", "entity": "0"}],
     "mode": "linear", "delta": [300, 0, 0], "count": 16},
]
with open(sys.argv[1], 'w') as handle:
    json.dump(steps, handle)
PYOVER
  runuser -u builder -- sketchyup-cli --script "$over_script" --output "$over_save" > /dev/null
  runuser -u builder -- sketchyup-cli --validate-native "$over_save" |
    jq -e '.valid and .bodies == 17 and .documentVersion == 26' > /dev/null
  cp "$over_save" "$over_save.before"
  runuser -u builder -- "$prior_release_cli" --validate-native "$over_save" > /dev/null
  cmp "$over_save" "$over_save.before"
  printf '\nPrior release opened the 153,000-vertex model unchanged.\n'
  # The R112 GLB regression checks that the released CLI opens and exports
  # 17 placements of a 9,000-sided prism without modifying the source file.
  # One generator writes the test models below: "prism" places a 9,000-sided prism count times; "unique" makes a
  # 9,000-vertex face and copies its body count times.
  model_script=/work/acceptance/prior-release/prism-17.json
  export_save=/work/acceptance/prior-release/prism-17.sketchyup
  python - "$model_script" prism 17 <<'PYMODEL'
import json, math, sys
path, kind, count = sys.argv[1], sys.argv[2], int(sys.argv[3])
def dense(sides):
    loop = []
    for point in range(sides):
        angle = 2.0 * math.pi * point / sides
        loop.append([round(100.0 * math.cos(angle), 4), round(100.0 * math.sin(angle), 4), 0])
    return loop
if kind == 'unique':
    steps = [
        {"command": "geometry.face", "name": "Dense face", "loops": [dense(9000)]},
        {"command": "geometry.array_selection", "entities": [{"body": "1", "kind": "context", "entity": "0"}],
         "mode": "linear", "delta": [300, 0, 0], "count": count},
    ]
else:
    steps = [
        {"command": "geometry.face", "name": "Prism", "loops": [dense(9000)]},
        {"command": "geometry.push_pull", "body": "1", "face": "9001", "distance": 50},
        {"command": "component.create", "body": "1", "name": "Prism"},
    ]
    for index in range(count):
        steps.append({"command": "component.instance", "definition": "1",
                      "matrix": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 300.0 * index, 0, 0, 1]})
with open(path, 'w') as handle:
    json.dump(steps, handle)
PYMODEL
  runuser -u builder -- sketchyup-cli --script "$model_script" --output "$export_save" > /dev/null
  runuser -u builder -- sketchyup-cli --validate-native "$export_save" |
    jq -e '.valid and .documentVersion == 26 and .bodies == 36' > /dev/null
  cp "$export_save" "$export_save.before"
  runuser -u builder -- "$prior_release_cli" --validate-native "$export_save" > /dev/null
  cmp "$export_save" "$export_save.before"
  runuser -u builder -- "$prior_release_cli" --input "$export_save" --export-glb /work/acceptance/prior-release/prism-17-glb > /dev/null
  jq -e '.visibleTriangles == 598212' /work/acceptance/prior-release/prism-17-glb/manifest.json > /dev/null
  test -s /work/acceptance/prior-release/prism-17-glb/scene.glb
  cmp "$export_save" "$export_save.before"
  printf 'Prior release opened the 17-placement prism model unchanged and exported its GLB (598,212 triangles).\n'
  # Check both wall schemas against the published reader. In particular, 1.15.0 and 1.16.0
  # must open both while 1.9.0 must refuse them. Either outcome leaves the bytes intact.
  wall_save=/work/acceptance/prior-release/walls.sketchyup
  runuser -u builder -- sketchyup-cli --script "$source_dir/examples/wall-plan.json" \
    --output "$wall_save" > /dev/null
  for schema in 36 37; do
    save=$wall_save
    if [[ $schema == 37 ]]; then
      save=/work/acceptance/prior-release/rules.sketchyup
      install -o builder -g builder -m600 /usr/share/doc/sketchyup/examples/architecture-plan.sketchyup "$save"
    fi
    runuser -u builder -- sketchyup-cli --validate-native "$save" |
      jq -e --argjson v "$schema" '.valid and .documentVersion == $v' > /dev/null
    cp "$save" "$save.before"
    if (( schema <= prior_reads )); then
      runuser -u builder -- "$prior_release_cli" --validate-native "$save" |
        jq -e --argjson v "$schema" '.valid and .documentVersion == $v' > /dev/null
      result=opened
    else
      rc=0
      runuser -u builder -- "$prior_release_cli" --validate-native "$save" > /dev/null 2> "$save.stderr" || rc=$?
      [[ $rc == 1 ]]
      jq -e '.status == "failed" and (.error | length > 0)' "$save.stderr" > /dev/null
      result=refused
    fi
    cmp "$save" "$save.before"
    printf 'Prior release %s schema %s unchanged.\n' "$result" "$schema"
  done
  check_shared_limits() {
    cp "$1" "$1.before"
    runuser -u builder -- "$prior_release_cli" --validate-native "$1" | jq -e '.valid' > /dev/null
    cmp "$1" "$1.before"
  }
  # 1. 1,025 component definitions. The CLI takes 100 commands a batch, so the model is
  #    built in batches, each saved and read by the next.
  defs_dir=/work/acceptance/prior-release/defs
  install -d -o builder -g builder "$defs_dir"
  python - "$defs_dir" <<'PYDEFS'
import json, os, sys
out = sys.argv[1]
steps = []
for index in range(1025):
    side = 1.0 + 0.01 * index
    x = 20.0 * index
    loop = [[x, 0, 0], [round(x + side, 4), 0, 0], [round(x + side, 4), round(side, 4), 0], [x, round(side, 4), 0]]
    steps.append({"command": "geometry.face", "name": "Cell %d" % (index + 1), "loops": [loop]})
for index in range(1025):
    steps.append({"command": "component.create", "body": str(index + 1), "name": "Cell %d" % (index + 1)})
for number, start in enumerate(range(0, len(steps), 100)):
    with open(os.path.join(out, 'defs-%02d.json' % number), 'w') as handle:
        json.dump(steps[start:start + 100], handle)
PYDEFS
  defs_save=/work/acceptance/prior-release/defs-1025.sketchyup
  previous=
  for batch in "$defs_dir"/defs-*.json; do
    next=${batch%.json}.sketchyup
    if [[ -z $previous ]]; then
      runuser -u builder -- sketchyup-cli --script "$batch" --output "$next" > /dev/null
    else
      runuser -u builder -- sketchyup-cli --input "$previous" --script "$batch" --output "$next" > /dev/null
    fi
    previous=$next
  done
  cp "$previous" "$defs_save"
  runuser -u builder -- sketchyup-cli --validate-native "$defs_save" |
    jq -e '.valid and .documentVersion == 26 and .bodies == 2050' > /dev/null
  check_shared_limits "$defs_save"
  # 2. More than 300,000 unique vertices: 34 bodies of 9,000 vertices (306,000).
  unique_script=/work/acceptance/prior-release/unique-306k.json
  unique_save=/work/acceptance/prior-release/unique-306k.sketchyup
  python - "$unique_script" unique 33 <<'PYMODEL'
import json, math, sys
path, kind, count = sys.argv[1], sys.argv[2], int(sys.argv[3])
loop = []
for point in range(9000):
    angle = 2.0 * math.pi * point / 9000.0
    loop.append([round(100.0 * math.cos(angle), 4), round(100.0 * math.sin(angle), 4), 0])
steps = [
    {"command": "geometry.face", "name": "Dense face", "loops": [loop]},
    {"command": "geometry.array_selection", "entities": [{"body": "1", "kind": "context", "entity": "0"}],
     "mode": "linear", "delta": [300, 0, 0], "count": count},
]
with open(path, 'w') as handle:
    json.dump(steps, handle)
PYMODEL
  runuser -u builder -- sketchyup-cli --script "$unique_script" --output "$unique_save" > /dev/null
  runuser -u builder -- sketchyup-cli --validate-native "$unique_save" |
    jq -e '.valid and .bodies == 34 and .documentVersion == 26' > /dev/null
  check_shared_limits "$unique_save"
  # 3. More than 600,000 materialized vertices: 34 placements of an 18,000-vertex prism (612,000).
  placed_script=/work/acceptance/prior-release/placed-612k.json
  placed_save=/work/acceptance/prior-release/placed-612k.sketchyup
  python - "$placed_script" prism 34 <<'PYMODEL'
import json, math, sys
path, kind, count = sys.argv[1], sys.argv[2], int(sys.argv[3])
loop = []
for point in range(9000):
    angle = 2.0 * math.pi * point / 9000.0
    loop.append([round(100.0 * math.cos(angle), 4), round(100.0 * math.sin(angle), 4), 0])
steps = [
    {"command": "geometry.face", "name": "Prism", "loops": [loop]},
    {"command": "geometry.push_pull", "body": "1", "face": "9001", "distance": 50},
    {"command": "component.create", "body": "1", "name": "Prism"},
]
for index in range(count):
    steps.append({"command": "component.instance", "definition": "1",
                  "matrix": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 300.0 * index, 0, 0, 1]})
with open(path, 'w') as handle:
    json.dump(steps, handle)
PYMODEL
  runuser -u builder -- sketchyup-cli --script "$placed_script" --output "$placed_save" > /dev/null
  runuser -u builder -- sketchyup-cli --validate-native "$placed_save" |
    jq -e '.valid and .documentVersion == 26' > /dev/null
  check_shared_limits "$placed_save"
  printf 'Prior release opened the 1,025-definition, 306,000-unique-vertex and 612,000-materialized-vertex models unchanged.\n'
  printf 'Prior release reads schemas up to %s: refused %s newer fixtures unchanged, opened unchanged this package'"'"'s schema-35 reference-image save, and accepted its sheet-free save.\n' \
    "$prior_reads" "$newer_fixtures"
fi
runuser -u builder -- sketchyup-cli --input '/work/acceptance/Room model.sketchyup' > /work/acceptance/reopened.json
cmp /work/acceptance/expected.json /work/acceptance/reopened.json
cmp /work/acceptance/room-before-upgrade.sketchyup '/work/acceptance/Room model.sketchyup'
runuser -u builder -- python "$source_dir/scripts/verify-installed-migrations.py" \
  --cli /usr/bin/sketchyup-cli \
  --fixtures "$source_dir/tests/fixtures" \
  --output /work/acceptance/migrations
runuser -u builder -- env XDG_CONFIG_HOME=/work/acceptance/config \
  XDG_DATA_HOME=/work/acceptance/data XDG_CACHE_HOME=/work/acceptance/cache \
  QT_QPA_PLATFORM=xcb LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a timeout 40s sketchyup --smoke > /work/acceptance/upgraded-smoke.json
python - <<'PYPREFS'
import configparser
before, after = configparser.ConfigParser(), configparser.ConfigParser()
before.read('/work/acceptance/preferences-before-upgrade.conf')
after.read('/work/acceptance/config/SketchyUp/SketchyUp.conf')
for key in ('packageSentinel', 'theme', 'interfaceTextPercent', 'reducedMotion', 'recoverySeconds', 'fieldOfView'):
    if before['General'][key] != after['General'][key]:
        raise SystemExit('Upgrade changed preference: ' + key)
PYPREFS
# ADR 0171 decision 22 (R097.a): sketchyup-ifc is a separate package from the same PKGBUILD. The
# application package carries none of IfcOpenShell or OpenCASCADE; the second package installs
# the helper and the private libraries in /usr/lib/sketchyup and nothing links them but the helper.
ifc_package=sketchyup-ifc-$package_version-$package_release-x86_64.pkg.tar.zst
[[ -s $ifc_package ]]
# (into a variable first: with pipefail, grep -q closing the pipe early could hide a match)
base_files=$(pacman -Qlq sketchyup)
if grep -qE 'ifcopenshell|libTK|sketchyup-ifc-worker|IfcOpenShell|OpenCASCADE|IFC-SOURCE|STEP-SOURCE' <<< "$base_files"; then
  echo 'The sketchyup package contains IfcOpenShell or OpenCASCADE files.' >&2
  exit 1
fi
pacman -U --noconfirm "$ifc_package"
pacman -Qkk sketchyup-ifc
[[ $(pacman -Q sketchyup-ifc) == "sketchyup-ifc $package_version-$package_release" ]]
[[ $(runuser -u builder -- /usr/lib/sketchyup/sketchyup-ifc-worker --version) == "sketchyup-ifc-worker $package_version" ]]
runuser -u builder -- /usr/lib/sketchyup/sketchyup-ifc-worker --probe > /work/acceptance/ifc-probe.json
jq -e --arg v "$package_version" '.worker.version == $v and .ifcopenshell.version == "0.9.0"
  and .kernelAvailable and .kernelStatus == "available"
  and ([.schemas[] | select(.available)] | length == 3)
  and ([.loadedLibraries[] | select(test("ifcopenshell|libTK"))] | all(startswith("/usr/lib/sketchyup/")))' \
  /work/acceptance/ifc-probe.json > /dev/null
# L1 to L6 of ADR 0171 section 6.3 on the installed files: the application, the CLI and every other
# worker have no dynamic dependency on IfcOpenShell or OpenCASCADE; RUNPATH $ORIGIN and a replaced
# copy of the libraries; the notices and the source offer; no GPL-3.0-or-later library; and the
# kernel plugin reports "kernel unavailable" (no abort) when it or any OpenCASCADE library is gone.
runuser -u builder -- python -I "$source_dir/scripts/verify-ifc-library.py" package --prefix /usr \
  --other-executables /usr/bin/sketchyup /usr/bin/sketchyup-cli \
  /usr/lib/sketchyup/sketchyup-extension-worker /usr/lib/sketchyup/sketchyup-text-worker
# L3 (the pin) and L4 (dependencies.json, the PKGBUILD licences, the notice lines) on the source archive.
runuser -u builder -- python -I "$source_dir/scripts/verify-ifc-library.py" source \
  --source-dir "$source_dir" --pkgbuild /work/package/PKGBUILD
# R102.d (ADR 0176 section 9): the SketchUp helper, in the main package. L1 by symbols needs the
# unstripped files, which makepkg strips from the installed package, so the install check reads the
# build tree the package was made from. The installed package is checked by its dynamic linkage
# (L1 and L2 by DT_NEEDED and ldd) and its notices and source record (L3).
runuser -u builder -- python -I "$source_dir/scripts/verify-skp-library.py" install \
  --cmake /usr/bin/cmake --build-dir /work/package/src/build
runuser -u builder -- python -I "$source_dir/scripts/verify-skp-library.py" package --prefix /usr
runuser -u builder -- python -I "$source_dir/scripts/verify-skp-library.py" source \
  --source-dir "$source_dir" --pkgbuild /work/package/PKGBUILD
# The API probe against the installed helper: units, voids, colours and failures as the library really behaves.
runuser -u builder -- python -I "$source_dir/tests/ifc_worker_probe_tests.py" \
  /usr/lib/sketchyup/sketchyup-ifc-worker "$source_dir/tests/fixtures/ifc"
{
  printf 'Package sizes (compressed file, installed):\n'
  ls -l -- sketchyup-*"$package_version-$package_release"-x86_64.pkg.tar.zst
  pacman -Qi sketchyup sketchyup-ifc | grep -E '^(Name|Version|Installed Size|Depends On|Licenses)'
  printf 'Private directory /usr/lib/sketchyup:\n'
  du -sh /usr/lib/sketchyup
  du -ch /usr/lib/sketchyup/libifcopenshell* /usr/lib/sketchyup/ifcopenshell_* | tail -1
  du -ch /usr/lib/sketchyup/libTK*.so.* | tail -1
} | tee /work/acceptance/package-sizes.txt
pacman -Qlq sketchyup-ifc > /work/acceptance/ifc-owned-paths.txt
pacman -R --noconfirm sketchyup-ifc
while IFS= read -r path; do
  [[ $path == */ ]] || [[ ! -e $path && ! -L $path ]]
done < /work/acceptance/ifc-owned-paths.txt
[[ ! -e /usr/lib/sketchyup/sketchyup-ifc-worker && -e /usr/lib/sketchyup/sketchyup-text-worker ]]
[[ $(pacman -Q sketchyup) == "sketchyup $package_version-$package_release" ]]
pacman -Qlq sketchyup > /work/acceptance/package-owned-paths.txt
pacman -R --noconfirm sketchyup
while IFS= read -r path; do
  [[ $path == */ ]] || [[ ! -e $path && ! -L $path ]]
done < /work/acceptance/package-owned-paths.txt
[[ ! -e /usr/bin/sketchyup && ! -e /usr/bin/sketchyup-cli ]]
[[ ! -e /usr/share/doc/sketchyup/api/mcp-native-2026-07-28.json ]]
[[ ! -e /usr/share/doc/sketchyup/decisions/0029-native-mcp.md ]]
[[ ! -e /usr/share/doc/sketchyup/api/mcp-2026-07-28.json ]]
[[ ! -e /usr/share/doc/sketchyup/decisions/0028-local-mcp.md ]]
[[ ! -e /usr/share/doc/sketchyup/api/recipe-v1.json ]]
[[ ! -e /usr/share/doc/sketchyup/decisions/0027-transaction-recipes.md ]]
[[ ! -e /usr/share/doc/sketchyup/examples/transaction-face-recipe.json ]]
[[ ! -e /usr/share/doc/sketchyup/api/headless-session-v1.json ]]
[[ ! -e /usr/share/doc/sketchyup/decisions/0026-headless-session.md ]]
[[ ! -e /usr/share/doc/sketchyup/api/transactions-v1.json ]]
[[ ! -e /usr/share/doc/sketchyup/decisions/0025-transaction-dispatch.md ]]
[[ ! -e /usr/share/doc/sketchyup/api/inspection-v1.json ]]
[[ ! -e /usr/share/doc/sketchyup/api/inspection-desktop-v1.json ]]
[[ ! -e /usr/share/doc/sketchyup/api/inspection-session-v1.json ]]
[[ ! -e /usr/share/applications/io.sketchyup.SketchyUp.desktop ]]
[[ ! -e /usr/share/icons/hicolor/scalable/apps/io.sketchyup.SketchyUp.svg ]]
[[ ! -e /usr/share/mime/packages/io.sketchyup.SketchyUp.xml ]]
[[ ! -e /usr/share/sketchyup/assemblies ]]
[[ -s '/work/acceptance/Room model.sketchyup' ]]
[[ -s /work/acceptance/migrations/m4-complete-v11.sketchyup/migrated.sketchyup ]]
jq -e '.passed and (.fixtures | length >= 20)' /work/acceptance/migrations/report.json
grep -q packageSentinel=retain /work/acceptance/config/SketchyUp/SketchyUp.conf
grep -q retain-data /work/acceptance/data/SketchyUp/sentinel
grep -q retain-cache /work/acceptance/cache/SketchyUp/sentinel
printf 'Install, desktop launch, MIME, upgrade, reopen and removal acceptance passed.\n'

[[ ! -e /usr/share/doc/sketchyup/examples/room-window-resize-recipe-v1.json ]]

[[ ! -e /usr/share/doc/sketchyup/examples/render-settings-v1.json ]]

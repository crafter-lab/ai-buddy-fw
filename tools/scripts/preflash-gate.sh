#!/usr/bin/env bash
# Offline factory build and pixel-exact host regression gate. Requires the
# private sim-054 harness, the offline IDF dependency tree, Ninja and odiff.
# Usage: preflash-gate.sh [commit [scratch-parent [extras.tsv]]]
# WORKTREE selects the repository; both builds use its committed snapshot.
# SCRATCH_DIR, COMMIT and ALLOWLIST are the corresponding environment defaults.
# Each allowlist line is a normalized frame stem, a tab, and a reason. A reason starting
# with "changed:" also waives a FAIL row for that exact stem (an intentional redesign of a
# golden frame); every waived row is printed with its reason and diff size in gate-check.txt.
# Optional extra scenarios (SIM_DIR/scenario/ab_scenario_056.cpp, ...) listed in EXTRA_SCENARIOS
# (space separated, default: ab_scenario_056.cpp and ab_scenario_058.cpp (058 repeats every 057 frame) when present) add new frames to the run.
# Heap guard: simulator stdout is saved to report/sim-*.log and scanned, plus
# any device or QEMU serial captures listed in HEAP_LOG (colon-separated paths).
# The gate fails when the lowest minimum internal heap is below HEAP_MIN_BYTES
# (default 40960). Logs without a heap line are skipped; HEAP_REQUIRE=1 makes a
# missing reading fail too. See tools/scripts/heap-guard.py.
set -euo pipefail
umask 077
export LC_ALL=C
export PATH="/opt/homebrew/bin:$PATH"
script_dir=$(cd "$(dirname "$0")" && pwd)
repo=${WORKTREE:-$script_dir/../..}
ref=${1:-${COMMIT:-HEAD}}
scratch=${2:-${SCRATCH_DIR:-${TMPDIR:-/tmp}}}
allow=${3:-${ALLOWLIST:-/dev/null}}
private=${PRIVATE_ROOT:-$HOME/build/ai-buddy-private}
base=${FACTORY_TREE:-$HOME/build/fix053-v6-build/tree}
overlay=${OVERLAY_DIR:-$private/checkpoints/overlay-052-src/components/ai_buddy_apps}
harness=${SIM_DIR:-$private/sim-054}
goldens=${GOLDENS:-$private/contact-sheets/goldens/0.5.3}
gate=${GATE_SCRIPT:-$private/sim/gate.sh}
image=espressif/idf:v5.5.5

mkdir -p "$scratch"
run=$(mktemp -d "$(cd "$scratch" && pwd)/preflash.XXXXXXXX")
tree=$run/tree
sim=$run/sim
report=$run/report
mkdir -p "$tree" "$report" "$run/src" "$run/frames" "$run/approve"
stage=inputs
finish() {
    local rc=$? result=FAIL
    if [[ $rc == 0 ]]; then result=PASS; fi
    printf 'preflash: %s stage=%s commit=%s size=%s report=%s\n' "$result" "$stage" "${commit:-unknown}" "${size:-unknown}" "$report" | tee "$report/summary.txt"
}
trap finish EXIT
die() { echo "$*" >&2; exit 1; }
[[ $# -le 3 ]] || die 'Expected [commit [scratch-parent [extras.tsv]]]'
commit=$(git -C "$repo" rev-parse --verify --end-of-options "$ref^{commit}")
test -r "$allow"
awk -F '\t' '/^#/ || /^$/ {next} NF!=2 || $1 !~ /^[A-Za-z0-9_~.-]+$/ || $2 !~ /[^[:space:]]/ {exit 1}' "$allow" || die 'Invalid allowlist (expected frame stem<TAB>reason)'
cp "$allow" "$report/allowlist.tsv"
for asset in ab_face_watt.c ab_pets_private.c watt_face.c watt_face.h; do
    [[ -s "$overlay/$asset" ]] || die "Missing overlay file: $asset"
done
stage=factory-stage
git -C "$repo" archive "$commit" firmware/launcher scripts/check-size.sh | tar -xf - -C "$run/src"
launcher=$run/src/firmware/launcher
rsync -a --exclude=backups --exclude=/build --exclude=/sdkconfig --exclude=/main \
    --exclude=/components/ai_buddy_apps "$base/" "$tree/"
cp -R "$launcher/main" "$tree/"
cp -R "$launcher/components/ai_buddy_apps" "$tree/components/"
cp "$launcher/version.txt" "$launcher/sdkconfig.defaults" "$tree/"
rsync -a --exclude=backups "$overlay/" "$tree/components/ai_buddy_apps/"
# 0.5.5: Montserrat 14/18/22 glyph subsets replace the staged LVGL copies (never the managed component itself).
# The generator refuses unpinned sources and re-verifies every glyph, metric and kerning pair before the build.
if [[ -d $launcher/lvgl-fonts ]]; then
    python3 "$launcher/tools/subset_montserrat.py" --verify "$tree/managed_components/lvgl__lvgl/src/font" \
        "$launcher/lvgl-fonts" > "$report/font-subset.txt"
    cp "$launcher"/lvgl-fonts/lv_font_montserrat_*.c "$tree/managed_components/lvgl__lvgl/src/font/"
fi

stage=factory-build
flags=(-DAB_ALLOW_PUBLIC_ART:BOOL=OFF -DAB_SHOW_AGENTS:BOOL=0 -DAB_ENABLE_ASSISTANT:BOOL=0)
for name in AB_V6_FLOW AB_AGENT_OFFICE; do
    case "${!name:-}" in
        '') ;;
        ON|OFF|1|0) flags+=("-D$name:BOOL=${!name}") ;;
        *) die "Expected ON, OFF, 1 or 0 for $name" ;;
    esac
done
container=(docker run --rm --pull=never --network none -v "$tree:/work" -w /work "$image" bash -ec)
"${container[@]}" 'source /opt/esp/idf/export.sh >/dev/null
    idf.py "$@" set-target esp32s3 && idf.py "$@" build' bash "${flags[@]}" >"$report/factory.log" 2>&1

stage=size
bin=$tree/build/esp-brookesia.bin
size=$(wc -c < "$bin" | tr -d ' ')
sha=$(shasum -a 256 "$bin" | cut -d ' ' -f1)
printf 'commit\t%s\nbin\t%s\nsize\t%s\nsha256\t%s\n' "$commit" "$bin" "$size" "$sha" > "$report/build.tsv"
bash "$run/src/scripts/check-size.sh" "$bin" factory > "$report/size.txt"
[[ $size -le 2621440 ]] || die 'Factory binary exceeds 2621440 bytes'
stage=overlay-symbols
"${container[@]}" 'source /opt/esp/idf/export.sh >/dev/null
    xtensa-esp32s3-elf-nm --defined-only build/esp-brookesia.elf' > "$report/elf-symbols.txt"
for symbol in ab_face_watt_register ab_pets_private_register; do
    awk -v sym="$symbol" '$2 ~ /^[tT]$/ && $3==sym {found=1} END {exit !found}' "$report/elf-symbols.txt" || die "Missing ELF function: $symbol"
done

stage=sim-stage
rsync -a --exclude=backups --exclude=/.src --exclude=/build --exclude=/out --exclude='*.log' "$harness/" "$sim/"
src=$sim/.src
mkdir -p "$src/pub/firmware/launcher/components" "$src/deps"
cp -R "$tree/components/ai_buddy_apps" "$src/pub/firmware/launcher/components/"
cp -R "$tree/main" "$src/pub/firmware/launcher/"
cp -R "$tree/components/brookesia_core" "$src/deps/"
for dep in lvgl__lvgl espressif__cjson espressif__esp-lib-utils; do
    cp -R "$tree/managed_components/$dep" "$src/deps/"
done
cp "$tree/build/config/sdkconfig.h" "$src/deps/"
for p in "$sim"/patches/*.patch; do
    [[ -f $p ]] || continue
    patch -f -s -p1 -d "$src/pub/firmware/launcher" < "$p"
done

sim_flags=()
for name in AB_V6_FLOW AB_AGENT_OFFICE AB_ALLOW_PUBLIC_ART AB_SHOW_AGENTS AB_ENABLE_ASSISTANT; do
    value=$(sed -n "s/^$name:BOOL=//p" "$tree/build/CMakeCache.txt")
    case "$value" in ON|OFF|0|1) ;; *) die "Invalid factory CMake cache value for $name";; esac
    printf '%s\t%s\n' "$name" "$value" >> "$report/build.tsv"
    sim_flags+=("-D$name:BOOL=$value")
done
unset SIM_CLOCK SIM_SPEED SIM_SCENARIO SIM_SDL
capture() {
    local scenario=$1 out=$2 part
    cp "$sim/scenario/$scenario" "$src/ab_scenario_053.cpp"
    cmake -S "$sim" -B "$sim/build" -G Ninja "${sim_flags[@]}" >> "$report/host.log" 2>&1
    cmake --build "$sim/build" --parallel 6 >> "$report/host.log" 2>&1
    for part in 1 2; do
        SIM_OUT="$out" "$sim/build/ab_sim_p$part" > "$report/sim-${scenario%.cpp}-p$part.log" 2>&1
    done
}
stage=main-capture
capture ab_scenario_053_v6final.cpp "$run/frames"
stage=approve-capture
capture ab_scenario_approve.cpp "$run/approve"
for frame in "$run/approve/"*.png; do
    stem=${frame##*/}
    [[ $stem == 70-aprobar-* ]] || die "Unexpected approve frame: $stem"
    dest=$run/frames/71-aprobar-api-${stem#70-aprobar-}
    [[ ! -e $dest ]] || die "Frame collision: $dest"
    mv "$frame" "$dest"
done
stage=extra-capture
extra_default=
for scen in ab_scenario_056.cpp ab_scenario_058.cpp; do
    [[ -f $harness/scenario/$scen ]] && extra_default="$extra_default $scen"
done
for scen in ${EXTRA_SCENARIOS-$extra_default}; do
    out=$run/extra-${scen%.cpp}
    mkdir -p "$out"
    capture "$scen" "$out"
    for frame in "$out/"*.png; do
        [[ -e $frame ]] || continue
        dest=$run/frames/${frame##*/}
        [[ ! -e $dest ]] || die "Frame collision: $dest"
        mv "$frame" "$dest"
    done
done

stage=heap-guard
heap_logs=()
for log in "$report"/sim-*.log; do
    [[ -f $log ]] && heap_logs+=("sim=$log")
done
IFS=: read -r -a device_logs <<< "${HEAP_LOG:-}"
for log in ${device_logs[@]+"${device_logs[@]}"}; do
    [[ -n $log ]] || continue
    test -r "$log" || die "Unreadable HEAP_LOG entry: $log"
    heap_logs+=("serial=$log")
done
heap_args=(--min-bytes "${HEAP_MIN_BYTES:-40960}" --report "$report/heap.tsv")
[[ ${HEAP_REQUIRE:-0} == 1 ]] && heap_args+=(--require)
python3 "$script_dir/heap-guard.py" "${heap_args[@]}" ${heap_logs[@]+"${heap_logs[@]}"} > "$report/heap.txt" ||
    die "Heap guard failed: $(tail -1 "$report/heap.txt")"

stage=golden-gate
rc=0
GATE_AA=0 GATE_IGNORE='' GATE_SKIP_FULL=0 GATE_STRICT=1 GATE_THRESHOLD=0 GATE_DIFFS="$report" \
    bash "$gate" "$goldens" "$run/frames" > "$report/gate.txt" || rc=$?
# Only waive the strict comparator's exit 1 when its complete report proves
# that allowlisted EXTRA rows and "changed:" FAIL rows account for that exit.
python3 - "$report" "$rc" <<'PY' | tee "$report/gate-check.txt"
import csv
import re
import sys
from collections import Counter
from pathlib import Path

root = Path(sys.argv[1])
allowed = dict(line.split('\t', 1) for line in (root/'allowlist.tsv').read_text().splitlines()
               if line and not line.startswith('#'))
counts = Counter()
unlisted = []
waived = 0
with (root/'report.tsv').open() as f:
    for row in csv.DictReader(f, delimiter='\t'):
        name, status = row['name'], row['status']
        counts[status] += 1
        if status == 'EXTRA':
            print(f"EXTRA {name}: {allowed.get(name, 'unlisted')}")
            if name not in allowed:
                unlisted.append(name)
        elif status == 'FAIL':
            reason = allowed.get(name, '')
            if reason.startswith('changed:'):
                waived += 1
                print(f"CHANGED {name} ({row['diff_px']} px, {row['diff_pct']} %): {reason}")
            else:
                print(f"FAIL {name}: not allowlisted as changed")
                unlisted.append(name)
line = (root/'gate.txt').read_text().strip()
print(line)
summary = re.fullmatch(r'gate: pass=(\d+) fail=(\d+) missing=(\d+) extra=(\d+) threshold=0  report=(.+)', line)
statuses = ['PASS', 'FAIL', 'MISSING', 'EXTRA']
if not (summary and summary[5] == str(root/'report.tsv') and
        list(map(int, summary.groups()[:4])) == [counts[s] for s in statuses] and
        set(counts) <= {'PASS', 'EXTRA', 'FAIL'} and counts['FAIL'] == waived and counts['PASS'] and not unlisted and
        int(sys.argv[2]) == int(bool(counts['EXTRA'] or counts['FAIL']))):
    sys.exit(1)
PY
stage=complete

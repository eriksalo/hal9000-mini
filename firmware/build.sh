#!/usr/bin/env bash
# Build the mini's firmware: upstream xiaozhi-esp32 at the pinned commit, configured
# for the Waveshare ESP32-S3-Touch-AMOLED-1.75 and pointed at HAL's OTA endpoint.
#
#   HAL_OTA_URL=http://<hal-host>:8090/xiaozhi/ota/ ./build.sh [--dry-run]
#
# Needs git and Docker (no local ESP-IDF). Environment:
#   HAL_OTA_URL     required: where the device asks HAL for its settings
#   HAL_WAKE_WORD   hiesp ("Hi, ESP") | an ESP-SR model name | disabled   (default hiesp)
#   HAL_BUILD_DIR   where the upstream checkout and build tree live (default ./.build)
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck disable=SC1091
source <(sed 's/[[:space:]]*#.*$//' "$here/upstream.env")

HAL_OTA_URL="${HAL_OTA_URL:?set HAL_OTA_URL, e.g. http://<hal-host>:8090/xiaozhi/ota/}"
HAL_WAKE_WORD="${HAL_WAKE_WORD:-hiesp}"
work="${HAL_BUILD_DIR:-$here/.build}"
src="$work/xiaozhi-esp32"
out="$here/out"
dry_run=false
[[ "${1:-}" == "--dry-run" ]] && dry_run=true

run() {
    echo "+ $*"
    $dry_run || "$@"
}

echo "upstream : $UPSTREAM_REPO @ ${UPSTREAM_COMMIT:0:10}"
echo "board    : $BOARD"
echo "OTA URL  : $HAL_OTA_URL"
echo "wake word: $HAL_WAKE_WORD"

run mkdir -p "$src" "$out"
if [[ ! -d "$src/.git" ]]; then
    run git -C "$src" init -q
    run git -C "$src" remote add origin "$UPSTREAM_REPO"
fi
run git -C "$src" fetch -q --depth 1 origin "$UPSTREAM_COMMIT"
run git -C "$src" checkout -q --force FETCH_HEAD

# Our changes to upstream sources (the checkout above discarded any earlier ones).
for patch in "$here"/patches/*.patch; do
    run git -C "$src" apply --whitespace=nowarn "$patch"
done

# Overlay: our build variant of the stock board.
overlay="$src/main/boards/$BOARD/hal-mini.json"
echo "+ write $overlay"
$dry_run || sed "s|@HAL_OTA_URL@|$HAL_OTA_URL|" "$here/hal-mini.json" > "$overlay"

run docker run --rm -v "$src":/project -w /project "$IDF_IMAGE" \
    python scripts/build.py "$BOARD" -c hal-mini.json --name hal-mini \
    --language en-US --wake-word "$HAL_WAKE_WORD"

image="$out/hal-mini-${UPSTREAM_COMMIT:0:10}.bin"
# The build runs as root inside the container; hand the result back to the caller.
run docker run --rm -v "$src":/project -v "$out":/out "$IDF_IMAGE" \
    sh -c "cp /project/build/merged-binary.bin /out/$(basename "$image") && chown $(id -u):$(id -g) /out/$(basename "$image")"
echo "firmware : $image"

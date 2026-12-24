#!/usr/bin/env bash
# Build the mini's firmware: upstream xiaozhi-esp32 at the pinned commit, configured
# for the Waveshare ESP32-S3-Touch-AMOLED-1.75 and pointed at HAL's OTA endpoint.
#
#   HAL_OTA_URL=http://<hal-host>:8090/xiaozhi/ota/ ./build.sh [--dry-run]
#
# Needs git and Docker (no local ESP-IDF). Environment:
#   HAL_OTA_URL     required: where the device asks HAL for its settings
#   HAL_WAKE_WORD   custom (a spoken phrase, below) | hiesp ("Hi, ESP") |
#                   an ESP-SR model name | disabled                      (default hiesp)
#                   custom recognized nothing at all when tested on the device (Dec 2026)
#   HAL_WAKE_PHRASE     the phrase, lower case words            (default "hello hal")
#   HAL_WAKE_DISPLAY    how the phrase is shown                 (default "Hi, ESP")
#   HAL_WAKE_THRESHOLD  1-99, smaller is more sensitive         (default 20)
#   HAL_BUILD_DIR   where the upstream checkout and build tree live (default ./.build)
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck disable=SC1091
source <(sed 's/[[:space:]]*#.*$//' "$here/upstream.env")

HAL_OTA_URL="${HAL_OTA_URL:?set HAL_OTA_URL, e.g. http://<hal-host>:8090/xiaozhi/ota/}"
HAL_WAKE_WORD="${HAL_WAKE_WORD:-hiesp}"
HAL_WAKE_PHRASE="${HAL_WAKE_PHRASE:-hello hal}"
HAL_WAKE_DISPLAY="${HAL_WAKE_DISPLAY:-Hi, ESP}"
HAL_WAKE_THRESHOLD="${HAL_WAKE_THRESHOLD:-20}"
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
if [[ "$HAL_WAKE_WORD" == custom ]]; then
    echo "wake word: \"$HAL_WAKE_PHRASE\" (threshold $HAL_WAKE_THRESHOLD)"
else
    echo "wake word: $HAL_WAKE_WORD"
fi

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

# Our own sources for the board (the eye).
echo "+ copy board/ -> $src/main/boards/$BOARD/"
$dry_run || cp "$here"/board/* "$src/main/boards/$BOARD/"

# Overlay: our build variant of the stock board.
overlay="$src/main/boards/$BOARD/hal-mini.json"
echo "+ write $overlay"
if ! $dry_run; then
    sed -e "s|@HAL_OTA_URL@|$HAL_OTA_URL|" -e "s|@HAL_WAKE_PHRASE@|$HAL_WAKE_PHRASE|" \
        -e "s|@HAL_WAKE_DISPLAY@|$HAL_WAKE_DISPLAY|" -e "s|@HAL_WAKE_THRESHOLD@|$HAL_WAKE_THRESHOLD|" \
        "$here/hal-mini.json" > "$overlay"
    # The phrase settings and the MultiNet model only belong in a custom-phrase build.
    [[ "$HAL_WAKE_WORD" == custom ]] || sed -i -e '/CUSTOM_WAKE_WORD/d' -e '/SR_MN_EN_/d' "$overlay"
fi

run docker run --rm -v "$src":/project -w /project "$IDF_IMAGE" \
    python scripts/build.py "$BOARD" -c hal-mini.json --name hal-mini \
    --language en-US --wake-word "$HAL_WAKE_WORD" --wake-word-display-name "$HAL_WAKE_DISPLAY"

image="$out/hal-mini-${UPSTREAM_COMMIT:0:10}.bin"
# The build runs as root inside the container; hand the result back to the caller.
run docker run --rm -v "$src":/project -v "$out":/out "$IDF_IMAGE" \
    sh -c "cp /project/build/merged-binary.bin /out/$(basename "$image") && chown $(id -u):$(id -g) /out/$(basename "$image")"
# The two pieces an update needs (app and assets), for flash.ps1.
run docker run --rm -v "$src":/project -v "$out":/out "$IDF_IMAGE" \
    sh -c "cp /project/build/xiaozhi.bin /out/hal-mini-app.bin && cp /project/build/generated_assets.bin /out/hal-mini-assets.bin && chown $(id -u):$(id -g) /out/hal-mini-app.bin /out/hal-mini-assets.bin"
echo "firmware : $image (plus hal-mini-app.bin and hal-mini-assets.bin for updates)"

#!/usr/bin/env bash
# Encode game sound WAV -> Opus for the web deploy (445MB -> ~60MB).
# Source: ../game-data/The Typing of The Dead/sound/**.wav (pristine, untouched)
# Output: opus/sound/**.opus (mirror tree; deploy copies these in place of the WAVs)
# Bitrates (conservative; sources are 22050 Hz): BGM 96k, SE 80k, voice 48k.
# The browser decodes Opus back to WAV in asset-loader.js (decodeAudioData
# at 22050 Hz), so the engine and PC build are unchanged.
set -euo pipefail
cd "$(dirname "$0")"
SRC="../game-data/The Typing of The Dead/sound"
OUT="opus/sound"
mkdir -p "$OUT"
encode_one() {
  local src="$1" rel="${1#"$SRC"/}"
  local dst="$OUT/${rel%.*}.opus"
  [ -f "$dst" ] && return 0
  mkdir -p "$(dirname "$dst")"
  local br=48k
  case "$rel" in
    bgm/*) br=96k ;;
    SE/*) br=80k ;;
  esac
  ffmpeg -v error -y -i "$src" -c:a libopus -b:a "$br" -vbr on -application audio "$dst.tmp.opus" \
    && mv "$dst.tmp.opus" "$dst"
}
export SRC OUT
export -f encode_one
find "$SRC" -iname '*.wav' -print0 | xargs -0 -P 4 -I{} bash -c 'encode_one "$@"' _ {}
echo "opus files: $(find "$OUT" -name '*.opus' | wc -l)"
du -sh "$OUT"

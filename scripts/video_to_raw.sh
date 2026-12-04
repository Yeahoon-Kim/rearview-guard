#!/usr/bin/env bash
# Prepare a real video as the camera source ("video" option). Usage: video_to_raw.sh <video.mp4> [seconds=20]
# Converts to raw 256x192 8-bit grayscale at 30 fps (needs ffmpeg on the host), copies it to the VM, and prints how to use it.
# No video file is part of this repository; use only footage you have the right to use.
set -euo pipefail
source "$(dirname "$0")/env.sh"
IN=${1:?usage: video_to_raw.sh <video.mp4> [seconds]}; SEC=${2:-20}
command -v ffmpeg >/dev/null || { echo "ffmpeg not found (sudo apt install ffmpeg)"; exit 1; }
RAW=$(mktemp --suffix=.raw); trap 'rm -f "$RAW"' EXIT
ffmpeg -loglevel error -y -i "$IN" -t "$SEC" -vf "fps=30,scale=256:192,format=gray" -f rawvideo "$RAW"
echo "frames: $(( $(stat -c %s "$RAW") / (256*192) ))"
ip=$(vm_ip); scp "${SSH_OPTS[@]}" "$RAW" "root@$ip:$RG_REMOTE/clip.raw" >/dev/null
echo "copied. Run with:  RG_CAM=raw:$RG_REMOTE/clip.raw make demo     (viewer: host/viewer.py --video)"
echo "Note: rear_view rejects near-uniform frames (black/white fades) as invalid by design."

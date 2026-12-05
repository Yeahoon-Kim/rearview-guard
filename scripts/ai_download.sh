#!/usr/bin/env bash
# Download what the optional AI distance (RG_AI) needs, into DL (default ~/dl, OUTSIDE this repository), check size and sha256, unpack.
#   ncnn source (BSD-3-Clause)            -> built for QNX by scripts/build_ncnn.sh
#   NanoDet-Plus-m 416 ncnn model weights  -> copied to the VM by `make deploy` (scripts/ai_put.sh); never committed here
#     (NanoDet code is Apache-2.0; the release page states no separate licence for the weights, so they are not redistributed)
#   CMake release (BSD-3-Clause)           -> only if no cmake >= 3.10 is installed
# The test photo used for the screenshot (tools/darknet/output.jpg) ships inside the ncnn source archive.
set -euo pipefail
DL="${DL:-$HOME/dl}"
get() {  # dir url bytes sha256
  mkdir -p "$DL/$1"; local f="$DL/$1/$(basename "$2")"
  [ -f "$f" ] || curl -sSL -o "$f" "$2"
  [ "$(stat -c %s "$f")" = "$3" ] || { echo "size mismatch: $f"; exit 1; }
  echo "$4  $f" | sha256sum -c --quiet
}
get ncnn    https://github.com/Tencent/ncnn/releases/download/20261020/ncnn-20261020-full-source.zip 24676014 699d9acc67489eee0993a551ca1ebc247bbf0f4e33babe1dec810e6a9a52b988
get nanodet https://github.com/RangiLyu/nanodet/releases/download/v1.0.0-alpha-1/nanodet-plus-m_416_ncnn.zip 2218050 16696bb22b77f04d2e098ec1c2ac079d10e7ea94e2c1e0228934345a1bc429e1
command -v cmake >/dev/null || get cmake https://github.com/Kitware/CMake/releases/download/v4.5.1/cmake-4.5.1-linux-x86_64.tar.gz 67009694 83b71181fb62b4fe8f26067a9321448572e7a43bd04ff6c7f54a24c33698f16d
unz() { python3 -I -c "import zipfile,sys; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])" "$1" "$2"; }
[ -d "$DL/ncnn/src" ]  || { mkdir -p "$DL/ncnn/src"; unz "$DL/ncnn/ncnn-20261020-full-source.zip" "$DL/ncnn/src"; }
[ -d "$DL/nanodet/x" ] || { mkdir -p "$DL/nanodet/x"; unz "$DL/nanodet/nanodet-plus-m_416_ncnn.zip" "$DL/nanodet/x"; }
[ -f "$DL/cmake/cmake-4.5.1-linux-x86_64.tar.gz" ] && [ ! -d "$DL/cmake/x" ] && { mkdir -p "$DL/cmake/x"; tar -xzf "$DL/cmake/cmake-4.5.1-linux-x86_64.tar.gz" -C "$DL/cmake/x"; }
echo "ok: $DL"

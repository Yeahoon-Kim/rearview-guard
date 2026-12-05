#!/usr/bin/env bash
# Build the ncnn inference library for QNX 8.0 x86_64, used only by the optional AI distance process (ai_dist, RG_AI).
# Source: the ncnn release archive downloaded by scripts/ai_download.sh (outside this repository, DL=~/dl). Output: NCNN_QNX
# (default ~/cnnqnx/install-qnx-slim). Nothing is stored in the repository. Takes a few minutes.
# "Slim" configuration: one inference thread is used, so no OpenMP (also avoids the missing libgomp.spec in SDP 8.0); no int8/bf16
# kernels; AVX-512 kernels off (AVX/FMA/AVX2 kernels on, chosen at run time by cpuid); unused helpers off; dead code removed at link.
# The stage-1 measurement (experiments/cnn-qnx) used the full configuration; ai_dist logs its own inference time.
set -euo pipefail
cd "$(dirname "$0")/.."
DL="${DL:-$HOME/dl}"; QNX_SDP="${QNX_SDP:-$HOME/qnx800}"; NCNN_QNX="${NCNN_QNX:-$HOME/cnnqnx/install-qnx-slim}"
SRC="$DL/ncnn/src"
[ -f "$SRC/CMakeLists.txt" ] || { echo "ERROR: ncnn source not found at $SRC. Run scripts/ai_download.sh first (or set DL)." >&2; exit 1; }
CMAKE="$(command -v cmake || true)"; [ -n "$CMAKE" ] || CMAKE="$(ls -d "$DL"/cmake/x/cmake-*/bin 2>/dev/null | head -1)/cmake"
[ -x "$CMAKE" ] || { echo "ERROR: cmake not found (install cmake >= 3.10, or run scripts/ai_download.sh which fetches a CMake release)." >&2; exit 1; }
source "$QNX_SDP/qnxsdp-env.sh" >/dev/null
B="$(dirname "$NCNN_QNX")/build-qnx-slim"
"$CMAKE" -S "$SRC" -B "$B" -DCMAKE_TOOLCHAIN_FILE="$PWD/scripts/x86_64-qnx.toolchain.cmake" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$NCNN_QNX" -DCMAKE_C_FLAGS="-ffunction-sections -fdata-sections" -DCMAKE_CXX_FLAGS="-ffunction-sections -fdata-sections" \
  -DNCNN_VULKAN=OFF -DNCNN_OPENMP=OFF -DNCNN_SIMPLEOCV=ON -DNCNN_INT8=OFF -DNCNN_BF16=OFF -DNCNN_AVX512=OFF -DNCNN_C_API=OFF \
  -DNCNN_PIXEL_ROTATE=OFF -DNCNN_PIXEL_AFFINE=OFF -DNCNN_PIXEL_DRAWING=OFF -DNCNN_BUILD_TOOLS=OFF -DNCNN_BUILD_EXAMPLES=OFF \
  -DNCNN_BUILD_BENCHMARK=OFF -DNCNN_BUILD_TESTS=OFF -DNCNN_PYTHON=OFF -DNCNN_SHARED_LIB=OFF > "$B.cmake.log"
"$CMAKE" --build "$B" -j"$(nproc)" > "$B.build.log" 2>&1 || { tail -30 "$B.build.log"; exit 1; }
"$CMAKE" --install "$B" > /dev/null
echo "ncnn for QNX: $NCNN_QNX"

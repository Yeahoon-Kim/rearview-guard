#!/usr/bin/env bash
# Build the ncnn inference library for QNX 8.0 x86_64, used only by the optional AI processes (ai_dist RG_AI, ai_depth RG_DEPTH).
# Source: the ncnn release archive downloaded by scripts/ai_download.sh (outside this repository, DL=~/dl). Outputs: NCNN_QNX
# (default ~/cnnqnx/install-qnx-slim, for ai_dist) and NCNN_QNX_OMP (default ~/cnnqnx/install-qnx-omp-slim, for ai_depth).
# Nothing is stored in the repository. Takes a few minutes each.  Usage: build_ncnn.sh [all|slim|omp]
# "Slim" configuration: one inference thread is used, so no OpenMP (also avoids the missing libgomp.spec in SDP 8.0); no int8/bf16
# kernels; AVX-512 kernels off (AVX/FMA/AVX2 kernels on, chosen at run time by cpuid); unused helpers off; dead code removed at link.
# The stage-1 measurement (experiments/cnn-qnx) used the full configuration; ai_dist logs its own inference time.
# "OMP slim" configuration (ai_depth, 2 threads): the same options but WITH OpenMP. The SDP has libgomp.a but no libgomp.spec, so
# `gcc -fopenmp` cannot link and CMake's OpenMP check fails (ncnn would silently build single-threaded): -fopenmp is given for compiling
# only and the static libgomp.a is named as the OpenMP library; scripts/build.sh links it into ai_depth.
set -euo pipefail
cd "$(dirname "$0")/.."
DL="${DL:-$HOME/dl}"; QNX_SDP="${QNX_SDP:-$HOME/qnx800}"; NCNN_QNX="${NCNN_QNX:-$HOME/cnnqnx/install-qnx-slim}"
NCNN_QNX_OMP="${NCNN_QNX_OMP:-$HOME/cnnqnx/install-qnx-omp-slim}"; WHICH="${1:-all}"
mkdir -p "$(dirname "$NCNN_QNX")" "$(dirname "$NCNN_QNX_OMP")"   # the build logs are written there before cmake creates anything
SRC="$DL/ncnn/src"
[ -f "$SRC/CMakeLists.txt" ] || { echo "ERROR: ncnn source not found at $SRC. Run scripts/ai_download.sh first (or set DL)." >&2; exit 1; }
CMAKE="$(command -v cmake || true)"; [ -n "$CMAKE" ] || CMAKE="$(ls -d "$DL"/cmake/x/cmake-*/bin 2>/dev/null | head -1)/cmake"
[ -x "$CMAKE" ] || { echo "ERROR: cmake not found (install cmake >= 3.10, or run scripts/ai_download.sh which fetches a CMake release)." >&2; exit 1; }
source "$QNX_SDP/qnxsdp-env.sh" >/dev/null
SLIM=(-DCMAKE_TOOLCHAIN_FILE="$PWD/scripts/x86_64-qnx.toolchain.cmake" -DCMAKE_BUILD_TYPE=Release
  -DCMAKE_C_FLAGS="-ffunction-sections -fdata-sections" -DCMAKE_CXX_FLAGS="-ffunction-sections -fdata-sections"
  -DNCNN_VULKAN=OFF -DNCNN_SIMPLEOCV=ON -DNCNN_INT8=OFF -DNCNN_BF16=OFF -DNCNN_AVX512=OFF -DNCNN_C_API=OFF
  -DNCNN_PIXEL_ROTATE=OFF -DNCNN_PIXEL_AFFINE=OFF -DNCNN_PIXEL_DRAWING=OFF -DNCNN_BUILD_TOOLS=OFF -DNCNN_BUILD_EXAMPLES=OFF
  -DNCNN_BUILD_BENCHMARK=OFF -DNCNN_BUILD_TESTS=OFF -DNCNN_PYTHON=OFF -DNCNN_SHARED_LIB=OFF)
if [ "$WHICH" = all ] || [ "$WHICH" = slim ]; then
  B="$(dirname "$NCNN_QNX")/build-qnx-slim"
  "$CMAKE" -S "$SRC" -B "$B" "${SLIM[@]}" -DNCNN_OPENMP=OFF -DCMAKE_INSTALL_PREFIX="$NCNN_QNX" > "$B.cmake.log"
  "$CMAKE" --build "$B" -j"$(nproc)" > "$B.build.log" 2>&1 || { tail -30 "$B.build.log"; exit 1; }
  "$CMAKE" --install "$B" > /dev/null
  echo "ncnn for QNX (ai_dist): $NCNN_QNX"
fi
if [ "$WHICH" = all ] || [ "$WHICH" = omp ]; then
  GOMP="$QNX_TARGET/x86_64/lib/gcc/12.2.0/libgomp.a"
  [ -f "$GOMP" ] || { echo "ERROR: $GOMP not found (QNX SDP 8.0 gcc 12.2 libgomp); ai_depth needs it" >&2; exit 1; }
  B="$(dirname "$NCNN_QNX_OMP")/build-qnx-omp-slim"
  "$CMAKE" -S "$SRC" -B "$B" "${SLIM[@]}" -DNCNN_OPENMP=ON -DCMAKE_INSTALL_PREFIX="$NCNN_QNX_OMP" \
    -DOpenMP_C_FLAGS=-fopenmp -DOpenMP_CXX_FLAGS=-fopenmp -DOpenMP_C_LIB_NAMES=gomp -DOpenMP_CXX_LIB_NAMES=gomp -DOpenMP_gomp_LIBRARY="$GOMP" > "$B.cmake.log"
  grep -qF "FIND_PACKAGE_MESSAGE_DETAILS_OpenMP_CXX:INTERNAL=[-fopenmp]" "$B/CMakeCache.txt" || { echo "ERROR: OpenMP not configured for QNX (see $B.cmake.log)" >&2; exit 1; }
  "$CMAKE" --build "$B" -j"$(nproc)" > "$B.build.log" 2>&1 || { tail -30 "$B.build.log"; exit 1; }
  if grep -q "ignoring '#pragma omp" "$B.build.log"; then echo "ERROR: ncnn was built without OpenMP" >&2; exit 1; fi
  "$CMAKE" --install "$B" > /dev/null
  echo "ncnn for QNX with OpenMP (ai_depth): $NCNN_QNX_OMP"
fi

# QNX SDP 8.0 x86_64 toolchain for CMake. Adapted from ncnn toolchains/aarch64-qnx.toolchain.cmake
# (only the processor and the compiler prefix changed). Used by scripts/build_ncnn.sh. Needs `source ~/qnx800/qnxsdp-env.sh` first.
set(CMAKE_SYSTEM_NAME QNX)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

if((NOT DEFINED ENV{QNX_HOST}) OR (NOT DEFINED ENV{QNX_TARGET}))
    message(FATAL_ERROR "source ~/qnx800/qnxsdp-env.sh first")
endif()
set(QNX_HOST "$ENV{QNX_HOST}")
set(QNX_TARGET "$ENV{QNX_TARGET}")

find_program(CMAKE_C_COMPILER   x86_64-pc-nto-qnx8.0.0-gcc    PATHS "${QNX_HOST}/usr/bin" NO_DEFAULT_PATH)
find_program(CMAKE_CXX_COMPILER x86_64-pc-nto-qnx8.0.0-g++    PATHS "${QNX_HOST}/usr/bin" NO_DEFAULT_PATH)
find_program(CMAKE_AR           x86_64-pc-nto-qnx8.0.0-ar     PATHS "${QNX_HOST}/usr/bin" NO_DEFAULT_PATH)
find_program(CMAKE_STRIP        x86_64-pc-nto-qnx8.0.0-strip  PATHS "${QNX_HOST}/usr/bin" NO_DEFAULT_PATH)
find_program(CMAKE_RANLIB       x86_64-pc-nto-qnx8.0.0-ranlib PATHS "${QNX_HOST}/usr/bin" NO_DEFAULT_PATH)

set(CMAKE_FIND_ROOT_PATH "${QNX_TARGET}" "${QNX_TARGET}/x86_64")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Cross-compiling the Windows build from Linux: clang + lld targeting
# x86_64-w64-mingw32, with the MinGW-w64 headers and libraries (and
# libstdc++) from the distribution's mingw-w64 packages.
#   cmake -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-clang.cmake ...
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(ALBW_MINGW_TRIPLE x86_64-w64-mingw32)
set(ALBW_MINGW_ROOT /usr/${ALBW_MINGW_TRIPLE})
# GCC's version directory holds libstdc++, libgcc and their headers.
file(GLOB ALBW_MINGW_GCC_DIRS LIST_DIRECTORIES true /usr/lib/gcc/${ALBW_MINGW_TRIPLE}/*-posix)
list(GET ALBW_MINGW_GCC_DIRS 0 ALBW_MINGW_GCC_DIR)

set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_RC_COMPILER ${ALBW_MINGW_TRIPLE}-windres)
set(CMAKE_C_COMPILER_TARGET ${ALBW_MINGW_TRIPLE})
set(CMAKE_CXX_COMPILER_TARGET ${ALBW_MINGW_TRIPLE})
set(CMAKE_SYSROOT ${ALBW_MINGW_ROOT})
set(CMAKE_FIND_ROOT_PATH ${ALBW_MINGW_ROOT})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_AR llvm-ar-18 CACHE FILEPATH "")
set(CMAKE_RANLIB llvm-ranlib-18 CACHE FILEPATH "")

set(ALBW_MINGW_FLAGS "-fuse-ld=lld")
set(CMAKE_C_FLAGS_INIT "${ALBW_MINGW_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${ALBW_MINGW_FLAGS} -isystem ${ALBW_MINGW_GCC_DIR}/include/c++ -isystem ${ALBW_MINGW_GCC_DIR}/include/c++/${ALBW_MINGW_TRIPLE} -isystem ${ALBW_MINGW_GCC_DIR}/include/c++/backward")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-fuse-ld=lld -L${ALBW_MINGW_GCC_DIR} -static")
# libstdc++'s posix threading model needs winpthreads, statically.
set(CMAKE_CXX_STANDARD_LIBRARIES "-Wl,-Bstatic -lpthread" CACHE STRING "")
set(CMAKE_C_STANDARD_LIBRARIES "-Wl,-Bstatic -lpthread" CACHE STRING "")

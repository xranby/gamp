# Cross-build for arm64 Linux with ftlc, see scripts/bootstrap-ftlc-arm64.sh for the compiler and the libraries.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(CMAKE_EXE_LINKER_FLAGS_INIT "-L${CMAKE_CURRENT_LIST_DIR}/../ftlc/build/cross/arm64/lib")

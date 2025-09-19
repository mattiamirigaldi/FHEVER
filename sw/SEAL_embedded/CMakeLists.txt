# ---------- top‑level for SEAL‑Embedded ----------
cmake_minimum_required(VERSION 3.16)

# Let the inner CMakeLists in lib/ collect its sources
add_subdirectory(lib)

# lib/ populated a variable called SE_LIB_SOURCE_FILES in the PARENT scope
# Now build the static library
add_library(seal_embedded STATIC ${SE_LIB_SOURCE_FILES})

# Public headers live in params/  +  any headers inside lib/
target_include_directories(seal_embedded
  PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/params
    ${CMAKE_CURRENT_LIST_DIR}/lib
)

# If the library itself needs params on its include path, keep headers PUBLIC.

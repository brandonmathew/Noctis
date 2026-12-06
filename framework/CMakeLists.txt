# Noctis framework core -> libnoctis.so
#
# Stage 1 (part 1): a minimal probe source only. Hooks, logger, render/input
# and the ImGui menu arrive later in Stage 1; the Unity engine layer (BNM)
# arrives in Stage 2.

add_library(noctis SHARED
    src/stage1_probe.cpp
)

target_include_directories(noctis PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Plan Q35: 16 KB page alignment for Android 15+ devices.
target_link_options(noctis PRIVATE
    -Wl,-z,max-page-size=16384
)

target_link_libraries(noctis PRIVATE
    log
)

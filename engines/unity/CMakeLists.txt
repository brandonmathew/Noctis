# Unity engine layer.
#
# Stage 2 wires BNM (third_party/bnm) in behind Noctis's own resolver
# interface (plan §3). Until then this target is an empty interface so the
# scaffold's structure is in place and builds.

add_library(noctis_unity INTERFACE)

target_include_directories(noctis_unity INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

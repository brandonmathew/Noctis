# Bullet Force game module -> libnoctis_bullet_force.so
# Links the framework so the framework+bullet-force CI leg exercises the
# full monorepo build. Real module code arrives in Stage 2+.

add_library(noctis_bullet_force SHARED
    src/module_stub.cpp
)

# Plan Q35: 16 KB page alignment for Android 15+ devices.
target_link_options(noctis_bullet_force PRIVATE
    -Wl,-z,max-page-size=16384
)

target_link_libraries(noctis_bullet_force PRIVATE
    noctis
    log
)

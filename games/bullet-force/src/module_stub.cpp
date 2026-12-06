// Bullet Force game module — Stage 1 stub.
// Real per-game data (class/field/method names, accessors) arrives in
// Stage 2+. This stub exists so the framework+bullet-force build leg
// compiles and links end to end.
#include <noctis/noctis.hpp>

extern "C" int noctis_bullet_force_module_stub() {
    return NOCTIS_VERSION_MAJOR * 100 + NOCTIS_VERSION_MINOR;
}

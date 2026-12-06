#include "noctis/ui_state.hpp"

#include <mutex>

namespace noctis::ui {
namespace {

// Bounded ring buffer; when full, the oldest event is dropped (a lost
// MOVE is harmless, and a full queue means the render thread stalled).
constexpr size_t kQueueCapacity = 256;
TouchEvent g_queue[kQueueCapacity];
size_t g_head = 0;  // next write
size_t g_tail = 0;  // next read
std::mutex g_queue_mutex;

SharedState g_state;

}  // namespace

SharedState& state() { return g_state; }

void push_touch(TouchEvent ev) {
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    size_t next = (g_head + 1) % kQueueCapacity;
    if (next == g_tail) {
        g_tail = (g_tail + 1) % kQueueCapacity;  // drop oldest
    }
    g_queue[g_head] = ev;
    g_head = next;
}

bool pop_touch(TouchEvent& out) {
    std::lock_guard<std::mutex> lock(g_queue_mutex);
    if (g_tail == g_head) return false;
    out = g_queue[g_tail];
    g_tail = (g_tail + 1) % kQueueCapacity;
    return true;
}

}  // namespace noctis::ui

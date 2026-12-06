#pragma once

namespace noctis::menu {

// Draws the floating circular button and, when open, the tabbed menu
// window. Called on the render thread between ImGui::NewFrame() and
// ImGui::Render(). Also publishes the button geometry to ui::state() for
// the input thread's hit-testing.
void draw();

}  // namespace noctis::menu

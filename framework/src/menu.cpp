// Menu shell (plan §4 / Q32, Q33, Q41): a floating circular button that
// toggles a tabbed window — ESP / Aimbot / Misc / Settings. Stage 1 ships
// the shell only: the controls are placeholders that prove input routing;
// real ESP (Stage 3) and aimbot (Stage 4) wiring comes later. The button
// is drawn (filled circle + "N" glyph) for now; a per-game replaceable
// image replaces the glyph in a later stage.

#include "menu.hpp"

#include <algorithm>
#include <cmath>

#include "imgui.h"

#include "noctis/logger.hpp"
#include "noctis/noctis.hpp"
#include "noctis/ui_state.hpp"

namespace noctis::menu {
namespace {

// Dummy control state (Stage 1 placeholders only).
bool g_esp_skeleton = false;
bool g_esp_name = false;
bool g_esp_distance = false;
bool g_esp_health = false;
bool g_esp_snaplines = false;
bool g_esp_corner_box = false;
float g_esp_name_color[3] = {1.0f, 1.0f, 1.0f};

bool g_aim_enabled = false;
float g_aim_smooth_x = 5.0f;
float g_aim_smooth_y = 5.0f;
int g_aim_switch_delay_ms = 250;

bool g_misc_show_fps = false;

void draw_button() {
    auto& st = ui::state();
    const ImGuiIO& io = ImGui::GetIO();
    const float w = io.DisplaySize.x;
    const float h = io.DisplaySize.y;
    if (w <= 0.0f || h <= 0.0f) return;

    const float r = std::clamp(std::min(w, h) * 0.045f, 26.0f, 72.0f);
    const float margin = r * 0.55f;
    const ImVec2 center(margin + r, margin + r);

    // Publish geometry for the input thread's hit test.
    st.button_cx.store(center.x);
    st.button_cy.store(center.y);
    st.button_r.store(r);

    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const bool open = st.menu_open.load();
    const ImU32 fill = open ? IM_COL32(38, 140, 82, 235) : IM_COL32(24, 26, 34, 205);
    dl->AddCircleFilled(center, r, fill, 48);
    dl->AddCircle(center, r, IM_COL32(210, 215, 225, 255), 48, 2.5f);

    const char* glyph = "N";
    const float font_size = r * 1.05f;
    ImFont* font = ImGui::GetFont();
    const ImVec2 text_size = font->CalcTextSizeA(font_size, FLT_MAX, 0.0f, glyph);
    dl->AddText(font, font_size,
                ImVec2(center.x - text_size.x * 0.5f, center.y - text_size.y * 0.5f),
                IM_COL32(240, 242, 245, 255), glyph);
}

void draw_tabs() {
    if (ImGui::BeginTabBar("noctis_tabs")) {
        if (ImGui::BeginTabItem("ESP")) {
            ImGui::Checkbox("Skeleton", &g_esp_skeleton);
            ImGui::Checkbox("Name", &g_esp_name);
            ImGui::Checkbox("Distance", &g_esp_distance);
            ImGui::Checkbox("Health", &g_esp_health);
            ImGui::Checkbox("Snaplines", &g_esp_snaplines);
            ImGui::Checkbox("Corner Box", &g_esp_corner_box);
            ImGui::ColorEdit3("Name color", g_esp_name_color);
            ImGui::TextDisabled("Stage 1 placeholder — ESP arrives in Stage 3.");
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Aimbot")) {
            ImGui::Checkbox("Enabled", &g_aim_enabled);
            ImGui::SliderFloat("Smooth X", &g_aim_smooth_x, 1.0f, 20.0f);
            ImGui::SliderFloat("Smooth Y", &g_aim_smooth_y, 1.0f, 20.0f);
            ImGui::SliderInt("Target switch delay (ms)", &g_aim_switch_delay_ms, 0, 1000);
            ImGui::TextDisabled("Stage 1 placeholder — aimbot arrives in Stage 4.");
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Misc")) {
            ImGui::Checkbox("Show FPS overlay", &g_misc_show_fps);
            ImGui::TextDisabled("Config save/load and quick actions arrive after v1 core.");
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Settings")) {
            ImGui::Text("Noctis v%s — Stage 1 core skeleton", NOCTIS_VERSION_STRING);
            ImGui::Text("Log file: %s", log::file_path().c_str());
            const ImGuiIO& io = ImGui::GetIO();
            ImGui::Text("Display: %.0f x %.0f", io.DisplaySize.x, io.DisplaySize.y);
            ImGui::Text("Frame rate: %.1f fps", io.Framerate);
            if (ImGui::Button("Write test line to log")) {
                log::info("settings: test line requested from the menu");
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

}  // namespace

void draw() {
    draw_button();

    auto& st = ui::state();
    if (!st.menu_open.load()) return;

    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x * 0.62f, io.DisplaySize.y * 0.68f),
                             ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(
        ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_FirstUseEver,
        ImVec2(0.5f, 0.5f));

    bool open = true;
    if (ImGui::Begin("Noctis", &open)) {
        draw_tabs();
    }
    ImGui::End();

    if (!open && st.menu_open.load()) {
        // Closed via the window's close button: keep the shared state in
        // sync (the input thread reads it for touch swallowing).
        st.menu_open.store(false);
        log::info("menu: closed from window close button");
    }
}

}  // namespace noctis::menu

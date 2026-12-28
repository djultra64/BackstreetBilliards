// Backstreet Billiards PC port by djultra64.
#include "input_detail.hpp"
#include "hud_font.hpp"

#include <imgui.h>

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <initializer_list>

namespace billiards::input {
namespace {

using namespace detail;

std::atomic<Language> g_language{Language::English};

Glyph unbound() {
    return {GlyphShape::Unbound, local("Unbound", "Sin asignar")};
}

Glyph button(const char* label) {
    return {GlyphShape::Button, label};
}

Glyph faceGlyph(PadStyle style, int position) {
    // SDL's first four IDs are south, east, west and north. The glyphs
    // below describe the hardware at those same positions.
    static constexpr const char* xbox[] = {"A", "B", "X", "Y"};
    static constexpr const char* nintendo[] = {"B", "A", "Y", "X"};
    static constexpr GlyphShape psShapes[] = {
        GlyphShape::Cross, GlyphShape::Circle, GlyphShape::Square, GlyphShape::Triangle
    };
    switch (style) {
    case PadStyle::Xbox:
    case PadStyle::Xbox360: return button(xbox[position]);
    case PadStyle::Switch: return button(nintendo[position]);
    case PadStyle::PS3:
    case PadStyle::PS4:
    case PadStyle::PS5: {
        const char* psNames[] = {local("Cross", "Cruz"), local("Circle", "Círculo"),
                                 local("Square", "Cuadrado"), local("Triangle", "Triángulo")};
        return {psShapes[position], psNames[position]};
    }
    case PadStyle::Generic: {
        const char* positions[] = {local("Bottom", "Inferior"), local("Right face", "Frontal derecho"),
                                   local("Left face", "Frontal izquierdo"), local("Top", "Superior")};
        return button(positions[position]);
    }
    }
    return unbound();
}

const char* trigger(PadStyle style, bool left) {
    switch (style) {
    case PadStyle::Xbox:
    case PadStyle::Xbox360: return left ? "LT" : "RT";
    case PadStyle::PS3:
    case PadStyle::PS4:
    case PadStyle::PS5: return left ? "L2" : "R2";
    case PadStyle::Switch: return left ? "ZL" : "ZR";
    case PadStyle::Generic:
        return left ? local("Left trigger", "Gatillo izq.") : local("Right trigger", "Gatillo der.");
    }
    return "";
}

const char* shoulder(PadStyle style, bool left) {
    switch (style) {
    case PadStyle::Xbox:
    case PadStyle::Xbox360: return left ? "LB" : "RB";
    case PadStyle::PS3:
    case PadStyle::PS4:
    case PadStyle::PS5: return left ? "L1" : "R1";
    case PadStyle::Switch: return left ? "L" : "R";
    case PadStyle::Generic:
        return left ? local("Left bumper", "Superior izq.") : local("Right bumper", "Superior der.");
    }
    return "";
}

const char* systemButton(PadStyle style, bool start) {
    switch (style) {
    case PadStyle::Xbox: return start ? "Menu" : "View";
    case PadStyle::Xbox360: return start ? "Start" : "Back";
    case PadStyle::PS3: return start ? "Start" : "Select";
    case PadStyle::PS4: return start ? "Options" : "Share";
    case PadStyle::PS5: return start ? "Options" : "Create";
    case PadStyle::Switch: return start ? "+" : "-";
    case PadStyle::Generic: return start ? local("Start", "Inicio") : local("Back", "Atrás");
    }
    return "";
}

bool isSymbol(GlyphShape shape) {
    return shape == GlyphShape::Cross || shape == GlyphShape::Circle ||
           shape == GlyphShape::Square || shape == GlyphShape::Triangle;
}

ImVec2 glyphSize(const Glyph& glyph) {
    const float height = ImGui::GetFontSize() * 1.45f;
    if (isSymbol(glyph.shape)) return {height, height};
    const float width = ImGui::CalcTextSize(glyph.label.c_str()).x + height * 0.55f;
    return {std::max(height, width), height};
}

void drawGlyph(ImDrawList& list, ImVec2 pos, const Glyph& glyph, ImVec2 size,
               float fontSize = 0.0f) {
    const ImVec2 end{pos.x + size.x, pos.y + size.y};
    const ImVec2 center{pos.x + size.x * 0.5f, pos.y + size.y * 0.5f};
    const auto color = ImGui::GetColorU32(
        glyph.shape == GlyphShape::Unbound ? ImGuiCol_TextDisabled : ImGuiCol_Text);
    const float corner = glyph.shape == GlyphShape::Key ? size.y * 0.18f : size.y * 0.42f;
    list.AddRectFilled(pos, end, ImGui::GetColorU32(ImGuiCol_FrameBg), corner);
    list.AddRect(pos, end, ImGui::GetColorU32(ImGuiCol_Border), corner);
    const float radius = size.y * 0.27f;
    const float line = std::max(1.0f, size.y * 0.08f);
    switch (glyph.shape) {
    case GlyphShape::Cross:
        list.AddLine({center.x - radius, center.y - radius}, {center.x + radius, center.y + radius}, color, line);
        list.AddLine({center.x - radius, center.y + radius}, {center.x + radius, center.y - radius}, color, line);
        break;
    case GlyphShape::Circle:
        list.AddCircle(center, radius, color, 0, line);
        break;
    case GlyphShape::Square:
        list.AddRect({center.x - radius, center.y - radius}, {center.x + radius, center.y + radius},
                     color, 0, 0, line);
        break;
    case GlyphShape::Triangle:
        list.AddTriangle({center.x, center.y - radius * 1.15f},
                         {center.x - radius * 1.13f, center.y + radius * 0.80f},
                         {center.x + radius * 1.13f, center.y + radius * 0.80f}, color, line);
        break;
    default: {
        ImFont* font = ImGui::GetFont();
        if (fontSize <= 0) fontSize = ImGui::GetFontSize();
        const auto labelSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0, glyph.label.c_str());
        list.AddText(font, fontSize, {center.x - labelSize.x * 0.5f, center.y - labelSize.y * 0.5f},
                     color, glyph.label.c_str());
        break;
    }
    }
}

struct PromptText {
    Action action;
    const char* en;
    const char* es;
};

struct PromptRect {
    ImVec2 min;
    ImVec2 max;
};

PromptRect guestRect(const ImVec2& min, const ImVec2& max, float width,
                     float left, float top, float right, float bottom) {
    const float scaleX = (max.x - min.x) / width;
    const float scaleY = (max.y - min.y) / 240.0f;
    return {{min.x + left * scaleX, min.y + top * scaleY},
            {min.x + right * scaleX, min.y + bottom * scaleY}};
}

enum class PromptBackground { Rail, Title, Menu };

constexpr ImU32 kHudWhite = IM_COL32(248, 244, 235, 255);
constexpr ImU32 kInlayInk = IM_COL32(46, 32, 27, 255);
constexpr float kInlayCapScale = 0.76f;

bool roundInlay(const Glyph& glyph) {
    return isSymbol(glyph.shape) ||
           (glyph.shape == GlyphShape::Button && glyph.label.size() == 1);
}

float hudGlyphWidth(const Glyph& glyph, float capHeight) {
    if (glyph.shape == GlyphShape::Unbound) return hud::measure(glyph.label.c_str(), capHeight);
    if (roundInlay(glyph)) return capHeight * 1.30f;
    return std::max(capHeight * 1.16f,
                    hud::measure(glyph.label.c_str(), capHeight * kInlayCapScale) +
                    capHeight * 0.44f);
}

void drawHudSymbol(ImDrawList& list, ImVec2 center, GlyphShape shape, float size) {
    const float r = size * 0.26f;
    const float line = std::max(1.0f, size * 0.08f);
    switch (shape) {
    case GlyphShape::Cross:
        list.AddLine({center.x - r, center.y - r}, {center.x + r, center.y + r}, kInlayInk, line);
        list.AddLine({center.x - r, center.y + r}, {center.x + r, center.y - r}, kInlayInk, line);
        break;
    case GlyphShape::Circle:
        list.AddCircle(center, r, kInlayInk, 0, line);
        break;
    case GlyphShape::Square:
        list.AddRect({center.x - r, center.y - r}, {center.x + r, center.y + r}, kInlayInk,
                     0.0f, 0, line);
        break;
    case GlyphShape::Triangle:
        list.AddTriangle({center.x, center.y - 1.15f * r},
                         {center.x - 1.15f * r, center.y + 0.8f * r},
                         {center.x + 1.15f * r, center.y + 0.8f * r}, kInlayInk, line);
        break;
    default:
        break;
    }
}

void drawHudGlyph(ImDrawList& list, ImVec2 pos, const Glyph& glyph, float capHeight) {
    if (glyph.shape == GlyphShape::Unbound) {
        hud::draw(list, pos, glyph.label.c_str(), capHeight, kHudWhite);
        return;
    }

    const float width = hudGlyphWidth(glyph, capHeight);
    const ImVec2 center{pos.x + width * 0.5f, pos.y + capHeight * 0.54f};
    const float rim = std::max(1.0f, capHeight * 0.07f);
    const ImU32 shadow = IM_COL32(68, 37, 29, 255);
    const ImU32 edge = IM_COL32(169, 112, 67, 255);
    const ImU32 ivory = IM_COL32(245, 226, 188, 255);
    if (roundInlay(glyph)) {
        const float radius = width * 0.5f;
        // The dark rim and offset ivory center echo an inlaid billiard ball.
        list.AddCircleFilled(center, radius, shadow);
        list.AddCircleFilled(center, radius - rim, edge);
        list.AddCircleFilled({center.x - rim * 0.28f, center.y - rim * 0.35f},
                             radius - rim * 1.9f, ivory);
    } else {
        const float halfHeight = capHeight * 0.62f;
        const ImVec2 top{pos.x, center.y - halfHeight};
        const ImVec2 bottom{pos.x + width, center.y + halfHeight};
        list.AddRectFilled(top, bottom, shadow, rim);
        list.AddRectFilledMultiColor({top.x + rim, top.y + rim},
                                     {bottom.x - rim, bottom.y - rim},
                                     ivory, ivory, edge, edge);
    }
    if (isSymbol(glyph.shape)) {
        drawHudSymbol(list, center, glyph.shape, width);
        return;
    }
    const float glyphCap = capHeight * kInlayCapScale;
    const float glyphWidth = hud::measure(glyph.label.c_str(), glyphCap);
    hud::draw(list, {center.x - glyphWidth * 0.5f, center.y - glyphCap * 0.5f},
              glyph.label.c_str(), glyphCap, kInlayInk, false);
}

void drawCompactRow(ImDrawList& list, const PromptRect& rect, const Glyphs& bound,
                    std::initializer_list<PromptText> prompts, PromptBackground background) {
    const bool rail = background == PromptBackground::Rail;
    if (background == PromptBackground::Title || background == PromptBackground::Menu)
        list.AddRectFilled(rect.min, rect.max, IM_COL32(0, 0, 0, 255));
    if (!prompts.size()) return;

    const float height = rect.max.y - rect.min.y;
    const float width = rect.max.x - rect.min.x;
    const float padding = height * 0.12f;
    const float available = width - padding * 2.0f;
    if (available <= 0 || height <= 0) return;

    // Cap height of the original table text is approximately 7 guest pixels.
    float capHeight = height * 0.39f;
    if (background == PromptBackground::Title) capHeight = height * 0.31f;
    if (background == PromptBackground::Menu) capHeight = height * 0.46f;
    const auto rowWidth = [&](float cap) {
        float result = cap * 0.86f * static_cast<float>(prompts.size() - 1);
        for (const auto& prompt : prompts) {
            result += hudGlyphWidth(bound[index(prompt.action)], cap) + cap * 0.32f;
            result += hud::measure(local(prompt.en, prompt.es), cap);
        }
        return result;
    };
    const float wanted = rowWidth(capHeight);
    if (wanted > available) capHeight *= available / wanted;
    if (capHeight < 2.0f) return;
    const float y = rect.min.y + (height - capHeight * 1.36f) * 0.5f;
    float x = rail ? rect.min.x + padding : rect.min.x + (width - rowWidth(capHeight)) * 0.5f;
    list.PushClipRect(rect.min, rect.max, true);
    for (const auto& prompt : prompts) {
        const Glyph& glyph = bound[index(prompt.action)];
        drawHudGlyph(list, {x, y}, glyph, capHeight);
        x += hudGlyphWidth(glyph, capHeight) + capHeight * 0.32f;
        const char* label = local(prompt.en, prompt.es);
        hud::draw(list, {x, y}, label, capHeight, kHudWhite);
        x += hud::measure(label, capHeight) + capHeight * 0.86f;
    }
    list.PopClipRect();
}

void coverOriginalSquare(ImDrawList& list, const PromptRect& rect) {
    // Sampled from the beige immediately around the icon. Feather only
    // through the surrounding blank pixels, short of POWER CHANGE.
    constexpr float xs[] = {0.0f, 0.047f, 0.945f, 1.0f};
    constexpr float ys[] = {0.0f, 0.049f, 0.971f, 1.0f};
    const float width = rect.max.x - rect.min.x;
    const float height = rect.max.y - rect.min.y;
    const auto color = [&](int x, int y) {
        const float across = xs[x];
        const float shade = 1.0f - ys[y];
        const int alpha = (x == 0 || x == 3 || y == 0 || y == 3) ? 0 : 255;
        return IM_COL32(static_cast<int>(216 - across * 10),
                        static_cast<int>(192 - across * 10 - shade * 3),
                        static_cast<int>(175 - across * 14 - shade * 4), alpha);
    };
    for (int row = 0; row != 3; ++row) {
        for (int col = 0; col != 3; ++col) {
            list.AddRectFilledMultiColor(
                {rect.min.x + width * xs[col], rect.min.y + height * ys[row]},
                {rect.min.x + width * xs[col + 1], rect.min.y + height * ys[row + 1]},
                color(col, row), color(col + 1, row), color(col + 1, row + 1), color(col, row + 1));
        }
    }
}

// Returns true when the active binding needs its full label on the rail.
bool drawPowerBinding(ImDrawList& list, const PromptRect& rect, const Glyph& glyph, bool active) {
    if (active && glyph.shape == GlyphShape::Square) return false;
    coverOriginalSquare(list, rect);
    if (!active) return false;
    const float height = rect.max.y - rect.min.y;
    const float width = rect.max.x - rect.min.x;
    const float cap = height * 0.68f;
    const float glyphWidth = hudGlyphWidth(glyph, cap);
    if (glyph.shape == GlyphShape::Unbound ||
        (!isSymbol(glyph.shape) && glyph.label.size() > 3) || glyphWidth > width * 0.92f)
        return true;
    const ImVec2 pos{rect.min.x + (width - glyphWidth) * 0.5f,
                     rect.min.y + height * 0.5f - cap * 0.54f};
    list.PushClipRect(rect.min, rect.max, true);
    drawHudGlyph(list, pos, glyph, cap);
    list.PopClipRect();
    return false;
}

const char* errorText(SettingsError error) {
    switch (error) {
    case SettingsError::Read:
        return local("Could not read saved controls. Defaults are active.",
                     "No se pudieron leer los controles guardados. Se usan los predeterminados.");
    case SettingsError::Directory:
        return local("The controls settings directory is unavailable.",
                     "La carpeta de ajustes de controles no está disponible.");
    case SettingsError::Save:
        return local("Could not save controls. Your current bindings are still active.",
                     "No se pudieron guardar los controles. Siguen activas tus asignaciones actuales.");
    case SettingsError::None: return "";
    }
    return "";
}

void drawBinding(Action action, CaptureDevice device, const char* label) {
    if (ImGui::Button((std::string(label) + "###binding").c_str()))
        beginCapture(action, device);
    ImGui::SameLine();
    if (ImGui::SmallButton(local("Edit###options", "Editar###options")))
        ImGui::OpenPopup("binding-options");
    if (ImGui::BeginPopup("binding-options")) {
        if (ImGui::Selectable(local("Restore default", "Restablecer predeterminado"))) {
            if (device == CaptureDevice::Keyboard) setDraftKey(action, actionSpecs[index(action)].key);
            else setDraftPad(action, {});
        }
        if (ImGui::Selectable(local("Clear binding", "Quitar asignación"))) {
            if (device == CaptureDevice::Keyboard) setDraftKey(action, SDL_SCANCODE_UNKNOWN);
            else setDraftPad(action, {PadKind::None, 0});
        }
        ImGui::EndPopup();
    }
}

} // namespace

void setLanguage(Language language) {
    g_language.store(language, std::memory_order_relaxed);
}

namespace detail {

const char* local(const char* en, const char* es) {
    return g_language.load(std::memory_order_relaxed) == Language::Spanish ? es : en;
}

Glyph gamepadGlyph(PadStyle style, PadBind bind) {
    if (bind.kind == PadKind::AxisNegative || bind.kind == PadKind::AxisPositive) {
        const bool positive = bind.kind == PadKind::AxisPositive;
        switch (bind.code) {
        case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: return button(trigger(style, true));
        case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: return button(trigger(style, false));
        case SDL_GAMEPAD_AXIS_LEFTX: return button(positive ? local("LS Right", "Stick izq. a la der.") : local("LS Left", "Stick izq. a la izq."));
        case SDL_GAMEPAD_AXIS_LEFTY: return button(positive ? local("LS Down", "Stick izq. abajo") : local("LS Up", "Stick izq. arriba"));
        case SDL_GAMEPAD_AXIS_RIGHTX: return button(positive ? local("RS Right", "Stick der. a la der.") : local("RS Left", "Stick der. a la izq."));
        case SDL_GAMEPAD_AXIS_RIGHTY: return button(positive ? local("RS Down", "Stick der. abajo") : local("RS Up", "Stick der. arriba"));
        default: return unbound();
        }
    }
    if (bind.kind != PadKind::Button) return unbound();
    if (bind.code >= SDL_GAMEPAD_BUTTON_SOUTH && bind.code <= SDL_GAMEPAD_BUTTON_NORTH)
        return faceGlyph(style, bind.code - SDL_GAMEPAD_BUTTON_SOUTH);
    switch (bind.code) {
    case SDL_GAMEPAD_BUTTON_BACK: return button(systemButton(style, false));
    case SDL_GAMEPAD_BUTTON_START: return button(systemButton(style, true));
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return button(shoulder(style, true));
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return button(shoulder(style, false));
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return button(local("D-pad Up", "Cruceta arriba"));
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return button(local("D-pad Down", "Cruceta abajo"));
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return button(local("D-pad Left", "Cruceta izq."));
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return button(local("D-pad Right", "Cruceta der."));
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:
        if (style == PadStyle::PS3 || style == PadStyle::PS4 || style == PadStyle::PS5) return button("L3");
        return button(local("Left stick click", "Pulsar stick izq."));
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
        if (style == PadStyle::PS3 || style == PadStyle::PS4 || style == PadStyle::PS5) return button("R3");
        return button(local("Right stick click", "Pulsar stick der."));
    case SDL_GAMEPAD_BUTTON_GUIDE: return button(local("Home", "Inicio"));
    case SDL_GAMEPAD_BUTTON_TOUCHPAD: return button(local("Touchpad", "Panel táctil"));
    case SDL_GAMEPAD_BUTTON_MISC1:
        if (style == PadStyle::Xbox) return button("Share");
        if (style == PadStyle::PS5) return button(local("Mute", "Silenciar"));
        if (style == PadStyle::Switch) return button(local("Capture", "Captura"));
        break;
    default: break;
    }
    return {GlyphShape::Button, local("Button ", "Botón ") + std::to_string(bind.code + 1)};
}

} // namespace detail

void feedMenuNavigation(bool enabled) {
    static thread_local ImGuiContext* context = nullptr;
    static thread_local bool wasEnabled = false;
    static thread_local ActionMask blocked = 0;
    if (context != ImGui::GetCurrentContext()) {
        context = ImGui::GetCurrentContext();
        wasEnabled = false;
    }
    const ActionMask down = enabled ? menuActionsDown() : 0;
    if (!wasEnabled) blocked = down;
    blocked &= down;
    const ActionMask pressed = down & ~blocked;
    wasEnabled = enabled;
    ImGuiIO& io = ImGui::GetIO();
    if (enabled) {
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    }
    io.AddKeyEvent(ImGuiKey_GamepadDpadUp, (pressed & actionBit(Action::Up)) != 0);
    io.AddKeyEvent(ImGuiKey_GamepadDpadDown, (pressed & actionBit(Action::Down)) != 0);
    io.AddKeyEvent(ImGuiKey_GamepadDpadLeft, (pressed & actionBit(Action::Left)) != 0);
    io.AddKeyEvent(ImGuiKey_GamepadDpadRight, (pressed & actionBit(Action::Right)) != 0);
    io.AddKeyEvent(ImGuiKey_GamepadFaceDown, (pressed & actionBit(Action::Confirm)) != 0);
    io.AddKeyEvent(ImGuiKey_GamepadFaceRight, (pressed & actionBit(Action::Cancel)) != 0);
}

ImVec2 drawPrompt(ImDrawList& list, const ImVec2& pos, const Glyph& glyph, const char* label) {
    const ImVec2 size = glyphSize(glyph);
    drawGlyph(list, pos, glyph, size);
    if (!label || !*label) return size;
    const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
    list.AddText({pos.x + size.x + gap, pos.y + (size.y - ImGui::GetFontSize()) * 0.5f},
                 ImGui::GetColorU32(ImGuiCol_Text), label);
    return {size.x + gap + ImGui::CalcTextSize(label).x, size.y};
}

void drawMenuPrompt(Action action, const char* label, int seat) {
    if (index(action) >= kActionCount) return;
    const auto bound = glyphs(seat);
    const Glyph& glyph = bound[index(action)];
    const ImVec2 size = drawPrompt(*ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), glyph, label);
    ImGui::Dummy(size);
    if (isSymbol(glyph.shape) && ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", glyph.label.c_str());
}

void drawGameplayPrompts(ImDrawList& list, const ImVec2& min, const ImVec2& max) {
    if (max.x <= min.x || max.y <= min.y) return;
    const auto [context, bound, embedded, table] = gameplaySnapshot();
    const auto scene = context.scene;
    using A = Action;
    using B = PromptBackground;

    if (embedded & EmbeddedStart) {
        const auto rect = guestRect(min, max, 320, 60, 164, 260, 188);
        if (scene == GameplayScene::PressStart)
            drawCompactRow(list, rect, bound, {{A::Start, "Start", "Iniciar"}}, B::Title);
        else
            drawCompactRow(list, rect, bound, {}, B::Title);
    }
    if (embedded & EmbeddedMenu) {
        const auto rect = guestRect(min, max, 320, 34, 203, 270, 218);
        if (scene == GameplayScene::Menu)
            drawCompactRow(list, rect, bound,
                           {{A::Confirm, "Select", "Elegir"}, {A::Cancel, "Back", "Volver"}}, B::Menu);
        else
            drawCompactRow(list, rect, bound, {}, B::Menu);
    }
    if (!table) return;

    bool showPowerBindingOnRail = false;
    if (embedded & EmbeddedPower) {
        // The original Square is just left of the blue legend. Repaint only
        // that medallion, leaving both labels, the bar and the bezel intact.
        const auto square = guestRect(min, max, 512, 242.3f, 200.5f, 260.6f, 210.65f);
        showPowerBindingOnRail = drawPowerBinding(list, square, bound[index(A::CueContact)],
                                                  scene == GameplayScene::ShotPower);
    }
    // One compact strip below the verified 512x240 table HUD. The left
    // placement leaves the cue and the right-side Ball In Hand badge clear.
    const auto rail = guestRect(min, max, 512, 16, 220, 235, 238);
    if (scene == GameplayScene::Aim && context.cueBallInHand)
        drawCompactRow(list, rail, bound,
                       {{A::Cancel, "Hold to place", "Mantén para colocar"}, {A::Confirm, "Set aim", "Fijar tiro"}},
                       B::Rail);
    else if (scene == GameplayScene::Aim)
        drawCompactRow(list, rail, bound, {{A::Confirm, "Set aim", "Fijar tiro"}}, B::Rail);
    else if (scene == GameplayScene::BallPlacement)
        drawCompactRow(list, rail, bound, {{A::Cancel, "Release to aim", "Suelta para apuntar"}}, B::Rail);
    else if (scene == GameplayScene::ShotPower && showPowerBindingOnRail)
        drawCompactRow(list, rail, bound,
                       {{A::CueContact, "Power change", "Cambiar potencia"},
                        {A::Confirm, "Confirm power", "Confirmar potencia"}}, B::Rail);
    else if (scene == GameplayScene::ShotPower)
        drawCompactRow(list, rail, bound, {{A::Confirm, "Confirm power", "Confirmar potencia"}}, B::Rail);
    else if (scene == GameplayScene::FreeCamera)
        drawCompactRow(list, rail, bound, {{A::FreeCamera, "Exit camera", "Salir de cámara"}}, B::Rail);
    else if (scene == GameplayScene::Menu)
        drawCompactRow(list, rail, bound,
                       {{A::Confirm, "Select", "Elegir"}, {A::Cancel, "Back", "Volver"}}, B::Rail);
}

void drawControlsEditor() {
    const EditorView view = editorView();
    const bool busy = view.capture != CaptureStage::Idle;
    ImGui::PushID("bb-controls");
    if (view.error != SettingsError::None) ImGui::TextWrapped("%s", errorText(view.error));
    if (view.capture == CaptureStage::Keyboard)
        ImGui::TextWrapped("%s", local("Press a key to bind it. Esc cancels.",
                                      "Pulsa una tecla para asignarla. Esc cancela."));
    if (view.capture == CaptureStage::Gamepad)
        ImGui::TextWrapped("%s", local("Press a button or move a stick or trigger. Esc cancels.",
                                      "Pulsa un botón o mueve una palanca o gatillo. Esc cancela."));
    if (view.capture == CaptureStage::Release)
        ImGui::TextWrapped("%s", local("Release the control to continue.", "Suelta el control para continuar."));
    if ((view.capture == CaptureStage::Keyboard || view.capture == CaptureStage::Gamepad) &&
        ImGui::Button(local("Cancel capture", "Cancelar asignación")))
        cancelCapture();

    ImGui::BeginDisabled(busy);
    const char* families[] = {local("Automatic", "Automática"), "Xbox", "PlayStation", "Nintendo Switch"};
    int family = static_cast<int>(view.draft.family);
    if (ImGui::Combo(local("Controller family###family", "Familia del mando###family"), &family, families, 4))
        setDraftFamily(static_cast<Family>(family));

    if (ImGui::BeginTable("bindings", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
        ImGui::TableSetupColumn(local("Action", "Acción"));
        ImGui::TableSetupColumn(local("Keyboard", "Teclado"));
        ImGui::TableSetupColumn(local("Controller", "Mando"));
        ImGui::TableHeadersRow();
        for (std::size_t i = 0; i < kActionCount; ++i) {
            const auto action = static_cast<Action>(i);
            const auto key = keyboardGlyph(view.draft.keys[i]);
            const auto binding = view.draft.pads[i];
            const auto pad = gamepadGlyph(view.style, binding.kind == PadKind::Default ? defaultPad(action) : binding);
            ImGui::PushID(static_cast<int>(i));
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextWrapped("%s", actionName(action));
            ImGui::TableSetColumnIndex(1);
            ImGui::PushID("keyboard");
            drawBinding(action, CaptureDevice::Keyboard, key.label.c_str());
            ImGui::PopID();
            ImGui::TableSetColumnIndex(2);
            ImGui::PushID("gamepad");
            drawBinding(action, CaptureDevice::Gamepad, pad.label.c_str());
            if (binding.kind == PadKind::Default && actionSpecs[i].alternate.kind != PadKind::None) {
                const auto alternate = gamepadGlyph(view.style, actionSpecs[i].alternate);
                ImGui::TextDisabled("%s", alternate.label.c_str());
            }
            ImGui::PopID();
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::EndDisabled();
    ImGui::PopID();
}

void drawControlsFooter() {
    // Keep these reachable when a smaller window scrolls the list of bindings.
    const EditorView view = editorView();
    ImGui::BeginDisabled(view.capture != CaptureStage::Idle);
    ImGui::BeginDisabled(!view.dirty && view.error == SettingsError::None);
    if (ImGui::Button(local("Apply", "Aplicar"))) applyControlsEdits();
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!view.dirty);
    if (ImGui::Button(local("Discard changes", "Descartar cambios"))) discardControlsEdits();
    ImGui::EndDisabled();
    ImGui::EndDisabled();
}

} // namespace billiards::input

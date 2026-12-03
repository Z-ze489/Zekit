// =====================================================================
//  Global per-widget-TYPE style -- minimal example
// =====================================================================
//
//  What it shows:
//    - Kit::style<Kit::Button>.Set(...) restyles EVERY Button in the app;
//    - style<Kit::Button, Tag> defines a variant, selected per instance with
//      btn.SetStyle<Tag>() -- tags are C++ types, never strings;
//    - SetGeometry sets size (position stays with the layout);
//    - one instance opts out with SetUseGlobalStyle(false);
//    - overrides survive theme switches, because they are folded into the
//      theme copy the window injects (see ZeGlobalStyle.h).
//
//  Build:
//      cmake -S examples/globalstyle -B build/globalstyle
//      cmake --build build/globalstyle -j
//      Windows: build/globalstyle/bin/ZekitGlobalStyle.exe
//      Linux  : build/globalstyle/bin/ZekitGlobalStyle
// =====================================================================
#include <Zekit.h>
#include <ZekitApp.h>
#include <ZeButton.h>
#include <ZePanel.h>

namespace {

    // Style tags: empty structs used purely as types. Adding a variant means
    // adding a type, which is exactly the point -- a typo cannot compile.
    struct PrimaryButton {};
    struct GhostButton {};

    // The house style every Button starts from (tag = void).
    void ApplyBaseButtonStyle() {
        Kit::style<Kit::Button>.Set([](Kit::ButtonStyle& s) {
            s.box.radiusMode = Kit::RadiusMode::Capsule;
            s.box.padding.left = s.box.padding.right = 22.0f;
            s.box.padding.top = s.box.padding.bottom = 10.0f;
            s.box.colors.get(Kit::WidgetState::Normal).background = Kit::Color4f::FromHex(0x334155);
            s.text.colors.get(Kit::WidgetState::Normal).text = Kit::Color4f::White();
            s.text.font.pixelSize = 15;
        });
        Kit::style<Kit::Button>.SetGeometry({ 200.0f, 42.0f });
    }

    // Variant 1: filled blue. Inherits everything the base style did not touch.
    void ApplyPrimaryButtonStyle() {
        Kit::style<Kit::Button, PrimaryButton>.Set([](Kit::ButtonStyle& s) {
            auto& normal = s.box.colors.get(Kit::WidgetState::Normal);
            auto& hover  = s.box.colors.get(Kit::WidgetState::Hover);
            auto& press  = s.box.colors.get(Kit::WidgetState::Pressed);
            normal.background = Kit::Color4f::FromHex(0x2563EB);
            hover.background  = Kit::Color4f::FromHex(0x1D4ED8);
            press.background  = Kit::Color4f::FromHex(0x1E40AF);
            normal.border = hover.border = press.border = Kit::Color4f::Transparent();

            // Text color lives in TextStyle::colors (writing it into the box
            // copy is dead data -- see ColorSet in ZeBoxStyle.h).
            s.text.colors.get(Kit::WidgetState::Normal).text = Kit::Color4f::White();
            s.text.font.pixelSize = 16;
        });
        // A variant may also reshape itself (here: a bit wider).
        Kit::style<Kit::Button, PrimaryButton>.SetGeometry({ 220.0f, 42.0f });
    }

    // Variant 2: outlined "ghost" button.
    void ApplyGhostButtonStyle() {
        Kit::style<Kit::Button, GhostButton>.Set([](Kit::ButtonStyle& s) {
            auto& normal = s.box.colors.get(Kit::WidgetState::Normal);
            // A near-white body rather than fully transparent: BoxWidget has a
            // dedicated "border only" paint path for alpha == 0, and that path
            // draws square edges -- the capsule radius would not show.
            normal.background = Kit::Color4f::FromHex(0xF8FAFC);
            normal.border = Kit::Color4f::FromHex(0xCBD5E1);
            s.box.border.width[0] = s.box.border.width[1] =
            s.box.border.width[2] = s.box.border.width[3] = 1.0f;
            s.text.colors.get(Kit::WidgetState::Normal).text = Kit::Color4f::FromHex(0x1E293B);
            s.text.font.pixelSize = 14;
        });
    }

} // namespace

ZEKIT_APP_ENTRY(globalStyleApp) {
    Kit::Window win;
    win.SetTitle("Zekit - global widget style");
    win.SetSize(640, 480);
    win.SetTheme(Kit::Themes::Light());

    Kit::Panel root;
    root.SetPadding(28.0f, 24.0f);
    root.SetSpacing(14.0f);
    // Start, not Stretch: otherwise the VBox stretches every button to the
    // panel width and the geometry override (200 px) would be invisible.
    root.SetAlign(Kit::AlignItems::Start);

    Kit::Button plain("Default (no tag)");
    Kit::Button primary("Primary tag");
    Kit::Button ghost("Ghost tag");
    primary.SetStyle<PrimaryButton>();
    ghost.SetStyle<GhostButton>();

    // The one and only difference: this instance ignores the global table and
    // keeps following the window's plain theme.
    Kit::Button detached("Detached: SetUseGlobalStyle(false)");
    detached.SetUseGlobalStyle(false);

    Kit::Button reset("Reset all global styles");
    reset.SetOnClick([] {
        Kit::ClearGlobalStyles();
        ApplyBaseButtonStyle();
    });

    root.AddWidget(std::move(plain));
    root.AddWidget(std::move(primary));
    root.AddWidget(std::move(ghost));
    root.AddWidget(std::move(detached));
    root.AddWidget(std::move(reset));

    win.AddWidget(std::move(root));

    // Populate the table before the first frame so nothing flashes back to the
    // default look. (Also works after Show(): live windows get re-injected.)
    ApplyBaseButtonStyle();
    ApplyPrimaryButtonStyle();
    ApplyGhostButtonStyle();

    win.Show();
    return win.exec();
}

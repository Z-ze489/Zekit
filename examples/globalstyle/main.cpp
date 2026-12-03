// =====================================================================
//  Global per-widget-TYPE style -- minimal example
// =====================================================================
//
//  What it shows:
//    - Kit::style<Kit::Button>.Set(...) restyles EVERY Button in the app;
//    - a single instance opts out with SetUseGlobalStyle(false);
//    - the override survives theme switches, because it is folded into the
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

    // The whole "brand" for buttons, written once. `s` is a Kit::ButtonStyle --
    // the compiler deduces the section type from the widget type, so a typo
    // such as s.textt fails to compile instead of silently doing nothing.
    void ApplyBrandButtonStyle() {
        Kit::style<Kit::Button>.Set([](Kit::ButtonStyle& s) {
            s.box.radiusMode = Kit::RadiusMode::Capsule;

            auto& normal = s.box.colors.get(Kit::WidgetState::Normal);
            auto& hover  = s.box.colors.get(Kit::WidgetState::Hover);
            auto& press  = s.box.colors.get(Kit::WidgetState::Pressed);
            normal.background = Kit::Color4f::FromHex(0x2563EB);
            hover.background  = Kit::Color4f::FromHex(0x1D4ED8);
            press.background  = Kit::Color4f::FromHex(0x1E40AF);
            normal.border = hover.border = press.border = Kit::Color4f::Transparent();

            // Padding: text needs air on the sides, a capsule needs more.
            s.box.padding.left = s.box.padding.right = 22.0f;
            s.box.padding.top = s.box.padding.bottom = 10.0f;

            // Text color lives in TextStyle::colors (writing it into the box
            // copy is dead data -- see ColorSet in ZeBoxStyle.h).
            s.text.colors.get(Kit::WidgetState::Normal).text = Kit::Color4f::White();
            s.text.colors.get(Kit::WidgetState::Hover).text = Kit::Color4f::White();
            s.text.font.pixelSize = 15;
        });
    }

} // namespace

ZEKIT_APP_ENTRY(globalStyleApp) {
    Kit::Window win;
    win.SetTitle("Zekit - global widget style");
    win.SetSize(640, 460);
    win.SetTheme(Kit::Themes::Light());

    Kit::Panel root;
    root.SetPadding(28.0f, 24.0f);
    root.SetSpacing(14.0f);

    Kit::Button first("Follows the global style");
    Kit::Button second("Also follows it");

    // The one and only difference: this instance ignores the global table and
    // keeps following the window's plain theme.
    Kit::Button detached("Detached: SetUseGlobalStyle(false)");
    detached.SetUseGlobalStyle(false);

    Kit::Button apply("Set global Button style");
    Kit::Button reset("Reset global Button style");

    apply.SetOnClick([] { ApplyBrandButtonStyle(); });
    reset.SetOnClick([] { Kit::GlobalStyle<Kit::Button>::Reset(); });

    root.AddWidget(std::move(first));
    root.AddWidget(std::move(second));
    root.AddWidget(std::move(detached));
    root.AddWidget(std::move(apply));
    root.AddWidget(std::move(reset));

    win.AddWidget(std::move(root));

    // Off-tree setup also works: the table is already populated before the
    // first frame, so nothing flashes back to the default look.
    ApplyBrandButtonStyle();

    win.Show();
    return win.exec();
}

// ZeSystemTheme.cpp: turns the platform's own appearance (Kit::Themes::System
// and Kit::Themes::SystemFont) into a derived Theme. The platform layer exposes
// plain data through Plat::ReadSystemTheme/ReadSystemFont; this file keeps all
// color/font decisions in the Kit layer.

#include "pch.h"

#include "include/ZeTheme.h"
#include "include/ZeLog.h"
#include "ZePlatformWindow.h"

#include <cstdlib>
#include <optional>
#include <string>

namespace Kit {

    namespace Themes {

        namespace {

            Color4f FromRgb(uint32_t rgb) {
                return Color4f::FromHex(rgb);
            }

            Color4f OnAccent(const Color4f& accent) {
                return WcagLuminance(accent) > 0.55f
                    ? Color4f::FromHex(0x0B1220)
                    : Color4f::White();
            }

            Theme BuildTheme(const Plat::SystemThemeInfo& info, bool dark) {
                Theme t = dark ? Theme(Dark()) : Theme(Light());

                // A system palette describes its own polarity; when the caller
                // forces the opposite polarity, keep the neutral base theme and
                // only carry over the polarity-independent parts (accent etc.).
                if (info.hasPalette && info.dark == dark) {
                    t.bg       = FromRgb(info.backgroundRgb);
                    t.surface  = FromRgb(info.surfaceRgb);
                    t.border   = FromRgb(info.borderRgb);
                    t.text     = FromRgb(info.textRgb);
                    t.muted    = FromRgb(info.mutedRgb);
                    t.disabled = FromRgb(info.disabledRgb);
                }

                if (info.hasAccent) {
                    t.primary      = FromRgb(info.accentRgb);
                    t.primaryHover = t.primary.darken(0.08f);
                    t.primaryPress = t.primary.darken(0.16f);
                    t.onPrimary    = OnAccent(t.primary);
                }

                if (info.hasSemantic) {
                    t.danger  = FromRgb(info.dangerRgb);
                    t.success = FromRgb(info.successRgb);
                    t.warning = FromRgb(info.warningRgb);
                }

                if (info.hasReduceMotion)
                    t.reduceMotion = info.reduceMotion;

                t.name = dark ? "system-dark" : "system-light";
                Derive(t);
                return t;
            }

            bool EnvDisabled(const char* name) {
                const char* v = std::getenv(name);
                return v && *v == '0';
            }

            bool SystemThemeDisabled() {
                // Opt-out for hosts / tests that want Zekit's own look everywhere.
                return EnvDisabled("ZEKIT_SYSTEM_THEME");
            }

            std::optional<Theme> Resolve(bool forcedDark, bool hasForced) {
                if (SystemThemeDisabled()) return std::nullopt;

                Plat::SystemThemeInfo info;
                if (!Plat::ReadSystemTheme(info) || !info.valid)
                    return std::nullopt;

                const bool dark = hasForced ? forcedDark : info.dark;
                if (Plat::TraceTheme()) {
                    ZEKIT_LOGD("theme",
                        "system theme <- source=%s dark=%d palette=%d accent=%d",
                        info.source.empty() ? "unknown" : info.source.c_str(),
                        dark ? 1 : 0, info.hasPalette ? 1 : 0, info.hasAccent ? 1 : 0);
                }

                Theme theme = BuildTheme(info, dark);
                if (auto font = SystemFont()) {
                    theme.fontFamily = font->family;
                    theme.fontFile = font->file;
                }
                return theme;
            }

        } // namespace

        std::optional<Theme> System() {
            return Resolve(false, false);
        }

        std::optional<Theme> System(bool dark) {
            return Resolve(dark, true);
        }

        std::optional<SystemFontInfo> SystemFont() {
            // ZEKIT_SYSTEM_THEME=0 disables the whole system appearance;
            // ZEKIT_SYSTEM_FONT=0 disables only the system font.
            if (SystemThemeDisabled() || EnvDisabled("ZEKIT_SYSTEM_FONT"))
                return std::nullopt;

            Plat::SystemFontInfo info;
            if (!Plat::ReadSystemFont(info) || !info.valid || info.file.empty())
                return std::nullopt;

            if (Plat::TraceTheme()) {
                ZEKIT_LOGD("theme", "system font <- source=%s family=%s file=%s",
                    info.source.empty() ? "unknown" : info.source.c_str(),
                    info.family.empty() ? "?" : info.family.c_str(),
                    info.file.c_str());
            }
            return SystemFontInfo{ info.family, info.file };
        }

    } // namespace Themes

} // namespace Kit

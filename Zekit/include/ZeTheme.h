// ZeTheme.h: Theme, the single source of style defaults for the whole library.
// Widgets copy default styles from it at construction;
// switching themes means replacing the Window's copy and re-injecting it into every widget.
// Theme takes no part in rendering, layout, or events; it shares the Window's lifetime, not a global singleton.

#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <string>
#include <map>
#include <vector>
#include <functional>
#include <optional>
#include <utility>
#include "color4f.h"
#include "FontDesc.h"
#include "ZeBoxStyle.h"
#include "ZeTextStyle.h"
#include "ZeFlexStyle.h"

namespace Kit {

    // Component styles: BoxStyle + TextStyle + widget-private fields.

    struct ButtonStyle {
        BoxStyle  box;
        TextStyle text;

        // Button-private fields
        // ButtonVariant variant = Filled;   // Add once the enum is defined
        // ButtonIconPos iconPos = None;
    };

    // Card style (ZeCard.h): box + title row + shadow parameters.
    // Background, border and radius come from `box`;
    // title row and shadow are separate because they distinguish a card from a plain `Panel`.
    struct CardStyle {
        BoxStyle     box;                  // The card's own box (six-state colors / padding / border)
        TextStyle    title;                // Title text (one weight step heavier than body)
        float        titleHeight{ 0.0f };  // Title row height (0 = no title area, content starts at padding)
        bool         shadow{ true };       // Whether to draw a shadow (cards float one step above panels)
        float        shadowOffsetY{ 2.0f };
        float        shadowSpread{ 1.0f };
        Color4f      shadowColor{ 0.0f, 0.0f, 0.0f, 0.10f };

        // Selected state (Card::SetSelected). The normal box colors are used when the card is not selected;
        // a selected card overlays these values instead, keeping its title / content / shadow behavior unchanged.
        Color4f      selectedBackground{ 0.0f, 0.0f, 0.0f, 0.0f };  // Selected card fill (transparent = keep normal background)
        Color4f      selectedBorderColor{ 0.0f, 0.0f, 0.0f, 0.0f }; // Selected card stroke (transparent = keep normal border)
        float        selectedBorderWidth{ 0.0f };                   // Selected stroke width (0 = keep normal border width)
    };

    struct LabelStyle {
        BoxStyle  box;
        TextStyle text;
    };

    // Input style (single-line edit; TextArea will reuse this section)
    struct InputStyle {
        BoxStyle  box;
        TextStyle text;
    };

    // Progress bar style (ZeProgressBar.h): `track` is the full background, `fill` the filled part;
    // each clamps its radius to half its short side.
    // `thumb`/`thumbColor` are only used when SetDraggable(true) makes it a slider; not drawn by default.
    // Colors are single values, not the six-state array;
    struct ProgressStyle {
        BoxStyle  track;          // Track (full background; only padding / border used here, color is trackColor)
        BoxStyle  fill;           // Fill (only box border/padding semantics, color is fillColor)
        BoxStyle  thumb;          // Handle (drawn when draggable; border / radius, color is thumbColor)
        TextStyle text;           // Overlay text (color + size + weight)

        Color4f trackColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Track color (transparent by default = not drawn separately)
        Color4f fillColor{ 0.0f, 0.0f, 0.0f, 1.0f };   // Fill color
        Color4f thumbColor{ 1.0f, 1.0f, 1.0f, 1.0f };  // Handle background (drawn only when draggable)
    };

    // Slider style (ZeSlider.h): progress bar plus a draggable round thumb, adding a `thumb` BoxStyle and `thumbColor`.
    // Track / fill / dot colors are single values, not six-state arrays;
    // interaction state only affects the dot's size / border emphasis.
    // `text` only covers the optional value text (color + size + weight).
    struct SliderStyle {
        BoxStyle  track;          // Track (background only; padding / border / radius used, color is trackColor)
        BoxStyle  fill;           // Filled part (radius semantics only, color is fillColor)
        BoxStyle  thumb;          // Dot (border / radius; color is thumbColor)
        TextStyle text;           // Value text (color + size + weight)

        Color4f trackColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Track color (transparent by default = not drawn separately)
        Color4f fillColor{ 0.0f, 0.0f, 0.0f, 1.0f };   // Filled part color
        Color4f thumbColor{ 1.0f, 1.0f, 1.0f, 1.0f };  // Dot color
    };

    // Checkbox / radio button style (ZeCheckbox.h / ZeRadioButton.h): one indicator + spacing + one label row.
    // indicatorColor = indicator background, indicatorBorderColor = indicator border, markColor = accent (checked square/check or radio fill).
    // Colors are single values, not six-state; box covers the whole widget (empty by default), text covers the label.
    struct CheckboxStyle {
        BoxStyle  box;            // Whole-widget box (empty by default: no background or border)
        TextStyle text;           // Label text (color + size + weight)

        Color4f indicatorColor{ 1.0f, 1.0f, 1.0f, 1.0f };        // Indicator background (unselected)
        Color4f indicatorBorderColor{ 0.0f, 0.0f, 0.0f, 1.0f };  // Indicator border (unselected)
        Color4f markColor{ 0.0f, 0.0f, 0.0f, 1.0f };             // Accent color (selected)
    };

    // Combo box style (ZeComboBox.h): `box` is the collapsed panel, `popup` the expanded list panel.
    // `box.colors`/`popup.colors` use six states; `arrowColor`/`itemHoverColor`/`itemSelectedColor` are single values.
    // `item` covers list item text, `text` the panel line, `itemHeight` the per-item height.
    struct ComboStyle {
        BoxStyle  box;      // Collapsed panel (background + border + radius + padding)
        TextStyle text;     // Text on the panel (selected item / placeholder)
        BoxStyle  popup;    // Expanded popup (background + border + radius + padding + shadow)
        TextStyle item;     // List item text

        float     itemHeight{ 28.0f };   // Per-item height (pixels)
        Color4f   arrowColor{ 0.0f, 0.0f, 0.0f, 1.0f };          // Right arrow color
        Color4f   itemHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };      // Hovered row background (transparent by default = none)
        Color4f   itemSelectedColor{ 0.0f, 0.0f, 0.0f, 0.0f };   // Selected row background
    };

    // Menu modal window style (ZeMenuModal.h): one `panel` box style plus `item` and `shortcut` text styles.
    // All three colors are single values (no six states); highlighting is a row-level property.
    // `scrimColor` is the modal scrim;
    // MenuModal::SetScrimEnabled(false) only skips drawing, input capture stays the same.
    struct MenuStyle {
        BoxStyle  panel;      // Menu panel (background + border + radius + padding + shadow)
        TextStyle item;       // Menu item text
        TextStyle shortcut;   // Right-side shortcut hint

        float   itemHeight{ 30.0f };   // Per-item height (pixels)
        Color4f itemHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };   // Hover / keyboard-highlighted row background
        Color4f separatorColor{ 0.0f, 0.0f, 0.0f, 0.0f };   // Separator color
        Color4f scrimColor{ 0.0f, 0.0f, 0.0f, 0.0f };       // Modal scrim color
    };

    // Tooltip style (ZeTooltip.h): one `box` for the bubble shape and one `text` for the text.
    // The bubble receives no input, so only Normal is read from the six-state color array.
    // The carrier is transparent; the visible bubble is drawn by the renderer per Shape.
    enum class TooltipShape {
        Rounded,   // Rounded rectangle + small arrow (default; points at the target)
        Pill,      // Capsule: fully rounded, no arrow (cleanest for a one-line hint)
        Square,    // Square rectangle, no arrow (grid-aligned industrial UI)
        Balloon,   // Speech bubble: rounded + offset long tail (conversation / annotation feel)
        Card,      // Card: rounded + left accent bar, no arrow (rich-content hint)
        Glass,     // Glass: translucent background + thin outline, no arrow (over busy visuals)
        Circle,    // Circle: the container is a circle, text centered (no sharp corners)
        Star,      // Star: the container is a five-pointed star, text centered
        Info,      // Info icon bubble: container = circle + tail pointing at the target, text centered
        Notch,     // Folded note: top-right corner clipped (sticky note / tag feel), text left-aligned
        Cloud,     // Cloud: the container is a cloud (base + three round crowns), text centered
        Neon,      // Neon: bright outline + three-layer outer glow (most visible on dark UI)
        Ribbon,    // Swallowtail ribbon: triangular notch at each end, text centered ("NEW" banner)
        Custom,    // Custom image: the container draws nothing (no background / border /
                   // shadow / arrow); the shape is entirely determined by the image
                   // set via SetBackgroundImage (image and bubble rectangle edge to edge)
    };

    struct TooltipStyle {
        BoxStyle  box;    // Bubble body (background + border + radius + padding + shadow)
        TextStyle text;   // Bubble text (size / color)

        // Bubble shape (see TooltipShape); the container is transparent and borderless, the shape is entirely renderer-drawn.
        TooltipShape shape = TooltipShape::Rounded;

        // Background opacity of the Glass shape (0~1; smaller = more transparent)
        float glassAlpha = 0.78f;

        // Arrow outline color (transparent = take `box`'s border color).
        // Defaults to `muted` (one step darker than `border`) so the arrow stays visible on light pages without a dark line along the bubble edge.
        Color4f arrowBorder{ 0.0f, 0.0f, 0.0f, 0.0f };

        // Color of the Card shape's left accent bar (transparent = take primary)
        Color4f accent{ 0.0f, 0.0f, 0.0f, 0.0f };
    };

    // Toast style (ZeToast.h). A toast is a transient floating strip colored by semantic level;
    // a 4px semantic color bar on the left is the cheapest way.
    // The four colors are named fields, not enum indices: the level enum lives in ZeToast.h, which includes this header back, so using it as an array index would create a cycle.
    struct ToastStyle {
        BoxStyle  box;    // Toast body (background + radius + padding + shadow)
        TextStyle text;   // Toast text (size / weight; color at text.colors)

        float   accentWidth{ 4.0f };                        // Left semantic color bar width (0 = none)
        Color4f accentInfo{ 0.0f, 0.0f, 0.0f, 0.0f };       // Info
        Color4f accentSuccess{ 0.0f, 0.0f, 0.0f, 0.0f };    // Success
        Color4f accentWarning{ 0.0f, 0.0f, 0.0f, 0.0f };    // Warning
        Color4f accentError{ 0.0f, 0.0f, 0.0f, 0.0f };      // Error

        // Type icon circle: fill takes the matching accent, glyph always uses iconGlyph.
        float   iconSize{ 22.0f };                          // Icon circle diameter (0 = none)
        float   iconGap{ 10.0f };                           // Gap between icon circle and text
        Color4f iconGlyph{ 0.0f, 0.0f, 0.0f, 0.0f };        // Icon glyph color (transparent = always white)

        float   minWidth{ 300.0f };                         // Minimum width (0 = fit content)
        Color4f closeGlyph{ 0.0f, 0.0f, 0.0f, 0.0f };       // Close button glyph color (transparent = text color, lighter)
        Color4f closeHoverBg{ 0.0f, 0.0f, 0.0f, 0.0f };     // Close button hover background (transparent = 8% black)
    };

    // Menu bar style (ZeMenuBar.h). The bar is a horizontal strip of surface background plus a 1px bottom divider.
    // Menu titles are internal areas of the bar, not child widgets, so their hover background, padding and radius are set here.
    struct MenuBarStyle {
        BoxStyle  bar;             // Bar body (background + bottom border)
        TextStyle title;           // Menu title text

        Color4f titleHover{ 0.0f, 0.0f, 0.0f, 0.0f };  // Title hover / open background
        float   titlePadX{ 10.0f };                    // Title horizontal padding (pixels)
        float   titleRadius{ 5.0f };                   // Title highlight radius
        float   barHeight{ 38.0f };                    // Bar height (0 = widget default 38)
    };

    // Title bar style (ZeTitleBar.h): the top control strip of a borderless window.
    // Holds the leading brand area, an optional centered title, and the window control
    // buttons (minimize / maximize·restore / close). Geometry is listed here so the
    // button hit area and glyph size can be tuned together with the bar height.
    struct TitleBarStyle {
        Color4f barBackground{ 0.0f, 0.0f, 0.0f, 0.0f };       // Bar body background
        Color4f barBorder{ 0.0f, 0.0f, 0.0f, 0.0f };           // Bottom divider line color
        Color4f titleText{ 0.0f, 0.0f, 0.0f, 1.0f };            // Centered title text color
        float   titleSize{ 14.0f };                            // Title font pixel size
        Color4f glyph{ 0.0f, 0.0f, 0.0f, 1.0f };                // Button glyph resting color
        Color4f glyphHover{ 1.0f, 1.0f, 1.0f, 1.0f };           // Button glyph color on hover
        Color4f hoverBg{ 0.0f, 0.0f, 0.0f, 0.0f };             // Non-close button hover background
        Color4f closeHoverBg{ 0.910f, 0.067f, 0.137f, 1.0f };  // Close button hover background (semantic red)
        float   barHeight{ 40.0f };
        float   buttonWidth{ 44.0f };
        float   buttonHeight{ 40.0f };
        float   iconSize{ 14.0f };
    };

    // Splitter style (ZeSplitter.h).
    // Handle is the draggable strip between panels; only colors and radius are themed.
    // Thickness is a layout parameter (Splitter::SetHandleWidth), not part of the theme.
    struct SplitterStyle {
        Color4f handleColor{ 0.0f, 0.0f, 0.0f, 0.0f };        // Handle resting color
        Color4f handleActiveColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Hover / dragging
        float   radius{ 0.0f };                               // Handle radius (0 = square)
    };

    // Dock panel style (ZeDockPanel.h): container background/border/radius, per-pane frame and title bar, and splitter handles.
    // Drop* colors style the five dock indicator zones (center merge square + four split arrows,
    // drawn in DockPanel::DropIndicator's overlay pass);
    // close* are the tab-strip close button states.
    // Size fields follow font size;
    struct DockPanelStyle {
        Color4f background{ 0.0f, 0.0f, 0.0f, 0.0f };      // Container base background (shows through pane gaps)
        Color4f borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };     // Container border color
        float   borderWidth{ 0.0f };                       // Container border width (0 = none)
        float   radius{ 0.0f };                            // Container radius

        Color4f   paneBackground{ 0.0f, 0.0f, 0.0f, 0.0f };  // Single pane background
        Color4f   paneBorderColor{ 0.0f, 0.0f, 0.0f, 0.0f }; // Single pane border color
        float     paneBorderWidth{ 0.0f };                   // Single pane border width (0 = none, gaps separate panes)
        // Pane radius (pixels; 0 = square). Only the top two corners are
        // rounded; the bottom two are filled in when painting (the SDF only
        // supports one radius for all four corners). Intended to be used with
        // `paneBorderWidth = 0`: no border line, just radius and gaps, so the
        // gaps carry the hierarchy (modern IDE look).
        float     paneRadius{ 0.0f };
        Color4f   titleBarColor{ 0.0f, 0.0f, 0.0f, 0.0f };   // Title bar background
        // Opacity multiplier for the divider under the title bar (0 = none;
        // default 0.5 = very faint). Title bar and content are already told
        // apart by background difference; a full-strength line would read as a
        // "black line". Half the border color is enough to divide without
        // shouting.
        float     titleBarDivider{ 0.5f };
        TextStyle title;                                     // Title bar text

        Color4f handleColor{ 0.0f, 0.0f, 0.0f, 0.0f };        // Splitter resting color
        Color4f handleActiveColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Splitter hover / dragging
        float   handleRadius{ 0.0f };                         // Splitter radius
        // Handle thickness (pixels; 0 = auto: 45% of the gap width, clamped to
        // 2~4px). The gap width comes from DockPanel::SetSplitterWidth. The
        // handle is narrower than the gap, leaving a little air on each side;
        // that is the difference between "a thin line" and "a scratch".
        float   handleThickness{ 0.0f };
        // Whether to also draw the splitter at rest (default `false` = quiet, appears only on hover / drag).
        // By default only the container background shows in the gap; the handle lights up as the pointer passes.
        bool    handleAlwaysVisible{ false };

        Color4f dropColor{ 0.0f, 0.0f, 0.0f, 0.0f };   // Drop target highlight (translucent overlay)
        float   dropBorderWidth{ 0.0f };                // Drop highlight border width

        Color4f closeColor{ 0.0f, 0.0f, 0.0f, 0.0f };       // Close button resting color
        Color4f closeHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Close button hover color

        float titleBarHeight{ 26.0f };   // Title bar height (pixels)
        float closeSize{ 14.0f };        // Close button edge length (pixels)
        float minPaneWidth{ 56.0f };     // Minimum pane width (lower bound when dragging splitters)
        float minPaneHeight{ 40.0f };    // Minimum pane height
    };

    // List style (ZeListView.h): container background/border, row hover/selected colors, row height.
    // Row hover/selected are row-level, not widget state, so no six-state table.
    // ZeListView inherits ScrollView, so container appearance is flat fields, not a BoxStyle.
    struct ListStyle {
        TextStyle item;   // Row text (size / color / alignment)

        float   itemHeight{ 28.0f };                        // Row height (pixels)
        Color4f itemHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };   // Hovered row full-row background
        Color4f itemSelectedColor{ 0.0f, 0.0f, 0.0f, 0.0f };// Selected row full-row background

        Color4f background{ 0.0f, 0.0f, 0.0f, 0.0f };       // List container background
        Color4f borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };      // List container border color
        float   borderWidth{ 0.0f };                        // Border width (also used as padding)
        float   radius{ 0.0f };                             // Container radius (pixels)
    };

    // Tab view style (ZeTabView.h): one strip of equal tabs;
    // unselected tabs use muted text, the selected one body color plus a primary indicator line or light block.
    // Flat fields, no six-state table (tab hover / selected are tab-level states).
    struct TabStyle {
        TextStyle head;         // Tab text (unselected)
        TextStyle headActive;   // Tab text (selected)

        float   barHeight{ 34.0f };      // Tab bar height (pixels)
        float   minTabWidth{ 64.0f };    // Minimum tab width
        float   tabPaddingX{ 14.0f };    // Horizontal padding around tab text

        Color4f barBackground{ 0.0f, 0.0f, 0.0f, 0.0f };       // Tab bar background
        Color4f dividerColor{ 0.0f, 0.0f, 0.0f, 0.0f };        // Bottom divider of the bar
        Color4f hoverBackground{ 0.0f, 0.0f, 0.0f, 0.0f };     // Hovered tab background
        Color4f activeBackground{ 0.0f, 0.0f, 0.0f, 0.0f };    // Selected tab background (Fill indicator)
        Color4f indicatorColor{ 0.0f, 0.0f, 0.0f, 0.0f };      // Selection indicator line (Line indicator)
        float   indicatorHeight{ 2.0f };                       // Indicator line thickness
        float   radius{ 6.0f };                                // Tab radius (Fill indicator)
    };

    // Table style (ZeTableView.h): equal-height rows plus a fixed header, each with a text style.
    // Header text is muted and its background one step lower than the body.
    // Flat fields only; row hover/selected are row-level states, not a six-state table.
    struct TableStyle {
        TextStyle header;   // Column header text
        TextStyle cell;     // Cell text

        float   rowHeight{ 28.0f };      // Row height (pixels)
        float   headerHeight{ 32.0f };   // Header height (pixels)
        float   cellPaddingX{ 8.0f };    // Horizontal padding inside cells (auto column widths include it)

        Color4f headerBackground{ 0.0f, 0.0f, 0.0f, 0.0f };  // Header background
        Color4f background{ 0.0f, 0.0f, 0.0f, 0.0f };        // Table background
        Color4f borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };       // Outer border color
        float   borderWidth{ 0.0f };                         // Outer border width (0 = none)
        Color4f gridColor{ 0.0f, 0.0f, 0.0f, 0.0f };         // Vertical grid lines / header separators

        Color4f rowHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };     // Hovered row full-row background
        Color4f rowSelectedColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Selected row full-row background
        Color4f rowStripeColor{ 0.0f, 0.0f, 0.0f, 0.0f };    // Odd-row zebra stripe background (alpha 0 = off)
    };

    // Tree view style (ZeTreeView.h).
    // Same set as ListStyle plus indent width, indicator area width (the `+`/`-` block), and indicator color.
    struct TreeStyle {
        TextStyle item;   // Row text

        float   rowHeight{ 28.0f };       // Row height (pixels)
        float   indentWidth{ 18.0f };     // Indent per level (pixels)
        float   indicatorWidth{ 20.0f };  // Expand indicator width at row start (pixels)

        Color4f rowHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };     // Hovered row full-row background
        Color4f rowSelectedColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Selected row full-row background
        Color4f indicatorColor{ 0.0f, 0.0f, 0.0f, 0.0f };    // Color of `+` / `-`

        Color4f background{ 0.0f, 0.0f, 0.0f, 0.0f };        // Container background
        Color4f borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };       // Container border color
        float   borderWidth{ 0.0f };                         // Border width (also used as padding)
        float   radius{ 0.0f };                              // Container radius (pixels)
    };

    // Style for the mobile sub-window stand-in (Zekit/ZeSubWindow.h, library internal);
    // desktop sub-windows use OS decorations, so this does not apply there.
    // A sub-window is a floating window: frame + title bar + content area + shadow, heavier than tooltip/toast/menu.panel.
    // The title bar background is one step lower than the content, so no divider line is needed.
    struct SubWindowStyle {
        TextStyle title;   // Title bar text (fontM + 600 semi-bold)

        float   titleBarHeight{ 30.0f };   // Title bar height (pixels)
        float   radius{ 12.0f };           // Window radius (pixels)

        Color4f titleBarBackground{ 0.0f, 0.0f, 0.0f, 0.0f };  // Title bar background
        Color4f background{ 0.0f, 0.0f, 0.0f, 0.0f };          // Content area background
        Color4f borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };         // Outer frame
        Color4f closeColor{ 0.0f, 0.0f, 0.0f, 0.0f };          // Close button `x` color
        Color4f closeHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };     // `x` / background on hover
        Color4f shadowColor{ 0.0f, 0.0f, 0.0f, 0.0f };         // Shadow
        float   shadowOffsetY{ 6.0f };
        float   shadowSpread{ 2.0f };

        Color4f scrimColor{ 0.0f, 0.0f, 0.0f, 0.0f };          // Modal scrim (used by `ModalDialog`)
    };

    // Modal dialog style (the `modalDialog` section of Kit::ModalDialog).
    // Self-drawn panel: titleBarBackground/background/borderColor/radius, shadow*, closeColor/closeHoverColor, scrimColor (overridable via SetScrimColor).
    // Defaults for scrim and click-outside live in ModalDialog::Options, not the theme.
    struct ModalDialogStyle {
        TextStyle title;   // Title bar text (fontM + 600 semi-bold)

        float   titleBarHeight{ 50.0f };   // Title bar height (pixels): 12 top inset + 26 close box + 12 bottom inset
        float   radius{ 12.0f };           // Panel radius (pixels)

        // Card layout tokens (shared by ModalDialog and the builtin FileDialog cards).
        float   paddingTop{ 16.0f };       // Card top inset (title text / title row)
        float   paddingBottom{ 16.0f };    // Card bottom inset
        float   paddingLeft{ 20.0f };      // Card left inset
        float   paddingRight{ 20.0f };     // Card right inset
        float   titleGap{ 12.0f };         // Gap between the title bar and the body
        float   buttonGap{ 20.0f };        // Gap between the body and the button row
        float   closeSize{ 26.0f };        // Close hit box (square)
        float   closeInset{ 12.0f };       // Close box distance from the card top/right edges
        float   ghostHoverOverlay{ 0.06f }; // Ghost button hover: foreground overlay ratio

        Color4f titleBarBackground{ 0.0f, 0.0f, 0.0f, 0.0f };  // Title bar background
        Color4f background{ 0.0f, 0.0f, 0.0f, 0.0f };          // Content area background
        Color4f borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };         // Outer frame
        Color4f closeColor{ 0.0f, 0.0f, 0.0f, 0.0f };          // Close button `x` color
        Color4f closeHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };     // `x` color on hover
        Color4f closeHoverBackground{ 0.0f, 0.0f, 0.0f, 0.0f }; // Close button hover fill (8% foreground)
        Color4f ghostBackground{ 0.0f, 0.0f, 0.0f, 0.0f };     // Secondary (ghost) button fill
        Color4f ghostBorder{ 0.0f, 0.0f, 0.0f, 0.0f };         // Secondary (ghost) button 1px border
        Color4f ghostText{ 0.0f, 0.0f, 0.0f, 0.0f };           // Secondary (ghost) button foreground
        Color4f shadowColor{ 0.0f, 0.0f, 0.0f, 0.0f };         // Shadow
        float   shadowOffsetY{ 8.0f };                          // Shadow offset down (dialog floats more than tool windows)
        float   shadowSpread{ 3.0f };                           // Shadow spread

        Color4f scrimColor{ 0.0f, 0.0f, 0.0f, 0.0f };          // Modal scrim (covers the whole host client area)
    };

    // Styles for the skeleton container widgets (card / collapse / sidebar / drawer / toolbar / status bar).
    // These six share one background + border + radius + optional text line, so they share SurfaceStyle.
    // Deliberately not BoxStyle: no hover/press states, background image, shadow or outline needed.

    // Skeleton container style: background + border + radius + one line of text.
    // Serves Card / Collapse / Sidebar / Drawer / ToolBar / StatusBar; each widget picks its own section in ApplyTheme.
    struct SurfaceStyle {
        Color4f background{ 0.0f, 0.0f, 0.0f, 0.0f };   // Background
        Color4f borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Border color
        float   borderWidth{ 0.0f };                    // Border width (0 = none)
        float   radius{ 0.0f };                         // Radius (pixels)
        float   padding{ 0.0f };                        // Uniform padding (all sides)
        Color4f dividerColor{ 0.0f, 0.0f, 0.0f, 0.0f }; // Internal divider color (under header / above status bar / right of toolbar)
        float   dividerWidth{ 1.0f };                   // Divider width

        TextStyle title;   // Title row text (card title / collapse header / sidebar title / toolbar group title)
        TextStyle body;    // Body / status text (status bar segment text)

        // Sidebar rich header/footer (SurfaceStyle fields below are used by Sidebar; other surfaces ignore them).
        // A header/footer area is either a plain string or a child Panel (icon + multiple text rows).
        // Header/footer heights are auto: the theme minimum below is raised to the rich content's natural height.
        float headerHeight{ 0.0f };      // Minimum header height (0 = follow ctrlHM; rich content can raise it)
        float footerHeight{ 0.0f };      // Minimum footer height (0 = follow ctrlHM; rich content can raise it)
        float headerPadding{ 0.0f };     // Inner padding of the rich header panel
        float footerPadding{ 0.0f };     // Inner padding of the rich footer panel
        float headerGap{ 6.0f };         // Gap between children of the rich header panel
        float footerGap{ 6.0f };         // Gap between children of the rich footer panel
    };

    // Number box style (ZeNumberBox.h): the input section plus two step buttons.
    // Step button square backgrounds use the six states in stepBox.colors;
    // +/- glyph colors are the three single values below.
    // Do not mix the two sets: glyphs sit on top of state backgrounds and need their own contrast guarantee.
    struct NumberBoxStyle {
        BoxStyle  box;                 // Input area box
        TextStyle text;                // Number text
        BoxStyle  stepButton;          // Step button square (six-state background, transparent at rest)
        TextStyle stepGlyph;           // Step button font (size and weight of `+` / `-`)

        Color4f   stepColor{ 0.0f, 0.0f, 0.0f, 0.0f };        // Glyph color (rest)
        Color4f   stepHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };   // Glyph color (hover)
        Color4f   stepPressedColor{ 0.0f, 0.0f, 0.0f, 0.0f }; // Glyph color (pressed)
        float     buttonWidth{ 22.0f };  // One-side button width (pixels)
    };

    // Date-time picker style (ZeDateTimePicker.h): collapsed input box (`box`/`text`) and expanded calendar popup (`panel*` + grid colors).
    // Popup colors are single values keyed to cell semantics (today/selected/disabled/other-month), not six-state interaction states.
    // Hover uses a separate `dayHoverColor` overlay.
    struct DatePickerStyle {
        BoxStyle  box;                  // Collapsed input box
        TextStyle text;                 // Collapsed text (date string)
        BoxStyle  panel;                // Popup box (background / border / shadow)
        TextStyle head;                 // Popup header (year / month + paging arrows)
        TextStyle weekday;              // Weekday header row
        TextStyle day;                  // Day numbers
        TextStyle value;                // Time numbers + button text ("Today" / "Cancel" / "OK")
        float     dayCellHeight{ 30.0f };   // Day cell height
        float     dayCellWidth{ 34.0f };    // Day cell width
        float     headerHeight{ 34.0f };    // Popup header height
        float     gap{ 4.0f };              // Gap between popup and widget (pixels)
        Color4f   weekHeaderColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Weekday header area background
        Color4f   dayHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };    // Day cell hover background
        Color4f   daySelectedColor{ 0.0f, 0.0f, 0.0f, 0.0f }; // Selected day background
        Color4f   dayTodayColor{ 0.0f, 0.0f, 0.0f, 0.0f };    // "Today" accent (outline / text)
        Color4f   dayMutedColor{ 0.0f, 0.0f, 0.0f, 0.0f };    // Text color for other-month / disabled days
        Color4f   arrowColor{ 0.0f, 0.0f, 0.0f, 0.0f };       // Paging arrow color
        Color4f   arrowHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Paging arrow hover color
    };

    // Color picker style (ZeColorPicker.h): palette (SV plane + hue strip), preview/hex row, popup skeleton.
    // Palette gradients are computed (HSV to RGB); the theme only provides border and cursor colors.
    struct ColorPickerStyle {
        BoxStyle  box;                  // Collapsed swatch box
        TextStyle text;                 // Collapsed hex text
        BoxStyle  panel;                // Popup box
        TextStyle label;                // Channel labels (R / G / B / Hex)
        TextStyle value;                // Channel value text
        float     gap{ 8.0f };          // Gap between popup and widget (pixels)
        float     padding{ 10.0f };     // Popup padding
        float     svHeight{ 130.0f };   // Palette (SV plane) height
        float     hueHeight{ 14.0f };   // Hue strip height
        float     channelHeight{ 22.0f }; // Per-channel row height
        float     swatchHeight{ 26.0f };  // Height of the top current/preview color strip
        float     radius{ 4.0f };       // Palette / hue strip radius
        Color4f   borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };      // Palette outer border
        Color4f   cursorColor{ 1.0f, 1.0f, 1.0f, 1.0f };      // Palette cursor (white ring)
        Color4f   cursorShadowColor{ 0.0f, 0.0f, 0.0f, 0.6f }; // Cursor outer ring (dark edge, visible on light areas too)
        Color4f   trackColor{ 0.0f, 0.0f, 0.0f, 0.0f };       // Channel slider track color
        Color4f   thumbColor{ 1.0f, 1.0f, 1.0f, 1.0f };       // Channel slider thumb color
    };

    // Collapse panel style (ZeCollapse.h): a panel holds collapse items, each a clickable header row plus a content area.
    // Header colors are three single values keyed to expanded / hover, not six states;
    // "selected" means expanded, not hover.
    struct CollapseStyle {
        BoxStyle  panel;                // Whole panel box (outer frame)

        TextStyle head;                 // Header text (collapsed)
        TextStyle headActive;           // Header text (expanded)
        TextStyle headDisabled;         // Header text (disabled item)

        float     headHeight{ 36.0f };  // Header row height
        float     itemGap{ 0.0f };      // Gap between items
        float     contentPadding{ 12.0f }; // Content area padding (all sides)
        float     indicatorSize{ 5.0f };   // Expand arrow size
        float     indicatorThickness{ 1.6f }; // Expand arrow line width

        Color4f   headColor{ 0.0f, 0.0f, 0.0f, 0.0f };        // Header background (rest)
        Color4f   headHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };   // Header background (hover)
        Color4f   headActiveColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Header background (expanded)
        Color4f   dividerColor{ 0.0f, 0.0f, 0.0f, 0.0f };     // Divider between items
        Color4f   indicatorColor{ 0.0f, 0.0f, 0.0f, 0.0f };   // Expand arrow color
        float     radius{ 0.0f };       // Header / panel radius
    };

    // Shared style for breadcrumb / pagination / step strip (the ZeItemStripBase.h family).
    // Holds only what all three need: item text, item background (rest / hover), current-item accent color, and item spacing.
    // Per-widget item appearance is laid out in each widget's Paint.
    struct ItemStripStyle {
        TextStyle item;                 // Item text (rest)
        TextStyle itemActive;           // Item text (current / selected item)

        float     gap{ 6.0f };          // Horizontal gap between items
        float     itemPaddingX{ 10.0f };// Horizontal padding inside an item
        float     itemHeight{ 28.0f };  // Item height (basis for pagination squares / step dots)

        Color4f   itemHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };    // Item hover background
        Color4f   itemActiveColor{ 0.0f, 0.0f, 0.0f, 0.0f };   // Current item background (pagination solid block / step dot)
        Color4f   separatorColor{ 0.0f, 0.0f, 0.0f, 0.0f };    // Separator color (breadcrumb `/`, pagination `...`, step connectors)
        Color4f   disabledColor{ 0.0f, 0.0f, 0.0f, 0.0f };     // Disabled items (pagination prev/next unavailable)
        float     radius{ 0.0f };       // Item background radius

        // Group-header / standalone separator rows (ItemStripBase::AddGroupHeader / AddSeparator).
        // Group headers are visual-only: they never occupy an item index and are never selectable.
        TextStyle groupHeader;                                      // Group title text (small, muted, left aligned)
        float     groupHeaderHeight{ 24.0f };                        // Row height on a vertical strip
        float     groupHeaderPaddingX{ 12.0f };                      // Horizontal text padding / horizontal row width padding
        Color4f   groupHeaderDividerColor{ 0.0f, 0.0f, 0.0f, 0.0f }; // Optional divider under a group title (transparent = none)
        float     groupHeaderDividerWidth{ 1.0f };                   // Divider thickness (0 = none)
        float     separatorRowThickness{ 1.0f };                     // Standalone separator row line thickness
        float     separatorRowMargin{ 4.0f };                        // Space above / below the standalone separator line
        Color4f   separatorRowColor{ 0.0f, 0.0f, 0.0f, 0.0f };       // Standalone separator row color
    };

    // Standalone navigation item style (ZeNavItem.h).
    // The widget is a Button with a selected state: `Focused` is reused for "selected", `Hover` for hover.
    // The left indicator bar shares the selected row height and is painted before the icon / text content.
    struct NavItemStyle {
        BoxStyle  box;      // Background / border per state (Normal / Hover / Pressed / Focused = selected / Disabled)
        TextStyle text;     // Text / icon color per state (Focused = selected)

        float   indicatorWidth{ 3.0f };       // Left selection bar width (0 = no bar)
        float   indicatorHeight{ 0.62f };     // Left selection bar height as a fraction of the row height
        Color4f indicatorColor{ 0.0f, 0.0f, 0.0f, 0.0f }; // Left selection bar color (transparent = none)
    };

    // Divider style (ZeDivider.h).
    // A divider is a thin line, optionally with text in the middle;
    // it is not interactive, so only Normal is read from the six-state table.
    struct DividerStyle {
        Color4f   color{ 0.0f, 0.0f, 0.0f, 0.0f };   // Line color
        float     thickness{ 1.0f };                  // Line width (pixels)
        float     gap{ 8.0f };                        // Space around the text (horizontal / vertical by orientation)
        TextStyle label;                              // Optional middle text
    };

    // Badge style (ZeBadge.h).
    // Five semantic colors (primary / danger / success / warning / neutral), each a pair of background + text color.
    // Single values, not six states: a badge's meaning is what it represents, not hover state.
    struct BadgeStyle {
        TextStyle text;                       // Badge text (smaller + bold + centered)

        float     minWidth{ 18.0f };          // Minimum width (single-digit counts still look round)
        float     height{ 18.0f };            // Height
        float     paddingX{ 6.0f };           // Horizontal padding around text
        float     radius{ 9.0f };             // Radius (capsule by default)
        float     dotSize{ 8.0f };            // Diameter of the dot form

        Color4f   primaryBackground{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f   dangerBackground{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f   successBackground{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f   warningBackground{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f   neutralBackground{ 0.0f, 0.0f, 0.0f, 0.0f };

        Color4f   primaryText{ 1.0f, 1.0f, 1.0f, 1.0f };
        Color4f   dangerText{ 1.0f, 1.0f, 1.0f, 1.0f };
        Color4f   successText{ 1.0f, 1.0f, 1.0f, 1.0f };
        Color4f   warningText{ 1.0f, 1.0f, 1.0f, 1.0f };
        Color4f   neutralText{ 0.0f, 0.0f, 0.0f, 1.0f };
    };

    // Avatar style (ZeAvatar.h): square/circle base + (image or initials) + optional status dot.
    // `palette` holds candidate colors for "color by name when there is no image", giving each roster entry a stable, distinct background.
    // All palette colors are derived from existing tokens; no new hues are introduced.
    struct AvatarStyle {
        TextStyle initials;                             // Initials text when there is no image

        float     borderWidth{ 2.0f };                  // Outer ring stroke (lifts the avatar off the background)
        Color4f   borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };

        Color4f   fallback{ 0.0f, 0.0f, 0.0f, 0.0f };   // Fallback background when the palette misses

        float     statusSize{ 10.0f };                  // Status dot diameter
        float     statusBorderWidth{ 2.0f };            // Status dot stroke (same color as the avatar base, "punching out" a ring)
        Color4f   statusBorderColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f   statusOnline{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f   statusOffline{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f   statusBusy{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f   statusAway{ 0.0f, 0.0f, 0.0f, 0.0f };

        Color4f   palette[6]{};
    };

    // Icon style (ZeIcon.h). Built-in glyphs are drawn with strokes, so color / thickness / size each get a single value.
    struct IconStyle {
        Color4f color{ 0.0f, 0.0f, 0.0f, 1.0f };   // Glyph color
        float   size{ 16.0f };                     // Glyph bounding square side
        float   stroke{ 1.6f };                    // Stroke thickness
    };

    // Image style (ZeImage.h).
    // The box only handles the "frame" (background / border / radius / padding);
    // the image itself goes through Image's value interface.
    struct ImageStyle {
        BoxStyle box;                                 // Frame (background / border / radius / padding)
        Color4f  placeholderColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Placeholder background when there is no image
        Color4f  placeholderGlyph{ 0.0f, 0.0f, 0.0f, 0.0f };  // Placeholder icon (mountain / slash) color
        Color4f  placeholderBorder{ 0.0f, 0.0f, 0.0f, 0.0f }; // Placeholder 1px outline (default: theme border color)
    };

    // Native canvas style (ZeCanvasView.h). Only visible on the first frame before the external renderer's sub-window exists and while the canvas is hidden.
    // Purpose: don't look like a hole when exposed (background + thin border). Drawn content belongs to the external renderer, not the theme.
    struct CanvasStyle {
        Color4f background{ 0.0f, 0.0f, 0.0f, 0.0f };   // Placeholder background
        Color4f borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Canvas border color
        float   borderWidth{ 1.0f };                     // Border width (0 = none)
    };

    // Image previewer style (ZeImagePreview.h): dark overlay with scrim, centered image, and top/bottom info bars.
    // Info bar background stays translucent black with white text regardless of `surface`, so it stays readable over any image.
    // `bar` is the shared box for both info bars; each bar's height is set separately (top bar is usually taller).
    struct ImagePreviewStyle {
        BoxStyle  bar;                                        // Top / bottom info bar
        TextStyle title;                                      // Top bar title
        TextStyle info;                                       // Bottom bar caption / index

        Color4f scrim{ 0.0f, 0.0f, 0.0f, 0.0f };              // Whole-window scrim color (alpha = dimming)
        Color4f controlGlyph{ 0.0f, 0.0f, 0.0f, 0.0f };       // Close button / paging arrow glyph color
        Color4f controlHoverBg{ 0.0f, 0.0f, 0.0f, 0.0f };     // Hover background of those controls

        float topBarHeight{ 44.0f };                          // Top bar height (0 = none)
        float bottomBarHeight{ 30.0f };                       // Bottom bar height (0 = none)
    };

    // Group panel style (ZeGroupPanel.h): outer frame plus a title sitting on the frame line (fieldset look).
    // Unlike a card, a group expresses enclosure with a border rather than a shadow.
    // Background must be opaque; the title sits on the line by masking a gap.
    struct GroupPanelStyle {
        Color4f   background{ 0.0f, 0.0f, 0.0f, 0.0f };   // Background (must be opaque; the title "sits on the line" by masking a gap)
        Color4f   borderColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        float     borderWidth{ 1.0f };
        float     radius{ 0.0f };
        float     padding{ 12.0f };                       // Content area padding (all sides)
        float     titleHeight{ 24.0f };                   // Title row height (content starts below it)
        float     titlePaddingX{ 6.0f };                  // Horizontal padding around title text
        TextStyle title;
    };

    // Time picker style (ZeTimePicker.h).
    // Collapsed state reuses the `input` section; expanded is a floating popup with hour/minute/second columns.
    // Column colors are single values keyed to number semantics (rest / hover / selected).
    struct TimePickerStyle {
        BoxStyle  box;                                  // Collapsed input box
        TextStyle text;                                 // Collapsed text (time string)

        BoxStyle  panel;                                // Popup box (background / border / shadow)
        TextStyle head;                                 // Column titles (hour / minute / second)
        TextStyle value;                                // Numbers in the columns
        TextStyle action;                               // Bottom action text (now / OK)

        float     itemHeight{ 26.0f };                  // Number row height
        float     columnWidth{ 46.0f };                 // Column width
        float     headerHeight{ 22.0f };                // Column title row height
        float     footerHeight{ 28.0f };                // Bottom action row height (0 = hidden)
        float     gap{ 4.0f };                          // Gap between popup and widget
        float     radius{ 0.0f };                       // Radius of hover / selected rows

        Color4f   itemHoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f   itemSelectedColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f   selectedTextColor{ 1.0f, 1.0f, 1.0f, 1.0f };
        Color4f   arrowColor{ 0.0f, 0.0f, 0.0f, 0.0f };
        Color4f   dividerColor{ 0.0f, 0.0f, 0.0f, 0.0f };
    };

    // Rating style (ZeRating.h).
    // Stars use three single colors: activeColor (selected), inactiveColor (empty), hoverColor (hover preview).
    // Visual meaning is star count, not transient hover/press state.
    struct RatingStyle {
        Color4f   activeColor{ 0.0f, 0.0f, 0.0f, 0.0f };    // Selected stars
        Color4f   inactiveColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Unselected stars
        Color4f   hoverColor{ 0.0f, 0.0f, 0.0f, 0.0f };     // Hover preview color (transparent = none)
        float     starSize{ 22.0f };                        // Bounding square side of one star
        float     gap{ 2.0f };                              // Gap between stars
        float     hoverScale{ 1.06f };                      // Scale factor on hover preview (1 = no scaling)
    };

    // Switch style (ZeSwitch.h): capsule track with on/off shades, one knob color, and a label text style on the right.
    // Track uses single on/off values, not a six-state table.
    struct SwitchStyle {
        Color4f   onColor{ 0.0f, 0.0f, 0.0f, 0.0f };       // Track (on)
        Color4f   offColor{ 0.0f, 0.0f, 0.0f, 0.0f };      // Track (off)
        Color4f   onDisabledColor{ 0.0f, 0.0f, 0.0f, 0.0f };   // Track (on + disabled)
        Color4f   offDisabledColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Track (off + disabled)
        Color4f   knobColor{ 1.0f, 1.0f, 1.0f, 1.0f };     // Knob
        Color4f   knobDisabledColor{ 1.0f, 1.0f, 1.0f, 1.0f };

        float     trackWidth{ 44.0f };      // Track width
        float     trackHeight{ 24.0f };     // Track height
        float     knobInset{ 2.0f };        // Gap between knob and track edge
        float     textGap{ 8.0f };          // Gap between track and right label

        TextStyle text;                     // Right label text (empty label takes no space)
    };

    // Watermark style (ZeWatermark.h): repeating text or image tiled over the container;
    // color and opacity are merged into one `color` value (alpha is the intensity).
    // Watermark text can only repeat horizontally: FrameCollector::AddText takes no angle, so no 45-degree slant.
    struct WatermarkStyle {
        TextStyle text;                                  // Watermark text (size + weight; color at color)
        Color4f   color{ 0.0f, 0.0f, 0.0f, 0.12f };      // Watermark color (alpha = intensity)
        Color4f   imageTint{ 1.0f, 1.0f, 1.0f, 1.0f };   // Image watermark tint (white = unchanged)
        float     gapX{ 96.0f };                         // Horizontal gap between tiles
        float     gapY{ 64.0f };                         // Vertical gap between tiles
        float     offsetX{ 0.0f };                       // First-tile offset (to shift the grid)
        float     offsetY{ 0.0f };
    };

    // Loading animation style (ZeLoading.h).
    // Ring, dots and bar share one foreground color, one track color, one size and thickness, plus optional bottom-right text.
    struct LoadingStyle {
        TextStyle text;                                  // Optional text at right / below
        Color4f   color{ 0.0f, 0.0f, 0.0f, 1.0f };       // Foreground (spinning arc / dots / bar)
        Color4f   trackColor{ 0.0f, 0.0f, 0.0f, 0.0f };  // Track color (ring only, transparent = none)
        float     size{ 28.0f };                         // Bounding square side
        float     thickness{ 3.0f };                     // Ring width / dot diameter / bar width
        float     textGap{ 8.0f };                       // Gap between indicator and text
        int       itemCount{ 8 };                        // Number of dots / bars (ring only cares about arcs > 2)
        int       speedMs{ 900 };                        // Milliseconds per revolution
    };

    // File drop zone style (ZeFileDropZone.h).
    // Two states: rest (`box` / `text` / `subText`) and drag-over (`activeBox` / `activeText` /
    // `activeBack` / `activeBorder`); drag-over uses the primary color, not a warning color.
    // The sub-hint has its own TextStyle so theme authors can adjust it directly.
    struct FileDropZoneStyle {
        BoxStyle  box;        // Rest box: light background + 1px border + radius ("this is open ground")
        TextStyle text;       // Main hint
        TextStyle subText;    // Sub hint (smaller / fainter)
        BoxStyle  activeBox;  // Drag-over box (kept for compatibility; background/border follow activeBack/activeBorder)
        Color4f   activeText{ 1.0f, 1.0f, 1.0f, 1.0f };      // Drag-over main text (#FFFFFF; sub-hint uses 80% white)
        Color4f   activeBack = Color4f::FromHex(0x2563EB);   // Drag-over background (default primary)
        Color4f   activeBorder = Color4f::FromHex(0x1E40AF); // Drag-over border (default primary, one step deeper)
    };

    // Code editor style (ZeCodeEditor.h); `box`/`text` inherit the `input` section in Derive.
    // The seven `tokenXxx` syntax colors are theme data, not widget constants: Derive pushes each to a readable
    // brightness via Themes::ReadableOn, so a new theme never needs a new code palette.
    struct CodeStyle {
        BoxStyle  box;                                   // Code area box (inherits `input.box` by default)
        TextStyle text;                                  // Body (inherits `input.text` by default, always top-left aligned)

        Color4f   tokenDefault{ 0.0588f, 0.0902f, 0.1647f, 1.0f };     // Plain text (#0F172A)
        Color4f   tokenKeyword{ 0.4863f, 0.2275f, 0.9294f, 1.0f };     // Keyword (#7C3AED)
        Color4f   tokenString{ 0.0863f, 0.6392f, 0.2902f, 1.0f };      // String (#16A34A)
        Color4f   tokenNumber{ 0.9176f, 0.3451f, 0.0471f, 1.0f };      // Number (#EA580C)
        Color4f   tokenComment{ 0.3922f, 0.4549f, 0.5451f, 1.0f };     // Comment (#64748B)
        Color4f   tokenPreprocessor{ 0.1451f, 0.3882f, 0.9216f, 1.0f };// Preprocessor directive (#2563EB)
        Color4f   tokenIdentifier{ 0.0588f, 0.0902f, 0.1647f, 1.0f };  // Identifier (#0F172A)

        Color4f   gutterBackground{ 0.0f, 0.0f, 0.0f, 0.0f };  // Line-number gutter background (derived from bg)
        Color4f   lineNumber{ 0.0f, 0.0f, 0.0f, 1.0f };       // Line-number text color (readable on gutter)
    };

    // Theme

    // Keyboard focus-ring style: shared by all widgets that draw a keyboard focus cue.
    // Rings are only painted while the window is in keyboard-navigation mode, so a
    // mouse-only click never leaves an outline behind. Set enabled=false to turn the
    // whole library's focus rings off (useful for kiosk / touch / heavily custom UIs).
    struct FocusRingStyle {
        bool    enabled{ true };                  // Master switch for keyboard focus rings
        float   width{ 2.0f };                    // Ring stroke width in pixels (<= 0 disables drawing)
        float   offset{ 0.0f };                   // Extra outset/inset around the ring (>= 0); inner rings clamp to bounds
        Color4f color{ 0.0f, 0.0f, 0.0f, 0.0f };  // Ring color; transparent = follow theme primary
    };

    struct Theme {
        std::string name = "custom";   // Theme name (built-ins all carry one; SetThemeByName looks it up)

        // ---- System default font ----
        // Filled from the OS/desktop default UI font (see Themes::SystemFont) by
        // Themes::System and by Window when the active theme leaves them empty.
        // Empty = Zekit's built-in font candidates (no override).
        std::string fontFamily;        // System UI family name (informational, UTF-8)
        std::string fontFile;          // Resolved font file path used for rendering

        // ---- Color tokens ----
        Color4f bg = Color4f::FromHex(0xF8FAFC);
        Color4f surface = Color4f::FromHex(0xFFFFFF);
        Color4f border = Color4f::FromHex(0xE2E8F0);
        Color4f text = Color4f::FromHex(0x0F172A);
        Color4f muted = Color4f::FromHex(0x64748B);
        Color4f disabled = Color4f::FromHex(0x94A3B8);
        // 展示型控件（ProgressBar/Badge/Divider/Avatar/Loading/Tooltip/Watermark/Icon/Image）
        // 禁用时的整体不透明度倍率：绘制期把背景/描边/文字/图片统一乘上该 alpha。
        // 0.45 为默认占位表达；需更强/更弱的禁用感时直接改此 token（会经 ApplyTheme 生效）。
        float disabledOpacity = 0.45f;
        // 容器/数据/浮层控件（16 个）禁用时的整体不透明度倍率；与自带禁用配色的控件（disabledOpacity）分离，
        // 避免二次变淡且不改变既有控件基线。
        float disabledContentOpacity = 0.55f;

        // Optional theme-side reduced-motion preference (default false). Windows apply it
        // together with the OS preference; explicit SetReduceMotion(false) still wins.
        bool reduceMotion = false;

        Color4f primary = Color4f::FromHex(0x2563EB);
        Color4f primaryHover = Color4f::FromHex(0x1D4ED8);
        Color4f primaryPress = Color4f::FromHex(0x1E40AF);
        Color4f onPrimary = Color4f::White();

        Color4f danger = Color4f::FromHex(0xDC2626);
        Color4f success = Color4f::FromHex(0x16A34A);
        Color4f warning = Color4f::FromHex(0xD97706);

        // ---- Shadow ----
        // Base shadow color for all floating widgets (popups/menus/bubbles/toasts/dialogs); only hue is set here.
        // Per-widget alpha (0.10~0.28) is applied by Derive via withAlpha().
        Color4f shadow{ 0.0f, 0.0f, 0.0f, 1.0f };

        // ---- Scrollbar ----
        // Derived from tokens (see Derive): changing border/muted in a dark theme updates these automatically.
        // Initial values here only keep the scrollbar visible without running Derive.
        Color4f scrollbarTrack = Color4f::FromHex(0xE2E8F0);   // Track
        Color4f scrollbarThumb = Color4f::FromHex(0x94A3B8);   // Thumb

        // ---- Size tokens ----
        float radiusS = 4.0f, radiusM = 8.0f, radiusL = 12.0f;
        float spaceS = 8.0f, spaceM = 16.0f, spaceL = 24.0f;
        float ctrlHS = 28.0f, ctrlHM = 36.0f, ctrlHL = 44.0f;

        // ---- Keyboard focus ring ----
        FocusRingStyle focusRing;

        // ---- Font size tokens ----
        unsigned fontS = 12, fontM = 14, fontL = 16, fontXL = 20;

        // ---- Component styles ----
        ButtonStyle button;
        CardStyle   card;
        LabelStyle  label;
        InputStyle  input;
        BoxStyle    plot;      // Canvas (PlotView): box only, no text style (label colors follow the data)
        ProgressStyle progress; // Progress bar
        SliderStyle   slider;   // Slider
        CheckboxStyle checkbox; // Checkbox / radio (shared section)
        ComboStyle    combo;    // Combo box (collapsed panel + expanded popup)
        MenuStyle     menu;     // Menu modal (panel + menu items + shortcuts)
        TooltipStyle  tooltip;  // Tooltip (hover bubble)
        ToastStyle    toast;    // Toast (floating strip + semantic color bar)
        MenuBarStyle  menubar;  // Menu bar (VS-style custom menu bar)
        TitleBarStyle titleBar; // Title bar (borderless window control strip)
        SplitterStyle splitter; // Splitter (draggable handle)
        ListStyle     list;     // List (rows + container skeleton)
        TabStyle      tab;      // Tabs (tab bar + tab state colors)
        TableStyle    table;    // Table (fixed header + data rows)
        TreeStyle     tree;     // Tree (indented rows + expand indicator)
        SubWindowStyle subwindow; // Sub-window / modal dialog
        ModalDialogStyle modalDialog; // Modal dialog (Kit::ModalDialog, self-drawn panel)

        // Theme sections for new widgets; each has its own section so tuning one does not affect the others.
        // Card uses CardStyle (extra title area and shadow);
        // collapse panel uses CollapseStyle (header needs expanded/hover states).
        SurfaceStyle    sidebar;      // Sidebar
        SurfaceStyle    drawer;       // Drawer
        SurfaceStyle    toolbar;      // Toolbar
        SurfaceStyle    statusBar;    // Status bar

        CodeStyle       code;         // Code editor (box/text inherit input, plus seven syntax token colors)

        NumberBoxStyle  numberBox;    // Number box
        DatePickerStyle datePicker;   // Date-time picker
        ColorPickerStyle colorPicker; // Color picker
        CollapseStyle   collapse;     // Collapse panel
        ItemStripStyle  itemStrip;    // Breadcrumb / pagination / step strip (shared)
        NavItemStyle    navItem;      // Standalone navigation item

        // ---- 2026-10-14: a batch of lightweight display widgets + time picker ----
        DividerStyle    divider;      // Divider
        BadgeStyle      badge;        // Badge
        AvatarStyle     avatar;       // Avatar
        IconStyle       icon;         // Icon
        ImageStyle      image;        // Image
        ImagePreviewStyle imagePreview; // Image previewer (whole-window overlay: scrim + top/bottom info bars)
        CanvasStyle     canvas;       // Native canvas (drawn by the external renderer; Kit only paints a placeholder)
        GroupPanelStyle groupPanel;   // Group panel
        TimePickerStyle timePicker;   // Time picker (time only)

        // ---- 2026-10-15: dock panel ----
        DockPanelStyle  dockPanel;    // Dock panel (grid docking + dragging + draggable splitters)

        // ---- 2026-10-14 (second batch): rating / switch / watermark / loading ----
        RatingStyle     rating;       // Rating
        //  The field cannot be named `switch` (a C++ keyword, also unusable as
        //  a member name), so it is called `toggleSwitch` even though the
        //  class and the type are both named Switch.
        SwitchStyle     toggleSwitch; // Switch
        WatermarkStyle  watermark;    // Watermark
        LoadingStyle    loading;      // Loading animation

        // ---- 2026-10-28: file drop zone ----
        FileDropZoneStyle fileDropZone;  // File drop zone (Kit::FileDropZone)
    };

    // Resolved keyboard focus-ring color: an explicit FocusRingStyle::color wins,
    // otherwise transparent falls back to the theme primary accent.
    inline Color4f FocusRingColor(const Theme& t) {
        return t.focusRing.color.a > 0.0f ? t.focusRing.color : t.primary;
    }

    // Built-in themes

    namespace Themes {

        // Brightness / readability helpers, for deriving colors that "must be readable".

        // Relative luminance (0 = black, 1 = white) using Rec.601 weighting.
        // No sRGB linearization; precision is sufficient for dark/light and contrast checks.
        inline float Luminance(const Color4f& c) {
            return 0.299f * c.r + 0.587f * c.g + 0.114f * c.b;
        }

        // Reduce saturation by blending toward its own luminance gray (amount 0..1).
        inline Color4f Desaturate(const Color4f& c, float amount) {
            const float k = std::clamp(amount, 0.0f, 1.0f);
            const float l = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
            return Color4f(c.r + (l - c.r) * k,
                           c.g + (l - c.g) * k,
                           c.b + (l - c.b) * k, c.a);
        }

        // Adjust `fg` until it reads clearly on `surface`, keeping its hue.
        // Pass if |luminance(fg) - luminance(surface)| >= minDelta;
        // otherwise blend toward white (dark bg) or black (light bg) in 1/16 steps.
        // Returns the adjusted color with alpha preserved.
        inline Color4f ReadableOn(const Color4f& fg, const Color4f& surface,
            float minDelta = 0.40f) {
            const float sl = Luminance(surface);
            const bool  dark = (sl < 0.5f);
            const Color4f pole(dark ? 1.0f : 0.0f, dark ? 1.0f : 0.0f,
                dark ? 1.0f : 0.0f, fg.a);
            constexpr int kSteps = 16;
            Color4f c = fg;
            for (int i = 0; i < kSteps; ++i) {
                const float d = Luminance(c) - sl;
                if ((d < 0.0f ? -d : d) >= minDelta) break;
                c = fg.mix(pole, static_cast<float>(i + 1) / static_cast<float>(kSteps));
            }
            c.a = fg.a;
            return c;
        }

        // WCAG 2.x 相对亮度（sRGB 线性化）与对比度，用于强制禁用态文字仍可读。
        inline float WcagLuminance(const Color4f& c) {
            auto lin = [](float x) {
                return (x <= 0.03928f) ? x / 12.92f
                                       : std::pow((x + 0.055f) / 1.055f, 2.4f);
            };
            return 0.2126f * lin(c.r) + 0.7152f * lin(c.g) + 0.0722f * lin(c.b);
        }
        inline float WcagContrast(const Color4f& a, const Color4f& b) {
            const float la = WcagLuminance(a), lb = WcagLuminance(b);
            const float hi = (la >= lb) ? la : lb;
            const float lo = (la >= lb) ? lb : la;
            return (hi + 0.05f) / (lo + 0.05f);
        }

        namespace Detail {

            // EnsureContrast 纯函数结果的缓存键：按 float 位模式记录 fg/bg 的 RGB 与 minRatio。
            // 用实际颜色值而非 Theme/Widget 指针作键，主题或 token 被改动后一定产生新键，
            // 绝不会把旧主题的结果复用给新颜色。
            struct ContrastKey {
                uint32_t f[7];
                bool operator==(const ContrastKey& o) const noexcept {
                    for (int i = 0; i < 7; ++i) {
                        if (f[i] != o.f[i]) return false;
                    }
                    return true;
                }
            };
            struct ContrastKeyHash {
                size_t operator()(const ContrastKey& k) const noexcept {
                    uint64_t h = 1469598103934665603ull;
                    for (int i = 0; i < 7; ++i) {
                        h ^= k.f[i];
                        h *= 1099511628211ull;
                    }
                    return static_cast<size_t>(h ^ (h >> 32));
                }
            };
            inline uint32_t FloatBits(float v) noexcept {
                uint32_t u = 0;
                std::memcpy(&u, &v, sizeof(u));
                return u;
            }
            inline ContrastKey MakeContrastKey(const Color4f& fg, const Color4f& bg,
                                               float minRatio) noexcept {
                ContrastKey k{};
                k.f[0] = FloatBits(fg.r);
                k.f[1] = FloatBits(fg.g);
                k.f[2] = FloatBits(fg.b);
                k.f[3] = FloatBits(bg.r);
                k.f[4] = FloatBits(bg.g);
                k.f[5] = FloatBits(bg.b);
                k.f[6] = FloatBits(minRatio);
                return k;
            }

            // 原始 40 次二分实现（保留用于首次遇到某组 (fg,bg,minRatio) 时计算，保证结果逐位不变）。
            inline Color4f ComputeContrastAdjusted(const Color4f& fg, const Color4f& bg,
                                                   float minRatio) {
                auto q8 = [](float v) {
                    const float s = v * 255.0f + 0.5f;
                    const float c = (s <= 0.0f) ? 0.0f : (s >= 255.0f ? 255.0f : s);
                    return c / 255.0f;
                };
                auto quant = [&](const Color4f& c) {
                    return Color4f(q8(c.r), q8(c.g), q8(c.b), c.a);
                };
                auto ratio = [&](const Color4f& c) {
                    return WcagContrast(quant(c), quant(bg));
                };
                if (ratio(fg) >= minRatio) return fg;
                const bool towardBlack = WcagLuminance(fg) < WcagLuminance(bg);
                const Color4f pole{ towardBlack ? 0.0f : 1.0f, towardBlack ? 0.0f : 1.0f,
                                    towardBlack ? 0.0f : 1.0f, fg.a };
                float lo = 0.0f, hi = 1.0f;
                for (int i = 0; i < 40; ++i) {
                    const float mid = (lo + hi) * 0.5f;
                    if (ratio(fg.mix(pole, mid)) >= minRatio) hi = mid;
                    else                                       lo = mid;
                }
                Color4f c = fg.mix(pole, hi);
                // 量化阶梯上再补一小步，避免边界落在 8bit 舍入的阴面。
                for (int i = 0; i < 64 && ratio(c) < minRatio && hi < 1.0f; ++i) {
                    hi = (hi + 1.0f / 64.0f < 1.0f) ? (hi + 1.0f / 64.0f) : 1.0f;
                    c = fg.mix(pole, hi);
                }
                c.a = fg.a;
                return c;
            }
        } // namespace Detail

        // 把 fg 朝“远离 bg 亮度”的极点混合，直到满足 minRatio（按 8bit 量化后判定，
        // 保证渲染到帧缓冲再测量时也达标；原本就达标的颜色原样返回，保证其它主题不回归）。
        // 结果按 (fg RGB, bg RGB, minRatio) 精确位模式做 memo：
        //   - 单控件构造时会经 ApplyTheme -> Light() -> Derive 调用一次，20000 个控件即 20000 次；
        //   - 首次计算仍走原二分（结果与旧实现逐位一致），之后 O(1) 命中，成本不再随控件数量放大；
        //   - 缓存是 thread_local（无锁、无跨线程竞争），每线程只保存少量 token 对；
        //     键包含真实颜色值而非指针，主题被修改/换成自定义主题时会按新颜色重新计算。
        inline Color4f EnsureContrast(const Color4f& fg, const Color4f& bg, float minRatio) {
            struct Cache {
                bool hasLast = false;
                Detail::ContrastKey lastKey{};
                Color4f lastRgb{};
                std::unordered_map<Detail::ContrastKey, Color4f, Detail::ContrastKeyHash> table;
            };
            thread_local Cache cache;

            const Detail::ContrastKey key = Detail::MakeContrastKey(fg, bg, minRatio);
            Color4f rgb;
            if (cache.hasLast && cache.lastKey == key) {
                rgb = cache.lastRgb;   // 最常见路径：同一 token 对连续查询，不碰哈希表
            } else {
                auto it = cache.table.find(key);
                if (it != cache.table.end()) {
                    rgb = it->second;
                } else {
                    rgb = Detail::ComputeContrastAdjusted(fg, bg, minRatio);
                    rgb.a = 1.0f;   // alpha 不参与对比度计算，输出时恢复为 fg.a
                    cache.table.emplace(key, rgb);
                }
                cache.lastKey = key;
                cache.lastRgb = rgb;
                cache.hasLast = true;
            }
            rgb.a = fg.a;
            return rgb;
        }

        // Re-derive all component styles from the current tokens.
        inline void Derive(Theme& t) {
            // ---- Scrollbar (derived tokens: computed from existing tokens, no hard-coded colors) ----
            // Translucent: the scrollbar sits on top of content and should not steal visual attention.
            t.scrollbarTrack = t.border;
            t.scrollbarTrack.a = 0.55f;
            t.scrollbarThumb = t.muted;
            t.scrollbarThumb.a = 0.70f;

            // ---- Button ----
            t.button.box.border.width[Border::Top] =
                t.button.box.border.width[Border::Right] =
                t.button.box.border.width[Border::Bottom] =
                t.button.box.border.width[Border::Left] = 1.0f;

            t.button.box.padding.left = 12.0f;
            t.button.box.padding.right = 12.0f;
            t.button.box.padding.top = 6.0f;
            t.button.box.padding.bottom = 6.0f;

            t.button.box.radiusMode = RadiusMode::Normal;

            // Six-state colors: background/border go into box.colors, text color into text.colors.
            // Widgets read them separately (BoxWidget::resolvedColors / TextWidget::resolvedTextColors); keep the sets separate.
            // Writing text colors into box.colors breaks SetTextColor.
            auto setBtn = [&](WidgetState s, Color4f bg, Color4f bd, Color4f fg) {
                ColorSet& c = t.button.box.colors.get(s);
                c.background = bg;
                c.border = bd;
                t.button.text.colors.get(s).text = fg;
                };
            setBtn(WidgetState::Normal, t.primary, t.primaryHover, t.onPrimary);
            setBtn(WidgetState::Hover, t.primaryHover, t.primaryPress, t.onPrimary);
            setBtn(WidgetState::Pressed, t.primaryPress, t.primaryPress, t.onPrimary);
            // 禁用态前景：旧值 t.muted 在浅色禁用底 #94A3B8 上仅 1.86:1，实际界面几乎读不出。
            // 统一用 EnsureContrast 提到 >= 2.5（浅色由 #64748B 压暗；深色原本 2.96:1 不变），
            // 既保留明显弱于可用态的禁用感，又达到可读下限；Hover/Pressed/Normal 等其它态不受影响。
            // 该 section 由 Button 及所有 filled 变体（StyleSlot 指向 t.button）共用。
            // 目标 2.5:1；取 2.6 预留 8bit 混合/抗锯齿导致的 0.005~0.02 测量回落，实测仍 >= 2.5。
            constexpr float kDisabledButtonMinContrast = 2.6f;
            const Color4f buttonDisabledFg =
                EnsureContrast(t.muted, t.disabled, kDisabledButtonMinContrast);
            setBtn(WidgetState::Disabled, t.disabled, t.disabled, buttonDisabledFg);
            setBtn(WidgetState::Focused, t.primary, t.primaryPress, t.onPrimary);
            setBtn(WidgetState::Loading, t.disabled, t.disabled, buttonDisabledFg);

            // Font
            t.button.text.font.pixelSize = t.fontM;
            t.button.text.font.weight = FontWeight::Normal;
            t.button.text.hAlign = TextHAlign::Center;
            t.button.text.vAlign = TextVAlign::Middle;

            // ---- Card ----
            t.card.box.colors.get(WidgetState::Normal).background = t.surface;
            t.card.box.colors.get(WidgetState::Normal).border = t.border;
            t.card.box.border.width[Border::Top] =
                t.card.box.border.width[Border::Right] =
                t.card.box.border.width[Border::Bottom] =
                t.card.box.border.width[Border::Left] = 1.0f;
            t.card.box.radiusMode = RadiusMode::Normal;
            t.card.box.padding = { 12.0f, 12.0f, 12.0f, 12.0f };

            // ---- Label ----
            // Pure text: only the text set needs configuring; the box set stays all default (no background, border, or padding).
            t.label.text.font.pixelSize = t.fontM;
            // Every text-carrying state must be filled in: ColorSet's default text is opaque
            // BLACK, so any state left untouched here renders black on hover. That is invisible
            // on the dark theme (and on any custom dark scheme built with Derive).
            for (WidgetState s : { WidgetState::Normal, WidgetState::Hover,
                                   WidgetState::Pressed, WidgetState::Focused }) {
                t.label.text.colors.get(s).text = t.text;
            }
            t.label.text.colors.get(WidgetState::Disabled).text = t.muted;   // Grayed out when disabled
            t.label.text.colors.get(WidgetState::Loading).text = t.muted;
            t.label.text.hAlign = TextHAlign::Left;
            t.label.text.vAlign = TextVAlign::Middle;

            // ---- Input ----
            // Box: surface background + border;
            // hover border blends 25% toward primary (content geometry unchanged);
            // disabled background is desaturated and border recedes; text turns muted.
            // Alignment: always left + vertically centered.
            const Color4f inputHoverBorder = t.border.mix(t.primary, 0.25f);
            const Color4f inputDisabledBg =
                Desaturate(t.bg, 0.60f).mix(t.border, 0.18f);
            const Color4f inputDisabledBorder =
                Desaturate(t.border, 0.55f).mix(inputDisabledBg, 0.25f);
            t.input.box.colors.get(WidgetState::Normal).background = t.surface;
            t.input.box.colors.get(WidgetState::Normal).border = t.border;
            t.input.box.colors.get(WidgetState::Hover).background = t.surface;
            t.input.box.colors.get(WidgetState::Hover).border = inputHoverBorder;
            t.input.box.colors.get(WidgetState::Focused).background = t.surface;
            t.input.box.colors.get(WidgetState::Focused).border = t.primary;
            t.input.box.colors.get(WidgetState::Disabled).background = inputDisabledBg;
            t.input.box.colors.get(WidgetState::Disabled).border = inputDisabledBorder;
            t.input.box.border.width[Border::Top] =
                t.input.box.border.width[Border::Right] =
                t.input.box.border.width[Border::Bottom] =
                t.input.box.border.width[Border::Left] = 1.0f;
            t.input.box.radiusMode = RadiusMode::Normal;
            t.input.box.padding = { 8.0f, 6.0f, 8.0f, 6.0f };   // left, top, right, bottom
            t.input.text.font.pixelSize = t.fontM;
            // Same rule as the label: hover/pressed/focused must carry a text color, or the
            // opaque black default shows through and the field turns unreadable on hover.
            for (WidgetState s : { WidgetState::Normal, WidgetState::Hover,
                                   WidgetState::Pressed, WidgetState::Focused }) {
                t.input.text.colors.get(s).text = t.text;
            }
            t.input.text.colors.get(WidgetState::Disabled).text = t.muted;
            t.input.text.colors.get(WidgetState::Loading).text = t.muted;
            t.input.text.hAlign = TextHAlign::Left;
            t.input.text.vAlign = TextVAlign::Middle;

            // ---- Plot (canvas) ----
            // Padding must be 0: vertex coordinates are content-area coordinates, so any padding misaligns the plot origin with the data.
            // No radius: shapes are clipped to the rectangular bounds; rounded corners would bite off primitive corners.
            t.plot.colors.get(WidgetState::Normal).background = t.surface;
            t.plot.colors.get(WidgetState::Normal).border = t.border;
            t.plot.border.width[Border::Top] =
                t.plot.border.width[Border::Right] =
                t.plot.border.width[Border::Bottom] =
                t.plot.border.width[Border::Left] = 1.0f;
            t.plot.radiusMode = RadiusMode::None;
            t.plot.padding = Padding{};

            // ---- Progress (progress bar) ----
            // Track uses border color, fill uses primary; padding 0 so the track is the content area itself.
            // Capsule radius is half the short side, clamped to 0 for small heights.
            t.progress.trackColor = t.border;
            t.progress.fillColor = t.primary;
            t.progress.track.border = Border{};
            t.progress.track.padding = Padding{};
            t.progress.track.radiusMode = RadiusMode::Capsule;
            t.progress.fill.border = Border{};
            t.progress.fill.padding = Padding{};
            t.progress.fill.radiusMode = RadiusMode::Capsule;

            // Handle (drawn only with SetDraggable(true)): surface background + primary outline, Capsule radius (perfect circle).
            // Default 2px outline. A plain progress bar never draws it; kept in the theme so draggable bars reskin in one place.
            t.progress.thumbColor = t.surface;
            t.progress.thumb.padding = Padding{};
            t.progress.thumb.radiusMode = RadiusMode::Capsule;
            t.progress.thumb.border.width[Border::Top] =
                t.progress.thumb.border.width[Border::Right] =
                t.progress.thumb.border.width[Border::Bottom] =
                t.progress.thumb.border.width[Border::Left] = 2.0f;
            t.progress.thumb.colors.get(WidgetState::Normal).border = t.primary;
            t.progress.thumb.colors.get(WidgetState::Hover).border = t.primaryHover;
            t.progress.thumb.colors.get(WidgetState::Pressed).border = t.primaryPress;
            t.progress.thumb.colors.get(WidgetState::Focused).border = t.primaryPress;
            t.progress.thumb.colors.get(WidgetState::Disabled).border = t.disabled;

            // Overlay text: text token normally, size follows fontS (small text on the bar).
            t.progress.text.font.pixelSize = t.fontS;
            t.progress.text.font.weight = FontWeight::Normal;
            for (WidgetState s : { WidgetState::Normal, WidgetState::Hover,
                                   WidgetState::Pressed, WidgetState::Focused }) {
                t.progress.text.colors.get(s).text = t.text;
            }
            t.progress.text.colors.get(WidgetState::Disabled).text = t.muted;
            t.progress.text.colors.get(WidgetState::Loading).text = t.muted;

            // ---- Slider ----
            // Track from border, fill from primary;
            // dot uses surface + primary outline. Track padding 0 so no background ring shows at 100% fill.
            // Capsule radius on track; dot uses Circle for a perfect circle.
            t.slider.trackColor = t.border;
            t.slider.fillColor = t.primary;
            t.slider.thumbColor = t.surface;

            t.slider.track.border = Border{};
            t.slider.track.padding = Padding{};
            t.slider.track.radiusMode = RadiusMode::Capsule;

            t.slider.fill.border = Border{};
            t.slider.fill.padding = Padding{};
            t.slider.fill.radiusMode = RadiusMode::Capsule;

            // Dot: 2px primary outline, Capsule radius. The dot is square (width = height = diameter), so Capsule (half the short side = half the side length) turns it into a perfect circle.
            t.slider.thumb.padding = Padding{};
            t.slider.thumb.radiusMode = RadiusMode::Capsule;
            t.slider.thumb.border.width[Border::Top] =
                t.slider.thumb.border.width[Border::Right] =
                t.slider.thumb.border.width[Border::Bottom] =
                t.slider.thumb.border.width[Border::Left] = 2.0f;
            t.slider.thumb.colors.get(WidgetState::Normal).border = t.primary;
            t.slider.thumb.colors.get(WidgetState::Hover).border = t.primaryHover;
            t.slider.thumb.colors.get(WidgetState::Pressed).border = t.primaryPress;
            t.slider.thumb.colors.get(WidgetState::Focused).border = t.primaryPress;
            t.slider.thumb.colors.get(WidgetState::Disabled).border = t.disabled;

            //  Value text: text token normally, size follows fontS.
            t.slider.text.font.pixelSize = t.fontS;
            t.slider.text.font.weight = FontWeight::Normal;
            for (WidgetState s : { WidgetState::Normal, WidgetState::Hover,
                                   WidgetState::Pressed, WidgetState::Focused }) {
                t.slider.text.colors.get(s).text = t.text;
            }
            t.slider.text.colors.get(WidgetState::Disabled).text = t.muted;
            t.slider.text.colors.get(WidgetState::Loading).text = t.muted;

            // ---- Checkbox / RadioButton (shared section) ----
            // Indicator: surface background, border; accent markColor = primary (checked box: accent square + white check;
            // selected radio: accent circle + white dot).
            // One shared look.
            t.checkbox.indicatorColor = t.surface;
            t.checkbox.indicatorBorderColor = t.border;
            t.checkbox.markColor = t.primary;

            // The whole widget's box is left empty: a checkbox has no background/border of its own, avoiding a background behind the text.
            t.checkbox.box.border = Border{};
            t.checkbox.box.padding = Padding{};

            // Label text: text token normally, grayed when disabled; size follows fontM (same tier as body).
            t.checkbox.text.font.pixelSize = t.fontM;
            t.checkbox.text.font.weight = FontWeight::Normal;
            for (WidgetState s : { WidgetState::Normal, WidgetState::Focused }) {
                t.checkbox.text.colors.get(s).text = t.text;
            }
            t.checkbox.text.colors.get(WidgetState::Hover).text = t.primary;
            t.checkbox.text.colors.get(WidgetState::Pressed).text = t.primary;
            t.checkbox.text.colors.get(WidgetState::Disabled).text = t.muted;
            t.checkbox.text.colors.get(WidgetState::Loading).text = t.muted;

            // ---- ComboBox ----
            // Collapsed panel uses the same origin as Input: surface background + border, focus turns primary.
            // A combo box must look like an input box you can only pick from.
            t.combo.box.colors.get(WidgetState::Normal).background = t.surface;
            t.combo.box.colors.get(WidgetState::Normal).border = t.border;
            t.combo.box.colors.get(WidgetState::Hover).background = t.surface;
            t.combo.box.colors.get(WidgetState::Hover).border = inputHoverBorder;
            t.combo.box.colors.get(WidgetState::Focused).background = t.surface;
            t.combo.box.colors.get(WidgetState::Focused).border = t.primary;
            t.combo.box.colors.get(WidgetState::Disabled).background = inputDisabledBg;
            t.combo.box.colors.get(WidgetState::Disabled).border = inputDisabledBorder;
            t.combo.box.border.width[Border::Top] =
                t.combo.box.border.width[Border::Right] =
                t.combo.box.border.width[Border::Bottom] =
                t.combo.box.border.width[Border::Left] = 1.0f;
            t.combo.box.radiusMode = RadiusMode::Normal;
            t.combo.box.padding = { 8.0f, 6.0f, 8.0f, 6.0f };   // left, top, right, bottom

            // Text on the panel: same set as Input (size / color / left + vertically centered).
            t.combo.text.font.pixelSize = t.fontM;
            t.combo.text.font.weight = FontWeight::Normal;
            for (WidgetState s : { WidgetState::Normal, WidgetState::Hover,
                                   WidgetState::Pressed, WidgetState::Focused }) {
                t.combo.text.colors.get(s).text = t.text;
            }
            t.combo.text.colors.get(WidgetState::Disabled).text = t.muted;
            t.combo.text.colors.get(WidgetState::Loading).text = t.muted;
            t.combo.text.hAlign = TextHAlign::Left;
            t.combo.text.vAlign = TextVAlign::Middle;

            // Expanded popup: surface background + border + one shadow (it floats;
            // without a shadow it blurs into the content below and no longer reads as a floating layer).
            t.combo.popup.colors.get(WidgetState::Normal).background = t.surface;
            t.combo.popup.colors.get(WidgetState::Normal).border = t.border;
            t.combo.popup.border.width[Border::Top] =
                t.combo.popup.border.width[Border::Right] =
                t.combo.popup.border.width[Border::Bottom] =
                t.combo.popup.border.width[Border::Left] = 1.0f;
            t.combo.popup.radiusMode = RadiusMode::Normal;
            t.combo.popup.padding = { 4.0f, 4.0f, 4.0f, 4.0f };   // left, top, right, bottom
            t.combo.popup.shadow.enabled = true;
            t.combo.popup.shadow.color = t.shadow.withAlpha(0.18f);
            t.combo.popup.shadow.offsetX = 0.0f;
            t.combo.popup.shadow.offsetY = 3.0f;
            t.combo.popup.shadow.blur = 6.0f;      // Reserved (see Shadow::blur)
            t.combo.popup.shadow.spread = 1.0f;

            // List item text: size follows fontM (same tier as body), text token normally.
            t.combo.item.font.pixelSize = t.fontM;
            t.combo.item.font.weight = FontWeight::Normal;
            t.combo.item.colors.get(WidgetState::Normal).text = t.text;
            t.combo.item.colors.get(WidgetState::Disabled).text = t.muted;
            t.combo.item.hAlign = TextHAlign::Left;
            t.combo.item.vAlign = TextVAlign::Middle;

            // Row height / arrow / two row background colors. Arrow uses muted;
            // row backgrounds use translucent primary so text stays readable.
            t.combo.itemHeight = 28.0f;
            t.combo.arrowColor = t.muted;
            t.combo.itemHoverColor = t.primary;
            t.combo.itemHoverColor.a = 0.10f;
            t.combo.itemSelectedColor = t.primary;
            t.combo.itemSelectedColor.a = 0.16f;

            // ---- MenuModal ----
            // Panel uses the same origin as combo.popup (surface background + border + one shadow);
            // both are floating selection panels.
            // Keep these values in sync with combo.popup so they render as the same family.
            t.menu.panel.colors.get(WidgetState::Normal).background = t.surface;
            t.menu.panel.colors.get(WidgetState::Normal).border = t.border;
            t.menu.panel.border.width[Border::Top] =
                t.menu.panel.border.width[Border::Right] =
                t.menu.panel.border.width[Border::Bottom] =
                t.menu.panel.border.width[Border::Left] = 1.0f;
            t.menu.panel.radiusMode = RadiusMode::Normal;
            t.menu.panel.padding = { 4.0f, 4.0f, 4.0f, 4.0f };
            t.menu.panel.shadow.enabled = true;
            t.menu.panel.shadow.color = t.shadow.withAlpha(0.18f);
            t.menu.panel.shadow.offsetX = 0.0f;
            t.menu.panel.shadow.offsetY = 3.0f;
            t.menu.panel.shadow.blur = 6.0f;
            t.menu.panel.shadow.spread = 1.0f;

            // Menu item text: size follows fontM (same tier as body), grayed when disabled.
            t.menu.item.font.pixelSize = t.fontM;
            t.menu.item.font.weight = FontWeight::Normal;
            t.menu.item.colors.get(WidgetState::Normal).text = t.text;
            t.menu.item.colors.get(WidgetState::Disabled).text = t.muted;
            t.menu.item.hAlign = TextHAlign::Left;
            t.menu.item.vAlign = TextVAlign::Middle;

            // Shortcut hints: one size smaller + muted, secondary info that must not compete with item text.
            t.menu.shortcut.font.pixelSize = t.fontS;
            t.menu.shortcut.font.weight = FontWeight::Normal;
            t.menu.shortcut.colors.get(WidgetState::Normal).text = t.muted;
            t.menu.shortcut.hAlign = TextHAlign::Right;
            t.menu.shortcut.vAlign = TextVAlign::Middle;

            // Row height / highlight row background / separator / scrim. Highlight matches combo rows (translucent primary);
            // separator uses border; scrim is translucent black.
            t.menu.itemHeight = 30.0f;
            t.menu.itemHoverColor = t.primary;
            t.menu.itemHoverColor.a = 0.10f;
            t.menu.separatorColor = t.border;
            t.menu.scrimColor = Color4f{ 0.0f, 0.0f, 0.0f, 0.25f };

            // ---- Tooltip ----
            // Container is transparent with no border;
            // the bubble is drawn entirely from tooltip.shape, so box.background is the bubble fill color and box.border is not read.
            // Padding is one step tighter than the menu; radius uses radiusM.
            t.tooltip.box.colors.get(WidgetState::Normal).background = t.surface;
            t.tooltip.box.colors.get(WidgetState::Normal).border = t.border;
            t.tooltip.box.border.width[Border::Top] =
                t.tooltip.box.border.width[Border::Right] =
                t.tooltip.box.border.width[Border::Bottom] =
                t.tooltip.box.border.width[Border::Left] = 0.0f;   // Outline is drawn by the shape itself
            t.tooltip.box.radiusMode = RadiusMode::Normal;
            t.tooltip.box.padding = { 10.0f, 6.0f, 10.0f, 6.0f };   // left, top, right, bottom
            t.tooltip.box.shadow.enabled = true;
            t.tooltip.box.shadow.color = t.shadow.withAlpha(0.18f);
            t.tooltip.box.shadow.offsetX = 0.0f;
            t.tooltip.box.shadow.offsetY = 3.0f;
            t.tooltip.box.shadow.blur = 6.0f;
            t.tooltip.box.shadow.spread = 1.0f;

            // Bubble text: size follows fontS (hints are secondary, one size smaller); text token normally.
            t.tooltip.text.font.pixelSize = t.fontS;
            t.tooltip.text.font.weight = FontWeight::Normal;
            t.tooltip.text.colors.get(WidgetState::Normal).text = t.text;
            t.tooltip.text.colors.get(WidgetState::Disabled).text = t.muted;
            t.tooltip.text.hAlign = TextHAlign::Left;
            t.tooltip.text.vAlign = TextVAlign::Top;

            t.tooltip.shape = TooltipShape::Rounded;

            // The arrow outline is one step darker than the bubble border (TooltipStyle::arrowBorder);
            // with the same color, a white triangle on a white bubble over a white page would be invisible.
            t.tooltip.arrowBorder = t.muted;
            // The Card shape's left accent bar = primary (same family as the progress bar / slider semantic bars).
            t.tooltip.accent = t.primary;

            // ---- Toast ----
            // Body = surface background + one shadow (floats), no border. A 4px semantic color bar on the left
            // indicates the message kind.
            t.toast.box.colors.get(WidgetState::Normal).background = t.surface;
            t.toast.box.border = Border{};
            t.toast.box.radiusMode = RadiusMode::Normal;
            // Left padding reserves room for the color bar (left 12 gives the text breathing room)
            t.toast.box.padding = { 16.0f, 12.0f, 16.0f, 12.0f };  // left, top, right, bottom
            t.toast.box.shadow.enabled = true;
            t.toast.box.shadow.color = t.shadow.withAlpha(0.22f);
            t.toast.box.shadow.offsetX = 0.0f;
            t.toast.box.shadow.offsetY = 4.0f;
            t.toast.box.shadow.blur = 8.0f;
            t.toast.box.shadow.spread = 1.0f;

            t.toast.text.font.pixelSize = t.fontM;
            t.toast.text.font.weight = FontWeight::Normal;
            t.toast.text.colors.get(WidgetState::Normal).text = t.text;
            t.toast.text.colors.get(WidgetState::Disabled).text = t.muted;
            t.toast.text.hAlign = TextHAlign::Left;
            t.toast.text.vAlign = TextVAlign::Middle;

            // Four semantic colors: info uses primary, the rest use tokens directly (dark theme token changes propagate automatically)
            t.toast.accentWidth = 4.0f;
            t.toast.accentInfo = t.primary;
            t.toast.accentSuccess = t.success;
            t.toast.accentWarning = t.warning;
            t.toast.accentError = t.danger;

            // Type icon circle: fill takes the matching accent; the glyph is always white (all four accents are dark enough)
            t.toast.iconSize = 22.0f;
            t.toast.iconGap = 10.0f;
            t.toast.iconGlyph = Color4f::White();

            // Close button / minimum width: interactive notifications (standalone window form) need them
            t.toast.minWidth = 300.0f;
            t.toast.closeGlyph = t.muted;
            t.toast.closeHoverBg = t.text.withAlpha(0.08f);   // Follows polarity: light = faint black, dark = faint white

            // ---- MenuBar ----
            // Bar body = surface background + 1px bottom divider (separates bar from content, VS style: by line, not color difference;
            // works for both themes). Title text uses fontM + text token.
            t.menubar.bar.colors.get(WidgetState::Normal).background = t.surface;
            t.menubar.bar.border = Border{};
            t.menubar.bar.border.width[Border::Bottom] = 1.0f;
            t.menubar.bar.colors.get(WidgetState::Normal).border = t.border;
            t.menubar.bar.padding = { 6.0f, 0.0f, 6.0f, 0.0f };

            t.menubar.title.font.pixelSize = t.fontM;
            t.menubar.title.font.weight = FontWeight::Normal;
            t.menubar.title.colors.get(WidgetState::Normal).text = t.text;
            t.menubar.title.colors.get(WidgetState::Disabled).text = t.muted;

            // Hover background: 8% of the text token, so polarity follows the theme (faint black in light, faint white in dark).
            // Must derive from t.text, not a fixed black, since the title highlight area is large.
            t.menubar.titleHover = Color4f{ t.text.r, t.text.g, t.text.b, 0.08f };
            t.menubar.titlePadX = 10.0f;
            t.menubar.titleRadius = 5.0f;
            t.menubar.barHeight = 38.0f;

            // ---- TitleBar ----
            // Body = surface; a 1px bottom divider separates it from the content (same VS style as the menu bar).
            t.titleBar.barBackground = t.surface;
            t.titleBar.barBorder = t.border;
            t.titleBar.titleText = t.text;
            t.titleBar.titleSize = static_cast<float>(t.fontM);
            t.titleBar.glyph = t.muted;
            t.titleBar.glyphHover = Color4f::White();
            // Hover background: 8% of the text token, polarity follows the theme (faint black light / faint white dark).
            t.titleBar.hoverBg = Color4f{ t.text.r, t.text.g, t.text.b, 0.08f };
            // Close hover stays the fixed semantic red; glyph turns white on hover.
            t.titleBar.closeHoverBg = Color4f::FromHex(0xE81123);
            t.titleBar.barHeight = 40.0f;
            t.titleBar.buttonWidth = 44.0f;
            t.titleBar.buttonHeight = 40.0f;
            t.titleBar.iconSize = 14.0f;

            // ---- Splitter ----
            // Handle uses border color at rest and primary on hover or drag.
            t.splitter.handleColor = t.border;
            t.splitter.handleActiveColor = t.primary;
            t.splitter.radius = 2.0f;

            // ---- DockPanel ----
            // Cards + gaps: gap = border, pane = surface with 8px radius and no border; nothing is drawn in the gap at rest.
            // The primary handle appears only as the pointer passes.
            t.dockPanel.background = t.border;
            t.dockPanel.borderColor = t.border;
            t.dockPanel.borderWidth = 0.0f;      // The container draws no frame: cards + gaps are enough
            t.dockPanel.radius = 0.0f;

            t.dockPanel.paneBackground = t.surface;
            t.dockPanel.paneBorderColor = t.border;
            t.dockPanel.paneBorderWidth = 0.0f;  // No outline anymore: that ring was the source of the "black lines"
            t.dockPanel.paneRadius = 8.0f;
            t.dockPanel.titleBarColor = t.bg;
            t.dockPanel.titleBarDivider = 0.45f;

            t.dockPanel.title.font.pixelSize = t.fontS;
            t.dockPanel.title.font.weight = 600;
            t.dockPanel.title.colors.get(WidgetState::Normal).text = t.muted;
            t.dockPanel.title.colors.get(WidgetState::Disabled).text = t.disabled;
            t.dockPanel.title.hAlign = TextHAlign::Left;
            t.dockPanel.title.vAlign = TextVAlign::Middle;

            t.dockPanel.handleColor = t.border;
            t.dockPanel.handleActiveColor = t.primary;
            t.dockPanel.handleRadius = 999.0f;   // Round caps (clamped to half the handle thickness in practice)
            t.dockPanel.handleThickness = 0.0f;  // 0 = auto (45% of the gap width, clamped to 2~4px)
            t.dockPanel.handleAlwaysVisible = false;

            // The drop highlight is translucent primary: it paints over content and must not hide what is underneath.
            // The user needs to see both where the drop lands and what was there.
            t.dockPanel.dropColor = t.primary;
            t.dockPanel.dropColor.a = 0.28f;
            t.dockPanel.dropBorderWidth = 2.0f;

            t.dockPanel.closeColor = t.muted;
            t.dockPanel.closeHoverColor = t.danger;

            t.dockPanel.titleBarHeight = 26.0f;
            t.dockPanel.closeSize = 14.0f;
            t.dockPanel.minPaneWidth = 56.0f;
            t.dockPanel.minPaneHeight = 40.0f;

            // ---- ListView ----
            // Container like the input box (surface background + border), row height 28. Row backgrounds tint the whole row: hover one step lighter, selected one step deeper.
            t.list.background = t.surface;
            t.list.borderColor = t.border;
            t.list.borderWidth = 1.0f;
            t.list.radius = t.radiusM;

            t.list.itemHeight = 28.0f;
            t.list.itemHoverColor = t.primary;
            t.list.itemHoverColor.a = 0.08f;
            t.list.itemSelectedColor = t.primary;
            t.list.itemSelectedColor.a = 0.18f;

            t.list.item.font.pixelSize = t.fontM;
            t.list.item.font.weight = FontWeight::Normal;
            t.list.item.colors.get(WidgetState::Normal).text = t.text;
            t.list.item.colors.get(WidgetState::Disabled).text = t.muted;
            t.list.item.hAlign = TextHAlign::Left;
            t.list.item.vAlign = TextVAlign::Middle;

            // ---- TabView ----
            // Tab bar background uses bg (one step below surface, separating bar from page); divider uses border.
            // Unselected text is muted; selected uses body color plus a primary indicator line.
            t.tab.barBackground = t.bg;
            t.tab.dividerColor = t.border;
            t.tab.hoverBackground = t.muted;
            t.tab.hoverBackground.a = 0.10f;
            t.tab.activeBackground = t.primary;
            t.tab.activeBackground.a = 0.12f;
            t.tab.indicatorColor = t.primary;
            t.tab.indicatorHeight = 2.0f;
            t.tab.radius = t.radiusS;
            t.tab.barHeight = 34.0f;
            t.tab.minTabWidth = 64.0f;
            t.tab.tabPaddingX = 14.0f;

            t.tab.head.font.pixelSize = t.fontM;
            t.tab.head.font.weight = FontWeight::Normal;
            t.tab.head.colors.get(WidgetState::Normal).text = t.muted;
            t.tab.head.colors.get(WidgetState::Disabled).text = t.disabled;
            t.tab.head.hAlign = TextHAlign::Center;
            t.tab.head.vAlign = TextVAlign::Middle;

            // Selected tab: body color + one weight step up (the glyph itself is also heavier than the line)
            t.tab.headActive.font.pixelSize = t.fontM;
            t.tab.headActive.font.weight = 700;
            t.tab.headActive.colors.get(WidgetState::Normal).text = t.text;
            t.tab.headActive.colors.get(WidgetState::Disabled).text = t.muted;
            t.tab.headActive.hAlign = TextHAlign::Center;
            t.tab.headActive.vAlign = TextVAlign::Middle;

            // ---- TableView ----
            // Header is muted + semi-bold with bg background, one step weaker than the body, so the eye lands on the data first.
            // Grid lines use border, one step lighter than text.
            t.table.headerBackground = t.bg;
            t.table.background = t.surface;
            t.table.borderColor = t.border;
            t.table.borderWidth = 1.0f;
            t.table.gridColor = t.border;

            t.table.rowHoverColor = t.primary;
            t.table.rowHoverColor.a = 0.06f;
            t.table.rowSelectedColor = t.primary;
            t.table.rowSelectedColor.a = 0.16f;
            // Zebra striping is a dark-theme-only subtle lift on the surface: the light theme keeps
            // alpha 0 so existing light-theme pixels stay unchanged (only the header text was darkened).
            t.table.rowStripeColor = t.text;
            t.table.rowStripeColor.a = (Themes::Luminance(t.bg) < 0.5f) ? 0.035f : 0.0f;

            t.table.rowHeight = 28.0f;
            t.table.headerHeight = 32.0f;
            t.table.cellPaddingX = 8.0f;

            t.table.header.font.pixelSize = t.fontM;
            t.table.header.font.weight = 500;                 // Semi-bold: identification without competing with body text
            // Header text uses the body text token (not muted): muted @14px/500 rendered as light gray
            // whose anti-aliased median fell below 3.0; text gives >=3.0 in both light and dark.
            t.table.header.colors.get(WidgetState::Normal).text = t.text;
            t.table.header.colors.get(WidgetState::Disabled).text = t.disabled;
            t.table.header.hAlign = TextHAlign::Left;
            t.table.header.vAlign = TextVAlign::Middle;

            t.table.cell.font.pixelSize = t.fontM;
            t.table.cell.font.weight = FontWeight::Normal;
            t.table.cell.colors.get(WidgetState::Normal).text = t.text;
            t.table.cell.colors.get(WidgetState::Disabled).text = t.muted;
            t.table.cell.hAlign = TextHAlign::Left;
            t.table.cell.vAlign = TextVAlign::Middle;

            // ---- TreeView ----
            // Same look as the list (same two row backgrounds, same container skeleton), plus indent and indicator.
            // The two often appear side by side, so they must be one family.
            t.tree.background = t.surface;
            t.tree.borderColor = t.border;
            t.tree.borderWidth = 1.0f;
            t.tree.radius = t.radiusM;

            t.tree.rowHoverColor = t.primary;
            t.tree.rowHoverColor.a = 0.08f;
            t.tree.rowSelectedColor = t.primary;
            t.tree.rowSelectedColor.a = 0.18f;
            t.tree.indicatorColor = t.muted;                  // `+` / `-` are secondary marks

            t.tree.rowHeight = 28.0f;
            t.tree.indentWidth = 18.0f;
            t.tree.indicatorWidth = 20.0f;

            t.tree.item.font.pixelSize = t.fontM;
            t.tree.item.font.weight = FontWeight::Normal;
            t.tree.item.colors.get(WidgetState::Normal).text = t.text;
            t.tree.item.colors.get(WidgetState::Disabled).text = t.muted;
            t.tree.item.hAlign = TextHAlign::Left;
            t.tree.item.vAlign = TextVAlign::Middle;

            // ---- SubWindow / ModalDialog ----
            // Same family as tooltip / toast / menu.panel (surface background + border + shadow) but heavier: it carries a whole block of
            // UI, so a bigger shadow and bigger radius (radiusL).
            t.subwindow.background = t.surface;
            t.subwindow.borderColor = t.border;
            t.subwindow.radius = t.radiusL;
            t.subwindow.shadowColor = t.shadow.withAlpha(0.24f);
            t.subwindow.shadowOffsetY = 8.0f;
            t.subwindow.shadowSpread = 3.0f;

            // Title bar uses bg, one step below content, to mark it as the title without a divider line.
            t.subwindow.titleBarBackground = t.bg;
            t.subwindow.titleBarHeight = 30.0f;

            t.subwindow.title.font.pixelSize = t.fontM;
            t.subwindow.title.font.weight = 600;          // Title slightly heavier than body
            t.subwindow.title.colors.get(WidgetState::Normal).text = t.text;
            t.subwindow.title.colors.get(WidgetState::Disabled).text = t.muted;
            t.subwindow.title.hAlign = TextHAlign::Left;
            t.subwindow.title.vAlign = TextVAlign::Middle;

            // Close button: muted at rest, danger (red) on hover; closing is destructive, so the color signals it early.
            t.subwindow.closeColor = t.muted;
            t.subwindow.closeHoverColor = t.danger;

            // The modal scrim is one step heavier than the menu's (a dialog is more solemn).
            t.subwindow.scrimColor = Color4f{ 0.0f, 0.0f, 0.0f, 0.32f };

            // ---- ModalDialog ----
            // Same token family as subwindow but more prominent: taller title bar, bigger shadow, heavier scrim.
            // Tokens match, so Dark() only changes tokens and this follows automatically.
            // 暗色下遮罩与卡片需要可辨层次（WCAG >= 1.3）：surface 与 scrim 后的 bg 太接近，
            // 向 border 方向混一档得到略亮的卡片面；浅色保持 surface（白卡已足够）。
            if (Luminance(t.bg) < 0.5f) {
                constexpr float kMix = 0.55f;
                t.modalDialog.background = Color4f{
                    t.surface.r + (t.border.r - t.surface.r) * kMix,
                    t.surface.g + (t.border.g - t.surface.g) * kMix,
                    t.surface.b + (t.border.b - t.surface.b) * kMix,
                    t.surface.a + (t.border.a - t.surface.a) * kMix };
            }
            else {
                t.modalDialog.background = t.surface;
            }
            t.modalDialog.borderColor = t.border;
            t.modalDialog.radius = t.radiusM;
            t.modalDialog.shadowColor = t.shadow.withAlpha(0.28f);
            t.modalDialog.shadowOffsetY = 8.0f;
            t.modalDialog.shadowSpread = 3.0f;

            // The title bar is one step below the content (bg), same as subwindow.
            t.modalDialog.titleBarBackground = t.bg;
            t.modalDialog.titleBarHeight = 50.0f;   // 12 top + 26 close + 12 bottom (aligns close X at 12,12)
            t.modalDialog.paddingTop = 16.0f;
            t.modalDialog.paddingBottom = 16.0f;
            t.modalDialog.paddingLeft = 20.0f;
            t.modalDialog.paddingRight = 20.0f;
            t.modalDialog.titleGap = 12.0f;
            t.modalDialog.buttonGap = 20.0f;
            t.modalDialog.closeSize = 26.0f;
            t.modalDialog.closeInset = 12.0f;
            t.modalDialog.ghostHoverOverlay = 0.06f;

            t.modalDialog.title.font.pixelSize = t.fontM;
            t.modalDialog.title.font.weight = 600;          // Title slightly heavier than body
            t.modalDialog.title.colors.get(WidgetState::Normal).text = t.text;
            t.modalDialog.title.colors.get(WidgetState::Disabled).text = t.muted;
            t.modalDialog.title.hAlign = TextHAlign::Left;
            t.modalDialog.title.vAlign = TextVAlign::Middle;

            // Close button: muted at rest, foreground on hover with an 8% foreground fill (same as FileDialog).
            t.modalDialog.closeColor = t.muted;
            t.modalDialog.closeHoverColor = t.text;
            t.modalDialog.closeHoverBackground = t.text.withAlpha(0.08f);

            // Ghost (secondary) button tokens: light trough fill + 1px border + body foreground.
            // Dark derives its border from the theme border/text tokens so no light-theme literal leaks in.
            t.modalDialog.ghostBackground = t.bg;
            t.modalDialog.ghostText = t.text;
            if (Luminance(t.bg) >= 0.5f) {
                t.modalDialog.ghostBorder = Color4f::FromHex(0xCBD5E1);
            } else {
                constexpr float kGhostMix = 0.18f;
                t.modalDialog.ghostBorder = Color4f{
                    t.border.r + (t.text.r - t.border.r) * kGhostMix,
                    t.border.g + (t.text.g - t.border.g) * kGhostMix,
                    t.border.b + (t.text.b - t.border.b) * kGhostMix,
                    t.border.a + (t.text.a - t.border.a) * kGhostMix };
            }

            // Scrim: deep slate at 32% alpha, identical in light and dark.
            t.modalDialog.scrimColor = Color4f{ 2.0f / 255.0f, 6.0f / 255.0f, 23.0f / 255.0f, 0.32f };

            // Theme derivation for new widgets: all values derive from tokens, no hard-coded colors.
            // Dark() only changes tokens, so these widgets follow automatically.

            // ---- Card ----
            // Adds the title row and shadow; card.box six-state colors/border/radius/padding stay unchanged (see above).
            // The shadow marks a card as floating one step above a panel.
            t.card.title.font.pixelSize = t.fontM;
            t.card.title.font.weight = 600;                 // Title slightly heavier than body
            t.card.title.colors.get(WidgetState::Normal).text = t.text;
            t.card.title.colors.get(WidgetState::Disabled).text = t.muted;
            t.card.title.hAlign = TextHAlign::Left;
            t.card.title.vAlign = TextVAlign::Middle;
            t.card.titleHeight = t.ctrlHM;                  // Title area height = medium control height
            t.card.shadow = true;
            t.card.shadowOffsetY = 2.0f;
            t.card.shadowSpread = 1.0f;
            t.card.shadowColor = t.shadow.withAlpha(0.10f);
            // Selected card: accent stroke + a very light accent wash, derived from tokens so Dark() follows.
            t.card.selectedBorderColor = t.primary;
            t.card.selectedBackground = t.primary;
            t.card.selectedBackground.a = 0.06f;
            t.card.selectedBorderWidth = 2.0f;

            // ---- Sidebar ----
            // Sidebar is an edge-hugging vertical panel: only a single divider line, no four-sided border and no radius.
            // A rounded corner against the edge would expose the background and stop looking like a sidebar.
            t.sidebar.background = t.surface;
            t.sidebar.borderColor = t.border;
            t.sidebar.borderWidth = 0.0f;                   // Four-sided border off (not needed against the edge)
            t.sidebar.radius = 0.0f;
            t.sidebar.padding = t.spaceS;
            t.sidebar.dividerColor = t.border;              // The vertical line between sidebar and content
            t.sidebar.dividerWidth = 1.0f;
            t.sidebar.title.font.pixelSize = t.fontS;
            t.sidebar.title.font.weight = 600;
            t.sidebar.title.colors.get(WidgetState::Normal).text = t.muted;   // Group names are "labels", one step quieter
            t.sidebar.title.colors.get(WidgetState::Disabled).text = t.disabled;
            t.sidebar.title.hAlign = TextHAlign::Left;
            t.sidebar.title.vAlign = TextVAlign::Middle;
            t.sidebar.body.font.pixelSize = t.fontM;
            t.sidebar.body.colors.get(WidgetState::Normal).text = t.text;
            // Rich header / footer panels: heights stay auto (0), spacing comes from the size tokens.
            t.sidebar.headerHeight = 0.0f;
            t.sidebar.footerHeight = 0.0f;
            t.sidebar.headerPadding = 0.0f;
            t.sidebar.footerPadding = 0.0f;
            t.sidebar.headerGap = 6.0f;
            t.sidebar.footerGap = 6.0f;

            // ---- Drawer ----
            // Drawer floats: surface background + border + shadow; hierarchy shown by shadow and scrim.
            t.drawer.background = t.surface;
            t.drawer.borderColor = t.border;
            t.drawer.borderWidth = 0.0f;
            t.drawer.radius = 0.0f;
            t.drawer.padding = t.spaceM;
            t.drawer.dividerColor = t.border;               // Horizontal line between drawer header and content
            t.drawer.dividerWidth = 1.0f;
            t.drawer.title.font.pixelSize = t.fontL;
            t.drawer.title.font.weight = 600;
            t.drawer.title.colors.get(WidgetState::Normal).text = t.text;
            t.drawer.title.colors.get(WidgetState::Disabled).text = t.muted;
            t.drawer.title.hAlign = TextHAlign::Left;
            t.drawer.title.vAlign = TextVAlign::Middle;
            t.drawer.body.font.pixelSize = t.fontM;
            t.drawer.body.colors.get(WidgetState::Normal).text = t.text;
            t.drawer.body.colors.get(WidgetState::Disabled).text = t.muted;

            // ---- ToolBar ----
            // Toolbar uses surface background (tools are the primary operating surface); status bar uses bg (auxiliary).
            t.toolbar.background = t.surface;
            t.toolbar.borderColor = t.border;
            t.toolbar.borderWidth = 0.0f;
            t.toolbar.radius = 0.0f;
            t.toolbar.padding = 6.0f;
            t.toolbar.dividerColor = t.border;              // Vertical lines between groups
            t.toolbar.dividerWidth = 1.0f;
            t.toolbar.title.font.pixelSize = t.fontS;
            t.toolbar.title.font.weight = 600;
            t.toolbar.title.colors.get(WidgetState::Normal).text = t.muted;
            t.toolbar.title.hAlign = TextHAlign::Left;
            t.toolbar.title.vAlign = TextVAlign::Middle;
            t.toolbar.body.font.pixelSize = t.fontM;
            t.toolbar.body.colors.get(WidgetState::Normal).text = t.text;

            // ---- StatusBar ----
            // Bottom strip: bg background slightly sunk versus content, divider on the top edge, muted text.
            // Status is secondary and must not compete with content.
            t.statusBar.background = t.bg;
            t.statusBar.borderColor = t.border;
            t.statusBar.borderWidth = 0.0f;
            t.statusBar.radius = 0.0f;
            t.statusBar.padding = 6.0f;
            t.statusBar.dividerColor = t.border;            // The line along the top edge
            t.statusBar.dividerWidth = 1.0f;
            t.statusBar.title.font.pixelSize = t.fontS;
            t.statusBar.title.font.weight = 400;
            t.statusBar.title.colors.get(WidgetState::Normal).text = t.muted;
            t.statusBar.title.hAlign = TextHAlign::Left;
            t.statusBar.title.vAlign = TextVAlign::Middle;
            t.statusBar.body.font.pixelSize = t.fontS;
            t.statusBar.body.colors.get(WidgetState::Normal).text = t.muted;
            t.statusBar.body.hAlign = TextHAlign::Left;
            t.statusBar.body.vAlign = TextVAlign::Middle;

            // ---- NumberBox ----
            // The input area reuses the input section (input box plus two step buttons), so the number box matches the input box by construction.
            // Assign t.numberBox.box and t.numberBox.text from t.input after the input section is set.
            t.numberBox.box = t.input.box;
            t.numberBox.text = t.input.text;
            t.numberBox.stepButton = t.input.box;
            t.numberBox.stepButton.colors.get(WidgetState::Normal).background =
                Color4f{ 0.0f, 0.0f, 0.0f, 0.0f };          // Button transparent at rest (appears only on hover)
            t.numberBox.stepButton.colors.get(WidgetState::Hover).background = t.bg;
            t.numberBox.stepButton.colors.get(WidgetState::Pressed).background = t.border;
            t.numberBox.stepButton.border.width[Border::Top] =
                t.numberBox.stepButton.border.width[Border::Right] =
                t.numberBox.stepButton.border.width[Border::Bottom] =
                t.numberBox.stepButton.border.width[Border::Left] = 0.0f;
            t.numberBox.stepGlyph.font.pixelSize = t.fontM;
            t.numberBox.stepGlyph.font.weight = 400;
            t.numberBox.stepGlyph.hAlign = TextHAlign::Center;
            t.numberBox.stepGlyph.vAlign = TextVAlign::Middle;
            t.numberBox.stepColor = t.muted;
            t.numberBox.stepHoverColor = t.primary;          // Arrow turns primary on hover ("pressable")
            t.numberBox.stepPressedColor = t.primaryPress;
            t.numberBox.buttonWidth = 22.0f;

            // ItemStrip: shared breadcrumb / pagination / step strip.
            t.itemStrip.item.font.pixelSize = t.fontM;
            t.itemStrip.item.font.weight = 400;
            t.itemStrip.item.colors.get(WidgetState::Normal).text = t.text;
            t.itemStrip.item.colors.get(WidgetState::Disabled).text = t.muted;
            t.itemStrip.item.hAlign = TextHAlign::Center;
            t.itemStrip.item.vAlign = TextVAlign::Middle;

            t.itemStrip.itemActive.font.pixelSize = t.fontM;
            t.itemStrip.itemActive.font.weight = 600;        // Current item bolded (double emphasis with color)
            //  Current-item text = primary. This section serves three widgets,
            //  and two of them (breadcrumb / step strip titles) paint their
            //  text on the normal background, where primary is correct.
            //  The one exception is the widget whose text sits on a solid
            //  primary block: the current-page number of Pagination must
            //  invert to onPrimary in its own ApplyTheme (see
            //  ZePagination::activeInk_). Do not change this to onPrimary
            //  here: that would turn the step strip's title into white on
            //  white (a real regression observed 2026-10-27).
            t.itemStrip.itemActive.colors.get(WidgetState::Normal).text = t.primary;
            t.itemStrip.itemActive.colors.get(WidgetState::Disabled).text = t.disabled;
            t.itemStrip.itemActive.hAlign = TextHAlign::Center;
            t.itemStrip.itemActive.vAlign = TextVAlign::Middle;

            t.itemStrip.gap = 6.0f;
            t.itemStrip.itemPaddingX = 10.0f;
            t.itemStrip.itemHeight = 28.0f;
            t.itemStrip.radius = t.radiusS;

            // Hover background = translucent primary (same trick as list / tree hover rows: no new hue)
            t.itemStrip.itemHoverColor = t.primary;
            // 0.08 was too faint to register as hover feedback (mean rect diff 0.97 < 1.5 on Breadcrumb);
            // 0.16 keeps it translucent while making hover clearly visible (and passes the 1.5 threshold).
            t.itemStrip.itemHoverColor.a = 0.16f;
            // Current-item background = primary (the pagination solid block).
            // Sidebar mutes it in its own ApplyTheme; Pagination inverts text to onPrimary.
            t.itemStrip.itemActiveColor = t.primary;
            t.itemStrip.separatorColor = t.muted;
            t.itemStrip.disabledColor = t.disabled;

            // Group-header / standalone separator rows (visual-only rows of the item-strip family).
            t.itemStrip.groupHeader.font.pixelSize = t.fontS;
            t.itemStrip.groupHeader.font.weight = 600;
            for (WidgetState s : { WidgetState::Normal, WidgetState::Hover,
                                   WidgetState::Pressed, WidgetState::Focused,
                                   WidgetState::Disabled, WidgetState::Loading }) {
                t.itemStrip.groupHeader.colors.get(s).text = t.muted;
            }
            t.itemStrip.groupHeader.colors.get(WidgetState::Disabled).text = t.disabled;
            t.itemStrip.groupHeader.hAlign = TextHAlign::Left;
            t.itemStrip.groupHeader.vAlign = TextVAlign::Middle;
            t.itemStrip.groupHeaderHeight = 24.0f;
            t.itemStrip.groupHeaderPaddingX = 12.0f;
            t.itemStrip.groupHeaderDividerColor = t.border;
            t.itemStrip.groupHeaderDividerWidth = 1.0f;
            t.itemStrip.separatorRowThickness = 1.0f;
            t.itemStrip.separatorRowMargin = 4.0f;
            t.itemStrip.separatorRowColor = t.border;

            // Standalone navigation item: selected uses the Focused slot, hover / press use their own slots.
            const Color4f navTransparent{ 0.0f, 0.0f, 0.0f, 0.0f };
            t.navItem.box.colors.get(WidgetState::Normal).background = navTransparent;
            t.navItem.box.colors.get(WidgetState::Hover).background = t.primary;
            t.navItem.box.colors.get(WidgetState::Hover).background.a = 0.08f;
            t.navItem.box.colors.get(WidgetState::Pressed).background = t.primary;
            t.navItem.box.colors.get(WidgetState::Pressed).background.a = 0.16f;
            t.navItem.box.colors.get(WidgetState::Focused).background = t.primary;
            t.navItem.box.colors.get(WidgetState::Focused).background.a = 0.14f;
            t.navItem.box.colors.get(WidgetState::Disabled).background = navTransparent;
            t.navItem.box.colors.get(WidgetState::Loading).background = navTransparent;
            for (WidgetState s : { WidgetState::Normal, WidgetState::Hover, WidgetState::Pressed,
                                   WidgetState::Focused, WidgetState::Disabled, WidgetState::Loading }) {
                t.navItem.box.colors.get(s).border = navTransparent;
            }
            t.navItem.box.border.width[Border::Top] =
                t.navItem.box.border.width[Border::Right] =
                t.navItem.box.border.width[Border::Bottom] =
                t.navItem.box.border.width[Border::Left] = 0.0f;
            t.navItem.box.radiusMode = RadiusMode::Small;
            t.navItem.box.padding = { 12.0f, 6.0f, 12.0f, 6.0f };
            t.navItem.text.font.pixelSize = t.fontM;
            t.navItem.text.font.weight = 500;
            t.navItem.text.colors.get(WidgetState::Normal).text = t.text;
            t.navItem.text.colors.get(WidgetState::Hover).text = t.text;
            t.navItem.text.colors.get(WidgetState::Pressed).text = t.primary;
            t.navItem.text.colors.get(WidgetState::Focused).text = t.primary;
            t.navItem.text.colors.get(WidgetState::Disabled).text = t.muted;
            t.navItem.text.colors.get(WidgetState::Loading).text = t.muted;
            t.navItem.text.hAlign = TextHAlign::Left;
            t.navItem.text.vAlign = TextVAlign::Middle;
            t.navItem.indicatorWidth = 3.0f;
            t.navItem.indicatorHeight = 0.62f;
            t.navItem.indicatorColor = t.itemStrip.itemActiveColor;

            // ---- Collapse ----
            // The whole panel gets a card-like frame (surface + border); the header has three states.
            t.collapse.panel.colors.get(WidgetState::Normal).background = t.surface;
            t.collapse.panel.colors.get(WidgetState::Normal).border = t.border;
            t.collapse.panel.border.width[Border::Top] =
                t.collapse.panel.border.width[Border::Right] =
                t.collapse.panel.border.width[Border::Bottom] =
                t.collapse.panel.border.width[Border::Left] = 1.0f;
            t.collapse.panel.radiusMode = RadiusMode::Normal;
            t.collapse.panel.padding = { 0.0f, 0.0f, 0.0f, 0.0f };   // Padding managed by each part

            t.collapse.head.font.pixelSize = t.fontM;
            t.collapse.head.font.weight = 500;
            t.collapse.head.colors.get(WidgetState::Normal).text = t.text;
            t.collapse.head.colors.get(WidgetState::Disabled).text = t.muted;
            t.collapse.head.hAlign = TextHAlign::Left;
            t.collapse.head.vAlign = TextVAlign::Middle;

            t.collapse.headActive.font.pixelSize = t.fontM;
            t.collapse.headActive.font.weight = 600;
            t.collapse.headActive.colors.get(WidgetState::Normal).text = t.primary;
            t.collapse.headActive.colors.get(WidgetState::Disabled).text = t.muted;
            t.collapse.headActive.hAlign = TextHAlign::Left;
            t.collapse.headActive.vAlign = TextVAlign::Middle;

            t.collapse.headDisabled.font.pixelSize = t.fontM;
            t.collapse.headDisabled.font.weight = 400;
            t.collapse.headDisabled.colors.get(WidgetState::Normal).text = t.disabled;
            t.collapse.headDisabled.hAlign = TextHAlign::Left;
            t.collapse.headDisabled.vAlign = TextVAlign::Middle;

            t.collapse.headHeight = t.ctrlHM;              // 36
            t.collapse.itemGap = 0.0f;                     // Items separated by dividers, not gaps
            t.collapse.contentPadding = t.spaceM;          // 16
            t.collapse.indicatorSize = 5.0f;
            t.collapse.indicatorThickness = 1.6f;
            t.collapse.headColor = Color4f{ 0.0f, 0.0f, 0.0f, 0.0f };   // Transparent at rest (shows the panel background)
            t.collapse.headHoverColor = t.bg;                            // Light background on hover
            t.collapse.headActiveColor = t.bg;                           // Light background when expanded
            t.collapse.dividerColor = t.border;
            t.collapse.indicatorColor = t.muted;                         // Arrow quieter than the title
            t.collapse.radius = t.radiusM;

            // ---- DatePicker ----
            // Collapsed state reuses the input section directly (picker looks like an input box, same as NumberBox).
            t.datePicker.box = t.input.box;
            t.datePicker.text = t.input.text;
            // Popup = floating layer: surface background + border + explicit shadow (same family as combo.popup).
            t.datePicker.panel.colors.get(WidgetState::Normal).background = t.surface;
            t.datePicker.panel.colors.get(WidgetState::Normal).border = t.border;
            t.datePicker.panel.border.width[Border::Top] =
                t.datePicker.panel.border.width[Border::Right] =
                t.datePicker.panel.border.width[Border::Bottom] =
                t.datePicker.panel.border.width[Border::Left] = 1.0f;
            t.datePicker.panel.radiusMode = RadiusMode::Normal;
            t.datePicker.panel.padding = { 8.0f, 8.0f, 8.0f, 8.0f };
            t.datePicker.panel.shadow.enabled = true;
            t.datePicker.panel.shadow.color = t.shadow.withAlpha(0.22f);
            t.datePicker.panel.shadow.offsetY = 6.0f;
            t.datePicker.panel.shadow.spread = 2.0f;

            t.datePicker.head.font.pixelSize = t.fontM;
            t.datePicker.head.font.weight = 600;
            t.datePicker.head.colors.get(WidgetState::Normal).text = t.text;
            t.datePicker.head.colors.get(WidgetState::Disabled).text = t.muted;
            t.datePicker.head.hAlign = TextHAlign::Center;
            t.datePicker.head.vAlign = TextVAlign::Middle;

            t.datePicker.weekday.font.pixelSize = t.fontS;
            t.datePicker.weekday.font.weight = 400;
            t.datePicker.weekday.colors.get(WidgetState::Normal).text = t.muted;
            t.datePicker.weekday.hAlign = TextHAlign::Center;
            t.datePicker.weekday.vAlign = TextVAlign::Middle;

            t.datePicker.day.font.pixelSize = t.fontM;
            t.datePicker.day.font.weight = 400;
            t.datePicker.day.colors.get(WidgetState::Normal).text = t.text;
            t.datePicker.day.colors.get(WidgetState::Disabled).text = t.disabled;
            t.datePicker.day.hAlign = TextHAlign::Center;
            t.datePicker.day.vAlign = TextVAlign::Middle;

            // Time numbers and popup button text: one size smaller than day numbers, centered
            t.datePicker.value.font.pixelSize = t.fontS;
            t.datePicker.value.font.weight = 400;
            t.datePicker.value.colors.get(WidgetState::Normal).text = t.text;
            t.datePicker.value.colors.get(WidgetState::Disabled).text = t.disabled;
            t.datePicker.value.hAlign = TextHAlign::Center;
            t.datePicker.value.vAlign = TextVAlign::Middle;

            t.datePicker.dayCellHeight = 30.0f;
            t.datePicker.dayCellWidth = 34.0f;
            t.datePicker.headerHeight = 34.0f;
            t.datePicker.gap = 4.0f;
            t.datePicker.weekHeaderColor = t.bg;
            t.datePicker.dayHoverColor = t.primary;
            t.datePicker.dayHoverColor.a = 0.10f;
            t.datePicker.daySelectedColor = t.primary;          // Selected day = solid primary
            t.datePicker.dayTodayColor = t.primary;             // "Today" gets a primary outline / text
            t.datePicker.dayMutedColor = t.disabled;            // Other month
            t.datePicker.arrowColor = t.muted;
            t.datePicker.arrowHoverColor = t.primary;

            // ---- ColorPicker ----
            t.colorPicker.box = t.input.box;
            t.colorPicker.text = t.input.text;
            t.colorPicker.panel.colors.get(WidgetState::Normal).background = t.surface;
            t.colorPicker.panel.colors.get(WidgetState::Normal).border = t.border;
            t.colorPicker.panel.border.width[Border::Top] =
                t.colorPicker.panel.border.width[Border::Right] =
                t.colorPicker.panel.border.width[Border::Bottom] =
                t.colorPicker.panel.border.width[Border::Left] = 1.0f;
            t.colorPicker.panel.radiusMode = RadiusMode::Normal;
            t.colorPicker.panel.shadow.enabled = true;
            t.colorPicker.panel.shadow.color = t.shadow.withAlpha(0.22f);
            t.colorPicker.panel.shadow.offsetY = 6.0f;
            t.colorPicker.panel.shadow.spread = 2.0f;

            t.colorPicker.label.font.pixelSize = t.fontS;
            t.colorPicker.label.font.weight = 400;
            t.colorPicker.label.colors.get(WidgetState::Normal).text = t.muted;
            t.colorPicker.label.hAlign = TextHAlign::Left;
            t.colorPicker.label.vAlign = TextVAlign::Middle;

            t.colorPicker.value.font.pixelSize = t.fontS;
            t.colorPicker.value.font.weight = 400;
            t.colorPicker.value.colors.get(WidgetState::Normal).text = t.text;
            t.colorPicker.value.hAlign = TextHAlign::Right;
            t.colorPicker.value.vAlign = TextVAlign::Middle;

            t.colorPicker.gap = 8.0f;
            t.colorPicker.padding = 10.0f;
            t.colorPicker.svHeight = 130.0f;
            t.colorPicker.hueHeight = 14.0f;
            t.colorPicker.channelHeight = 22.0f;
            t.colorPicker.swatchHeight = 26.0f;
            t.colorPicker.radius = t.radiusS;
            t.colorPicker.borderColor = t.border;
            t.colorPicker.cursorColor = Color4f::White();
            t.colorPicker.cursorShadowColor = Color4f{ 0.0f, 0.0f, 0.0f, 0.6f };
            t.colorPicker.trackColor = t.border;
            t.colorPicker.thumbColor = Color4f::White();

            // 2026-10-14: theme derivation for lightweight display widgets and time picker.
            // Everything derives from tokens; no hard-coded colors.

            // ---- Divider ----
            // Divider uses the border color and never competes with content.
            t.divider.color = t.border;
            t.divider.thickness = 1.0f;
            t.divider.gap = t.spaceS;
            t.divider.label.font.pixelSize = t.fontS;
            t.divider.label.font.weight = 400;
            t.divider.label.colors.get(WidgetState::Normal).text = t.muted;
            t.divider.label.colors.get(WidgetState::Disabled).text = t.disabled;
            t.divider.label.hAlign = TextHAlign::Center;
            t.divider.label.vAlign = TextVAlign::Middle;

            // ---- Badge ----
            // Text one size smaller + bold (a badge is tiny; weight buys recognizability).
            t.badge.text.font.pixelSize = t.fontS;
            t.badge.text.font.weight = 600;
            t.badge.text.colors.get(WidgetState::Normal).text = t.onPrimary;
            t.badge.text.hAlign = TextHAlign::Center;
            t.badge.text.vAlign = TextVAlign::Middle;

            t.badge.minWidth = 18.0f;
            t.badge.height = 18.0f;
            t.badge.paddingX = 6.0f;
            t.badge.radius = 9.0f;                       // Capsule
            t.badge.dotSize = 8.0f;

            t.badge.primaryBackground = t.primary;
            t.badge.primaryText = t.onPrimary;
            t.badge.dangerBackground = t.danger;
            t.badge.dangerText = Color4f::White();
            t.badge.successBackground = t.success;
            t.badge.successText = Color4f::White();
            t.badge.warningBackground = t.warning;
            t.badge.warningText = Color4f::White();
            // Neutral badge sits on content; use the lighter border as background (darkens automatically in dark themes).
            t.badge.neutralBackground = t.border;
            t.badge.neutralText = t.text;

            // ---- Avatar ----
            t.avatar.initials.font.pixelSize = t.fontM;
            t.avatar.initials.font.weight = 600;
            t.avatar.initials.colors.get(WidgetState::Normal).text = Color4f::White();
            t.avatar.initials.hAlign = TextHAlign::Center;
            t.avatar.initials.vAlign = TextVAlign::Middle;

            t.avatar.borderWidth = 2.0f;
            t.avatar.borderColor = t.surface;            // Same color as the card background, as if "punched out" of the card
            t.avatar.fallback = t.muted;

            t.avatar.statusSize = 10.0f;
            t.avatar.statusBorderWidth = 2.0f;
            t.avatar.statusBorderColor = t.surface;
            t.avatar.statusOnline = t.success;
            t.avatar.statusOffline = t.disabled;
            t.avatar.statusBusy = t.danger;
            t.avatar.statusAway = t.warning;

            // Palette: all from existing hues (no new colors), so it reads as one design language
            t.avatar.palette[0] = t.primary;
            t.avatar.palette[1] = t.success;
            t.avatar.palette[2] = t.warning;
            t.avatar.palette[3] = t.danger;
            t.avatar.palette[4] = Color4f::FromHex(0x7C3AED);   // Purple
            t.avatar.palette[5] = Color4f::FromHex(0x0EA5E9);   // Sky blue

            // ---- Icon ----
            t.icon.color = t.text;
            t.icon.size = 16.0f;
            t.icon.stroke = 1.6f;

            // ---- Image ----
            t.image.box.colors.get(WidgetState::Normal).background = t.bg;
            t.image.box.colors.get(WidgetState::Normal).border = t.border;
            t.image.box.border.width[Border::Top] =
                t.image.box.border.width[Border::Right] =
                t.image.box.border.width[Border::Bottom] =
                t.image.box.border.width[Border::Left] = 1.0f;
            t.image.box.radiusMode = RadiusMode::Normal;
            t.image.box.padding = { 0.0f, 0.0f, 0.0f, 0.0f };
            t.image.placeholderColor = t.bg;
            t.image.placeholderGlyph = t.muted;
            t.image.placeholderBorder = t.border;

            // ---- ImagePreview (whole-window image previewer) ----
            // Scrim is near-black translucent (0.92); info bars use fixed translucent black with white text, not surface colors.
            // Bars paint over arbitrary images, so a light theme's white bar would smear over a white image (see ImagePreviewStyle).
            t.imagePreview.bar.colors.get(WidgetState::Normal).background =
                Color4f{ 0.0f, 0.0f, 0.0f, 0.62f };
            t.imagePreview.bar.colors.get(WidgetState::Normal).border = Color4f{ 0.0f, 0.0f, 0.0f, 0.0f };
            t.imagePreview.bar.border = Border{};
            t.imagePreview.bar.radiusMode = RadiusMode::None;
            t.imagePreview.bar.padding = { 0.0f, 0.0f, 0.0f, 0.0f };
            t.imagePreview.bar.shadow.enabled = false;

            t.imagePreview.title.font.pixelSize = t.fontM;
            t.imagePreview.title.font.weight = FontWeight::Medium;
            t.imagePreview.title.colors.get(WidgetState::Normal).text = Color4f{ 1.0f, 1.0f, 1.0f, 0.95f };

            t.imagePreview.info.font.pixelSize = t.fontS;
            t.imagePreview.info.font.weight = FontWeight::Normal;
            t.imagePreview.info.colors.get(WidgetState::Normal).text = Color4f{ 1.0f, 1.0f, 1.0f, 0.70f };

            // The preview scrim is translucent by default so the host background stays discernible.
            // Use SetScrimColor for fully transparent or solid.
            t.imagePreview.scrim = Color4f{ 0.0f, 0.0f, 0.0f, 0.55f };
            t.imagePreview.controlGlyph = Color4f{ 1.0f, 1.0f, 1.0f, 0.88f };
            t.imagePreview.controlHoverBg = Color4f{ 1.0f, 1.0f, 1.0f, 0.16f };
            t.imagePreview.topBarHeight = 44.0f;
            t.imagePreview.bottomBarHeight = 30.0f;

            // ---- CanvasView ----
            // Only visible before the sub-window exists and while the canvas is hidden: background-matching color plus a thin border.
            // Real content belongs to the external renderer, out of the theme's reach.
            t.canvas.background = t.bg;
            t.canvas.borderColor = t.border;
            t.canvas.borderWidth = 1.0f;

            // ---- GroupPanel ----
            t.groupPanel.background = t.surface;         // Must be opaque: the title "sits on the line" by masking a gap
            t.groupPanel.borderColor = t.border;
            t.groupPanel.borderWidth = 1.0f;
            t.groupPanel.radius = t.radiusM;
            t.groupPanel.padding = 12.0f;
            t.groupPanel.titleHeight = 22.0f;
            t.groupPanel.titlePaddingX = 6.0f;
            t.groupPanel.title.font.pixelSize = t.fontM;
            t.groupPanel.title.font.weight = 600;
            t.groupPanel.title.colors.get(WidgetState::Normal).text = t.text;
            t.groupPanel.title.colors.get(WidgetState::Disabled).text = t.muted;
            t.groupPanel.title.hAlign = TextHAlign::Left;
            t.groupPanel.title.vAlign = TextVAlign::Middle;

            // ---- TimePicker ----
            t.timePicker.box = t.input.box;
            t.timePicker.text = t.input.text;
            // Popup = floating layer: surface background + border + explicit shadow (same family as combo.popup).
            t.timePicker.panel.colors.get(WidgetState::Normal).background = t.surface;
            t.timePicker.panel.colors.get(WidgetState::Normal).border = t.border;
            t.timePicker.panel.border.width[Border::Top] =
                t.timePicker.panel.border.width[Border::Right] =
                t.timePicker.panel.border.width[Border::Bottom] =
                t.timePicker.panel.border.width[Border::Left] = 1.0f;
            t.timePicker.panel.radiusMode = RadiusMode::Normal;
            t.timePicker.panel.padding = { 6.0f, 6.0f, 6.0f, 6.0f };
            t.timePicker.panel.shadow.enabled = true;
            t.timePicker.panel.shadow.color = t.shadow.withAlpha(0.22f);
            t.timePicker.panel.shadow.offsetY = 6.0f;
            t.timePicker.panel.shadow.spread = 2.0f;

            t.timePicker.head.font.pixelSize = t.fontS;
            t.timePicker.head.font.weight = 400;
            t.timePicker.head.colors.get(WidgetState::Normal).text = t.muted;
            t.timePicker.head.hAlign = TextHAlign::Center;
            t.timePicker.head.vAlign = TextVAlign::Middle;

            t.timePicker.value.font.pixelSize = t.fontM;
            t.timePicker.value.font.weight = 400;
            t.timePicker.value.colors.get(WidgetState::Normal).text = t.text;
            t.timePicker.value.colors.get(WidgetState::Disabled).text = t.disabled;
            t.timePicker.value.hAlign = TextHAlign::Center;
            t.timePicker.value.vAlign = TextVAlign::Middle;

            t.timePicker.action.font.pixelSize = t.fontS;
            t.timePicker.action.font.weight = 500;
            t.timePicker.action.colors.get(WidgetState::Normal).text = t.primary;
            t.timePicker.action.hAlign = TextHAlign::Center;
            t.timePicker.action.vAlign = TextVAlign::Middle;

            t.timePicker.itemHeight = 26.0f;
            t.timePicker.columnWidth = 46.0f;
            t.timePicker.headerHeight = 22.0f;
            t.timePicker.footerHeight = 28.0f;
            t.timePicker.gap = 4.0f;
            t.timePicker.radius = t.radiusS;
            t.timePicker.itemHoverColor = t.primary;
            t.timePicker.itemHoverColor.a = 0.10f;
            t.timePicker.itemSelectedColor = t.primary;
            t.timePicker.selectedTextColor = t.onPrimary;
            t.timePicker.arrowColor = t.muted;
            t.timePicker.dividerColor = t.border;

            // 2026-10-14 (second batch): rating / switch / watermark / loading
            // All colors derive from tokens; no hard-coded colors.

            // ---- Rating ----
            // Selected stars use warning (amber), the conventional color for "rating" in UI.
            // Unselected stars use border color darkened one step.
            t.rating.activeColor = t.warning;
            // Unselected stars: muted token at 85% alpha. Previously border@55% (contrast 1.09 on light bg),
            // which failed low-contrast-ink (min < 1.6 and >5% of ink); muted@85% gives 3.44 light / 5.55 dark
            // (75% gave 2.87, below 3.0 on the 3-star pressed state).
            t.rating.inactiveColor = t.muted;
            t.rating.inactiveColor.a = 0.85f;
            // Hover preview: primary at 85% alpha (previously 65% -> blended contrast 2.70 on light bg,
            // below the 3.0 legibility threshold; 85% gives 3.81 light / 3.99 dark while staying distinct from amber).
            t.rating.hoverColor = t.primary;
            t.rating.hoverColor.a = 0.85f;
            t.rating.starSize = 22.0f;
            t.rating.gap = 2.0f;
            t.rating.hoverScale = 1.06f;

            // ---- Switch ----
            t.toggleSwitch.onColor = t.primary;
            t.toggleSwitch.offColor = t.border;
            t.toggleSwitch.onDisabledColor = t.primary;
            t.toggleSwitch.onDisabledColor.a = 0.38f;
            t.toggleSwitch.offDisabledColor = t.border;
            t.toggleSwitch.offDisabledColor.a = 0.55f;
            t.toggleSwitch.knobColor = Color4f::White();
            t.toggleSwitch.knobDisabledColor = Color4f::White();
            t.toggleSwitch.knobDisabledColor.a = 0.75f;
            t.toggleSwitch.trackWidth = 44.0f;
            t.toggleSwitch.trackHeight = 24.0f;
            t.toggleSwitch.knobInset = 2.0f;
            t.toggleSwitch.textGap = 8.0f;
            t.toggleSwitch.text.font.pixelSize = t.fontM;
            t.toggleSwitch.text.font.weight = 400;
            for (WidgetState s : { WidgetState::Normal, WidgetState::Focused }) {
                t.toggleSwitch.text.colors.get(s).text = t.text;
            }
            t.toggleSwitch.text.colors.get(WidgetState::Hover).text = t.primary;
            t.toggleSwitch.text.colors.get(WidgetState::Pressed).text = t.primary;
            t.toggleSwitch.text.colors.get(WidgetState::Disabled).text = t.disabled;
            t.toggleSwitch.text.colors.get(WidgetState::Loading).text = t.disabled;
            t.toggleSwitch.text.hAlign = TextHAlign::Left;
            t.toggleSwitch.text.vAlign = TextVAlign::Middle;

            // ---- Watermark ----
            // Muted color + low alpha keeps it visible without stealing attention;
            // alpha is the intensity, so lower color.a to go fainter.
            t.watermark.text.font.pixelSize = t.fontL;
            t.watermark.text.font.weight = 600;
            t.watermark.text.colors.get(WidgetState::Normal).text = t.muted;
            t.watermark.text.hAlign = TextHAlign::Left;
            t.watermark.text.vAlign = TextVAlign::Middle;
            t.watermark.color = t.muted;
            t.watermark.color.a = 0.12f;
            t.watermark.imageTint = Color4f::White();
            t.watermark.imageTint.a = 0.12f;
            t.watermark.gapX = 96.0f;
            t.watermark.gapY = 64.0f;
            t.watermark.offsetX = 0.0f;
            t.watermark.offsetY = 0.0f;

            // ---- Loading ----
            t.loading.color = t.primary;
            t.loading.trackColor = t.border;
            t.loading.trackColor.a = 0.45f;
            t.loading.size = 28.0f;
            t.loading.thickness = 3.0f;
            t.loading.textGap = t.spaceS;
            t.loading.itemCount = 8;
            t.loading.speedMs = 900;
            t.loading.text.font.pixelSize = t.fontM;
            t.loading.text.font.weight = 400;
            t.loading.text.colors.get(WidgetState::Normal).text = t.muted;
            t.loading.text.colors.get(WidgetState::Disabled).text = t.disabled;
            t.loading.text.hAlign = TextHAlign::Left;
            t.loading.text.vAlign = TextVAlign::Middle;

            // ---- FileDropZone ----
            // Rest uses a dashed border; drag-over switches to solid + primary to signal "release now to place".
            // Requires BorderStyle::Dashed support in the render layer.
            t.fileDropZone.box.colors.get(WidgetState::Normal).background = t.bg;
            // Dashes must stay visible to signal "place here": use muted translucent instead of border, which is nearly invisible as dash segments.
            t.fileDropZone.box.colors.get(WidgetState::Normal).border = t.muted;
            t.fileDropZone.box.colors.get(WidgetState::Normal).border.a = 0.45f;
            for (int i = 0; i < 4; ++i) t.fileDropZone.box.border.width[i] = 1.5f;
            // Warning: must use Solid, not Dashed. Dashed goes through FrameCollector::AddDashedRect, which in a dependent
            // child window corrupts subsequent text rendering and the border fails to appear; top-level windows are fine.
            // Until that AddDashedRect + child-window issue is fixed, use a 1.5px solid line at muted@45%.
            t.fileDropZone.box.border.style = BorderStyle::Solid;
            t.fileDropZone.box.radiusMode = RadiusMode::Normal;
            t.fileDropZone.box.padding.left = t.spaceL;
            t.fileDropZone.box.padding.right = t.spaceL;
            t.fileDropZone.box.padding.top = t.spaceM;
            t.fileDropZone.box.padding.bottom = t.spaceM;

            // Text inherits the label section and overrides a few fields;
            // font file, weight and line height must match Label exactly.
            // An empty font.file leaves the widget without a glyph set, so it fails to draw text and later text drops characters.
            t.fileDropZone.text = t.label.text;
            t.fileDropZone.text.font.pixelSize = t.fontM;
            // Warning: weight must be 400 or 700. Weight 500 has a bad font resource entry whose glyph set returns wrong metrics,
            // causing wrong text advances and a PaintCache recording failure that makes even the paintBox dashed box disappear.
            // For emphasis use SetBold(true) (= 700).
            t.fileDropZone.text.font.weight = 400;
            t.fileDropZone.text.colors.get(WidgetState::Normal).text = t.muted;
            t.fileDropZone.text.colors.get(WidgetState::Disabled).text = t.disabled;
            t.fileDropZone.text.hAlign = TextHAlign::Center;
            t.fileDropZone.text.vAlign = TextVAlign::Middle;

            t.fileDropZone.subText = t.label.text;   // Same as above: the font must share Label's origin
            t.fileDropZone.subText.font.pixelSize = t.fontS;
            t.fileDropZone.subText.font.weight = 400;
            t.fileDropZone.subText.colors.get(WidgetState::Normal).text = t.muted;
            t.fileDropZone.subText.colors.get(WidgetState::Normal).text.a = 0.8f;
            t.fileDropZone.subText.hAlign = TextHAlign::Center;
            t.fileDropZone.subText.vAlign = TextVAlign::Middle;

            t.fileDropZone.activeBox = t.fileDropZone.box;
            t.fileDropZone.activeBox.border.style = BorderStyle::Solid;
            t.fileDropZone.activeText = Color4f::White();
            t.fileDropZone.activeBack = t.primary;
            t.fileDropZone.activeBorder = t.primaryPress;
            // White text on the active background must stay readable (>= 4.5:1).
            // Dark themes use a brighter primary, so step the background deeper when needed.
            if (WcagContrast(t.fileDropZone.activeText, t.fileDropZone.activeBack) < 4.5f) {
                const Color4f base = t.fileDropZone.activeBack;
                const Color4f black{ 0.0f, 0.0f, 0.0f, 1.0f };
                for (int i = 1; i <= 16; ++i) {
                    const Color4f c = base.mix(black, static_cast<float>(i) / 16.0f);
                    if (WcagContrast(t.fileDropZone.activeText, c) >= 4.5f) {
                        t.fileDropZone.activeBack = c;
                        break;
                    }
                }
            }
            if (WcagLuminance(t.fileDropZone.activeBorder) >= WcagLuminance(t.fileDropZone.activeBack))
                t.fileDropZone.activeBorder = t.fileDropZone.activeBack.mix(
                    Color4f{ 0.0f, 0.0f, 0.0f, 1.0f }, 0.25f);
            t.fileDropZone.activeBox.colors.get(WidgetState::Normal).border = t.fileDropZone.activeBorder;
            for (int i = 0; i < 4; ++i) t.fileDropZone.activeBox.border.width[i] = 2.0f;
            t.fileDropZone.activeBox.colors.get(WidgetState::Normal).background = t.fileDropZone.activeBack;

            // CodeEditor: box/font inherit the input section since both are typed-in boxes;
            // only alignment is pinned to top-left (code is not single-line).

            t.code.box  = t.input.box;
            t.code.text = t.input.text;
            t.code.text.hAlign = TextHAlign::Left;
            t.code.text.vAlign = TextVAlign::Top;

            // The background is what the code area actually paints (the input section's rest background = surface).
            // The seven token colors all derive from it: light backgrounds keep the originals, dark backgrounds push them brighter automatically.
            // This is the root cure for "black code text on dark themes": no hand-made palette per theme, and no missed token class.
            const Color4f codeBg =
                t.code.box.colors.get(WidgetState::Normal).background;

            // Body / identifiers use the theme's text color;
            // identifiers have no separate color, so changing it recolors most code at once.
            t.code.tokenDefault    = t.text;
            t.code.tokenIdentifier = t.text;
            // Comments one step weaker (no competing with content), but still readable: threshold lowered to 0.32
            t.code.tokenComment = ReadableOn(t.muted, codeBg, 0.32f);
            // Semantic colors (purple / green / orange / blue) keep their hue, brightness pushed per background
            t.code.tokenKeyword      = ReadableOn(Color4f::FromHex(0x7C3AED), codeBg);
            t.code.tokenString       = ReadableOn(Color4f::FromHex(0x16A34A), codeBg);
            t.code.tokenNumber       = ReadableOn(Color4f::FromHex(0xEA580C), codeBg);
            t.code.tokenPreprocessor = ReadableOn(Color4f::FromHex(0x2563EB), codeBg);

            // Line-number gutter: one step lower than the code surface (bg), numbers readable on it.
            t.code.gutterBackground = t.bg;
            t.code.lineNumber = ReadableOn(t.muted, t.code.gutterBackground, 0.32f);

            // Derive any private fields of ButtonStyle / CardStyle / LabelStyle / InputStyle here as well.
        }

        // Light theme (currently the only built-in light theme).
        // Returns a shared immutable instance: a Theme is ~50 KB and Derive() is not free,
        // while every widget constructor calls ApplyTheme(Themes::Light()). Building a fresh
        // Theme per widget dominated widget creation cost. Callers that need a mutable copy
        // still get one with `Theme t = Themes::Light();` (copy-initialization from the ref).
        inline const Theme& Light() {
            static const Theme t = [] {
                Theme c;
                c.name = "light";
                Derive(c);
                return c;
            }();
            return t;
        }

        // Dark theme: overrides only color tokens; Derive() re-derives all component styles from them.
        // Palette: dark blue-gray background, accents one step brighter than the light theme.
        // Chosen automatically by Window when following system dark mode.
        // Shared immutable instance for the same reason as Light().
        inline const Theme& Dark() {
            static const Theme t = [] {
                Theme t;
                t.name = "dark";

            // ---- Color tokens ----
            t.bg = Color4f::FromHex(0x0B1220);   // Canvas background (Window uses it for glClearColor)
            t.surface = Color4f::FromHex(0x151E2E);   // Card / popup background
            t.border = Color4f::FromHex(0x2A3650);
            t.text = Color4f::FromHex(0xE6EDF7);
            t.muted = Color4f::FromHex(0x94A3B8);
            t.disabled = Color4f::FromHex(0x475569);

            // Accents must be brighter on dark backgrounds, or the blue smears into the background.
            t.primary = Color4f::FromHex(0x3B82F6);
            t.primaryHover = Color4f::FromHex(0x2563EB);
            t.primaryPress = Color4f::FromHex(0x1D4ED8);
            t.onPrimary = Color4f::White();

            t.danger = Color4f::FromHex(0xF87171);
            t.success = Color4f::FromHex(0x4ADE80);
            t.warning = Color4f::FromHex(0xFBBF24);

            // Size / font tokens match the light theme (dark mode does not mean "smaller")
            Derive(t);
            return t;
            }();
            return t;
        }

        // Pick a built-in theme by darkness (Window uses this when following the system).
        inline Theme ForDarkMode(bool dark) {
            return dark ? Dark() : Light();
        }

        // Flip a theme to the target polarity (light <-> dark) while keeping its color scheme.
        // Idempotent: returns base unchanged if already at target polarity; Window recomputes from the app theme each event.
        // minDelta: minimum luminance difference between accents and background (see ReadableOn).
        inline Theme Recolor(const Theme& base, bool dark, float minDelta = 0.38f) {
            const bool baseDark = Luminance(base.bg) < 0.5f;
            if (baseDark == dark) return base;      // Already at the target polarity — leave it alone

            Theme t = base;
            const Theme ref = dark ? Dark() : Light();

            // Neutral tokens: borrow the dark/light background set directly.
            t.bg       = ref.bg;
            t.surface  = ref.surface;
            t.border   = ref.border;
            t.text     = ref.text;
            t.muted    = ref.muted;
            t.disabled = ref.disabled;
            t.shadow   = ref.shadow;

            // Accents: keep hue, push to readable on the new background.
            t.primary      = ReadableOn(t.primary,      t.bg, minDelta);
            t.primaryHover = ReadableOn(t.primaryHover, t.bg, minDelta);
            t.primaryPress = ReadableOn(t.primaryPress, t.bg, minDelta);
            t.danger       = ReadableOn(t.danger,       t.bg, minDelta);
            t.success      = ReadableOn(t.success,      t.bg, minDelta);
            t.warning      = ReadableOn(t.warning,      t.bg, minDelta);
            t.onPrimary    = (Luminance(t.primary) > 0.55f)
                           ? Color4f::FromHex(0x0B1220) : Color4f::White();

            // The name gets a polarity suffix, so logs / traces show "this is the flipped ocean"
            if (!t.name.empty()) t.name += (dark ? "-dark" : "-light");

            Derive(t);   // All component styles re-derived from tokens
            return t;
        }

        // Get the light/dark version of a given theme (for apps that pick their own palette and follow the system).
        // base: the theme the app picked (the copy Window::SetTheme kept); dark: target polarity.
        // Returns the dark/light version of `base` (returned as is if already at the target polarity). See Recolor.
        inline Theme ForDarkMode(const Theme& base, bool dark) {
            return Recolor(base, dark);
        }

        // ---- System theme ---------------------------------------------------

        // Reads the OS/desktop built-in appearance (light/dark polarity, accent
        // color, neutral palette, and the system default font when the platform
        // exposes one) and builds a fully derived Theme from it.
        // Returns std::nullopt when no system theme could be read; callers must
        // fall back to Zekit's own Light()/Dark().
        //
        // Precedence: Window uses this only while the application has not called
        // SetTheme/SetThemeByName. An explicit app theme always wins and is never
        // replaced by a system-theme refresh. Global per-type overrides
        // (ZeGlobalStyle.h) fold on top of whichever base wins, so downstream
        // style<T> customizations survive system-theme changes too.
        std::optional<Theme> System();

        // Same as System(), but forces the requested light/dark polarity while
        // keeping the system's accent/semantic/font data. Used by manual SetDarkMode.
        std::optional<Theme> System(bool dark);

        // System default UI font (family + resolved file path).
        // Windows: NONCLIENTMETRICS.lfMessageFont + Fonts registry lookup.
        // Linux: GNOME gsettings / KDE kdeglobals / XSETTINGS, resolved by fontconfig.
        // Returns std::nullopt when unavailable (callers keep Zekit's built-in font).
        struct SystemFontInfo {
            std::string family;
            std::string file;
        };
        std::optional<SystemFontInfo> SystemFont();

        // Ocean light theme: larger radii (8/14/20), bluish shadow, sea-blue primary.
        // Widgets using RadiusMode::Small/Normal/Large follow automatically, no per-widget edits.
        inline Theme Ocean() {
            Theme t;
            t.name = "ocean";

            t.bg = Color4f::FromHex(0xF0F7FB);
            t.surface = Color4f::FromHex(0xFFFFFF);
            t.border = Color4f::FromHex(0xC9DCE8);
            t.text = Color4f::FromHex(0x12333F);
            t.muted = Color4f::FromHex(0x5B7684);
            t.disabled = Color4f::FromHex(0x92A9B5);

            t.primary = Color4f::FromHex(0x0284C7);
            t.primaryHover = Color4f::FromHex(0x0369A1);
            t.primaryPress = Color4f::FromHex(0x075985);
            t.onPrimary = Color4f::White();

            t.danger = Color4f::FromHex(0xDC2626);
            t.success = Color4f::FromHex(0x059669);
            t.warning = Color4f::FromHex(0xD97706);

            t.shadow = Color4f::FromHex(0x0C4A6E);   // Cool shadow

            t.radiusS = 8.0f; t.radiusM = 14.0f; t.radiusL = 20.0f;

            Derive(t);
            return t;
        }

        // Nord dark theme: Polar Night + Frost palette.
        // primary is light cyan (88C0D0) with dark onPrimary text (2E3440); radiusM is 10.
        inline Theme Nord() {
            Theme t;
            t.name = "nord";

            t.bg = Color4f::FromHex(0x2E3440);       // Polar Night 0
            t.surface = Color4f::FromHex(0x3B4252);  // Polar Night 1
            t.border = Color4f::FromHex(0x4C566A);   // Polar Night 2
            t.text = Color4f::FromHex(0xECEFF4);     // Snow Storm
            t.muted = Color4f::FromHex(0x9DA8B8);
            t.disabled = Color4f::FromHex(0x616E88);

            t.primary = Color4f::FromHex(0x88C0D0);  // Frost light cyan
            t.primaryHover = Color4f::FromHex(0x8FBCBB);
            t.primaryPress = Color4f::FromHex(0x81A1C1);
            t.onPrimary = Color4f::FromHex(0x2E3440);   // Dark text: primary is light, white has no contrast

            t.danger = Color4f::FromHex(0xBF616A);   // Aurora red
            t.success = Color4f::FromHex(0xA3BE8C);  // Aurora green
            t.warning = Color4f::FromHex(0xEBCB8B);  // Aurora yellow

            t.radiusS = 6.0f; t.radiusM = 10.0f; t.radiusL = 16.0f;

            Derive(t);
            return t;
        }

        // Warm paper light theme: small radii (2/6/10), ochre primary, off-white background.
        // Primary hover/press darken step by step using the same derivation as WithAccent.
        inline Theme Warm() {
            Theme t;
            t.name = "warm";

            t.bg = Color4f::FromHex(0xFDF8F1);       // Warm paper beige
            t.surface = Color4f::FromHex(0xFFFEFB);
            t.border = Color4f::FromHex(0xEBDFCE);
            t.text = Color4f::FromHex(0x33291C);
            t.muted = Color4f::FromHex(0x7D6B53);
            t.disabled = Color4f::FromHex(0xB0A189);

            t.primary = Color4f::FromHex(0xEA580C);  // Ochre orange
            t.primaryHover = Color4f::FromHex(0xC2410C);
            t.primaryPress = Color4f::FromHex(0x9A3412);
            t.onPrimary = Color4f::White();

            t.danger = Color4f::FromHex(0xB91C1C);
            t.success = Color4f::FromHex(0x4D7C0F);
            t.warning = Color4f::FromHex(0xB45309);

            t.shadow = Color4f::FromHex(0x713F12);   // Warm brown shadow

            t.radiusS = 2.0f; t.radiusM = 6.0f; t.radiusL = 10.0f;

            Derive(t);
            return t;
        }

        // Derive a whole accent family from one color (hover/press steps generated automatically).

        // Replace a theme's whole primary family; hover/press are derived automatically (darken 8% / 16%).
        // After the tokens change, Derive runs again so all dependent states follow.
        // Call before SetTheme so the derived states are applied.
        inline Theme WithAccent(Theme t, const Color4f& accent) {
            t.primary = accent;
            t.primaryHover = accent.darken(0.08f);
            t.primaryPress = accent.darken(0.16f);
            Derive(t);
            return t;
        }

        // Theme registry: get a theme by name (the backend of Window::SetThemeByName).
        // Built-ins are registered up front; user themes are added via Register().
        // The registry stores factories, not Theme instances, so themes are built only on use.

        // The registry itself (function-local static: initialized on first call, thread-safe).
        inline std::map<std::string, std::function<Theme()>>& registry() {
            static std::map<std::string, std::function<Theme()>> r = {
                {"light", [] { return Light(); }},
                {"dark",  [] { return Dark(); }},
                {"ocean", [] { return Ocean(); }},
                {"nord",  [] { return Nord(); }},
                {"warm",  [] { return Warm(); }},
            };
            return r;
        }

        // Register a custom theme factory; a duplicate name replaces the old factory.
        // The factory runs on lookup, so it must return a fully derived theme.
        inline void Register(std::string name, std::function<Theme()> factory) {
            registry()[std::move(name)] = std::move(factory);
        }

        // Returns true if a theme with this name is registered; built-ins and user registrations both count.
        inline bool Has(const std::string& name) {
            return registry().count(name) != 0;
        }

        // Names of all registered themes, in registration order: built-ins first, user ones after.
        inline std::vector<std::string> Names() {
            std::vector<std::string> out;
            out.reserve(registry().size());
            for (const auto& kv : registry()) out.push_back(kv.first);
            return out;
        }

        // Get a theme by name.
        // name: a name in the registry (see Names()). Unregistered names fall back to Light() with no failure signal;
        // use Has() or Window::SetThemeByName to detect failure.
        inline Theme Get(const std::string& name) {
            auto& r = registry();
            auto it = r.find(name);
            return it != r.end() ? it->second() : Light();
        }
    } // namespace Themes

} // namespace Kit
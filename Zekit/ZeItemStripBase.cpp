
#include "pch.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ZeItemStripBase.h"
#include "include/Zekit.h"
#include "ZeDrawUtil.h"
#include "ZeFrameCollector.h"

namespace Kit {

    namespace {
        constexpr float kDefaultItemHeight = 28.0f;
        constexpr float kDefaultPaddingX = 10.0f;
        constexpr float kDefaultGap = 6.0f;
        constexpr float kMinSeparator = 4.0f;
        constexpr float kFallbackW = 240.0f;
        constexpr float kFallbackH = 32.0f;
        constexpr float kActiveTintAlpha = 0.14f;
        constexpr float kDefaultGroupHeight = 24.0f;
        constexpr float kDefaultGroupPaddingX = 12.0f;
        constexpr float kDefaultSeparatorThickness = 1.0f;
    }

    ItemStripBase::ItemStripBase() {
        SetDirection(FlexDirection::Row);
        SetAlign(AlignItems::Center);

        ApplyTheme(Themes::Light());

        SetDefaultSize(kFallbackW, kFallbackH);
    }

    void ItemStripBase::SetOrientation(StripOrientation o) {
        if (orientation_ == o) return;
        orientation_ = o;

        SetDirection(isVertical() ? FlexDirection::Column : FlexDirection::Row);
        SetAlign(isVertical() ? AlignItems::Stretch : AlignItems::Center);

        invalidateGeometry();
        Invalidate();
        notifyLayoutInputChanged();
        requestRepaint();
        RequestWindowRedraw();
    }

    int ItemStripBase::AddItem(std::string label) {
        return AddItem(std::move(label), true);
    }

    int ItemStripBase::AddItem(std::string label, bool enabled) {
        Item it;
        it.label = std::move(label);
        it.enabled = enabled;

        Row row;
        row.kind = RowKind::Item;
        row.itemIndex = static_cast<int>(items_.size());

        items_.push_back(std::move(it));
        rows_.push_back(std::move(row));

        if (current_ < 0) current_ = 0;

        invalidateGeometry();
        Invalidate();
        notifyLayoutInputChanged();
        requestRepaint();
        return static_cast<int>(items_.size()) - 1;
    }

    void ItemStripBase::AddGroupHeader(std::string label, bool divider) {
        Row row;
        row.kind = RowKind::GroupHeader;
        row.label = std::move(label);
        row.divider = divider;
        rows_.push_back(std::move(row));

        invalidateGeometry();
        Invalidate();
        notifyLayoutInputChanged();
        requestRepaint();
    }

    void ItemStripBase::AddSeparator() {
        Row row;
        row.kind = RowKind::Separator;
        rows_.push_back(std::move(row));

        invalidateGeometry();
        Invalidate();
        notifyLayoutInputChanged();
        requestRepaint();
    }

    void ItemStripBase::SetItems(const std::vector<std::string>& labels) {
        items_.clear();
        rows_.clear();
        items_.reserve(labels.size());
        rows_.reserve(labels.size());
        for (const std::string& s : labels) {
            Item it;
            it.label = s;
            it.enabled = true;

            Row row;
            row.kind = RowKind::Item;
            row.itemIndex = static_cast<int>(items_.size());

            items_.push_back(std::move(it));
            rows_.push_back(std::move(row));
        }

        if (items_.empty())        current_ = -1;
        else if (current_ < 0)     current_ = 0;
        else if (current_ >= static_cast<int>(items_.size()))
            current_ = static_cast<int>(items_.size()) - 1;

        invalidateGeometry();
        Invalidate();
        notifyLayoutInputChanged();
        requestRepaint();
        RequestWindowRedraw();
    }

    void ItemStripBase::ClearItems() {
        items_.clear();
        rows_.clear();
        current_ = -1;
        hover_ = -1;
        pressed_ = -1;
        invalidateGeometry();
        Invalidate();
        notifyLayoutInputChanged();
        requestRepaint();
    }

    void ItemStripBase::SetItemLabel(int index, std::string label) {
        if (index < 0 || index >= static_cast<int>(items_.size())) return;
        items_[static_cast<std::size_t>(index)].label = std::move(label);
        invalidateGeometry();
        Invalidate();
        notifyLayoutInputChanged();
        requestRepaint();
        RequestWindowRedraw();
    }

    const std::string& ItemStripBase::itemLabel(int index) const {
        static const std::string kEmpty;
        if (index < 0 || index >= static_cast<int>(items_.size())) return kEmpty;
        return items_[static_cast<std::size_t>(index)].label;
    }

    bool ItemStripBase::isItemEnabled(int index) const {
        if (index < 0 || index >= static_cast<int>(items_.size())) return false;
        return items_[static_cast<std::size_t>(index)].enabled;
    }

    void ItemStripBase::SetItemEnabled(int index, bool enabled) {
        if (index < 0 || index >= static_cast<int>(items_.size())) return;
        items_[static_cast<std::size_t>(index)].enabled = enabled;
        requestRepaint();
        RequestWindowRedraw();
    }

    void ItemStripBase::SetCurrentIndex(int index) {
        // -1 表示“无选中项”；其余越界下标静默忽略。
        if (index < -1 || index >= static_cast<int>(items_.size())) return;
        if (index == current_) return;

        current_ = index;
        invalidateGeometry();
        requestRepaint();
        RequestWindowRedraw();
    }

    void ItemStripBase::selectByUser(int index) {
        if (index < 0 || index >= static_cast<int>(items_.size())) return;
        if (index == current_) return;
        if (!isItemEnabled(index)) return;

        current_ = index;
        invalidateGeometry();
        WidgetHandle<ItemStripBase> self(*this);
        OnCurrentChangedByUser(index);
        if (!self) return;
        notifyCurrentChanged(index);
        if (!self) return;
        requestRepaint();
    }

    void ItemStripBase::notifyCurrentChanged(int index) {
        WidgetHandle<ItemStripBase> self(*this);
        {
            auto cb = onChanged_;
            if (cb) cb(*this, index);
        }
        if (!self) return;
        {
            auto cb = onChangedSelf_;
            if (cb) cb(*self);
        }
    }

    void ItemStripBase::requestRepaint() {
        RequestWindowRedraw();
    }

    void ItemStripBase::ApplyTheme(const Theme& t) {
        styleTheme_ = t.itemStrip;
        invalidateGeometry();
        Invalidate();
    }

    const TextStyle& ItemStripBase::itemTextStyle(int index) const {
        if (index == current_) return styleTheme_.itemActive;
        return styleTheme_.item;
    }

    float ItemStripBase::MeasureStripText(FrameCollector* fc, std::string_view text,
        const FontDesc& font) const {
        if (text.empty()) return 0.0f;

        if (fc) return fc->MeasureText(text, font).width;

        if (Window* w = window()) return w->MeasureText(text, font).width;

        return 0.0f;
    }

    void ItemStripBase::syncStripArea() const {
        const float av = contentAvailableW();
        const float ah = contentAvailableH();
        const float ax = contentLeft();
        const float ay = contentTop();
        if (av != cachedWidth_ || ah != cachedHeight_ || ax != cachedLeft_ || ay != cachedTop_) {
            cachedWidth_ = av;
            cachedHeight_ = ah;
            cachedLeft_ = ax;
            cachedTop_ = ay;
            geomDirty_ = true;
        }
    }

    void ItemStripBase::ensureGeometry() const {
        syncStripArea();
        beforeStripGeometry();
        if (!geomDirty_) return;

        geom_.clear();
        geomItem_.clear();
        geomRow_.clear();
        geomUsed_ = 0.0f;
        geomDirty_ = false;

        if (rows_.empty()) return;

        float ax = 0.0f, ay = 0.0f, aw = 0.0f, ah = 0.0f;
        stripArea(ax, ay, aw, ah);
        if (aw <= 0.0f || ah <= 0.0f) return;

        const float sepW = std::max(0.0f, separatorWidth());
        const float itemH = (styleTheme_.itemHeight > 0.0f) ? styleTheme_.itemHeight : ah;

        geom_.reserve(rows_.size());
        geomItem_.reserve(rows_.size());
        geomRow_.reserve(rows_.size());

        if (!isVertical()) {
            const float h = std::min(itemH, ah);
            const float ty = ay + (ah - h) * 0.5f;
            const std::size_t n = rows_.size();

            std::vector<float> widths(n, 0.0f);
            std::vector<float> naturalWidths(n, 0.0f);
            float naturalItems = 0.0f;
            for (std::size_t i = 0; i < n; ++i) {
                const Row& row = rows_[i];
                if (row.kind == RowKind::Item) {
                    widths[i] = std::max(0.0f, measureStripItem(row.itemIndex));
                    // 自然宽度可能不同于实际分配宽度（例如 Steps 的等分填充），
                    // 仅按自然宽度判断内容是否真的放不下，放得下时沿用原有几何。
                    naturalWidths[i] = std::max(0.0f, measureStripItemNatural(row.itemIndex));
                }
                else if (row.kind == RowKind::GroupHeader) {
                    widths[i] = naturalWidths[i] = std::max(0.0f, measureStripGroupHeader(row.label));
                }
                else {
                    widths[i] = naturalWidths[i] = std::max(0.0f, measureStripSeparatorRow());
                }
                naturalItems += naturalWidths[i];
            }
            const float sepTotal = (n > 1) ? sepW * static_cast<float>(n - 1) : 0.0f;

            // 横向总宽超出内容区时，把可用宽度重新分配给各个 item（按 crumb 单独省略）：
            // 自然宽度放得下的短 item 保持原宽，剩余空间平均分给需要省略的长 item；
            // 每个 item 的文本仍由 paintStripItem 用共享 Ellipsize 保留头部 + 尾部省略号，
            // 保证首字不被裁掉、字形不中断，也不会画出控件右边界。
            if (n > 0 && naturalItems + sepTotal > aw) {
                const float availItems = std::max(0.0f, aw - sepTotal);
                std::vector<bool> fixed(n, false);
                float remaining = availItems;
                std::size_t unfixed = n;
                bool changed = true;
                while (changed && unfixed > 0) {
                    changed = false;
                    const float share = remaining / static_cast<float>(unfixed);
                    for (std::size_t i = 0; i < n; ++i) {
                        if (fixed[i]) continue;
                        if (widths[i] <= share) {
                            fixed[i] = true;
                            remaining = std::max(0.0f, remaining - widths[i]);
                            --unfixed;
                            changed = true;
                        }
                    }
                }
                if (unfixed > 0) {
                    const float share = (remaining > 0.0f)
                        ? remaining / static_cast<float>(unfixed) : 0.0f;
                    for (std::size_t i = 0; i < n; ++i) {
                        if (!fixed[i]) widths[i] = share;
                    }
                }
            }

            float totalW = sepTotal;
            for (std::size_t i = 0; i < n; ++i) totalW += widths[i];

            float offsetX = stripContentOffset(aw, totalW);
            if (offsetX < 0.0f) offsetX = 0.0f;

            float cx = ax + offsetX;
            for (std::size_t i = 0; i < n; ++i) {
                if (i > 0 && sepW > 0.0f) cx += sepW;

                const float iw = widths[i];

                ItemRect r;
                r.x = cx; r.y = ty; r.w = iw; r.h = h;
                geom_.push_back(r);

                const Row& row = rows_[i];
                geomItem_.push_back(row.kind == RowKind::Item ? row.itemIndex : -1);
                geomRow_.push_back(i);

                cx += iw;
            }
            geomUsed_ = totalW;
        }
        else {
            const float w = aw;
            const float rowH = std::min(itemH, ah);
            float cy = ay;
            for (std::size_t i = 0; i < rows_.size(); ++i) {
                if (i > 0 && sepW > 0.0f) cy += sepW;

                const Row& row = rows_[i];
                float ih = rowH;
                if (row.kind == RowKind::Item)
                    ih = std::max(rowH, measureStripItem(row.itemIndex));
                else if (row.kind == RowKind::GroupHeader)
                    ih = std::max(0.0f, measureStripGroupHeader(row.label));
                else
                    ih = std::max(0.0f, measureStripSeparatorRow());

                ItemRect r;
                r.x = ax; r.y = cy; r.w = w; r.h = ih;
                geom_.push_back(r);
                geomItem_.push_back(row.kind == RowKind::Item ? row.itemIndex : -1);
                geomRow_.push_back(i);

                cy += ih;
                geomUsed_ = cy - ay;
            }
        }
    }

    bool ItemStripBase::itemRect(int index, ItemRect& out) const {
        ensureGeometry();
        for (std::size_t i = 0; i < geomItem_.size(); ++i) {
            if (geomItem_[i] != index) continue;
            out = geom_[i];
            return true;
        }
        return false;
    }

    int ItemStripBase::itemAtPoint(float px, float py) const {
        ensureGeometry();
        for (std::size_t i = 0; i < geom_.size(); ++i) {
            const ItemRect& r = geom_[i];
            if (drawutil::HitRect(px, py, r.x, r.y, r.w, r.h)) {
                // Group headers and separator rows are visual-only: the hit result is -1,
                // never the logical index of a nearby item.
                return geomItem_[i];
            }
        }
        return -1;
    }

    void ItemStripBase::stripArea(float& x, float& y, float& w, float& h) const {
        x = contentLeft();
        y = contentTop();
        w = contentAvailableW();
        h = contentAvailableH();
    }

    float ItemStripBase::measuredStripWidth() const {
        ensureGeometry();
        return geomUsed_;
    }

    float ItemStripBase::measureStripItem(int index) const {
        if (index < 0 || index >= static_cast<int>(items_.size())) return 0.0f;

        const float padX = (styleTheme_.itemPaddingX > 0.0f) ? styleTheme_.itemPaddingX : kDefaultPaddingX;
        const float minW = (styleTheme_.itemHeight > 0.0f) ? styleTheme_.itemHeight : kDefaultItemHeight;

        const Item& it = items_[static_cast<std::size_t>(index)];
        const float textW = MeasureStripText(nullptr, it.label, itemTextStyle(index).font);

        if (textW <= 0.0f) return minW;

        return std::max(minW, textW + padX * 2.0f);
    }

    float ItemStripBase::measureStripItemNatural(int index) const {
        return measureStripItem(index);
    }

    float ItemStripBase::measureStripGroupHeader(const std::string& label) const {
        if (isVertical()) {
            return (styleTheme_.groupHeaderHeight > 0.0f)
                ? styleTheme_.groupHeaderHeight : kDefaultGroupHeight;
        }

        const float padX = (styleTheme_.groupHeaderPaddingX > 0.0f)
            ? styleTheme_.groupHeaderPaddingX : kDefaultGroupPaddingX;
        const float textW = MeasureStripText(nullptr, label, styleTheme_.groupHeader.font);
        return textW + padX * 2.0f;
    }

    void ItemStripBase::paintStripGroupHeader(FrameCollector& fc, const std::string& label,
        bool divider, const ItemRect& r) const {
        if (r.w <= 0.0f || r.h <= 0.0f) return;

        const TextStyle& ts = styleTheme_.groupHeader;
        const float padX = (styleTheme_.groupHeaderPaddingX > 0.0f)
            ? styleTheme_.groupHeaderPaddingX : kDefaultGroupPaddingX;
        const float textAvail = std::max(0.0f, r.w - padX * 2.0f);
        if (textAvail > 0.0f && !label.empty()) {
            const FontDesc& font = ts.font;
            std::string shown = label;
            TextMetrics tm = fc.MeasureText(shown, font);
            if (tm.width > textAvail) {
                shown = drawutil::Ellipsize(fc, label, font, textAvail);
                tm = fc.MeasureText(shown, font);
            }
            if (tm.width > 0.0f) {
                float tx = r.x + padX;
                if (ts.hAlign == TextHAlign::Center)
                    tx = r.x + (r.w - tm.width) * 0.5f;
                else if (ts.hAlign == TextHAlign::Right)
                    tx = r.x + r.w - padX - tm.width;
                const float ty = r.y + (r.h - tm.height) * 0.5f;
                fc.AddText(shown, font, tx, ty + tm.ascent,
                    ts.colors.get(WidgetState::Normal).text);
            }
        }

        if (divider && styleTheme_.groupHeaderDividerWidth > 0.0f
            && styleTheme_.groupHeaderDividerColor.a > 0.0f) {
            const float lw = styleTheme_.groupHeaderDividerWidth;
            drawutil::PaintHLine(fc, r.x, r.y + r.h - lw, r.w, lw,
                styleTheme_.groupHeaderDividerColor);
        }
    }

    float ItemStripBase::measureStripSeparatorRow() const {
        const float thickness = (styleTheme_.separatorRowThickness > 0.0f)
            ? styleTheme_.separatorRowThickness : kDefaultSeparatorThickness;
        const float margin = std::max(0.0f, styleTheme_.separatorRowMargin);
        return thickness + margin * 2.0f;
    }

    void ItemStripBase::paintStripSeparatorRow(FrameCollector& fc, const ItemRect& r) const {
        const float thickness = (styleTheme_.separatorRowThickness > 0.0f)
            ? styleTheme_.separatorRowThickness : kDefaultSeparatorThickness;
        const Color4f& color = styleTheme_.separatorRowColor;
        if (r.w <= 0.0f || r.h <= 0.0f || thickness <= 0.0f || color.a <= 0.0f) return;

        if (isVertical()) {
            const float y = r.y + (r.h - thickness) * 0.5f;
            drawutil::PaintHLine(fc, r.x, y, r.w, thickness, color);
        }
        else {
            const float x = r.x + (r.w - thickness) * 0.5f;
            drawutil::PaintVLine(fc, x, r.y, r.h, thickness, color);
        }
    }

    void ItemStripBase::paintStripItem(FrameCollector& fc, int index, const ItemRect& r) const {
        if (index < 0 || index >= static_cast<int>(items_.size())) return;
        if (r.w <= 0.0f || r.h <= 0.0f) return;

        const Item& it = items_[static_cast<std::size_t>(index)];
        const bool active = (index == current_);
        const bool widgetEnabled = isEnabled();
        const bool enabled = it.enabled && widgetEnabled;
        const bool hovered = enabled && (index == hover_);
        const bool pressed = enabled && (index == pressed_);

        Color4f bg{ 0.0f, 0.0f, 0.0f, 0.0f };
        if (active) {
            bg = styleTheme_.itemActiveColor;
            if (widgetEnabled && pressed)      bg.a = std::min(bg.a, 0.34f);
            else if (widgetEnabled && hovered) bg.a = std::min(bg.a, 0.26f);
            else if (bg.a > 0.0f)              bg.a = std::min(bg.a, kActiveTintAlpha);
        } else if (pressed && styleTheme_.itemActiveColor.a > 0.0f) {
            bg = styleTheme_.itemActiveColor;
            bg.a = std::min(bg.a, 0.28f);
        } else if (hovered) {
            bg = styleTheme_.itemHoverColor;
        }

        if (!widgetEnabled) bg = Color4f{ 0.0f, 0.0f, 0.0f, 0.0f };

        if (bg.a > 0.0f)
            drawutil::PaintRoundedRect(fc, r.x, r.y, r.w, r.h, styleTheme_.radius, bg);

        const TextStyle& ts = itemTextStyle(index);
        Color4f fg = ts.colors.get(WidgetState::Normal).text;

        if (!enabled && styleTheme_.disabledColor.a > 0.0f)
            fg = styleTheme_.disabledColor;

        // Focus indicator: underline under the current item while the strip holds keyboard focus.
        const Theme& theme = fc.GetTheme();
        if (widgetEnabled && active && showsFocusRing(theme) && FocusRingColor(theme).a > 0.0f) {
            const float fw = theme.focusRing.width;
            drawutil::PaintRoundedRect(fc, r.x + 2.0f, r.y + r.h - fw,
                std::max(0.0f, r.w - 4.0f), fw, fw * 0.5f, FocusRingColor(theme));
        }

        const FontDesc& font = ts.font;
        const float textAvail = std::max(0.0f, r.w - 6.0f);

        std::string shown = it.label;
        TextMetrics tm = fc.MeasureText(shown, font);
        if (tm.width > textAvail && textAvail > 0.0f) {
            shown = drawutil::Ellipsize(fc, it.label, font, textAvail);
            tm = fc.MeasureText(shown, font);
        }
        if (tm.width <= 0.0f) return;

        const float tx = r.x + (r.w - tm.width) * 0.5f;
        const float ty = r.y + (r.h - tm.height) * 0.5f;
        fc.AddText(shown, font, tx, ty + tm.ascent, fg);
    }

    float ItemStripBase::separatorWidth() const {
        return 0.0f;
    }

    void ItemStripBase::paintStripSeparator(FrameCollector& fc, const ItemRect& r) const {
        (void)fc;
        (void)r;
    }

    void ItemStripBase::paintStripBackground(FrameCollector& fc) const {
        (void)fc;
    }

    float ItemStripBase::hintWidth() const {
        if (prefWidth() > 0.0f) return prefWidth();

        const float padX = (styleTheme_.itemPaddingX > 0.0f) ? styleTheme_.itemPaddingX : kDefaultPaddingX;
        const float minW = (styleTheme_.itemHeight > 0.0f) ? styleTheme_.itemHeight : kDefaultItemHeight;
        const float sepW = std::max(0.0f, separatorWidth());
        const LayoutPadding& p = padding();

        if (isVertical()) {
            float widest = 0.0f;
            const float groupPadX = (styleTheme_.groupHeaderPaddingX > 0.0f)
                ? styleTheme_.groupHeaderPaddingX : kDefaultGroupPaddingX;
            for (const Row& row : rows_) {
                if (row.kind == RowKind::Item) {
                    const float textW = MeasureStripText(nullptr, items_[static_cast<std::size_t>(row.itemIndex)].label,
                        itemTextStyle(row.itemIndex).font);
                    widest = std::max(widest, (textW <= 0.0f) ? minW : textW + padX * 2.0f);
                }
                else if (row.kind == RowKind::GroupHeader) {
                    const float textW = MeasureStripText(nullptr, row.label, styleTheme_.groupHeader.font);
                    widest = std::max(widest, textW + groupPadX * 2.0f);
                }
            }
            return widest + p.left + p.right;
        }

        float total = 0.0f;
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            if (i > 0) total += sepW;
            const Row& row = rows_[i];
            if (row.kind == RowKind::Item) {
                const float textW = MeasureStripText(nullptr, items_[static_cast<std::size_t>(row.itemIndex)].label,
                    itemTextStyle(row.itemIndex).font);
                total += (textW <= 0.0f) ? minW : std::max(minW, textW + padX * 2.0f);
            }
            else if (row.kind == RowKind::GroupHeader) {
                total += measureStripGroupHeader(row.label);
            }
            else {
                total += measureStripSeparatorRow();
            }
        }
        return total + p.left + p.right;
    }

    float ItemStripBase::hintHeight() const {
        if (prefHeight() > 0.0f) return prefHeight();

        const float itemH = (styleTheme_.itemHeight > 0.0f) ? styleTheme_.itemHeight : kDefaultItemHeight;
        const LayoutPadding& p = padding();

        if (isVertical()) {
            const float sepW = std::max(0.0f, separatorWidth());
            float total = 0.0f;
            for (std::size_t i = 0; i < rows_.size(); ++i) {
                if (i > 0) total += sepW;
                const Row& row = rows_[i];
                if (row.kind == RowKind::Item)
                    total += std::max(itemH, measureStripItem(row.itemIndex));
                else if (row.kind == RowKind::GroupHeader)
                    total += measureStripGroupHeader(row.label);
                else
                    total += measureStripSeparatorRow();
            }
            return total + p.top + p.bottom;
        }

        return itemH + p.top + p.bottom;
    }

    void ItemStripBase::Paint(FrameCollector& fc) const {
        const float w = width();
        const float h = height();
        if (w <= 0.0f || h <= 0.0f) return;

        Panel::Paint(fc);

        ensureGeometry();

        // 条目与分隔符统一裁剪到内容区：即使极端窄宽/布局异常也绝不画出控件边界。
        float ax = 0.0f, ay = 0.0f, aw = 0.0f, ah = 0.0f;
        stripArea(ax, ay, aw, ah);
        const bool clip = (aw > 0.0f && ah > 0.0f);
        if (clip) fc.PushClip(ax, ay, aw, ah);

        paintStripBackground(fc);

        const float sepW = std::max(0.0f, separatorWidth());
        if (sepW > 0.0f) {
            for (std::size_t i = 1; i < geom_.size(); ++i) {
                ItemRect sr;
                if (!isVertical()) {
                    sr.x = geom_[i - 1].x + geom_[i - 1].w;
                    sr.y = ay;
                    sr.w = sepW;
                    sr.h = ah;
                }
                else {
                    sr.x = ax;
                    sr.y = geom_[i - 1].y + geom_[i - 1].h;
                    sr.w = aw;
                    sr.h = sepW;
                }
                paintStripSeparator(fc, sr);
            }
        }

        for (std::size_t i = 0; i < geom_.size(); ++i) {
            const Row& row = rows_[geomRow_[i]];
            if (row.kind == RowKind::Item)
                paintStripItem(fc, row.itemIndex, geom_[i]);
            else if (row.kind == RowKind::GroupHeader)
                paintStripGroupHeader(fc, row.label, row.divider, geom_[i]);
            else
                paintStripSeparatorRow(fc, geom_[i]);
        }

        if (clip) fc.PopClip();
    }

    bool ItemStripBase::HitTest(float px, float py) const {
        return itemAtPoint(px, py) >= 0;
    }

    bool ItemStripBase::OnMousePress(MouseEvent& e) {
        if (e.button != MouseButton::Left) return false;
        if (!isEnabled()) return false;

        const int i = itemAtPoint(e.x, e.y);
        if (i < 0 || !isItemEnabled(i)) return false;

        pressed_ = i;
        e.accept();
        return true;
    }

    bool ItemStripBase::OnMouseRelease(MouseEvent& e) {
        if (pressed_ < 0) return false;

        const int was = pressed_;
        pressed_ = -1;

        if (itemAtPoint(e.x, e.y) == was) selectByUser(was);

        e.accept();
        return true;
    }

    bool ItemStripBase::OnMouseMove(MouseEvent& e) {
        if (!isEnabled()) {
            if (hover_ == -1) return false;
            hover_ = -1;
            requestRepaint();
            return true;
        }
        const int i = itemAtPoint(e.x, e.y);
        if (i == hover_) return false;

        hover_ = i;
        requestRepaint();
        return true;
    }

    void ItemStripBase::OnMouseLeave() {
        if (hover_ == -1) return;
        hover_ = -1;
        requestRepaint();
    }

    bool ItemStripBase::OnKeyPress(KeyEvent& e) {
        if (!isEnabled()) return false;
        const int n = static_cast<int>(items_.size());
        if (n <= 0) return false;

        const Key prevKey = isVertical() ? Key::UpArrow : Key::LeftArrow;
        const Key nextKey = isVertical() ? Key::DownArrow : Key::RightArrow;

        int target = current_;
        switch (e.key) {
        case Key::LeftArrow:
        case Key::RightArrow:
        case Key::UpArrow:
        case Key::DownArrow:
            if (e.key == prevKey)      target = (current_ < 0) ? 0 : current_ - 1;
            else if (e.key == nextKey) target = (current_ < 0) ? 0 : current_ + 1;
            else return false;
            break;
        case Key::Home:       target = 0; break;
        case Key::End:        target = n - 1; break;
        default:
            return false;
        }

        const int dir = (target >= current_) ? 1 : -1;
        int found = -1;
        for (int i = std::clamp(target, 0, n - 1); i >= 0 && i < n; i += dir) {
            if (isItemEnabled(i)) { found = i; break; }
        }
        if (found < 0) { e.accept(); return true; }

        selectByUser(found);
        e.accept();
        return true;
    }

}

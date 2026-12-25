#include "pch.h"

#include <algorithm>
#include <utility>

#include "include/ZeDragDrop.h"
#include "include/ZeWidget.h"
#include "include/ZeLog.h"
#include "ZeDragDropInternal.h"
#include "ZeFrameCollector.h"

namespace Kit {

    void DragPreviewCanvasBridge::Bind(DragPreviewCanvas& canvas, FrameCollector* fc,
        float ox, float oy, float w, float h) {
        canvas.fc_ = fc;
        canvas.ox_ = ox;
        canvas.oy_ = oy;
        canvas.w_ = w;
        canvas.h_ = h;
    }

    void DragPreviewCanvas::AddRect(float x, float y, float w, float h,
        const Color4f& color, float radius) {
        if (!fc_ || w <= 0.0f || h <= 0.0f) return;
        auto* fc = static_cast<FrameCollector*>(fc_);
        fc->AddRect(ox_ + x, oy_ + y, w, h, color, radius);
    }

    void DragPreviewCanvas::AddText(const std::string& utf8, float x, float y,
        const Color4f& color, const FontDesc& font) {
        if (!fc_ || utf8.empty()) return;
        auto* fc = static_cast<FrameCollector*>(fc_);
        TextMetrics tm = fc->MeasureText(utf8, font);
        fc->AddText(utf8, font, ox_ + x, oy_ + y + tm.ascent, color);
    }

    void DragPreviewCanvas::AddText(const std::string& utf8, float x, float y,
        const Color4f& color) {
        static const FontDesc kDefaultFont{ std::string(), 14, FontWeight::Normal, false };
        AddText(utf8, x, y, color, kDefaultFont);
    }

    // -------------------------------------------------------------------
    // Widget drag source
    // -------------------------------------------------------------------

    void Widget::SetDragEnabled(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (dragEnabled_ == on) return;
        dragEnabled_ = on;
    }

    bool Widget::isDragEnabled() const {
        if (rejectIfMovedFrom(__func__)) return false;
        return dragEnabled_;
    }

    void Widget::SetDragPayload(DragPayload payload) {
        if (rejectIfMovedFrom(__func__)) return;
        WidgetAux& a = ensureAux();
        a.dragPayload = std::move(payload);
        a.dragPayloadBuilder = nullptr;
        a.dragBeginCb = nullptr;
    }

    void Widget::SetDragPayload(std::function<DragPayload()> builder) {
        if (rejectIfMovedFrom(__func__)) return;
        WidgetAux& a = ensureAux();
        a.dragPayload = DragPayload{};
        a.dragBeginCb = nullptr;
        a.dragPayloadBuilder = std::move(builder);
    }

    void Widget::SetOnDragBegin(std::function<DragPayload(DragContext&)> cb) {
        if (rejectIfMovedFrom(__func__)) return;
        WidgetAux& a = ensureAux();
        a.dragPayload = DragPayload{};
        a.dragPayloadBuilder = nullptr;
        a.dragBeginCb = std::move(cb);
    }

    void Widget::SetOnDragBegin(std::function<DragPayload()> cb) {
        if (rejectIfMovedFrom(__func__)) return;
        WidgetAux& a = ensureAux();
        a.dragPayload = DragPayload{};
        a.dragPayloadBuilder = nullptr;
        if (!cb) {
            a.dragBeginCb = nullptr;
            return;
        }
        a.dragBeginCb = [fn = std::move(cb)](DragContext&) -> DragPayload {
            return fn ? fn() : DragPayload{};
        };
    }

    void Widget::SetDragPreview(DragPreviewPainter painter) {
        if (rejectIfMovedFrom(__func__)) return;
        WidgetAux& a = ensureAux();
        a.dragPreviewPainter = std::move(painter);
        a.dragPreviewWidget = nullptr;
    }

    void Widget::SetDragPreviewFromWidget(const Widget& widget) {
        if (rejectIfMovedFrom(__func__)) return;
        WidgetAux& a = ensureAux();
        a.dragPreviewPainter = nullptr;
        a.dragPreviewWidget = &widget;
    }

    void Widget::ClearDragPreview() {
        if (rejectIfMovedFrom(__func__)) return;
        if (!aux_) return;
        aux_->dragPreviewPainter = nullptr;
        aux_->dragPreviewWidget = nullptr;
    }

    bool Widget::hasDragPreview() const {
        if (rejectIfMovedFrom(__func__)) return false;
        return aux_ && (static_cast<bool>(aux_->dragPreviewPainter) || aux_->dragPreviewWidget != nullptr);
    }

    void Widget::SetDragThreshold(float pixels) {
        if (rejectIfMovedFrom(__func__)) return;
        if (!(pixels > 0.0f) || !(pixels < 1000.0f)) {
            ZEKIT_LOGW("drag", "DEF_CLAMP Widget::SetDragThreshold value %g clamped to 4",
                static_cast<double>(pixels));
            pixels = 4.0f;
        }
        dragThreshold_ = pixels;
    }

    float Widget::dragThreshold() const {
        if (rejectIfMovedFrom(__func__)) return 4.0f;
        return dragThreshold_;
    }

    DragPayload Widget::buildDragPayload(DragContext& ctx) {
        if (aux_) {
            if (aux_->dragBeginCb) return aux_->dragBeginCb(ctx);
            if (aux_->dragPayloadBuilder) return aux_->dragPayloadBuilder();
            return aux_->dragPayload;
        }
        return DragPayload{};
    }

    // -------------------------------------------------------------------
    // Widget drop target
    // -------------------------------------------------------------------

    void Widget::SetDropTypes(std::vector<std::string> types) {
        if (rejectIfMovedFrom(__func__)) return;
        ensureAux().dropTypes = std::move(types);
        dropTargetEnabled_ = true;
    }

    void Widget::SetDropEnabled(bool on) {
        if (rejectIfMovedFrom(__func__)) return;
        if (!on) {
            dropTargetEnabled_ = false;
            if (aux_) {
                aux_->dropTypes.clear();
                aux_->dropIndicator = DropIndicator::NoneIndicator();
            }
        } else {
            dropTargetEnabled_ = true;
        }
    }

    const std::vector<std::string>& Widget::dropTypes() const {
        static const std::vector<std::string> kEmpty;
        if (rejectIfMovedFrom(__func__)) return kEmpty;
        return aux_ ? aux_->dropTypes : kEmpty;
    }

    void Widget::SetDropEffect(DropEffect effect) {
        if (rejectIfMovedFrom(__func__)) return;
        dropEffect_ = effect;
    }

    DropEffect Widget::dropEffect() const {
        if (rejectIfMovedFrom(__func__)) return DropEffect::None;
        return dropEffect_;
    }

    void Widget::SetDropIndicator(const DropIndicator& indicator) {
        if (rejectIfMovedFrom(__func__)) return;
        ensureAux().dropIndicator = indicator;
        RequestWindowRedraw();
    }

    void Widget::SetDropIndicator(DropIndicatorStyle style) {
        if (rejectIfMovedFrom(__func__)) return;
        if ((aux_ ? aux_->dropIndicator.style : DropIndicator{}.style) == style) return;
        ensureAux().dropIndicator.style = style;
        RequestWindowRedraw();
    }

    const DropIndicator& Widget::dropIndicator() const {
        static const DropIndicator kDefault{};
        if (rejectIfMovedFrom(__func__)) return kDefault;
        return aux_ ? aux_->dropIndicator : kDefault;
    }

    void Widget::SetDropIndicatorPainter(DropIndicatorPainter painter) {
        if (rejectIfMovedFrom(__func__)) return;
        ensureAux().dropIndicatorPainter = std::move(painter);
    }

    bool Widget::acceptsDropType(const std::string& type) const {
        if (rejectIfMovedFrom(__func__)) return false;
        if (!dropTargetEnabled_) return false;
        if (!aux_ || aux_->dropTypes.empty()) return true;
        if (type.empty()) return false;
        return std::find(aux_->dropTypes.begin(), aux_->dropTypes.end(), type) != aux_->dropTypes.end();
    }

    bool Widget::OnDragEnter(DragContext& ctx) {
        if (rejectIfMovedFrom(__func__)) return false;
        if (!isEnabled() || !acceptsDropType(ctx.payload.type)) {
            ctx.accepted = false;
            ctx.effect = DropEffect::None;
            return false;
        }
        ctx.effect = dropEffect_;
        ctx.accepted = (ctx.effect != DropEffect::None);
        return ctx.accepted;
    }

    bool Widget::OnDragOver(DragContext& ctx) {
        return OnDragEnter(ctx);
    }

    void Widget::OnDragLeave(DragContext& ctx) {
        (void)ctx;
    }

    bool Widget::OnDrop(DragContext& ctx) {
        if (rejectIfMovedFrom(__func__)) return false;
        if (!isEnabled() || !acceptsDropType(ctx.payload.type)) return false;
        if (ctx.effect == DropEffect::None) ctx.effect = dropEffect_;
        if (ctx.effect == DropEffect::None) return false;
        if (aux_ && aux_->onWidgetDrop) return aux_->onWidgetDrop(ctx);
        return true;
    }

} // namespace Kit

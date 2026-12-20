// Internal bridge for binding a public DragPreviewCanvas to the internal FrameCollector.
#pragma once

#include "include/ZeDragDrop.h"

namespace Kit {

    class FrameCollector;

    struct DragPreviewCanvasBridge {
        static void Bind(DragPreviewCanvas& canvas, FrameCollector* fc,
            float ox, float oy, float w, float h);
    };

} // namespace Kit

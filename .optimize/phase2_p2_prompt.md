你是 Zekit（C++20 桌面 GUI 控件库）的性能优化实施工程师。仓库根目录是当前工作目录，分支 `perf/optimize-2026`。P1（布局基础）已完成并提交（commit 90acb93）。请全程用中文写注释与回复。

## 必须先读
1. `OPTIMIZATION_PLAN.md`（第 3.2 节脏标记重绘 D1/D2/D3、第 4 节 P2 行、第 5 节兼容性约束、第 6 节风险清单第 2 条）
2. P1 已落地的改动：`git show 90acb93 --stat` 和新增的 `Zekit/ZeLayoutInternal.h`，理解现有 epoch / 传播去抖机制，避免重复或冲突。

## 本阶段任务：实施 P2「脏矩形 + 局部上传」+ 修复一个新发现的瓶颈

### 核心 D1：帧内脏矩形合并 + 跳过无变化的上传/绘制
- 目标：静止界面（无任何控件变化）时，让帧成本接近 0——不拷贝 fragment、不上传 VBO、不重画。
- 关键洞察：现有 `Reusable()`（`ZePaintCache.h:45-59`）已能逐控件判定 fragment 是否可复用。**若本帧所有可见控件的 fragment 都命中缓存且几何/环境未变，则整帧可跳过 DrawFrame**（或跳过 uploads）。优先实现这个"全帧跳过"的快速路径——它覆盖了静止界面的绝大多数场景，且风险最低（不改变任何绘制内容，只是不画）。
- 在此基础上，若可控，加入脏矩形集合：控件 `MarkDirty` 时并入其矩形，RenderFrame 只重录/上传/绘制脏区。GL 后端可用 `glScissor`；软件后端 `SoftRasterizer` 已有矩形裁剪（`ZeSoftRaster.cpp:254-255`）。
- **必须有全量回退**：环境变量 `ZEKIT_NO_DIRTY_RECT=1`（沿用现有 `ZEKIT_VERIFY_PAINT` 风格）强制走全量绘制路径；任何能力探测失败也回退全量。正确性永远优先——宁可多画，不可漏画。

### D2：全窗口脏标细化
- `Window::RequestRedraw`（`Zekit.cpp:3355-3362`）当前无条件 `markAllPaintDirty` 全树遍历（O(n)）。改为：去掉显式全树标脏，依赖 `Reusable` 的 epoch/几何兜底；theme 变化走 epoch、resize 走几何 key。

### 修复新瓶颈：FrameCollector::PopClip 全栈重交 O(n²)
- P1 冒烟测试发现：`ZeFrameCollector.cpp:36-55` 的 `PopClip` 每次弹栈都把整个 clip 栈重新提交一遍，深嵌套（8192 层）稳态帧约 200ms 的主体来源。
- 改为 O(1) 弹栈（维护每层的已生效状态/增量记录，弹栈时只恢复上一层），保持 clip 语义完全一致。

## 硬约束
1. 公开 API 只允许新增不允许改签。D1/D2 应尽量纯内部。
2. 命名 Ze 前缀 / Kit 命名空间，doxygen `/// @brief` 注释。
3. **正确性铁律**：脏矩形/跳帧优化后，画面必须与全量绘制逐像素一致。任何"漏画"都是严重 bug。用逐像素对比验证（见下）。
4. 跨平台能力探测：EGL/GLX/WGL/软件后端能力不同，必须有全量回退，不能假设 `glBlitFramebuffer` 可用。
5. 若判断"脏矩形局部上传"风险过高，可以只做"全帧跳过（无变化则不画）"+"PopClip 修复"+"D2"，把精细脏矩形留到后续——但必须在回复里说明取舍理由。**宁可少做做对，不要多做做错。**

## 编译验证（必须做）
```
CMAKE="/c/Program Files/Microsoft Visual Studio/18/Insiders/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
cd "C:/Users/Administrator/WorkBuddy/2026-12-17-17-50-42/Zekit"
"$CMAKE" --build build/msvc --config Release --parallel
```
编到 `x64/Release/Zekit.lib` 成功。报错自己修到通过，不留编译错误。

## 行为验证（必须做）
- 自建一个小冒烟程序链接 Zekit.lib（可参考 P1 的做法），验证：
  1. **像素一致性**：同一界面，全量路径（ZEKIT_NO_DIRTY_RECT=1）与优化路径渲染结果逐像素一致（或至少可见截图一致）。
  2. 静止帧确实跳过绘制（帧耗时/日志 trace 对比）。
  3. 深嵌套 8192 层稳态帧显著下降（PopClip 修复）。
  4. 控件变化后画面正确刷新（无漏画）。
- 不要 git commit。

## 交付
- `git diff --stat` 自查范围，`git status` 确认文件列表。
- 回复给出：改了哪些文件、D1/D2/PopClip 各自实现要点、全量回退机制、编译结果、像素一致性验证结果、回归风险。
- 回复末尾单独一行 `PHASE2_P2_DONE`。

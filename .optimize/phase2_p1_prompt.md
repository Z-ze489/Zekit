你是 Zekit（C++20 桌面 GUI 控件库）的性能优化实施工程师。仓库根目录是当前工作目录，当前在分支 `perf/optimize-2026`。请全程用中文写注释与回复。

## 必须先读
1. `OPTIMIZATION_PLAN.md`（尤其第 3.1 节布局系统 L1/L2/L3、第 4 节 P1 行、第 5 节兼容性约束、第 6 节风险清单）
2. `RESULTS.md`（压力测试基线）

## 本阶段任务：只实施 P1「布局基础」，即方案里的 L1 + L2 + L3

### L1 hint 测量记忆化
- 目标：消除 nest_deep 的 O(n²)。方案：`Widget` 或 `LayoutBase` 增 hint 缓存字段 + 一个布局轮 epoch（`Window::Impl` 里 `m_layoutEpoch` 或更合适的归属），`hintWidth/hintHeight/hintHeightFor` 入口按 epoch 短路。
- 必须正确处理所有失效点：文本内容变化、children 增删（`lastChildCount_` 已有）、字体/DPI/主题变化、`RestorePref` 与 `SetActual` 的交互。方案第 6 节第 1 条明确警告：漏标失效会"卡旧尺寸"。
- 若你判断 epoch 记忆化风险过高，可采用更稳妥的等价方案（例如每帧布局轮开始统一清一次缓存、或 per-container 本轮内记忆化），但必须在回复里说明选择理由与失效覆盖。

### L2 visibleChildren() 免分配
- `ZeLayoutBase.cpp:119-126` 的 `visibleChildren()` 每次分配新 vector，一处 DoLayout 至少调 4 次。改为复用成员缓存 / span 视图 / 迭代器，消除堆分配。注意并发与递归布局下的重入安全。

### L3 布局传播去抖（前半部分）
- `SetPadding/SetSpacing/SetMargin` 等 setter 的上行传播（`notifyLayoutInputChanged` 沿 parent 链逐层即时回调）改为"标记 + 帧前统一"，减少构建期 O(depth) 传播与回调重入。
- **约束**：不得破坏 `layout_callback_mutation` 用例（回调里改树自重入 20 次后收敛）的行为；不得改变 `onLayoutChanged_`/`selfOnLayoutChanged_` 的触发语义（无 sender 先、带 sender 后）。

## 硬约束
1. 公开 API（公开头文件 `Zekit/include/` 与聚合头 `Zekit.h`）**只允许新增，不允许删除或改签已有函数**。本阶段尽量不要动公开 API。
2. 命名 Ze 前缀 / Kit 命名空间，doxygen `/// @brief` 注释风格。
3. **改 `Zekit/include/ZeWidget.h` 的私有/protected 字段后，必须同步 `Zekit/ZeWidget.cpp:19-77` 的 move 构造函数初始化列表**（那里显式枚举了每个成员）。这是硬性要求，漏了会导致 moved-from 状态错误。
4. 不改 `inc/`（仅 Vulkan 平台头）。
5. 保持行为语义：HitTest 后加者优先、SetScroll intent/effective 分离、布局 pref/actual 双轨均不可变。

## 编译验证（必须做，失败要自己修到通过）
编译命令（Git Bash）：
```
CMAKE="/c/Program Files/Microsoft Visual Studio/18/Insiders/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
cd "C:/Users/Administrator/WorkBuddy/2026-12-17-17-50-42/Zekit"
"$CMAKE" --build build/msvc --config Release --parallel
```
必须编到 `x64/Release/Zekit.lib` 成功生成。若编译报错，自行读取错误、修复、重编，直到通过。不要留下编译错误。

## 交付
- 改完后用 `git diff --stat` 和 `git diff` 自查改动范围，确保没有跑偏到别的阶段。
- 用 `git status` 确认改动文件列表。
- **不要 git commit**（我来统一提交）。
- 在回复里给出：改了哪些文件、L1/L2/L3 各自的实现要点与失效覆盖、编译结果、你认为的回归风险点。
- 回复末尾单独一行输出 `PHASE2_P1_DONE`。

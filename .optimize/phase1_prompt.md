你是 Zekit（面向 Windows/Linux 的 C++20 自包含桌面 GUI 控件库）的性能优化负责人。仓库根目录就是当前工作目录。请只使用中文回答与写文档。

## 背景与目标
Zekit 目前"能用但不快"。用户要对它做深度性能优化，目标是让**GB 级别数据量（海量控件 / 超大文本 / 海量列表数据）下依然稳定、可正常交互**。重点五个方向：
1. 缓存体系
2. 脏标记重绘（dirty-region / 局部重绘）
3. GB 级控件的批量加载（含虚拟化 / 分帧 / 对象池）
4. 事件系统（命中测试、分发、路由）
5. 布局系统

## 已知压力测试结论（RESULTS.md，commit 961c2bf）
- 唯一崩溃：后台线程 AddWidget/RemoveWidget + 主线程 PollEvents/RenderNow → ASan 报 heap-use-after-free，根因在 `LayoutBase::EnsureLayout()` 遍历 `children()` 时 vector 扩容使指针失效（ZeLayoutBase.cpp:105 ← Zekit.cpp:1588 RenderFrame ← ZeWindowX11.cpp:2727）。表现可能是 SIGSEGV 也可能是死锁。
- 布局 nest_deep：O(n²)，8192 层 47s。
- window_churn：每个子窗口都重建 GL 上下文并重编着色器，640 个耗时 16.6s。
- many_widgets 20000 label：首 2 帧 284ms，每帧全量重绘。
- text_5mb：SetText 0ms，但 3 帧 345ms。
- SetSize 在布局容器内不生效（交叉轴默认拉伸，无接口提示）。
- 超尺寸静默截断：SetSize(200000,120000) 实际 3392x54464，RSS 涨到 772MB，无返回值/日志。
- 主题翻转、增删控件等内存稳定。

## 你的任务（阶段一：只分析，不改任何代码）
深入阅读源码（重点：Zekit/ZeWidget.cpp/.h、ZeLayoutBase.cpp/.h、ZeVBoxLayout/HBoxLayout/FlowLayout/GridLayout、Zekit.cpp 的 RenderFrame、ZeFrameCollector、ZeUIRenderer 及各后端 renderer、ZeWindow*.cpp、ZeScrollView/ZeListView/ZeTableView/ZeTreeView、ZeTextEditBase/ZeTextArea/ZeRichText、事件命中测试相关代码），产出一个文档 `OPTIMIZATION_PLAN.md`，内容要求：

1. **现状剖析**：上述五个子系统各自当前是怎么实现的？关键类、关键数据结构、关键函数（带文件名和行号）。特别说明当前是否已有 dirty 标记、缓存、虚拟化机制，以及它们的粒度。
2. **瓶颈根因**：结合 RESULTS.md，逐条给出根因分析（不是补丁式描述，要说到数据结构/算法层面）。尤其是：为什么布局是 O(n²)、为什么全量重绘、GB 级数据会卡在哪一步、多线程 UAF 的真正成因。
3. **优化方案**：针对五个方向，每条给出具体、可落地的方案（改哪些数据结构、用什么算法、新增哪些内部字段、是否影响公开 API）。要区分"低风险高收益"和"高风险架构改动"。
4. **实施顺序**：分成若干阶段，每阶段列出要改的文件清单、预期收益、可验证指标、回归风险。
5. **兼容性约束**：Zekit 是公开库，公开头文件 inc/ 与 Zekit/include/Zekit.h 的 API 尽量保持源码兼容；遵守现有命名（Ze 前缀、doxygen 注释风格）。

要求：分析要具体到文件和函数，不要泛泛而谈。文档用中文，结构化（标题 + 表格 + 要点）。完成后在回复末尾用一行输出 `PHASE1_DONE`。

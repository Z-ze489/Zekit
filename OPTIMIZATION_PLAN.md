# Zekit 深度性能优化方案（阶段一：分析与规划）

> 被测基线：commit `961c2bf`；压力测试结论见 `RESULTS.md`。
> 本文档只做分析，不改代码。所有引用均为 `文件:行号`，行号以本 commit 为准。
> 路径约定：`Zekit/` 为源码目录（内部实现），`Zekit/include/` 为公开 API 头文件。

---

## 0. 总览

| 子系统 | 当前机制 | 粒度 | 核心问题一句话 |
|---|---|---|---|
| 渲染缓存 | 每控件 `PaintFragment` 顶点缓存 + 每帧全量合并/上传 | 控件级（自绘部分，不含子控件） | 缓存避免了重新生成顶点，但**每帧仍然全量拷贝 + 全量上传 + 全量绘制** |
| 脏标记 | `paintDirty_` + `m_allPaintDirty` + 几何/主题/字形 epoch | 控件级、全窗口级 | 已有"跳过 Paint 重录"的脏标记；**没有像素级 dirty-region**，也没有帧间增量上传 |
| 批量加载 | 逐个 `AddWidget` → `addWidgetValue` / `adoptTop` | 单控件 | 无批处理 API、无分帧、无对象池；每个控件独立 theme 注入 + `AutoSize`（内含文本测量） |
| 事件系统 | 每次鼠标事件全树递归命中测试（`HitTest::Topmost`） | 整棵树 O(n)/事件 | 无空间索引、无缓存；2 万控件时每次移动全树扫两遍 |
| 布局系统 | `EnsureLayout` 脏门控 + `RestorePref`（无缓存的 hint 递归测量） | 容器级 | 深层嵌套 O(n²)（无 hint 记忆化）；`visibleChildren()` 每次调用都 new vector |

---

## 1. 现状剖析

### 1.1 渲染与缓存体系

**数据流**：控件 `Paint(FrameCollector&)`（虚函数，描述式、不碰 GL）→ `FrameCollector` 收集顶点/索引/批次 → 后端 `DrawFrame` 上传 GPU。见 `Zekit/include/ZeWidget.h:76`（Paint 契约）。

**关键类与数据结构**：

- `FrameCollector`（`Zekit/ZeFrameCollector.h:34`）：三个成员 `verts_`（`std::vector<UIVertex>`，52 字节/顶点，`ZeFrameCollector.h:31`）、`idx_`、`batches_`，外加 clip 栈（`clipStack_`，`ZeFrameCollector.h:224`）。`UIVertex` 携带 SDF 圆角参数（`cx/cy/hw/hh/rad`，13 个 float，`ZeFrameCollector.h:23-31`）。
- `PaintFragment`（`Zekit/ZePaintCache.h:26`）：**每个控件一份**的保留模式缓存，存该控件自绘的 `frag`（verts/idx/batches）+ 录制时刻的环境与几何 key（x/y/w/h、clip、theme epoch、glyph epoch）。复用判定 `Reusable()`（`ZePaintCache.h:45-59`）。
- `Widget::paintCache_` / `paintDirty_` / `paintTimed_`（`Zekit/include/ZeWidget.h:1064-1066`），经由 `PaintCacheAccess`（`Zekit/ZePaintCache.h:63-71`）访问。
- 环境 token：`PaintEnv{theme*, themeEpoch, glyphDropEpoch, glyphContentEpoch}`（`ZePaintCache.h:18-23`）；`m_themeEpoch` 每次换主题自增（`Zekit.cpp:1428`）。
- `FrameCollector::Fragment` 与 `AppendFragment`（`ZeFrameCollector.h:174-187`）：干净控件逐顶点拷贝合并进帧；`BeginCapture/EndCapture`（`ZeFrameCollector.h:191-194`）用于录制。

**RenderFrame 全流程**（`Zekit.cpp:1486-1854`）：

1. 尺寸获取 + `m_frameAllDirty = m_allPaintDirty.exchange(...)`（`Zekit.cpp:1521-1523`；置位则 `markAllPaintDirty()` 全树标记，`Zekit.cpp:511-520`）。
2. 字形上传泵：`m_fontRenderer.PumpReadyGlyphs(kGlyphUploadsPerFrame)`，每帧预算 256（`Zekit.cpp:1370,1534`）。
3. `autoSizeTree` 全树递归 AutoSize（`Zekit.cpp:1542-1558`）。
4. hover 失效时 `ensureTree` 全树 `EnsureLayout`（`Zekit.cpp:1585-1594`）。
5. `fc.Clear()` 后 `paintTree` 两遍递归（普通 + overlay，`Zekit.cpp:1640-1769`）；每个节点：`EnsureLayout`（1657）、视口/裁剪剔除（1670-1685，纯几何判定、无遮挡信息）、缓存判定（1698-1750：REUSE→`AppendFragment`；DIRECT→`Paint(fc)`；RECORD→`m_recorder` 录制进 fragment）。
6. `m_renderBackend->DrawFrame(fc, W, H, ...)`（`Zekit.cpp:1818`）。

**后端上传**：GL 后端 `UIRenderer::Draw`（`Zekit/ZeUIRenderer.cpp:147-194`）——单 VBO，每帧 `glBufferSubData` 全量上传（`ZeUIRenderer.cpp:164-171`，容量增长时 `glBufferData` 重新分配），按 batch 逐个 `glDrawElements`。**没有增量上传、没有 batch 级剔除、没有部分清屏**。软件后端 `SoftBackend::DrawFrame`（`ZeRenderBackendSoft.cpp:81-91`）每帧全窗口光栅化 + 全窗口 `Present`；帧缓冲 `m_px.assign(w*h*4)` 全尺寸分配（`ZeSoftRaster.cpp:168-174`）。

**缓存粒度结论**：已有"控件自绘片段"级缓存（粒度 = 控件自身 Paint 输出，不含子树）；无纹理图集级、无子树级、无跨窗口共享缓存（见 1.6）。命中/录制开销本身不小：每帧每个可见控件要做 `Reusable()` 全 key 比较 + `AppendFragment` 全顶点 memcpy。

### 1.2 脏标记与重绘

**已有机制（控件级）**：

- `paintDirty_`（`ZeWidget.h:1065`）置位点：`Widget::RequestWindowRedraw()`（`ZeWidget.cpp:236-239`）、`InvalidatePaint()`（241-243，只标脏不排帧）、`PaintCacheAccess::MarkDirty`（`ZeWidget.cpp:259`）。
- 全窗口级：`Window::RequestRedraw()` → `m_allPaintDirty`（`Zekit.cpp:3355-3362`）；下一帧 `markAllPaintDirty()` 遍历全树逐控件标脏（`Zekit.cpp:511-520`），导致**全树重录**。
- 隐式失效：几何（x/y/w/h 变化 → `Reusable` 失败）、clip 变化、theme epoch、glyph epoch（`ZePaintCache.h:45-59`）——所以"漏标脏"只会多画不会画错。
- 帧调度合并：`m_redrawPending` 原子标志（`Zekit.cpp:3388`）+ `m_frameRequests` 计数（仅日志用，`Zekit.cpp:3376`）；`OnRequestRedraw` 有 6ms/200ms 节流（`Zekit.cpp:1246-1268`）。三种驱动模式 Immediate/OnDemand/EventDriven（`pumpOnce`，`Zekit.cpp:1933-2043`）；OnDemand 每轮 `anyWidgetWantsFrame()` 全树遍历（`Zekit.cpp:1864-1876`）。

**没有的东西**：

- 像素级 dirty-region（脏矩形列表/合并）。
- 帧间增量 VBO 上传（永远全量 `glBufferSubData`）。
- 部分重绘（GL 层面 `glScissor`/`glBlitFramebuffer` 局部修复）。
- 遮挡剔除（只有矩形视口/裁剪判定 `Zekit.cpp:1670-1685`）。
- 子树级/层级合成缓存（控件的 fragment 是绝对坐标，子树一动全部失效重录）。

### 1.3 控件树批量加载

- 存储：`children_`（`vector<Widget*>`，弱引用）+ `owned_`（`vector<unique_ptr<Widget>>`，所有权）双 vector（`ZeWidget.h:1057-1071`）；窗口顶层 `m_widgets`/`m_owned`（`Zekit.cpp:482,486`）。
- 挂载路径：`addWidgetValue`（`ZeWidget.h:852-877`，diagnose + make_unique + push 双 vector + 非布局宿主 AutoSize）；窗口顶层 `adoptTop`（`Zekit.cpp:2486-2518`：setOwner + push + `applyThemeToPristine`（逐控件 theme 注入）+ `AutoSize`（内含文本测量）+ `primeChildDisplay`）。
- 移除：`RemoveWidget`（erase-remove，O(n)，`ZeWidget.cpp:316-320`）、`ClearChildren`（`ZeWidget.cpp:333-348`）、`destroyChild`（`ZeWidget.cpp:436-451`）。
- **无**：批量添加 API、分帧加载、对象池/复用、惰性主题注入。每加一个控件都立即做 AutoSize（文本测量）与主题注入；2 万 label 构建 117ms 属"过得去"，但 GB 级（千万控件）会全部堆积在内存与首帧。
- 首帧成本来源：第一次 `EnsureLayout` 时 `RestorePref` 对每个子控件做 hint 测量（见 1.5），随后 paintTree 对每个控件录制 fragment。

### 1.4 事件系统

- 命中测试：`HitTest::Topmost`（`Zekit/ZeHitTest.h:77-89`）→ 先 `FindInOverlay` 整树一遍（54-67），再 `FindInSubtree` 整树一遍（26-48，逆向遍历子表、先子后父、先问 `clipChildrenRect` 再递归、每节点虚调用 `Widget::HitTest`）。`Widget::HitTest` 默认矩形判定（`ZeWidget.cpp:453-455`）。
- 分发：`dispatchMouseMove/Press/Release/Wheel`（`Zekit.cpp:2225-2367`）——每次移动都调 `hitTestTopmost`（2241/2293/2332/2353）全树扫；随后沿 parent 链冒泡（O(depth)），每层先跑该控件 filters（`runMouseFilters`，`ZeWidget.cpp:300-306`）再跑虚回调；命中变化时给新旧 hover 标脏（2244,2249）。
- 键盘：`dispatchKey`（`Zekit.cpp:2369` 起）聚焦控件 + parent 链冒泡；Tab 遍历现收集全树 focusable 到 vector（2410-2416，O(n)/次 Tab）。
- 状态：`m_hover`/`m_pressed`/`m_focused`/`m_keyDownTarget[]` 存于 `Window::Impl`（`Zekit.cpp:690` 附近）；控件析构时 `DetachWidget`/`DetachSubtree` 清理（`Zekit.cpp:2543-2575`）——这就是 `remove_focused` 用例不崩的原因。
- **没有**：空间索引（四叉树/R-tree）、命中缓存、hover 路径缓存。滚动容器内 2 万子项时，一次鼠标移动 = 两遍全树 + 每节点虚调用。

### 1.5 布局系统

- `LayoutBase`（`Zekit/include/ZeLayoutBase.h:25`）：`FlexStyle style_`、`padding_`、脏标志 `dirty_`、`laying_`/`propagating_` 双门（275-280）。
- `EnsureLayout`（`ZeLayoutBase.cpp:93-109`）：门控 = `dirty_` ∨ 几何缓存变化（`cacheX_/Y/W/H`）∨ 子数变化（`lastChildCount_`）；随后 `LayoutAccess::RestorePref` 逐个恢复子控件（**105 行——UAF 现场**），`LayoutScope` 门内调 `DoLayout()`。
- 子类：`VBox/HBox`（`layoutLinear`，`ZeLayoutBase.cpp:335-583`）、`FlowLayout`（`layoutFlow`，585-644）、`GridLayout`（`ZeGridLayout.cpp:24-62`）——全部先 `RestorePref` 全部子项，再逐项 `SetActual`/`SetPosition` 写回。
- 测量协议：`hintWidth/hintHeight/hintHeightFor`（`ZeLayoutBase.cpp:151-244`）——**纯计算、无缓存**；`visibleChildren()`（119-126）每次调用分配新 vector；`effectiveWidth/Height`（`ZeLayoutBase.h:192-209`）pref → `measuredH_`（宽依赖高缓存，`ZeLayoutBase.h:227`，仅垂直方向宽依赖项）→ hint。
- 写回协议：`LayoutAccess::RestorePref/SetActual`（`ZeWidget.h:1168-1176`）；`restorePrefSize()`（`ZeWidget.cpp:572-580`）在 pref 为 0 时调 `hintWidth()/hintHeight()`——**这是递归测量入口**。
- 失效传播：任何布局输入变化 → `notifyLayoutInputChanged()` 沿 parent 链上行（`ZeWidget.cpp:461-463`），每层 `OnLayoutInputChanged`（`ZeLayoutBase.cpp:78-91`）→ `Invalidate()` + `noteHoverResync()` + 继续上行；`laying_` 门过滤布局写回（避免自激）。
- `Widget::AutoSize`（`ZeWidget.cpp:539-563`）：pref 缺省轴按 hint 自定尺寸——每个控件挂载时都会触发一次（含文本测量）。
- 交叉轴默认 `alignItems = AlignItems::Stretch`（`include/ZeFlexStyle.h:49`）→ `alignCrossAxis(Stretch)` 直接 `size = crossLen`（`ZeLayoutBase.cpp:315-317`）——**"SetSize 在容器里不生效"的机制根源**。

### 1.6 窗口 / 后端 / 尺寸

- 后端抽象 `Rhi::IBackend`（`Zekit/ZeRhiBackend.h`）；每窗口独立 `m_renderBackend`、`m_fontRenderer`、`m_imageStore`（`Zekit.cpp:325,460-461`）。
- 上下文共享**已有但只省一半**：`createBackendObject` 子窗口走 `CreateShared`（`Zekit.cpp:350-367`）；Win32 GL（`ZeRenderBackendWin32.cpp:39-48,112-130`）与 Linux EGL（`ZeRenderBackendLinux.cpp:279-312`）均实现共享上下文。但共享路径仍要：新 EGL surface、`eglCreateContext`（`ZeEglContext.cpp:438-465`，最多试 3 次）、`gladLoadGLLoader`、**每实例 `UIRenderer::Init` 重新编译 GLSL 阶梯**（`ZeUIRenderer.cpp:87-137`，460→450→…逐级试 + 失败日志 `ZeGLProgram.cpp:19,44`）、每窗口 `FontRenderer::Init`（FreeType 装字体 + **每窗口一个 worker 线程**，`ZeFontRenderer.cpp:84-102,145-154`）。→ window_churn 640 个 16.6s 的构成。
- 尺寸：`Window::SetSize` 返回 void，只做用户 min/max 钳制（`Zekit.cpp:3175-3194`）；X11 `SetClientSize` 同样 void（`ZeWindowX11.cpp:2916` 起），X server 静默截断后 `GetClientSize` 才读到真实值（`ZeWindowX11.cpp:2907-2914`）；库从不比较"请求 vs 实得"。软件/GL 帧缓冲按**实得**尺寸全量分配（`ZeSoftRaster.cpp:168-174`）→ 772MB RSS 来源。

### 1.7 文本子系统

**存储**：`TextWidget::text_` 是普通 `std::string`（`Zekit/include/ZeTextWidget.h:160`），TextArea → TextEditBase → TextWidget 共用。`TextWidget::SetText` 只整串拷贝 + 标脏 + 排帧（`ZeTextWidget.cpp:16-23`）——5MB SetText 0ms 的原因。注意默认 `kDefaultMaxLength = 50000` 会静默截断（`ZeTextEditBase.cpp:202-210`、`ZeTextEditBase.h:86`；探针需先 `SetMaxLength(0)` 才能灌满 5MB）。

**排版（何时、缓存粒度）**：
- 唯一排版入口是纯虚 `buildLayout(fc, out)`，注释明言"layout happens at paint time"（`ZeTextEditBase.h:164-167`）——**Paint 时才排版**。
- `paintContent` 每帧调 `ensureLayout`（`ZeTextEditBase.cpp:701-706`），早退键 = `!layoutDirty_ && layout_.valid && areaW==cw && areaH==ch && lineHeight==effLineH`（`ZeTextEditBase.cpp:481-520`）；不命中则清空 `layout_.lines` **全文重排**。
- 缓存粒度：只有 `mutable EditLayout layout_` 一整份"行数组"（行 begin/end/width/top，`ZeTextEditBase.h:23-29,372`）；**没有段落级/行级/增量缓存**。任何编辑 → `changed()` → `layoutDirty_=true`（`ZeTextEditBase.cpp:229-235`）→ 下次 Paint 全量重排。滚动与光标闪烁**不**失效布局缓存（scrollX/Y 不在键内）——这是唯一的好消息。

**测量协议**：`TextArea::hintWidth` = 固定 260 + padding/border（`ZeTextArea.cpp:123-129`）；`hintHeight` = 探针串 `"Ag"` 行高 × 行数（`ZeTextArea.cpp:131-135`、`ZeTextEditBase.cpp:462-472`）——都便宜。**TextArea 未重写 `hintHeightFor`**（默认直转 `hintHeight()`，`ZeWidget.h:749`），所以"测量协议每帧全文换行"在 TextArea 上不存在。**例外：`RichText::hintHeightFor(availWidth)` 每次调用都新建临时向量跑一遍完整 `buildLines`，且不走 `lines_` 缓存**（`ZeRichText.cpp:432-448`；对比 `ensureLines` 有 `cachedAvail_` 键，377-390）；`heightDependsOnWidth()=true`（`ZeRichText.h:164`）→ 父容器每次布局重算都对它全文排版一次。

**绘制路径**：没有任何"只排版可见部分"的逻辑——`buildLayout`/`wrapParagraph` 处理整份文档（`ZeTextArea.cpp:41-121`）。可见性裁剪只发生在绘制层：`paintLines` 对屏外行 continue、只对可见行 `MeasureText`+`AddText`，但循环本身遍历**全部行**（`ZeTextEditBase.cpp:648-658`）；`paintSelection` 同（608-624）。顶点量 = 每字形一个 quad（4 × UIVertex 52B + 6 索引，`ZeFrameCollector.h:23-32`；`ZeFontRenderer.cpp:399-451`），wrap 场景每帧约可见字形 × 4 顶点，正常。

**字形缓存**：`caches_` 按**物理字号**分桶，每桶 `glyphs`（位图纹理）+ `advances`（度量）两个 per-codepoint `unordered_map`（`ZeFontRenderer.h:159-170`）——key=(物理字号, 码点)，**没有任何串/词级缓存**。光栅化管线：`Resolve` 先查缓存，未就绪且同步预算（24）未超则同步光栅化，否则丢 worker 线程（`ZeFontRenderer.cpp:296-330`）；每帧最多上传 `kGlyphUploadsPerFrame=256` 个纹理（`Zekit.cpp:1370,1534`）；字形落地经 wake 回调补帧（`Zekit.cpp:1525-1533`）。`MeasureText`（`ZeFontRenderer.cpp:469-494`）= `CodePointCursor` 构造（内含一次 **O(n) 全串 UTF-8 校验**，`ZeFreeTypeWrapper.cpp:561-572`）+ 逐码点 `AdvanceOf`（哈希命中；冷缓存时 FreeType 度量后写回，453-467）。**文本控件不缓存测量结果**——跨帧没有"串→度量"缓存，paintLines 对可见行每帧重测。

**光标闪烁**：`paintCaret` 每次调用（聚焦时每帧都会走到）算距下一半周期的剩余时间并 `RequestFrameWake`（`ZeTextEditBase.cpp:682-699`，半周期 530ms）→ `Window::RequestFrameWake` 对绘制中控件 `SetTimed(true)`（`Zekit.cpp:3397-3409`）→ `Reusable` 对 `timed` 恒 false（`ZePaintCache.h:48`）→ **聚焦输入框永远进不了 fragment 缓存**，每 530ms 完整重跑 paint 路径，形成自续帧循环（`Zekit.cpp:2018-2025`）。

**编辑**：`insertText` = `text_.insert`（O(n) memmove）+ `changed()`（`ZeTextEditBase.cpp:283-288`）→ 全文重排；退格/方向键每次构造整份 `Utf8Boundaries(text_)`（预留 n+1 个 size_t，5MB ≈ 40MB 临时分配，`ZeTextEditBase.cpp:309,335,821`；`ZeDrawUtil.h:353-370`）。`changed()` 还同步调 `onTextChanged_(text_)`（回调若复制字符串则每次编辑再拷一份全文）。

**RichText**：数据 `std::vector<RichRun> runs_` + 派生拼接缓存 `flat_`/`runStart_`（`ZeRichText.h:38-42`、`ZeRichText.cpp:149-159`）；`buildLines` 逐 run 逐原子（换行/空白/整词/宽字符/单字符）测宽换行（269-375）；`ensureLines(avail)` 按 `cachedAvail_`+`cacheDirty_` 缓存 `lines_`，Paint 与命中共用（377-390）；选区/链接命中走 `BoundaryAtX` O(log n) 二分（81-102）。**但 `hintHeightFor` 不复用该缓存**（见上）。

### 1.8 视图族（ScrollView / ListView / TableView / TreeView）

**统一架构：每行一个常驻 Widget、模型值拷贝、无回调数据源、无虚拟化**。

- **ListView**：模型 `std::vector<std::string> items_` + 借用指针数组 `std::vector<Widget*> rows_`（`Zekit/include/ZeListView.h:159-160`）；行是内部类 `ListViewRow : TextWidget`（`ZeListView.cpp:23-92`）。`SetItems` 全量重建（`ZeListView.cpp:102-106`）；**`AddItem` = push_back + `rebuildRows()` 全量重建 → 逐条追加 O(N²)**（108-112；`rebuildRows` 先 `ClearChildren` 再逐行 `AddChild`，125-146）。行高统一常量 `itemHeight_`（免行高缓存）。
- **TableView**：模型 `std::vector<std::vector<std::string>> cells_` + `colX_` + `rows_`（`ZeTableView.h:161-166`）；行是 `TableRow : BoxWidget`（`ZeTableView.cpp:74-228`），托管于内部 `ScrollView* body_`（231-244）。`SetRows/SetColumns` 全量 `rebuildRows`（246-259, 285-312），**没有增量 AddRow**；单元格不是独立控件——每行一个 Widget 自绘所有列文本（`TableRow::paintContent` 循环 cells_，155-172）。唯一的行级缓存：换行行高 `wrappedH_`+`wrapDirty_` 惰性重算（224-227, 178-210）。
- **TreeView**：模型 `std::vector<Node> nodes_`（text/parent/depth/expanded/hasChildren，`ZeTreeView.h:139-145`）+ 1:1 `rows_` + 可见序号表 `visible_`（171-173）。`AddNode` 是唯一增量路径（只建 1 个 `TreeRow`，`ZeTreeView.cpp:176-187`），但随后 `refreshVisibility()` **全量扫描**——每节点沿 parent 链上溯判可见（O(depth)）+ `SetVisible`（272-281, 264-270）→ 逐 AddNode 建 N 节点树 O(N²·depth)；展开/折叠同样全量刷新（238-245, 252-262）。
- 三者的"模型"都是拷贝进控件的数据，**没有 OnDrawCell/GetRowData 回调式模型接口**。

**虚拟化/裁剪现状：只在 Paint 层有 offscreen 剔除**：

- 创建层：无虚拟化，无行回收/对象池（全库无 recycle/pool）。行 Widget 常驻，滚动不重建，只改几何。
- 布局层：**无裁剪**。`layoutLinear/layoutFlow` 对 `visibleChildren()`（只过滤 `isVisible`，不看坐标）逐一 `RestorePref/SetActual/SetPosition`（`ZeLayoutBase.cpp:335-583`）。
- Paint 层：有剔除——`paintTree` 对每控件与 clip 求交，视口外行 CULL 不录片段（`Zekit.cpp:1670-1692`；clip 来自 `ScrollView::clipChildrenRect` = 内容可视区，`ZeScrollView.cpp:126-132`）。**但剔除不剪枝**：culled 节点仍无条件递归子级（`Zekit.cpp:1753-1762`），每帧遍历仍是 O(总行数)。片段缓存以几何为 key（`ZePaintCache.h:45-58`）——**滚动改变行 y → 可见行缓存全部失效重录**（:49）。
- 命中层：点落在视口内时 reverse **线性遍历全部行**（`ZeHitTest.h:38-42`），无 Y 二分。

**滚动触发链（一次滚轮 tick 的全部 O(N) 环节）**：

1. `dispatchMouseWheel → hitTestTopmost` O(N)（`Zekit.cpp:2353` → `ZeHitTest.h:26-48`）。
2. `ScrollView::OnMouseWheel`（`ZeScrollView.cpp:84-114`）→ `SetScrollY`（69-77：写 intent、`Invalidate()`、`notifyScrolled`、`RequestWindowRedraw`）。
3. `Invalidate()` → `noteHoverResync`（`ZeLayoutBase.cpp:66-76`）→ 下一帧 `m_hoverStale` 分支：**全树 `ensureTree`（每容器 EnsureLayout）+ `ResyncHover → hitTestTopmost` 再全树命中一次**（`Zekit.cpp:1582-1594, 2145-2152`）。
4. 帧内 `EnsureLayout → ScrollView::DoLayout`（`ZeScrollView.cpp:134-200`）：`layoutLinear` 第一遍（**全部行**，143-149）算 maxScroll → clamp eff → **第二遍（全部行）**（189-194）→ `captureAnchor` 全行扫描（199, 202-243）。
5. `layoutLinear` 每遍：`RestorePref` 全行（`ZeLayoutBase.cpp:338`）——**`restorePrefSize → hintWidth`（`ZeWidget.cpp:572-580`），`ListViewRow::hintWidth` 调 `win->MeasureText` 真实文本 shaping（`ZeListView.cpp:52-58`；`Zekit.cpp:3236-3239` 直通 FontRenderer，无缓存）**；放置循环再经 `effectiveWidth → hintWidth` 测一次（`ZeLayoutBase.cpp:355-357, 563`）→ **每 tick 每行约 4 次 MeasureText**（`TreeRow::hintWidth` 同，`ZeTreeView.cpp:77-83`；`TableRow::hintWidth` 免测——返回 `colX_.back()`，`ZeTableView.cpp:123-126`）。
6. `visibleChildren()` 每次调用分配一个 N 指针新 vector（`ZeLayoutBase.cpp:119-126`）；一个 DoLayout 至少 4 次（layoutLinear×2、captureAnchor、measureWidthDependentHeights）→ 100 万行 = 每次 8MB 临时分配。
7. `captureAnchor` O(N)（`ZeScrollView.cpp:218-234`）。
8. paintTree 全树遍历 O(N) visit + O(可见) 重录（`Zekit.cpp:1666-1692, 1756-1761`）。
9. `ScrollView::hintHeightFor` O(N) 求和（`ZeScrollView.cpp:250-281`）。
10. 选择路径 `syncRowSelection` 全行 `SetSelected`（`ZeListView.cpp:148-151`；`ZeTableView.cpp:374-378`；`ZeTreeView.cpp:303,322`）。
11. 按下后视图自身再线性扫一遍：`ListView::indexAtPoint`（`ZeListView.cpp:296-305`）、`TableView::rowAtPoint`（`ZeTableView.cpp:576-593`）、`TreeView::nodeAtPoint`（`ZeTreeView.cpp:343-353`）——一次点击 = 2×O(N)。

**缓存现状**：有——逐 widget 绘制片段缓存（滚动即失效）、TableRow 换行行高、`measuredH_`（每轮清空）。**没有**——行高前缀和/行索引几何二分、行回收池、可见行窗口、文本测量缓存、captureAnchor 跨 layout 缓存。`ensureVisible` 读行矩形 O(1)（`ZeListView.cpp:307-325`）是唯一亮点。Splitter/TabView 无行级问题（`ZeSplitter.cpp:215-277`；`ZeTabView.cpp:40-43,75`）。

---

## 2. 瓶颈根因（对应 RESULTS.md 逐条）

### 2.1 nest_deep 布局 O(n²)（8192 层 47s）

三层放大，全在测量路径：

1. **hint 递归测量无记忆化**。`LayoutBase::hintWidth/hintHeight`（`ZeLayoutBase.cpp:151-191`）对子项调 `effectiveWidth/Height` → 子项（容器）再递归 hint……链式嵌套时，一次根级 hint = O(剩余深度)。`EnsureLayout` 里 `RestorePref`（`ZeLayoutBase.cpp:105`）→ `restorePrefSize`（`ZeWidget.cpp:572-580`）在 pref=0 时**必调** hint；随后 `DoLayout` 的 `effectiveMain/mainSize`（`ZeLayoutBase.cpp:350-354,386-388`）再调一轮。每一层容器各自 `EnsureLayout` 时都向下递归 → 每层 O(n)，共 n 层 → **O(n²)**；每层还伴随 `visibleChildren()` 的新 vector 分配（`ZeLayoutBase.cpp:119-126`）。
2. **挂载/属性设置期的上行传播**：`SetPadding/SetSpacing/SetMargin/...` 每个 setter → `Invalidate()` + `notifyLayoutInputChanged()` 沿 parent 链上行（`ZeWidget.cpp:461-463` + `ZeLayoutBase.cpp:78-91`），深度 d 处一次改动走 d 层；构建期逐层设置属性 → 二次 O(n²)。实测增幅（每翻倍 ≈ 3.5~6.3 倍）高于纯 n²，与"每层常数次 hint 递归 + 分配 + 上行传播"叠加吻合。
3. 无"布局一轮"概念：同一帧内 `ensureTree`（`Zekit.cpp:1585-1594`）与 `paintTree`（1657）会对同一批容器**各跑一遍** `EnsureLayout`（脏门只防重跑成功后的部分），门内计算（几何比较 + RestorePref）重复支付。

### 2.2 many_widgets / 每帧全量重绘

- 缓存只消除了**控件 Paint 的重录**（CPU 顶点生成），但 `RenderFrame` 每帧仍然：`fc.Clear()` → 每个可见控件 `AppendFragment` **全顶点 memcpy**（`Zekit.cpp:1701`，`ZeFrameCollector.h:187`）→ `DrawFrame` **全量 `glBufferSubData` + 全 batch 重画**（`ZeUIRenderer.cpp:164-188`）。2 万 label ≈ 每帧几十万顶点拷贝 + 上传，即使没有任何脏控件。
- 首 2 帧 284ms 的构成：第 1 帧 = `EnsureLayout` 全量测量（每 label 两次文本测量）+ 全树 fragment 录制 + 首次上传；第 2 帧大概率因字形/主题 epoch 或几何 key 未稳（`Reusable` 全 key 比较失败）整体重录。无脏区合并：任何一处 `Window::RequestRedraw`（`Zekit.cpp:3355`）→ 全窗口 `markAllPaintDirty`（511-520）→ 全树重录。

### 2.3 text_5mb（SetText 0ms、3 帧 345ms）

**345ms 是"测量的钱"，不是渲染的钱**：

- **SetText 为什么 0ms**：只是把 5MB 拷进 `std::string text_` 并标脏（`ZeTextWidget.cpp:16-23`），排版被推迟到下一次 Paint（`ZeTextEditBase.h:164-167`）。
- **第 1 帧（wordwrap 开）≈300ms**：`ensureLayout` 判脏 → 全文重排。`TextArea::wrapParagraph` 对 500 万字符执行：① `Utf8Boundaries` 建 500 万项 vector（≈40MB 分配，`ZeDrawUtil.h:353-370`）；② **逐字符 `fc.MeasureText`（500 万次调用）**，每次 = string_view 构造 + `IsValidUtf8` 全串扫描 + `CodePointCursor` + `unordered_map` 查找（`ZeTextArea.cpp:77-81`；`ZeFontRenderer.cpp:469-484`）；③ 每推出一个换行行再对该行整体 MeasureText 一次（≈6 万行 × 80 字符 = 又 500 万字符次查找，`ZeTextArea.cpp:87-95`）。合计约 1000 万次字符级测量 + 巨额临时分配。**排版无可见区裁剪**（遍历所有段落，`ZeTextArea.cpp:41-56`）。
- **第 2/3 帧**：wrap 开时布局缓存命中、本应便宜；帧来源是字形 worker 落地 wake（`Zekit.cpp:1525-1533`）+ 光标闪烁 wake + 探针连续 RenderNow 各补一帧。
- **wordwrap 关时每帧都贵**：光标在文末 → `clampScroll` 的 `linePrefixWidth`（`ZeTextEditBase.cpp:583,398-405`）与 `caretPixelX_` 计算（713-716）**各做一次 MeasureText(5MB)**；`paintLines` 把整行喂给 `AddText(5MB)` → `LayoutText` 构建 **500 万 GlyphQuad 向量（≈160MB 临时内存）** 再逐 quad 裁剪（`ZeFrameCollector.cpp:449-465`；`ZeFontRenderer.cpp:430-450`）。每帧 ~100ms × 3 帧 ≈ 345ms，完全吻合。
- **结构根源**：缓存只有码点级（advances/glyphs，`ZeFontRenderer.h:159-170`）；没有串级/词级测量缓存、没有行级/段落级排版缓存（只有整份 `layout_.lines`）、没有可见区裁剪排版、没有增量重排；编辑路径每次击键还构造整份 `Utf8Boundaries`（40MB，`ZeTextEditBase.cpp:309,335,821`）。

### 2.4 视图族（海量列表卡在哪一步——GB 级数据主战场）

- **建模**：行与控件 1:1 常驻（`ZeListView.cpp:130-139`；`ZeTableView.cpp:294-304`；`ZeTreeView.cpp:176-187`），无虚拟化/回收池/回调模型。100 万行 = 100 万个多态 Widget（vtable、样式槽、parent/paintCache 指针）+ 三套指针数组（children_/owned_/rows_）+ 字符串拷贝，常驻数百 MB。
- **建数据**：`SetItems/SetRows` 全量重建；`ListView::AddItem` 每加一行全量 `rebuildRows` → 追加 M 行 O(N²)（`ZeListView.cpp:108-112`）；TreeView 逐 `AddNode` + `refreshVisibility` 全量扫描 → O(N²·depth)（`ZeTreeView.cpp:191,272-281`）。
- **滚动一 tick 的最贵链**：`SetScrollY → Invalidate`（`ZeScrollView.cpp:69-77`）→ 帧内 `DoLayout` = **2 遍 `layoutLinear` 对全部行 `SetActual/SetPosition`**（`ZeScrollView.cpp:146,193` → `ZeLayoutBase.cpp:338-578`），其中 `RestorePref → hintWidth → MeasureText` **每行每 tick ≈ 4 次真实文本 shaping**（`ZeListView.cpp:52-58`），另有 `captureAnchor` O(N)（`ZeScrollView.cpp:218-234`）、`visibleChildren()` 每次 8MB 临时分配 ×4、全树 EnsureLayout + 两次全树命中测试（`Zekit.cpp:1582-1594,2151`）。100 万行 = 每 tick 数百万次 shaping + 200 万次 SetPosition → 秒级卡顿。
- **每帧遍历**：paintTree 对每行做 clip 求交但**不剪枝**（`Zekit.cpp:1670-1692,1753-1762`）→ 每帧 O(N) 虚调用。
- **命中**：O(N)/次移动（`ZeHitTest.h:38-42`）+ 按下后视图自身再 O(N)（`ZeListView.cpp:296-305` 等）。
- **结论**：当前架构几千行内可用；10 万行滚动/悬停/点击达几十~几百毫秒；100 万行初始化内存与单次滚动直接不可用。最大杠杆依次为：布局跳过 offscreen 行（前缀和 + 只重排窗口内行）、行文本宽度缓存、命中测试 Y 二分、行回收池。

### 2.5 window_churn（640 子窗口 16.6s）

每子窗口固定成本链：

1. 原生窗口：`XCreateWindow` + `XMapWindow`（`ZeWindowX11.cpp:2412-2432`）。
2. 后端：`ensureBackend`（`Zekit.cpp:388-458`）→ 即使走 `CreateShared`（`Zekit.cpp:350-367`）共享上下文，仍新建 EGL surface + 最多 3 次 `eglCreateContext`（`ZeEglContext.cpp:438-465`）+ `gladLoadGLLoader`。
3. **着色器重编**：每个 `UIRenderer::Init` 走 GLSL 阶梯编译+链接（`ZeUIRenderer.cpp:95-104`），llvmpipe 下 460 先失败（刷日志）再 450 成功——**没有任何跨窗口 program 缓存**（`UIRenderer` 是后端实例成员，`ZeRenderBackendLinux.cpp:315`）。
4. **每窗口字体栈**：`FontRenderer::Init` 用 FreeType 重新装载字体面（`ZeFontRenderer.cpp:84-102`）+ **每窗口一个光栅化 worker 线程**（145-154）；字形缓存 `caches_` 是实例成员，跨窗口不共享 → 每个新窗口重复光栅化同一批字形、建自己的图集。
5. 主题/样式注入、`m_imageStore` 也是每窗口独立。

结论：**共享上下文的机制在，但共享的内容（program、字形图集、字体面、图像纹理）都没有**，于是 churn 成本 ≈ 窗口数 × (上下文 + 编译 + 字体 + 线程)。

### 2.6 thread_touch 多线程 UAF

- 数据结构层面：`children_` 是裸 `std::vector<Widget*>`（`ZeWidget.h:1058`），`AddWidget` 的 `push_back`（`ZeWidget.h:869`）在容量不足时**原地扩容**，旧 buffer 立即 free；`EnsureLayout` 的 range-for（`ZeLayoutBase.cpp:105`）与 `autoSizeTree`（`Zekit.cpp:1553`）、`paintTree`（1757-1760）都在**无任何同步**的情况下持着 begin/end 迭代。
- 时序层面：后台线程 `push_back` 触发 realloc → 主线程渲染帧恰好进入 `children()` 遍历 → 迭代器指向已释放内存 → ASan heap-use-after-free（`ZeLayoutBase.cpp:105 ← Zekit.cpp:1588 ← ZeWindowX11.cpp:2727`）。**不是逻辑 bug，是模型 bug**：整个控件树（读写双方）无锁、无 UI 线程断言、无"变更命令队列"。卡死变体：`RequestWindowRedraw` 的原子 + `m_native->RequestRedraw()` 的 X11 唤醒路径（`ZeWindowX11.cpp:2719-2731`）与析构竞争，竞态表现随机（SIGSEGV 或死锁）。
- 判定：调用方违约（GUI 库普遍 UI 线程独占），但库**没有任何防御性检测**（线程 ID 断言/调试期日志），违约表现为 UAF 而非明确报错。

### 2.7 SetSize 在布局容器内不生效

- 机制：交叉轴默认 `AlignItems::Stretch`（`include/ZeFlexStyle.h:49`），`alignCrossAxis(Stretch)` 无条件 `size = crossLen`（`ZeLayoutBase.cpp:315-317`），VBox 交叉轴 = 宽度 → 子项宽度恒等于容器内容宽；pref 宽度只在主轴（VBox 的高）生效。
- 接口层面：`SetSize` 文档只说"user intent"（`ZeWidget.h:691`），没有任何"在容器内可能被交叉轴拉伸覆盖"的提示；`SetAlignSelf`（`ZeWidget.h:837`）是唯一解药但无引导。

### 2.8 超尺寸静默截断 + 内存暴涨

- 请求路径：`Window::SetSize` void 返回、只钳用户 min/max（`Zekit.cpp:3175-3194`）→ X11 `XResizeWindow`（`ZeWindowX11.cpp:2936`）→ X server 静默钳制（Xvfb 上限 3392x54464）。
- 反馈路径：`GetClientSize` 读 `XGetWindowAttributes` 实得值（`ZeWindowX11.cpp:2907-2914`），但**无人比较请求/实得**。
- 内存：帧缓冲按实得尺寸分配——GL 后端无显式分配但驱动会建；软件后端 `m_px.assign(w*h*4)`（`ZeSoftRaster.cpp:174`）3392×54464×4 ≈ 739MB，与 772MB RSS 吻合。无错误返回、无日志。

---

## 3. 优化方案（按五个方向）

> 每个方案标注：风险（低/中/高）、公开 API 影响（无/增/改）、预估收益。

### 3.1 布局系统（先做——它是一切大数据的入口）

**L1（低风险高收益）hint 测量记忆化**
- 在 `Widget` 增 `mutable float hintCacheW_/hintCacheH_ = -1; mutable uint32_t hintVersion_;`（或放 `LayoutBase`），配合 `Window::Impl` 一个 `m_layoutEpoch`（每次布局轮 +1）；`hintWidth/hintHeight` 入口按 epoch 短路。注意失效点：文本内容变化（TextWidget 需 bump 自身 epoch）、children 增删（`lastChildCount_` 已有）、字体/DPI 变化（挂 FontRenderer epoch）。
- 预期：nest_deep 8192 从 47s → 接近 O(n)；many_widgets 首帧布局显著下降。

**L2（低风险）`visibleChildren()` 免分配**
- 改为迭代器视图（`std::span` + 过滤 lambda）或复用容器内 `std::vector<Widget*>` 缓存成员；消除每次 hint/layout 的堆分配（`ZeLayoutBase.cpp:119-126` 有 7 处调用点）。

**L3（中风险）布局轮合并 / 传播去抖**
- 上行传播（`notifyLayoutInputChanged`）改为"标记 + 帧前统一处理"：父链只标 `dirty_`，不逐层即时回调（回调 `onLayoutChanged_` 挪到 `EnsureLayout` 收敛后发一次）。避免构建期 O(d) 传播与回调重入（`layout_callback_mutation` 的 20 次自收敛也顺带受益）。
- 同一帧内 `EnsureLayout` 结果缓存：`ensureTree` 与 `paintTree` 第二次调用可被"本帧已布局"版本号短路（`m_layoutEpoch` 复用）。

**L4（中风险）ScrollView 布局轻量化**
- 滚动时**不重排**：offset 只是绘制/命中平移（现有 `scrollOffsetX_/Y_` 已把偏移灌进 `layoutLinear` 起点 `ZeLayoutBase.cpp:534-535`，但每次滚动仍 `Invalidate` → 全量 RestorePref + SetPosition 全子项）。方案：滚动仅更新 offset + `RequestWindowRedraw`，子项几何保持不变；内容尺寸变化才走完整 DoLayout。（与 3.3 虚拟化联动。）

**L5（高风险架构）增量布局 + 布局缓存序列化**
- 长期：per-container 布局结果缓存（子项 key = pref/min/max/margin/grow/align 哈希 + 内容宽高），key 不变直接复用结果，跳过 RestorePref/DoLayout。适合 3.3 的虚拟化行容器。

### 3.2 脏标记重绘（dirty-region / 局部重绘）

**D1（低风险高收益）帧内脏矩形合并 + 局部上传/绘制**
- `Window::Impl` 增 `std::vector<Rect> m_dirtyRects`（或简单 4/8 宫格位图）；`PaintCacheAccess::MarkDirty` 时并入该控件矩形；`RenderFrame` 结束时：`UIRenderer::Draw` 增参数（脏矩形列表），GL 后端用 `glScissor` 分批重画 / `glBlitFramebuffer` 自拷贝旧帧 + 只画脏区；软件后端同样只重光栅化脏矩形（`SoftRasterizer` 已有矩形裁剪（`ZeSoftRaster.cpp:254-255`），天然适配）。
- 公开 API：无变化（内部字段）。风险：帧缓冲自拷贝在部分 GLES/EGL 组合不可用 → 需要能力探测 + 全量回退路径。
- 收益：静止界面帧成本 O(0)（完全跳过上传/绘制）；many_widgets 静止帧从"全量拷贝+上传"降为近零。

**D2（低风险）全窗口脏标细化**
- `Window::RequestRedraw` 当前无条件全树标脏（`Zekit.cpp:3355-3362`）。细分：按调用来源（theme/resize/未知）区分——resize 只标几何 key 已覆盖的（其实 `Reusable` 会兜底），theme 用 epoch 兜底，**去掉显式 `markAllPaintDirty` 的全树遍历**（该遍历本身 O(n)）。

**D3（中风险）子树脏标记（invalidate-from-root 改为双向）**
- 现状：父控件几何变 → 子控件 fragment（绝对坐标）全失效，但**没有从父到子的脏传播**（子控件不重录，其 fragment 还是旧坐标 —— 靠 `Reusable` 的 x/y/w/h 检查兜底重录）。改成显式"父脏 → 子树脏"标记可省去每帧每子项的 key 比较，并让 3.1 的布局缓存与这里共用一套脏传播。

**D4（高风险架构）层级合成缓存（子树 atlas/离屏纹理）**
- 大静止子树（如工具栏、面板）录制为离屏纹理，滚动时整树平移。复杂度高（纹理内存、失效传播、命中测试解耦），建议**放在所有低风险项之后、仅当静态大面板成为瓶颈时再做**。

### 3.3 GB 级批量加载（虚拟化 / 分帧 / 对象池）

**B1（低风险高收益）批量挂载 API + 挂载期跳过逐项重活**
- 公开 API 增量：`Window::AddWidgets(...)` / `LayoutBase::AddChildren(...)`（variadic 或 `std::vector<std::unique_ptr<Widget>>` 批量版；老 API 不动）。
- 实现要点：批量路径内**一次** theme 注入、`AutoSize` 延后到布局轮（挂载期跳过，`EnsureLayout` 的 RestorePref 本来就会算）、`RequestWindowRedraw` 只发一次。
- 收益：2 万 label 构建 117ms → 主要剩内存分配；千万级才可行。

**B2（中风险）分帧加载**
- `Widget` 增 `virtual bool wantsDeferredPaint()`（或容器级：新控件先入 pending 队列，每帧按预算（如 2ms 或 N 个）从 pending 挂入可见树并标脏）。配合 `m_frameRequests` 调度；滚动时取消 pending。
- 公开 API：新增（`Window::SetLoadBudgetMs(...)` 之类），不破坏兼容。

**B3（中风险）对象池**
- 控件本身是 `unique_ptr` 值语义（`owned_`），池化需要 `Widget` 增加 `resetState()` 虚函数（清除文本/回调/样式）——风险在于用户回调残留，需白名单复位。**收益有限**（2 万控件构建大头是测量不是 new），建议排在虚拟化之后。

**B4（高风险架构，核心）ListView/TableView/TreeView 虚拟化**

先做**行几何前缀和 + 窗口内布局**（不动建模，收益最大、风险可控）：
- 各视图维护行高前缀和（ListView/TreeView 行高统一（`itemHeight_`/`rowHeight_`），直接 O(1) 定位；TableView 行高不均（`wrappedH_`，`ZeTableView.cpp:224-227`）→ 用行高数组 + 分桶前缀和，行高变更时局部重建）。
- `ScrollView::DoLayout`（`ZeScrollView.cpp:134-200`）改为：第一遍不再全量 `layoutLinear`，而是用前缀和 + 滚动偏移直接算 maxScroll 与可见行区间 [first,last]（`layoutLinear` 增 `beginRow/endRow` 参数或专用 `layoutVisibleRange()`）；第二遍只对 [first,last] 行 `RestorePref/SetActual/SetPosition`。`captureAnchor`（218-234）用前缀和二分替代全行扫描。
- 行文本宽度缓存：`ListViewRow::hintWidth`/`TreeRow::hintWidth`（`ZeListView.cpp:52-58`、`ZeTreeView.cpp:77-83`）的 `MeasureText` 结果缓存到行对象（文本变化才失效）——此项甚至可独立先行（低风险）。

再做**控件级虚拟化（行回收池 + 回调模型）**：
- 数据层：行模型回调化（`virtual int RowCount(); virtual std::string RowText(int i)` 或 `CreateRow(int i)`），或保留"预建控件数组 + 只挂载可见窗口"双模式。
- 渲染层：`paintTree` 已有矩形裁剪（`Zekit.cpp:1670-1685`），虚拟化把"几何存在但被剔除"升级为"只对可见行维护控件/几何"：滚动时按 eff scroll 计算 [first,last]，仅对区间内行维护控件与几何，区间外行不参与布局/遍历/命中（顺带修复 paintTree 的"culled 仍递归"（1753-1762）与 hit 线性扫描）。
- 命中测试联动：虚拟化容器只挂可见行控件后，`HitTest` 递归自然 O(可见行)；再配合 E1 的 Y 二分（`indexAtPoint`/`rowAtPoint`/`nodeAtPoint`（`ZeListView.cpp:296-305` 等）改用前缀和二分，点击路径从 2×O(N) 降到 O(log N)+O(可见行)）。
- 行回收池：`Widget` 增 `virtual void resetState()`（清文本/选中/回调白名单），池化行的创建/回收；`owned_` 与 `rows_` 的绑定改为池管理。
- 公开 API：**兼容优先**——现有"预建控件塞进 ListView"用法必须继续可用（默认仍全量路径，新增 `SetVirtual(true)`/模型接口才启用虚拟化）。预估收益：100 万行场景滚动/绘制/命中/内存全部 O(可见行)≈常数。

### 3.4 事件系统

**E1（低风险高收益）命中测试空间索引**
- `Window::Impl` 维护顶层矩形的区间树/排序数组（顶层数少，线性即可）；容器内（ListView 等）用行区间二分。**对通用深树**：每个 `LayoutBase` 维护子项主轴排序区间（children 本就按添加序排布），命中时先二分主轴、再逐子精确测——VBox/HBox 命中从 O(子数) → O(log 子数)。
- 公开 API：无变化（`HitTest` 虚函数语义不变，索引是内部加速结构）。

**E2（低风险）hover 路径缓存 + 移动事件增量**
- `dispatchMouseMove` 先测上次 `m_hover` 与旧命中子树，仅当指针离开旧命中范围才全树重测（缓存失效 = 布局轮 epoch 变化）。收益：静止/局部移动的命中成本 O(1)~O(深度)。

**E3（中风险）事件队列化 / 批量投递**
- 平台层已有 `PollEvent` 循环；把高频 `MouseMove` 在帧前合并（取最后一个坐标），一帧只派发一次。

**E4（低风险）防御性线程检查（配合 2.6）**
- `Widget`/`Window` 记 `std::thread::id m_ownerThread`（构造/挂载时），所有**变更型**入口（AddWidget/RemoveWidget/SetVisible/布局 setter）在 Debug 构建断言同线程；Release 下用原子标志降级为一次性日志。公开 API 无变化。

### 3.5 窗口/后端共享（window_churn）

**W1（中风险高收益）跨窗口共享缓存：program、字形图集、字体面、图像**
- GLSL program：`UIRenderer` 增"共享 program 表"（`static` 全局 map：version+shader 源码哈希 → GLuint + 引用计数；**GL program 对象本身可跨共享上下文使用**）。`UIRenderer::Init` 先查表（`ZeUIRenderer.cpp:87-137` 的阶梯编译只跑一次，460→450 日志只打一次）。
- 字形图集/字体面：`FontRenderer` 拆分"设备无关（FreeType 面、advance 缓存）"与"设备相关（图集纹理）"两层；窗口间共享前者；后者依赖共享上下文时共享纹理句柄（EGL/WGL share list 已具备）。
- 图像：`ImageStore` 纹理同样走共享表。
- 公开 API：无变化。收益：640 子窗口 16.6s → 预期 <2s（剩窗口创建 + surface）。

**W2（低风险）渲染器惰性创建**
- 子窗口首帧才 `ensureBackend`（现状已惰性），进一步：**隐藏的子窗口跳过 `FontRenderer::Init`/worker 线程**（当前 `ensurePump` 无条件 `m_fontRenderer.Init()`，`Zekit.cpp:1895`）。

**W3（低风险）尺寸反馈 + 内存护栏**
- `Window::SetSize` 改为 `bool`（**公开 API 变化**——按兼容约束，改为新增 `bool TrySetSize(int,int)` 或 `GetLastResizeResult()`；老 `SetSize` 保持 void 并内部记结果 + 一次性 stderr 日志）。
- 后端 `Resize` 前查上限：新增 `Rhi::IBackend::MaxSurfaceSize(int&,int&)`（`glGetIntegerv(GL_MAX_TEXTURE_SIZE)` / X11 `XDisplayWidth` 不适用，用 XRR/服务器实测或保守常量）；超限时拒绝并报错，避免 772MB 静默分配。

### 3.6 文本子系统

**T1（低风险高收益）文本版本号 + 行测量缓存**
- `TextEditBase` 增 `uint64_t textVersion_`：`changed()` 只 bump 版本（`ZeTextEditBase.cpp:229-235`）；`ensureLayout` 键（481-520）加入版本 → 文本未变时滚动/闪烁帧零重排（现状已隐式满足，显式化并防止回归）。
- 行宽缓存：`wrapParagraph` 已把行宽存进 `layout_.lines`，缺的是"文本→宽度"的跨帧缓存：行级 `MeasureText` 结果随行缓存（行 begin/end 变才失效）。

**T2（低风险高收益）wordwrap 关闭的"超宽单行"特判（消灭 160MB quad 向量 + 每帧 2×5MB 测量）**
- `paintLines`：行宽 > 视口宽时按 advance 二分定位视口内可见字符区间，只对可见子串 `MeasureText + AddText`（`ZeTextEditBase.cpp:648-658`）。
- `linePrefixWidth`（`ZeTextEditBase.cpp:398-405`，被 `clampScroll` 583 与 `caretPixelX_` 713-716 调用）：改为按 `advances` 缓存逐字符累加（O(1)/字符、零分配），或缓存"(caret, 文本版本) → 前缀宽"键值对，仅在 caret/文本变化时失效。
- `LayoutText`（`ZeFontRenderer.cpp:399-451`）增"最大产出预算/可见区间"参数：超预算截断，杜绝为整行建 500 万 quad。

**T3（中风险）可见区裁剪排版（wrap 场景，后置）**
- `buildLayout` 增目标行区间参数（排到 y 超出视口底即停）；滚动到未排版区域时惰性补排。总行数/滚动条用"平均行高估算 + 渐进修正"（已排版段精确、未排版段估算）。依赖 T1 的测量缓存把首帧降到 <50ms 后，此条可缓做。

**T4（低风险）Utf8Boundaries 全量分配治理**
- `Utf8Boundaries(text_)`（`ZeDrawUtil.h:353-370`）每键一次 40MB 分配（`ZeTextEditBase.cpp:309,335,821`）：改为成员缓存 + 文本版本号，或按需局部二分（不建全表）。

**T5（低风险）光标闪烁局部化**
- caret 矩形独立成小 fragment/覆盖层，或闪烁帧只标脏 caret 区域（配合 D1 脏矩形）；摆脱 `SetTimed` 把整控件踢出 fragment 缓存（`ZePaintCache.h:48`）的现状 → 聚焦静止输入框闪烁帧成本 O(caret)。

**T6（低风险）RichText::hintHeightFor 复用 lines_**
- `hintHeightFor(avail)`（`ZeRichText.cpp:432-448`）改为调用/共享 `ensureLines(avail)`（377-390）的缓存，消除父布局时全文重排。

**T7（低风险）SetText 截断提示**
- `kDefaultMaxLength=50000` 静默截断（`ZeTextEditBase.cpp:202-210`）——文档标注 + 一次性日志（与 2.8 同类"静默截断"问题一并治理）。

---

## 4. 实施顺序

> 原则：先动"测量/缓存"（无 API 变化、收益面最广），再动"渲染管线"，虚拟化最后（依赖前面的布局与命中基础）。

| 阶段 | 内容 | 涉及文件 | 预期收益 | 验证指标 | 回归风险 |
|---|---|---|---|---|---|
| P1 布局基础 | hint 记忆化（L1）、`visibleChildren` 免分配（L2）、传播去抖（L3 前半） | `ZeLayoutBase.h/.cpp`、`ZeWidget.h/.cpp`、`Zekit.cpp`（epoch 字段） | nest_deep 8192: 47s→<2s；many_widgets 首帧 −60%+；滚动 tick 的布局段大幅下降 | 现有 nest_deep 探针 + 布局单测（回调次数、几何一致） | 中：hint 失效点漏标会"卡旧尺寸"——用 `ZEKIT_VERIFY_PAINT`/几何对比回归；需覆盖 theme 切换、DPI 变化、文本变更 |
| P2 脏矩形+局部上传 | D1、D2 | `ZePaintCache.h`、`Zekit.cpp`（RenderFrame/Draw 接口）、`ZeUIRenderer.cpp`、`ZeRenderBackendSoft.cpp`、各 `DrawFrame` 实现 | 静止帧 ≈ 0 拷贝/0 上传；many_widgets 稳态帧 → 近零 | 帧耗时 trace（已有 `[Zekit/frame]` 日志）、`ZEKIT_DUMP_FRAME` 逐帧像素对比 | 中高：自拷贝路径在各后端能力不同 → 必须有全量回退 + 逐平台验证（X11/GLX、EGL、Win32、Wayland） |
| P3 事件命中 | E1（主轴二分 + 顶层索引）、E2（hover 缓存）、E4（线程断言） | `ZeHitTest.h`、`Zekit.cpp`（dispatch）、`ZeWidget.cpp`（断言点） | 2 万控件下 mouse move 从 O(n)→O(log n)+O(深度)；视图点击 2×O(N)→O(log N) | click_hit 探针回归 + 新增"海量控件移动"微基准 | 低中：命中顺序语义（后加者优先）必须逐用例回归 |
| P4 批量加载 | B1、B2 | `Zekit.h`/`ZeWidget.h`（新批量 API）、`ZeWidget.cpp`、`Zekit.cpp` | 10 万控件挂载 O(n) 常数大幅下降、首帧可控 | 新增 batch_add 探针（时间/内存/首帧预算） | 低：纯新增 API，老路径不动 |
| P5 窗口共享 | W1（program 共享表）、W2、W3 | `ZeUIRenderer.cpp/.h`、`ZeGLProgram.*`、`ZeFontRenderer.*`、`ZeImageStore.*`、`ZeRenderBackend*`、`Zekit.cpp` | window_churn 640: 16.6s→<2s；日志不再刷屏 | window_churn 探针 + 多窗口字形/图像正确性 | 中：跨上下文资源生命周期（引用计数、上下文销毁顺序）要仔细 |
| P6 文本 | T1（版本号+行测量缓存）、T2（超宽行特判）、T4（Utf8Boundaries 治理）、T5（闪烁局部化）、T6（RichText hintHeightFor 复用）、T7 | `ZeTextEditBase.cpp/.h`、`ZeTextArea.cpp`、`ZeTextWidget.cpp`、`ZeRichText.cpp`、`ZeFontRenderer.*`、`ZeDrawUtil.h`、`ZeFrameCollector` | text_5mb：3 帧 345ms → 首帧 <50ms（wrap 开）；wrap 关每帧 ~100ms → ~1ms | text_5mb 探针（wrap 开/关两路）+ 编辑/滚动/闪烁微基准 | 中：T2 的可见区间二分要覆盖 RTL/CJK/emoji 边界；T5 依赖 P2 的脏矩形 |
| P7 视图族 | B4 第一步（行高前缀和 + 窗口内布局 + 行文本宽缓存）+ L4（滚动不重排）+ E1 命中二分 | `ZeScrollView.cpp`、`ZeLayoutBase.cpp`（`layoutLinear` 增区间参数）、`ZeListView/ZeTableView/ZeTreeView`、`ZeHitTest.h` | 10 万行滚动 tick 从秒级 → 毫秒级；paint 遍历 O(N)→O(可见) | 新增 10 万/100 万行探针（滚动帧时、内存、命中正确性、锚点保持） | 中：行高不均（TableView）、锚点/选中状态保持需逐用例回归 |
| P8 控件级虚拟化 | B4 第二步（行回收池 + 回调模型 + 只挂可见行） | 同上 + `ZeWidget.h`（`resetState` 虚函数） | 100 万行：内存与帧成本 O(可见行) | 100 万行探针（内存峰值、滚动、点击命中） | 高：必须保留非虚拟路径（API 兼容）；焦点/选中/回调重入需回归 |
| P9 可选：层级合成缓存 D4、增量布局 L5、可见区裁剪排版 T3 | — | 视 P1-P8 实测瓶颈决定是否启动 | — | — | 高 |

---

## 5. 兼容性约束（公开 API）

1. 公开头文件 = `Zekit/include/`（94 个头 + 聚合头 `Zekit.h`，1165 行聚合入口）；`inc/` 仅含 Vulkan 平台头。**只允许新增，不允许删除/改签已有公开函数**；改签（如 `SetSize` 返回 bool）只能以新增重载/新函数名实现，旧签名保留并内部转发。
2. 命名规范：类/函数 Ze 前缀（或 Kit 命名空间内无前缀公共名），`Set*/Get*/On*` 风格，doxygen 注释（`/// @brief` 风格，见 `ZeWidget.h`/`ZeScrollView.h` 现状）。新增成员一律私有/protected 置于类尾（`Widget` 布局敏感：新增字段必须跟随 move ctor 的初始化列表（`ZeWidget.cpp:19-77` 已显式枚举每个成员——**改 ZeWidget.h 私有段后必须同步 move ctor 与 `AddWidget` 的 value 语义假设**）。
3. 行为兼容：`SetWidget` 的替换位置语义、`HitTest` 的"后加者优先 + 半开区间"（`ZeHitTest.h:32-33`）、`SetScroll*` 的 intent/effective 分离（`ZeScrollView.h:33-46`）、布局的 pref/actual 双轨（`ZeWidget.h:1168-1176`）不得改变。
4. 线程模型对外语义：UI 线程独占仍是契约；P3 的 E4 只加**检测**，不改契约。
5. 环境变量开关沿用现有风格：`ZEKIT_VERIFY_PAINT`（`Zekit.cpp:522-527`）、`ZEKIT_DUMP_FRAME`（1783）等，新增优化开关（如禁用脏矩形回退）也走同风格。
6. 每阶段改动默认在 `Trace*`（`Plat::TraceFrame/TracePaint`，`Zekit.cpp:65,1489`）下输出可对比日志，便于探针回归。

---

## 6. 关键风险清单（实施前必须确认）

1. **hint 缓存失效点**（P1）：文本内容变化（需文本控件 bump 版本）、children 增删、字体/DPI/主题变化、`RestorePref` 与 `SetActual` 的交互——漏标表现为"卡旧尺寸"，需 `ZEKIT_VERIFY_PAINT` 回归。
2. **脏矩形在各后端的自拷贝能力**（P2）：EGL/GLX 的 `glBlitFramebuffer`、Win32 WGL、软件后端、Vulkan（完全不同路径）能力不一，必须逐平台验证 + 全量回退开关。
3. **跨窗口 GL 资源共享的引用计数**（P5）：program/纹理表需持有引用计数并在最后一个上下文销毁时释放；共享字形图集与 `FontRenderer` worker 线程的解耦（现每窗口一线程）。
4. **虚拟化的行为保真**（P7/P8）：行高不均、滚动锚点保持（`captureAnchor`）、选中/焦点/悬停状态随行回收迁移、`SetWidget`/`FindWidget` 语义、非虚拟路径并存。
5. **`ZeWidget.h` 私有段改动**：任何新增字段必须同步 move ctor 初始化列表（`ZeWidget.cpp:19-77` 显式枚举全部成员）与 `isMovedFrom` 语义。

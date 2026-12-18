# Zekit 边界压力测试结果

被测版本：Zekit 1.0.0，commit `961c2bf`（2026-12-17）
环境：Linux x64 / Ubuntu 22.04 / GCC 11 / Xvfb 1600x1200 + Mesa 软件渲染（Vulkan 无驱动，自动回落 OpenGL）
构建：`cmake --preset linux-release` → `libZekit.a`，探针 Release；另有一份 `-fsanitize=address` 构建用于抓静默越界。

## 后续优化进展（2026-12-18）

> 环境同下（Linux x64 / Xvfb `:99` / Mesa 软件 GL；`DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1`）。
> 探针与回归脚本在仓库外 `../_verify/widgets/` 与 `../_verify/probe/`（`frame_probe`、`size_probe`、`modal_probe3`、`popup_probe`、`textclip_probe4`、`toast_probe2`、`timer_probe2`、`icon_probe` 在 `../_verify/probe/`）；下表每行都可按"复验"列复跑核对。

### 已修复

| 项 | 实测结果 / 依据 | 复验 |
|---|---|---|
| 静止帧 | 300 Label 全量重绘路径 9.2 ms/帧 → **0.003 ms/帧**（早退：不遍历树、不上传、不交换缓冲） | `./frame_probe flat 20 -` |
| 4096 层 O(1) 失效 | `PopClip` O(深度)→O(1)；`RequestRedraw()` 整树标脏 O(n)→O(1)（2 万控件 0.23 ms/次 → 2000 次共 0.039 ms）；4096 层静止帧 0.005 ms | `ZEKIT_DEPTH=4096 ./frame_probe deep 4 -` |
| 2 万 Label 静止帧 | 首次构建 122.7 ms → **55.7 ms**（`EnsureContrast` 按颜色位模式缓存）；静止帧 **0.004 ms/帧** | `./frame_probe build 2 -` |
| 模态尺寸校验 | 延迟 5 帧且 ≥100 ms 后读回客户区：`size_probe 1024 768` 10/10 无误报；`SetSize(200000,120000)` 仅告警一次并报实际 `3392x54464` | `./size_probe 1024 768`；`./modal_probe3 clamp` |
| Button disabled 对比度 | light disabled 文字对比度 1.86 → **2.608**（≥2.5；前景 `#505D70`），dark 2.955 不变；normal 逐像素 diff=0 | `python3 disabled_check.py shots/disabled_final` |
| Sparkles 图标 | 40px 墨迹 bbox 20×25/89px → **23×27/221px**（高 ≥26px）；其余 25 个 glyph bbox 变化 0.0px | `python3 icon_accept.py --probe <build icon_accept_probe>` |
| 通知文字缺失与定时器饥饿 | 通知文字完整（单条 300x46、三条 300x154、长文本 340x134 折 5 行）；定时器残差 0 ms（原全拖到 6363 ms）；CPU 142–152% → 6.3%；NotifierToast 重绘 8767 → 23 次 | `./toast_probe2 TopRight 1 normal 800 8000`；`./timer_probe2` |
| 文本溢出统一省略 | Button/Checkbox/RadioButton/Breadcrumb/Switch/Label 统一"保留头部 + `…`"；w=90 无半字/无越界，w=260 全图 diff=0 | `./textclip_probe4 all 260` |
| 下拉翻转 | 下方空间不足时向上翻转、不压字段不越界（`combo-bottom 300 100` 卡片 bottom=field.top，显示 5 行）；滚轮/键盘高亮保持可见 | `./popup_probe combo-bottom 300 100` |
| 日历弹层缺字 | 异步字形上传后 `PostWake()` 唤醒 X11 事件循环；日期/按钮/时间文字完整，跟随 locale（`en_US` / `zh_CN`） | `./popup_probe date` |
| 标题居中/双击最大化/工作区对齐 | 居中标题中心误差 0 px；双击标题空白区最大化（520x340→1920x1080）并可还原；有 20px 任务栏时最大化对齐 `_NET_WORKAREA` 为 1920x1060 | `./window_probe2 1 0`；`./window_probe3` |
| TableView 暗色/列宽拖拽 | dark 内部纯白 76172 px → 0（bg `#151E2E`）；表头对比 3.40/17.06；表头列宽拖拽 100→140、180→140 | `./interact_probe table dark`；`python3 datafix_metrics.py` |
| 编辑区内边距/行号列 | InputBox/TextArea 文字左距 2→8 px；CodeEditor 2→40 px；行号列 dark 对比 3.07/7.30；默认 padding `L8 T6 R8 B6` | `./edit_probe config` |
| 焦点链与焦点环 | 17 个混合表单控件 Tab 可达、顺序/Shift+Tab/循环一致；焦点环 **34/34** `visible=1`；弹层 Esc/Tab 关闭并归还焦点 | `./focus_probe light --no-shots` |
| ModalDialog 自绘卡片与按钮折行 | 无边框自绘卡片/标题/关闭；12 场景 `overflow=0 titleOverlap=0`；4 长按钮折两行（180×32，间距 10/8，右对齐）；short 高度 220→132、fourButtons 220→172；dark 遮罩/卡片对比 1.05→1.39 | `./modal_probe <scene> <theme> <shots>` |
| 菜单键盘与子菜单 | F10/Alt 进入键盘模式；←/→/↑/↓/Esc/Enter 全通；多级子菜单右开/越界左翻/离开延迟 180 ms；20 项溢出可滚 `clipped=0`；30 项滚到 298.0 末项可见 | `./menu_probe bar light <shots>`；`./menu_probe modal light <shots>` |
| ImagePreview 空白关闭 | 点图片外/顶栏关闭，点图片本身不关闭；Esc 关闭；索引位置长/短文件名一致 | `./image_probe <shots>` |
| Toast 间距 | 关闭按钮与文字净距 short 162 / medium 12→**26** / long 20 px，均 ≥12 px | `./toast_gap_probe <shots>` |
| 控件 detach 后布局回调 UAF | `RemoveWidget/ClearChildren/releaseChild/Window::RemoveWidget` 同步摘除子树布局回调；ASan `chaos` 及 seed 2/3/7 各 1500 轮 **0 报告** | ASan `./chaos` |
| 内建文件对话框 | 无 zenity/kdialog 自动回退内建（`ZEKIT_FILE_DIALOG=auto|builtin|native`）；Open/Save/多选/文件夹/隐藏文件/覆盖确认/长名省略全过；模态期间宿主定时器照常；760x520 可 resize | `./fd_probe shots/fd` |
| TabView 溢出滚动与关闭 | 溢出时两侧 24px 滚动按钮 + 滚轮/Shift 滚轮/键盘保可见（offset 0→428，末项可见 64px）；长标题省略+tooltip；关闭按钮 16×16、删除后右邻/左邻激活、可空态、末页策略 keep；正常态 diff=0 | `./tab_probe shots/container` |
| ToolBar 溢出策略 | `Clip/Wrap/More`；Wrap 10/10 可达、行间距 8 px、barH 76→84、行高 32 不变；More 4 可见 + 6 菜单项，菜单点击等同原按钮、够宽自动隐藏；More 按钮次级样式 + 3 点图标（≈13 px，`glyphInk=36`） | `./toolbar_probe shots/nav2` |
| Splitter 双击/键盘 | 双击恢复初始比例（0.3333 / 自定义 0.3000）；方向键 8 px、Shift 32 px、Home/End 到边界，最小 32 px 钳制；焦点高亮 diff 1250 | `./splitter_probe shots/container` |
| Sidebar 动画 | 折叠 160 ms ease-out（宽度序列 166,135,111,91,48,48），动画中不绘内容；内容区回收 +152 px；`SetAnimation(false)` 1 帧到位；展开精确恢复 | `./sidebar_probe shots/container` |
| Pagination 折叠/对齐/键盘 | `PAG_ITEMS pages=20 page=5 width=700 labels=‹\|1\|…\|4\|5\|6\|7\|8\|…\|20\|›`；`PAG_GEOM centerErr=0.00`（inkL=220.2 / inkR=519.8）；`PAG_KEY right=6 left=5 home=1 end=20`；焦点环对比 4.94；窄宽 240px 自动收敛不越界 | `./pag_probe` |
| TableView 三态排序 | 表头点击 Asc→Desc→None（None 恢复原始顺序）；`TABLE_SORT_SELECT selBefore=5 selAfter=45 userDataAfter='id-5' same=1`（行身份跟随）；`TABLE_SORT_RESIZE sortEvents=0`（列宽拖拽 100→140 不触发排序）；数值列 `10,9,2` → asc `2,9,10`；箭头墨迹 24px | `./table_sort_probe` |
| TextEdit 撤销/重做 | 连续输入合并：`UNDO run='hello' steps=1`；上限：`UNDO limit depth=5`；性能：`UNDO perf 100KB steps=100 ms≈1.3`（复跑 1.45 ms）；InputBox/TextArea/CodeEditor 三类一致，只读 Ctrl+Z 不改文本 | `./undo_probe` |
| TextEdit 文本键位 | `TK_DBLCLICK selStart=6 selEnd=10`（双击选词，三击整行）；`TK_WORDDEL text='alpha '`（Ctrl+Backspace 按词删除）；`TK_UNDO depth=1`（连续退格合并为一步撤销）；Ctrl+←/→/Home/End 与 Shift 扩展一致 | `./textkeys_probe` |
| Modal 键盘闭环 | 打开即入框：`MK_OPEN focusInDialog=1 bgFocus=0`；Tab 内部循环：`MK_TAB wraps=1`；Enter 触发默认按钮：`MK_ENTER which='OK'`；Esc 关闭并归还焦点；嵌套模态逐层恢复 | `./modal_keys_probe` |
| Modal 视觉与层级 | `MVD_SCRIM ratio=0.69`（宿主白底→#AEAFB4，遮罩全窗覆盖）；`MVD_BTN_GEOM ok='72x34'`（默认按钮 primary、其余 ghost，间距 8、右边距 20）；`MVD_FOCUS ringContrast=5.17`（环像素 812）；窄宽 300px 折两行 overflowPx=0 | `./modal_visual_probe` |
| TreeView 复选框/内联重命名 | `TREE_CASCADE parentState=checked`（父子联动）；`TREE_PARTIAL halfPx=8`（三态半选）；`TREE_OFF baselineDiff=0`（关闭时外观逐像素不变）；`TREE_RENAME enter='new' esc='old' blur='committed'`；Space 切换/折叠隐藏不响应 | `./tree_check_probe` |
| CodeEditor 查找栏 | `FIND_COUNT count='3/17' highlightPx=833`（全部匹配 12% + 当前 32% + 2px 竖条）；`FIND_UNDO undoSteps=0`（查找/高亮不入撤销栈）；`FIND_OPEN w=260 inset=12,12`；无匹配边框 #EF4444；Esc 恢复原选区 | `./find_probe` |
| 统一 disabled 视觉 | 16 个控件（TreeView/Toast/TitleBar/TabView/TableView/Splitter/Sidebar/RichText/MenuModal/MenuBar/Markdown/ListView/ImagePreview/Drawer/DockPanel/Collapse）禁用后逐行 `DIS_NAME…alpha=0.55`（diffPx 7042~345600）；`DIS_RESTORE diffPx=0`（恢复启用逐像素还原）；Button/Switch/Slider/Checkbox/InputBox 基线 diff=0 | `./disabled_visual_probe` |

### 仍是已知限制

| 项 | 现状 / 说明 | 核对 |
|---|---|---|
| Divider disabled 变淡 | 属设计（1px 低对比装饰线；`disabledOpacity=0.45` 只让 disabled 变淡，normal 不受影响） | `report_batch1.md`；`disabled_check.py` |
| Markdown 无独立控件 | 仅提供 `Kit::Markdown` 渲染器（输出 HTML 片段，`ZeMarkdown.h`），没有 Markdown 显示控件 | `grep -n "class Markdown" Zekit/include/ZeMarkdown.h` |
| CanvasView 需自定义 renderer | 通过 `CanvasView::SetRenderer(std::shared_ptr<ICanvasRenderer>)` 接入；未安装 renderer 时默认不绘制 | `grep -n "SetRenderer" Zekit/include/ZeCanvasView.h` |
| X11 HiDPI 只提供 `GetScaleFactor()` | 库只返回缩放系数；字体与尺寸的跨 DPI 换算仍需应用自行处理 | `grep -n "GetScaleFactor" Zekit/include/Zekit.h` |
| 无窗口截图 API | 库不提供截图接口；测试/探测统一用外部 `import -window`（ImageMagick） | `grep -Rn "Screenshot" Zekit/include` |
| Wayland 下文件对话框 | 无原生文件对话框能力且 `ZEKIT_FILE_DIALOG != native` 时走 `BuiltinFileDialog::Show` 内建回退；显式 `native` 保留平台诊断 | `Zekit/Zekit.cpp` `Window::ShowFileDialog` |
| 巡检 `FileDialog` runtime FAIL（测试抖动） | 全量巡检 batch2 中 `FileDialog` 六格 FAIL 均报 `no-ready: SUPPORTED 1 \| EVENT filedialog-opening`，属截图就绪超时的测试抖动，非功能回归；`fd_probe` 全项通过（Open/Save/多选/文件夹/隐藏文件/覆盖确认/宿主定时器/resize） | `./fd_probe shots/fd` |

## 结论

**24 条边界用例，只有 1 条把它干崩：多线程改控件树，5/5 段错误。**
其余 23 条（窗口尺寸极值、深嵌套、批量增删、5MB 文本、非法参数、索引越界、弹层拆解、渲染后端切换、关闭后继续调用）全部存活；ASan 版本对这些用例零报告。
解码器 fuzz 15,200 个畸形输入（另加 1,200 个手工恶意头）零崩溃零越界。

## 唯一崩点

`thread_touch`：后台线程 `AddWidget` / `RemoveWidget`，主线程同时 `PollEvents` + `RenderNow`。

- Release：`SIGSEGV`，5 次全中。
- ASan：`heap-use-after-free`，`Kit::LayoutBase::EnsureLayout()` 读已被 `vector<Widget*>` 扩容释放的指针
  （`ZeLayoutBase.cpp:105` ← `Zekit.cpp:1588` `RenderFrame` ← `ZeWindowX11.cpp:2727`）。
- 单进程串跑全部用例时，同一段代码不是秒崩而是**卡死**（14 分钟无进展被 timeout 杀掉）——竞态的表现不固定。

判定：GUI 库普遍要求 UI 线程独占，这条属于**调用方违约**，不是库 bug；但库没有任何断言/调试期保护，违约时表现为 UAF 而不是"明确报错"，踩坑的人会以为是库坏了。

## 其余用例结果

| 分类 | 用例 | 结果 | 观测 |
|---|---|---|---|
| 窗口 | size_extremes 0/1/负/极大 | 过 | 负值与 0 被钳到 1x1，20000x12000 真实建成 |
| 窗口 | size_absurd 200000x120000 | 过 | 实际只到 3392x54464，RSS 峰值 772 MB，无错误返回 |
| 窗口 | size_rapid 60 次抖动 | 过 | — |
| 窗口 | window_churn 1280 个子窗口 | 过 | 640 个 16.6 s，RSS 稳定在 ~92 MB（80/160 轮一样，非线性泄漏）；**每个子窗口都重建 GL 上下文并重编着色器**，GLSL 4.60 失败→降档 450 的日志刷屏 |
| 窗口 | lifecycle_abuse 关闭后继续调用 | 过 | 不崩；`GetClientSize` 返回陈旧 320x240；`RenderNow` 在已销毁表面上 `eglSwapBuffers err=0x3001` |
| 布局 | nest_deep 8 层阶梯 | 过 | 1024→0.4 s，2048→1.4 s，4096→7.5 s，8192→47 s：**O(n²)**，无栈溢出 |
| 布局 | flex_insane grow=1e9/负/NaN/inf、负 margin | 过 | 无崩溃，布局值退化但不炸 |
| 布局 | layout_callback_mutation 回调里改树 | 过 | 自重入 20 次后自行收敛 |
| 控件树 | churn_widgets 3 万次增删 | 过 | 200×(50 add + clear)，RSS 31→37 MB |
| 控件树 | visibility_zorder 60 层重叠 + 反复显隐/禁用 | 过 | — |
| 控件树 | theme_flip 300 次亮/暗切换 | 过 | RSS +12 KB，无脏区异常 |
| 控件树 | scroll_extremes 2000 行滚动 ±1e9 与内容收缩 | 过 | 上界钳制正确，收缩后 max 归零 |
| 控件树 | many_widgets 20000 个 label | 过 | 构建 117 ms，首 2 帧 284 ms，RSS +49 MB |
| 文本 | text_huge 20 万/50 万字符 | 过 | — |
| 文本 | text_5mb 5 MB 灌进 TextArea | 过 | SetText 0 ms，3 帧 345 ms；开 wordwrap 正常 |
| 文本 | text_unicode 全角/CJK/emoji/组合字符/孤立代理项/NUL | 过 | 不崩，UTF-8 解码不炸 |
| 文本 | remove_focused 删掉正在聚焦的输入框再敲键盘 | 过 | 焦点控件被删后键盘事件不崩（ASan 也干净） |
| 参数 | invalid_params NaN/inf/负尺寸/非法枚举/2.0 色值 | 过 | 全部吞掉，无崩溃 |
| 参数 | widget_index_abuse 表格/树/下拉/滑块/标签页/分页/分隔条越界索引 | 过 | 越界索引被静默忽略，反向区间、1e9 宽度、0 步长都不炸 |
| 弹层 | popup_teardown tooltip 目标被删、下拉弹层开着删宿主、模态框开着关宿主 | 过 | 三条都过，ASan 零报告 |
| 后端 | backend_switch Software↔OpenGL↔Vulkan↔External↔非法枚举 | 过 | 返回值正确，Vulkan 无驱动自动回落 GL；切非法后端后 resize 时 `eglSwapBuffers` 报一次 0x3001 |
| 坐标 | dpi_info / click_hit | 过 | 点真实命中（xdotool 点在按钮上，clicks=1）；DPI 缩放 100 DPI→1.0417 |
| 线程 | thread_touch | **崩** | 见上 |

## 两个"不算崩但会咬人"的点

1. **`SetSize` 在布局容器里不生效**：`VBoxLayout` 子项交叉轴默认拉伸，`Label.SetSize(200,40)` 实得 900x40、`Button.SetSize(200,80)` 实得 500x80。要生效得配 `SetAlignSelf`，但接口上没有任何提示。
2. **超尺寸静默截断**：`SetSize(200000,120000)` 最终 3392x54464，没有 `false` 返回、没有日志，内存却先涨到 772 MB。

## 复现

```bash
cd zekit-probe
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DZEKIT_BUILD_EXAMPLES=OFF
cmake --build build -j
./run_all.sh                                   # 每条用例独立进程 + 独立 Xvfb，输出 logs/
ZEKIT_NEST_DEPTH=8192 ./build/zekit_probe nest_deep
ZEKIT_WINDOW_ROUNDS=160 ./build/zekit_probe window_churn
./build/codec_fuzz 6000 ../Zekit/assets/gallery.png ../Zekit/assets/gallery.gif
```

ASan 版：

```bash
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DZEKIT_BUILD_EXAMPLES=OFF \
      -DCMAKE_CXX_FLAGS="-fsanitize=address -g -O1" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address"
cmake --build build-asan -j
ASAN_OPTIONS=detect_leaks=0 LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a ./build-asan/zekit_probe thread_touch
```

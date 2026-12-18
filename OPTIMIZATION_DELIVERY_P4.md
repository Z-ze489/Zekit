# Zekit 深度优化 · P4 阶段交付报告（交互能力补齐、视觉层级与一致性收口）

> 日期：2026-12-18　|　分支：`perf/optimize-2026`　|　基线 tag：`base-before-optimize`
> 环境：Linux x64 / Ubuntu 22.04 / GCC 11 / Xvfb 评测机显示环境 `:98` + Mesa 软件 GL（Vulkan 无驱动自动回落 OpenGL；`DISPLAY=:98 LIBGL_ALWAYS_SOFTWARE=1`）
> 验证资产：仓库外 `../_verify/widgets/`（9 个新增探针、`fd_probe`、`regress_all.sh`、巡检 `report_batch2.md`）；仓库内文档 `RESULTS.md`、`README.md`、`README.zh-CN.md`。
> 本阶段共 9 个提交（`2888730` → `480dd40`），全部位于 `perf/optimize-2026`，每条均可 `git show <hash>` 核对。

## 一、概述

P3 已收口渲染性能、窗口/模态基础修复与状态色统一；P4 不碰渲染主路径指标，聚焦用户直接感知的控件能力与一致性，按交付顺序完成 9 轮：

- **交互能力补齐**：Pagination 折叠/对齐/宽度自适应、TableView 表头三态排序与比较器、TreeView 三态复选框与内联重命名、CodeEditor 查找栏（Ctrl+F）及 TextEditBase 查找原语。
- **编辑体验补齐**：InputBox / TextArea / CodeEditor 统一撤销/重做，双击选词、按词移动/删除、文档首尾、连续退格合并撤销。
- **视觉与层级**：ModalDialog 遮罩、按钮主次、间距、关闭按钮热区、焦点环；修 Button 聚焦态 hover 不加深的状态解析。
- **键盘与可达性**：Modal 键盘闭环（焦点移入/内部循环/Enter·Esc/归还/嵌套）。
- **一致性与状态**：16 个此前 disabled 与 normal 逐像素相同的控件统一 `alpha=0.55` 淡出，内置 disabled 配色控件保持原基线。

验收口径：探针输出可复核、默认路径像素基线不回归、`regress_all.sh` 末行 `REGRESS_ALL pass=34 fail=0`、gallery 独立构建通过。

### 提交一览

| 顺序 | 提交 | 主题 | 主要文件 |
|---:|---|---|---|
| 1 | `2888730` | Pagination 折叠窗口/宽度自适应/居中/键盘页码语义/焦点环 | `ZePagination.*`、`ZeItemStripBase.*`、`Demo.cpp` |
| 2 | `b0b4531` | TableView 表头三态排序 + 指示箭头 + 行身份跟随 + 自定义比较器 | `ZeTableView.*`、`Demo.cpp` |
| 3 | `360112c` | TextEdit 撤销/重做（InputBox / TextArea / CodeEditor 统一） | `ZeTextEditBase.*`、`Demo.cpp` |
| 4 | `abbfa4c` | TextEdit 双击选词 / 按词移动删除 / 文档首尾 / 退格合并撤销 | `ZeTextEditBase.*` |
| 5 | `5f54e4c` | 模态键盘闭环——焦点移入/内部循环/Enter/Esc/归还/嵌套 | `ZeModalDialog.cpp`、平台窗口通道 |
| 6 | `84caadd` | Modal 视觉与层级 + 修 Button hover 状态解析 | `ZeModalDialog.*`、`ZeButton.*`、`ZeBuiltinFileDialog.cpp` |
| 7 | `d5767d0` | TreeView 三态复选框（父子联动/键盘）+ 内联重命名 | `ZeTreeView.*` |
| 8 | `1294071` | CodeEditor 查找栏（Ctrl+F）+ TextEditBase 查找原语 | `ZeCodeEditor.*`、`ZeTextEditBase.*` |
| 9 | `480dd40` | 统一 disabled 视觉——16 个控件禁用后可感知 | `ZeWidget.h`、`ZeTheme.h`、`ZeFrameCollector.*`、15 个头文件 |

## 二、9 轮清单（症状 / 修法 / 验收数据 / 复验命令）

> 以下命令均在 `../_verify/widgets/` 执行；先设置 `cd /home/user/Doubao/chats/38461044498177538/Zekit && export DISPLAY=:98 LIBGL_ALWAYS_SOFTWARE=1`。探针链接 `build/linux-release/libZekit.a`，过期时由 `regress_all.sh` 自动重编。

### 1. Pagination 折叠/对齐/键盘（`2888730`）
- **症状**：默认 `maxButtons=7`、页码槽 5，20 页第 5 页只显示 `< 1 … 5 … 20 >`；整条左对齐，宽容器中贴左（centerErr≈256）；→ 从第 5 页直接跳 20、← 跳 1、End 到 2，不符合上一页/下一页/首末页直觉。
- **修法**：默认 `maxButtons 7→9`（不含箭头，页码槽 5→7），当前页 ±2 连续区间；`SetAlign(Left/Center/Right)` 默认居中；新增 `ItemStripBase::stripContentOffset`/`beforeStripGeometry` 让几何、命中与绘制共用偏移；按可用宽度收敛槽位预算（240px 不越界）；`OnKeyPress` 改为页码语义（←/PageUp、→/PageDown、Home/End），边界钳制不发回调；整条 2px primary 焦点环（对比 4.94），去掉当前页底部细线。
- **验收数据**：
  - `PAG_ITEMS pages=20 page=5 width=700 labels=‹|1|…|4|5|6|7|8|…|20|›`
  - `PAG_GEOM width=700 inkL=220.2 inkR=519.8 centerErr=0.00`
  - `PAG_KEY right=6 left=5 home=1 end=20 cbPerPress=1`；`PAG_KEY_CLAMP leftAtHome=1 cbDelta=0`
  - `PAG_FOLD pages=120 page=57 width=700 labels=‹|1|…|55|56|57|58|59|…|120|›`；`PAG_FOCUS ring=1 contrast=4.94`；`PAG_THEME dark bg=#0B1220 ink=#E6EDF7`
  - Breadcrumb / Steps / Sidebar light normal 与历史基线逐像素 diff=0。
- **复验**：`../_verify/widgets/pag_probe`（截图 `shots/pagination/`）。

### 2. TableView 三态排序与比较器（`b0b4531`）
- **症状**：表头点击不消费、无排序能力（`TABLE_HEADER_CLICK consumed=0 sort_implemented=0`）；直接排序显示行会让选中行错位到另一条数据。
- **修法**：表头点击三态 `Asc → Desc → None`（None 恢复原始顺序）；新增 `SetSortingEnabled(bool)`（默认 true）/`isSortingEnabled`/`SetColumnSortable`/`isColumnSortable`/`SetColumnComparator`/`ClearColumnComparator`/`SetOnSortChanged(SelfAction2<int,bool>)`；内部 `order_` 映射规范行序并 `stable_sort`，选中行跟随同一数据；表头标题右 6px 处 8×5px 实心三角指示；默认比较器优先数值（`strtod` 全消费），否则不区分大小写字典序（相等回退区分大小写）；列宽拖拽命中 ±5→±4px，拖拽不触发排序。
- **验收数据**：
  - `TABLE_SORT click=asc col=1 first='Item-0' second='Item-1' third='Item-10'`
  - `TABLE_SORT_TOGGLE asc=1 thenDesc=1 thenNone=1 restoredFirst='Row 0'`
  - `TABLE_SORT_NUMERIC input='10,9,2' asc='2,9,10' desc='10,9,2'`；`TABLE_SORT_STABLE keys='b,b,a' order='b#0,b#1,a#2'`
  - `TABLE_SORT_SELECT selBefore=5 selAfter=45 userDataAfter='id-5' same=1 scrollY=0`
  - `TABLE_SORT_RESIZE pressAtBoundary=1 moved=1 width0 100.0->140.0 sortEvents=0`
  - `TABLE_SORT_INDICATOR col=1 dir=asc inkPx=24 clearWhenNone=1`；`TABLE_SORT_DISABLED colSortableOff=1 consumed=0`；`TABLE_SORT_THEME dark arrowInk=#E6EDF7`
- **复验**：`../_verify/widgets/table_sort_probe`（截图 `shots/table_sort/`）。

### 3. TextEdit 统一撤销/重做（`360112c`）
- **症状**：InputBox / TextArea / CodeEditor 均无撤销/重做，误操作无法回退，三类控件行为不统一。
- **修法**：`TextEditBase` 实现全文+光标+选区快照历史：新增 `Undo`/`Redo`/`canUndo`/`canRedo`/`ClearUndoHistory`/`SetUndoLimit`（默认 100）及 `InsertText`/`AppendText`；Ctrl+Z 撤销，Ctrl+Shift+Z / Ctrl+Y 重做；只读或不可用时消费按键但不改文本；连续输入间隔 <500ms 且无光标/选区变化时合并；`SetText`/`Clear` 清空双栈；撤销后再编辑清空重做栈；IME 组合期不记录。
- **验收数据**：
  - `UNDO run='hello' steps=1 undo=1 text=''`；`UNDO paste undo=1`；`UNDO cutSelection undo=1 selStart=1 selEnd=3`
  - `UNDO redo stack=1 text='abc' redoAfterEdit=0`；`UNDO limit set=5 depth=5 canUndoOldest=1`
  - `UNDO caret before=5 after=5`；`UNDO readonly ctrlZ=0 textUnchanged=1`；`UNDO empty noCrash=1`；`UNDO setText clears=1`
  - `UNDO class inputbox=1 textarea=1 codeeditor=1`；`UNDO perf 100KB steps=100 ms≈1.3`（commit 1.36ms，:98 复跑 1.45ms）
- **复验**：`../_verify/widgets/undo_probe`。

### 4. TextEdit 词级键位与合并退格（`abbfa4c`）
- **症状**：只能逐字符操作；连续退格每字符各占一步撤销；双击不选词。
- **修法**：双击选词（Unicode 空白/标点边界，相邻同字符 CJK 聚合），三击整行，双击后拖动按词扩展；Ctrl+←/→ 按词移动、Ctrl+Shift+←/→ 扩展、Ctrl+Backspace/Delete 按词删除；Ctrl+Home/End 文档首尾、Ctrl+Shift+Home/End 扩展；连续 Backspace/Delete 500ms 合并为一步撤销；只读、IME 组合态不产生变更；三类编辑控件一致。
- **验收数据**：
  - `TK_DBLCLICK word='beta' selStart=6 selEnd=10`；`TK_TRIPLE line='alpha beta gamma' selStart=0 selEnd=16`；`TK_DBLDRAG sel='beta gamma'`
  - `TK_WORDMOVE ctrlRight=6 ctrlLeft=0 ctrlShiftRight=6`
  - `TK_WORDDEL ctrlBackspace text='alpha ' ctrlDelete text='alpha gamma'`
  - `TK_DOC ctrlEnd=16 ctrlHome=0 ctrlShiftHome sel=0..16`；`TK_UNDO backspaceRun=1 depth=1 text='abc'`
  - `TK_READONLY dbl=0 keys=0 textUnchanged=1`；`TK_IME composingKeys=0`；`TK_CLASS inputbox=1 textarea=1 codeeditor=1`
- **复验**：`../_verify/widgets/textkeys_probe`（截图 `shots/textkeys/`）。

### 5. ModalDialog 键盘闭环（`5f54e4c`）
- **症状**：Show 后 focusedWidget 仍是背景 InputBox（600 帧全部），背景画光标与焦点环；Tab 失效，按钮不可 Tab/Enter，键盘用户只能 Esc。
- **修法**：打开时保存并清空宿主焦点，按 `defaultButton → primary → 首个可聚焦控件 → 内容容器` 移入；`HostBlockFilter` 吞掉背景按键；Tab/Shift+Tab 框内循环 wrap；Enter 在焦点链含 `TextEditBase` 时放行字段 Submit，否则触发默认/primary 按钮；Esc 关闭并归还焦点；嵌套模态压栈挂起下层焦点、逐层恢复；新增 `Window::Activate()` 平台通道（X11 `_NET_ACTIVE_WINDOW`+`XRaiseWindow` / Win32 `SetForegroundWindow`）。
- **验收数据**：
  - `MK_OPEN focusInDialog=1 bgFocus=0`；`MK_TAB cycle=3 wraps=1 stayedInside=1`；`MK_SHIFTTAB prev=1 stayedInside=1`
  - `MK_ENTER fired=1 which='OK'`；`MK_ENTER_IN_FIELD fieldSubmit=1 dialogClosed=0`
  - `MK_ESC closed=1`；`MK_RESTORE focusBack=1 widget='bg-input'`
  - `MK_NESTED top=1 afterCloseTop=child afterCloseAll=bg`；`MK_BGPAINT focusRingOnBg=0 caretOnBg=0`
- **复验**：`../_verify/widgets/modal_keys_probe`（截图 `shots/modal_keys/`）。

### 6. ModalDialog 视觉层级 + Button hover（`84caadd`）
- **症状**：遮罩偏重、按钮无主次、字体/间距拥挤、关闭 X 热区 44px 且红 hover、焦点环在实心蓝按钮上不可见；Button 的 `Focused 先于 Hover` 导致聚焦按钮悬停不加深。
- **修法**：遮罩 `rgba(2,6,23,0.32)` 全窗覆盖（宿主 `#FFFFFF→#AEAFB4`），点击遮罩默认不关闭并新增 `SetCloseOnScrim`；默认按钮 primary 实心自然宽、其余 ghost（`#F8FAFC`+`#CBD5E1` 边），右对齐、间距 8、右边距 20、距卡底 16，<360px 折两行；卡片 padding 16/16/20/20、标题栏 34→50；关闭 X 26×26 热区距右/上 12px、12px 线条、hover 8% 前景；焦点环 2px primary 外 + 2px 白内描边；共享 `modalDialog` token，FileDialog 同步；dark 走主题；`FrameCollector::AddRectUnclipped` 支持折行焦点环越界。Button 状态顺序改为 `Disabled > Pressed > Hover > Focused > Normal`，按住态不叠焦点环。
- **验收数据**：
  - `MVD_SCRIM before=#FFFFFF after=#AEAFB4 ratio=0.69 covers=1 closeOnScrim=0`
  - `MVD_BTN primary='OK' fill=#2563EB ghost='Cancel' fill=#F8FAFC border=#CBD5E1`
  - `MVD_BTN_GEOM ok='72x34' cancel='77x34' gap=8 rightPad=20 rowGap=8`；`MVD_NARROW width=300 rows=2 overflowPx=0 ellipsis=0`
  - `MVD_PAD top=16 bottom=16 left=20 right=20 titleGap=12 btnGap=20 closeX=12,12`
  - `MVD_FOCUS button='OK' ringContrast=5.17 ringPx=812`
  - Button light/dark normal/hover/pressed/disabled 与 `shots/batch2` 基线逐像素 diff=0（hover `#1D4ED8`、pressed `#1E40AF`、disabled `#94A3B8`）；`states2 PASS`。
- **复验**：`../_verify/widgets/modal_visual_probe`；`../_verify/widgets/button_fix_probe`；`python3 ../_verify/widgets/states2_check.py shots/states2`。

### 7. TreeView 三态复选框与内联重命名（`d5767d0`）
- **症状**：TreeView 只有展开/折叠/选择/键盘，无复选框与内联编辑接口（旧探针 `TREE_CHECKBOX api=0`、`TREE_EDIT api=0`）。
- **修法**：`SetCheckable(bool)`（默认 false，关闭时外观逐像素不变）、`SetNodeChecked(id,bool,cascade)`/`isNodeChecked`/`nodeCheckState(Unchecked|Checked|Partial)`；16×16 方框 + 6px 间距随缩进，点击热区只切勾选不改选中行；父 cascade 向下全量，子变化自动推导父 Partial（三态横杠），Space 切换，折叠隐藏不响应，`SetOnNodeChecked` 仅用户路径；内联重命名 `SetRenamable`/`BeginRename`/`isRenaming`/`renamingNode`，双击或 F2 进入（InputBox 预填全选），Enter 提交（空文本回退）、Esc 取消、失焦提交，`SetOnNodeRenamed`；重命名期间方向键/空格不触发选择或勾选；只读时 `SetRenamable` 无效；`CheckState` 增加 `Partial = Indeterminate` 别名。
- **验收数据**：
  - `TREE_OFF baselineDiff=0`；`TREE_CHECK api=1 checkable=1 boxPx=16 gap=6`
  - `TREE_CLICK_HOTSPOT checked=1 selectionUnchanged=1 rowHitSelects=1`
  - `TREE_CASCADE parent=0 children=3 allChecked=1 parentState=checked`；`TREE_PARTIAL childOff=1 parentState=partial halfPx=8`
  - `TREE_KEY space=1 hidden=0 cb=2`；`TREE_DARK boxInk=#3b82f6 text=#e6edf7`
  - `TREE_RENAME dbl=1 prefill=1 enter='new' esc='old' blur='committed'`；`TREE_RENAME_KEYS arrowsBlocked=1 spaceBlocked=1`
- **复验**：`../_verify/widgets/tree_check_probe`（截图 `shots/tree_check/`）。

### 8. CodeEditor 查找栏（`1294071`）
- **症状**：CodeEditor 无查找能力；若用文本修改做高亮会污染内容与撤销栈。
- **修法**：`TextEditBase` 新增 `MatchRange`/`FindMatches(needle, caseSensitive)`/`SetMatchHighlights(all,current)`/`ClearMatchHighlights`/`SelectRange`，不改文本、不入撤销栈；CodeEditor 内建查找栏：Ctrl+F 打开并聚焦（再按只聚焦），Esc 关闭并恢复原选区；260px 输入框 + `3/17` 计数 + Aa 开关 + 上一个/下一个 + 关闭 X，距右/上 12px，`surface@0.94` 卡 + 1px 边；全部匹配 primary@12%、当前 primary@32% + 左侧 2px 竖条，自动滚动到可见；无匹配 `0/0` 且输入框边 `#EF4444`；输入即时查找，Enter/Shift+Enter 循环；UTF-8 按字符边界匹配（`SelectRange(0,6)` 选中"你好"）。
- **验收数据**：
  - `FIND_OPEN bar=1 w=260 inset=12,12 focusInField=1`
  - `FIND_COUNT needle='ab' count='3/17' highlightPx=833`
  - `FIND_NEXT from=3 to=4 scrolled=1`；`FIND_PREV wrap=1 to=17`
  - `FIND_NOMATCH needle='zzz' count='0/0' border=#EF4444`；`FIND_CASE sensitive=1 count=3`
  - `FIND_CLOSE highlights=0 selectionRestored=1`；`FIND_UNDO undoSteps=0`
- **复验**：`../_verify/widgets/find_probe`（截图 `shots/find/`）。

### 9. 统一 disabled 视觉（`480dd40`）
- **症状**：巡检 `report_batch2` 记录 16 个控件 disabled 与 normal 逐像素相同（diff=0）：TreeView/Toast/TitleBar/TabView/TableView/Splitter/Sidebar/RichText/MenuModal/MenuBar/Markdown/ListView/ImagePreview/Drawer/DockPanel/Collapse。
- **修法**：`FrameCollector` 新增 `PushAlpha`/`PopAlpha`（固定 32 层栈，绘制期零堆分配）；`Widget` 新增虚函数 `fadesWhenDisabled()`（默认 false，自带 disabled 配色的控件天然 opt-out）；`Theme` 新增 `disabledContentOpacity=0.55`（与既有 `disabledOpacity` 分离）；`paintTree` 集中处理并传播到子树，但不改变子控件自身 enabled 状态；15 个头文件各加 1 行 override。
- **验收数据**：
  - 16 行 `DIS_NAME=<控件> light diffPx=<7042..345600> alpha=0.55`；`DIS_DARK alpha=0.55`；`DIS_RESTORE diffPx=0`
  - `DIS_BASELINE_DIFF Button=0 Switch=0 Slider=0 Checkbox=0 InputBox=0`（未二次变淡）
  - `DIS_KEYS disabled=0 focusSkip=1`；`DIS_PERF flat20_ms=0.007`
  - 巡检重跑：no-disabled 计数 10→0；warn 格 65→35。
- **复验**：`../_verify/widgets/disabled_visual_probe`（截图 `shots/disabled_visual/`）。

## 三、分组汇总

### 3.1 交互能力补齐
| 控件 | 新增能力 | 关键 API | 探针 |
|---|---|---|---|
| Pagination | 7 页码槽折叠、宽度自适应、左/中/右对齐、页码语义键盘、整条焦点环 | `SetMaxButtons`/`SetAlign`/`SetShowEdges`/`SetShowArrows` | `pag_probe` |
| TableView | 三态排序、指示三角、行身份跟随、默认数值/字典序比较器、自定义比较器、排序回调 | `SetSortingEnabled`/`SetColumnSortable`/`SetColumnComparator`/`ClearColumnComparator`/`SetOnSortChanged` | `table_sort_probe` |
| TextEditBase | 撤销/重做、合并输入、上限与清空、公开编辑入口、查找原语 | `Undo`/`Redo`/`SetUndoLimit`/`InsertText`/`AppendText`/`FindMatches`/`SetMatchHighlights`/`SelectRange` | `undo_probe`、`find_probe` |
| TreeView | 三态复选框、父子联动、Space 切换、内联重命名 | `SetCheckable`/`SetNodeChecked`/`nodeCheckState`/`SetRenamable`/`BeginRename`/`SetOnNodeRenamed` | `tree_check_probe` |
| CodeEditor | 内建查找栏、匹配高亮、自动滚动、无匹配红框 | `OpenFindBar`/`CloseFindBar`/`FindNext`/`FindPrev`/`ToggleFindCaseSensitive`/`FindCountText` | `find_probe` |

### 3.2 视觉与层级
ModalDialog 全窗遮罩（宿主亮度比 0.69）、primary/ghost 按钮层级与折行（`72x34`、间距 8、右边距 20）、卡片内边距与标题栏 50px、关闭 X 26×26 距 12px、实心按钮双层焦点环 5.17；共享 `modalDialog` token 让 FileDialog 同步。Button 状态顺序改为 `Disabled > Pressed > Hover > Focused > Normal`，聚焦时悬停加深且常规态与历史基线 diff=0。16 个控件统一 `alpha=0.55` 淡出、恢复 `diffPx=0`，内置 disabled 配色控件基线 diff=0。Pagination 居中 `centerErr=0.00`、焦点环 4.94；TreeView 关闭复选框 `baselineDiff=0`。

### 3.3 键盘与可达性
Modal 焦点闭环：`focusInDialog=1 bgFocus=0`、Tab 内循环 `wraps=1 stayedInside=1`、Shift+Tab 一致、Enter `which='OK'`、文本框内 Enter 走 Submit 不关框、Esc 关闭归还焦点、嵌套逐层恢复、背景不绘焦点环/光标。Pagination 页码键位语义正确、边界 `cbDelta=0`、禁用不响应；TreeView Space 切换、重命名期间方向键/空格拦截；CodeEditor Ctrl+F/Enter/Shift+Enter/Esc 全通且不入撤销栈；TextEdit Ctrl+Z/Y、Ctrl+←/→、Ctrl+Backspace/Delete、Ctrl+Home/End、只读/IME 语义一致。

### 3.4 一致性与状态
三类编辑控件统一撤销与词级键位（`UNDO class`/`TK_CLASS` 全 1）；`fadesWhenDisabled()` 作为 opt-in 契约，`disabledContentOpacity=0.55` 与 `disabledOpacity=0.45` 分离，不改 P3 基线；Modal 与 FileDialog 共用视觉 token；巡检 no-disabled 10→0，warn 65→35；`Demo.cpp` 已同步 Pagination 居中+`SetMaxButtons(9)`、TableView `SetSortingEnabled(true)`、TextArea 撤销注释、TreeView 复选框/重命名、CodeEditor 查找栏示例，ToolBar/TabView/TableView/Pagination 示例确认存在。

## 四、验证口径

### 4.1 探针清单（`../_verify/widgets/`）
| 探针 | 必须核对的关键行 |
|---|---|
| `pag_probe` | `PAG_ITEMS … labels=‹\|1\|…\|4\|5\|6\|7\|8\|…\|20\|›`、`PAG_GEOM centerErr=0.00`、`PAG_KEY right=6 left=5 home=1 end=20` |
| `table_sort_probe` | `TABLE_SORT_SELECT selBefore=5 selAfter=45 userDataAfter='id-5' same=1`、`TABLE_SORT_RESIZE … sortEvents=0` |
| `undo_probe` | `UNDO run='hello' steps=1`、`UNDO limit depth=5`、`UNDO perf 100KB steps=100 ms≈1.3` |
| `textkeys_probe` | `TK_DBLCLICK selStart=6 selEnd=10`、`TK_WORDDEL text='alpha '`、`TK_UNDO depth=1` |
| `modal_keys_probe` | `MK_OPEN focusInDialog=1 bgFocus=0`、`MK_TAB wraps=1`、`MK_ENTER which='OK'` |
| `modal_visual_probe` | `MVD_SCRIM ratio=0.69`、`MVD_BTN_GEOM ok='72x34'`、`MVD_FOCUS ringContrast=5.17` |
| `tree_check_probe` | `TREE_CASCADE parentState=checked`、`TREE_PARTIAL halfPx=8`、`TREE_OFF baselineDiff=0` |
| `find_probe` | `FIND_COUNT count='3/17' highlightPx=833`、`FIND_UNDO undoSteps=0` |
| `disabled_visual_probe` | 16 行 `DIS_NAME=…alpha=0.55`、`DIS_RESTORE diffPx=0` |
| `fd_probe` | `FD_NAV`、`FD_SAVE exists_prompt=1`、`FD_PICKFOLDER`、`ctrl_select=1`、`toggle=1`、`host_timer=1` |

### 4.2 回归入口
```bash
cd /home/user/Doubao/chats/38461044498177538/Zekit
export DISPLAY=:98 LIBGL_ALWAYS_SOFTWARE=1
cmake -S examples/gallery -B /tmp/gb11 && cmake --build /tmp/gb11 -j4
../_verify/widgets/regress_all.sh
```
- **期望**：gallery 构建零错误；回归末行 `REGRESS_ALL pass=34 fail=0`（退出码 0），覆盖 13 控件 light normal 像素基线、静止帧、`mutate` 逐位一致、12 个模态场景、34 个焦点环、菜单键盘、Toast 间距、标题居中。
- **环境**：本轮验收在 `DISPLAY=:98` 执行；`RESULTS.md` 首部沿用历史 `:99` 记录，两者均为 Xvfb + Mesa 软件 GL，探针行为一致。

### 4.3 巡检结论
- `report_batch2.md`：59 控件、354 格；本轮后 no-disabled 10→0、warn 65→35。
- **FileDialog 六格 runtime FAIL**：日志均为 `no-ready: SUPPORTED 1 | EVENT filedialog-opening`，属对话框架构等待截图就绪超时的测试抖动，不是功能回归；独立 `fd_probe` 全项通过，已在 `RESULTS.md` 已知限制表记录。
- **3 个既有误报/非缺陷**（按约定不改库样式）：
  1. `Divider` light disabled：1px 装饰线在 `disabledOpacity=0.45` 下变淡/消失被判 blank，属低对比装饰线设计取舍。
  2. `Markdown` dark 三态：用 RichText 替身呈现 `Kit::Markdown` 输出，文字贴左被判 clip；人工实测墨迹 x∈[30,316]、四边 2px 内无墨迹，属误报。
  3. `CanvasView` 六格：未安装 `ICanvasRenderer` 时默认不绘制被判 blank，属预期接口约定。
- 其余 WARN 多为展示型控件本无 hover，或 disabled 对比度按口径降级记录（设计取舍）。

## 五、残余风险与已知限制

1. **FileDialog 巡检抖动**：gallery 巡检依赖外部截图判就绪，模态打开与 `import -window` 存在时序竞争，偶发 `no-ready` 超时；功能由 `fd_probe` 覆盖。后续可给 gallery 加"对话框已绘制"就绪事件或延长 settle，不改控件。
2. **评测机显示环境 `:98`**：本轮探针与回归均在 `:98` 验证（历史文档记 `:99`）；两者同为 Xvfb + Mesa 软件渲染，但窗口标题/截图时序可能有细微差异。复跑前确认 Xvfb 存活并导出 `LIBGL_ALWAYS_SOFTWARE=1`；Keyboard 焦点归还探针（`MK_RESTORE`、`Window::Activate()`）依赖窗口聚焦策略。
3. **巡检 3 个既有误报**：`Divider`/`Markdown`/`CanvasView` 已在 4.3 说明，不为迎合口径改库；若后续调整 `audit.py` 或替身实现，应同步更新报告，避免被误读为新回归。
4. **disabled 对比度属设计取舍**：`disabledContentOpacity=0.55` 整体淡出，禁用态对比度必然低于 normal，巡检 disabled 对比度 WARN 按既有口径降级记录，不以 WCAG 4.5 为目标；输入类控件 opt-out 避免二次叠加。若需更强"不可用"表达可调 token，但需接受可读性下降。
5. **查找匹配复杂度**：每次输入全量 `FindMatches` 为 O(n)，100KB 级流畅，MB 级建议后续加防抖/行索引增量匹配。
6. **撤销快照内存**：保存全文+光标+选区，默认 100 步；MB 级大文本连续编辑内存会放大，后续可改区间差分。
7. **TreeView 重命名诊断**：`RenameEditor` 作为 `TreeRow` 子控件触发一次"非布局容器装子控件"提示（几何手动摆放），不影响功能，可后续改挂载点或标自布局。
8. **Modal 遮罩默认不关闭**：防误触，需点击遮罩关闭时显式 `SetCloseOnScrim(true)`。
9. **TableView 列宽边界**：边界命中 ±4px 以避免与点击排序冲突；极窄列点击区域受限，后续可统一最小列宽约束。

## 六、下一步建议

1. **巡检稳定性**：为 `_verify/widgets/gallery.cpp` 增加模态/浮层就绪握手，消除 FileDialog 抖动；把 3 个既有误报写成显式白名单并标注原因。
2. **大文本编辑**：CodeEditor 查找加查询防抖与行索引增量匹配；评估撤销快照改区间差分以降低内存峰值。
3. **Modal 与输入法**：补 IME 焦点切换回归（Enter 提交与中文候选确认边界）及模态期间滚轮/悬停屏蔽确认。
4. **TableView 数据模型**：暴露排序状态查询（当前列/方向）、多列排序或外部数据源回调，并补最小列宽约束。
5. **TreeView 编辑闭环**：补重命名的 IME/超长省略/滚动、三态全选/反选 API 及更大数据量性能测试。
6. **统一 disabled 表达**：梳理尚未接入 `fadesWhenDisabled()` 的展示型控件，明确淡出范围并纳入主题 token 文档。
7. **文档与示例**：把 P4 验收命令并入手册"验证"章节，gallery 为 Modal 键盘闭环、TableView 排序指示器各补交互说明。

## 七、附录：文档与示例同步记录

| 文件 | 变更 |
|---|---|
| `RESULTS.md` | "已修复"追加 9 行（数值来自探针真实输出）；已知限制删除 `TreeView 无复选框/内联编辑接口`；新增 `巡检 FileDialog runtime FAIL（测试抖动）` 一行 |
| `README.md` | "Recently added APIs" 追加 6 条：Pagination 对齐/折叠、TableView 排序/比较器、TextEdit 撤销重做、TreeView 复选框/重命名、CodeEditor 查找、`fadesWhenDisabled` |
| `README.zh-CN.md` | "最近新增的 API" 追加对应 6 条 |
| `examples/gallery/Demo.cpp` | TreeView 补 `SetCheckable`/`SetRenamable`/`SetNodeChecked`（3 行）；CodeEditor 补查找栏说明与 `OpenFindBar()`（3 行） |
| `OPTIMIZATION_DELIVERY_P4.md` | 本文件（未提交，工作区变更） |

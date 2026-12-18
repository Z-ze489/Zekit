# Zekit 深度优化 · P3 阶段交付报告（P2 之后 12 轮收口）

> 日期：2026-12-18　|　分支：`perf/optimize-2026`　|　基线 tag：`base-before-optimize`
> 环境：Linux x64 / Ubuntu 22.04 / GCC 11 / Xvfb `:99` + Mesa 软件 GL（Vulkan 无驱动自动回落 OpenGL）
> 验证资产：仓库外 `../_verify/widgets/`（控件探针、截图、`regress_all.sh`）与 `../_verify/probe/`（`frame_probe`、`size_probe`、`modal_probe3`、`popup_probe`、`textclip_probe4`、`toast_probe2`、`timer_probe2`、`icon_probe` 等）；ASan 报告见 `../_verify/widgets/asan_report.md`。
> 本轮所有条目的探针命令默认先执行：
> ```bash
> cd /home/user/Doubao/chats/38461044498177538/Zekit
> export DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1
> cmake --build build/linux-release -j4
> # frame_probe / size_probe / modal_probe3 / popup_probe / textclip_probe4 等在 ../_verify/probe/
> # toolbar_probe / tab_probe / splitter_probe / sidebar_probe / focus_probe / modal_probe 等在 ../_verify/widgets/
> ```

## 一、结论与指标表

| 指标（1024x768，Release） | 改动前 | 改动后 | 说明 |
|---|---:|---:|---|
| 静止帧（300 Label，全量重绘路径） | 9.2 ms/帧 | **0.003 ms/帧** | 早退不遍历树、不上传、不交换缓冲 |
| 4096 层嵌套静止帧 | 0.54 ms/帧 | **0.005 ms/帧** | 同时 `PopClip` 由 O(n) 降为 O(1) |
| `RequestRedraw()` 全量失效（2 万控件） | 0.23 ms/次 | **O(1)**（2000 次共 0.039 ms） | 惰性代次失效，不再整树标脏 |
| 2 万 Label 首次构建 | 122.7 ms | **55.7 ms** | `Themes::EnsureContrast` 按颜色位模式 memo |
| `Themes::Light()` / `Themes::Dark()` 各 2000 次 | 6.266 / 2.734 µs/次 | **1.571 / 1.607 µs/次** | 首次 40 步二分结果缓存，逐位等价 |
| Button light disabled 文字对比度 | 1.86 | **2.608**（前景 `#505D70`） | dark disabled 2.955 不变；normal 像素 diff=0 |
| 通知期间宿主定时器与 CPU | 300–2400 ms 定时器拖到 6363 ms；CPU 142–152% | **残差 0 ms；CPU 6.3%** | NotifierToast 重绘 8767 → 23 次 |
| Toast 关闭按钮净距（short/medium/long） | 162 / 12 / 20 px | **162 / 26 / 20 px** | 三档均 ≥12 px |
| ModalDialog 高度（short / fourButtons） | 220 / 220 px | **132 / 172 px** | `FitModalContent` 按内容增高/收缩 |
| ToolBar More 图标 | 纯蓝方块、无可见字形 | **3 点图标 13.2px，glyphInk=36px** | 次级样式：`bg=255,255,255`，`hoverBg=209,216,224` |
| ToolBar Wrap 行距 / `barH` | 行间 0 px（视觉约 3px）/ 76 px | **8 px / 84 px** | 两行行高均 32 px，与单行一致 |
| TabView 横向溢出 | 末页签不可达 | **`scrollOffset` 0→428，末项可见 64px** | 两侧滚动按钮 + 滚轮 + 键盘保可见 |
| 内建文件对话框 | 无 zenity/kdialog 时 `Show*` 直接失败 | **自动回退内建对话框** | `ZEKIT_FILE_DIALOG=auto|builtin|native` |
| 20 分钟 soak（release） | — | **RSS +2.16%，空闲 60s 绘制增量 1** | ASan 全程 0 报告 |
| 回归矩阵 | — | **`REGRESS_ALL pass=34 fail=0`** | atoms/inputs light normal diff=0 |

## 二、12 轮做了什么（按交付顺序）

| 轮次 | 主题 | 主要提交 / 文件 | 收口内容 |
|---:|---|---|---|
| 1 | 性能收尾与 RESULTS 提示 | `6cbe610`、`0130533` | 静止帧早退/后置跳过、`RequestRedraw` O(1)、`PopClip` O(1)、三条一次性提示（交叉轴拉伸 / 窗口钳制 / 非 UI 线程改树） |
| 2 | 窗口/模态生命周期 | `0130533`、`modal_fix` | 程序化 `Close()` 不可否决、模态会话栈、cancel/default 按钮、尺寸钳制延迟校验（5 帧 + 100ms） |
| 3 | 控件状态色巡检 | `cf482c7`、`batch1b` | Checkbox/Radio/Switch/Slider/Rating/Breadcrumb/Pagination/Steps 状态色与焦点/禁用；ComboBox `combo.text` 补齐 Pressed/Loading |
| 4 | 图标、禁用表达与主题性能 | `439129a` | Sparkles 几何修正、9 个展示型控件整体禁用透明度（`disabledOpacity`）、Button disabled 对比度、`EnsureContrast` memo |
| 5 | 通知系统 | `d413c98` | NotifierToast 文字不显示（纹理 sink + 0x0 布局 + 折行）、宿主定时器饥饿与 ~1500fps 空转、Custom 锚点钳制 |
| 6 | 文本溢出与浮层 | `0594a43` | Button/Checkbox/RadioButton/Breadcrumb 统一省略；ComboBox 翻转与滚动、日历缺字（`PostWake`）、ColorPicker 阴影边距 |
| 7 | 窗口/标题栏 | `2ac5fe7` | 标题居中、双击标题空白区最大化（拖动阈值 4px）、最大化对齐 `_NET_WORKAREA` |
| 8 | 数据与编辑控件 | `249422f` | TableView 暗色/斑马纹/列宽拖拽、TreeView 9 个缺失 setter 补齐、编辑区内边距、CodeEditor 行号列、`Loading::SetSize` 遮蔽 |
| 9 | 焦点链、焦点环与 ModalDialog | `50fc8b3`、`74119a5` | 17 控件 Tab 链/焦点环 34/34、弹层键接管、ModalDialog 自绘卡片/自适应高度/按钮折行；输入类 hover/disabled |
| 10 | 菜单、预览与 Toast | `9169443` | MenuBar F10/Alt 键盘模式、MenuModal 子菜单/滚动/翻转、ImagePreview 空白关闭、Toast 关闭按钮间距 |
| 11 | 内建文件对话框 | `39d78dc`、`0d272e5` | 无 zenity/kdialog 时内建对话框回退；左侧目录省略、按钮层级、关闭按钮、列表配色统一 |
| 12 | 容器与导航收口 | `0ede850`、`2ebe244`、`ba4d12e` | TabView 焦点环/溢出滚动/关闭/空态；Drawer 抢焦点、ListView 行省略；ToolBar 溢出策略 + More 图标/Wrap 行距；Splitter 双击/键盘；Sidebar 动画 |

## 三、分类汇总（症状 / 修法 / 验收数据 / 探针命令）

### 3.1 性能

| 项 | 症状 | 修法（一句话） | 验收数据 | 探针命令 |
|---|---|---|---|---|
| 静止帧跳过 | 静止时仍每帧遍历 300–20000 控件并交换缓冲（9.2 ms/帧） | 无请求/无失效/无动画/无唤醒时早退，进了 `paintTree` 也按 fragment 命中跳过 `DrawFrame`；`ZEKIT_NO_FRAME_SKIP=1` 兜底 | 300 Label 0.003 ms/帧；2 万 Label 0.004 ms/帧；兜底回 ~9 ms | `./frame_probe flat 20 -`；`./frame_probe build 2 -`；`ZEKIT_NO_FRAME_SKIP=1 ./frame_probe flat 8 -` |
| 深嵌套与 `PopClip` | 4096 层嵌套静止帧 0.54 ms；`PopClip` 每层 O(n) 扫描 | 早退 + 裁剪栈每层缓存生效矩形，弹栈 O(1) | 4096 层静止帧 0.005 ms | `ZEKIT_DEPTH=4096 ./frame_probe deep 4 -` |
| `RequestRedraw` 惰性失效 | 全量失效整树 DFS 标脏（2 万控件 0.23 ms/次） | 改为推进全局 `PaintDirtyEpoch` 原子代次，fragment 键带代次 | 2000 次调用共 0.039 ms；`mutate` 9 对帧逐位一致 | `./frame_probe mutate 11 m` + `ZEKIT_NO_PAINT_CACHE=1 ./frame_probe mutate 11 q` + `python3 compare.py` |
| 主题派生热点 | 每次控件构造都经 `ApplyTheme(Light())` 跑 40 步对比度二分（2 万 Label 122.7 ms） | `Themes::EnsureContrast` 外包 thread_local MRU + 哈希 memo（键为 fg/bg/minRatio 位模式，无指针） | 2 万 Label 构建 55.7 ms；Light 1.571 µs/次；3000 组随机输入逐位回放 0 差异 | `./frame_probe build 2 -`；`./theme_bench` |
| 全量失效帧录制路径 | 记录路径每帧把 20k 控件标成 RECORD | 代次失效后仅本帧需重录，`ZEKIT_VERIFY_PAINT=1` 零不一致 | 录制 0.087 ms/帧；软件 GL `DrawFrame` 约 4.5 ms 为当前瓶颈 | `ZEKIT_VERIFY_PAINT=1 ./frame_probe mutate 9 -` |

### 3.2 正确性

| 项 | 症状 | 修法（一句话） | 验收数据 | 探针命令 |
|---|---|---|---|---|
| 模态/窗口尺寸校验 | `SetSize` 后立即读回在 X11 异步 resize 下误报"被平台钳制" | 延迟到距最后一次 `SetSize` ≥5 帧且 ≥100 ms 后读回比对，告警进程内仅一次；再次 `SetSize` 使旧请求作废 | `size_probe 1024 768` 10/10 无误报；`200000x120000` 报实际 `3392x54464` 一次 | `./size_probe 1024 768`；`./modal_probe3 clamp` |
| 程序化关闭与模态会话 | 模态打开时 `host.Close()` 被 `OnCloseRequest` 否决；嵌套模态互相冲掉会话；Esc 绕过 `onRequestClose` | 区分程序化关闭与用户关闭；模态栈 push/dismiss 幂等；Esc 走 cancel 按钮或否决路径，Enter 找 default 按钮 | `host.Close()` 后 `exec rc=0`；嵌套关闭内层后 `AFTER_B hostEnabled=0`、外层关闭后 `AFTER_A hostEnabled=1`；veto/allow/cancel/nocb 四模式全过 | `./modal_probe2 6000`；`./modal_probe3 nested`；`./modal_probe3 esc` |
| 启动输入类 hover/disabled 与状态色 | 8/9 输入类 hover 与 normal 逐像素相同；disabled 背景/文字层级不足；ComboBox Pressed/Loading 落回黑 | 输入类 hover 边框 `border.mix(primary,0.25)`、disabled 去饱和混合；补齐全部六态文字色 | hover 像素 diff 452–1298（light `#B3C7EF` / dark `#2E497A`）；disabled 对比 light 4.42 / dark 6.91 | `python3 states2_check.py shots/states2` |
| 文本溢出统一省略 | Button 居中偏移为负把首字裁掉；Checkbox/Radio 硬切半字；Breadcrumb 末项越界 | 统一 `drawutil::Ellipsize`（UTF-8 二分 + 尾部 `…`），Button/Checkbox/RadioButton/Breadcrumb 按可用宽截断并裁剪到内容区 | w=90 无半字/无越界（Button/Checkbox/Radio 显示"保存并…"，Breadcrumb"首页 / 组件 / 导航 / 面…"）；w=260 全图 diff=0 | `./textclip_probe4 all 90`；`./textclip_probe4 all 260` |
| 下拉浮层翻转与滚动 | 下方空间不足时列表盖住字段并被底边裁切；滚动上限按固定 `maxVisibleItems` 算 | `computePopup()` 按上下可用高度选侧并限制可见行数，滚动/高亮可见性按实际 `visible`；重绘同步浮层 | `combo-bottom 300 100` 卡片翻到字段上方，`bottom == field.top`，显示 5 行；滚轮/键盘高亮保持可见 | `./popup_probe combo-bottom 300 100` |
| 日历弹层缺字 | 异步字形上传完成后不唤醒 X11 事件循环，截图里日期/按钮/时间缺字 | `X11Window::RequestRedraw()` 补 `PostWake()`；按钮文字超宽走 `EllipsizeToWidth` | 日期数字完整、7 列等宽；按钮 `Today/Cancel/OK`；时间行 `05 : 22`；中英 locale 跟随 | `./popup_probe date` |
| 浮层越界 | ColorPicker 右侧阴影贴边（距客户区右界仅 2px） | 横向钳制计入阴影扩张 `spread + 1`，整体保留 ≥4px | 面板右框 1152、阴影最远 1154、空隙 5px | `./popup_probe color` |
| TableView 暗色主题 | 构造时 `ApplyTheme(Light)` 触发 `markStyled()`，暗色永远注入不到；dark 下大面积纯白 76172 px | 面板骨架注入用不标脏的 `SetPanelStyleForTheme()`；表头用 `t.text`，新增 `rowStripeColor` | dark 纯白 0 px，bg `#151E2E`、表头 `#0B1220`；表头对比 3.40/17.06 | `python3 datafix_metrics.py`；`./interact_probe table dark` |
| 编辑区内边距与行号 | 输入框滚动后文字左距仅 2px 贴边；CodeEditor 无行号列 | `TextEditBase` 增加可配置 padding 并裁剪到内容区；CodeEditor 默认显示 gutter（软换行只显示逻辑行号） | InputBox/TextArea 左距 2→8px；CodeEditor 2→40px；行号 dark 对比 3.07/7.30 | `./edit_probe config`；`python3 datafix_metrics.py` |
| TreeView 缺失实现 | 头文件声明 9 个 setter 但未定义，链接失败 | 在 `ZeTreeView.cpp` 补齐 `SetRowHeight/SetIndentWidth/.../SetRadius` | 构建通过；展开/折叠、18px 缩进、点击选中全过 | `./interact_probe tree dark` |
| `Loading::SetSize` 遮蔽 | `Loading::SetSize(float)` 遮蔽基类 `SetSize(w,h)` | 补 `using Widget::SetSize;` | 同时调用 `SetSize(22.0f)` 与 `SetSize(w,h)` 编译运行通过；api_matrix 变 `✓自身 / ↑Widget` | `grep -n "Loading" ../_verify/widgets/api_matrix.md` |

### 3.3 视觉与交互

| 项 | 症状 | 修法（一句话） | 验收数据 | 探针命令 |
|---|---|---|---|---|
| Sparkles 图标 | 三个菱形宽高比 1:4.5，光栅化成细竖条 | 改为约 1:2.3 的四角星并抬高主星 | 40px bbox 20×25/89px → 23×27/221px；其余 25 glyph 变化 0.0px | `python3 icon_accept.py --probe <build icon_accept_probe>` |
| 展示型控件 disabled | 9 个展示型控件 `SetEnabled(false)` 与 normal 完全相同 | FrameCollector 增加整体透明度栈；控件绘制入口按 `disabledOpacity=0.45` 压 alpha | disabled 可见内容色差（inkL2）9.49–214.58；normal 18 张图 diff=0 | `python3 ../_verify/widgets/disabled_check.py` |
| Button disabled 对比度 | light disabled 文字 `#64748B` 在 `#94A3B8` 上仅 1.86:1 | `EnsureContrast(t.muted, t.disabled, 2.6)` 抬高禁用前景 | light 1.86 → 2.608（`#505D70`）；dark 2.955；normal diff=0 | `python3 ../_verify/widgets/disabled_check.py` |
| 通知文字缺失与饥饿 | 通知窗文字空白（字体 sink 未挂 + 控件 0x0 + 长文不折行）；`syncWindow` 自激重绘使定时器饿死、CPU 142–152% | 后端就绪时幂等挂纹理 sink；hint 返回真实客户区；统一 `WrapLines`；移除无条件 `RequestRedraw`，按 16ms 节流并在静置期预约淡出 | 单条 300x46、三条 300x154、长文 340x134 折 5 行；定时器残差 0 ms；CPU 6.3%；重绘 23 次 | `./toast_probe2 TopRight 1 normal 800 8000`；`./timer_probe2` |
| 锚点与屏幕边界 | Custom 通知 `SetPosition(2500,1500)` 落在屏外；TopCenter 多条堆叠未按最宽条居中 | Custom 坐标钳到可视区并居中堆叠 | `(2500,1500) → (1620,1034)`，`(-500,-300) → (0,0)`；TopCenter 3 条 `x=790 width=340` | `./toast_probe2` |
| 标题居中与双击最大化 | 居中模式标题被 `body_ flexGrow` 推到按钮左侧；按下即发 `_NET_WM_MOVERESIZE` 导致收不到双击；最大化覆盖任务栏 | 布局后按剩余区重新居中并限宽省略；4px 拖动阈值后再交 WM；按 `_NET_WORKAREA` 对齐并限制纠正次数 | 标题中心误差 0 px；双击 520x340→1920x1080 并可还原；20px 面板下 1920x1060 | `./window_probe2 1 0`；`./window_probe3` |
| TableView 交互 | 列宽不可拖拽 | 表头边界命中 + 拖动改列宽，保留点击排序未实现 | `width0 100→140`、`width1 180→140`；点第 3 行/键盘/滚到底正常 | `./interact_probe table dark` |
| 焦点链与焦点环 | Button 不可聚焦、Enter/Space 无效；ListView/TreeView/Collapse 无焦点环；弹层 Tab 泄漏；Tab 顺序不按视觉行优先 | Button 可聚焦 + 键盘激活 + 3px 晕圈；各控件补 2px primary 焦点环；弹层 Tab 过滤器关闭并还焦点；EditableComboBox 内部编辑器不占停靠点 | 17 控件 Tab 可达、Shift+Tab 一致、循环 `wraps=1 stuck=0`；焦点环 34/34 visible=1 | `./focus_probe light --no-shots` |
| ModalDialog 自绘卡片与按钮折行 | 原生标题栏在 dark 下亮色；长正文把按钮挤出 84px；4 长按钮全截成同一串；窗口高度不随内容收缩 | 改为无边框 owned 自绘卡片；`FitModalContent` 自动增高/收缩；纯 Button 行 ≥3 个启用 `SetButtonRowWrap(180, 8)` 右对齐 | 12 场景 `overflow=0 titleOverlap=0`；short 220→132、fourButtons 220→172、customContent 220→134；按钮行内距 10 / 行间 8，右边缘对齐；dark 遮罩/卡片对比 1.39 | `./modal_probe short light shots/modal`；`./modal_probe fourButtons light shots/modal` |
| ImagePreview 空白关闭 | 默认 `clickBgCloses_=false`；放大后点顶栏也误判在图片上 | 默认开启空白关闭；命中同时要求在图内可视视口和缩放后的图片矩形内 | `click_outside_open=0`、`click_topbar_zoomed_open=0`、`click_image_open=1`、`esc_closed=1` | `./image_probe shots/menu/after` |
| Toast 关闭按钮间距 | medium 文本折行后字形与关闭按钮净距仅 12px | `kCloseGap` 8→16，宽度测量与折行同步扣减 | short 162 / medium 12→26 / long 20 px | `./toast_gap_probe shots/menu/after` |
| ToolBar More 按钮样式与图标 | More 按钮为 primary 蓝块且「»」在字体下不显示 | 新增 `ToolBarMoreButton`：次级透明底 + 边框 + 3 个自绘圆点（随主题前景色，半径 1.6 / 间距 5） | `btnBox=364,26,30,32 glyphInk=36 bg=255,255,255 hoverBg=209,216,224`；dark 下图标随 `t.text` 变亮 | `./toolbar_probe shots/nav2` |
| ToolBar Wrap 行距 | 两行按钮上下紧贴（GPU 像素间距 0，圆角视觉约 3px） | 构造时 `SetGap(8.0f, 0.0f)`，`hintHeightFor` 与 `DoLayout` 共用 `rowGap` | 改前 `row1=26..58 row2=58..90 rowGap=0 barH=76`；改后 `row1=26..58 row2=66..98 rowGap=8 barH=84`，行高均 32 | `./toolbar_probe shots/nav2` |
| Drawer 抢焦点与 ListView 行省略 | Drawer 打开后焦点留宿主，Esc 不关闭；ListView 行文本无省略/内边距 | Drawer `Open()` 内 `requestFocus()`；ListView 新增 `SetItemOverflow` / `SetItemPaddingX` | Drawer `focusAfter=Drawer`、Esc 关闭；目录长名 `ellipsis=1 inkRight=22` | `./sidebar_probe shots/container`；`./fd_probe shots/fd_check` |
| 内建文件对话框视觉层级 | 确定/取消同为主色、关闭按钮实心蓝、左右列表选中/悬停色不一致、目录名硬切 | 取消改 ghost 按钮、关闭改无填充自绘 X、抽出 `ResolveFdRowStyle` 共用、目录列表省略 + 12px 内边距 | 取消按钮 light `(248,250,252)` / hover `(209,216,224)`，对比 12.42；关闭盒 26×26 右/上 12px；左右选中均 `(220,230,252)`；`FD_LEFT_PAD left=12` | `python3 fd_polish_measure.py after shots/fd2` |

### 3.4 功能补齐

| 项 | 症状 | 修法（一句话） | 验收数据 | 探针命令 |
|---|---|---|---|---|
| MenuBar 键盘模式与 MenuModal 子菜单 | 菜单栏不可聚焦、F10/Alt 无反应；无子菜单/勾选/图标/滚动；长菜单被窗口裁切 | MenuBar 加窗口级 F10/Alt 过滤器与方向键/Enter/Esc；MenuModal 支持多级面板、越界左右翻/纵向钳制、180ms 离开延迟、滚动保可视、勾选/图标/快捷键槽 | `key_focus f10_focus=1 active=1`；子菜单 `depth=2 no_overlap=1`；离开 `depth_immediate=2 depth_at60ms=2 depth_after_delay=0`；30 项滚到 298.0；溢出 `clipped=0` | `./menu_probe bar light shots/menu/after`；`./menu_probe modal light shots/menu/after`；`./menu_probe overflow shots/menu/after` |
| 内建文件对话框 | 无 zenity/kdialog 时 `FileDialog` 不可用（`IsSupported=false`、`Show*` 直接失败） | 新增 `Kit::BuiltinFileDialog`（Panel/Button/InputBox/Checkbox/ComboBox/ListView 搭建），X11 与无原生能力平台按 `ZEKIT_FILE_DIALOG` 自动回退；保持同步模态并泵宿主事件 | `fd_probe` 全项：`FD_NAV` / `FD_SAVE exists_prompt=1` / `FD_PICKFOLDER` / `ctrl_select=1` / `toggle=1` / `host_timer=1` / `minsize=640x420`；假 zenity 时 `used=zenity` | `./fd_probe shots/fd`；`PATH=/tmp/fakebin:$PATH ./fd_probe shots/fd` |
| TabView 溢出滚动、长标题与关闭 | 溢出时末页签完全不可达；无长标题省略/tooltip；无关闭按钮/`RemoveTab`/空态 | 溢出时两侧 24px 滚动按钮 + 滚轮/Shift 滚轮 + 键盘 `scrollIntoView`；`SetTabMaxWidth` + 省略 + 自动 tooltip；`SetClosable/AddTab(title,closable)/SetTabClosable/RemoveTab/SetAllowEmpty/SetOnTabClose` | `scrollOffsetBefore=0 after=428 lastRectAfter=172..236`；长标题 `ellipsis=1 tooltipShown=1 tooltipMatch=1`；`closeW=16 closeH=16 lastPagePolicy=keep`；正常态 diff=0 | `./tab_probe shots/container` |
| ToolBar 溢出策略 | 只能单行裁切，溢出按钮不可达 | 新增 `Overflow{Clip,Wrap,More}`、`SetOverflow`、`heightDependsOnWidth/hintHeightFor` 与自定义 `DoLayout`；More 用 `MenuModal` 收纳，菜单项调用原 `Button::Activate` | Clip 与原像素一致；Wrap 10/10 可达 `rows=2 barH=84`；More 4 可见 + 6 菜单项，点击激活原按钮，够宽自动隐藏，`toggleHide=1 toggleShow=1` | `./toolbar_probe shots/nav2` |
| Splitter 双击复位与键盘 | 双击无动作；分隔条不可聚焦/键盘无法调整 | `SetInitialRatio` 记录并应用初始比例，双击恢复；`SetHandleFocusable` 启用焦点，方向键 8px / Shift 32px / Home/End，遵守 32px 最小尺寸 | `ratioBefore=0.0479 ratioAfter=0.3333`；自定义 `0.30` 复位 `0.3000`；`rightDelta=8.0 shiftDelta=32.0 minClamp=1 focusRingDiff=1250` | `./splitter_probe shots/container` |
| Sidebar 折叠动画 | 折叠瞬间 1 帧到位，无过渡 | 默认 160ms ease-out cubic；动画期间不绘内容，逐帧更新宽度并通知邻区重排；`SetAnimation(false)` 保持 1 帧 | 宽度序列 `166,135,111,91,48,48`，`framesToTarget=5 paintOk=1 itemInkPx=0`；内容区 560→712；关闭动画 `animated=0 framesToTarget=1` | `./sidebar_probe shots/container` |

### 3.5 稳定性

| 项 | 症状 | 修法（一句话） | 验收数据 | 探针命令 |
|---|---|---|---|---|
| 控件 detach 后布局回调 UAF | `RemoveWidget` 后子树 detach（`parent_=nullptr`），`~LayoutBase` 无法从窗口回调队列摘除，下一帧 `flushPendingLayoutCallbacks()` 读已释放对象 | 新增 `PurgeLayoutCallbacks`，在 `RemoveWidget/ClearChildren/releaseChild/Window::RemoveWidget` 同步摘除子树回调 | ASan `chaos` 及 seed 2/3/7 各 1500 轮 0 报告；`popup_probe` 四模式 0 报告 | ASan `./chaos`；`ASAN ... ./popup_probe` |
| ASan 全量回归 | 28 项探针覆盖 flat/mutate/chaos/overlay/modal/toast/popup/window/interact/menu/focus | 逐项以 ASan 库重链运行并记录 `reports/first` | 28 项全部 `reports=0 first=none` | `../_verify/widgets/shots/asan/`（运行器与完整表见 `asan_report.md`） |
| 20 分钟 soak | 长时间交互下关注 RSS 增长、空闲自激重绘、可见窗口泄漏 | `soak` 每 2s 轮换 7 类场景，最后 60s 静置统计 `paintDelta`；release 与 ASan 并行 1200s | RSS 基线 56928→58160 KB（**+2.16%**，≤15%）；空闲 60s `idlePaintDelta=1`；`finalWindows=1 childWindows=0`；ASan 0 报告 | `./soak 1200 60 shots/soak` |
| 全量回归矩阵 | 单点修复可能破坏既有像素/几何 | `regress_all.sh` 一条命令覆盖构建、13 控件像素基线、静止帧、mutate 逐位、12 模态场景、34 焦点环、菜单/Toast/标题 | `REGRESS_ALL pass=34 fail=0`（退出码 0） | `./regress_all.sh` |

## 四、验证口径（可复现）

1. **像素基线**：`Label/Button/Checkbox/Switch/Slider/ProgressBar/Breadcrumb/Steps` light normal 与 `shots/batch2/atoms/` 逐像素 `diff_px=0`；输入类 light normal 与 `shots/batch2/inputs/` 一致。
2. **绘制正确性**：默认路径与 `ZEKIT_NO_PAINT_CACHE=1` 全量路径逐帧 `compare.py` 必须输出 `一致`；`ZEKIT_VERIFY_PAINT=1` 无 fragment 不一致报告。
3. **静止帧口径**：`frame_probe flat 20 -` 取 frame 5..19 最大 ≤0.05 ms；`ZEKIT_NO_FRAME_SKIP=1` 回到 ~9–20 ms 证明兜底有效。
4. **交互探针**：`modal_probe` 12 场景要求 `overflow=0 titleOverlap=0`；`focus_probe` 34 条 `FOCUS_RING` 全部 `visible=1`；`toolbar_probe` 要求 More 图标/次级样式与 Wrap 行距 ≥8px。
5. **ASan**：`ASAN_OPTIONS=detect_leaks=0:abort_on_error=0`，所有探针 `reports=0`；20 分钟 soak 并行 ASan 0 报告。
6. **构建**：`cmake --build build/linux-release -j4` 与 `cmake -S examples/gallery -B build/gallery && cmake --build build/gallery -j4` 通过。

## 五、残余风险与已知限制

1. **静止帧契约**：用户自定义 `Paint` 若依赖框架不可见的外部状态且不调用任何请求 API，早退会沿用上一帧（与既有 fragment 缓存同一契约）。
2. **无局部脏矩形**：全量失效仍是整树重录；软件 GL 下 `DrawFrame` 固定占约 4.5 ms，进一步降低需要局部上传/脏矩形，本轮未做。
3. **Divider disabled 变淡属设计**：1px 装饰线本身低对比；`disabledOpacity=0.45` 下 disabled 变淡是预期表达。
4. **Markdown 无独立控件**：`ZeMarkdown.h` 仅提供渲染器（输出 HTML 片段），不提供 Markdown 显示控件。
5. **CanvasView 需自定义 renderer**：通过 `CanvasView::SetRenderer(std::shared_ptr<ICanvasRenderer>)` 接入，未安装时默认不绘制。
6. **TreeView 无复选框/内联编辑接口**：探针 `TREE_CHECKBOX api=0`、`TREE_EDIT api=0`；现有能力为展开/折叠/选择/键盘。
7. **X11 HiDPI**：只提供 `Window::GetScaleFactor()`，字体与尺寸的跨 DPI 换算仍需应用自行处理。
8. **无窗口截图 API**：库不提供截图接口，自动化回归使用外部 `import -window`（ImageMagick）。
9. **Wayland 文件对话框**：无原生能力时走 `BuiltinFileDialog::Show` 内建回退；显式 `ZEKIT_FILE_DIALOG=native` 保留平台诊断。
10. **TableView 表头点击排序未实现**：本轮只补暗色主题与列宽拖拽（`TABLE_HEADER_CLICK consumed=0 sort_implemented=0`）。
11. **soak 的 `timers=-1`**：库未暴露活动定时器数量查询 API，soak 固定打印 `-1`。
12. **内建文件对话框仅支持桌面窗口宿主**：宿主窗口不可用时返回 false 并打印诊断。

## 六、回归入口

| 入口 | 命令（在 `../_verify/widgets/`） | 期望输出 |
|---|---|---|
| `regress_all.sh` | `DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1 ./regress_all.sh` | 末行 `REGRESS_ALL pass=34 fail=0`，退出码 0；13 个控件 light normal `diff=0`；静态帧 `static(5..19) max<=0.05ms`；`mutate_compare pairs=9 all 一致`；12 个 `modal_* PASS`；`focus_ring visible=34/34`；菜单 `key_*` 全过/`clipped=0`；Toast gap `162/26/20`；标题居中 `gap=0` |
| `soak` | `DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1 ./soak 1200 60 shots/soak` | 每 30s `SOAK t=... rss_kb=... paintCalls=... windows=1..2 timers=-1`；结尾 `SOAK_IDLE ... paintDelta=1`（≤60）、`SOAK_SUMMARY ... finalWindows=1 childWindows=0 rssGrowthPct<=15 idlePaintDelta<=60`、`SOAK_EXIT paintCalls=... frameCalls=...`；ASan 版全程 0 sanitizer 报告 |
| `focus_probe` | `DISPLAY=:99 LIBGL_ALWAYS_SOFTWARE=1 ./focus_probe light --no-shots` | 34 行 `FOCUS_RING ... visible=1`（34/34）；无 `FOCUS_UNREACHABLE`；`FOCUS_SHIFT_TAB_CONSISTENT reverse_of_order=1`；`FOCUS_ESCAPE_TAB ... wraps=1 stuck=0` |
| `regress_all` 结果行 | 同上 `./regress_all.sh` 最后一行 | `REGRESS_ALL pass=34 fail=0` |

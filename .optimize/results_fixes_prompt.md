你是 Zekit（C++20 GUI 控件库，仓库 `/home/user/Doubao/chats/38461044498177538/Zekit`，分支 `perf/optimize-2026`）的实施工程师。前两轮已完成：静止帧跳过（早退 + 后置）、`PopClip` O(1)、子项增删/隐藏/主题/尺寸的失效路径补齐。现在处理压力测试报告 `RESULTS.md` 里三个"不崩但会咬人"的问题。全程中文注释与回复。

## 背景资料
`RESULTS.md` 第 52–55 行：
1. `SetSize` 在布局容器里不生效（交叉轴拉伸覆盖），接口无任何提示；
2. 超尺寸静默截断（`SetSize(200000,120000)` 实际 3392x54464），无返回、无日志；
3. 后台线程改控件树 → `heap-use-after-free`（不是库 bug，但库没有任何断言/调试期保护，用户会以为是库坏了）。

**这三条都只做"明确报错/提示 + 文档"，不改变既有行为**（不许改布局算法、不许改钳制策略、不许给公开 API 改签名）。

## 任务 1：布局交叉轴拉伸覆盖显式尺寸时，给一次性提示
位置：`Zekit/ZeLayoutBase.cpp` 的 `layoutLinear`（交叉轴 `AlignItems::Stretch` 分支，约 660–680 行）与 `alignCrossAxis`（约 395–420 行）。
做法：
- 当 `align == AlignItems::Stretch` 且子控件的交叉轴尺寸会被 `wanted` 覆盖（即 `wanted != crossSize(c)`），并且**该控件是用户显式设过尺寸的**（`prefW_/prefH_` 在交叉轴上 > 0，用现有访问器读取；注意布局自己不能写 pref），则打印**一次性**提示到 stderr，格式示例：
  `[Zekit] <WidgetType> 的显式尺寸被父容器交叉轴拉伸覆盖（设 200 得 900）：需要 SetAlignSelf(AlignItems::Start/Center/End) 才生效（此提示只打印一次）`
- "一次性"用函数内 `static bool warned = false;` 或按控件类型去重，**绝不允许每次布局都打印**（避免刷屏）。实现上用 `ZEKIT_TRACE_LAYOUT` 环境变量控制也行，但默认必须**只打一次**而不是完全静默。
- 同时在公开头里补文档：`Zekit/include/ZeWidget.h` 的 `SetSize` 声明处加 `/// @note` 说明"父容器 AlignItems::Stretch 会覆盖交叉轴尺寸，需要 SetAlignSelf 才生效"；`Zekit/include/ZeLayoutBase.h` 的 `SetAlign`/`SetAlignSelf` 附近加同样一句（只加注释，不改签名）。

## 任务 2：窗口尺寸被平台钳制时明确告知
位置：`Zekit/Zekit.cpp` 的 `Window::SetSize(int,int)`（约 3430 行附近）。
做法：
- 调 `m_impl->m_native->SetClientSize(w, h)` 之后，用 `GetClientSize` 读回实际值；若与请求值不同，打印一次性告警（同样只打一次）：
  `[Zekit] 请求的客户区 200000x120000 被平台钳制为 3392x54464（超上限部分被丢弃，未返回错误）`
- 同时把"平台可能钳制"写进 `Window::SetSize` 的 doxygen 注释（`Zekit/include/Zekit.h` 或 `Zekit/Zekit.h` 里声明处，找到实际声明位置）。
- 不要改钳制逻辑；`m_emulated` 分支跳过（没有真实平台钳制）。

## 任务 3：UI 线程违约的调试期保护
位置：`Zekit/ZeWidget.cpp` 的 `Widget::AddWidget` / `Widget::RemoveWidget` / `addWidgetValue` / `releaseChild`，以及 `Zekit/Zekit.cpp` 的 `Window::adoptTop` / `Window::RemoveWidget`。
做法：
- `Window` 侧记录创建线程：`Impl` 里加 `std::thread::id uiThread = std::this_thread::get_id();`（在 Window 构造/Impl 构造里赋值，不新增公开 API）。
- 新增内部检查函数（放在 `Zekit.cpp` 的匿名命名空间或 `Zekit/ZeWidget.cpp` 内部）：给定 `Widget*`，若 `window()` 非空且 `std::this_thread::get_id() != impl->uiThread`，则**打印一次性告警 + `assert(false)`**（`NDEBUG` 下 `assert` 自动消失，告警仍保留）：
  `[Zekit] 检测到非 UI 线程修改控件树（控件树只能由创建窗口的线程访问）；Release 下这是 heap-use-after-free 的常见来源`
- 只在这几个"改树"入口调用，不要到处加（不要放进 Paint/布局热路径，避免每帧一次 thread::id 比较开销）。
- 需要一个从 `Widget` 访问 `Window::Impl` 的内部通道：`Window` 已经是 `Widget` 的 friend 或已有内部访问器（如 `window()->m_impl`），按现有代码风格选择，**不要在公开头暴露 `Impl`**。

## 硬约束
1. 公开 API 零改签，只允许新增注释/新增私有字段；`inc/` 不许动。
2. 不得改变现有布局/钳制行为，只增加提示和文档。
3. 不要 `git commit`；编译必须通过：`cmake --preset linux-release && cmake --build build/linux-release -j4`。
4. 三个提示都必须**只打印一次**，不允许在循环里刷屏。

## 验证（必须做）
1. 编译通过。
2. 写一个最小验证（可以临时放在 `/tmp` 下，不要进仓库），分别复现三件事并确认各自恰好打印一次告警：
   - `VBoxLayout` 里 `Label.SetSize(200,40)` 后 `Show()+RenderNow()` 两次 → 提示只出现 1 次；
   - `win.SetSize(200000, 120000)` → 钳制提示只出现 1 次；
   - 后台线程 `std::thread` 里调用 `root.AddWidget(...)` → Debug 构建下断言触发/告警出现（若用 Release 验证，只检查告警行）。
   探针参考 `/home/user/Doubao/chats/38461044498177538/_verify/probe/frame_probe.cpp` 的用法（`Kit::Window win; win.Show(); win.RenderNow();`，`xvfb-run` 下跑）。
3. 回归：确认原有探针仍能跑：
   ```
   cd /home/user/Doubao/chats/38461044498177538/_verify/probe
   g++ -std=c++20 -O2 -DNDEBUG frame_probe.cpp -I../../Zekit/Zekit -I../../Zekit/Zekit/include \
       -o frame_probe ../../Zekit/build/linux-release/libZekit.a -lX11 -lGL -lEGL -ldl -lpthread
   timeout 120 xvfb-run -a -s "-screen 0 1280x900x24" ./frame_probe flat 6 - 2>/dev/null | grep frame
   ```
   静止帧仍应 ≤0.05 ms（说明没有把检查塞进热路径）。

## 交付
1. `git diff --stat` 与改动文件清单；
2. 三条提示分别插在哪个函数、用什么去重；
3. 三条验证的实际输出（贴关键行），以及"只打印一次"的证据；
4. 回归数字；
5. 是否自觉引入了任何行为变化（应当为零）。
最后单独一行 `RESULTS_A_DONE`。

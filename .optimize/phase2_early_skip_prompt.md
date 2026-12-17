你是 Zekit（C++20 GUI 控件库，仓库 `/home/user/Doubao/chats/38461044498177538/Zekit`，分支 `perf/optimize-2026`）的实施工程师。上一轮你已实现"静止帧整帧跳过（DrawFrame 层面）"和 `PopClip` O(1)，代码已在工作区（未提交）。现在做**评审后的修正 + 一层更早的跳过**。全程中文注释与回复。

## 背景
当前跳过发生在 `paintTree` **之后**：静止帧仍要递归遍历整棵树、逐控件 `AppendFragment` 拷贝顶点。实测 1024 层深嵌套静止帧 0.14 ms、4096 层 0.54 ms；2 万控件规模会到毫秒级。目标是把静止帧成本压到"几乎不做事"。

## 任务 1（必须）：把跳过提前到 `paintTree` 之前
在 `Impl::RenderFrame()` 里，`BumpLayoutEpoch()` / `flushPendingLayoutCallbacks()` 之后、`autoSizeTree` 与 `paintTree` 之前，加一道"早退"判定；命中时**完全不遍历控件树**（不做 AutoSize、不做 EnsureLayout、不 AppendFragment），直接维护状态后 return。

判定条件（全部满足才早退）：
1. `!FrameSkipOff()`（`ZEKIT_NO_FRAME_SKIP=1` 兜底）；
2. `!forceDrawThisFrame && !m_forceDraw`（Expose 强制重绘）；
3. `!m_frameAllDirty`；
4. `m_frameRequests.load() == 0`（没有任何控件/应用请求本帧）；
5. `!m_redrawPending`；
6. `m_lastDrawOk` 且 `W == m_lastPaintW && H == m_lastPaintH`；
7. **上一帧没有任何控件在动画中**：新增成员 `bool m_lastFrameAnimated = false;`，在 `paintTree` 里统计到 `animatingNodes > 0` 时于帧尾置 true，否则置 false（注意：早退分支不动这个标志）；
8. **没有待触发的布局回调**：`m_ownerWindow` 为空 或 `m_ownerWindow->hasPendingLayoutCallbacks() == false`（没有这个查询函数就新增一个 `bool` 只读方法 `hasPendingLayoutCallbacks() const`，内部判断待处理队列非空；只新增，不改签名）。
9. `m_wakePending == false`（有挂起的定时唤醒意味着马上要动，别省这一帧）。

早退分支要做的事（与现有跳过分支保持一致）：
- 维护 `m_lastPaintW/H`、`m_lastPaintAt`、`m_lastFrameAt`；
- `ZEKIT_TRACE_FRAME` 时打印一行 `[Zekit/frame] SKIP(early) 总 ...ms`，并带 `| 跳过 1`；
- **不再无条件往 stderr 打 `[Zekit/frame] SKIP`**（现在静止应用会每帧刷屏，改成只在 `traceFrame` 为真时打印，两个跳过分支都要改）；
- 不调用 `DrawFrame`。

## 任务 2（必须）：修正评审提出的日志问题
把现有 `if (canSkipFrame) { std::cerr << "[Zekit/frame] SKIP\n"; ... }` 里的无条件 `std::cerr` 删掉，只在 `traceFrame` 分支里输出。同时确认 `verifyFragments()` 仍在两条跳过路径上被调用（它自身在未开 `ZEKIT_VERIFY_PAINT` 时是空转）。

## 任务 3（必须）：补一个"早退 vs 全量"的自动对照用例
在 `Zekit/Zekit.cpp` 不需要新增测试；用现成探针即可（见下）。但你要**确保**：
- `ZEKIT_DUMP_FRAME` 生效时，早退帧不写 dump 文件（这是预期行为，验证脚本会容忍缺文件）；
- 正常绘制帧的 dump 与 `ZEKIT_NO_PAINT_CACHE=1` 全量路径逐帧一致。

## 硬约束
1. 公开 API 零改签，只允许新增（`hasPendingLayoutCallbacks()` 可以放公开 `Window`，也可以放内部 Impl 供 `Impl` 自身调用——优先放内部，避免污染公开头）。
2. 正确性优先：任何一条不确定就不早退。
3. 不改 `DrawFrame` 后端、不改 `PaintFragment` 语义、不要 `git commit`。
4. 编译必须通过：`cmake --preset linux-release && cmake --build build/linux-release -j4`。

## 验证（必须做）
探针：`/home/user/Doubao/chats/38461044498177538/_verify/probe`（先重新编译探针链新库）：
```
g++ -std=c++20 -O2 -DNDEBUG frame_probe.cpp -I../../Zekit/Zekit -I../../Zekit/Zekit/include \
    -o frame_probe ../../Zekit/build/linux-release/libZekit.a -lX11 -lGL -lEGL -ldl -lpthread
```
1) 静止帧（免 dump 计时）：
```
timeout 120 xvfb-run -a -s "-screen 0 1280x900x24" ./frame_probe flat 8 - 2>/dev/null | grep frame
```
期望 frame 1..7 每帧 ≤0.05 ms（改动前 0.06–0.6 ms）。
2) 深嵌套：`ZEKIT_DEPTH=4096 ./frame_probe deep 4 -`，期望静止帧 ≤0.05 ms（改动前 0.54 ms）。
3) 一致性（带 dump，容忍缺文件）：
```
./frame_probe flat 8 f ; ZEKIT_NO_PAINT_CACHE=1 ./frame_probe flat 8 n
python3 compare.py f_f3.bin n_f3.bin   # 以及所有存在的 f_f*.bin 对同号 n_f*.bin
./frame_probe mutate 11 m ; ZEKIT_NO_PAINT_CACHE=1 ./frame_probe mutate 11 q
```
要求：**凡是存在的 f_fX.bin，都必须与 n_fX.bin 完全一致**；`mutate` 场景（增删控件/隐藏/换主题/改尺寸/改窗口大小）同样要求一致。缺文件=该帧被跳过，属预期。
4) 兜底：`ZEKIT_NO_FRAME_SKIP=1 ./frame_probe flat 6 -`，帧耗时回到 ~9 ms。

## 交付
1. `git diff --stat`；
2. 早退条件逐条对应代码行；
3. 实测数字表（flat / deep 4096 / 兜底 / 一致性结论）；
4. 早退可能误判的边界，以及你为什么认为安全。
最后单独一行 `P2_B_DONE`。

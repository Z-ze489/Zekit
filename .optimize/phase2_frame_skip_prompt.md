你是 Zekit（C++20 桌面 GUI 控件库）的性能优化实施工程师。仓库：`/home/user/Doubao/chats/38461044498177538/Zekit`（当前目录），分支 `perf/optimize-2026`，HEAD `3e3a0a5`。全程中文注释与回复。

## 背景（已读可跳过）
- `OPTIMIZATION_PLAN.md` 是总方案；P1（布局 hint 记忆化）已完成。
- 现有渲染管线：`Zekit/Zekit.cpp` 的 `Impl::RenderFrame()`（约 1500–1900 行）每帧 `paintTree` 递归：命中 `PaintFragment::Reusable` 的控件直接 `AppendFragment` 复制顶点，未命中的 `Paint` 重录；最后无条件 `m_renderBackend->DrawFrame(fc, W, H, ...)`。
- 压力测试（`RESULTS.md`）与实测表明：界面**完全静止**时，每帧仍在做全屏清屏 + 全量上传 + 全量绘制，帧成本没有降下来（1024x768 / 300 个 Label 静止帧 ≈ 20ms，几乎全是 llvmpipe 填充）。

## 本阶段只做两件事（不要扩大范围）

### 任务 A：静止帧整帧跳过（P2 的 D1 快速路径）
在 `Impl::RenderFrame()` 里，`paintTree` 结束后、`DrawFrame` 之前，判断"本帧画面与上一帧完全一致"，若一致则**直接跳过 DrawFrame**（不交换缓冲、不上传、不清屏），并提前 return（仍要维护 `m_lastPaintW/H/At` 等状态、仍要跑 `verifyFragments()` 之外的必要收尾）。

判定条件全部满足才跳过：
1. `paintTree` 期间**没有任何控件被直接绘制或重录**（新增局部变量 `bool touched`，在 DIRECT 分支和 RECORD 分支里置 true；`m_frameAllDirty` 也视为 touched）；
2. 没有任何控件在动画中（`wantsAnimationFrame()` 为真）——统计一个 `animatingNodes`，>0 不跳过；
3. 本帧尺寸与上一帧实际绘制的尺寸相同（用 `m_lastPaintW/H` 判断），且上一帧确实成功绘制过（用一个 `bool m_lastDrawOk` 记录 `DrawFrame` 返回值）；
4. 不存在"帧已被请求但尚未处理"的隐式变化：`m_frameRequests.load() == 0` 时不额外要求，但若 `m_redrawPending` 为真则不跳过。

实现要求：
- 新增私有字段 `bool m_lastDrawOk = false;` 并存 `m_lastDrawVertCount`（可选）。
- 跳过时在 `ZEKIT_TRACE_FRAME` 日志里追加 `| 跳过 1`，正常绘制为 `| 跳过 0`，并在跳过分支 print 一行 `[Zekit/frame] SKIP` 便于统计。
- 环境变量兜底：`ZEKIT_NO_FRAME_SKIP=1` 时永不跳过（沿用 `EnvFlag()` 风格，见 `Zekit.cpp` 顶部 `PaintCacheOff()`）。
- **Expose 必须强制重绘**：`Plat::EventKind::Redraw` 分支（`Zekit.cpp:1001` 附近）直接调 `RenderFrame()`，不经过任何 dirty 标记，遮挡后重绘会被误跳过。给 `Impl` 加 `bool m_forceDraw = false;`，在该分支置 true；`RenderFrame` 跳过判定里要求 `!m_forceDraw`，并在每帧开头消费掉（`m_forceDraw = false`）。
- 不要动 `DrawFrame` 的后端实现，不要改公开头文件，不要改 `PaintFragment` 语义。

### 任务 B：`FrameCollector::PopClip` 从 O(n) 降到 O(1)
现状（`Zekit/ZeFrameCollector.cpp:36-55`）：`PopClip` 弹栈后从 0 重新求交整条 clip 栈，深嵌套（几千层）时每次弹栈 O(n)，稳态帧 O(n²)。
改成每层存"压栈后的生效矩形"：`PushClip` 时把求交结果写进该层记录；`PopClip` 只 `pop_back()`，然后取新栈顶的生效矩形（空栈则 `hasClip_=false`）。语义必须与现在逐位一致（包括 `w<=0||h<=0` 退化为空矩形、`ResetClip` 清空）。
不要顺手改 `AppendQuadClipped` / `ClipPolygonToRect` 的算法。

## 硬约束
1. 公开 API 零改签（`Zekit/include/` 与 `Zekit/Zekit.h` 只允许新增）。
2. 命名 Ze 前缀 / Kit 命名空间；doxygen `/// @brief` 注释风格；中文注释。
3. **正确性优先**：宁可多画，不可漏画；任何拿不准的情况就不跳过。
4. 不要 `git commit`，不要动 `.git`。
5. 编译必须干净通过（允许既有告警，不得新增）。

## 编译验证（必须做）
```
cd /home/user/Doubao/chats/38461044498177538/Zekit
cmake --preset linux-release
cmake --build build/linux-release -j4
```
`build/linux-release/libZekit.a` 必须链接成功。

## 行为验证（必须做，用现成探针，不要自己新写）
探针在 `/home/user/Doubao/chats/38461044498177538/_verify/probe`：
```
cd /home/user/Doubao/chats/38461044498177538/_verify/probe
# 重新编译探针（链你刚改的库）
g++ -std=c++20 -O2 -DNDEBUG frame_probe.cpp -I../../Zekit/Zekit -I../../Zekit/Zekit/include \
    -o frame_probe ../../Zekit/build/linux-release/libZekit.a -lX11 -lGL -lEGL -ldl -lpthread
# 1) 静止帧耗时（默认路径）：应显著下降
timeout 120 xvfb-run -a -s "-screen 0 1280x900x24" ./frame_probe flat 6 f
# 2) 几何一致性：默认路径 vs 全量路径，逐帧必须一致
ZEKIT_NO_PAINT_CACHE=1 timeout 120 xvfb-run -a -s "-screen 0 1280x900x24" ./frame_probe flat 6 n
for i in 0 1 2 3 4 5; do python3 compare.py f_f$i.bin n_f$i.bin; done
# 3) 兜底开关
ZEKIT_NO_FRAME_SKIP=1 timeout 120 xvfb-run -a -s "-screen 0 1280x900x24" ./frame_probe flat 4 s
```
判据：
- 第 2 步 6 帧全部"一致"（第 3 帧改了文本，必须反映出来且与全量路径一致）；
- 第 1 步 frame 1..5 的 ms 应接近 0（跳过），第 0 帧仍是正常绘制；
- 第 3 步开兜底后帧耗时回到原来的量级；
- 深嵌套：`ZEKIT_DEPTH=1024 ... ./frame_probe deep 4 d`，与改动前基线（frame 1..3 约 19–29 ms）对比不应变慢。

如果探针跑不起来，先排查环境（需要 `xvfb-run`，Vulkan 会失败回落 GL，属于正常），不允许把"跑不起来"当作完成。

## 交付
回复给出：
1. 改动文件清单与 `git diff --stat`；
2. 跳过判定的完整条件清单（逐条对应代码位置）；
3. 编译结果、三步验证的实测数字（帧耗时表 + 一致性结论）；
4. 你认为的残余风险（会误跳过/误绘制的边界场景）。
最后单独一行输出 `P2_A_DONE`。

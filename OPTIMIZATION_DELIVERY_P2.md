# Zekit 深度优化 · P2 阶段交付报告（静止帧 / 失效路径 / 已验证）

> 日期：2026-12-17　|　分支：`perf/optimize-2026`　|　基线 tag：`base-before-optimize`
> 环境：Linux x64 / Ubuntu 22.04 / GCC 11 / Xvfb + Mesa 软件 GL（Vulkan 无驱动自动回落）
> 本轮由「豆包主控（评审/验收）」＋「Claude Code + DeepSeek flash（实施）」协作完成，每个任务都独立复验。

## 一、结论

| 指标（1024x768） | 改动前 | 改动后 | 说明 |
|---|---|---|---|
| 静止帧（300 Label，全量重绘路径） | 9.2 ms/帧 | **0.003 ms/帧** | 早退：不遍历控件树、不上传、不交换缓冲 |
| 静止帧（深嵌套 4096 层） | 0.54 ms/帧 | **0.005 ms/帧** | 同上；`PopClip` 由 O(n) 降为 O(1) |
| 2 万 Label 首次构建 | ~117 ms（历史基线） | **57 ms** | 本次未专门优化，复测值 |
| 2 万 Label 静止帧 | — | **0.004 ms/帧** | |
| `RequestRedraw()` 全量失效（2 万控件） | 0.23 ms/次（整树遍历标脏） | **O(1)**（一次原子自增） | 惰性代次失效 |
| 深嵌套 `PopClip` 弹栈 | O(深度) | **O(1)** | 每层存生效矩形 |

正确性全部用「顶点流逐位比对」验证：默认路径每一张实际绘制的帧，都与 `ZEKIT_NO_PAINT_CACHE=1` 全量路径同序号帧**完全一致**（顶点、索引、批次覆盖）；`ZEKIT_VERIFY_PAINT=1` 零报告；ASan（Debug/-O1）跑 flat / mutate / 2 万控件 / 1024 层深嵌套**零报告**。

## 二、做了什么

### 1. 静止帧跳过（两级）
- **早退**（`Zekit.cpp` `canEarlySkip`）：无请求、无全量失效、无动画、无挂起唤醒/布局回调、尺寸与缓存依赖代次都未变时，**完全不进 `paintTree`**，直接沿用上一帧画面返回。实测 0.003 ms。
- **后置跳过**（`canSkipFrame`）：即使进了 `paintTree`，若所有控件都命中 fragment 且无 DIRECT/RECORD，也跳过 `DrawFrame`。
- 兜底：`ZEKIT_NO_FRAME_SKIP=1` 强制全量；Expose/遮挡恢复/尺寸变化/主题切换/后端重建一律强制真实绘制（`m_forceDraw`）。

### 2. 失效路径补齐（不补就会漏画）
早退不遍历树，就必须让"改树"自己发声，本轮补齐：
- 子项增删（`addWidgetValue`/`RemoveWidget`/`releaseChild`/`adoptTop`/`Window::RemoveWidget`）→ 请求一帧 + 传播布局失效；
- `MarkDirty`/`RequestWindowRedraw`/`InvalidatePaint` → 推进全局 `PaintDirtyEpoch`（O(1)），早退前比对；
- 定时唤醒到点 → 置强制绘制（光标闪烁、动画补帧不被吞）；
- `Window::SetSize` / `Show` / 平台 `Redraw`/`Resize` → 强制绘制。

### 3. `RequestRedraw()` 惰性化（O(n) → O(1)）
`PaintEnv::paintAllEpoch` 进 fragment 键；`RequestRedraw`/`invalidateAllPaint` 只推进全局代次，旧的整树 `markAllPaintDirty()` 已删除（`grep` 无残留调用）。全量失效帧的控件因代次不匹配走 RECORD 重新录制，不会沿用旧 fragment。

### 4. `FrameCollector::PopClip` O(1)
裁剪栈每层存"压栈后的生效矩形"，弹栈只取新栈顶，语义逐位不变（`ResetClip`、零/负尺寸退化行为保持）。

### 5. RESULTS.md 三个"咬人点"（只加提示，不改行为）
- 交叉轴 Stretch 覆盖显式尺寸 → 一次性提示（类型名已 demangle，不再是 `N3Kit5LabelE`）；
- 窗口尺寸被平台钳制 → 读回实际值，一次性提示（`200000x120000 → 3392x54464`）；
- 非 UI 线程改控件树 → 一次性告警 + Debug 断言，Release 不再表现成莫名其妙的 UAF。

## 三、验证口径（可复现）

```bash
# 一致性：默认路径 vs 全量路径，逐帧逐位
./frame_probe mutate 11 m
ZEKIT_NO_PAINT_CACHE=1 ./frame_probe mutate 11 q
for f in m_*.bin; do i=${f#m_f}; i=${i%.bin}; python3 compare.py $f q_f$i.bin; done

# 静止帧
./frame_probe flat 8 -        # frame 1..7 应 ≤0.05 ms
ZEKIT_NO_FRAME_SKIP=1 ./frame_probe flat 8 -   # 回到 ~9 ms，证明兜底有效

# 深嵌套
ZEKIT_DEPTH=4096 ./frame_probe deep 4 -
```
`mutate` 场景覆盖：改文本、增控件、删控件、隐藏、换主题、改控件尺寸、改窗口尺寸。

## 四、残余风险（明确写出来，不隐瞒）

1. 用户自定义 `Paint` 依赖框架看不见的外部状态且不调用任何请求 API 时，早退会沿用上一帧（与既有 fragment 缓存同一契约，只会更保守）。
2. `Events` 之外的平台事件若既不上报 `Redraw` 也不改尺寸，理论存在漏画窗口（X11/Win32 路径已覆盖）。
3. 全量失效语义仍是"整树重录"，频繁 `RequestRedraw`（如每次鼠标移动）时每帧都会重录；这部分没做局部脏矩形，属于后续 P2 的"精细脏区"。
4. 单帧绘制成本现在由后端填充率主导（本机 llvmpipe 下 3000 Label 全量重绘 ≈4.5 ms 全在 `DrawFrame`），继续降需要做局部上传/脏矩形。

你是 Zekit（C++20 GUI 控件库，仓库 `/home/user/Doubao/chats/38461044498177538/Zekit`）的实施工程师。上一轮你把 `RequestRedraw()` 改成 O(1) 惰性失效（`PaintAllEpochNow/BumpPaintAllEpoch` + `PaintEnv::paintAllEpoch`）。评审发现一个**性能反效果**，本轮修掉它。

## 问题
`Zekit/Zekit.cpp` 约 1859 行：
```cpp
else if (!cacheable || m_frameAllDirty) {
    if (pf) pf->Invalidate();
    w->Paint(fc);            // DIRECT：不进 fragment 缓存
```
全量失效帧（`m_frameAllDirty == true`）把所有控件都走 DIRECT，并且把既有 fragment 全部 `Invalidate()`。后果：
- 第 N 帧（全量失效帧）：全部控件直接绘制，**fragment 全部被作废**；
- 第 N+1 帧：缓存全空 → 全部控件再走 RECORD 重新录制；
- 第 N+2 帧才恢复复用。

即一次 `RequestRedraw()` 现在要付 **两帧** 全量代价（旧实现只要一帧，因为 `markAllPaintDirty` 让控件走 RECORD 直接刷新 fragment）。实测 3000 个 Label 时 `200 × (RequestRedraw + RenderNow)` 平均 5.00 ms/帧，其中约一半是这次多余的重录。

## 修法（只改这一处语义，最小改动）
把 DIRECT 分支的条件从 `else if (!cacheable || m_frameAllDirty)` 改回 `else if (!cacheable)`：
- 全量失效帧的控件应当走 **RECORD 分支**：`Reusable()` 已因 `env.paintAllEpoch` 不匹配而返回 false，自然会重新录制并把带新代次的 fragment 存回去；
- `m_frameAllDirty` 之后只用于"本帧是否触碰（拒绝跳过）"的判断，不再决定绘制路径；`touched` 的初值可保留 `m_frameAllDirty`（保守），也可以依赖 RECORD 分支置位——**你选后者更干净，但两者都必须保证全量失效帧绝不会被跳过/早退**。
- `pf->Invalidate()` 只保留在 `!cacheable` 的 DIRECT 分支里；RECORD 分支本来就是覆盖写，不需要额外作废。
- 不要动 `m_frameAllDirty` 的赋值（`PaintAllEpochNow() != m_lastPaintAllEpoch`）与早退判定。

## 硬约束
1. 公开 API 零改签；不要 `git commit`。
2. 编译必须通过：`cmake --preset linux-release && cmake --build build/linux-release -j4`。

## 验证（必须做，给出改动前后对比）
探针目录 `/home/user/Doubao/chats/38461044498177538/_verify/probe`（已含 `churn` 场景：3000 个 Label，`Show()+RenderNow()` 后循环 200 次 `RequestRedraw(); RenderNow()` 取平均）：
```
g++ -std=c++20 -O2 -DNDEBUG frame_probe.cpp -I../../Zekit/Zekit -I../../Zekit/Zekit/include \
    -o frame_probe ../../Zekit/build/linux-release/libZekit.a -lX11 -lGL -lEGL -ldl -lpthread
timeout 180 xvfb-run -a -s "-screen 0 1280x900x24" ./frame_probe churn 1 - 2>/dev/null | grep churn
```
1. 先测**改动前**（当前工作区代码）：记录 avg（应约 5.0 ms）。
2. 改完再测：avg 应明显下降（目标 < 3.0 ms，理想接近"只画一帧"的成本）。
3. 一致性（必须仍然全部一致）：
```
rm -f m_*.bin q_*.bin
timeout 180 xvfb-run -a -s "-screen 0 1280x900x24" ./frame_probe mutate 11 m
ZEKIT_NO_PAINT_CACHE=1 timeout 180 xvfb-run -a -s "-screen 0 1280x900x24" ./frame_probe mutate 11 q
for f in m_*.bin; do i=${f#m_f}; i=${i%.bin}; python3 compare.py $f q_f$i.bin; done
```
4. 静止帧仍 ≤0.05 ms（`./frame_probe flat 6 -`）。
5. `ZEKIT_VERIFY_PAINT=1 ./frame_probe mutate 9 -` 无 fragment 不一致报告。

## 交付
1. 改动行（diff 片段）；
2. churn 改动前/后数字；
3. 一致性与静止帧结果；
4. 为什么这样改不会让任何控件沿用旧 fragment（一句话说清数据流）。
最后单独一行 `RECORD_PATH_DONE`。

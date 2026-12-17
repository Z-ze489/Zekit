你是 Zekit（C++20 GUI 控件库，仓库 `/home/user/Doubao/chats/38461044498177538/Zekit`，分支 `perf/optimize-2026`）的实施工程师。前三轮已完成：静止帧早退/跳过、`PopClip` O(1)、结构变化失效补齐、RESULTS.md 三个提示。现在做**评审发现的最后一个热点**，外加一个提示文案缺陷。全程中文注释与回复。

## 任务 1（核心）：`Window::RequestRedraw()` 从 O(n) 全树标脏改为 O(1)
现状：`Zekit/Zekit.cpp` 的 `Window::RequestRedraw()`（约 3550 行）→ `m_impl->m_allPaintDirty = true`；下一帧 `Impl::RenderFrame()` 里的 `m_frameAllDirty` 会调用 `markAllPaintDirty()`，**递归遍历整棵控件树**逐个 `PaintCacheAccess::MarkDirty`。2 万控件时每次请求约 2 万次原子自增 + 一次整树遍历；应用在鼠标移动/数据刷新里频繁调用 `RequestRedraw()` 时，这部分成本纯属白烧。

改法（惰性失效，语义等价）：
1. 在 `Kit` 内部已有 `g_paintDirtyEpoch`（`Zekit/ZeWidget.cpp`，见 `PaintDirtyEpochNow()/BumpPaintDirtyEpoch()`）。再新增一个**独立的**全局"全量重绘代次" `g_paintAllEpoch`（同样 `std::atomic<uint64_t>`，只增不减，提供 `PaintAllEpochNow()` / `BumpPaintAllEpoch()`，声明放 `Zekit/ZePaintCache.h`，实现放 `Zekit/ZeWidget.cpp`）。
2. `PaintEnv`（`Zekit/ZePaintCache.h`）新增字段 `uint64_t paintAllEpoch = 0;`；`PaintFragment::Reusable()` 增加 `if (env.paintAllEpoch != e.paintAllEpoch) return false;`。
3. `Impl::RenderFrame()` 里原来 `m_frameAllDirty = m_allPaintDirty.exchange(false); if (m_frameAllDirty) markAllPaintDirty();` 改为：`m_frameAllDirty` 只作为"本次走非缓存路径"的判断（保留），并且**不再调用 `markAllPaintDirty()`**；改为在本帧 `paintTree` 之前把 `env.paintAllEpoch = PaintAllEpochNow()` 填进 env。
4. `Window::RequestRedraw()` 与 `Window::invalidateAllPaint()` 改为 `BumpPaintAllEpoch()`（O(1)），不再置 `m_allPaintDirty`/不再遍历树。注意 `RequestRedraw()` 里"正在绘制某控件时只标脏该控件"的既有优化必须保留。
5. `m_allPaintDirty` 若还有其他使用点（`grep` 确认），一并改成新机制；**改完不允许留下"遍历整树标脏"的调用**（`markAllPaintDirty()` 可以保留给 `verifyFragments` 之类的调试用途，但热路径不得调用；如果没人用了就删掉，删之前确认没有其他调用点）。
6. 早退判定里必须纳入新代次：`canEarlySkip` 增加 `PaintAllEpochNow() == m_lastPaintAllEpoch`（新增成员，在成功绘制帧的末尾快照），否则全量失效后会被早退吃掉。

**正确性铁律**：全量失效后，每个控件的 fragment 都必须重新录制（因为 epoch 不匹配），画面必须与 `ZEKIT_NO_PAINT_CACHE=1` 全量路径逐帧一致，**不允许任何控件沿用旧 fragment**。

## 任务 2（小）：提示里的类型名是乱码
`Zekit/ZeLayoutBase.cpp` 约 690 行用 `typeid(*c).name()` 打印，GCC 下输出 `N3Kit5LabelE`，对用户是乱码。改为可读名字：
- `#if defined(__GNUG__)` 用 `abi::__cxa_demangle(typeid(*c).name(), nullptr, nullptr, &st)`（`#include <cxxabi.h>`，`free` 释放）；
- 其他编译器回退 `typeid(*c).name()`；
- demangle 失败就用原始名。不要为此引入新依赖。

## 硬约束
1. 公开 API 零改签，只允许新增内部符号；`inc/` 不动。
2. 不要 `git commit`；编译必须通过 `cmake --preset linux-release && cmake --build build/linux-release -j4`。
3. 不要顺手改别的逻辑（本轮只做上面两件事）。

## 验证（必须做）
探针目录 `/home/user/Doubao/chats/38461044498177538/_verify/probe`：
```
g++ -std=c++20 -O2 -DNDEBUG frame_probe.cpp -I../../Zekit/Zekit -I../../Zekit/Zekit/include \
    -o frame_probe ../../Zekit/build/linux-release/libZekit.a -lX11 -lGL -lEGL -ldl -lpthread
```
1) 全量失效正确性（关键）：
```
rm -f f_*.bin n_*.bin
timeout 180 xvfb-run -a -s "-screen 0 1280x900x24" ./frame_probe mutate 11 m
ZEKIT_NO_PAINT_CACHE=1 timeout 180 xvfb-run -a -s "-screen 0 1280x900x24" ./frame_probe mutate 11 q
for f in m_*.bin; do i=${f#m_f}; i=${i%.bin}; python3 compare.py $f q_f$i.bin; done
```
   必须**每一对都"一致"**（该场景含文本变化、增删控件、隐藏、换主题、改控件尺寸、改窗口尺寸；第 5 帧的换主题会走到全量失效路径）。
2) 静止帧没有被破坏：`./frame_probe flat 6 -` 的 frame 1..5 仍应 ≤0.05 ms。
3) 全量请求成本：写一个临时程序（`/tmp` 下，不进仓库）建 20000 个 Label 的窗口，`Show()+RenderNow()` 一次后，循环 200 次 `win.RequestRedraw(); win.RenderNow();` 计时；给出改动前后的对比数字（改动前请先用 `git stash` 或复制一份旧实现测量，或用 `ZEKIT_NO_PAINT_CACHE=1` 说明基线；**禁止 `git commit`/`git stash` 破坏工作区，直接测新实现并说明旧实现的 O(n) 复杂度即可**）。
4) `ZEKIT_VERIFY_PAINT=1` 跑 `mutate 9 -`，不得输出 fragment 不一致报告。

## 交付
1. `git diff --stat` 与本轮改动清单；
2. 惰性失效的完整链路（谁 bump、谁比较、哪里快照）逐条对应代码行；
3. 上面四项验证的实测输出；
4. 是否还有"整树遍历标脏"的残留调用点（`grep` 结果）。
最后单独一行 `REDRAW_O1_DONE`。

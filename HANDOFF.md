# Zekit 深度性能优化 · 交接说明（给接手方 / 豆包沙盒）

> 生成时间：2026-12-17　|　目标环境：**Linux**（Ubuntu 22.04 / GCC 11，与 RESULTS.md 压测环境一致）

## 1. 这是什么

Zekit —— 面向 Windows/Linux 的 C++20 自包含桌面 GUI 控件库（单静态库，D3D12/OpenGL/Vulkan 三后端，80+ 控件，中文输入法，主题系统）。仓库源自 Gitee `https://gitee.com/z-ze489/Zekit.git`。

本次任务：**深度性能优化**，目标是 GB 级数据下稳定、可交互。五个方向：缓存 / 脏标记重绘 / 批量加载 / 事件 / 布局。

## 2. 当前进度（重要）

| 项 | 状态 |
|---|---|
| 架构剖析 | 已完成 → `OPTIMIZATION_PLAN.md`（P1–P9 完整方案，根因定位到文件:行号） |
| 压力测试基线 | 已完成 → `RESULTS.md`（24 条边界用例，这就是本沙盒此前跑出的报告） |
| **P1 布局基础** | **已完成并提交** → commit `90acb93`；4096 层挂载+2帧 301ms（旧 ~7.5s），O(n²)→O(n)，MSVC 编译通过 |
| P2 脏矩形重绘 | 已写好实施 prompt → `.optimize/phase2_p2_prompt.md`，**尚未执行** |
| P3–P8 | 未开始，方案见 OPTIMIZATION_PLAN.md |

**git 状态**：分支 `perf/optimize-2026`，HEAD `28f29fd`，工作区干净。基线 tag `base-before-optimize`（指向原始 `961c2bf`）。
**注意**：P1 是在 Windows/MSVC 上编译验证的，Linux/GCC 上尚未复编——接手第一步建议先 `cmake --preset linux-release && cmake --build build/linux-release -j` 确认 P1 改动在 GCC 下也能过。

## 3. 文件导览

| 文件 | 用途 |
|---|---|
| `OPTIMIZATION_DELIVERY.md` | 上一轮交付报告（已完成什么、效果、风险、路线） |
| `OPTIMIZATION_PLAN.md` | **核心**：深度优化方案，P1–P9 分阶段，含文件清单/收益/验证指标/风险 |
| `RESULTS.md` | 原始压力测试结果（本沙盒产出） |
| `HANDOFF.md` | 本文件 |
| `.optimize/phase2_p1_prompt.md` | P1 的实施 prompt（已完成，供参考写法） |
| `.optimize/phase2_p2_prompt.md` | **P2 的实施 prompt，可直接喂给 Claude Code 续跑** |
| `.optimize/*_output.log` | 历次 Claude Code 输出日志 |

## 4. 如何在本沙盒续跑（Claude Code + DeepSeek）

Claude Code 已在本机可用。DeepSeek 官方 Anthropic 兼容接入方式：

```bash
export ANTHROPIC_BASE_URL=https://api.deepseek.com/anthropic
export ANTHROPIC_AUTH_TOKEN='你的_DeepSeek_API_Key'
export ANTHROPIC_MODEL='deepseek-v4-pro'
export ANTHROPIC_DEFAULT_OPUS_MODEL='deepseek-v4-pro'
export ANTHROPIC_DEFAULT_SONNET_MODEL='deepseek-flash'
export ANTHROPIC_DEFAULT_HAIKU_MODEL='deepseek-flash'
export CLAUDE_CODE_EFFORT_LEVEL=max
export CLAUDE_CODE_AUTO_COMPACT_WINDOW=786432
export API_TIMEOUT_MS=600000
```

续跑 P2（非交互模式）：
```bash
cd <项目目录>
claude -p "$(cat .optimize/phase2_p2_prompt.md)" \
  --dangerously-skip-permissions --model deepseek-v4-pro
```

> P2 prompt 是按 Windows/MSVC 写的编译命令，接手后请把里面的编译/验证命令改成 Linux：
> `cmake --preset linux-release && cmake --build build/linux-release --parallel`
> 其余约束（正确性铁律、全量回退、公开 API 零改签）保持不变。

## 5. 编译与测试（Linux）

```bash
cmake --preset linux-release          # 生成 build/linux-release
cmake --build build/linux-release -j  # 产出 libZekit.a
```
压测探针复现见 `RESULTS.md` 第 57–76 行（zekit-probe / codec_fuzz / ASan 版）。

## 6. 硬约束（务必遵守）

1. **公开 API 零改签**：`Zekit/include/` 与 `Zekit.h` 只允许新增，不删不改签。`inc/` 是 Vulkan 平台头，不要动。
2. **命名**：Ze 前缀 / Kit 命名空间，doxygen `/// @brief` 注释风格。
3. **改 ZeWidget.h 私有字段后**，必须同步 `Zekit/ZeWidget.cpp:19-77` 的 move 构造初始化列表。
4. **P2 正确性铁律**：脏矩形/跳帧后画面必须与全量绘制逐像素一致；必须有全量回退（`ZEKIT_NO_DIRTY_RECT=1`）；宁可多画不可漏画。
5. **逐阶段提交**：每完成一个 P 阶段，`git commit` 一次，便于出问题时回退到 `base-before-optimize`。

## 7. P1 已落地的关键机制（避免接手方重复造轮子）

- **全局布局轮 epoch**（`ZeWidget.cpp` / `ZeLayoutBase.h`）：hint 测量按 epoch 记忆化，帧前统一失效；精确失效点覆盖文本/字体/主题/DPI/子树增删。
- **`ZeLayoutInternal.h`**（新增内部头）：L3 传播去抖的 thread_local 上下文，每传播只做一次窗口侧动作。
- **L2 缓冲**：`LayoutBase::visibleChildrenBuf()` 返回 span，替代堆分配；公开 `visibleChildren()` 保留兼容。
- **帧前回调批量**：`Window` 私有 `flushPendingLayoutCallbacks`，远祖先先、无 sender 先。

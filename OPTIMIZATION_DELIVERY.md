# Zekit 深度性能优化 · 阶段交付报告

> 日期：2026-12-17　|　分支：`perf/optimize-2026`　|　基线 tag：`base-before-optimize`
> 目标：GB 级数据下稳定、可交互　|　五方向：缓存 / 脏标记重绘 / 批量加载 / 事件 / 布局

---

## 一、本轮已完成

| 项 | 状态 | 产物 |
|---|---|---|
| 工具链接入 | 完成 | Claude Code headless + DeepSeek `deepseek-v4-pro`；配置在 `~/.claude/settings.json` |
| 编译基线 | 完成 | VS 18 Insiders / MSVC 19.52，preset `windows-msvc`，`x64/Release/Zekit.lib` 编译通过 |
| 架构剖析 | 完成 | `OPTIMIZATION_PLAN.md`（约 380 行，P1–P9 分阶段方案，根因定位到 `文件:行号`） |
| 压力测试基线 | 完成 | `RESULTS.md`（24 条边界用例，原始结论） |
| **P1 布局基础** | **完成并提交** | commit `90acb93`，12 文件改动 / +397 −84 |

## 二、P1 优化详情（commit `90acb93`）

这是"GB 级数据能否交互"最关键的一道坎——布局测量从 O(n²) 降为 O(n)。

| 子项 | 做法 | 关键文件 |
|---|---|---|
| **L1 hint 记忆化** | 全局布局轮 epoch + 每帧兜底失效，缓存 `hintWidth/hintHeight/hintHeightFor/heightDependsOnWidth`；失效点覆盖文本/字体/主题/DPI/子树增删 | `ZeLayoutBase.h/.cpp`、`ZeWidget.cpp`、`ZeTextWidget.cpp`、`ZeTextEditBase.cpp`、`Zekit.cpp` |
| **L2 免分配** | per-container 复用缓冲 + `std::span` 替换 `visibleChildren()` 的堆分配，9 处内部调用点迁移 | `ZeLayoutBase.h/.cpp`、`ZeGridLayout.cpp`、`ZeFlowLayout.cpp`、`ZeMenuBar.cpp`、`ZeScrollView.cpp` |
| **L3 传播去抖** | 线程局部传播上下文，窗口侧动作每次传播只做一次；布局回调批量到帧前触发（去重 / 远祖先先 / 无sender先） | 新增 `ZeLayoutInternal.h`、`ZeWidget.cpp`、`ZeLayoutBase.cpp`、`Zekit.h/.cpp` |

**实测效果：**
- 4096 层深嵌套挂载 + 2 帧：**301 ms**（旧基线 Linux 4096 层约 7.5 s）
- 自建冒烟测试 8 用例全过：几何收敛、回调自激 21 次收敛、hint 失效四路跟随、主题往返、ScrollView 500 行、子树增删
- MSVC Release 全量编译通过，无新增告警

**公开 API：零删除、零改签。** 未动 `inc/`，`visibleChildren()` 原签名保留。

## 三、本轮新发现（已记录，待处理）

`FrameCollector::PopClip`（`ZeFrameCollector.cpp:36-55`）每次弹栈全栈重提交，深嵌套稳态帧 O(n²)——8192 层约 200 ms 的主体来源。**任何原计划阶段都未覆盖**，已写入 P2 任务清单待修。

其余已知回归风险（P1 评估）：
1. 布局回调时机由同步改为帧前——依赖"setter 立即触发回调"的代码会延迟一帧（既定语义变化，冒烟已覆盖）
2. hint 缓存失效若漏标，残余窗口 ≤1 帧后自愈
3. 深嵌套 paintTree/hint 递归受 Windows 默认 1 MB 栈限制（既有形态）

## 四、后续路线（未完成，下次继续）

| 阶段 | 内容 | 预期收益 | 风险 |
|---|---|---|---|
| P2 | 脏矩形 + 局部上传 + 全帧跳过 + PopClip 修复 | 静止帧成本趋近 0；深嵌套稳态帧下降 | 高（漏画，需逐像素验证 + 全量回退） |
| P3 | 事件命中空间索引 | 2 万控件鼠标移动免全树扫描 | 中 |
| P4 | 批量加载 API / 对象池 / 分帧 | 万级控件构建提速 | 中 |
| P5 | GL program / 字形图集跨窗口共享 | window_churn 640 窗口 16.6 s 大幅下降 | 中 |
| P6 | 文本测量缓存 / 超宽行特判 | text_5mb 345 ms 下降 | 中 |
| P7/P8 | 视图族窗口内布局 + 控件级虚拟化 | **GB 级数据主战场**：List/Table/Tree 只实例化可见项 | 高（行为保真） |

> 阶段 prompt 与 Claude Code 输出日志保存在 `.optimize/`，可直接复用续跑。

## 五、当前代码状态

- 分支 `perf/optimize-2026`，HEAD = `90acb93`，工作区干净
- P1 产物 `x64/Release/Zekit.lib` 已重新生成（2026-12-17 18:54）
- **尚未 push**，也尚未合并回 `main`

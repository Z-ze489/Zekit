# Zekit 边界压力测试结果

被测版本：Zekit 1.0.0，commit `961c2bf`（2026-12-17）
环境：Linux x64 / Ubuntu 22.04 / GCC 11 / Xvfb 1600x1200 + Mesa 软件渲染（Vulkan 无驱动，自动回落 OpenGL）
构建：`cmake --preset linux-release` → `libZekit.a`，探针 Release；另有一份 `-fsanitize=address` 构建用于抓静默越界。

## 结论

**24 条边界用例，只有 1 条把它干崩：多线程改控件树，5/5 段错误。**
其余 23 条（窗口尺寸极值、深嵌套、批量增删、5MB 文本、非法参数、索引越界、弹层拆解、渲染后端切换、关闭后继续调用）全部存活；ASan 版本对这些用例零报告。
解码器 fuzz 15,200 个畸形输入（另加 1,200 个手工恶意头）零崩溃零越界。

## 唯一崩点

`thread_touch`：后台线程 `AddWidget` / `RemoveWidget`，主线程同时 `PollEvents` + `RenderNow`。

- Release：`SIGSEGV`，5 次全中。
- ASan：`heap-use-after-free`，`Kit::LayoutBase::EnsureLayout()` 读已被 `vector<Widget*>` 扩容释放的指针
  （`ZeLayoutBase.cpp:105` ← `Zekit.cpp:1588` `RenderFrame` ← `ZeWindowX11.cpp:2727`）。
- 单进程串跑全部用例时，同一段代码不是秒崩而是**卡死**（14 分钟无进展被 timeout 杀掉）——竞态的表现不固定。

判定：GUI 库普遍要求 UI 线程独占，这条属于**调用方违约**，不是库 bug；但库没有任何断言/调试期保护，违约时表现为 UAF 而不是"明确报错"，踩坑的人会以为是库坏了。

## 其余用例结果

| 分类 | 用例 | 结果 | 观测 |
|---|---|---|---|
| 窗口 | size_extremes 0/1/负/极大 | 过 | 负值与 0 被钳到 1x1，20000x12000 真实建成 |
| 窗口 | size_absurd 200000x120000 | 过 | 实际只到 3392x54464，RSS 峰值 772 MB，无错误返回 |
| 窗口 | size_rapid 60 次抖动 | 过 | — |
| 窗口 | window_churn 1280 个子窗口 | 过 | 640 个 16.6 s，RSS 稳定在 ~92 MB（80/160 轮一样，非线性泄漏）；**每个子窗口都重建 GL 上下文并重编着色器**，GLSL 4.60 失败→降档 450 的日志刷屏 |
| 窗口 | lifecycle_abuse 关闭后继续调用 | 过 | 不崩；`GetClientSize` 返回陈旧 320x240；`RenderNow` 在已销毁表面上 `eglSwapBuffers err=0x3001` |
| 布局 | nest_deep 8 层阶梯 | 过 | 1024→0.4 s，2048→1.4 s，4096→7.5 s，8192→47 s：**O(n²)**，无栈溢出 |
| 布局 | flex_insane grow=1e9/负/NaN/inf、负 margin | 过 | 无崩溃，布局值退化但不炸 |
| 布局 | layout_callback_mutation 回调里改树 | 过 | 自重入 20 次后自行收敛 |
| 控件树 | churn_widgets 3 万次增删 | 过 | 200×(50 add + clear)，RSS 31→37 MB |
| 控件树 | visibility_zorder 60 层重叠 + 反复显隐/禁用 | 过 | — |
| 控件树 | theme_flip 300 次亮/暗切换 | 过 | RSS +12 KB，无脏区异常 |
| 控件树 | scroll_extremes 2000 行滚动 ±1e9 与内容收缩 | 过 | 上界钳制正确，收缩后 max 归零 |
| 控件树 | many_widgets 20000 个 label | 过 | 构建 117 ms，首 2 帧 284 ms，RSS +49 MB |
| 文本 | text_huge 20 万/50 万字符 | 过 | — |
| 文本 | text_5mb 5 MB 灌进 TextArea | 过 | SetText 0 ms，3 帧 345 ms；开 wordwrap 正常 |
| 文本 | text_unicode 全角/CJK/emoji/组合字符/孤立代理项/NUL | 过 | 不崩，UTF-8 解码不炸 |
| 文本 | remove_focused 删掉正在聚焦的输入框再敲键盘 | 过 | 焦点控件被删后键盘事件不崩（ASan 也干净） |
| 参数 | invalid_params NaN/inf/负尺寸/非法枚举/2.0 色值 | 过 | 全部吞掉，无崩溃 |
| 参数 | widget_index_abuse 表格/树/下拉/滑块/标签页/分页/分隔条越界索引 | 过 | 越界索引被静默忽略，反向区间、1e9 宽度、0 步长都不炸 |
| 弹层 | popup_teardown tooltip 目标被删、下拉弹层开着删宿主、模态框开着关宿主 | 过 | 三条都过，ASan 零报告 |
| 后端 | backend_switch Software↔OpenGL↔Vulkan↔External↔非法枚举 | 过 | 返回值正确，Vulkan 无驱动自动回落 GL；切非法后端后 resize 时 `eglSwapBuffers` 报一次 0x3001 |
| 坐标 | dpi_info / click_hit | 过 | 点真实命中（xdotool 点在按钮上，clicks=1）；DPI 缩放 100 DPI→1.0417 |
| 线程 | thread_touch | **崩** | 见上 |

## 两个"不算崩但会咬人"的点

1. **`SetSize` 在布局容器里不生效**：`VBoxLayout` 子项交叉轴默认拉伸，`Label.SetSize(200,40)` 实得 900x40、`Button.SetSize(200,80)` 实得 500x80。要生效得配 `SetAlignSelf`，但接口上没有任何提示。
2. **超尺寸静默截断**：`SetSize(200000,120000)` 最终 3392x54464，没有 `false` 返回、没有日志，内存却先涨到 772 MB。

## 复现

```bash
cd zekit-probe
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DZEKIT_BUILD_EXAMPLES=OFF
cmake --build build -j
./run_all.sh                                   # 每条用例独立进程 + 独立 Xvfb，输出 logs/
ZEKIT_NEST_DEPTH=8192 ./build/zekit_probe nest_deep
ZEKIT_WINDOW_ROUNDS=160 ./build/zekit_probe window_churn
./build/codec_fuzz 6000 ../Zekit/assets/gallery.png ../Zekit/assets/gallery.gif
```

ASan 版：

```bash
cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DZEKIT_BUILD_EXAMPLES=OFF \
      -DCMAKE_CXX_FLAGS="-fsanitize=address -g -O1" -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address"
cmake --build build-asan -j
ASAN_OPTIONS=detect_leaks=0 LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a ./build-asan/zekit_probe thread_touch
```

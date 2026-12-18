# Zekit

面向 Windows 与 Linux 的 C++20 桌面 GUI 控件库。

窗口、消息循环、GPU 渲染、控件、布局、文字与输入法全部收在一个静态库里，下游链接**一个文件**即可 ——
不必装 FreeType、不必装 Vulkan SDK。

[English README](README.md)

![Zekit Control Gallery](assets/gallery.gif)

*Control Gallery —— 把库里每个控件摆在一个窗口里，亮 / 暗主题运行期切换。源码在 `examples/gallery`。*

## 核心特性

- **值语义的控件树** —— 控件按值构建，用 `win.AddWidget(btn)` 交出去，
  之后改用它的返回值（引用）；不需要 `new` / `delete`，也不用成员变量保活，析构时自动注销
- **GPU 渲染，多后端** —— Windows 默认 D3D12（失败自动回退 OpenGL 4.6 Core），
  可切 Vulkan 1.0+；Linux 走 OpenGL（EGL）或 Vulkan。三套后端共用同一份控件层与显示列表，
  同一界面输出一致。后端按窗口选：`win.UseRenderer(Rhi::Api::Vulkan)`
- **任意 Shape 图元** —— 圆角矩形、描边、阴影、透明度，以及圆 / 弧 / 直线 / 多边形 /
  贝塞尔 / Catmull-Rom
- **布局系统** —— VBox / HBox / Grid / Flow，flex 风格属性
  （`flexGrow` / `alignSelf` / margin / min·max 尺寸），也支持手动摆位。
  布局容器本身就是控件，没有独立的 "layout 对象"
- **文字与字体** —— FreeType 光栅化，UTF-8 全程安全，代理对与 emoji 不乱码；
  字体渲染器不依赖图形 API
- **完整中文输入** —— IMM32：合成拼音自绘、候选窗跟随光标、结果提交去重
- **主题系统** —— 亮/暗双主题 + 六态取色，每个颜色槽可覆写，可跟随系统深色模式
- **全局控件样式** —— `Kit::style<Kit::Button>.Set(...)` 一次设定全进程 Button 的样式。
  样式槽由**控件自己**声明（`static ButtonStyle& StyleSlot(Theme&)`，写在 `ApplyTheme` 旁边），
  不存在中心映射表：控件只声明它真正读取的那一段，派生类自动继承，
  读别的段的控件自己覆盖（Sidebar -> SurfaceStyle、CodeEditor -> CodeStyle）。
  布局/滚动视图不声明样式槽，`style<Kit::Panel>` 是编译期错误而不是静默无效。
  变体用**类型标签**选择，没有字符串、没有样式表文本：
  `style<Kit::Button, Primary>.Set(...)` + `btn.SetStyle<Primary>()`。
  `SetGeometry({ w, h })` 设尺寸（位置归布局管），字号在样式结构里
  （`s.text.font.pixelSize`）。单个实例用 `SetUseGlobalStyle(false)` 绕开。
  覆盖在注入前折进主题副本，切换主题不会丢。
- **多窗口** —— 任意多个窗口并存，一处 `exec()` 驱动全部
- **统一回调协议** —— 每个 `SetOnXxx` 都有无参版和收发件人 `Widget&` 版，
  后者不需要捕获任何引用，绕开值语义的搬移坑
- **控件可寻址** —— `objectName` + `FindWidget<T>` / `FindWidgetDeep<T>` / `FindAll<T>` / `VisitTree`

## 架构

```
Kit     控件树 / 布局 / 主题 / 事件派发 / 焦点        ← 平台无关，一份代码
 │
 ├─ Plat  IWindow：窗口 / 消息泵 / 输入翻译 / IME / 剪贴板
 │        Win32、X11、Wayland
 │
 └─ Rhi   IBackend：Init / DrawFrame / Resize / Shutdown
          OpenGL、Vulkan、D3D12、EGL
```

两条硬约束：平台相关代码一律用**编译期分支**（Linux 上编到 `#include <windows.h>` 是编译失败，
不是运行期才炸）；`Plat` 层不认识 `Kit`，只依赖 `IWindowHost` 接口。

## 编译

需要 **CMake ≥ 3.22**、**C++20** 编译器（MSVC 19.3x / GCC 11+ / Clang 14+）。
源文件清单只有一处（`cmake/ZekitSources.cmake`），新增 .cpp 自动进构建。

### Windows（主力平台）

选与你 Visual Studio 版本对应的 preset：

```bat
:: Visual Studio 2026
cmake --preset windows-msvc
cmake --build --preset windows-msvc-release

:: Visual Studio 2022
cmake --preset windows-vs2022
cmake --build --preset windows-vs2022-release
```

产物：`x64\Release\Zekit.lib`（Debug 落 `x64\Debug\`）。

想用 Ninja（增量最快）：在 **Developer Command Prompt** 里（保证 `cl.exe` 在 PATH）

```bat
cmake --preset windows-ninja
cmake --build --preset windows-ninja
```

**要单文件 exe**（不能要求用户先装 VC++ 运行时）用静态 CRT 变体，产物落在另一个目录，
两种 CRT 的目标文件不可能混链：

```bat
cmake --preset windows-msvc-mt
cmake --build --preset windows-msvc-mt-release     :: → x64\ReleaseMT\Zekit.lib
```

### Linux

```bash
sudo apt install build-essential cmake libx11-dev libgl-dev libegl-dev pkg-config

cmake --preset linux-release
cmake --build --preset linux-release -j
```

产物：`build/linux-release/libZekit.a`。

Vulkan 走运行期 `dlopen`，没装 Vulkan 驱动的机器会自动回退 OpenGL，而不是起不来。
目前支持 X11 与 Wayland 两种显示后端。编译时检测到 `wayland-client` / `wayland-egl` /
`wayland-cursor` / `xkbcommon` 以及 `wayland-protocols`、`wayland-scanner` 时自动编入
Wayland 后端，缺任何一个就只编 X11。运行时按环境变量选择：设了 `WAYLAND_DISPLAY`
走 Wayland，否则走 X11，`ZEKIT_WINDOW_BACKEND=x11|wayland` 可强制指定。

Wayland 下通过 `wl_shm`（软件）或 EGL 绘制，窗口状态走 `xdg-shell`。协议本身没有服务端
装饰，因此窗口使用库自带的 `TitleBar` 绘制标题栏；窗口定位请求在该协议下只是建议，
最终位置由合成器决定。

### 在自己的工程里用

```cmake
# 作为子目录
add_subdirectory(path/to/Zekit)
target_link_libraries(my_app PRIVATE zekit::zekit)

# 或者安装后用 find_package
#   cmake --install build/msvc --config Release --prefix C:/libs/zekit
find_package(Zekit REQUIRED)
target_link_libraries(my_app PRIVATE zekit::zekit)
```

`zekit` 以 PUBLIC 方式链平台系统库，`user32` / `d3d12` / X11 这些不用自己记。

### 编译示例程序

示例**默认不编**——直接跑 `cmake --preset windows-msvc` 只得到 `Zekit.lib`，没有程序。
要出程序必须显式打开开关：

```bat
cmake --preset windows-msvc -DZEKIT_BUILD_EXAMPLES=ON
cmake --build --preset windows-msvc-release
```

也可以单独配示例目录（它会把库作为子目录带进来，不需要事先编库）：

```bash
cmake -S examples/gallery -B build/gallery
cmake --build build/gallery -j
```

两种方式产物都落在 **`<构建目录>/bin/ZekitGallery.exe`**，与生成器无关，也没有
Release/Debug 子目录：

| 用的构建目录 | 可执行文件 |
|---|---|
| `build/msvc`（preset） | `build/msvc/bin/ZekitGallery.exe` |
| `build/gallery`（单独配） | `build/gallery/bin/ZekitGallery.exe` |

配置结束时 CMake 会把完整路径打出来：

```
--   library : .../Zekit/x64/<Config>/Zekit.lib
--   gallery : .../build/msvc/bin/ZekitGallery.exe
```

没加开关时会给一句提示：

```
-- Examples are NOT built. For the Control Gallery, configure with -DZEKIT_BUILD_EXAMPLES=ON
```

### 双击没反应、窗口没出现、进程一闪就退

Zekit 在运行时才创建窗口、加载显卡驱动。缺东西时的表现几乎总是同一个：
**进程启动后立刻退出 —— 没有窗口、没有弹窗、没有任何报错**。原因基本只有两个。

**1. 目标机器没有 VC++ 运行时。** 默认 `/MD` 构建的 exe 导入
`VCRUNTIME140.dll` 和 `MSVCP140.dll`。没装 VC++ 2015–2022 运行时的机器上，
Windows 会在 `main` 执行之前就把进程杀掉：什么都不打印，什么都不显示。
**要把 exe 发给别人，必须用静态 CRT 那套构建：**

```bat
cmake --preset windows-msvc-mt -DZEKIT_BUILD_EXAMPLES=ON
cmake --build --preset windows-msvc-mt-release
```

确认一个 exe 到底依赖什么：

```bat
dumpbin /dependents ZekitGallery.exe
```

能发出去的 exe 只列系统 DLL（`USER32`、`D3D12`、`OPENGL32` 这些）。
看到 `VCRUNTIME140.dll` / `MSVCP140.dll` 就说明它在干净机器上起不来。

**2. 窗口根本没创建出来**（没有显卡驱动、远程桌面、DISPLAY 不可用）。
库的回落顺序是 D3D12 → OpenGL → Vulkan，三套全失败时就没有窗口可显示。
挂一个控制台启动，看库到底报了什么：

```bat
set ZEKIT_CONSOLE=1
ZekitGallery.exe
```

Linux 上直接从终端运行即可 —— `main()` 本来就有控制台，诊断信息直接打到 stdout。

第三种少见情况：exe 放在网络盘或没有写权限的目录里，着色器缓存写不进去。
先复制到本地磁盘再试。

## 快速上手

```cpp
#include <Zekit.h>
#include <ZeButton.h>

int main() {
    Kit::Window win;

    // AddWidget 接管所有权并返回引用。之后配置这个引用，不要再碰传进去的那个局部变量
    // ——它已经被移走了。
    Kit::Button& ok = win.AddWidget(Kit::Button("OK"));
    ok.SetGeometry(50, 50, 220, 60);
    ok.SetOnClick([](Kit::Widget&) { /* ... */ });

    win.Show();
    return win.exec();         // 消息循环 + 渲染循环，关窗时返回
}
```

手写 `int main()` 出来的是控制台程序。想要窗口程序（Windows 上不弹黑窗）且各端一份代码，
用 `<ZekitApp.h>` 的 `ZEKIT_APP_ENTRY(name) { ... }`。

### 最近新增的 API

- `TabView::SetClosable(bool)` / `RemoveTab(int)` —— `<ZeTabView.h>`：`tabs.SetClosable(true); tabs.RemoveTab(0);`
- `ToolBar::SetOverflow(Overflow::{Clip, Wrap, More})` —— `<ZeToolBar.h>`：`bar.SetOverflow(Kit::ToolBar::Overflow::More);`
- `Splitter::SetInitialRatio(float)` / `SetHandleFocusable(bool)` —— `<ZeSplitter.h>`：`split.SetInitialRatio(0.3f); split.SetHandleFocusable(true);`
- `FileDialog` 内建回退 —— `<ZeFileDialog.h>`：无 zenity/kdialog 时自动用内建对话框；`ZEKIT_FILE_DIALOG=builtin`（或 `native` / `auto`）可强制指定。
- `MenuBar` 键盘模式 —— `<ZeMenuBar.h>`：任意焦点下按 F10 或 Alt 进入菜单栏键盘导航（`isKeyboardActive()`）。
- `Pagination` 对齐与折叠 —— `<ZePagination.h>`：`pg.SetAlign(Kit::Pagination::Align::Center); pg.SetMaxButtons(9);`（另有 `SetShowEdges` / `SetShowArrows`；宽度自适应折叠，←/→/Home/End 页码语义）。
- `TableView` 排序与比较器 —— `<ZeTableView.h>`：`tb.SetSortingEnabled(true); tb.SetColumnComparator(2, [](const std::string& a, const std::string& b){ return std::stod(a) < std::stod(b); });`（Asc/Desc/None 三态、`SetColumnSortable`、`SetOnSortChanged`）。
- `TextEditBase` 撤销/重做 —— `<ZeTextEditBase.h>`：`edit.Undo(); edit.Redo(); edit.SetUndoLimit(100);`（Ctrl+Z / Ctrl+Y 或 Ctrl+Shift+Z；InputBox / TextArea / CodeEditor 统一；另有 `InsertText` / `AppendText`）。
- `TreeView` 复选框与内联重命名 —— `<ZeTreeView.h>`：`tv.SetCheckable(true); tv.SetNodeChecked(id, true); tv.SetRenamable(true); tv.SetOnNodeRenamed(...);`（三态父子联动，双击或 F2 重命名）。
- `CodeEditor` 查找栏 —— `<ZeCodeEditor.h>`：`editor.OpenFindBar(); editor.FindNext();`（Ctrl+F，输入框 + `3/17` 计数 + Aa 大小写开关，Enter / Shift+Enter 循环，Esc 关闭并恢复选区；`TextEditBase::FindMatches` / `SetMatchHighlights` / `SelectRange`）。
- `Widget::fadesWhenDisabled()` / `Theme::disabledContentOpacity` —— `<ZeWidget.h>` / `<ZeTheme.h>`：16 个展示/容器控件禁用后以 `alpha=0.55` 淡出；自带 disabled 配色的控件通过该虚函数 opt-out。

## 文档

手册以 **Zekit Guide** 的形式发布：独立离线阅读器，随每个
[Release](../../releases) 附带 `exe`（Linux 端为可执行文件），下载解压即用，不需要联网。

> 手册正文为中文，代码示例为英文。英文版在制作中。

## 目录结构

```
Zekit/
├── CMakeLists.txt          统一构建入口
├── CMakePresets.json       现成 preset（VS 2022 / 2026、Ninja、GCC）
├── cmake/ZekitSources.cmake  唯一的源文件清单
├── Zekit/
│   ├── include/            公开头文件——下游只需要这一个 include 目录
│   ├── *.cpp / *.h         实现（Plat / Kit / Rhi）
│   ├── third_party/        FreeType 2.14.1 源码（编进库里）
│   └── shaders/            Metal 着色器源码（为苹果端保留）
├── inc/                    第三方头文件：Vulkan、SOIL2、glad
├── examples/gallery/       Control Gallery
└── assets/                 截图
```

## 平台支持

| 平台 | 状态 | 说明 |
|---|---|---|
| Windows 10/11 x64 | **主力** | D3D12 / OpenGL 4.6 / Vulkan 1.0+ |
| Linux x64 | **支持** | OpenGL（EGL）/ Vulkan；X11 与 Wayland |
| macOS / iOS | 有源码，未实机验证 | Metal 后端已写，未编译过 |
| Android | 有源码，仅在模拟器验证 | 二合一设备鼠标输入未解决 |
| 鸿蒙 | 有源码 | 仅模拟器，未发布 |

对外只发布和支持 Windows 与 Linux。其余平台代码留在树里，是因为分层让它们写起来很便宜，
但不作为可用目标提供。

## 为什么长这样

第一版按 Qt 的方式组织：每个控件持有自己的几何和 OpenGL 绘制代码。按钮知道怎么画一个
圆角矩形，滑块知道怎么画凹槽和滑块头。

这种结构能撑到二十几个控件。再往后，改一次圆角抗锯齿的宽度就要动二十来个文件，漏掉三个，
然后屏幕上那个按钮明显比旁边那个虚。三个后端意味着这些决定要重复三份。而每个新控件都是
先写绘制代码，再想它是什么。

Zekit 把这两件事分开：控件只产出显示列表——顶点、颜色、UV、圆角参数；渲染器消费它。
没有任何一个控件文件包含 draw call：`glDrawElements` 只出现在一个文件里，和
`vkCmdDrawIndexed` 挨着。

这个结构不是发明的。Skia、Flutter、Chromium 都这么做。我第一次看到它在真实产品里跑起来
是在 Blender——界面和 3D 视口走同一个 draw manager，谁都不知道对方在画什么。

换来的是：80 多个控件共享一个渲染器，新增后端 800–1,500 行，新增控件永远不碰 GPU 代码。

这个结构是在更早的一版、仅支持 Windows 的库里定下来的，那时还没有任何 AI 参与。
Zekit 没有重新设计它，只是把它扩展到三个后端、两个平台。

## 开发方式

架构、API 设计与其中的取舍由我负责——暴露什么、隐藏什么、不做什么，都是我的判断。
实现代码在 AI 辅助下编写：先用模型起草，再由我逐行审阅、编译和测试。
通不过完整构建和测试的代码不会留在树里。

写在这里而不是留给读者猜，因为打算依赖这个库的人有权知道它是怎么来的。

## 许可

MIT，见 [LICENSE](LICENSE)。

随库分发的第三方代码各自保留其许可，发布二进制前请阅读
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

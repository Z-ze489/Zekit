# 第三方组件声明

本文是 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 的中文版本，便于阅读。

Zekit 本身采用 MIT 许可证，见 [LICENSE](LICENSE)。

下面列出的组件被包含在、或链接进由本仓库构建的二进制文件中。如果你分发这样的二进制文件，请把本文件一并附上。

这些组件中没有 GPL、LGPL 或 AGPL 授权，全部允许用于闭源产品。

> 说明：许可证正文保留英文原文。法律文本的翻译不具效力，以英文原文为准；此处提供的中文仅为帮助理解。

---

## FreeType 2.14.1

版权归 David Turner、Robert Wilhelm、Werner Lemberg 所有，年份 1996-2002、2006。

FreeType 提供两种许可证，Zekit 采用 FreeType License（FTL），全文位于
`Zekit/third_party/freetype-2.14.1/docs/FTL.TXT`。

以二进制形式分发时，需在产品文档中声明以下内容（FTL 第 2 条）：

> Portions of this software are copyright © 2025 The FreeType Project
> (https://freetype.org). All rights reserved.

中文大意：本软件的部分内容版权归 FreeType 项目所有（https://freetype.org），保留所有权利。

FTL 同时要求，未经书面许可不得使用 FreeType 的名义为衍生产品背书。

---

## nanosvg / nanosvgrast

上游：https://github.com/memononen/nanosvg
提交：`239e102ec2c691f2902e20ace2ed36ee4a35cfe6`。

版权归 Mikko Mononen 所有（2013-14）。

采用 zlib 许可证，全文见 `Zekit/third_party/nanosvg/LICENSE.txt`。在
`nanosvg.h` 的 `nsvg__parseStyle` 中应用了一处安全修补（修复尾部分号/空白导致的越界读），
并在单个编译单元中通过上游实现宏引入，用作内置图片解码器的 SVG 解析器与软件光栅化器。
Zekit 在库外增加了独立的输入净化、资源限制与解码封装。

---

## libwebp 1.4.0

上游：https://github.com/webmproject/libwebp（标签 `v1.4.0`）。
在 `Zekit/third_party/libwebp/` 下仅引入解码子集（decoder、DSP 与工具文件，
不含编码器、封装器、示例与测试）。内部头 `src/dsp/lossless.h` 移除了仅编码器使用的
声明；详见 `Zekit/third_party/libwebp/README.md`。

版权归 Google Inc. 所有（2010）。

采用 BSD 3-Clause 许可证，全文见 `Zekit/third_party/libwebp/LICENSE`；
WebM 专利授权见 `Zekit/third_party/libwebp/PATENTS`。

```
Copyright (c) 2010, Google Inc. All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

  * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.

  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in
    the documentation and/or other materials provided with the
    distribution.

  * Neither the name of Google nor the names of its contributors may
    be used to endorse or promote products derived from this software
    without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

---

## glad 0.1.36

由 glad（https://glad.dav1d.de）生成的 OpenGL 加载器。该项目将生成的代码置于公有领域、WTFPL 或 CC0 之下。
Zekit 只分发生成的结果（`inc/glad/`），不分发生成器本身。

---

## Vulkan-Headers

版权归 The Khronos Group Inc. 所有，年份 2015-2026。

采用 Apache License 2.0 或 MIT。仅包含头文件（`inc/Include/vulkan/`、`inc/Include/vk_video/`）。
Vulkan 运行时在程序运行时从显卡驱动加载，不随 Zekit 分发。

许可证全文：https://www.apache.org/licenses/LICENSE-2.0

---

## Khronos khrplatform.h

版权归 The Khronos Group Inc. 所有，年份 2008-2018。

条款与 MIT 基本一致，区别仅在于把 "Software" 称作 "Materials"：

```
Permission is hereby granted, free of charge, to any person obtaining a
copy of this software and/or associated documentation files (the
"Materials"), to deal in the Materials without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Materials, and to
permit persons to whom the Materials are furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be included
in all copies or substantial portions of the Materials.

THE MATERIALS ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
MATERIALS OR THE USE OR OTHER DEALINGS IN THE MATERIALS.
```

---

## 系统库

Zekit 链接操作系统提供的库，这些库不随 Zekit 分发。

Windows：`user32`、`gdi32`、`advapi32`、`shlwapi`、`winmm`、`imm32`、
`gdiplus`、`ole32`、`shell32`、`d3d12`、`dxgi`、`d3dcompiler`、`uuid`、
`opengl32`。

Linux：`X11`、`GL`、`EGL`、`dl`、`pthread`、`wayland-client`、`wayland-egl`、
`wayland-cursor`、`xkbcommon`。

Vulkan：在程序运行时通过显卡驱动加载。

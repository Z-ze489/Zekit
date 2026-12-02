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

## GLM 1.0.0

版权归 G-Truc Creation 所有，年份 2005 至今。

GLM 采用双许可证：Happy Bunny License（MIT 的修改版）或 MIT 许可证。Zekit 采用 MIT 许可证。

```
MIT License

Copyright (c) 2005 - G-Truc Creation

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

---

## SOIL2

版权归 Martín Lucas Golini 所有，年份 2020。

采用 MIT No Attribution（MIT-0）。这是 MIT 最宽松的变体，不要求保留版权声明。
该项目基于 Jonathan Dummer 于 2007 年发布的 SOIL 库，原库已进入公有领域。

```
MIT No Attribution

Copyright 2020 Martín Lucas Golini

Permission is hereby granted, free of charge, to any person obtaining a copy of this
software and associated documentation files (the "Software"), to deal in the Software
without restriction, including without limitation the rights to use, copy, modify,
merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED,
INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A
PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF
CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE
OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

---

## stb_image 2.30

作者 Sean Barrett。公有领域，也可选择 MIT 许可证。

涉及文件：`inc/SOIL2/stb_image.h`、`inc/SOIL2/stb_image_write.h`，以及同目录下由 stb 派生的相关头文件。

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

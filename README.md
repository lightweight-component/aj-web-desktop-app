# AJ Web Desktop App

C++ 桌面宿主通过 XPCOM 加载 UXP 6.10.0，示例页面使用本地 Vue 3.5.48。Windows x86 具备窗口和交互实验代码。Linux 和 macOS 目前只有加载探针，尚未验证原生窗口渲染。

> 旧 Windows 实验程序曾被 Defender 隔离，原因尚未确认。本仓库不包含旧 EXE 或压缩包。迁移只验证源码编译与文件完整性，未运行应用。运行测试前应先处理该告警。

## 目录

| 路径 | 内容 |
| --- | --- |
| src/core/Xpcom.h | 共享接口标识、组件名、虚表调用约定 |
| src/windows/main.cpp | Win32 窗口、内核加载、事件循环与自测 |
| src/linux/probe.cpp、src/macos/probe.cpp | GTK 和 Cocoa 加载探针 |
| web/ | Vue 任务列表、普通 HTML 对照页和本地依赖 |
| runtime/ | 本机运行时，按平台分目录，Git 只保存占位文件 |
| scripts/ | 准备运行时、构建和内存测量脚本 |
| docs/ | [UXP 6.10.0 编译与裁剪备忘](docs/uxp-build-notes.md)、[Windows 实验说明](docs/windows.md)和[历史测量数据](docs/memory.csv) |

## Windows x86

最低目标为 Windows 8.1（需要 Universal CRT），FLTK 对照构建固定为 1.4.5。已完成[导入表核对与构建验证](docs/windows-81.md)，仍需 Windows 8.1 实机或虚拟机验收。

默认仍使用原生 Win32 窗口。另有 [FLTK 1.4.5 嵌入实验及性能对比](docs/fltk-comparison.md)，两个实验程序放在 `dist/compare`，共用同一份 UXP 和 Vue 页面。

本机已迁移 runtime/win32。新克隆的仓库需要从 K-Meleon 76.5.5 的 Win32 发行目录准备文件，适用 BuildID 为 20261214185720。使用 PowerShell 7 执行以下命令，路径需指向原始发行目录。

```powershell
.\scripts\prepare-runtime.ps1 -Source 'X:\path\to\Release'
```

脚本核对 xul.dll 的 SHA-256，保留基础组件与许可证，删去 omni.ja 的预编译缓存和自动断词词典。当前面向可信离线页面，未验证 HTTPS、视频、WebGL 和外部网页。更换内核需要重新核对 ABI。

构建可以使用 PATH 中的 Zig 0.13.0，或通过 -Zig 指定其完整路径。也可以使用带有 Win32 C++ 工具链的 Visual Studio 和 CMake 3.20 以上版本。两种方式都将宿主和页面资源输出到 dist/win32。

```powershell
.\scripts\build.ps1
```

```powershell
cmake -S . -B build/vs -G "Visual Studio 17 2022" -A Win32
cmake --build build/vs --config Release
```

运行时从可执行文件旁读取 index.html、vendor 和 runtime。原有 --test 交互检查及 scripts/measure.ps1 保留，测量结果输出到 build/memory.csv。详细限制见 [Windows 实验说明](docs/windows.md)。

## Linux 和 macOS

在目标平台执行 cmake -S . -B build/native 和 cmake --build build/native 生成 aj-probe。探针支持 --load-only，完整模式进一步检查浏览器实例和导航接口。Pale Moon 35.1.1 的二进制发行包需单独准备。

- Linux x64 使用 runtime/linux-x64/palemoon，探针工作目录为 runtime/linux-x64，动态库搜索路径应包含该 palemoon 目录的绝对路径。
- macOS 在 runtime/macos-arm64 或 runtime/macos-x64 放置独立的测试应用副本，探针与 XUL 同置于 Contents/MacOS 并从该目录启动，保留 Contents/Resources。未验证签名与窗口生命周期。
- runtime/win64 目前仅预留目录。

根目录 LICENSE 适用于本项目自有代码。Vue 许可见 web/vendor/Vue-LICENSE.txt，第三方运行时遵循各自许可。

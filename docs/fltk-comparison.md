# FLTK 与原生 Win32 嵌入 UXP 对照实验

2026-12-31，Windows x86。目标是估算保留同一个浏览器内核和页面时，换用 FLTK 顶层窗口与事件循环的代价。默认构建保持 Win32，不要求安装 FLTK。

## 结果

两个程序都加载了同一份 Vue 3.5.48 生产版和四行任务列表，完成了页面自检、缩放、模拟鼠标点击、列表更新及正常退出。缩放后两边都收到 `AJ resized 618 155`，采样像素 BGR 均为 `382611`，点击后收到 `AJ click 1`。两组都记录到 UXP 图形驱动版本检测警告，未阻止本次绘制与交互。

| 指标 | Win32 | FLTK | FLTK 增量 |
| --- | ---: | ---: | ---: |
| EXE 字节 | 58,368 | 608,768 | 550,400 |
| EXE KiB | 57.0 | 594.5 | 537.5 |
| 启动至 Vue 就绪中位数 ms | 459.1 | 737.4 | 278.3 |
| 启动至 Vue 就绪均值 ms | 490.7 | 695.3 | 204.5 |
| 启动范围 ms | 369.8–713.7 | 497.7–896.9 | — |
| 平均工作集 MiB | 62.86 | 63.24 | 0.38 |
| 平均私有工作集 MiB | 26.06 | 26.20 | 0.14 |
| 平均私有提交 MiB | 44.90 | 45.01 | 0.12 |
| 各轮峰值工作集均值 MiB | 65.02 | 65.51 | 0.50 |

增量按舍入前的值计算。详见[逐轮记录](fltk-comparison.csv)。FLTK 静态链接，无需额外的 FLTK DLL。两者共用约 56.65 MiB 的 `runtime` 目录（59,401,806 字节），表中 EXE 大小不含此目录或网页资源。

### 测法与限制

- 每组先预热一次，然后交替先后顺序，各测六个新进程。两组顺序使用同一配置目录和文件缓存。未清空操作系统缓存，不能当作重启电脑后的冷启动数据。
- 在调用 `Process.Start()` 前启动计时，读到 `PASS: page script updated document.title` 时停止。该信号由 Vue 自检通过触发，先于宿主真正显示页面。管道传输和测量进程调度会引入误差。六轮中五轮 FLTK 更慢，时间范围有重叠，不能把差值归因于 FLTK 库本身的固定开销。
- 就绪后等待 3 秒，采集一次私有工作集，再按 200 ms 间隔采集 10 次工作集与私有提交。峰值取关闭前查询到的进程历史峰值。只统计宿主进程，各指标不能相加。没有测试大页面、长时间运行或其他操作系统。
- 两组均用 Zig 0.13.0，目标 `x86-windows-gnu`，C++17、`-O2 -DNDEBUG -s`，关闭异常和 RTTI。FLTK 1.4.5 使用静态核心库，关闭 GDI+、OpenGL、SVG 与打印选项。这里的 Win32 也按同样参数单独构建，不能直接和默认 `scripts/build.ps1` 的文件大小比较。

## 实现

[main.cpp](../src/windows/main.cpp) 共用 UXP 初始化、导航、标题回调和测试逻辑。保留原有 `typeChromeWrapper` 参数 3。仅当定义 `AJ_FLTK` 时启用 [FltkHost.h](../src/windows/FltkHost.h)。

- `Fl_Window` 创建顶层窗口，`fl_xid` 借出 HWND。FLTK 需要先调用 `show()` 建立句柄，随后隐藏并调整为与 Win32 相同的 820 × 560 外框，可能短暂闪窗。UXP 仍在页面就绪后显示。
- `SetWindowSubclass` 将就绪、缩放、关闭和自测消息转发给共享逻辑，`Fl::wait()` 驱动事件分发。退出时先停止循环，拆除 UXP 子窗口，再解除子类化并由 FLTK 释放父窗口。
- 这是 Windows 下的混合实现。仍需 Win32 消息和 HWND，不能据此推断 Linux GTK 或 macOS Cocoa 可以直接使用同样的父窗口接口。

## 复现

准备好 [Win32 运行时](../README.md)、PowerShell 7、完整 Zig 0.13.0、CMake 和 Ninja。解压 [FLTK 1.4.5 官方源码包](https://github.com/fltk/fltk/releases/download/release-1.4.5/fltk-1.4.5-source.tar.gz)。本次压缩包 SHA-256 为 `EEDE1FB2B8E9C2E581E77082E15252145855C79AAD30070EE3B24AABE2F926F1`。在项目根目录运行以下命令，按实际情况修改源码路径。工具未加入 PATH 时使用 `-Zig`、`-CMake`、`-Ninja` 指定路径。

```powershell
.\scripts\build-fltk-comparison.ps1 -FltkSource D:\deps\fltk-1.4.5 -Test
.\scripts\compare-fltk.ps1 -Rounds 6
```

[构建脚本](../scripts/build-fltk-comparison.ps1) 将静态库放在 `build/fltk-x86-win81`，实验产物在 `dist/compare`。若已有匹配的 x86 FLTK 1.4.5 CMake 包，也可在项目配置时启用 `-DAJ_COMPARE_FLTK=ON`，设置 `FLTK_DIR` 并构建 `aj-compare` 目标。不同工具链的结果应单独记录。

[测量脚本](../scripts/compare-fltk.ps1) 写入 `build/fltk-comparison.csv`，保留仓库中的原始记录。测量时不要手动关闭窗口或同时运行另一个 AJ 实例。两组使用同一配置目录互斥锁。

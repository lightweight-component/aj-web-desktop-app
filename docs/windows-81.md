# Windows 8.1 x86 兼容性记录

## 构建约束

- CMake 的 Windows 目标与两个 PowerShell 构建脚本均设置 `WINVER=0x0603` 和 `_WIN32_WINNT=0x0603`。Zig 0.13.0 目标为 `x86-windows.win8_1-gnu`。详见 [Microsoft 的版本宏说明](https://learn.microsoft.com/en-us/cpp/porting/modifying-winver-and-win32-winnt)。
- 默认目标保留 Win32。可选 FLTK 构建只接受 1.4.5。CMake 使用 EXACT，PowerShell 检查源码版本和配置结果，并在独立目录编译 FLTK 的 C/C++ 代码。若提供外部静态库，还需核实库本身的编译选项。
- 目标宏限制头文件声明，不会改写已有 DLL。当前 EXE 的 PE 子系统字段仍为 6.0，DLL 为 6.0 或 6.1。未主动禁止较早系统启动，不承诺支持它们。

## 必要运行环境

Windows 8.1 原版缺少本构建使用的 Universal CRT。需要系统已提供 UCRT，例如安装了 KB2999226 或包含相应组件的后续更新。按[微软说明](https://support.microsoft.com/en-gb/servicing/os/windows/2020/04/update-for-universal-c-runtime-in-windows)，单独安装 KB2999226 之前应有 KB2919355。更新包架构按操作系统选择。仅附带 msvcp140.dll 和 vcruntime140.dll 不能替代 UCRT。

## 静态核对

对当前三个宿主与 runtime/win32 的 11 个 DLL 检查普通和延迟导入，按文件计数，重复引用未去重。两个发布目录的 DLL 与项目运行时逐个哈希相同。修改前的两个对照程序也单独检查过，结果一致。

| 对象 | 导入项 | 其中延迟导入 |
| --- | ---: | ---: |
| aj.exe | 98 | 0 |
| aj-win32.exe | 85 | 0 |
| aj-fltk.exe | 306 | 0 |
| xul.dll | 3387 | 16 |
| mozglue.dll | 160 | 16 |
| 其余 9 个 DLL | 1368 | 0 |
| 合计 | 5404 | 32 |

- 1,627 项对照 [WinExports Windows 8.1 x86 Build 9600](https://github.com/learn-more/winexports/tree/dcfa0c6860719931bfba7317b43bcb4eb27fb1bf/data/exports/nt63_x86)，2,985 项对照随包 DLL，792 项对照[微软 KB2999226 x86](https://www.microsoft.com/en-us/download/details.aspx?id=49071) 的 UCRT 转发 DLL。没有未匹配的导入项。只检查导出名字或序号，未递归解析全部系统转发链。
- xul.dll 的两个 WinRT 延迟导入按 combase.dll 解析。参考 [Windows 8 x86](https://github.com/learn-more/apisets/blob/master/data/apisetschema/06.2.9200.16384-i386.json) 和 [8.1 x64](https://github.com/learn-more/apisets/blob/master/data/apisetschema/06.3.9600.16384-amd64.json) 的映射，并确认 8.1 x86 combase.dll 导出这两个函数。微软标注 [RoGetActivationFactory](https://learn.microsoft.com/en-us/windows/win32/api/roapi/nf-roapi-rogetactivationfactory) 与 [WindowsCreateStringReference](https://learn.microsoft.com/en-us/windows/win32/api/winstring/nf-winstring-windowscreatestringreference) 最低支持 Windows 8。尚未直接读取 8.1 x86 的 API Set 映射。
- 另查二进制字符串发现较新 API 名称。FLTK 的 [Fl_win32.cxx](https://github.com/fltk/fltk/blob/release-1.4.5/src/Fl_win32.cxx) 动态查询 SetProcessDpiAwarenessContext 和 AdjustWindowRectExForDpi，检查空指针并有后备路径。xul.dll 中还见 GetThreadDpiAwarenessContext、AreDpiAwarenessContextsEqual、EnableNonClientDpiScaling 和 SetThreadDpiAwarenessContext，nss3.dll 中有 SetThreadDescription，msvcp140.dll 中有 GetTempPath2W。这些名字没有出现在其强制导入表中，字符串无法证明实际调用或缺失时的行为。

## 复查方法

完成两个构建后，在项目根目录用 Node.js 运行下列命令。参考目录分别为上述 WinExports 的 nt63_x86 文件夹、从微软 x86 MSU 的 Windows8.1-KB2999226-x86.cab 解出的 DLL 目录。无需安装该更新到开发机。脚本只读取文件。

```powershell
node scripts/check-win81.cjs D:\refs\nt63_x86 D:\refs\kb2999226-x86
```

退出码 0 表示检查范围内已匹配，1 表示直接导入缺失或子系统版本超限，2 表示仍有未覆盖的库或延迟导入。当前开发机上三个程序的 `--test` 均通过。仍需在装好 UCRT 的 Windows 8.1 桌面测试首次启动、Vue 交互、缩放、高 DPI、配置目录读写与退出，并在 64 位系统上复测 WOW64 路径。

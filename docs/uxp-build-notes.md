# AJ 的 UXP 6.10.0 编译与裁剪备忘

2026-12-31 整理。范围是 Windows x86 宿主嵌入可信本地 HTML 和 Vue 3 页面。Linux 与 macOS 目前只有加载探针，窗口嵌入和内存表现仍待验证。

**第一轮先编译未打补丁的上游 XULRunner，保留完整运行时。** 源码核对表明 AJ 的主要嵌入接口都在，尚未发现必须移植的 K-Meleon 补丁。这个判断来自静态分析。实际运行成功的是 K-Meleon 发行包里的内核，尚未编译或运行下面的上游基线。

## 1. 如何定位源码版本

先固定已知能工作的样本，以后每次只改变一个因素。

| 核对项 | 记录 |
| --- | --- |
| 原始样本 | [KMeleon76Goanna-20261214.7z](https://sourceforge.net/projects/kmeleon/files/k-meleon-dev/KMeleon76Goanna-20261214.7z/)，`k-meleon.exe` 文件版本 76.5.5.0 |
| 内核 | Goanna 渲染引擎，UXP 平台，按 XULRunner 构建。`platform.ini` 中 `Milestone=6.10.0`、`BuildID=20261214185720` |
| `xul.dll` SHA-256 | `D0F9123747EB2C669CD5906097D451A786B5D3309B405B71BDCEA52A0D6AB919`。原始压缩包、安装目录和 AJ 运行时一致 |
| 编译信息 | `omni.ja` 内的 `chrome/toolkit/content/global/buildconfig.html`，SHA-256 为 `2155A21451D67A47BAABE323D44CF6633A309BC2DED5BDBAA49E43FD38CBFB8F`。精简前后该条目一致，整个归档的哈希不同 |
| 源码线索 | DLL 中的 PDB 路径为 `F:\Projects\uxp-modern\obj-xulrunner-i686-pc-mingw32\toolkit\library\xul.pdb`。它能证明本地目录名，不能证明远程仓库地址或提交 |

[Dorian 的发布帖](https://kmeleon.sourceforge.net/forum/read.php?19,158761)说明了 12 月 14 日的 Goanna 6.10 构建。12 月 30 日的 WebExt 实验包是另一个样本。旧的 [SourceForge Mercurial 仓库](https://sourceforge.net/p/kmeleon/source/ci/default/tree/)默认分支停留在 2016 年。

| 代码来源 | 用途与证据边界 |
| --- | --- |
| [boisso/kmeleon 的 12 月 14 日提交](https://github.com/boisso/kmeleon/commit/5d7707b7c7c1b8cafcefb865b83b9f46756ca61c) | 查宿主与 SDK 适配。提交说明写 76.5.7，与发行包文件版本不同。其 `k-meleon/config/mozconfig` 选择 `kmeleon`，不适合作为该 DLL 的配置 |
| [UXP 的 719b9d6d](https://repo.palemoon.org/MoonchildProductions/UXP/src/commit/719b9d6dcde5eb89416e98e59c66d107b44d11c6) | **优先基线**。由 [Pale Moon 35.1.0 的 platform 子模块](https://repo.palemoon.org/api/v1/repos/MoonchildProductions/Pale-Moon/contents/platform?ref=35.1.0_Release)定位，上游 `config/milestone.txt` 为 6.10.0，早于样本构建 |
| [UXP 的 29bb1b3d](https://repo.palemoon.org/MoonchildProductions/UXP/commit/29bb1b3db70fbf9a64cc759a9caaf8cdf951a26d) | 12 月 14 日同版本开发快照，可用于排查基线之后的变更 |
| [UXP 的 f7f84ea0](https://repo.palemoon.org/MoonchildProductions/UXP/commit/f7f84ea05099f62b8a00b67c4269cdddba2bfc5a) | Pale Moon 35.1.1 的平台提交，晚于样本，适合比较后续修复 |

目前无法从发行包确定 Dorian 使用的精确 UXP 提交、未提交改动和完整构建环境。即使版本号相同，也要单独验证二进制接口和运行行为。

## 2. 复原编译配置

以后在独立的内核工作目录固定版本。下面的命令和配置留待实际编译时使用。

```sh
git clone https://repo.palemoon.org/MoonchildProductions/UXP.git aj-uxp
cd aj-uxp
git checkout --detach 719b9d6dcde5eb89416e98e59c66d107b44d11c6
git rev-parse HEAD
```

发行包记录的目标为 `i686-pc-mingw32`，实际编译器为 MSVC `cl.exe 19.44.35229`，C++17，Windows Kits 10。原环境使用 `F:\mozilla-build\` 和 `f:/mozilla-build/bin/mozmake.EXE`。在新机器上按实际安装路径配置 x86 工具链。AJ 宿主的 Zig 构建脚本不负责编译内核。

以下七项逐一核对过 `about:buildconfig`，可作为 `.mozconfig` 起点。原始配置文件未取得。

```sh
ac_add_options --enable-application=xulrunner
ac_add_options --disable-crashreporter
ac_add_options --disable-gamepad
ac_add_options --enable-optimize
ac_add_options --disable-parental-controls
ac_add_options --disable-tests
ac_add_options --disable-updater
```

C++ 编译记录包含 `-O1 -Oi -Oy- -GR- -Zi`。先对照实际构建日志，避免重复强制设置工具链自动生成的参数。`-O1` 偏向减小代码体积，无法单凭它推算工作集。归档每轮的 Git 提交、补丁、配置、工具链版本、构建日志、BuildID、DLL 哈希和依赖清单。

## 3. 按 AJ 的调用顺序验证接口

宿主从 [main.cpp](../src/windows/main.cpp) 动态取得入口，通过 [Xpcom.h](../src/core/Xpcom.h) 中的 IID、组件名和虚表槽位调用 XPCOM。这样可以省去 SDK 头文件，但编译器无法替我们检查虚表签名。

1. 检查 [XRE 声明](https://repo.palemoon.org/MoonchildProductions/UXP/src/commit/719b9d6dcde5eb89416e98e59c66d107b44d11c6/xpcom/build/nsXULAppAPI.h)、[嵌入初始化与退出](https://repo.palemoon.org/MoonchildProductions/UXP/src/commit/719b9d6dcde5eb89416e98e59c66d107b44d11c6/toolkit/xre/nsEmbedFunctions.cpp)和[组件管理器](https://repo.palemoon.org/MoonchildProductions/UXP/src/commit/719b9d6dcde5eb89416e98e59c66d107b44d11c6/xpcom/components/nsComponentManager.cpp)。对实际产物用 `dumpbin /exports xul.dll` 核对 `XRE_GetFileFromPath`、`XRE_InitEmbedding2`、`NS_GetComponentManager`、`XRE_TermEmbedding`，再用 `/dependents` 核对依赖。源码中的声明不能保证最终导出。
2. [组件注册](https://repo.palemoon.org/MoonchildProductions/UXP/src/commit/719b9d6dcde5eb89416e98e59c66d107b44d11c6/embedding/browser/build/nsWebBrowserModule.cpp)与 [Contract ID](https://repo.palemoon.org/MoonchildProductions/UXP/src/commit/719b9d6dcde5eb89416e98e59c66d107b44d11c6/embedding/nsEmbedCID.h) 对应 `@mozilla.org/embedding/browser/nsWebBrowser;1`。若创建失败，先检查组件注册和配套资源。
3. [nsWebBrowser.cpp](https://repo.palemoon.org/MoonchildProductions/UXP/src/commit/719b9d6dcde5eb89416e98e59c66d107b44d11c6/embedding/browser/nsWebBrowser.cpp) 实现子窗口创建、导航和接口查询。六个核心 IID 已对上游 IDL 核对，包括 `nsIWebBrowser`、`nsIBaseWindow`、`nsIWebNavigation`、`nsIDocShellTreeItem`、`nsIWebBrowserChrome`、`nsIEmbeddingSiteWindow`。
4. 换 DLL 后从新 `omni.ja` 取出 `components/interfaces.xpt`，重新核对 IID、继承顺序、参数宽度、返回值、Win32 调用约定和宿主回调。槽位从 0 开始计算，`nsISupports` 的查询、增加引用、释放引用占 0 到 2。

| 接口 | 当前 AJ 用到的虚表槽位 |
| --- | --- |
| nsIComponentManager | 6 CreateInstanceByContractID |
| nsIWebBrowser | 6 SetContainerWindow，9 GetContentDOMWindow |
| nsIDocShellTreeItem | 7 SetItemType |
| nsIBaseWindow | 3 InitWindow，4 Create，5 Destroy，11 SetPositionAndSize，20 SetVisibility |
| nsIWebNavigation | 8 LoadURI |

### 两个容易误判成内核问题的宿主行为

- **容器类型。** [上游 IDL](https://repo.palemoon.org/MoonchildProductions/UXP/src/commit/719b9d6dcde5eb89416e98e59c66d107b44d11c6/docshell/base/nsIDocShellTreeItem.idl#L40)和本地 XPT 都确认 `2 = typeContentWrapper`、`3 = typeChromeWrapper`。当前 `invoke<7>(t, 3)` 的注释把 3 写成普通内容，注释有误。第一轮保持原值以便对照，第二轮只改成 2，复测导航、标题回调、绘制和交互。不要仅凭容器名字推断页面权限。
- **配置目录与就绪信号。** 当前提供 `ProfD`、`ProfLD`、`ProfDS`、`ProfLDS`，省略 `XRE_NotifyProfile`。完整配置生命周期需单独按 XRE 文档验证。页面通过标题 `AJ HTML ready` 通知宿主显示窗口，超时约 10 秒。若窗口不出现，沿 `document.title → nsDocShell::SetTitle → nsDocShellTreeOwner::SetTitle → Site::title` 排查。过去提前显示时发生过崩溃，原因待定位。

## 4. 历史补丁的取舍

补丁按 Dorian 仓库的固定提交查看。文件出现在该提交的目录里，不能证明构建时应用过。

| 补丁 | 影响 | AJ 的处理 |
| --- | --- | --- |
| [goanna-gre-prefs.diff](https://github.com/boisso/kmeleon/blob/5d7707b7c7c1b8cafcefb865b83b9f46756ca61c/goanna-gre-prefs.diff) | 2 个文件，增加平台名称、版本和 BuildID 配置 | 跳过。现有版本信息可从 `platform.ini` 获取 |
| [kmxulr-sdk-goanna-240425.diff](https://github.com/boisso/kmeleon/blob/5d7707b7c7c1b8cafcefb865b83b9f46756ca61c/kmxulr-sdk-goanna-240425.diff) | 11 个 SDK 头文件，处理字符串类型、模板及 Windows 宏冲突 | AJ 不包含这些头文件。改用 SDK 时再评估 |
| [goanna-xulrunner-km-adapt.diff](https://github.com/boisso/kmeleon/blob/5d7707b7c7c1b8cafcefb865b83b9f46756ca61c/goanna-xulrunner-km-adapt.diff) | 41 个文件，涉及浏览器服务、嵌入、平台和编译系统 | 按故障单独移植。对下述五个文件逐项做 `git apply --check` 均未通过，整包直接套用不可行 |

五个检查失败的文件为 `nsDocShell.cpp`、`nsGlobalWindow.cpp`、`nsDocShellTreeOwner.cpp`、`nsEmbedFunctions.cpp` 和 `nsBaseAppShell.cpp`。补丁上下文不匹配只能说明版本有差异，是否仍需修改要看新源码。

| 关注点 | 结论与触发条件 |
| --- | --- |
| [事件监听](https://repo.palemoon.org/MoonchildProductions/UXP/src/commit/719b9d6dcde5eb89416e98e59c66d107b44d11c6/embedding/browser/nsDocShellTreeOwner.cpp#L918) | `AddChromeListeners()` 忽略 `GetDOMEventTarget()` 失败，随后解引用 `target`。窗口创建和加载进度回调都可能进入。若崩溃栈指向这里，再试下面的保护 |
| [消息循环](https://repo.palemoon.org/MoonchildProductions/UXP/src/commit/719b9d6dcde5eb89416e98e59c66d107b44d11c6/widget/nsBaseAppShell.cpp) | 旧补丁把 20 ms 调到 5 ms，并用 `gAppData` 限制部分事件处理。当前上游为 10 ms。只有在复现卡顿、输入延迟、退出挂起或 CPU 异常后再改 |
| [Windows 音频](https://repo.palemoon.org/MoonchildProductions/UXP/src/commit/719b9d6dcde5eb89416e98e59c66d107b44d11c6/toolkit/xre/nsEmbedFunctions.cpp) | 旧补丁增加音频会话启动和停止。离线 Vue 示例无此需求 |
| [D3D11](https://repo.palemoon.org/MoonchildProductions/UXP/src/commit/719b9d6dcde5eb89416e98e59c66d107b44d11c6/gfx/layers/d3d11/CompositorD3D11.cpp#L1145) | 当前上游已处理空绘制区域，跳过旧修复 |
| 浏览器功能及安全检查 | 跳过密码、图标、搜索、下载、扩展和额外 JS 接口。保留 `nsScriptSecurityManager.cpp` 与 `nsDocShell.cpp` 的上游安全检查。ICU、NSS 等构建改动按实际编译错误评估 |

### 事件目标为空时的候选修复

在 `nsDocShellTreeOwner::AddChromeListeners()` 中，将原来未检查结果的获取调用替换为下列写法，后续监听注册保持不变。

```cpp
nsCOMPtr<EventTarget> target;
nsresult targetRv = GetDOMEventTarget(mWebBrowser, getter_AddRefs(target));
if (NS_FAILED(targetRv) || !target) {
  return NS_FAILED(targetRv) ? targetRv : NS_ERROR_FAILURE;
}

EventListenerManager* elmP = target->GetOrCreateListenerManager();
```

该候选改动已在参考提交的文件上通过 `git apply --check`。尚未编译或验证效果。正常顶层窗口可由 `nsGlobalWindow` 创建事件根，因此不能认定 AJ 一定触发空指针。先记录失败位置和调用栈，再用相同页面比较补丁前后，检查拖放、重复导航及关闭窗口。

## 5. 编译、裁剪和回退顺序

| 轮次 | 只改变的因素 | 通过条件 |
| --- | --- | --- |
| A 发行包对照 | 保留现有 AJ 和旧运行时，记录同机基准 | 记录历史告警处理情况、页面、架构、运行时大小及内存 |
| B 原生构建 | 使用第 2 节配置，独立目录部署新构建的成套 DLL、`omni.ja` 和配置 | 导出和 ABI 核对通过，窗口创建、页面就绪、交互及退出正常 |
| C 宿主对照 | 在 B 上只比较容器值 3 和 2 | 确定普通内容模式是否可用，记录标题、加载及绘制差异 |
| D 按需修复 | 仅对已复现的问题单独加一个补丁 | 能说明故障如何复现、为何修复、是否引入回归。无问题则跳过 |
| E 编译裁剪 | 每轮只关一项功能 | 同页复测后记录节省量与功能代价 |
| F 打包精简 | 逐组精简资源，保留许可证和动态加载依赖 | 在无原发行目录依赖的环境中，冷启动和完整用例均通过 |

**部署前注意哈希锁定。** [prepare-runtime.ps1](../scripts/prepare-runtime.ps1) 和 [build.ps1](../scripts/build.ps1) 都只接受旧 DLL 的 SHA-256。新构建会被拒绝，这是预期行为。先保留旧运行时和哈希，在独立测试目录验证新构建，再让脚本按已核对的版本清单选择哈希和文件列表。不要混用新旧 DLL 或直接覆盖唯一可用副本。运行前还应核实 [README](../README.md) 记录的 Defender 告警状态。

### 裁剪优先级

1. 自动更新、崩溃报告、手柄、家长控制和测试已在基线关闭。无需重复计算收益。
2. 按项目意向分别评估 AV1 和无障碍功能。先查固定提交的配置帮助与构建日志，确认实际开关及默认值。关闭 AV1 后检查视频回退，关闭无障碍后记录屏幕阅读器等辅助技术的影响。原包未显式指定这些开关，无法仅凭配置断定启用状态。
3. WebRTC、音视频和图形组件按产品需求取舍。保留 JS、DOM、布局、XPCOM、窗口和导航能力。jemalloc 是内存分配器，先保留默认配置，待有重复测量结果再比较。
4. 当前脚本会移除 `omni.ja` 中的 `jsloader/`、`jssubloader/` 和 `hyphenation/`。单独评估缓存对冷启动的影响以及自动断词的变化。HTTPS、远程页面、视频、WebGL 和外链 ES 模块均需额外验收。

### 每轮验收清单

- [ ] 同一台机器、同一宿主版本和架构，使用隔离配置目录。分别验证普通 HTML、Vue 3 小列表和 1,000 行列表。
- [ ] 检查标题就绪、首次绘制、输入筛选、响应式更新、窗口缩放、点击插入、关闭及重新启动。现有 `--test` 只覆盖部分交互。
- [ ] 按 [Windows 实验说明](windows.md) 统一采样时机和轮次，参考 [measure.ps1](../scripts/measure.ps1)。记录冷启动耗时、运行时目录大小、工作集、私有工作集、私有提交、峰值、空闲 CPU 及长时间运行趋势。
- [ ] 历史精简前的三轮平均工作集为 HTML 55.51 MiB、Vue 4 行 63.68 MiB、Vue 1,000 行 87.59 MiB。只统计 `aj.exe`，见 [原始 CSV](memory.csv)。这些数字供对照，不能据此承诺新构建的内存表现。
- [ ] 发生回归时恢复上一轮完整产物，保留失败日志和最小复现。Windows 通过后，再分别验证 Linux GTK 与 macOS Cocoa，不能从 DLL 的接口匹配直接推断跨平台窗口可用。

建议每轮保存一行记录，便于日后判断一项裁剪是否值得保留。

| 日期及平台 | UXP 提交及补丁 | 配置差异 | 运行时 MiB | 冷启动 ms | 场景及内存指标 | 回归与取舍 |
| --- | --- | --- | --- | --- | --- | --- |
| 待测 | | | | | | |

本机参考资料位于 `D:\browsers\UXP-6.10.0-comparison\`，包括 `km-20261214-buildconfig.html`、`km-20261214.reconstructed.mozconfig` 和 `aj-event-target-guard.patch`。这些文件未纳入仓库，本文已保留关键配置与修复片段。

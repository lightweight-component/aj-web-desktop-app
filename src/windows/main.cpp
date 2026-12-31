/**
 * @file main.cpp
 * @brief 用一个 Win32 窗口承载本地网页。建议从 main 开始读，再沿回调返回这里。
 *
 * 宿主调用内核的路径为 main → invoke → XPCOM 接口。
 * 反向通知的例子是网页更新 document.title → Site::title → pageReady → windowProc。
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static_assert(sizeof(void *) == 4, "This XULRunner build requires Win32.");
#include "../core/Xpcom.h"
using namespace aj;
using R = Result;
// 方法名只供源码阅读。内核根据虚表位置调用，因此不能随意调整顺序或添加虚析构函数。
#define METHOD virtual R __stdcall

/**
 * @brief 释放调用方持有的一个 XPCOM 引用。
 * @param obj 接口指针本身的引用。槽位 2 调用 Release，随后清空调用方的变量。
 * @note 只用于持有引用的接口，不用于借来的指针或 Win32 句柄。
 */
void drop(P &obj) {
    if (obj)
        invoke<2>(obj);

    obj = nullptr;
}

// 以下状态由单窗口示例的 main 和回调共用。多窗口版本应把它们移入各自的窗口实例。
HWND hwnd;
P browser, view;
R (*fileFromPath)(const char *, P *);
char profile[MAX_PATH];
LPARAM clickPos;
bool testMode, passed;

#ifdef AJ_FLTK
LRESULT CALLBACK windowProc(HWND h, UINT msg, WPARAM w, LPARAM l);
#include "FltkHost.h"
constexpr UINT pageReady = fltkHost::readyMessage;
#else
constexpr UINT pageReady = WM_APP;
#endif

/// 让当前窗口后端结束事件循环，随后在 main 中统一清理 UXP。
void stopLoop(int exitCode) {
#ifdef AJ_FLTK
    (void)exitCode;
    fltkHost::requestStop();
#else
    PostQuitMessage(exitCode);
#endif
}

/// nsISupports 的三个虚方法构成每个接口的起始槽位，顺序必须固定。
struct Support {
    /// 按 IID 请求一个接口。成功时通过第二个参数写回地址，失败时写入空指针。
    METHOD query(const GUID &, P *) = 0;

    /// 对应 nsISupports::AddRef。常规实现增加引用计数并返回新的计数。
    virtual ULONG __stdcall add() = 0;

    /// 对应 nsISupports::Release。常规实现减少引用计数，最后一个引用释放后销毁对象。
    virtual ULONG __stdcall release() = 0;
};

// dirs 和 host 是全局对象，内核关闭期间仍可回调。固定引用计数只适合这种生命周期。
/// 实现 nsIDirectoryServiceProvider，避免把测试数据写入用户的浏览器配置。
struct Profile : Support {
    /// 仅接受目录提供者和 nsISupports 的 IID。out 指向同一个全局 dirs 对象。
    METHOD query(const GUID &id, P *out) override {
        *out = (id == provider || id == supports) ? this : nullptr;

        return *out ? S_OK : E_NOINTERFACE;
    }

    /// dirs 具有静态存储期，固定返回 2 模拟持有引用，不维护动态计数。
    ULONG __stdcall add() override {
        return 2;
    }

    /// 固定返回 1，确保内核释放引用时不会删除全局 dirs 对象。
    ULONG __stdcall release() override {
        return 1;
    }

    /**
     * @brief 根据目录服务的键名返回配置目录的 nsIFile。
     * @param key ProfD 和 ProfLD 分别代表常规与本地配置目录，带 S 的键用于启动阶段。
     * @param keep 命中时写入 true，允许目录服务缓存本次解析结果。
     * @param out 成功时接收 nsIFile 引用，未知键保留空指针。
     * @return 未处理的键返回 E_FAIL，已处理的键返回 XRE_GetFileFromPath 的状态码。
     */
    METHOD getFile(const char *key, bool *keep, P *out) {
        *out = nullptr;

        if (strcmp(key, "ProfD") && strcmp(key, "ProfLD") && strcmp(key, "ProfDS") && strcmp(key, "ProfLDS"))
            return E_FAIL;

        *keep = true;

        return fileFromPath(profile, out);
    }
} dirs;

/// 实现 nsIEmbeddingSiteWindow，让内核可以查询宿主窗口并通知宿主更新标题。
struct Site : Support {
    /// 对应 SetDimensions。此宿主不接受网页发起的位置和尺寸变更，返回 E_NOTIMPL。
    METHOD dimensions(unsigned, int, int, int, int) {
        return E_NOTIMPL;
    }

    /**
     * @brief 获取宿主客户区的几何信息。
     * @param x,y 可选输出。采用客户区局部坐标，原点固定为 (0, 0)。
     * @param w,h 可选输出。返回去掉标题栏和边框后的宽高。
     * @return 此简化实现忽略首个标志参数，假定 hwnd 有效，返回 S_OK。
     */
    METHOD getDimensions(unsigned, int *x, int *y, int *w, int *h) {
        RECT r;
        GetClientRect(hwnd, &r);

        if (x)
            *x = 0;

        if (y)
            *y = 0;

        if (w)
            *w = r.right;

        if (h)
            *h = r.bottom;

        return S_OK;
    }

    /// 请求把键盘焦点交给顶层宿主窗口。这里只转发请求，不检查此前的焦点。
    METHOD focus() {
        SetFocus(hwnd);

        return S_OK;
    }

    /// 将 Win32 窗口的可见状态写入 v。窗口可见不代表没有被其他窗口遮挡。
    METHOD visible(bool *v) {
        *v = IsWindowVisible(hwnd);

        return S_OK;
    }

    /// 接收内核的可见性请求并返回成功。显示时机统一由 windowProc 的 pageReady 分支决定。
    METHOD show(bool) {
        return S_OK;
    }

    /// 标题读取占位实现。将 t 置空并返回成功，不分配需要由内核释放的字符串。
    METHOD getTitle(wchar_t **t) {
        *t = nullptr;

        return S_OK;
    }

    /**
     * @brief 处理 nsIEmbeddingSiteWindow::SetTitle 回调，并接收本地测试页的状态。
     * @param text 内核借出的 UTF-16 标题，仅在调用期间读取。空标题被忽略。
     * @return 已处理或忽略标题时均返回 S_OK，测试是否通过另由 passed 记录。
     *
     * 普通模式收到就绪标题即可显示。测试模式还要等页面报告缩放后的按钮坐标，
     * 再等待点击引起的 DOM 更新。标题可由页面自行设置，只适合这里的可信测试页。
     */
    METHOD title(const wchar_t *text) {
        if (text && *text) {
            printf("title %ls\n", text);
            SetWindowTextW(hwnd, text);

            if (!wcscmp(text, L"AJ HTML ready")) {
                puts("PASS: page script updated document.title");
                passed = !testMode;
                PostMessageW(hwnd, pageReady, 0, 0);
            } else if (testMode && !wcscmp(text, L"AJ click 1")) {
                passed = true;
                puts("PASS: DOM button received Win32 click");
                SetTimer(hwnd, 2, 400, nullptr);
            } else if (testMode) {
                int x, y;

                if (swscanf(text, L"AJ resized %d %d", &x, &y) == 2) {
                    puts("PASS: DOM resize");
                    SetTimer(hwnd, 4, 400, nullptr);
                    clickPos = MAKELPARAM(x, y);
                }
            }
        }

        return S_OK;
    }

    /// 把宿主的原生 HWND 借给内核。调用方不负责销毁该窗口。
    METHOD handle(HWND *out) {
        *out = hwnd;

        return S_OK;
    }

    /// 失焦通知占位实现。宿主交由 Windows 处理焦点切换，直接返回 S_OK。
    METHOD blur() {
        return S_OK;
    }
};

/// 实现 nsIInterfaceRequestor，供文档环境初始化时向宿主索取接口。
struct Requestor : Support {
    /// 按 id 查询宿主自身支持的接口。把结果写入 out 并透传 query 的状态码。
    METHOD getInterface(const GUID &id, P *out) {
        return query(id, out);
    }
};

/// 单独保留主接口的 nsISupports 基类，以区别 Site 和 Requestor 各自的基类。
struct Primary : Support {
    // 空基类在这里用于区分接口身份。
};

/// nsIWebBrowserChrome 是内核与浏览器外壳之间的回调接口。host 同时实现三组接口。
struct Chrome : Primary, Site, Requestor {
    unsigned flags = 0;

    /**
     * @brief 按 IID 返回 Chrome 对象上相应的接口视图。
     * @param id 内核请求的 nsIWebBrowserChrome、nsISupports、请求器或站点窗口接口。
     * @param out 成功时接收已调整到目标基类的地址，失败时接收空指针。
     * @return 支持该接口返回 S_OK，否则返回 E_NOINTERFACE。
     *
     * 多重继承下，Site 和 Requestor 子对象的地址可能不同。static_cast 在转成
     * void * 前完成偏移调整，让内核从正确的虚表读取函数。
     */
    METHOD query(const GUID &id, P *out) override {
        *out = nullptr;

        if (id == chrome || id == supports)
            *out = this;

        if (id == requestor)
            *out = static_cast<Requestor *>(this);

        if (id == site)
            *out = static_cast<Site *>(this);

        return *out ? S_OK : E_NOINTERFACE;
    }

    /// 全局 host 的生命周期覆盖整个嵌入过程。固定返回 2，不用于动态对象。
    ULONG __stdcall add() override {
        return 2;
    }

    /// 固定返回 1，释放接口时保留全局 host，供后续回调继续使用。
    ULONG __stdcall release() override {
        return 1;
    }

    /// 接收状态栏类型和文本。示例窗口没有状态栏，忽略两项参数并返回 S_OK。
    METHOD status(unsigned, const wchar_t *) {
        return S_OK;
    }

    /**
     * @brief 把当前 nsIWebBrowser 指针写入 out。
     * 有实例时调用槽位 1 增加引用，调用方负责配对释放。没有实例时写入空指针。
     */
    METHOD getBrowser(P *out) {
        *out = browser;

        if (browser)
            invoke<1>(browser);

        return S_OK;
    }

    /// 接受设置浏览器的通知。示例只使用 main 创建的单个实例，不替换全局指针。
    METHOD setBrowser(P) {
        return S_OK;
    }

    /// 将上次保存的浏览器外壳标志写入 out，初始值为 0。
    METHOD getFlags(unsigned *out) {
        *out = flags;

        return S_OK;
    }

    /// 保存内核传入的标志位 f，供 getFlags 读取。这里不按位创建工具栏等控件。
    METHOD setFlags(unsigned f) {
        flags = f;

        return S_OK;
    }

    /// 投递 WM_CLOSE 请求异步退出，避免在内核回调尚未返回时销毁浏览器。
    METHOD close() {
        PostMessageW(hwnd, WM_CLOSE, 0, 0);

        return S_OK;
    }

    /// 拒绝由内容指定窗口宽高的 SizeBrowserTo 请求。用户拖动窗口仍会触发 WM_SIZE。
    METHOD resize(int, int) {
        return E_NOTIMPL;
    }

    /// 当前只有一个主消息循环，未实现模态窗口的嵌套事件循环。
    METHOD modal() {
        return E_NOTIMPL;
    }

    /// 将 false 写入 v，表示当前窗口始终以非模态方式运行。
    METHOD isModal(bool *v) {
        *v = false;

        return S_OK;
    }

    /// 当前没有可结束的模态会话，忽略传入的退出状态并返回 E_NOTIMPL。
    METHOD endModal(R) {
        return E_NOTIMPL;
    }
} host;

/**
 * @brief 分发宿主窗口消息，协调页面显示、客户区缩放、交互测试与退出。
 * @param h 接收消息的顶层窗口。
 * @param msg Win32 消息编号。pageReady 是本程序约定的页面就绪消息。
 * @param w 消息相关参数。WM_TIMER 时为定时器编号，WM_SIZE 时为窗口状态。
 * @param l WM_SIZE 时低 16 位为客户区宽度，高 16 位为高度。
 * @return 已完全处理的消息返回 0，其他情况交给 DefWindowProcW。
 *
 * 定时器 1 防止无限等待，2 在点击验证成功后退出，3 触发缩放，4 触发点击。
 * Win32 定时器默认重复触发，一次性动作在处理前先用 KillTimer 取消。
 */
LRESULT CALLBACK windowProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    // 本机构建曾在首个文档就绪前绘制时崩溃。收到消息后才调用槽位 20（SetVisibility）。
    if (msg == pageReady) {
        KillTimer(h, 1);

        if (FAILED(invoke<20>(view, true))) {
            passed = false;
            stopLoop(1);

            return 0;
        }

        ShowWindow(h, SW_SHOW);

        if (testMode) {
            SetTimer(h, 1, 6000, nullptr);
            SetTimer(h, 3, 500, nullptr);
        }

        return 0;
    }

    if (testMode && msg == WM_TIMER && w == 3) {
        KillTimer(h, 3);
        SetWindowPos(h, nullptr, 0, 0, 740, 490, SWP_NOMOVE | SWP_NOZORDER);

        return 0;
    }

    if (testMode && msg == WM_TIMER && w == 4) {
        KillTimer(h, 4);
        l = clickPos;
        POINT pt = {LOWORD(l), HIWORD(l)};
        HWND target = h;

        for (;;) {
            HWND child = ChildWindowFromPointEx(target, pt, CWP_SKIPINVISIBLE);

            if (!child || child == target)
                break;

            MapWindowPoints(target, child, &pt, 1);
            target = child;
        }

        // 上面的坐标变换只用于寻找子窗口。页面返回的设备像素坐标已相对内容区，可直接重用。
        pt = {LOWORD(l), HIWORD(l)};
        HDC dc = GetDC(target);
        printf("Client pixel (BGR): %06lx (expected 382611)\n", GetPixel(dc, 10, 10));
        ReleaseDC(target, dc);

        LPARAM pos = MAKELPARAM(pt.x, pt.y);
        PostMessageW(target, WM_MOUSEMOVE, 0, pos);
        PostMessageW(target, WM_LBUTTONDOWN, MK_LBUTTON, pos);
        PostMessageW(target, WM_LBUTTONUP, 0, pos);

        return 0;
    }

    // nsIBaseWindow 槽位 11（SetPositionAndSize）让子窗口从 (0, 0) 开始填满客户区。
    if (msg == WM_SIZE && view && w != SIZE_MINIMIZED)
        invoke<11>(view, 0, 0, int(LOWORD(l)), int(HIWORD(l)), 1u);

    if (msg == WM_CLOSE || (msg == WM_TIMER && (w == 1 || w == 2))) {
        stopLoop(0);

        return 0;
    }

    return DefWindowProcW(h, msg, w, l);
}

// 表达式只求值一次。失败时记录步骤和状态码并直接退出 main，早退路径不经过末尾的清理。
#define CHECK(label, expr)                                                                                   \
    do {                                                                                                     \
        R rv = (expr);                                                                                       \
        printf("%s: %08lx\n", label, rv);                                                                    \
        if (FAILED(rv))                                                                                      \
            return 1;                                                                                        \
    } while (0)

/**
 * @brief 启动 Win32 宿主并加载可执行文件旁的 index.html。
 * @param argc 命令行参数个数，包含程序名。
 * @param argv 首个用户参数为 --test 时，要求页面额外完成缩放和点击验证。
 * @return 0 表示收到所需页面信号。1 为接口错误，2 为路径错误，3 为配置目录或互斥量错误，
 *         4 为 DLL 加载错误，5 为缺少导出入口，6 为窗口创建失败，7 为缺少成功信号。
 */
int main(int argc, char **argv) {
    SetProcessDPIAware();
    setbuf(stdout, nullptr);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    testMode = argc > 1 && !strcmp(argv[1], "--test");
    // 从程序路径推导资源位置，避免从快捷方式启动时误用当前工作目录。
    wchar_t page[MAX_PATH], runtime[MAX_PATH], xulPath[MAX_PATH], uri[2048];
    char root[MAX_PATH * 3];
    DWORD size = 2048;
    DWORD pathLength = GetModuleFileNameW(nullptr, page, MAX_PATH);

    if (!pathLength || pathLength >= MAX_PATH || !PathRemoveFileSpecW(page) ||
        !PathCombineW(runtime, page, L"runtime") || !PathCombineW(xulPath, runtime, L"xul.dll") ||
        !PathAppendW(page, L"index.html") ||
        !WideCharToMultiByte(CP_UTF8, 0, runtime, -1, root, sizeof root, nullptr, nullptr))
        return 2;

    if (!PathFileExistsW(page) || FAILED(UrlCreateFromPathW(page, uri, &size, 0)))
        return 2;
    // 固定的配置目录可跨启动复用。命名互斥量阻止同一会话中的两个实例同时写它。
    char tmp[MAX_PATH];
    DWORD len = GetTempPathA(MAX_PATH, tmp);

    if (!len || len > MAX_PATH - 40)
        return 3;

    snprintf(profile, sizeof profile, "%saj-win32-xul-610", tmp);
    HANDLE one = CreateMutexW(nullptr, FALSE, L"Local\\AJWin32Xul610Profile");

    if (!one || GetLastError() == ERROR_ALREADY_EXISTS) {
        puts("Profile already in use");

        return 3;
    }

    if (!CreateDirectoryA(profile, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
        return 3;

    printf("Profile: %s\n", profile);
    printf("Runtime: %s\n", root);
    // 限定 DLL 搜索路径，让延迟加载也只在运行时目录和系统目录中查找。
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_USER_DIRS | LOAD_LIBRARY_SEARCH_SYSTEM32) ||
        !AddDllDirectory(runtime)) {
        printf("Runtime directory error: %lu\n", GetLastError());

        return 4;
    }

    HMODULE xul =
        LoadLibraryExW(xulPath, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);

    if (!xul) {
        printf("LoadLibrary: %lu\n", GetLastError());

        return 4;
    }

    puts("xul.dll loaded");
    // XRE 函数通过导出名查找。下面的函数指针签名和 XPCOM 虚表方法的调用约定要分开核对。
    fileFromPath = (decltype(fileFromPath))GetProcAddress(xul, "XRE_GetFileFromPath");
    auto init = (R(*)(P, P, P))GetProcAddress(xul, "XRE_InitEmbedding2");
    auto manager = (R(*)(P *))GetProcAddress(xul, "NS_GetComponentManager");
    auto term = (void (*)())GetProcAddress(xul, "XRE_TermEmbedding");

    if (!init || !manager || !term || !fileFromPath)
        return 5;

    P gre = nullptr, app = nullptr, cm = nullptr, navigation = nullptr;
    CHECK("GRE", fileFromPath(root, &gre));
    // GRE 是内核运行时目录。此处应用目录与它相同，但两个 nsIFile 引用要分别释放。
    CHECK("App", fileFromPath(root, &app));
    CHECK("InitEmbedding", init(gre, app, &dirs));

    // 宿主没有注册 K-Meleon 应用信息和扩展服务，因此省略 XRE_NotifyProfile。
    CHECK("ComponentManager", manager(&cm));

    // 同为槽位 6，在 cm 上是 CreateInstanceByContractID，在 browser 上是 SetContainerWindow。
    CHECK("CreateBrowser", invoke<6>(cm, browserContract, P{}, &web, &browser));
    CHECK("SetContainer", invoke<6>(browser, &host));

    // 槽位 0 查询同一实例的两种能力。view 管窗口，navigation 管页面导航。
    CHECK("BaseWindow", invoke<0>(browser, &base, &view));
    CHECK("Navigation", invoke<0>(browser, &nav, &navigation));

#ifdef AJ_FLTK
    Fl_Window window(820, 560, "AJ FLTK");
    hwnd = fltkHost::createWindow(window);
#else
    // 创建时不带 WS_VISIBLE。页面就绪后由 windowProc 显示，避免过早绘制。
    WNDCLASSW wc = {};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"AJEmbed";
    wc.lpfnWndProc = windowProc;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, L"AJ Win32", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT,
                         CW_USEDEFAULT, 820, 560, nullptr, nullptr, wc.hInstance, nullptr);
#endif

    if (!hwnd)
        return 6;

    RECT r;
    GetClientRect(hwnd, &r);

    P t = nullptr;
    CHECK("Tree", invoke<0>(browser, &tree, &t));
    // 槽位 7 是 SetItemType。两组都保留原实验的 typeChromeWrapper (3)，普通内容为 2。
    CHECK("SetItemType", invoke<7>(t, 3));
    drop(t);
    // 槽位 3（InitWindow）绑定父 HWND 和客户区，槽位 4（Create）创建内核子窗口。
    CHECK("InitWindow", invoke<3>(view, hwnd, P{}, 0, 0, r.right, r.bottom));
    CHECK("Create", invoke<4>(view));

    // 槽位 9（GetContentDOMWindow）只确认内容窗口已建立，此时目标网页还没开始加载。
    P dom = nullptr;
    CHECK("DOM", invoke<9>(browser, &dom));
    drop(dom);

    printf("URL %ls\n", uri);

    if (testMode)
        wcscat(uri, L"?test");

    // LoadURI 只发起异步导航。页面完成 Vue 自检后才通过标题通知宿主。
    R result = invoke<8>(navigation, uri, 0, P{}, P{}, P{});
    printf("LoadURI: %08lx\n", result);

    if (FAILED(result) || !SetTimer(hwnd, 1, 10000, nullptr))
        stopLoop(1);

#ifdef AJ_FLTK
    fltkHost::run();
#else
    // 内核和宿主都需要此线程持续分发消息。PostQuitMessage 会让 GetMessageW 返回 0。
    MSG msg;

    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
#endif

    // 先调用 Destroy 拆除内核子窗口，再释放接口和父窗口，最后终止 XRE。
    invoke<5>(view);
    drop(navigation);
    drop(view);
    drop(browser);
    drop(cm);
    drop(app);
    drop(gre);

#ifdef AJ_FLTK
    fltkHost::closeWindow(window);
#else
    DestroyWindow(hwnd);
#endif

    puts("Terminating");
    term();
    puts("Done");
    CloseHandle(one);

    if (!passed)
        puts("FAIL: missing page or interaction signal");

    return passed ? 0 : 7;
}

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
#define METHOD virtual R __stdcall
void drop(P &obj)
{
    if (obj)
        invoke<2>(obj);
    obj = nullptr;
}
HWND hwnd;
P browser, view;
R (*fileFromPath)(const char *, P *);
char profile[MAX_PATH];
LPARAM clickPos;
bool testMode, passed;
struct Support
{
    METHOD query(const GUID &, P *) = 0;
    virtual ULONG __stdcall add() = 0;
    virtual ULONG __stdcall release() = 0;
};
// Both callback objects live until process exit, including XRE shutdown.
struct Profile : Support
{
    METHOD query(const GUID &id, P *out) override
    {
        *out = (id == provider || id == supports) ? this : nullptr;
        return *out ? S_OK : E_NOINTERFACE;
    }
    ULONG __stdcall add() override
    {
        return 2;
    }
    ULONG __stdcall release() override
    {
        return 1;
    }
    METHOD getFile(const char *key, bool *keep, P *out)
    {
        *out = nullptr;
        if (strcmp(key, "ProfD") && strcmp(key, "ProfLD") && strcmp(key, "ProfDS") && strcmp(key, "ProfLDS"))
            return E_FAIL;
        *keep = true;
        return fileFromPath(profile, out);
    }
} dirs;
struct Site : Support
{
    METHOD dimensions(unsigned, int, int, int, int)
    {
        return E_NOTIMPL;
    }
    METHOD getDimensions(unsigned, int *x, int *y, int *w, int *h)
    {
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
    METHOD focus()
    {
        SetFocus(hwnd);
        return S_OK;
    }
    METHOD visible(bool *v)
    {
        *v = IsWindowVisible(hwnd);
        return S_OK;
    }
    METHOD show(bool)
    {
        return S_OK;
    }
    METHOD getTitle(wchar_t **t)
    {
        *t = nullptr;
        return S_OK;
    }
    METHOD title(const wchar_t *text)
    {
        if (text && *text)
        {
            printf("title %ls\n", text);
            SetWindowTextW(hwnd, text);
            if (!wcscmp(text, L"AJ HTML ready"))
            {
                puts("PASS: page script updated document.title");
                passed = !testMode;
                PostMessageW(hwnd, WM_APP, 0, 0);
            }
            else if (testMode && !wcscmp(text, L"AJ click 1"))
            {
                passed = true;
                puts("PASS: DOM button received Win32 click");
                SetTimer(hwnd, 2, 400, nullptr);
            }
            else if (testMode)
            {
                int x, y;
                if (swscanf(text, L"AJ resized %d %d", &x, &y) == 2)
                {
                    puts("PASS: DOM resize");
                    SetTimer(hwnd, 4, 400, nullptr);
                    clickPos = MAKELPARAM(x, y);
                }
            }
        }
        return S_OK;
    }
    METHOD handle(HWND *out)
    {
        *out = hwnd;
        return S_OK;
    }
    METHOD blur()
    {
        return S_OK;
    }
};
struct Requestor : Support
{
    METHOD getInterface(const GUID &id, P *out)
    {
        return query(id, out);
    }
};
struct Primary : Support
{
};
struct Chrome : Primary, Site, Requestor
{
    unsigned flags = 0;
    METHOD query(const GUID &id, P *out) override
    {
        *out = nullptr;
        if (id == chrome || id == supports)
            *out = this;
        if (id == requestor)
            *out = static_cast<Requestor *>(this);
        if (id == site)
            *out = static_cast<Site *>(this);
        return *out ? S_OK : E_NOINTERFACE;
    }
    ULONG __stdcall add() override
    {
        return 2;
    }
    ULONG __stdcall release() override
    {
        return 1;
    }
    METHOD status(unsigned, const wchar_t *)
    {
        return S_OK;
    }
    METHOD getBrowser(P *out)
    {
        *out = browser;
        if (browser)
            invoke<1>(browser);
        return S_OK;
    }
    METHOD setBrowser(P)
    {
        return S_OK;
    }
    METHOD getFlags(unsigned *out)
    {
        *out = flags;
        return S_OK;
    }
    METHOD setFlags(unsigned f)
    {
        flags = f;
        return S_OK;
    }
    METHOD close()
    {
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return S_OK;
    }
    METHOD resize(int, int)
    {
        return E_NOTIMPL;
    }
    METHOD modal()
    {
        return E_NOTIMPL;
    }
    METHOD isModal(bool *v)
    {
        *v = false;
        return S_OK;
    }
    METHOD endModal(R)
    {
        return E_NOTIMPL;
    }
} host;

LRESULT CALLBACK windowProc(HWND h, UINT msg, WPARAM w, LPARAM l)
{
    // Painting before the first document is ready crashes this build in ClientLayerManager.
    if (msg == WM_APP)
    {
        KillTimer(h, 1);
        if (FAILED(invoke<20>(view, true)))
        {
            passed = false;
            PostQuitMessage(1);
            return 0;
        }
        ShowWindow(h, SW_SHOW);
        if (testMode)
        {
            SetTimer(h, 1, 6000, nullptr);
            SetTimer(h, 3, 500, nullptr);
        }
        return 0;
    }
    if (testMode && msg == WM_TIMER && w == 3)
    {
        KillTimer(h, 3);
        SetWindowPos(h, nullptr, 0, 0, 740, 490, SWP_NOMOVE | SWP_NOZORDER);
        return 0;
    }
    if (testMode && msg == WM_TIMER && w == 4)
    {
        KillTimer(h, 4);
        l = clickPos;
        POINT pt = {LOWORD(l), HIWORD(l)};
        HWND target = h;
        for (;;)
        {
            HWND child = ChildWindowFromPointEx(target, pt, CWP_SKIPINVISIBLE);
            if (!child || child == target)
                break;
            MapWindowPoints(target, child, &pt, 1);
            target = child;
        }
        // The page reports device pixels relative to the content widget.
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
    // Reset the native child origin as well as its size on every resize.
    if (msg == WM_SIZE && view && w != SIZE_MINIMIZED)
        invoke<11>(view, 0, 0, int(LOWORD(l)), int(HIWORD(l)), 1u);
    if (msg == WM_CLOSE || (msg == WM_TIMER && (w == 1 || w == 2)))
    {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}
#define CHECK(label, expr)                                                                                   \
    do                                                                                                       \
    {                                                                                                        \
        R rv = (expr);                                                                                       \
        printf("%s: %08lx\n", label, rv);                                                                    \
        if (FAILED(rv))                                                                                      \
            return 1;                                                                                        \
    } while (0)
int main(int argc, char **argv)
{
    SetProcessDPIAware();
    setbuf(stdout, nullptr);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    testMode = argc > 1 && !strcmp(argv[1], "--test");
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
    char tmp[MAX_PATH];
    DWORD len = GetTempPathA(MAX_PATH, tmp);
    if (!len || len > MAX_PATH - 40)
        return 3;
    snprintf(profile, sizeof profile, "%saj-win32-xul-610", tmp);
    HANDLE one = CreateMutexW(nullptr, FALSE, L"Local\\AJWin32Xul610Profile");
    if (!one || GetLastError() == ERROR_ALREADY_EXISTS)
    {
        puts("Profile already in use");
        return 3;
    }
    if (!CreateDirectoryA(profile, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
        return 3;
    printf("Profile: %s\n", profile);
    printf("Runtime: %s\n", root);
    // Keep late-loaded dependencies local too, excluding PATH and the working directory.
    if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_USER_DIRS | LOAD_LIBRARY_SEARCH_SYSTEM32) ||
        !AddDllDirectory(runtime))
    {
        printf("Runtime directory error: %lu\n", GetLastError());
        return 4;
    }
    HMODULE xul = LoadLibraryExW(xulPath, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!xul)
    {
        printf("LoadLibrary: %lu\n", GetLastError());
        return 4;
    }
    puts("xul.dll loaded");
    fileFromPath = (decltype(fileFromPath))GetProcAddress(xul, "XRE_GetFileFromPath");
    auto init = (R(*)(P, P, P))GetProcAddress(xul, "XRE_InitEmbedding2");
    auto manager = (R(*)(P *))GetProcAddress(xul, "NS_GetComponentManager");
    auto term = (void (*)())GetProcAddress(xul, "XRE_TermEmbedding");
    if (!init || !manager || !term || !fileFromPath)
        return 5;
    P gre = nullptr, app = nullptr, cm = nullptr, navigation = nullptr;
    CHECK("GRE", fileFromPath(root, &gre));
    // The local HTML host only needs the GRE resources.
    CHECK("App", fileFromPath(root, &app));
    CHECK("InitEmbedding", init(gre, app, &dirs));

    // No XRE_NotifyProfile: this standalone host does not register K-Meleon add-ons or app info.
    CHECK("ComponentManager", manager(&cm));
    CHECK("CreateBrowser",
          invoke<6>(cm, browserContract, P{}, &web, &browser));
    CHECK("SetContainer", invoke<6>(browser, &host));
    CHECK("BaseWindow", invoke<0>(browser, &base, &view));
    CHECK("Navigation", invoke<0>(browser, &nav, &navigation));
    WNDCLASSW wc = {};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"AJEmbed";
    wc.lpfnWndProc = windowProc;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, L"AJ Win32", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT,
                         CW_USEDEFAULT, 820, 560, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd)
        return 6;
    RECT r;
    GetClientRect(hwnd, &r);
    P t = nullptr;
    CHECK("Tree", invoke<0>(browser, &tree, &t));
    // nsIDocShellTreeItem::typeContentWrapper, without chrome privileges.
    CHECK("SetItemType", invoke<7>(t, 3));
    drop(t);
    CHECK("InitWindow", invoke<3>(view, hwnd, P{}, 0, 0, r.right, r.bottom));
    CHECK("Create", invoke<4>(view));

    P dom = nullptr;
    CHECK("DOM", invoke<9>(browser, &dom));
    drop(dom);
    printf("URL %ls\n", uri);
    if (testMode)
        wcscat(uri, L"?test");
    R result = invoke<8>(navigation, uri, 0, P{}, P{}, P{});
    printf("LoadURI: %08lx\n", result);
    if (FAILED(result) || !SetTimer(hwnd, 1, 10000, nullptr))
        PostQuitMessage(1);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    invoke<5>(view);
    drop(navigation);
    drop(view);
    drop(browser);
    drop(cm);
    drop(app);
    drop(gre);
    DestroyWindow(hwnd);
    puts("Terminating");
    term();
    puts("Done");
    CloseHandle(one);
    if (!passed)
        puts("FAIL: missing page or interaction signal");
    return passed ? 0 : 7;
}


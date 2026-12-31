#pragma once

#include <commctrl.h>
#include <FL/Fl.H>
#include <FL/Fl_Window.H>
#include <FL/platform.H>

namespace fltkHost {
// FLTK 保留了一些 WM_APP 消息。选用独立编号通知窗口 Vue 已经就绪。
constexpr UINT readyMessage = WM_APP + 42;
inline bool stopping = false;

/// FLTK 把 WM_QUIT 映射为 SIGTERM。先退出 wait 循环，让主程序按顺序释放 XPCOM 引用。
inline void requestStop() {
    stopping = true;
    PostMessageW(hwnd, WM_NULL, 0, 0);
}

/**
 * @brief 只截取 AJ 的就绪、关闭和自测消息，其余交还 FLTK。
 * WM_SIZE 同时影响 UXP 子窗口和 FLTK 自身的尺寸记录，两边都要收到。
 */
inline LRESULT CALLBACK routeMessage(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (msg == readyMessage || msg == WM_CLOSE || (msg == WM_TIMER && w >= 1 && w <= 4))
        return windowProc(h, msg, w, l);

    if (msg == WM_SIZE)
        windowProc(h, msg, w, l);

    return DefSubclassProc(h, msg, w, l);
}

/**
 * @brief 由 FLTK 创建并持有顶层窗口，借用 HWND 作为 UXP 的父窗口。
 * show 建立原生句柄后先隐藏窗口，避免文档初始化期间绘制。外框尺寸与 Win32 对照组相同。
 */
inline HWND createWindow(Fl_Window &window) {
    window.resizable(window);
    window.end();
    window.show();

    HWND handle = fl_xid(&window);

    if (!handle)
        return nullptr;

    ShowWindow(handle, SW_HIDE);

    if (!SetWindowPos(handle, nullptr, 0, 0, 820, 560, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) ||
        !SetWindowSubclass(handle, routeMessage, 1, 0))
        return nullptr;

    return handle;
}

/// 在 UI 线程分发 FLTK 和 UXP 的原生事件，保留父窗口直到浏览器完成销毁。
inline void run() {
    while (!stopping && Fl::wait() > 0) {
    }
}

/// 解除消息转发，再由 FLTK 负责释放它创建的 HWND。
inline void closeWindow(Fl_Window &window) {
    RemoveWindowSubclass(hwnd, routeMessage, 1);
    window.hide();
}
} // namespace fltkHost

/**
 * @file Xpcom.h
 * @brief 三个平台共用的 XPCOM 接口标识和调用工具。
 *
 * 阅读示例时先看调用的第一个参数，它决定了要查哪一张虚函数表。
 * XPCOM 让同一对象暴露多个接口，每个接口各有一张方法表。
 * 当前代码手工声明了 UXP 6.10.0 所需的子集，编译器无法代替 SDK 检查签名。
 */
#pragma once
#include <stdint.h>
#ifdef _WIN32
#include <windows.h>
#endif

namespace aj {
// P 表示未指定类型的地址。作为输出参数时，P * 让被调用方写回一个指针。
using P = void *;
#ifdef _WIN32
// Win32 用 GUID 表示接口 ID，HRESULT 便于用 FAILED 检查结果的最高位。
// 32 位 Windows 上的接口方法使用 __stdcall，调用约定不匹配会破坏调用栈。
using Id = GUID;
using Result = HRESULT;
#define AJ_CALL __stdcall
#else
/// Linux 和 macOS 按 XPCOM 的 4 + 2 + 2 + 8 字节布局保存同一组接口 ID。
struct Id {
    uint32_t a;
    uint16_t b, c;
    unsigned char d[8];
};
using Result = uint32_t;
#define AJ_CALL
#endif
static_assert(sizeof(Id) == 16);

// 下列 IID 取自 components/interfaces.xpt。升级时要同时核对 IID、继承顺序和方法签名。
// web、base、nav 分别对应 nsIWebBrowser、nsIBaseWindow、nsIWebNavigation。
inline constexpr Id web = {0x4052b6da, 0x4faa, 0x4646, {0xb3, 0xa1, 0x7e, 0x16, 0xa0, 0x1c, 0x2d, 0xc2}};
inline constexpr Id base = {0xca635529, 0xa977, 0x4552, {0x9b, 0x8a, 0x66, 0x18, 0x7e, 0x54, 0xd8, 0x82}};
inline constexpr Id nav = {0x3ade79d4, 0x8cb9, 0x4952, {0xb1, 0x8d, 0x4f, 0x9b, 0x63, 0xca, 0x0d, 0x31}};
// 宿主向内核提供的接口，分别负责浏览器外壳、原生窗口、配置目录。
inline constexpr Id chrome = {0xe8c414c4, 0xdc38, 0x4ba3, {0xab, 0x4e, 0xec, 0x4c, 0xbb, 0xe2, 0x29, 0x07}};
inline constexpr Id site = {0x0b976267, 0x4aaa, 0x4f36, {0xa2, 0xd4, 0x27, 0xb5, 0xca, 0x8d, 0x73, 0xbb}};
inline constexpr Id provider = {0xbbf8cab0, 0xd43a, 0x11d3, {0x8c, 0xc2, 0, 0x60, 0x97, 0x92, 0x27, 0x8c}};
// nsISupports 是所有接口的公共前缀，nsIInterfaceRequestor 负责按需提供接口。
inline constexpr Id supports = {0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
inline constexpr Id requestor = {0x033a1470, 0x8b2a, 0x11d3, {0xaf, 0x88, 0, 0xa0, 0x24, 0xff, 0xc0, 0x8c}};
// nsIDocShellTreeItem 用于指定窗口承载的是网页内容还是浏览器特权界面。
inline constexpr Id tree = {0x9b7c586f, 0x9214, 0x480c, {0xa2, 0xc4, 0x49, 0xb5, 0x26, 0xff, 0xf1, 0xa6}};

// Contract ID 选择要创建的组件，IID 选择希望从该组件取得的接口。
inline constexpr char browserContract[] = "@mozilla.org/embedding/browser/nsWebBrowser;1";

/**
 * @brief 按虚表槽位调用一个 XPCOM 接口方法。
 * @tparam slot 从 0 开始的槽位。前三项固定为 QueryInterface、AddRef、Release。
 * @tparam Args 显式参数类型，由实参推导，必须与目标接口的二进制签名兼容。
 * @param self 有效的接口指针。对象的首个指针指向该接口的虚表。
 * @param args 传给目标方法的参数，不包括隐式的 this。
 * @return 普通方法返回状态码。AddRef 和 Release 返回引用计数，不能用 FAILED 判断。
 *
 * 例如 invoke<0>(browser, &nav, &navigation) 查询导航接口。成功时调用方持有
 * 一个新引用，用完需调用 Release。两个接口即使属于同一个对象，也要分别释放。
 * 这里先读取函数地址，再把 self 作为第一个参数传入，模拟编译器的虚函数调用。
 */
template <int slot, class... Args> Result invoke(P self, Args... args) {
    using Fn = Result(AJ_CALL *)(P, Args...);

    return reinterpret_cast<Fn>((*static_cast<P **>(self))[slot])(self, args...);
}
#undef AJ_CALL
} // namespace aj

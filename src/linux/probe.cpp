/**
 * @file probe.cpp
 * @brief Linux 嵌入探针，依次检查动态加载、GTK 初始化和 XPCOM 接口查询。
 *
 * 取得 nsIBaseWindow 只是找到了窗口接口。探针没有创建 GTK 容器、进入事件循环或渲染网页。
 */
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "../core/Xpcom.h"
using namespace aj;

/**
 * @brief 查找一个必需的动态库导出函数。缺少入口时打印加载器的错误并以 2 退出。
 * @tparam F 目标函数指针类型，必须与库中的真实声明一致。dlsym 只按名称查找。
 * @param handle dlopen 返回的 libxul.so 句柄，查找范围还包括其依赖。
 * @param name 传给 dlsym 的函数名。
 * @return 可调用的函数指针，仅在相关动态库仍加载时有效。
 */
template <typename F> F symbol(P handle, const char *name) {
    P p = dlsym(handle, name);

    if (!p) {
        fprintf(stderr, "%s\n", dlerror());
        exit(2);
    }

    return reinterpret_cast<F>(p);
}

/**
 * @brief 检查同时返回状态码和接口指针的 XPCOM 调用。
 * @param step 日志中的步骤名，便于定位第一个失败的接口。
 * @param result 32 位状态码。最高位为 1 表示失败，其余位可携带具体错误信息。
 * @param out 调用写回的接口指针。这里只检查它，不获取或释放引用。
 * @return 状态表示成功且指针非空时返回 true。
 */
bool ok(const char *step, Result result, P out) {
    printf("%s: 0x%08x\n", step, result);

    return !(result >> 31) && out;
}

/**
 * @brief 从包含 palemoon 子目录的目录启动探针。
 * @param argc 参数个数，包含程序名。
 * @param argv 首个用户参数为 --load-only 时，解析完四个入口就退出，不初始化图形系统。
 * @return 0 表示所选步骤通过。1 为目录错误，2 为加载或符号错误，3 为图形环境错误，
 *         4 为 nsIFile 创建失败，5 为内核初始化失败，6 为组件创建或接口查询失败。
 */
int main(int argc, char **argv) {
    setbuf(stdout, nullptr);
    char root[PATH_MAX], app[PATH_MAX];

    if (!realpath("palemoon", root) || !realpath("palemoon/browser", app))
        return 1;
    // RTLD_NOW 在加载时解析依赖，RTLD_GLOBAL 使随后加载的库也能看到这些符号。
    // realpath 只解析资源目录。加载器还需通过库搜索路径找到 libxul.so 及配套库。
    P lib = dlopen("libxul.so", RTLD_NOW | RTLD_GLOBAL);

    if (!lib) {
        fprintf(stderr, "%s\n", dlerror());

        return 2;
    }

    puts("dlopen OK");

    auto file = symbol<Result (*)(const char *, P *)>(lib, "XRE_GetFileFromPath");
    auto init = symbol<Result (*)(P, P, P)>(lib, "XRE_InitEmbedding2");
    auto term = symbol<void (*)()>(lib, "XRE_TermEmbedding");
    auto manager = symbol<Result (*)(P *)>(lib, "NS_GetComponentManager");
    puts("entry points OK");

    if (argc > 1 && !strcmp(argv[1], "--load-only"))
        return 0;

    // gtk_init_check 允许探针在没有可用显示服务时报告失败。GTK 可能从 argv 移除自己的参数。
    auto gtk = symbol<int (*)(int *, char ***)>(lib, "gtk_init_check");

    if (!gtk(&argc, &argv)) {
        puts("GTK display unavailable");

        return 3;
    }
    // 两个 nsIFile 分别指定引擎资源和应用资源。第三个初始化参数为空，未提供自定义目录服务。

    P gre = nullptr, dir = nullptr, cm = nullptr, browser = nullptr, view = nullptr, navigation = nullptr;
    Result r = file(root, &gre);

    if (!ok("GRE", r, gre))
        return 4;

    r = file(app, &dir);

    if (!ok("app", r, dir))
        return 4;

    r = init(gre, dir, nullptr);
    printf("InitEmbedding: 0x%08x\n", r);

    if (r >> 31)
        return 5;

    // 立即执行的 lambda 将失败限制在本段。即使中途 return false，外层仍会清理已取得的引用。
    bool success = [&] {
        r = manager(&cm);

        if (!ok("manager", r, cm))
            return false;

        // 组件管理器槽位 6（CreateInstanceByContractID）创建浏览器。P{} 表示没有外层聚合对象。
        r = invoke<6>(cm, browserContract, P{}, &web, &browser);

        if (!ok("nsIWebBrowser", r, browser))
            return false;

        // QueryInterface（槽位 0）分别取得窗口与导航接口，每次成功都增加一个待释放的引用。
        r = invoke<0>(browser, &base, &view);

        if (!ok("nsIBaseWindow", r, view))
            return false;

        r = invoke<0>(browser, &nav, &navigation);

        return ok("nsIWebNavigation", r, navigation);
    }();

    // 在 XRE_TermEmbedding 前按获取顺序的逆序调用 Release（槽位 2），跳过尚未取得的接口。
    P objects[] = {navigation, view, browser, cm, dir, gre};

    for (P obj : objects)
        if (obj)
            invoke<2>(obj);

    term();
    puts("termination OK");

    return success ? 0 : 6;
}

#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "../core/Xpcom.h"
using namespace aj;
template<typename F> F symbol(P handle,const char* name) {
    P p=dlsym(handle,name);
    if(!p){fprintf(stderr,"%s\n",dlerror());exit(2);}
    return reinterpret_cast<F>(p);
}
bool ok(const char* step,Result result,P out) {
    printf("%s: 0x%08x\n",step,result);
    return !(result>>31) && out;
}
int main(int argc,char** argv) {
    setbuf(stdout,nullptr);
    char root[PATH_MAX],app[PATH_MAX];
    if(!realpath("../Resources",root)||!realpath("../Resources/browser",app)) return 1;
    P lib=dlopen("./XUL", RTLD_NOW|RTLD_GLOBAL);
    if(!lib){fprintf(stderr,"%s\n",dlerror());return 2;}
    puts("dlopen OK");
    auto file=symbol<Result(*)(const char*,P*)>(lib,"XRE_GetFileFromPath");
    auto init=symbol<Result(*)(P,P,P)>(lib,"XRE_InitEmbedding2");
    auto term=symbol<void(*)()>(lib,"XRE_TermEmbedding");
    auto manager=symbol<Result(*)(P*)>(lib,"NS_GetComponentManager");
    puts("entry points OK");
    if(argc>1 && !strcmp(argv[1],"--load-only"))return 0;
    auto getClass=symbol<P(*)(const char*)>(RTLD_DEFAULT,"objc_getClass");
    auto selector=symbol<P(*)(const char*)>(RTLD_DEFAULT,"sel_registerName");
    auto send=symbol<P(*)(P,P)>(RTLD_DEFAULT,"objc_msgSend");
    P pool=send(getClass("NSAutoreleasePool"),selector("new"));
    P cls=getClass("GeckoNSApplication");
    if(!pool || !cls || !send(cls,selector("sharedApplication"))){
        puts("Cocoa bootstrap unavailable");return 3;
    }
    puts("Cocoa singleton OK");
    P gre=nullptr,dir=nullptr,cm=nullptr,browser=nullptr,view=nullptr,navigation=nullptr;
    Result r=file(root,&gre);
    if(!ok("GRE",r,gre))return 4;
    r=file(app,&dir);
    if(!ok("app",r,dir))return 4;
    r=init(gre,dir,nullptr);
    printf("InitEmbedding: 0x%08x\n",r);
    if(r>>31)return 5;
    bool success=[&]{
        r=manager(&cm);
        if(!ok("manager",r,cm))return false;
        r=invoke<6>(cm,browserContract,P{},&web,&browser);
        if(!ok("nsIWebBrowser",r,browser))return false;
        r=invoke<0>(browser,&base,&view);
        if(!ok("nsIBaseWindow",r,view))return false;
        r=invoke<0>(browser,&nav,&navigation);
        return ok("nsIWebNavigation",r,navigation);
    }();
    P objects[]={navigation,view,browser,cm,dir,gre};
    for(P obj:objects)if(obj)invoke<2>(obj);
    term();
    puts("termination OK");
    return success?0:6;
}



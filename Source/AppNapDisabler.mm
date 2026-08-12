#include "AppNapDisabler.h"

#if __APPLE__
#import <Foundation/Foundation.h>
#endif

AppNapDisabler::AppNapDisabler()
{
#if __APPLE__
    NSActivityOptions options = NSActivityUserInitiatedAllowingIdleSystemSleep;
    token = (void*)[[NSProcessInfo processInfo] beginActivityWithOptions:options
                                                                  reason:@"LyricVST video export"];
#endif
}

AppNapDisabler::~AppNapDisabler()
{
#if __APPLE__
    if (token != nullptr)
        [[NSProcessInfo processInfo] endActivity:(id)token];
#endif
}

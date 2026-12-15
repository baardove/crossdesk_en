#include "mac_support_url.h"

#if !defined(CROSSDESK_SUPPORT_ONLY) || !CROSSDESK_SUPPORT_ONLY
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>

#include "features/support/support_launch.h"

namespace crossdesk::platform {
namespace {

AEEventHandlerUPP previous_handler = nullptr;
SRefCon previous_context = 0;

OSErr HandleSupportUrl(const AppleEvent* event, AppleEvent* reply, SRefCon) {
  @autoreleasepool {
    AEDesc parameter{typeNull, nullptr};
    if (AEGetParamDesc(event, keyDirectObject, typeUTF8Text, &parameter) == noErr) {
      NSAppleEventDescriptor* descriptor =
          [[NSAppleEventDescriptor alloc] initWithAEDescNoCopy:&parameter];
      NSData* bytes = [descriptor data];
      if (bytes.length != 0) {
        const std::string_view url(static_cast<const char*>(bytes.bytes), bytes.length);
        if (url.starts_with("crossdesk-support:")) {
          if (EnqueueSupportLaunch(url)) return noErr;
          return errAEEventNotHandled;
        }
      }
    }
    return previous_handler
        ? InvokeAEEventHandlerUPP(event, reply, previous_context, previous_handler)
        : errAEEventNotHandled;
  }
}

void RegisterHandler() {
  AEEventHandlerUPP current_handler = nullptr;
  SRefCon current_context = 0;
  if (AEGetEventHandler(kInternetEventClass, kAEGetURL, &current_handler,
                        &current_context, false) != noErr) {
    current_handler = nullptr;
    current_context = 0;
  }
  if (current_handler == HandleSupportUrl) {
    return;
  }
  if (AEInstallEventHandler(kInternetEventClass, kAEGetURL, HandleSupportUrl, 0,
                            false) == noErr) {
    previous_handler = current_handler;
    previous_context = current_context;
  }
}

}  // namespace

void InstallMacSupportUrlHandler() {
  @autoreleasepool {
    // AppKit installs its own handler while starting. Register at both ends
    // of that initialization without creating an NSApplication or delegate.
    static id launch_observer = [[NSNotificationCenter defaultCenter]
        addObserverForName:NSApplicationWillFinishLaunchingNotification
                    object:nil
                     queue:nil
                usingBlock:^(NSNotification*) { RegisterHandler(); }];
    (void)launch_observer;
    RegisterHandler();
  }
}

}  // namespace crossdesk::platform
#endif

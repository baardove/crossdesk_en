/*
 * Copyright (c) 2026 CrossDesk contributors. All Rights Reserved.
 */

#import <AppKit/AppKit.h>

#include "platform/macos/gui/stream_titlebar_toolbar.h"

#include <algorithm>
#include <memory>
#include <unordered_map>

namespace {

constexpr unsigned char kToolbarAppIcon[] = {
#include "crossdesk.icns.h"
};

NSImage* CrossDeskAppLogoImage() {
  static NSImage* image = nil;
  static dispatch_once_t once;
  dispatch_once(&once, ^{
    NSData* data = [NSData dataWithBytesNoCopy:const_cast<unsigned char*>(kToolbarAppIcon)
                                        length:sizeof(kToolbarAppIcon)
                                  freeWhenDone:NO];
    image = [[NSImage alloc] initWithData:data];
    if (image == nil) {
      image = [NSApp applicationIconImage];
    }
  });
  return image;
}

NSColor* ColorRGB(CGFloat r, CGFloat g, CGFloat b, CGFloat a = 1.0) {
  return [NSColor colorWithSRGBRed:r / 255.0
                             green:g / 255.0
                              blue:b / 255.0
                             alpha:a];
}

}  // namespace

@interface CrossDeskTitlebarIconButton : NSView
@property(nonatomic, copy) NSString* symbolName;
@property(nonatomic, strong) NSImage* iconImage;
@property(nonatomic, copy) NSString* labelText;
@property(nonatomic, copy) NSString* badgeText;
@property(nonatomic, assign) BOOL selectedState;
@property(nonatomic, assign) BOOL dangerState;
@property(nonatomic, assign) BOOL slashedState;
@property(nonatomic, assign) BOOL mutedState;
@property(nonatomic, assign) BOOL actionEnabled;
@property(nonatomic, copy) dispatch_block_t clickHandler;
@end

@implementation CrossDeskTitlebarIconButton {
  BOOL _hovered;
  BOOL _pressed;
  NSTrackingArea* _trackingArea;
}

- (instancetype)initWithFrame:(NSRect)frameRect {
  self = [super initWithFrame:frameRect];
  if (self != nil) {
    _actionEnabled = YES;
    self.wantsLayer = YES;
  }
  return self;
}

- (BOOL)mouseDownCanMoveWindow {
  return NO;
}

- (void)updateTrackingAreas {
  [super updateTrackingAreas];
  if (_trackingArea != nil) {
    [self removeTrackingArea:_trackingArea];
  }
  _trackingArea = [[NSTrackingArea alloc]
      initWithRect:self.bounds
           options:NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways |
                   NSTrackingInVisibleRect
             owner:self
          userInfo:nil];
  [self addTrackingArea:_trackingArea];
}

- (void)mouseEntered:(NSEvent*)event {
  (void)event;
  _hovered = YES;
  [self setNeedsDisplay:YES];
}

- (void)mouseExited:(NSEvent*)event {
  (void)event;
  _hovered = NO;
  _pressed = NO;
  [self setNeedsDisplay:YES];
}

- (void)mouseDown:(NSEvent*)event {
  (void)event;
  if (!_actionEnabled || _mutedState) return;
  _pressed = YES;
  [self setNeedsDisplay:YES];
}

- (void)mouseUp:(NSEvent*)event {
  const BOOL was_pressed = _pressed;
  _pressed = NO;
  [self setNeedsDisplay:YES];
  if (!was_pressed || !_actionEnabled || _mutedState) return;
  const NSPoint pt = [self convertPoint:event.locationInWindow fromView:nil];
  if (NSPointInRect(pt, self.bounds) && self.clickHandler != nil) {
    self.clickHandler();
  }
}

- (void)drawRect:(NSRect)dirtyRect {
  (void)dirtyRect;
  const NSRect bounds = NSInsetRect(self.bounds, 0.5, 0.5);
  const CGFloat radius = MIN(bounds.size.width, bounds.size.height) * 0.5;
  NSBezierPath* bgPath = [NSBezierPath bezierPathWithRoundedRect:bounds
                                                         xRadius:radius
                                                         yRadius:radius];
  NSColor* fill = nil;
  NSColor* fg = nil;
  if (_mutedState) {
    fill = ColorRGB(240, 242, 245);
    fg = ColorRGB(138, 143, 150);
  } else if (_dangerState) {
    if (_pressed) {
      fill = ColorRGB(122, 39, 26);
    } else if (_hovered) {
      fill = _selectedState ? ColorRGB(145, 32, 24) : ColorRGB(180, 35, 24);
    } else {
      fill = _selectedState ? ColorRGB(180, 35, 24) : ColorRGB(217, 45, 32);
    }
    fg = NSColor.whiteColor;
  } else if (_selectedState) {
    fill = _pressed ? ColorRGB(153, 188, 232)
                    : (_hovered ? ColorRGB(173, 202, 241)
                                : ColorRGB(188, 212, 247));
    fg = ColorRGB(29, 78, 158);
  } else {
    fill = _pressed ? ColorRGB(191, 210, 236)
                    : (_hovered ? ColorRGB(206, 222, 241)
                                : ColorRGB(220, 230, 243));
    fg = ColorRGB(48, 63, 85);
  }

  if (self.iconImage != nil) {
    if (_hovered || _pressed) {
      NSColor* logoFill = _pressed ? ColorRGB(191, 210, 236, 0.9)
                                   : ColorRGB(206, 222, 241, 0.75);
      [logoFill setFill];
      [bgPath fill];
    }
    const CGFloat icon_sz = _pressed ? 16.5 : (_hovered ? 18.5 : 17.5);
    const CGFloat x = floor((self.bounds.size.width - icon_sz) * 0.5);
    const CGFloat y = floor((self.bounds.size.height - icon_sz) * 0.5);
    [self.iconImage drawInRect:NSMakeRect(x, y, icon_sz, icon_sz)
                      fromRect:NSZeroRect
                     operation:NSCompositingOperationSourceOver
                      fraction:1.0];
    return;
  }

  [fill setFill];
  [bgPath fill];

  const BOOL has_label = self.labelText.length > 0;
  NSImage* sym = nil;
  if (self.symbolName.length > 0) {
    NSImageSymbolConfiguration* cfg = [NSImageSymbolConfiguration
        configurationWithPointSize:11.0
                            weight:NSFontWeightMedium];
    sym = [[NSImage imageWithSystemSymbolName:self.symbolName
                     accessibilityDescription:self.toolTip ?: @""]
        imageWithSymbolConfiguration:cfg];
  }

  if (sym != nil) {
    NSImage* tinted = [sym copy];
    [tinted lockFocus];
    [fg set];
    NSRectFillUsingOperation(
        NSMakeRect(0, 0, tinted.size.width, tinted.size.height),
        NSCompositingOperationSourceAtop);
    [tinted unlockFocus];

    const NSSize sz = tinted.size;
    CGFloat x = has_label ? 6.0 : floor((self.bounds.size.width - sz.width) * 0.5);
    CGFloat y = floor((self.bounds.size.height - sz.height) * 0.5);
    [tinted drawInRect:NSMakeRect(x, y, sz.width, sz.height)
              fromRect:NSZeroRect
             operation:NSCompositingOperationSourceOver
              fraction:1.0];
  }

  if (has_label) {
    NSDictionary* attrs = @{
      NSFontAttributeName : [NSFont systemFontOfSize:10.5
                                              weight:NSFontWeightMedium],
      NSForegroundColorAttributeName : fg,
    };
    const NSSize tsz = [self.labelText sizeWithAttributes:attrs];
    const CGFloat tx = (sym != nil) ? 20.0 : 7.0;
    const CGFloat ty = floor((self.bounds.size.height - tsz.height) * 0.5);
    [self.labelText drawInRect:NSMakeRect(tx, ty,
                                          MAX(0.0, self.bounds.size.width - tx - 6.0),
                                          tsz.height)
                withAttributes:attrs];
  }

  if (self.badgeText.length > 0) {
    NSDictionary* attrs = @{
      NSFontAttributeName : [NSFont boldSystemFontOfSize:8.5],
      NSForegroundColorAttributeName : fg,
    };
    const NSSize bsz = [self.badgeText sizeWithAttributes:attrs];
    [self.badgeText
        drawAtPoint:NSMakePoint(
                        floor((self.bounds.size.width - bsz.width) * 0.5),
                        floor((self.bounds.size.height - bsz.height) * 0.5) + 1.0)
     withAttributes:attrs];
  }

  if (_slashedState) {
    NSBezierPath* cut = [NSBezierPath bezierPath];
    [cut moveToPoint:NSMakePoint(4.5, self.bounds.size.height - 5.5)];
    [cut lineToPoint:NSMakePoint(self.bounds.size.width - 5.5, 4.5)];
    [cut setLineWidth:2.4];
    [fill setStroke];
    [cut stroke];

    NSBezierPath* slash = [NSBezierPath bezierPath];
    [slash moveToPoint:NSMakePoint(5.5, self.bounds.size.height - 4.5)];
    [slash lineToPoint:NSMakePoint(self.bounds.size.width - 4.5, 5.5)];
    [slash setLineWidth:1.5];
    [fg setStroke];
    [slash stroke];
  }
}

@end

@interface CrossDeskTitlebarDivider : NSView
@end

@implementation CrossDeskTitlebarDivider
- (void)drawRect:(NSRect)dirtyRect {
  (void)dirtyRect;
  [ColorRGB(205, 213, 224) setFill];
  NSRectFill(NSMakeRect(3.0, 5.0, 1.0, self.bounds.size.height - 10.0));
}
@end

@interface CrossDeskStreamToolbarView : NSView
@end

@implementation CrossDeskStreamToolbarView {
  std::shared_ptr<crossdesk::StreamTitlebarCallbacks> _callbacks;
  crossdesk::StreamTitlebarState _state;
  BOOL _hasState;
}

- (instancetype)initWithCallbacks:
    (std::shared_ptr<crossdesk::StreamTitlebarCallbacks>)callbacks {
  self = [super initWithFrame:NSMakeRect(0.0, 0.0, 260.0, 28.0)];
  if (self != nil) {
    _callbacks = std::move(callbacks);
    _hasState = NO;
  }
  return self;
}

- (BOOL)mouseDownCanMoveWindow {
  return NO;
}

- (NSSize)intrinsicContentSize {
  return self.frame.size;
}

- (void)applyState:(const crossdesk::StreamTitlebarState&)state {
  if (_hasState && _state == state) return;
  _state = state;
  _hasState = YES;
  [self rebuildButtons];
}

- (CrossDeskTitlebarIconButton*)makeIconButtonWithSymbol:(NSString*)symbol
                                                 tooltip:(NSString*)tooltip
                                                   width:(CGFloat)width
                                                 handler:(dispatch_block_t)handler {
  CrossDeskTitlebarIconButton* btn = [[CrossDeskTitlebarIconButton alloc]
      initWithFrame:NSMakeRect(0.0, 3.0, width, 22.0)];
  btn.symbolName = symbol;
  btn.toolTip = tooltip;
  btn.clickHandler = handler;
  return btn;
}

- (void)rebuildButtons {
  for (NSView* sub in [self.subviews copy]) {
    [sub removeFromSuperview];
  }
  auto cb = _callbacks;
  const auto& st = _state;
  CGFloat x = 4.0;
  const CGFloat gap = 3.0;

  auto addView = [&](NSView* view) {
    NSRect f = view.frame;
    f.origin.x = x;
    view.frame = f;
    [self addSubview:view];
    x += f.size.width + gap;
  };
  auto addDivider = [&]() {
    CrossDeskTitlebarDivider* div = [[CrossDeskTitlebarDivider alloc]
        initWithFrame:NSMakeRect(0.0, 2.0, 7.0, 24.0)];
    addView(div);
  };

  // 0. App logo collapse/expand toggle in front of tools
  CrossDeskTitlebarIconButton* logoBtn = [[CrossDeskTitlebarIconButton alloc]
      initWithFrame:NSMakeRect(0.0, 3.0, 22.0, 22.0)];
  logoBtn.iconImage = CrossDeskAppLogoImage();
  logoBtn.toolTip = st.tools_collapsed ? @"Expand Tools" : @"Collapse Tools";
  logoBtn.clickHandler = ^{
    if (cb && cb->on_toggle_tools_collapsed) cb->on_toggle_tools_collapsed();
  };
  addView(logoBtn);

  if (st.tools_collapsed) {
    const CGFloat total_w = x + 6.0;
    [self setFrameSize:NSMakeSize(total_w, 28.0)];
    [self invalidateIntrinsicContentSize];
    [self.superview setNeedsLayout:YES];
    [self setNeedsDisplay:YES];
    return;
  }

  addDivider();

  // 1. Existing remote session controls (combined with top bar)
  auto* displayBtn = [self
      makeIconButtonWithSymbol:@"display"
                       tooltip:@"Select Display"
                         width:22.0
                       handler:^{
                         if (cb && cb->on_display) cb->on_display();
                       }];
  displayBtn.badgeText =
      [NSString stringWithFormat:@"%d", std::max(1, st.display_number)];
  addView(displayBtn);

  if (st.secure_attention_supported) {
    auto* shortcutBtn = [self
        makeIconButtonWithSymbol:@"keyboard"
                         tooltip:@"Send Shortcut"
                           width:22.0
                         handler:^{
                           if (cb && cb->on_shortcut) cb->on_shortcut();
                         }];
    addView(shortcutBtn);
  }

  auto* mouseBtn = [self
      makeIconButtonWithSymbol:@"computermouse"
                       tooltip:st.mouse_control_enabled ? @"Release Mouse"
                                                        : @"Control Mouse"
                         width:22.0
                       handler:^{
                         if (cb && cb->on_mouse) cb->on_mouse();
                       }];
  mouseBtn.slashedState = !st.mouse_control_enabled;
  addView(mouseBtn);

  if (st.privacy_visible) {
    NSString* tip = st.privacy_tooltip.empty()
                        ? @"Privacy Screen"
                        : [NSString stringWithUTF8String:st.privacy_tooltip.c_str()];
    auto* privBtn = [self
        makeIconButtonWithSymbol:@"eye.slash"
                         tooltip:tip
                           width:22.0
                         handler:^{
                           if (cb && cb->on_privacy) cb->on_privacy();
                         }];
    privBtn.slashedState = st.privacy_off && !st.privacy_unsupported;
    privBtn.mutedState = st.privacy_unsupported;
    privBtn.actionEnabled = st.privacy_can_toggle;
    privBtn.selectedState = st.privacy_active;
    addView(privBtn);
  }

  auto* audioBtn = [self
      makeIconButtonWithSymbol:st.audio_enabled ? @"speaker.wave.2"
                                                : @"speaker.slash"
                       tooltip:st.audio_enabled ? @"Mute Audio" : @"Play Audio"
                         width:22.0
                       handler:^{
                         if (cb && cb->on_audio) cb->on_audio();
                       }];
  audioBtn.slashedState = !st.audio_enabled;
  addView(audioBtn);

  auto* fileBtn = [self
      makeIconButtonWithSymbol:@"folder"
                       tooltip:@"File Transfer (Local ↔ Host)"
                         width:22.0
                       handler:^{
                         if (cb && cb->on_file_transfer) cb->on_file_transfer();
                       }];
  addView(fileBtn);

  auto* videoBtn = [self
      makeIconButtonWithSymbol:@"slider.horizontal.3"
                       tooltip:@"Video & Input Settings"
                         width:22.0
                       handler:^{
                         if (cb && cb->on_video_settings) cb->on_video_settings();
                       }];
  videoBtn.selectedState = st.video_menu_open;
  addView(videoBtn);

  auto* statsBtn = [self
      makeIconButtonWithSymbol:@"chart.bar.fill"
                       tooltip:st.stats_visible ? @"Hide Network Status"
                                                : @"Show Network Status"
                         width:22.0
                       handler:^{
                         if (cb && cb->on_stats) cb->on_stats();
                       }];
  statsBtn.selectedState = st.stats_visible;
  addView(statsBtn);

  addDivider();

  // 2. Host Tools: SSH Terminal, Custom Browser Buttons, AI Chat Sidebar, Settings Gear
  auto* sshBtn = [self
      makeIconButtonWithSymbol:@"terminal"
                       tooltip:@"SSH Terminal to Host"
                         width:22.0
                       handler:^{
                         if (cb && cb->on_ssh_terminal) cb->on_ssh_terminal();
                       }];
  addView(sshBtn);

  const int inline_limit = 3;
  const int count = static_cast<int>(st.bookmarks.size());
  const int inline_count = std::min(count, inline_limit);
  for (int i = 0; i < inline_count; ++i) {
    NSString* name =
        [NSString stringWithUTF8String:st.bookmarks[i].name.c_str()];
    if (name.length > 10) {
      name = [[name substringToIndex:9] stringByAppendingString:@"…"];
    }
    NSString* tip =
        [NSString stringWithUTF8String:st.bookmarks[i].tooltip.c_str()];
    NSDictionary* attrs = @{
      NSFontAttributeName : [NSFont systemFontOfSize:10.5
                                              weight:NSFontWeightMedium]
    };
    const CGFloat label_w = ceil([name sizeWithAttributes:attrs].width);
    const CGFloat pill_w = std::clamp<CGFloat>(26.0 + label_w, 38.0, 96.0);
    auto* bmBtn = [self
        makeIconButtonWithSymbol:@"globe"
                         tooltip:tip
                           width:pill_w
                         handler:^{
                           if (cb && cb->on_browser_bookmark) {
                             cb->on_browser_bookmark(i);
                           }
                         }];
    bmBtn.labelText = name;
    addView(bmBtn);
  }
  // Always keep a compact Browser menu button when 0 or >3 bookmarks exist.
  if (count == 0 || count > inline_limit) {
    auto* globeBtn = [self
        makeIconButtonWithSymbol:@"globe"
                         tooltip:count == 0
                                     ? @"Browser Shortcuts (Configure URLs)"
                                     : @"More Browser Shortcuts"
                           width:22.0
                         handler:^{
                           if (cb && cb->on_browser_menu) cb->on_browser_menu();
                         }];
    addView(globeBtn);
  }

  auto* aiBtn = [self
      makeIconButtonWithSymbol:@"bubble.left.and.bubble.right"
                       tooltip:st.ai_sidebar_open ? @"Hide Chat and AI"
                                                  : @"Chat and AI Sidebar"
                         width:22.0
                       handler:^{
                         if (cb && cb->on_ai_sidebar) cb->on_ai_sidebar();
                       }];
  aiBtn.selectedState = st.ai_sidebar_open;
  addView(aiBtn);

  auto* gearBtn = [self
      makeIconButtonWithSymbol:@"gearshape"
                       tooltip:@"Tools & AI Settings"
                         width:22.0
                       handler:^{
                         if (cb && cb->on_tools_settings) cb->on_tools_settings();
                       }];
  addView(gearBtn);

  addDivider();

  // 3. Window & Disconnect
  auto* fsBtn = [self
      makeIconButtonWithSymbol:st.fullscreen_enabled
                                   ? @"arrow.down.right.and.arrow.up.left"
                                   : @"arrow.up.left.and.arrow.down.right"
                       tooltip:st.fullscreen_enabled ? @"Exit Fullscreen"
                                                     : @"Fullscreen"
                         width:22.0
                       handler:^{
                         if (cb && cb->on_fullscreen) cb->on_fullscreen();
                       }];
  addView(fsBtn);

  auto* closeBtn = [self
      makeIconButtonWithSymbol:@"xmark"
                       tooltip:@"Disconnect"
                         width:22.0
                       handler:^{
                         if (cb && cb->on_disconnect) cb->on_disconnect();
                       }];
  closeBtn.dangerState = YES;
  closeBtn.selectedState = st.disconnect_menu_open;
  addView(closeBtn);

  const CGFloat total_w = x + 8.0;
  [self setFrameSize:NSMakeSize(total_w, 28.0)];
  [self invalidateIntrinsicContentSize];
  [self.superview setNeedsLayout:YES];
  [self setNeedsDisplay:YES];
}

@end

namespace crossdesk {
namespace {

struct ToolbarHolder {
  NSTitlebarAccessoryViewController* controller = nil;
  CrossDeskStreamToolbarView* view = nil;
  __weak NSWindow* window = nil;
};

std::unordered_map<void*, ToolbarHolder>& ToolbarRegistry() {
  static std::unordered_map<void*, ToolbarHolder> registry;
  return registry;
}

}  // namespace

bool AttachMacStreamTitlebarToolbar(void* opaque_slint_view,
                                    StreamTitlebarCallbacks callbacks) {
  if (!opaque_slint_view) return false;
  @autoreleasepool {
    NSView* slint_view = (__bridge NSView*)opaque_slint_view;
    NSWindow* window = slint_view.window;
    if (window == nil || (window.styleMask & NSWindowStyleMaskTitled) == 0) {
      return false;
    }

    auto& registry = ToolbarRegistry();
    auto existing = registry.find(opaque_slint_view);
    if (existing != registry.end() && existing->second.controller != nil &&
        existing->second.window == window) {
      return true;
    }

    DetachMacStreamTitlebarToolbar(opaque_slint_view);

    auto cb_ptr =
        std::make_shared<StreamTitlebarCallbacks>(std::move(callbacks));
    CrossDeskStreamToolbarView* toolbar_view =
        [[CrossDeskStreamToolbarView alloc] initWithCallbacks:cb_ptr];
    NSTitlebarAccessoryViewController* controller =
        [[NSTitlebarAccessoryViewController alloc] init];
    controller.layoutAttribute = NSLayoutAttributeTrailing;
    controller.view = toolbar_view;
    [window addTitlebarAccessoryViewController:controller];

    ToolbarHolder holder;
    holder.controller = controller;
    holder.view = toolbar_view;
    holder.window = window;
    registry[opaque_slint_view] = holder;
    return true;
  }
}

void UpdateMacStreamTitlebarToolbar(void* opaque_slint_view,
                                    const StreamTitlebarState& state) {
  if (!opaque_slint_view) return;
  @autoreleasepool {
    auto& registry = ToolbarRegistry();
    auto it = registry.find(opaque_slint_view);
    if (it == registry.end() || it->second.view == nil) return;
    [it->second.view applyState:state];
  }
}

void DetachMacStreamTitlebarToolbar(void* opaque_slint_view) {
  if (!opaque_slint_view) return;
  @autoreleasepool {
    auto& registry = ToolbarRegistry();
    auto it = registry.find(opaque_slint_view);
    if (it == registry.end()) return;
    NSWindow* window = it->second.window;
    NSTitlebarAccessoryViewController* controller = it->second.controller;
    if (window != nil && controller != nil) {
      const NSUInteger idx = [window.titlebarAccessoryViewControllers
          indexOfObjectIdenticalTo:controller];
      if (idx != NSNotFound) {
        [window removeTitlebarAccessoryViewControllerAtIndex:idx];
      }
    }
    registry.erase(it);
  }
}

}  // namespace crossdesk

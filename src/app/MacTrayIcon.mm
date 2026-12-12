#include "app/MacTrayIcon.h"

#import <Cocoa/Cocoa.h>

#include <QImage>
#include <QPixmap>

#include <cstring>
#include <dispatch/dispatch.h>

static NSStatusItem *gItem = nil;
static NSMenu *gMenu = nil;
static id gLeftMonitor = nil;
static id gMenuTarget = nil;
static std::function<void()> gPrimary;
static std::function<void(int)> gAction;

static NSImage *imageFromIcon(const QIcon &icon) {
  const QPixmap pixmap = icon.pixmap(22, 22);
  if (pixmap.isNull())
    return nil;
  const QImage image = pixmap.toImage().convertToFormat(QImage::Format_RGBA8888);
  NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL
                                                               pixelsWide:image.width()
                                                               pixelsHigh:image.height()
                                                            bitsPerSample:8
                                                          samplesPerPixel:4
                                                                 hasAlpha:YES
                                                                 isPlanar:NO
                                                           colorSpaceName:NSDeviceRGBColorSpace
                                                              bytesPerRow:image.bytesPerLine()
                                                             bitsPerPixel:32];
  if (!rep)
    return nil;
  std::memcpy([rep bitmapData], image.constBits(), static_cast<size_t>(image.sizeInBytes()));
  NSImage *result = [[NSImage alloc] initWithSize:NSMakeSize(22, 22)];
  [result addRepresentation:rep];
  return result;
}

static BOOL eventHitsStatusItem(NSEvent *event) {
  if (!gItem || !gItem.button)
    return NO;
  NSWindow *buttonWindow = gItem.button.window;
  if (buttonWindow && event.window == buttonWindow)
    return YES;
  // Status-bar buttons live in a private window whose identity can differ from
  // the event's window, so fall back to a screen-space hit test.
  if (!buttonWindow)
    return NO;
  const NSRect inWindow = [gItem.button convertRect:gItem.button.bounds toView:nil];
  const NSRect inScreen = [buttonWindow convertRectToScreen:inWindow];
  return NSPointInRect([NSEvent mouseLocation], inScreen);
}

@interface FFTrayMenuTarget : NSObject
- (void)ffchanMenuFired:(NSMenuItem *)item;
@end

@implementation FFTrayMenuTarget

- (void)ffchanMenuFired:(NSMenuItem *)item {
  if (gAction && item)
    gAction(static_cast<int>(item.tag));
}

@end

namespace FFChan {
namespace mac {

void trayInstall(const QIcon &icon, std::function<void()> primaryClick, std::function<void(int)> action) {
  gPrimary = std::move(primaryClick);
  gAction = std::move(action);
  if (!gMenuTarget)
    gMenuTarget = [[FFTrayMenuTarget alloc] init];
  if (!gItem) {
    gItem = [[NSStatusBar systemStatusBar] statusItemWithLength:NSVariableStatusItemLength];
    gMenu = [[NSMenu alloc] init];
    gMenu.autoenablesItems = NO;
    // The menu IS attached: that is what guarantees AppKit renders the system
    // menu for a click on the status item. Attaching also opens it on left
    // clicks, so the monitor below swallows the left mouse events and calls the
    // primary callback instead; if the monitor never sees an event the worst
    // case is the menu opening on a left click, never a dead button.
    gItem.menu = gMenu;
  }
  if (!gLeftMonitor) {
    gLeftMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:(NSEventMaskLeftMouseDown | NSEventMaskLeftMouseUp |
                                                                    NSEventMaskRightMouseDown | NSEventMaskRightMouseUp)
                                                         handler:^NSEvent *(NSEvent *event) {
      if (!eventHitsStatusItem(event))
        return event;
      // Right clicks fall through to AppKit, which opens the attached menu.
      if (event.type == NSEventTypeRightMouseDown || event.type == NSEventTypeRightMouseUp)
        return event;
      if (event.type == NSEventTypeLeftMouseUp) {
        dispatch_async(dispatch_get_main_queue(), ^{
          if (gPrimary)
            gPrimary();
        });
      }
      return nil;
    }];
  }
  NSImage *image = imageFromIcon(icon);
  if (image)
    gItem.button.image = image;
  gItem.button.toolTip = @"FFChan";
}

void trayUpdate(const QVector<TrayEntry> &entries) {
  if (!gMenu)
    return;
  [gMenu removeAllItems];
  for (const TrayEntry &entry : entries) {
    if (entry.separator) {
      [gMenu addItem:[NSMenuItem separatorItem]];
      continue;
    }
    NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:entry.title.toNSString()
                                                  action:@selector(ffchanMenuFired:)
                                           keyEquivalent:@""];
    item.target = gMenuTarget;
    item.tag = entry.id;
    if (entry.checkable)
      item.state = entry.checked ? NSControlStateValueOn : NSControlStateValueOff;
    [gMenu addItem:item];
  }
}

void trayRemove() {
  if (gLeftMonitor) {
    [NSEvent removeMonitor:gLeftMonitor];
    gLeftMonitor = nil;
  }
  if (gItem) {
    [[NSStatusBar systemStatusBar] removeStatusItem:gItem];
    gItem = nil;
  }
  gMenu = nil;
}

} // namespace mac
} // namespace FFChan

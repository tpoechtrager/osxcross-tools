/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// Loads Apple's and our NIB of a document and compares the objects that AppKit
// creates from them. No window is shown. Runs on macOS only and is not part of
// make check.
//
//   clang -fobjc-arc -framework Cocoa load.m -o load
//   ./load <Apple's.nib> <ours.nib>
//
// Prints both graphs and exits with 1 if they differ.

#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

// Outlets of classes that only the app has.
static NSMutableArray *outlets;

static void setUndefinedKey(id self, __unused SEL cmd, id value,
                            NSString *key) {
  [outlets addObject:@[ self, key, value ?: [NSNull null] ]];
}

static void noOrder(__unused id self, __unused SEL cmd) {}
static void noOrderArgument(__unused id self, __unused SEL cmd,
                            __unused id sender) {}
static void noOrderRelative(__unused id self, __unused SEL cmd,
                            __unused NSWindowOrderingMode place,
                            __unused NSInteger other) {}

// A window that is visible at launch must not show up.
static void keepWindowsHidden(void) {
  Class window = [NSWindow class];
  method_setImplementation(
      class_getInstanceMethod(window, @selector(orderFrontRegardless)),
      (IMP)noOrder);
  method_setImplementation(
      class_getInstanceMethod(window, @selector(orderFront:)),
      (IMP)noOrderArgument);
  method_setImplementation(
      class_getInstanceMethod(window, @selector(makeKeyAndOrderFront:)),
      (IMP)noOrderArgument);
  method_setImplementation(
      class_getInstanceMethod(window, @selector(orderWindow:relativeTo:)),
      (IMP)noOrderRelative);
}

static NSString *describe(id object) {
  if (!object || object == [NSNull null])
    return @"nil";
  if ([object isKindOfClass:[NSMenuItem class]])
    return [NSString stringWithFormat:@"item '%@'", [object title]];
  if ([object isKindOfClass:[NSMenu class]])
    return [NSString stringWithFormat:@"menu '%@'", [object title]];
  if ([object isKindOfClass:[NSView class]])
    return [NSString stringWithFormat:@"%@ %@",
                                      NSStringFromClass([object class]),
                                      NSStringFromRect([object frame])];
  return NSStringFromClass([object class]);
}

// A property without addresses.
static NSString *describeValue(id value) {
  if ([value isKindOfClass:[NSFont class]])
    return [NSString stringWithFormat:@"%@ %g", [value fontName],
                                      [value pointSize]];
  if ([value isKindOfClass:[NSImage class]])
    return [NSString stringWithFormat:@"image %@ %@", [value name],
                                      NSStringFromSize([value size])];
  if ([value isKindOfClass:[NSView class]] ||
      [value isKindOfClass:[NSMenuItem class]])
    return describe(value);
  return [NSString stringWithFormat:@"%@", value ?: @"nil"];
}

// The properties that are compared, by the class that has them.
static void dumpValues(id object, NSMutableString *out) {
  const struct {
    Class type;
    NSString *keys;
  } table[] = {
      {[NSWindow class], @"title styleMask frame releasedWhenClosed "
                         @"autorecalculatesKeyViewLoop contentMinSize "
                         @"allowsToolTipsWhenApplicationIsInactive"},
      {[NSView class], @"autoresizingMask autoresizesSubviews hidden "
                       @"focusRingType wantsLayer toolTip"},
      {[NSControl class], @"enabled tag alignment lineBreakMode controlSize "
                          @"continuous refusesFirstResponder "
                          @"usesSingleLineMode font stringValue"},
      {[NSButton class], @"title alternateTitle keyEquivalent "
                         @"keyEquivalentModifierMask bezelStyle bordered "
                         @"state image alternateImage imagePosition "
                         @"imageScaling"},
      {[NSTextField class], @"editable selectable bezeled drawsBackground "
                            @"textColor backgroundColor"},
      {[NSPopUpButton class], @"pullsDown preferredEdge indexOfSelectedItem "
                              @"titleOfSelectedItem"},
      {[NSImageView class], @"image imageScaling imageAlignment "
                            @"imageFrameStyle animates editable"},
      {[NSBox class], @"boxType titlePosition transparent title"},
      {[NSScrollView class], @"borderType hasVerticalScroller "
                             @"hasHorizontalScroller autohidesScrollers "
                             @"usesPredominantAxisScrolling verticalLineScroll "
                             @"verticalPageScroll drawsBackground"},
      {[NSClipView class], @"drawsBackground backgroundColor documentView"},
      {[NSScroller class], @"enabled doubleValue"},
      {[NSTextView class], @"editable selectable richText importsGraphics "
                           @"usesFindPanel usesFindBar string textColor "
                           @"backgroundColor insertionPointColor minSize "
                           @"maxSize verticallyResizable "
                           @"horizontallyResizable"},
  };
  for (size_t i = 0; i < sizeof(table) / sizeof(*table); ++i) {
    if (![object isKindOfClass:table[i].type])
      continue;
    for (NSString *key in [table[i].keys componentsSeparatedByString:@" "])
      [out appendFormat:@" %@=%@", key,
                        describeValue([object valueForKey:key])];
  }
  if ([object isKindOfClass:[NSControl class]] ||
      [object isKindOfClass:[NSMenuItem class]]) {
    SEL action = [object action];
    [out appendFormat:@" action=%@ target=%@",
                      action ? NSStringFromSelector(action) : @"nil",
                      describe([object target])];
  }
}

// The identifiers that AppKit makes up follow the order in which it connects
// the objects, which changes between runs of Apple's ibtool.
static NSString *describeIdentifier(NSString *identifier) {
  return [identifier hasPrefix:@"_NS:"] ? @"_NS" : identifier;
}

static void dump(id object, int depth, NSMutableString *out) {
  [out appendFormat:@"%*s%@", depth * 2, "", describe(object)];
  if ([object isKindOfClass:[NSMenuItem class]]) {
    NSMenuItem *item = object;
    [out appendFormat:@" key='%@' mask=%lu tag=%ld identifier=%@ enabled=%d "
                      @"alternate=%d separator=%d action=%@ target=%@",
                      item.keyEquivalent,
                      (unsigned long)item.keyEquivalentModifierMask,
                      (long)item.tag,
                      describeIdentifier(item.identifier), item.enabled,
                      item.alternate, item.separatorItem,
                      item.action ? NSStringFromSelector(item.action) : @"nil",
                      describe(item.target)];
    [out appendString:@"\n"];
    if (item.submenu)
      dump(item.submenu, depth + 1, out);
    return;
  }
  if ([object isKindOfClass:[NSMenu class]]) {
    NSMenu *menu = object;
    [out appendFormat:@" autoenables=%d\n", menu.autoenablesItems];
    for (NSMenuItem *item in menu.itemArray)
      dump(item, depth + 1, out);
    return;
  }
  if ([object isKindOfClass:[NSWindow class]]) {
    NSWindow *window = object;
    dumpValues(window, out);
    [out appendString:@"\n"];
    dump(window.contentView, depth + 1, out);
    return;
  }
  if ([object isKindOfClass:[NSView class]]) {
    NSView *view = object;
    dumpValues(view, out);
    [out appendString:@"\n"];
    if ([object isKindOfClass:[NSPopUpButton class]])
      dump([object menu], depth + 1, out);
    for (NSView *subview in view.subviews)
      dump(subview, depth + 1, out);
    return;
  }
  [out appendString:@"\n"];
}

static NSString *load(const char *path) {
  NSData *data = [NSData dataWithContentsOfFile:@(path)];
  NSNib *nib = [[NSNib alloc] initWithNibData:data bundle:nil];
  NSObject *owner = [NSObject new];
  NSArray *top = nil;
  outlets = [NSMutableArray array];
  NSApp.mainMenu = nil;
  if (![nib instantiateWithOwner:owner topLevelObjects:&top])
    return nil;

  NSMutableArray *parts = [NSMutableArray array];
  for (id object in top) {
    NSMutableString *part = [NSMutableString string];
    dump(object, 0, part);
    [parts addObject:part];
  }
  [parts sortUsingSelector:@selector(compare:)];
  NSMutableArray *connections = [NSMutableArray array];
  for (NSArray *outlet in outlets)
    [connections addObject:[NSString stringWithFormat:@"outlet %@.%@ = %@\n",
                                                      describe(outlet[0]),
                                                      outlet[1],
                                                      describe(outlet[2])]];
  [connections sortUsingSelector:@selector(compare:)];
  NSMutableString *result = [NSMutableString
      stringWithString:[parts componentsJoinedByString:@""]];
  [result appendString:[connections componentsJoinedByString:@""]];
  [result appendFormat:@"main menu %@\n", describe(NSApp.mainMenu)];
  return result;
}

int main(int argc, char **argv) {
  @autoreleasepool {
    if (argc != 3) {
      fprintf(stderr, "usage: load <Apple's.nib> <ours.nib>\n");
      return 2;
    }
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
    keepWindowsHidden();
    method_setImplementation(
        class_getInstanceMethod([NSObject class],
                                @selector(setValue:forUndefinedKey:)),
        (IMP)setUndefinedKey);
    NSString *reference = load(argv[1]);
    NSString *ours = load(argv[2]);
    printf("Apple's:\n%s\nours:\n%s\n",
           reference ? reference.UTF8String : "not loaded",
           ours ? ours.UTF8String : "not loaded");
    return reference && ours && [reference isEqual:ours] ? 0 : 1;
  }
}

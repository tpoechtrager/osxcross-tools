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
// An object is named by its place: the index of its top-level object and the
// path below it. Prints both graphs and exits with 1 if they differ.
//
// The views are laid out first, and then have to have the same frames, also
// where the NIBs differ in them (tests/harness/frames.h).

#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>

// The connections that the NIB made, as source, label and destination.
static NSMutableArray *connected;
// The windows that the NIB put on the screen.
static NSMutableArray *shown;
// The places of the objects, by their identity.
static NSMapTable *places;


// Outlets and bound keys of classes that only the app has.
static void setUndefinedKey(__unused id self, __unused SEL cmd,
                            __unused id value, __unused NSString *key) {}
static id getUndefinedKey(__unused id self, __unused SEL cmd,
                          __unused NSString *key) {
  return nil;
}

// What the connectors of a NIB have.
@protocol Connector
- (id)source;
- (NSString *)label;
- (id)destination;
- (void)establishConnection;
@end

// Notes each connection of one kind of connector before it makes it, so that
// one with a setter that works is seen too.
static void watchConnector(const char *name) {
  Method method = class_getInstanceMethod(objc_getClass(name),
                                          @selector(establishConnection));
  if (!method) {
    fprintf(stderr, "no %s\n", name);
    exit(2);
  }
  void (*establish)(id, SEL) = (void (*)(id, SEL))method_getImplementation(
      method);
  method_setImplementation(
      method, imp_implementationWithBlock(^(id<Connector> connector) {
        [connected addObject:@[
          [connector source] ?: (id)[NSNull null], [connector label] ?: @"",
          [connector destination] ?: (id)[NSNull null]
        ]];
        establish(connector, @selector(establishConnection));
      }));
}

static void noOrder(id self, __unused SEL cmd) { [shown addObject:self]; }
static void noOrderArgument(id self, __unused SEL cmd, __unused id sender) {
  [shown addObject:self];
}
static void noOrderRelative(id self, __unused SEL cmd,
                            NSWindowOrderingMode place,
                            __unused NSInteger other) {
  if (place != NSWindowOut)
    [shown addObject:self];
}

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
  return NSStringFromClass([object class]);
}

// An object that another one refers to.
static NSString *describeReference(id object) {
  if (!object || object == [NSNull null])
    return @"nil";
  return [places objectForKey:object]
             ?: [NSString stringWithFormat:@"unplaced %@", describe(object)];
}

// The objects below 'object' in its tree.
static NSArray *getChildren(id object) {
  NSMutableArray *children = [NSMutableArray array];
  if ([object isKindOfClass:[NSWindow class]]) {
    if ([object contentView])
      [children addObject:[object contentView]];
  } else if ([object isKindOfClass:[NSMenu class]]) {
    [children addObjectsFromArray:[object itemArray]];
  } else if ([object isKindOfClass:[NSMenuItem class]]) {
    if ([object submenu])
      [children addObject:[object submenu]];
  } else if ([object isKindOfClass:[NSView class]]) {
    if ([object isKindOfClass:[NSPopUpButton class]] && [object menu])
      [children addObject:[object menu]];
    [children addObjectsFromArray:[object subviews]];
    if ([object isKindOfClass:[NSControl class]] && [object cell])
      [children addObject:[object cell]];
  }
  return children;
}

static void place(id object, NSString *at) {
  if ([places objectForKey:object])
    return;
  [places setObject:at forKey:object];
  NSArray *children = getChildren(object);
  for (NSUInteger i = 0; i < children.count; ++i)
    place(children[i], [NSString stringWithFormat:@"%@/%lu", at,
                                                  (unsigned long)i]);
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
    for (NSString *key in [table[i].keys componentsSeparatedByString:@" "]) {
      // AppKit gives a hidden scroller 0 in one run and 1 in another.
      if ([key isEqual:@"doubleValue"] && [object isHidden])
        continue;
      [out appendFormat:@" %@=%@", key,
                        describeValue([object valueForKey:key])];
    }
  }
  if ([object isKindOfClass:[NSControl class]] ||
      [object isKindOfClass:[NSMenuItem class]]) {
    SEL action = [object action];
    [out appendFormat:@" action=%@ target=%@",
                      action ? NSStringFromSelector(action) : @"nil",
                      describeReference([object target])];
  }
}

// The identifiers that AppKit makes up follow the order in which it connects
// the objects, which changes between runs of Apple's ibtool.
static NSString *describeIdentifier(NSString *identifier) {
  return [identifier hasPrefix:@"_NS:"] ? @"_NS" : identifier;
}

static void dump(id object, int depth, NSMutableString *out);

// The columns of a table, and a view made from each of its prototypes with
// the outlets that the NIB of the prototype connects.
static void dumpTable(NSTableView *table, int depth, NSMutableString *out) {
  [out appendFormat:@"%*s rowHeight=%g spacing=%@ style=%ld rowSizeStyle=%ld\n",
                    depth * 2, "", table.rowHeight,
                    NSStringFromSize(table.intercellSpacing),
                    (long)table.style, (long)table.rowSizeStyle];
  for (NSTableColumn *column in table.tableColumns) {
    [out appendFormat:@"%*s column %@ %g %g %g %@ '%@'\n", depth * 2, "",
                      column.identifier, column.width, column.minWidth,
                      column.maxWidth, describe(column.dataCell), column.title];
    // The header cells are in no view.
    NSTableHeaderCell *header = column.headerCell;
    [out appendFormat:@"%*s header textColor=%@ drawsBackground=%d "
                      @"backgroundColor=%@ font=%@\n",
                      depth * 2, "", describeValue(header.textColor),
                      header.drawsBackground,
                      describeValue(header.backgroundColor),
                      describeValue(header.font)];
  }
  if ([table isKindOfClass:[NSOutlineView class]]) {
    NSOutlineView *outline = (NSOutlineView *)table;
    [out appendFormat:@"%*s outline column %@ indentation %g follows %d "
                      @"resizes %d\n",
                      depth * 2, "", outline.outlineTableColumn.identifier,
                      outline.indentationPerLevel,
                      outline.indentationMarkerFollowsCell,
                      outline.autoresizesOutlineColumn];
  }
  NSArray *identifiers = [table.registeredNibsByIdentifier.allKeys
      sortedArrayUsingSelector:@selector(compare:)];
  for (NSString *identifier in identifiers) {
    NSMutableArray *before = connected;
    connected = [NSMutableArray array];
    NSView *view = [table makeViewWithIdentifier:identifier owner:nil];
    [view layoutSubtreeIfNeeded];
    [out appendFormat:@"%*s prototype %@ reuse %@\n", depth * 2, "",
                      identifier, view.identifier];
    dump(view, depth + 1, out);
    if ([view isKindOfClass:[NSTableCellView class]]) {
      NSTableCellView *cell = (NSTableCellView *)view;
      [out appendFormat:@"%*s textField %@ imageView %@\n", depth * 2, "",
                        describe(cell.textField), describe(cell.imageView)];
    }
    NSMutableArray *lines = [NSMutableArray array];
    for (NSArray *connection in connected)
      [lines addObject:[NSString stringWithFormat:@"connection %@.%@ = %@",
                                                  describe(connection[0]),
                                                  connection[1],
                                                  describe(connection[2])]];
    [lines sortUsingSelector:@selector(compare:)];
    for (NSString *line in lines)
      [out appendFormat:@"%*s %@\n", depth * 2, "", line];
    connected = before;
  }
}

static void dump(id object, int depth, NSMutableString *out) {
  // A cell is only there to be referred to.
  if ([object isKindOfClass:[NSCell class]])
    return;
  [out appendFormat:@"%*s%@", depth * 2, "", describe(object)];
  NSString *frames = @"";
  if ([object isKindOfClass:[NSView class]]) {
    NSRect now = [object frame];
    // AppKit gives a clip view an origin of -0 in one run and 0 in another.
    frames = [NSString stringWithFormat:@"\t%.17g %.17g %.17g %.17g",
                                        now.origin.x + 0.0, now.origin.y + 0.0,
                                        now.size.width, now.size.height];
  }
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
                      describeReference(item.target)];
  } else if ([object isKindOfClass:[NSMenu class]]) {
    [out appendFormat:@" autoenables=%d", [object autoenablesItems]];
  } else {
    dumpValues(object, out);
  }
  [out appendFormat:@"%@\n", frames];
  if ([object isKindOfClass:[NSTableView class]])
    dumpTable(object, depth, out);
  for (id child in getChildren(object))
    dump(child, depth + 1, out);
}

static void layOut(id object) {
  if ([object isKindOfClass:[NSWindow class]]) {
    [object layoutIfNeeded];
    [[object contentView] layoutSubtreeIfNeeded];
  } else if ([object isKindOfClass:[NSView class]]) {
    [object layoutSubtreeIfNeeded];
  }
}

// What tells top-level objects with equal trees apart: the connections from
// and to 'object', without places.
static NSString *describeConnections(id object) {
  NSMutableArray *lines = [NSMutableArray array];
  for (NSArray *connection in connected) {
    if (connection[0] == object)
      [lines addObject:[NSString stringWithFormat:@"to %@ %@\n",
                                                  connection[1],
                                                  describe(connection[2])]];
    if (connection[2] == object)
      [lines addObject:[NSString stringWithFormat:@"from %@ %@\n",
                                                  connection[1],
                                                  describe(connection[0])]];
  }
  [lines sortUsingSelector:@selector(compare:)];
  return [lines componentsJoinedByString:@""];
}

static NSString *load(const char *path) {
  NSData *data = [NSData dataWithContentsOfFile:@(path)];
  NSNib *nib = [[NSNib alloc] initWithNibData:data bundle:nil];
  NSObject *owner = [NSObject new];
  NSArray *top = nil;
  connected = [NSMutableArray array];
  shown = [NSMutableArray array];
  places = [NSMapTable
      mapTableWithKeyOptions:NSPointerFunctionsStrongMemory |
                             NSPointerFunctionsObjectPointerPersonality
                valueOptions:NSPointerFunctionsStrongMemory];
  NSApp.mainMenu = nil;
  if (![nib instantiateWithOwner:owner topLevelObjects:&top])
    return nil;
  for (id object in top)
    layOut(object);

  // The top-level objects are ordered by their trees and connections, without
  // the places, which depend on the order. AppKit's order of them changes.
  NSArray *sorted = [top sortedArrayWithOptions:NSSortStable
                                usingComparator:^(id first, id second) {
                                  NSMutableString *a = [NSMutableString string];
                                  NSMutableString *b = [NSMutableString string];
                                  dump(first, 0, a);
                                  dump(second, 0, b);
                                  [a appendString:describeConnections(first)];
                                  [b appendString:describeConnections(second)];
                                  return [a compare:b];
                                }];
  place(owner, @"owner");
  place(NSApp, @"NSApp");
  for (NSUInteger i = 0; i < sorted.count; ++i)
    place(sorted[i], [NSString stringWithFormat:@"%lu", (unsigned long)i]);
  if (NSApp.mainMenu)
    place(NSApp.mainMenu, @"mainMenu");

  NSMutableString *result = [NSMutableString string];
  for (id object in sorted) {
    [result appendFormat:@"%@: ", describeReference(object)];
    dump(object, 0, result);
  }
  NSMutableArray *lines = [NSMutableArray array];
  for (NSArray *connection in connected)
    [lines addObject:[NSString stringWithFormat:@"connection %@.%@ = %@\n",
                                                describeReference(
                                                    connection[0]),
                                                connection[1],
                                                describeReference(
                                                    connection[2])]];
  for (id window in shown)
    [lines addObject:[NSString stringWithFormat:@"shown %@\n",
                                                describeReference(window)]];
  [lines sortUsingSelector:@selector(compare:)];
  [result appendString:[lines componentsJoinedByString:@""]];
  [result appendFormat:@"main menu %@\n", describe(NSApp.mainMenu)];
  return result;
}

// Whether two graphs are the same; notes in 'out' what differs.
static BOOL isSameGraph(NSString *apple, NSString *ours,
                        NSMutableString *out) {
  NSArray *a = [apple componentsSeparatedByString:@"\n"];
  NSArray *b = [ours componentsSeparatedByString:@"\n"];
  if (a.count != b.count)
    return NO;
  BOOL same = YES;
  for (NSUInteger i = 0; i < a.count; ++i)
    if (![a[i] isEqual:b[i]]) {
      [out appendFormat:@"Apple's: %@\nours:    %@\n", a[i], b[i]];
      same = NO;
    }
  return same;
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
    watchConnector("NSNibOutletConnector");
    watchConnector("NSNibControlConnector");
    method_setImplementation(
        class_getInstanceMethod([NSObject class],
                                @selector(setValue:forUndefinedKey:)),
        (IMP)setUndefinedKey);
    method_setImplementation(
        class_getInstanceMethod([NSObject class],
                                @selector(valueForUndefinedKey:)),
        (IMP)getUndefinedKey);
    NSString *reference = load(argv[1]);
    NSString *ours = load(argv[2]);
    printf("Apple's:\n%s\nours:\n%s\n",
           reference ? reference.UTF8String : "not loaded",
           ours ? ours.UTF8String : "not loaded");
    NSMutableString *notes = [NSMutableString string];
    BOOL same = reference && ours && isSameGraph(reference, ours, notes);
    fprintf(stderr, "%s", notes.UTF8String);
    return same ? 0 : 1;
  }
}

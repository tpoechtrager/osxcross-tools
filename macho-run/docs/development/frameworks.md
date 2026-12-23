# Objective-C and CoreFoundation

On `arm64`, `arm64e`, `arm64_32` and `x86_64`, `make rt` builds an Objective-C runtime into the runtime directory, and for macOS
also CoreFoundation.  
A program built with Apple's Clang and linked against the SDK's `libobjc` or
`CoreFoundation.framework` runs with them.  
[objc-basic.m](../../tests/selftest/objc-basic.m) and
[cf-basic.c](../../tests/selftest/cf-basic.c) print the same as on macOS 26.

The Objective-C runtime ([src/macho-runtime/objc/](../../src/macho-runtime/objc/)) is written for macho-run.  
It
reads the metadata that Clang emits for Apple's modern runtime (`__objc_classlist`, `__objc_catlist`,
`__objc_selrefs`, relative method lists) from each image that the loader maps.

- Classes, metaclasses, categories, protocols, `+load`, `+initialize`, `super`, `respondsToSelector:`,
  `+resolveInstanceMethod:`, `-forwardingTargetForSelector:`, `imp_implementationWithBlock` (512 at a time).
- ARC, `__weak`, `@autoreleasepool`, the hand-over of returned objects without the pool (as objc4 does it),
  properties, associated objects, `@synchronized`.
- Blocks are objects of the classes `__NSStackBlock__`, `__NSMallocBlock__` and `__NSGlobalBlock__`.
- Dispatch objects, `os_log` handles and the few XPC objects have the classes that they have on macOS
  (`OS_dispatch_queue_serial`, `OS_os_log`, ...).  
  `dispatch_retain`, `-retain`, ARC and `CFRetain` of [Foundation](#foundation)'s CoreFoundation share one reference count.  
  The classes are in `libsystem` ([include/emu-objc.h](../../src/macho-runtime/include/emu-objc.h)).
  `libobjc` fills them in when it is loaded, so a program without Objective-C does not need it.  
  The default CoreFoundation has no bridging: do not pass these objects to its functions.
- `@try`, `@catch`, `@finally` and `@throw` are C++ exceptions of `libc++abi.dylib`, as on Darwin, so they need
  `LIBCXX=1`.
- A handler of `objc_setForwardHandler` gets the messages that no method answers.
- Not there: `NSInvocation` forwarding (`-forwardInvocation:`), tagged pointers and the clearing of weak
  references to a block that has been freed.  
  Without a forward handler, an unknown selector ends the program with
  status 134 and objc4's message `unrecognized selector sent to instance ... (no message forward handler is
  installed)`.  
  On macOS, CoreFoundation raises an `NSInvalidArgumentException` instead, as does the
  `CoreFoundation` of [Foundation](#foundation).
- `class_setSuperclass` refuses a superclass with larger instances if the class or a subclass has instance
  variables or instances.

CoreFoundation is the one of [swift-corelibs-foundation](https://github.com/swiftlang/swift-corelibs-foundation)
6.4.4, which `make rt` fetches into `tmp/` with the headers of swift-foundation-icu.  
Its sources do not build for the other platforms of Darwin.  
It is built in Darwin's layout without Swift, so the constant strings of `CFSTR`
work, and without ICU: the functions that need ICU (localized comparison, calendars, time zone names, the
formatters) fail or return nothing.  
[swift-corelibs-foundation.patch](../../src/macho-runtime/corefoundation/swift-corelibs-foundation.patch) has the
changes to its sources.  
The run loop waits on the [Mach ports](system.md#mach-messages) of the runtime: timers, `CFRunLoopRunInMode` with a
timeout, `CFRunLoopStop`, `CFRunLoopPerformBlock` and the main queue of libdispatch work.  
`CFMachPort` and `CFMessagePort` exist only in the CoreFoundation of [Foundation](#foundation), because
swift-corelibs-foundation does not have their sources.  
Foundation (`NSString` and the other classes) is only there with `OPTLIBS=foundation`, which also replaces this
CoreFoundation.

## Foundation

`make rt OPTLIBS=foundation` builds `Foundation` and `CoreFoundation` from the sources of
[Darling](https://www.darlinghq.org/) into the `x86_64` and `arm64` macOS runtimes (not `arm64e`).  
This `CoreFoundation`
takes the place of the one above: it has the Objective-C bridging, so a `CFString` is an `NSString`,
and it is the older CF 1153.18 with additions (no `CFDateComponents`, `CFDateInterval` or
`CFRunArray`).  
`libobjc` stays the one of macho-run.  
`OPTLIBS=all` includes `foundation`; if the SDK lacks
headers that it needs, `all` skips it with a message and naming `foundation` is an error.

Works: `NSString`, `NSArray`, `NSDictionary`, `NSSet`, `NSNumber`, `NSData`, literals, fast
enumeration, `NSException`, `NSError`, `NSLog`, `NSFileManager`, `NSFileHandle`, JSON and property
lists, `NSInvocation` (calls), key-value coding and observing, timers and the run loop, `NSThread`,
`NSOperationQueue`, locks, notifications, `NSURL`, `NSScanner`, predicates, keyed archiving.  
[foundation-basic.m](../../tests/selftest/foundation-basic.m),
[foundation-more.m](../../tests/selftest/foundation-more.m) and
[foundation-limits.m](../../tests/selftest/foundation-limits.m) test these.  
Their expected output follows Apple's documentation and was not compared with a Mac.

`CFMachPort` and `CFMessagePort` work in the run loop and with a dispatch queue, `CFMessagePort` also between processes of the run.  
[cf-ports.c](../../tests/selftest/cf-ports.c) and [cf-ports-proc.c](../../tests/selftest/cf-ports-proc.c) test them. Their expected output is that of macOS 27.  
`NSPort`, `NSMachPort` and `NSPortMessage` work in the run loop ([foundation-ports.m](../../tests/selftest/foundation-ports.m)).

A `dispatch_data_t` is an `NSData`, as on macOS, but the private class `_NSDispatchData` between the two is missing.

Does not work:

- `NSMessagePort`, `NSSocketPort`, `NSPortNameServer` and `NSConnection`.
- As on macOS, a child of `fork` cannot use the run loop if the parent has used CoreFoundation. It has to `exec`.
- There is no ICU: `NSDateFormatter` and `NSNumberFormatter` raise an exception when they format or parse,
  `NSRegularExpression` returns `nil`, and there is no locale data, calendar other than the built-in Gregorian
  one or time zone name.
- `NSUserDefaults` does not keep values.
- Message forwarding through `NSInvocation` (`-forwardInvocation:`): an unknown selector raises
  `NSInvalidArgumentException`.
- Because the GPL files are left out: distributed objects, scripting (and `-className`), `CFPasteboard`,
  `CFFileDescriptor`, `NSISO8601DateFormatter`, `NSListFormatter`, and `NSDateInterval`, `NSMeasurement` and
  units, of which `Foundation` has no implementation.
- Also left out: XPC, `NSXMLParser` and the XML document classes, Bonjour, `NSURLConnection` and
  the other parts of CFNetwork, and the compression of `NSData`.
- `-description` of `NSData` and of containers does not print as on current macOS.
- A directory cannot be copied with `NSFileManager`, and a keyed archive of an `NSMutableString` cannot be read.
- Archives of text checking results have keys of their own, which macOS does not read.

GPL code: Darling also has files under the GPL, which is not compatible with the APSL of most of
CoreFoundation.  
The downloaded archives, which stay in `tmp/optlibs/`, contain them.  
The build unpacks an
archive there, copies into the build tree only the files without a GPL notice, and stops if a file that it
compiled depends on one with such a notice.  
The two exceptions are generated by Bison
(`NSPredicateParser.tab.c` and `.tab.h`), whose notice lifts the GPL for them.  
The headers that the sources
need in place of the GPL ones are in [optlibs/foundation/include/](../../src/macho-runtime/optlibs/foundation/include/).  
What the open SDK lacks is in [optlibs/foundation/open-sdk/](../../src/macho-runtime/optlibs/foundation/open-sdk/).  
The headers of the SDK are not checked (some of Security name the MPL, the GPL and the LGPL).

The build downloads the source archives into `tmp/optlibs/`, checks their SHA-256, applies the
patches in [optlibs/foundation/](../../src/macho-runtime/optlibs/foundation/) and writes the license texts
to `licenses/foundation/` in the runtime directory.  
Changes to a file have the license of that file.  
`Foundation` is under the LGPL-2.1 and `CoreFoundation` under the APSL 2.0, the MPL-2.0 and the
Apache License 2.0; some files of both name a copyright holder and no license, and are under the
license of their repository.  
Keep the license texts and name the sources when you pass a runtime on.

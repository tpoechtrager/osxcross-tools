# Objective-C and frameworks

The runtime contains an Objective-C runtime and, for macOS, CoreFoundation and Foundation.  
These are the only frameworks with real functionality. There is no AppKit or UIKit.

- [Objective-C runtime](#objective-c-runtime)
- [CoreFoundation](#corefoundation)
- [Foundation](#foundation)

## Objective-C runtime

The Objective-C runtime in [src/macho-runtime/objc](../../../src/macho-runtime/objc) was written for `macho-run`.  
It is built for arm64, arm64e, arm64_32 and x86_64, and reads the same class data as Apple's current runtime.  
Classes, categories, protocols, ARC, weak references, blocks and exceptions work.

- **Sending messages:** `objc-msg-*.S` contains `objc_msgSend` for each architecture.  
  It saves the arguments, asks `_mrun_objc_lookup` in `objc-runtime.c` for the method and jumps to it.
- **Exceptions:** these are C++ exceptions, as on macOS. They need `libc++abi`.  
  With `LIBCXX=0`, the runtime therefore only has a [stand-in](dylibs.md#always-built) for `libobjc`.
- **Locks:** the comments in `objc-runtime.c` describe their order.  
  `+load` runs code of the program, which may load more images or wait for other threads.

Queues of libdispatch and handles of `os_log` are Objective-C objects too, but they are created in the C library.  
The C library contains empty classes for them, and `libobjc` fills them in when it is loaded.  
C programs therefore do not need `libobjc` ([mrun-objc.h](../../../src/macho-runtime/include/mrun-objc.h)).

## CoreFoundation

There are two versions of CoreFoundation:

- **From the Swift project** (swift-corelibs-foundation), if the runtime has no Foundation.  
  This is the case with `CORE=1` and for arm64e. It has no bridging, so a `CFString` is not an `NSString`.
- **From Darling**, as part of Foundation. It has bridging.

Both are built without ICU, so everything that depends on the language of the user is missing or limited.

The run loop waits for [Mach messages](mach-messages.md), as on macOS.

The Swift version is built with a [patch](../../../src/macho-runtime/corefoundation/swift-corelibs-foundation.patch).

## Computers without a GPU

macOS runtimes have `OpenCL`, `Metal`, `MetalPerformanceShaders` and `MetalPerformanceShadersGraph`  
for programs that link them and can work without a GPU ([gpu](../../../src/macho-runtime/gpu)).  
Nothing is emulated:

- `clGetPlatformIDs` and `clGetDeviceIDs` report no platform and no device.  
  Every other function of OpenCL 1.2 fails with the error for an invalid handle.
- Metal has one device, named `macho-run (no GPU)`. Every Apple silicon Mac has a GPU, and programs for it  
  do not check for `nil`. `x86_64` programs get the same device.
- The device supports no family or feature, and everything that would create a queue, a buffer, a library  
  or another object returns `nil`. Methods with an `NSError` set it, completion handlers get it.
- With `MACHO_RUN_GPU=0` in the environment of the program there is no device: `MTLCreateSystemDefaultDevice`  
  returns `nil`, and `MTLCopyAllDevices` an empty array. With `--clean-env`, pass it with `--env`.
- `MPSSupportsMTLDevice` returns `NO`.
- A few descriptor, matrix and graph classes exist without methods.  
  Sending them a message of their framework raises an exception.

A program can take the device for a GPU without checking what it supports. It then fails when it uses it,  
for example at a `nil` command queue. `MACHO_RUN_GPU=0` helps programs that can work without a device.

Other functions and classes of these frameworks are missing, and so are the Apple and OpenGL extensions of OpenCL.

## Foundation

Foundation comes from [Darling](https://www.darlinghq.org/) and is built for macOS on x86_64 and arm64.  
It is one of the [optional libraries](dylibs.md#optional-libraries).

These parts work:

- strings, numbers, data, collections and fast enumeration
- files, URLs, JSON and property lists
- key-value coding and observing, notifications, predicates and keyed archives
- threads, operation queues, timers and the run loop
- Mach ports (`NSMachPort`)

These parts do not work or are missing:

- `NSDateFormatter` and `NSNumberFormatter` raise an exception, because they need ICU.  
  For the same reason, `NSRegularExpression` returns `nil`.
- `-forwardInvocation:` is not called. An unknown message raises an exception.
- `NSUserDefaults` does not save anything.
- `NSFileManager` cannot copy directories.
- A keyed archive with an `NSMutableString` cannot be read.
- `-description` of `NSData`, arrays and dictionaries prints another format than current macOS versions.
- `NSURLConnection` only loads synchronously, see below.  
  `NSURLSession`, `NSXMLParser`, XPC, Bonjour, `NSMessagePort` and `NSSocketPort` are missing.
- `NSDateInterval`, `NSMeasurement`, `NSISO8601DateFormatter`, `NSListFormatter`, distributed objects  
  and scripting are missing, because Darling only has them under the GPL or not at all.

### Loading URLs

Darling takes the loading of URLs from CFNetwork, which there is not.  
[url-loading.m](../../../src/macho-runtime/optlibs/foundation/url-loading.m) has `NSURLRequest`,  
`NSHTTPURLResponse` and `+[NSURLConnection sendSynchronousRequest:returningResponse:error:]`  
for `http` and `https`, with the `libcurl` of the runtime.  
Certificates are checked [as curl does](dylibs.md#certificates-for-curl).  
`timeoutInterval` is the longest time without any data sent or received.

Redirects, header fields and time limits behave as on macOS 27:

- Up to 20 redirects are followed. A 303, and a 301 or 302 that answers a `POST`, are followed with `GET`  
  and without the body. Every redirect drops `Authorization` and `Proxy-Authorization`. `Cookie`, `Host`  
  and other fields go along, also to another server.
- `setAllHTTPHeaderFields:` adds to the fields. A value with a line break is ignored.
- A field is sent in Latin-1, up to its first character outside of it.

`macho-run` differs where macOS would send a broken request. A field with a line break or a NUL, and  
`Content-Length` and `Transfer-Encoding` of a program, are not sent. A method with a line break fails the  
request. Permanent redirects are not cached.

There is no loading with a delegate or a block, no cache, no cookies, no authentication and no body from a stream.  
The system proxy and the proxy variables of the environment are not used.  
`libcurl` sends other header fields by itself than CFNetwork, for example no `User-Agent`.

### Licenses

Foundation is under the LGPL 2.1, and most of CoreFoundation under the APSL 2.0.  
Darling also contains files under the GPL, which cannot be combined with the APSL.

The build therefore only copies files without a GPL notice.  
It stops if a file that it has compiled includes one with such a notice.  
The [replacements](../../../src/macho-runtime/optlibs/foundation/include) for the missing headers were written for `macho-run`.

The parser for predicates is the only exception. Bison generated it, and its notice allows this use.

Do not add files from Darling without checking their license.  
The license texts are in `licenses/foundation/` in the directory of the runtime.  
Keep them and name the sources when you pass on a runtime.

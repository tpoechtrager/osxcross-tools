# Test framework

The test framework of codesign and xcodebuild: self-registering tests, checks that print both  
values, helpers for files and the environment, and a runner that runs each test in a process of its  
own, in parallel.

It is a copy of the framework of the OSXCross compiler wrapper (`wrapper/unit-tests/framework/` in  
OSXCross 70e0f27d) without its driver harness. It knows nothing of the tools; their own helpers are  
in `<tool>/tests/harness/`. The tools include it as `"test-framework/test.h"` and build it into  
their test programs (`<tool>/tests/Makefile`).

`make check` here builds and runs the tests of the framework itself (`tests/framework.cpp`).

## License

GPL-2.0-only, with an exception that allows linking with OpenSSL and LibreSSL; see  
[COPYING](COPYING). It is only linked into the test programs, not into the tools.

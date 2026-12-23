# Test framework

The C++ test runner runs each test in a separate process and supports parallel execution.  
It comes from the OSXCross wrapper tests at `70e0f27d`, without the driver harness.

## Contents

- [Writing a test](#writing-a-test)
- [Running the tests](#running-the-tests)
- [License](#license)

## Writing a test

Include [test.h](test.h) in a test source.  
`TEST` registers the case automatically.  
If `CHECK_EQ` fails, the runner prints both values.

```cpp
#include "test-framework/test.h"

TEST("quote escapes a newline") {
  CHECK_EQ(ut::quote("a\nb"), "\"a\\nb\"");
}
```

Keep tool-specific helpers in `<tool>/tests/harness/`.  
See the [codesign test Makefile](../codesign/tests/Makefile) for how to link the runner.

## Running the tests

From the repository root, run `make -C test-framework check` to test the framework itself.  
Use `make -C codesign check` or `make -C xc-project-build check` to run a tool's suite.

## License

GPL-2.0-only with an exception for linking with OpenSSL and LibreSSL.  
See [COPYING](COPYING).

// A client that includes the configuring header under #pragma GCC visibility
// push(hidden), as a library that hides what it includes does. Its reference
// to sample_abi_breaking_checks_on, which ResultHeaderMaker defines, still
// links: Result.h declares the symbol with default visibility, as the
// definition. A hidden declaration does not link to a symbol of another
// library. The C library's stderr, fprintf and abort, which the abort path of
// *R uses, link too: Result.h is the first to include them here, and does so
// with default visibility. A system header included first under the same
// push, such as <string>, would hide them; the GCC manual advises against
// that (Code Gen Options, -fvisibility). The value comes from argc, so that
// the abort path is there at every optimization level. Exits 0 if it links
// and runs.
#pragma GCC visibility push(hidden)
#include "SampleErrors.h"
#pragma GCC visibility pop

int main(int argc, char**) {
  sample::Result<int> R = argc;
  return R.ok() && *R == argc ? 0 : 1;
}

// A shared library of the configuration mismatch built with the checks,
// which ModeLoad.cpp loads next to ModeLib.cpp (without): it references
// mismatch_abi_breaking_checks_on, so it does not load.

#define MISMATCH_CHECKS 1
#include "ModeMismatch.h"

extern "C" __attribute__((visibility("default"))) int
mismatch_plugin_half(int I) {
  mismatch::Result<int> R = mismatch::half(I);
  return R ? *R : -1;
}

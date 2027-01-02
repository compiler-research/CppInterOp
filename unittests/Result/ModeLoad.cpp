// Loads ModePlugin (checks on) into a program linked with ModeLib (checks
// off): dlopen() fails, for the guard symbol. Exits 0 if so.

#define MISMATCH_CHECKS 0
#include "ModeMismatch.h"

#include <dlfcn.h>

#include <cstdio>
#include <cstring>

int main(int Argc, char** Argv) {
  if (Argc != 2)
    return 2;
  // The program uses the library, so that it is loaded.
  if (!mismatch::half(2))
    return 3;
  void* H = dlopen(Argv[1], RTLD_NOW | RTLD_LOCAL);
  if (H) {
    std::fputs("loaded a library of the other check mode\n", stderr);
    return 1;
  }
  const char* Why = dlerror();
  std::fputs(Why ? Why : "", stderr);
  std::fputc('\n', stderr);
  return Why && std::strstr(Why, "mismatch_abi_breaking_checks_on") ? 0 : 1;
}

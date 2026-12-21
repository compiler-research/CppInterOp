// Ignoring a Result<T>, a nodiscard type, must not compile with -Werror in
// C++17. Built with IGNORE=0 (uses it, must compile) and IGNORE=1 (drops it).

#include "SampleErrors.h"

#include <cstdint>
#include <string>

enum class Lookup : uint8_t { NotFound = 1 };
std::string describe(Lookup);
struct Errors {
  using Kinds = sample_result::Kinds<Lookup>;
};
sample_result::Result<int, sample_result::Reason<Errors>> get_result();

int use();
int use() {
#if IGNORE == 1
  get_result();
#else
  get_result().ignore();
#endif
  return 0;
}

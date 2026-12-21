// A library for DispatchTest that offers a dispatch table and defines
// FAKE_MODE_SYMBOL, the guard symbol of the check mode that this client's
// headers do not have.

#ifdef _WIN32
#define FAKE_API __declspec(dllexport)
#else
#define FAKE_API __attribute__((visibility("default")))
#endif

namespace {
void Fake() {}
} // namespace

using FnPtrTy = void (*)();

extern "C" {
FAKE_API FnPtrTy CppGetProcAddress(const char* /*Name*/) { return &Fake; }
FAKE_API extern const int FAKE_MODE_SYMBOL;
const int FAKE_MODE_SYMBOL = 1;
}

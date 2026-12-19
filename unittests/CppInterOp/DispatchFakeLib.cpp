// A library whose dispatch table has another ABI version than this client's,
// for DispatchTest.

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
FAKE_API unsigned CppGetDispatchABIVersion() { return 99; }
FAKE_API FnPtrTy CppGetProcAddress(const char* /*Name*/) { return &Fake; }
}

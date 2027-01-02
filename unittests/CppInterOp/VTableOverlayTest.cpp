#include "CppInterOp/CppInterOp.h"
#include "CppInterOp/CppInterOpTypes.h"

#include "BenchSupport.h"
#include "Utils.h"
#include "gtest/gtest.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

// Parallel test-TU definitions of A / B used by the OverlayThroughHierarchy
// test. Layout and ABI come from the host compiler here; the same struct
// shape is declared at interpreter level inside the test so reflection
// computes matching vtable slot indices. Virtual destructors keep the
// vtable layout in line with the other tests here (Itanium D1/D0 pair
// before user virtuals; MSVC single deleting-dtor).
struct A {
  int m_x;
  A(int x) : m_x(x) {}
  virtual ~A() {}
  virtual int method() { return m_x; }
};

struct B : A {
  double m_d;
  B(int x, double d) : A(x), m_d(d) {}
  int method() override { return static_cast<int>(m_d); }
};

// Replacement functions installed into vtable slots. Non-static on purpose
// (vtable slots take __thiscall on 32-bit MSVC); the casts alias the real
// object's layout through an unrelated `this` -- the point of the test.
// NOLINTBEGIN(readability-convert-member-functions-to-static, cppcoreguidelines-pro-type-reinterpret-cast)
struct Repl {
  int negate(int x) { return -x; }
  int twice(int x) { return x * 2; }
  // Reads the object via `this`: layout is { vptr, int value } on every
  // ABI we target, so the data member sits at sizeof(void*).
  int read_value(int x) {
    return *reinterpret_cast<int*>(reinterpret_cast<char*>(this) +
                                   sizeof(void*)) +
           x;
  }
  // Adds the int that the overlay's extra prefix slot 0 points to.
  int add_extra_slot(int x) {
    return *static_cast<int*>(Cpp::VTableOverlayExtraSlot(this, 0)) + x;
  }
  int foo() { return reinterpret_cast<A*>(this)->m_x + 10; }
  int bar() {
    B* b = reinterpret_cast<B*>(this);
    return static_cast<int>(b->m_x + b->m_d);
  }
};
// NOLINTEND(readability-convert-member-functions-to-static, cppcoreguidelines-pro-type-reinterpret-cast)

template <class MFP> void* MethodAddr(MFP mfp) {
  static_assert(sizeof(MFP) >= sizeof(void*), "unexpected MFP layout");
  void* addr;
  std::memcpy(static_cast<void*>(&addr), &mfp, sizeof(addr));
  return addr;
}

#if defined(_MSC_VER) && defined(_M_IX86)
#  define CPPINTEROP_VTABLE_SLOT_CC __thiscall
#else
#  define CPPINTEROP_VTABLE_SLOT_CC
#endif

int call_slot_no_arg(void* inst, int slot) {
  void** vptr = *reinterpret_cast<void***>(inst);
  return TestUtils::BitCastFn<int (CPPINTEROP_VTABLE_SLOT_CC *)(void*)>(
      vptr[slot])(inst);
}

// OverlayB declared through the interpreter so the overlay runs against
// a reflected, JIT-constructed object -- the language-binding setting.
// Itanium has a destructor pair (D1/D0) before the user virtuals; MSVC
// has a single deleting-dtor slot, so the user-virtual indices differ.
Cpp::DeclRef DeclareBase() {
  // -include new: Construct's wrapper uses placement new, so every
  // interpreter compilation must see <new>.
  VALUE_OF(Cpp::CreateInterpreter({"-include", "new"}));
  EXPECT_TRUE(Cpp::Declare("struct OverlayB {"
                           "  virtual ~OverlayB() {}"
                           "  virtual int alpha(int x) { return x + 10; }"
                           "  virtual int beta(int x) { return x + 20; }"
                           "};")
                  .ok());
  return VALUE_OF(Cpp::GetNamed("OverlayB"));
}

using TestUtils::FindMethod;

// Dispatch through the installed vtable slot. Calling beta() directly in
// this TU would let the compiler devirtualize and bypass the overlay;
// reading the slot tests what the overlay actually installs.
int call_slot(void* inst, int slot, int arg) {
  void** vptr = *reinterpret_cast<void***>(inst);
  return TestUtils::BitCastFn<int (CPPINTEROP_VTABLE_SLOT_CC *)(void*, int)>(
      vptr[slot])(inst, arg);
}

#ifdef _WIN32
constexpr int kAlpha = 1;
constexpr int kBeta = 2;
#else
constexpr int kAlpha = 2;
constexpr int kBeta = 3;
#endif

} // namespace

TEST(VTableOverlay, ReplacesSlotPreservingOthers) {
  auto B = DeclareBase();
  void* inst = VALUE_OF(Cpp::Construct(B)).data;
  ASSERT_NE(inst, nullptr);
  auto ov = VALUE_OF(Cpp::MakeUniqueVTableOverlay(
      inst, B, {{FindMethod(B, "beta"), MethodAddr(&Repl::negate)}}));
  ASSERT_TRUE(ov);
  EXPECT_EQ(call_slot(inst, kBeta, 5), -5);  // overlaid
  EXPECT_EQ(call_slot(inst, kAlpha, 5), 15); // preserved: alpha -> x+10
  ov.reset(); // restore the vptr before freeing the object
  EXPECT_TRUE(Cpp::Destruct(inst, B).ok());
}

TEST(VTableOverlay, PreservesPrefixAndUnrelatedSlots) {
  auto B = DeclareBase();
  void* inst = VALUE_OF(Cpp::Construct(B)).data;
  ASSERT_NE(inst, nullptr);
  void** aot = *reinterpret_cast<void***>(inst);
  // Prefix slot(s) immediately before the address point: Itanium has
  // offset-to-top at [-2] and type_info at [-1]; MSVC has just the
  // complete-object-locator at [-1].
  void* prefix_m1 = aot[-1];
#ifndef _WIN32
  void* prefix_m2 = aot[-2];
#endif
  void* alpha_slot = aot[kAlpha];
  auto ov = VALUE_OF(Cpp::MakeUniqueVTableOverlay(
      inst, B, {{FindMethod(B, "beta"), MethodAddr(&Repl::negate)}}));
  ASSERT_TRUE(ov);
  void** now = *reinterpret_cast<void***>(inst);
  EXPECT_EQ(now[-1], prefix_m1);
#ifndef _WIN32
  EXPECT_EQ(now[-2], prefix_m2);
#endif
  EXPECT_EQ(now[kAlpha], alpha_slot); // unrelated slot copied verbatim
  // The replacement itself, not a trampoline: a call through the slot
  // costs what a call of an override does.
  EXPECT_EQ(now[kBeta], MethodAddr(&Repl::negate));
  ov.reset();
  EXPECT_TRUE(Cpp::Destruct(inst, B).ok());
}

MEASURED_TEST(VTableOverlay, RestoresOnDestroy) {
  auto B = DeclareBase();
  void* inst = VALUE_OF(Cpp::Construct(B)).data;
  ASSERT_NE(inst, nullptr);
  void* aot = *reinterpret_cast<void**>(inst);
  {
    auto ov = VALUE_OF(Cpp::MakeUniqueVTableOverlay(
        inst, B, {{FindMethod(B, "beta"), MethodAddr(&Repl::negate)}}));
    ASSERT_TRUE(ov);
    EXPECT_NE(*reinterpret_cast<void**>(inst), aot);
  }
  EXPECT_EQ(*reinterpret_cast<void**>(inst), aot);
  EXPECT_EQ(call_slot(inst, kBeta, 5), 25); // original beta restored: x+20
  Cpp::ConstFuncRef beta = FindMethod(B, "beta");
  void* fn = MethodAddr(&Repl::negate);
  CPPINTEROP_MEASURE_SCENARIO(Generation,
                              "MakeVTableOverlay+DestroyVTableOverlay", 200) {
    Cpp::DestroyVTableOverlay(
        Cpp::MakeVTableOverlay(inst, B, &beta, &fn, 1).value_or(nullptr));
  }
  EXPECT_EQ(*static_cast<void**>(inst), aot);
  Cpp::VTableOverlay* OV = nullptr;
  CPPINTEROP_MEASURE(MakeVTableOverlay, "MakeVTableOverlay", 100) {
    auto R = Cpp::MakeVTableOverlay(inst, B, &beta, &fn, 1);
    bench::got(R.ok());
    measured.pause();
    Cpp::DestroyVTableOverlay(R.value_or(nullptr));
    measured.resume();
  }
  EXPECT_TRUE(bench::gotSet());
  CPPINTEROP_MEASURE(DestroyVTableOverlay, "DestroyVTableOverlay", 100) {
    measured.pause();
    OV = Cpp::MakeVTableOverlay(inst, B, &beta, &fn, 1).value_or(nullptr);
    measured.resume();
    Cpp::DestroyVTableOverlay(OV);
  }
  EXPECT_EQ(*static_cast<void**>(inst), aot);
  MEASURE(DestroyVTableOverlay, "E DestroyVTableOverlay(null)")(nullptr);
  EXPECT_EQ(*static_cast<void**>(inst), aot);
  EXPECT_TRUE(Cpp::Destruct(inst, B)
                  .ok()); // overlay already released by the inner scope
}

TEST(VTableOverlay, ReplacesMultipleSlots) {
  auto B = DeclareBase();
  void* inst = VALUE_OF(Cpp::Construct(B)).data;
  ASSERT_NE(inst, nullptr);
  auto ov = VALUE_OF(Cpp::MakeUniqueVTableOverlay(
      inst, B,
      {{FindMethod(B, "alpha"), MethodAddr(&Repl::negate)},
       {FindMethod(B, "beta"), MethodAddr(&Repl::twice)}}));
  ASSERT_TRUE(ov);
  EXPECT_EQ(call_slot(inst, kAlpha, 5), -5);
  EXPECT_EQ(call_slot(inst, kBeta, 5), 10);
  ov.reset();
  EXPECT_TRUE(Cpp::Destruct(inst, B).ok());
}

MEASURED_TEST(VTableOverlay, RejectsInvalidInput) {
  auto B = DeclareBase();
  void* inst = VALUE_OF(Cpp::Construct(B)).data;
  ASSERT_NE(inst, nullptr);
  Cpp::ConstFuncRef beta = FindMethod(B, "beta");
  Cpp::ConstFuncRef none = nullptr;
  void* fn = MethodAddr(&Repl::negate);

  const auto Invalid = Cpp::UsageError::InvalidArgument;
  EXPECT_TRUE(MEASURE(MakeVTableOverlay,
                      "E MakeVTableOverlay(null)")(nullptr, B, &beta, &fn, 1)
                  .reason() == Invalid);
  EXPECT_TRUE(Cpp::MakeVTableOverlay(inst, nullptr, &beta, &fn, 1).reason() ==
              Invalid);
  EXPECT_TRUE(Cpp::MakeVTableOverlay(inst, B, &none, &fn, 1).reason() ==
              Invalid);
  EXPECT_TRUE(Cpp::MakeVTableOverlay(inst, B, nullptr, &fn, 1).reason() ==
              Invalid);
  EXPECT_TRUE(Cpp::MakeVTableOverlay(inst, B, &beta, nullptr, 1).reason() ==
              Invalid);
  void* no_fn = nullptr;
  EXPECT_TRUE(Cpp::MakeVTableOverlay(inst, B, &beta, &no_fn, 1).reason() ==
              Invalid); // overlay_fns[0]
  // A class that is only declared has no vtable to tell the slots of.
  ASSERT_TRUE(Cpp::Declare("struct OvDeclared;").ok());
  EXPECT_TRUE(Cpp::MakeVTableOverlay(
                  inst, VALUE_OF(Cpp::GetNamed("OvDeclared")), &beta, &fn, 1)
                  .reason() == Cpp::UsageError::Incomplete);
#ifndef _WIN32
  // Without a virtual destructor, the vtable of Itanium has fewer slots than
  // the overlay takes, also without on_destroy (kMinVTableMethodSlots).
  ASSERT_TRUE(
      Cpp::Declare("struct OvOneSlot { virtual int f(int x) { return x; } };")
          .ok());
  Cpp::DeclRef One = VALUE_OF(Cpp::GetNamed("OvOneSlot"));
  void* one = VALUE_OF(Cpp::Construct(One)).data;
  Cpp::ConstFuncRef f = FindMethod(One, "f");
  EXPECT_TRUE(Cpp::MakeVTableOverlay(one, One, &f, &fn, 1).reason() ==
              Cpp::UsageError::Unsupported);
  EXPECT_TRUE(Cpp::Destruct(one, One).ok());
#endif
  EXPECT_TRUE(Cpp::Destruct(inst, B).ok());
}

// Only a slot of the vtable that the vptr of the instance points to can be
// overlaid, that of a method of base or of a primary base: not the
// destructor, nor an override in a class derived from base. A class with a
// base behind another vptr is refused whole.
TEST(VTableOverlay, RejectsMethodsOutsideThePrimaryVTable) {
  auto B = DeclareBase();
  ASSERT_TRUE(Cpp::Declare("struct OvA1 { virtual ~OvA1() {}"
                           "  virtual int f(int x) { return x; } };"
                           "struct OvA2 { virtual ~OvA2() {}"
                           "  virtual int g(int x) { return x; } };"
                           "struct OvB : OvA1, OvA2 {}; struct OvD : OvB {};"
                           "struct OvDerived : OverlayB {"
                           "  int beta(int x) override { return x; } };")
                  .ok());
  const auto Invalid = Cpp::UsageError::InvalidArgument;
  void* fn = MethodAddr(&Repl::negate);
  Cpp::DeclRef D = VALUE_OF(Cpp::GetNamed("OvD"));
  void* d = VALUE_OF(Cpp::Construct(D)).data;
  ASSERT_NE(d, nullptr);
  Cpp::ConstFuncRef g = FindMethod(VALUE_OF(Cpp::GetNamed("OvA2")), "g");
  ASSERT_TRUE(g);
  EXPECT_TRUE(Cpp::MakeVTableOverlay(d, D, &g, &fn, 1).reason() ==
              Cpp::UsageError::Unsupported);
  Cpp::ConstFuncRef f = FindMethod(VALUE_OF(Cpp::GetNamed("OvA1")), "f");
  ASSERT_TRUE(f);
  EXPECT_TRUE(Cpp::MakeVTableOverlay(d, D, &f, &fn, 1).reason() ==
              Cpp::UsageError::Unsupported);
  EXPECT_TRUE(Cpp::Destruct(d, D).ok());

  void* b = VALUE_OF(Cpp::Construct(B)).data;
  ASSERT_NE(b, nullptr);
  Cpp::ConstFuncRef dtor = VALUE_OF(Cpp::GetDestructor(B));
  ASSERT_TRUE(dtor);
  EXPECT_TRUE(Cpp::MakeVTableOverlay(b, B, &dtor, &fn, 1).reason() == Invalid);
  Cpp::ConstFuncRef over =
      FindMethod(VALUE_OF(Cpp::GetNamed("OvDerived")), "beta");
  ASSERT_TRUE(over);
  EXPECT_TRUE(Cpp::MakeVTableOverlay(b, B, &over, &fn, 1).reason() == Invalid);
  EXPECT_TRUE(Cpp::Destruct(b, B).ok());
}

// A method that only a primary base declares has its slot in the vtable of
// the class, and is overlaid through the class.
TEST(VTableOverlay, MethodOfAPrimaryBase) {
  auto B = DeclareBase();
  ASSERT_TRUE(Cpp::Declare("struct OvPrimary : OverlayB {};").ok());
  Cpp::DeclRef P = VALUE_OF(Cpp::GetNamed("OvPrimary"));
  void* p = VALUE_OF(Cpp::Construct(P)).data;
  ASSERT_NE(p, nullptr);
  Cpp::ConstFuncRef beta = FindMethod(B, "beta");
  ASSERT_TRUE(beta);
  auto ov = VALUE_OF(
      Cpp::MakeUniqueVTableOverlay(p, P, {{beta, MethodAddr(&Repl::negate)}}));
  ASSERT_TRUE(ov);
  EXPECT_EQ(call_slot(p, kBeta, 5), -5);
  EXPECT_EQ(call_slot(p, kAlpha, 5), 15);
  ov.reset(); // restore the vptr before freeing the object
  EXPECT_TRUE(Cpp::Destruct(p, P).ok());
}

// A covariant override whose return type needs an adjustment has a slot of
// its own, after those of the primary base, in the Itanium ABI (2.5.2) and
// in the Microsoft one (VFTableBuilder::AddMethods); the slot of the method
// that it overrides calls it through a thunk. Calls through the class reach
// the first slot and calls through the base the second, and an overlay of
// either would leave the other alone: both methods are refused. Whether
// MakeVTableOverlay refuses each of them, as Unsupported, in the active
// interpreter. The object is read only if a method is not refused; its
// vtable is then large enough for the copy.
static bool RefusesCovariantOverrideAndItsBase() {
  if (!Cpp::Declare("struct OvR1 { virtual ~OvR1() {} int a = 0; };"
                    "struct OvR2 { virtual ~OvR2() {} int b = 0; };"
                    "struct OvRet : OvR1, OvR2 {};"
                    "struct OvCovBase { virtual ~OvCovBase() {}"
                    "  virtual OvR2* get() { return nullptr; }"
                    "  virtual int other(int x) { return x; } };"
                    "struct OvCov : OvCovBase {"
                    "  OvRet* get() override { return nullptr; } };")
           .ok())
    return false;
  Cpp::DeclRef D = Cpp::GetNamed("OvCov").value_or(nullptr);
  Cpp::DeclRef Base = Cpp::GetNamed("OvCovBase").value_or(nullptr);
  if (!D || !Base)
    return false;
  static void* VTable[16] = {};
  void* Obj[4] = {&VTable[4], nullptr, nullptr, nullptr};
  auto Refused = [&](Cpp::ConstFuncRef M) {
    return M && Cpp::MakeUniqueVTableOverlay(Obj, D,
                                             {{M, MethodAddr(&Repl::negate)}})
                        .reason() == Cpp::UsageError::Unsupported;
  };
  // A control: a method of the class that is no covariant override is
  // overlaid, so the refusals do not come from a check that refuses the class.
  Cpp::ConstFuncRef Other = FindMethod(Base, "other");
  if (!Other || !Cpp::MakeUniqueVTableOverlay(
                     Obj, D, {{Other, MethodAddr(&Repl::negate)}})
                     .ok())
    return false;
  return Refused(FindMethod(D, "get")) && Refused(FindMethod(Base, "get"));
}

TEST(VTableOverlay, CovariantOverrideWithASlotOfItsOwn) {
  DeclareBase();
  EXPECT_TRUE(RefusesCovariantOverrideAndItsBase());
}

// The same in the Microsoft ABI on any host: the layout is Clang's, and no
// code of the test runs. The interpreter is never deleted, as tearing down a
// JIT for that target can crash on a host of another object format, so the
// check runs in a child process that exits without it.
TEST(VTableOverlay, CovariantOverrideWithASlotOfItsOwnInTheMicrosoftABI) {
#ifdef _WIN32
  GTEST_SKIP() << "the host ABI, checked by CovariantOverrideWithASlotOfItsOwn";
#elif defined(CPPINTEROP_USE_CLING) || !GTEST_HAS_DEATH_TEST
  GTEST_SKIP() << "needs clang-repl for another target and a death test";
#elif !defined(__x86_64__) && !defined(__aarch64__)
  GTEST_SKIP() << "no Windows target for this host architecture";
#else
#ifdef __x86_64__
  const char* Target = "--target=x86_64-pc-windows-msvc";
#else
  const char* Target = "--target=aarch64-pc-windows-msvc";
#endif
  ::testing::FLAGS_gtest_death_test_style = "threadsafe";
  // A long of 4 bytes says that the target is the one asked for.
  EXPECT_EXIT(
      {
        bool Refused =
            Cpp::CreateInterpreter({Target}).ok() &&
            Cpp::GetSizeOfType(Cpp::GetType("long").value_or(nullptr))
                    .value_or(0) == 4 &&
            RefusesCovariantOverrideAndItsBase();
        std::_Exit(Refused ? 0 : 1);
      },
      ::testing::ExitedWithCode(0), "");
#endif
}

// An override in base of a method of a base behind another vptr is a method of
// base: in the Itanium ABI it has a slot of its own in the vtable of base
// (2.5.2), after those of the primary base, but the other vtable reaches the
// override through a thunk, which an overlay of the first would leave alone.
// The class has a second vptr, and is refused.
TEST(VTableOverlay, OverrideOfAMethodBehindAnotherVPtr) {
  DeclareBase();
  ASSERT_TRUE(Cpp::Declare("struct OvS1 { virtual ~OvS1() {}"
                           "  virtual int f(int x) { return x; } };"
                           "struct OvS2 { virtual ~OvS2() {}"
                           "  virtual int g(int x) { return x; } };"
                           "struct OvMid : OvS1, OvS2 {};"
                           "struct OvOver : OvMid {"
                           "  int g(int x) override { return x + 1; } };")
                  .ok());
  Cpp::DeclRef D = VALUE_OF(Cpp::GetNamed("OvOver"));
  void* d = VALUE_OF(Cpp::Construct(D)).data;
  ASSERT_NE(d, nullptr);
  Cpp::ConstFuncRef g = FindMethod(D, "g");
  ASSERT_TRUE(g);
  // OvS2's subobject has a vptr of its own, which the overlay does not
  // replace: a call through an OvS2* would still reach OvOver::g. Refused in
  // either ABI, though D has one polymorphic direct base.
  EXPECT_TRUE(
      Cpp::MakeUniqueVTableOverlay(d, D, {{g, MethodAddr(&Repl::negate)}})
          .reason() == Cpp::UsageError::Unsupported);
  EXPECT_TRUE(Cpp::Destruct(d, D).ok());
}

// A method that a using-declaration brings into the class has the slot of the
// method it names.
TEST(VTableOverlay, UsingDeclarationOfAMethod) {
  DeclareBase();
  ASSERT_TRUE(
      Cpp::Declare("struct OvUsing : OverlayB { using OverlayB::beta; };")
          .ok());
  Cpp::DeclRef U = VALUE_OF(Cpp::GetNamed("OvUsing"));
  void* u = VALUE_OF(Cpp::Construct(U)).data;
  ASSERT_NE(u, nullptr);
  Cpp::ConstFuncRef beta = FindMethod(U, "beta");
  ASSERT_TRUE(beta);
  auto ov = VALUE_OF(
      Cpp::MakeUniqueVTableOverlay(u, U, {{beta, MethodAddr(&Repl::negate)}}));
  ASSERT_TRUE(ov);
  EXPECT_EQ(call_slot(u, kBeta, 5), -5);
  ov.reset();
  EXPECT_TRUE(Cpp::Destruct(u, U).ok());
}

// Sibling instance of the same type is unaffected when another instance is
// overlaid -- proves per-instance scope of the vptr swap (not per-class).
TEST(VTableOverlay, OverlayIsPerInstance) {
  auto B = DeclareBase();
  void* a = VALUE_OF(Cpp::Construct(B)).data;
  void* b = VALUE_OF(Cpp::Construct(B)).data;
  ASSERT_NE(a, nullptr);
  ASSERT_NE(b, nullptr);
  void* b_vptr_before = *reinterpret_cast<void**>(b);

  auto ov = VALUE_OF(Cpp::MakeUniqueVTableOverlay(
      a, B, {{FindMethod(B, "beta"), MethodAddr(&Repl::negate)}}));
  ASSERT_TRUE(ov);

  EXPECT_NE(*reinterpret_cast<void**>(a), b_vptr_before); // a swapped
  EXPECT_EQ(*reinterpret_cast<void**>(b), b_vptr_before); // b untouched
  EXPECT_EQ(call_slot(a, kBeta, 5), -5);  // overlay on a
  EXPECT_EQ(call_slot(b, kBeta, 5), 25);  // original on b

  ov.reset();
  EXPECT_TRUE(Cpp::Destruct(a, B).ok());
  EXPECT_TRUE(Cpp::Destruct(b, B).ok());
}

// Thunks receive the unmodified `this` pointer of the overlaid instance, so
// they can read the object's data members directly. Layout assumed by the
// test: [ vptr ][ int value ] (true on every ABI we build for).
TEST(VTableOverlay, ThunkReadsThisAndDataMember) {
  ASSERT_TRUE(Cpp::CreateInterpreter({"-include", "new"}).ok());
  ASSERT_TRUE(Cpp::Declare("struct OverlayWithData {"
                           "  int value;"
                           "  OverlayWithData() : value(100) {}"
                           "  virtual ~OverlayWithData() {}"
                           "  virtual int frob(int x) { return x; }"
                           "};")
                  .ok());
  auto T = VALUE_OF(Cpp::GetNamed("OverlayWithData"));
  ASSERT_NE(T, nullptr);
  void* inst = VALUE_OF(Cpp::Construct(T)).data;
  ASSERT_NE(inst, nullptr);

  auto ov = VALUE_OF(Cpp::MakeUniqueVTableOverlay(
      inst, T, {{FindMethod(T, "frob"), MethodAddr(&Repl::read_value)}}));
  ASSERT_TRUE(ov);

  // First user virtual lives at kAlpha (Itanium D1/D0 prefix; MSVC single
  // deleting-dtor) -- the same layout the existing tests use.
  EXPECT_EQ(call_slot(inst, kAlpha, 5), 105); // value(=100) + x(=5)
  ov.reset();
  EXPECT_TRUE(Cpp::Destruct(inst, T).ok());
}

// Derived class with an override has the same single-vtable layout as the
// base; overlay still finds and replaces the (overridden) slot.
TEST(VTableOverlay, DerivedClassWithOverride) {
  ASSERT_TRUE(Cpp::CreateInterpreter({"-include", "new"}).ok());
  ASSERT_TRUE(Cpp::Declare("struct DvBase {"
                           "  virtual ~DvBase() {}"
                           "  virtual int frob(int x) { return x + 1; }"
                           "};"
                           "struct DvDerived : DvBase {"
                           "  int frob(int x) override { return x + 2; }"
                           "};")
                  .ok());
  auto D = VALUE_OF(Cpp::GetNamed("DvDerived"));
  ASSERT_NE(D, nullptr);
  void* inst = VALUE_OF(Cpp::Construct(D)).data;
  ASSERT_NE(inst, nullptr);

  // Sanity-check the derived's original slot dispatches to DvDerived::frob.
  EXPECT_EQ(call_slot(inst, kAlpha, 5), 7);

  auto ov = VALUE_OF(Cpp::MakeUniqueVTableOverlay(
      inst, D, {{FindMethod(D, "frob"), MethodAddr(&Repl::negate)}}));
  ASSERT_TRUE(ov);
  EXPECT_EQ(call_slot(inst, kAlpha, 5), -5);
  ov.reset();
  EXPECT_TRUE(Cpp::Destruct(inst, D).ok());
}

// Three-level single-inheritance chain (A <- B <- C). Slot layout is still
// flat (one vptr), so overlay on C through C's scope replaces the slot.
TEST(VTableOverlay, MultiLevelInheritance) {
  ASSERT_TRUE(Cpp::CreateInterpreter({"-include", "new"}).ok());
  ASSERT_TRUE(
      Cpp::Declare(
          "struct MlA { virtual ~MlA() {} virtual int frob(int x) { return x + "
          "1; "
          "} };"
          "struct MlB : MlA { int frob(int x) override { return x + 2; } };"
          "struct MlC : MlB { int frob(int x) override { return x + 3; } };")
          .ok());
  auto C = VALUE_OF(Cpp::GetNamed("MlC"));
  ASSERT_NE(C, nullptr);
  void* inst = VALUE_OF(Cpp::Construct(C)).data;
  ASSERT_NE(inst, nullptr);

  EXPECT_EQ(call_slot(inst, kAlpha, 5), 8); // MlC::frob: x+3

  auto ov = VALUE_OF(Cpp::MakeUniqueVTableOverlay(
      inst, C, {{FindMethod(C, "frob"), MethodAddr(&Repl::twice)}}));
  ASSERT_TRUE(ov);
  EXPECT_EQ(call_slot(inst, kAlpha, 5), 10); // overlay: x*2
  ov.reset();
  EXPECT_TRUE(Cpp::Destruct(inst, C).ok());
}

// Multiple inheritance with two polymorphic direct bases produces two
// vptrs (one per non-empty base subobject); the primary-vptr-only overlay
// cannot retarget the secondary-base dispatch path. MakeVTableOverlay
// refuses such a layout outright so the caller never gets back a handle
// that would mis-dispatch through the untouched secondary vptr.
TEST(VTableOverlay, RejectsMultipleInheritance) {
  ASSERT_TRUE(Cpp::CreateInterpreter({"-include", "new"}).ok());
  ASSERT_TRUE(
      Cpp::Declare(
          "struct MiA { virtual ~MiA() {} virtual int af(int x) { return "
          "x + 10; } };"
          "struct MiB { virtual ~MiB() {} virtual int bf(int x) { return "
          "x + 20; } };"
          "struct MiC : MiA, MiB {"
          "  int af(int x) override { return x + 11; }"
          "  int bf(int x) override { return x + 22; }"
          "};")
          .ok());
  auto C = VALUE_OF(Cpp::GetNamed("MiC"));
  ASSERT_NE(C, nullptr);
  void* inst = VALUE_OF(Cpp::Construct(C)).data;
  ASSERT_NE(inst, nullptr);

  auto ov = Cpp::MakeUniqueVTableOverlay(
      inst, C, {{FindMethod(C, "af"), MethodAddr(&Repl::negate)}});
  EXPECT_TRUE(ov.reason() ==
              Cpp::UsageError::Unsupported); // refuses the layout
  Cpp::ConstFuncRef af = FindMethod(C, "af");
  void* fn = MethodAddr(&Repl::negate);
  EXPECT_TRUE(Cpp::MakeVTableOverlay(inst, C, &af, &fn, 1).reason() ==
              Cpp::UsageError::Unsupported);

  EXPECT_TRUE(Cpp::Destruct(inst, C).ok());
}

// Non-polymorphic class has no vtable to overlay; rejected at the
// RD->isPolymorphic() gate inside MakeVTableOverlay.
TEST(VTableOverlay, RejectsNonPolymorphicBase) {
  ASSERT_TRUE(Cpp::CreateInterpreter({"-include", "new"}).ok());
  ASSERT_TRUE(Cpp::Declare("struct NonPoly { int x; };"
                           "struct PolyMethodHolder {"
                           "  virtual int dummy(int x) { return x; }"
                           "};")
                  .ok());
  auto NP = VALUE_OF(Cpp::GetNamed("NonPoly"));
  auto PH = VALUE_OF(Cpp::GetNamed("PolyMethodHolder"));
  ASSERT_NE(NP, nullptr);
  ASSERT_NE(PH, nullptr);
  void* inst = VALUE_OF(Cpp::Construct(NP)).data;
  ASSERT_NE(inst, nullptr);
  Cpp::ConstFuncRef dummy = FindMethod(PH, "dummy");
  void* fn = MethodAddr(&Repl::negate);
  EXPECT_TRUE(Cpp::MakeVTableOverlay(inst, NP, &dummy, &fn, 1).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::Destruct(inst, NP).ok());
}

// A virtual method from an unrelated, larger class shares no vptr with the
// target base and is refused (virtualMethodSlot), before
// applyVTableOverlay's per-slot bounds check, which would refuse its slot
// index, past the target base's vtable, too.
TEST(VTableOverlay, RejectsOutOfRangeMethodSlot) {
  ASSERT_TRUE(Cpp::CreateInterpreter({"-include", "new"}).ok());
  ASSERT_TRUE(Cpp::Declare("struct SmallBase {"
                           "  virtual ~SmallBase() {}"
                           "  virtual int sf(int x) { return x; }"
                           "};"
                           "struct LargeUnrelated {"
                           "  virtual ~LargeUnrelated() {}"
                           "  virtual int v1(int) { return 0; }"
                           "  virtual int v2(int) { return 0; }"
                           "  virtual int v3(int) { return 0; }"
                           "  virtual int v4(int) { return 0; }"
                           "  virtual int v5(int) { return 0; }"
                           "  virtual int v6(int) { return 0; }"
                           "  virtual int v7(int) { return 0; }"
                           "  virtual int v8(int) { return 0; }"
                           "  virtual int v9(int) { return 0; }"
                           "  virtual int v10(int) { return 0; }"
                           "};")
                  .ok());
  auto Small = VALUE_OF(Cpp::GetNamed("SmallBase"));
  auto Large = VALUE_OF(Cpp::GetNamed("LargeUnrelated"));
  ASSERT_NE(Small, nullptr);
  ASSERT_NE(Large, nullptr);
  void* inst = VALUE_OF(Cpp::Construct(Small)).data;
  ASSERT_NE(inst, nullptr);
  Cpp::ConstFuncRef v10 = FindMethod(Large, "v10");
  void* fn = MethodAddr(&Repl::negate);
  EXPECT_TRUE(Cpp::MakeVTableOverlay(inst, Small, &v10, &fn, 1).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::Destruct(inst, Small).ok());
}

// Overlay across a A <- B hierarchy using replacements that read the
// object's data members through typed static_cast on `self`. Objects are
// stack-allocated by the test TU (matching the interpreter-side layout the
// reflection API computes the slot indices for) and initialised with
// non-zero member values; the replacements pull those values back out and
// fold them into the return, exercising the live-`this` path end to end.
TEST(VTableOverlay, OverlayThroughHierarchyAccessesDataMembers) {
  ASSERT_TRUE(Cpp::CreateInterpreter({}).ok());
  ASSERT_TRUE(Cpp::Declare("struct A {"
                           "  int m_x;"
                           "  A(int x) : m_x(x) {}"
                           "  virtual ~A() {}"
                           "  virtual int method() { return m_x; }"
                           "};"
                           "struct B : A {"
                           "  double m_d;"
                           "  B(int x, double d) : A(x), m_d(d) {}"
                           "  int method() override { return (int)m_d; }"
                           "};")
                  .ok());
  auto A_scope = VALUE_OF(Cpp::GetNamed("A"));
  auto B_scope = VALUE_OF(Cpp::GetNamed("B"));
  ASSERT_NE(A_scope, nullptr);
  ASSERT_NE(B_scope, nullptr);

  A a(5);
  B b(7, 3.5);

  // Baseline: the host-compiler-built objects dispatch to their C++ bodies.
  EXPECT_EQ(call_slot_no_arg(&a, kAlpha), 5);  // A::method returns m_x
  EXPECT_EQ(call_slot_no_arg(&b, kAlpha), 3);  // B::method returns (int)m_d

  auto ov_a = VALUE_OF(Cpp::MakeUniqueVTableOverlay(
      &a, A_scope, {{FindMethod(A_scope, "method"), MethodAddr(&Repl::foo)}}));
  ASSERT_TRUE(ov_a);
  auto ov_b = VALUE_OF(Cpp::MakeUniqueVTableOverlay(
      &b, B_scope, {{FindMethod(B_scope, "method"), MethodAddr(&Repl::bar)}}));
  ASSERT_TRUE(ov_b);

  EXPECT_EQ(call_slot_no_arg(&a, kAlpha), 15); // foo: A::m_x(5) + 10
  EXPECT_EQ(call_slot_no_arg(&b, kAlpha), 10); // bar: (int)(7 + 3.5)

  ov_a.reset();
  ov_b.reset();
  // No Destruct: stack-allocated objects, C++ dtors fire on scope exit
  // (vptrs restored above so virtual dispatch lands on the real dtor).
}

// Virtual inheritance has a longer pre-address-point prefix (vbase-offset
// entries) and a vtable-in-vbase that carries `_ZTv0_n*` virtual thunks for
// dispatch through the virtual-base pointer -- neither is covered by the
// primary-vptr overlay. MakeVTableOverlay refuses, mirroring the multi-
// inheritance case. Reviewer ref: stackoverflow.com/a/39182009.
TEST(VTableOverlay, RejectsVirtualInheritance) {
  ASSERT_TRUE(Cpp::CreateInterpreter({"-include", "new"}).ok());
  ASSERT_TRUE(Cpp::Declare("struct ViBase {"
                           "  virtual ~ViBase() {}"
                           "  virtual int frob(int x) { return x + 1; }"
                           "};"
                           "struct ViDerived : virtual ViBase {"
                           "  int frob(int x) override { return x + 2; }"
                           "};")
                  .ok());
  auto D = VALUE_OF(Cpp::GetNamed("ViDerived"));
  ASSERT_NE(D, nullptr);
  void* inst = VALUE_OF(Cpp::Construct(D)).data;
  ASSERT_NE(inst, nullptr);

  auto ov = Cpp::MakeUniqueVTableOverlay(
      inst, D, {{FindMethod(D, "frob"), MethodAddr(&Repl::negate)}});
  EXPECT_TRUE(ov.reason() ==
              Cpp::UsageError::Unsupported); // refuses the layout
  Cpp::ConstFuncRef frob = FindMethod(D, "frob");
  void* fn = MethodAddr(&Repl::negate);
  EXPECT_TRUE(Cpp::MakeVTableOverlay(inst, D, &frob, &fn, 1).reason() ==
              Cpp::UsageError::Unsupported);

  EXPECT_TRUE(Cpp::Destruct(inst, D).ok());
}

// on_destroy fires once on the deleting-dtor path (before the original
// destructor); receives `inst` and `cleanup_data` verbatim.
TEST(VTableOverlay, DestructorHookFires) {
  auto B = DeclareBase();
  void* inst = VALUE_OF(Cpp::Construct(B)).data;
  ASSERT_NE(inst, nullptr);

  struct State { int fires = 0; void* last_inst = nullptr; };
  State state;
  Cpp::ConstFuncRef beta = FindMethod(B, "beta");
  void* fn = MethodAddr(&Repl::negate);
  auto* ov = VALUE_OF(Cpp::MakeVTableOverlay(
      inst, B, &beta, &fn,
      /*n_overlays=*/1, /*n_extra_prefix_slots=*/0,
      /*on_destroy=*/
      [](void* i, void* data) {
        auto* s = static_cast<State*>(data);
        s->fires += 1;
        s->last_inst = i;
      },
      /*cleanup_data=*/&state));
  ASSERT_NE(ov, nullptr);
  EXPECT_EQ(state.fires, 0); // not fired yet
  // With a hook, the overlaid slot still holds the replacement itself.
  EXPECT_EQ((*static_cast<void***>(inst))[kBeta], fn);

  EXPECT_TRUE(Cpp::Destruct(inst, B).ok()); // runs the wrapped deleting dtor

  EXPECT_EQ(state.fires, 1);
  EXPECT_EQ(state.last_inst, inst);

  // Overlay handle outlives the instance: DestroyVTableOverlay must
  // skip the vptr restore (instance freed) but still free the block.
  Cpp::DestroyVTableOverlay(ov);
}

// on_destroy patches the deleting destructor's slot (1 on Itanium, 0 on
// MSVC). A user method or the complete destructor is there instead when the
// destructor is not virtual or is declared after another virtual function.
// A derived class keeps the vtable of its primary base, so the virtual
// destructor that the base declares first stays in that slot.
TEST(VTableOverlay, DestructorHookNeedsTheDeletingDtorSlot) {
  ASSERT_TRUE(Cpp::CreateInterpreter({"-include", "new"}).ok());
  ASSERT_TRUE(Cpp::Declare("struct NonVirtualDtor {"
                           "  virtual int f(int x) { return x; }"
                           "  virtual int g(int x) { return x; }"
                           "};"
                           "struct LateVirtualDtor {"
                           "  virtual int f(int x) { return x; }"
                           "  virtual ~LateVirtualDtor() {}"
                           "};"
                           "struct DtorFirstBase {"
                           "  virtual ~DtorFirstBase() {}"
                           "  virtual int f(int x) { return x; }"
                           "};"
                           "struct DtorFirstDerived : DtorFirstBase {"
                           "  virtual int g(int x) { return x; }"
                           "};")
                  .ok());
  for (const char* Name : {"NonVirtualDtor", "LateVirtualDtor"}) {
    Cpp::DeclRef C = VALUE_OF(Cpp::GetNamed(Name));
    void* inst = VALUE_OF(Cpp::Construct(C)).data;
    ASSERT_NE(inst, nullptr) << Name;
    auto Ov = Cpp::MakeVTableOverlay(
        inst, C, /*methods=*/nullptr,
        /*overlay_fns=*/nullptr,
        /*n_overlays=*/0,
        /*n_extra_prefix_slots=*/0,
        /*on_destroy=*/[](void*, void*) {},
        /*cleanup_data=*/nullptr);
    EXPECT_TRUE(Ov.reason() == Cpp::UsageError::Unsupported) << Name;
    if (Ov.ok())
      Cpp::DestroyVTableOverlay(*Ov); // restore the vptr before Destruct
    EXPECT_TRUE(Cpp::Destruct(inst, C).ok());
  }

  Cpp::DeclRef D = VALUE_OF(Cpp::GetNamed("DtorFirstDerived"));
  void* inst = VALUE_OF(Cpp::Construct(D)).data;
  ASSERT_NE(inst, nullptr);
  int fires = 0;
  auto* ov = VALUE_OF(Cpp::MakeVTableOverlay(
      inst, D, /*methods=*/nullptr, /*overlay_fns=*/nullptr,
      /*n_overlays=*/0, /*n_extra_prefix_slots=*/0,
      /*on_destroy=*/[](void*, void* data) { ++*static_cast<int*>(data); },
      /*cleanup_data=*/&fires));
  ASSERT_NE(ov, nullptr);
  EXPECT_TRUE(Cpp::Destruct(inst, D).ok()); // runs the wrapped deleting dtor
  EXPECT_EQ(fires, 1);
  Cpp::DestroyVTableOverlay(ov);
}

// Two overlays installed via different interpreters: each carries its
// own hook state on its own block, so destruction of one does not fire
// the other's callback. Routing is per-instance (via the hidden
// self-pointer slot in each block), not per-interpreter.
TEST(VTableOverlay, DestructorHookIsPerInstance) {
  Cpp::InterpRef I1 = VALUE_OF(Cpp::CreateInterpreter({"-include", "new"}));
  ASSERT_NE(I1, nullptr);
  ASSERT_TRUE(Cpp::Declare("struct DhBase1 { virtual ~DhBase1() {} "
                           "virtual int frob(int x) { return x + 1; } };")
                  .ok());
  auto B1 = VALUE_OF(Cpp::GetNamed("DhBase1"));
  ASSERT_NE(B1, nullptr);
  void* inst1 = VALUE_OF(Cpp::Construct(B1)).data;
  ASSERT_NE(inst1, nullptr);
  int counter1 = 0;
  auto* ov1 = VALUE_OF(Cpp::MakeVTableOverlay(
      inst1, B1, nullptr, nullptr, 0, 0,
      [](void* /*i*/, void* data) { *static_cast<int*>(data) += 1; },
      &counter1));
  ASSERT_NE(ov1, nullptr);

  Cpp::InterpRef I2 = VALUE_OF(Cpp::CreateInterpreter({"-include", "new"}));
  ASSERT_NE(I2, nullptr);
  ASSERT_TRUE(Cpp::Declare("struct DhBase2 { virtual ~DhBase2() {} "
                           "virtual int frob(int x) { return x + 2; } };")
                  .ok());
  auto B2 = VALUE_OF(Cpp::GetNamed("DhBase2"));
  ASSERT_NE(B2, nullptr);
  void* inst2 = VALUE_OF(Cpp::Construct(B2)).data;
  ASSERT_NE(inst2, nullptr);
  int counter2 = 0;
  auto* ov2 = VALUE_OF(Cpp::MakeVTableOverlay(
      inst2, B2, nullptr, nullptr, 0, 0,
      [](void* /*i*/, void* data) { *static_cast<int*>(data) += 1; },
      &counter2));
  ASSERT_NE(ov2, nullptr);

  // Re-activate I1 so Cpp::Destruct's reflection lookup runs against
  // the scope's owning interpreter; only counter1 must fire.
  EXPECT_TRUE(Cpp::ActivateInterpreter(I1).ok());
  EXPECT_TRUE(Cpp::Destruct(inst1, B1).ok());
  EXPECT_EQ(counter1, 1);
  EXPECT_EQ(counter2, 0);

  EXPECT_TRUE(Cpp::ActivateInterpreter(I2).ok());
  EXPECT_TRUE(Cpp::Destruct(inst2, B2).ok());
  EXPECT_EQ(counter1, 1);
  EXPECT_EQ(counter2, 1);

  Cpp::DestroyVTableOverlay(ov1);
  Cpp::DestroyVTableOverlay(ov2);
}

// on_destroy = nullptr is the "opt-in, zero overhead" contract: no
// wrapper is installed, so the deleting-dtor slot in the overlay block
// is a verbatim copy of the original. Pin that directly rather than
// inferring it from other tests passing.
TEST(VTableOverlay, DestructorHookOptInZero) {
  auto B = DeclareBase();
  void* inst = VALUE_OF(Cpp::Construct(B)).data;
  ASSERT_NE(inst, nullptr);
  void** orig_vptr = *reinterpret_cast<void***>(inst);
#ifdef _WIN32
  constexpr int kDDtor = 0;
#else
  constexpr int kDDtor = 1;
#endif
  void* orig_d = orig_vptr[kDDtor];

  auto* ov = VALUE_OF(Cpp::MakeVTableOverlay(inst, B, nullptr, nullptr, 0, 0,
                                             /*on_destroy=*/nullptr,
                                             /*cleanup_data=*/nullptr));
  ASSERT_NE(ov, nullptr);

  void** new_vptr = *reinterpret_cast<void***>(inst);
  EXPECT_EQ(new_vptr[kDDtor], orig_d);

  Cpp::DestroyVTableOverlay(ov);
  EXPECT_TRUE(Cpp::Destruct(inst, B).ok());
}

// Caller-driven teardown before the C++ destruction restores the
// original vptr in ~VTableOverlay, so the wrapper is no longer
// installed and Cpp::Destruct calls the unhooked deleting dtor; the
// callback does not fire.
TEST(VTableOverlay, DestructorHookSkippedOnCallerTeardown) {
  auto B = DeclareBase();
  void* inst = VALUE_OF(Cpp::Construct(B)).data;
  ASSERT_NE(inst, nullptr);

  int fires = 0;
  auto* ov = VALUE_OF(Cpp::MakeVTableOverlay(
      inst, B, nullptr, nullptr, 0, 0,
      [](void* /*i*/, void* data) { *static_cast<int*>(data) += 1; }, &fires));
  ASSERT_NE(ov, nullptr);

  Cpp::DestroyVTableOverlay(ov);
  EXPECT_TRUE(Cpp::Destruct(inst, B).ok());
  EXPECT_EQ(fires, 0);
}

// Phase 1 extra-prefix slots: a binding stashes per-instance data in slots
// immediately before the ABI prefix; thunks read it via the inline
// VTableOverlayExtraSlot helper -- a single fixed-offset load.
TEST(VTableOverlay, SetsExtraPrefixSlots) {
  auto B = DeclareBase();
  void* inst = VALUE_OF(Cpp::Construct(B)).data;
  ASSERT_NE(inst, nullptr);
  auto ov = VALUE_OF(Cpp::MakeUniqueVTableOverlay(
      inst, B, {{FindMethod(B, "beta"), MethodAddr(&Repl::negate)}},
      /*n_extra_prefix_slots=*/2));
  ASSERT_TRUE(ov);
  void*& slot0 = Cpp::VTableOverlayExtraSlot(inst, 0);
  void*& slot1 = Cpp::VTableOverlayExtraSlot(inst, 1);
  EXPECT_EQ(slot0, nullptr); // nullptr-initialized
  EXPECT_EQ(slot1, nullptr);
  slot0 = reinterpret_cast<void*>(uintptr_t{0xC0FFEE});
  slot1 = reinterpret_cast<void*>(uintptr_t{0xDEADBEEF});
  EXPECT_EQ(slot0, reinterpret_cast<void*>(uintptr_t{0xC0FFEE}));
  EXPECT_EQ(slot1, reinterpret_cast<void*>(uintptr_t{0xDEADBEEF}));
  // The overlaid slot still dispatches normally; extra-slot data is opaque.
  EXPECT_EQ((*static_cast<void***>(inst))[kBeta], MethodAddr(&Repl::negate));
  EXPECT_EQ(call_slot(inst, kBeta, 5), -5);
  ov.reset();
  EXPECT_TRUE(Cpp::Destruct(inst, B).ok());
}

// OverlayDispatchOnce of TestSharedLib makes the virtual call frob(x) in
// another library, compiled ahead of time, as a binding's caller is. The
// library is loaded, not linked: Interpreter_MeasuredCalls measures its load.
#ifdef CPPINTEROP_BENCH_LIBDIR
TEST(VTableOverlay, DispatchesAcrossDSO) {
  ASSERT_TRUE(Cpp::CreateInterpreter({"-include", "new"}).ok());
  Cpp::AddSearchPath(CPPINTEROP_BENCH_LIBDIR);
  auto Loaded = Cpp::LoadLibrary("libTestSharedLib", /*lookup=*/true);
  ASSERT_TRUE(Loaded.ok()) << Loaded.message();
  ASSERT_TRUE(Cpp::Declare("struct OverlayBase {"
                           "  OverlayBase();"
                           "  virtual ~OverlayBase();"
                           "  virtual int frob(int x);"
                           "};")
                  .ok());
  Cpp::DeclRef Base = VALUE_OF(Cpp::GetNamed("OverlayBase"));
  void* inst = Base ? VALUE_OF(Cpp::Construct(Base)).data : nullptr;
  auto Dispatch = TestUtils::BitCastFn<int (*)(void*, int)>(
      VALUE_OF(Cpp::GetFunctionAddress("OverlayDispatchOnce")));
  EXPECT_NE(inst, nullptr);
  EXPECT_NE(Dispatch, nullptr);
  if (inst && Dispatch) {
    EXPECT_EQ(Dispatch(inst, 7), 7); // OverlayBase::frob
    Cpp::ConstFuncRef Frob = FindMethod(Base, "frob");
    {
      auto ov = VALUE_OF(Cpp::MakeUniqueVTableOverlay(
          inst, Base, {{Frob, MethodAddr(&Repl::negate)}}));
      EXPECT_TRUE(ov);
      EXPECT_EQ(Dispatch(inst, 7), -7);
    }
    int State = 100;
    {
      auto ov = VALUE_OF(Cpp::MakeUniqueVTableOverlay(
          inst, Base, {{Frob, MethodAddr(&Repl::add_extra_slot)}},
          /*n_extra_prefix_slots=*/1));
      EXPECT_TRUE(ov);
      if (ov) {
        Cpp::VTableOverlayExtraSlot(inst, 0) = &State;
        EXPECT_EQ(Dispatch(inst, 7), 107);
      }
    }
    EXPECT_EQ(Dispatch(inst, 7), 7); // restored
  }
  if (inst) {
    EXPECT_TRUE(Cpp::Destruct(inst, Base).ok());
  }
  EXPECT_TRUE(Cpp::UnloadLibrary("libTestSharedLib").ok());
}
#endif // CPPINTEROP_BENCH_LIBDIR

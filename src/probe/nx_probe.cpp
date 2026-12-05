//------------------------------------------------------------------------------
// NX 2312 C++ toolchain smoke test.
//
// Purpose: prove the build chain works before writing a real add-in.
//   source -> MSVC 14.44 -> /MD -> libnxopencpp + libufun -> DLL
//
// Two independent layers, both verified in one binary:
//   1. UF : UF_initialize() returns 0            (C runtime reachable)
//   2. JA : NXOpen::Session::GetSession() non-null, and the session's
//            PartCollection / ListingWindow respond.
//
// `ufusr` is the classic NX add-in entry; NX calls it after loading the DLL.
//------------------------------------------------------------------------------

#include <cstdio>
#include <string>

#include <uf.h>
#include <uf_ugopenint.h>
#include <NXOpen/Session.hxx>
#include <NXOpen/PartCollection.hxx>
#include <NXOpen/Part.hxx>
#include <NXOpen/BasePart.hxx>
#include <NXOpen/ListingWindow.hxx>
#include <NXOpen/NXString.hxx>
#include <NXOpen/NXException.hxx>

namespace {

  int g_failures = 0;

  void report(const char* tag, bool ok, const char* detail)
  {
    std::printf("[%s] %-32s %s\n", ok ? " OK " : "FAIL", tag, detail ? detail : "");
    if (!ok) ++g_failures;
  }

  std::string narrow(const NXOpen::NXString& value)
  {
    const char* raw = value.GetText();
    return raw ? std::string(raw) : std::string();
  }

  void testBuildFacts()
  {
    std::printf("--- layer 0: build facts ---\n");
    char buffer[256] = { 0 };
    std::snprintf(buffer, sizeof(buffer), "sizeof(void*)=%zu  _MSC_VER=%d",
                  sizeof(void*), static_cast<int>(_MSC_VER));
    report("pointer width 8 / MSVC 1944+", sizeof(void*) == 8 && _MSC_VER >= 1944, buffer);
  }

  void testUF()
  {
    std::printf("--- layer 1: UF ---\n");
    const int status = UF_initialize();
    char buffer[128] = { 0 };
    std::snprintf(buffer, sizeof(buffer), "returned %d", status);
    report("UF_initialize", status == 0, buffer);
  }

  void testJA()
  {
    std::printf("--- layer 2: NXOpen (JA) ---\n");

    NXOpen::Session* session = NXOpen::Session::GetSession();
    report("Session::GetSession", session != NULL,
           session ? "singleton reachable" : "null session");
    if (session == NULL) return;

    NXOpen::PartCollection* parts = session->Parts();
    report("Session::Parts()", parts != NULL,
           parts ? "PartCollection reachable" : "null collection");

    NXOpen::ListingWindow* listing = session->ListingWindow();
    report("Session::ListingWindow()", listing != NULL,
           listing ? "listing window reachable" : "null listing");

    if (listing != NULL)
    {
      if (!listing->IsOpen()) listing->Open();
      listing->WriteLine("=== NXOpen C++ smoke test ===");
      listing->WriteLine("MSVC toolchain, libnxopencpp + libufun linked and callable.");
    }

    if (parts == NULL) return;

    // An empty session (bare NX start) has no parts; that is reported, not
    // treated as a toolchain failure.
    try
    {
      NXOpen::BasePart* first = NULL;
      for (NXOpen::PartCollection::iterator it = parts->begin(); it != parts->end(); ++it)
      {
        first = *it;
        break;
      }
      if (first != NULL)
      {
        const std::string leaf = narrow(first->Leaf());
        report("enumerate parts", true, leaf.c_str());
        if (listing != NULL)
        {
          const std::string line = "first part: " + leaf;
          listing->WriteLine(line.c_str());
        }
      }
      else
      {
        report("enumerate parts", true, "none open (open a part to exercise this)");
      }
    }
    catch (const NXOpen::NXException& error)
    {
      char buffer[256] = { 0 };
      std::snprintf(buffer, sizeof(buffer), "NXException %d: %s",
                    error.ErrorCode(), error.what());
      report("enumerate parts", false, buffer);
    }
  }
}

extern "C" __declspec(dllexport) int nx_probe_run()
{
  g_failures = 0;
  std::printf("\n=== NXOpen C++ smoke probe (NX 2312) ===\n");
  testBuildFacts();
  testUF();
  testJA();
  std::printf("=== result: %s (%d failure%s) ===\n\n",
              g_failures == 0 ? "PASS" : "FAIL",
              g_failures, g_failures == 1 ? "" : "s");
  return g_failures;
}

extern "C" void ufusr(char* param, int* retcod, int param_len)
{
  (void)param;
  (void)param_len;
  if (retcod != NULL) *retcod = nx_probe_run();
}

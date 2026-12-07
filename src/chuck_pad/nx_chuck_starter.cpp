// ChuckPad 启动器：纯 UF 层，不依赖 NXOpen
// 作用：在 NX 启动时（startup 目录）注册菜单 action，再由它加载主 DLL
#include <uf.h>
#include <uf_mb.h>
#include <windows.h>
#include <cstdio>

static void WriteLog(const char* msg)
{
  FILE* fp = fopen("D:\\chuckpad_starter.log", "a");
  if (fp) { fprintf(fp, "%s\n", msg); fclose(fp); }
}

// 菜单 action：加载主 DLL 并调用它的 ufusr
static UF_MB_cb_status_t ChuckPad_Launch(UF_MB_widget_t w, UF_MB_data_t d, UF_MB_activated_button_p_t b)
{
  (void)w; (void)d; (void)b;
  WriteLog("action fired");

  // 主 DLL 和本启动器在同一目录
  HMODULE h = LoadLibraryA("ChuckPadMain.dll");
  if (!h)
  {
    char buf[256];
    sprintf_s(buf, sizeof(buf), "LoadLibrary ChuckPadMain.dll failed err=%lu", GetLastError());
    WriteLog(buf);
    return UF_MB_CB_ERROR;
  }

  typedef void (*UfusrProc)(char*, int*, int);
  UfusrProc p = (UfusrProc)GetProcAddress(h, "ufusr");
  if (!p) { WriteLog("GetProcAddress ufusr failed"); return UF_MB_CB_ERROR; }

  int rc = 0;
  p(NULL, &rc, 0);
  WriteLog("ufusr returned");
  return UF_MB_CB_CONTINUE;
}

static UF_MB_action_t gActions[] =
{
  { (char*)"CHUCKPAD_RUN", { ChuckPad_Launch, NULL } },
  { NULL, { NULL, NULL } }
};

extern "C" __declspec(dllexport) void ufsta(char* param, int* retcod, int param_len)
{
  (void)param; (void)param_len;
  if (retcod) *retcod = 0;
  WriteLog("=== ufsta called ===");
  if (UF_initialize() != 0) { WriteLog("UF_initialize failed"); return; }
  int rc = UF_MB_add_actions(gActions);
  {
    char buf[128];
    sprintf_s(buf, sizeof(buf), "UF_MB_add_actions rc=%d", rc);
    WriteLog(buf);
  }
  UF_terminate();
}

extern "C" __declspec(dllexport) int ufusr_ask_unload(void)
{
  return 2; // LibraryUnloadOptionImmediately
}

extern "C" __declspec(dllexport) void ufusr_cleanup(void) {}
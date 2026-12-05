//------------------------------------------------------------------------------
// nx_chuck_pad — 夹持凸台批量生成器（v0.1，直边版）
//
// 用途：在毛坯上沿 X 方向生成一排矩形凸台，用于五轴加工的夹持位（让刀具避开夹爪）。
//       后续版本会加燕尾截面（梯形拉伸）和参数对话框。
//
// 当前版本：
//   - 参数硬编码在 kParams 里，改完重编译即可
//   - 凸台以 WCS 原点为基准，沿 +X 排布，+Z 方向生长
//   - 布尔：与工作部件的第一个实体求和
//
// 在 NX 中运行：Ctrl+U 选中本 DLL
//------------------------------------------------------------------------------

#include <cstdio>
#include <string>

#include <uf.h>
#include <uf_ugopenint.h>

#include <NXOpen/Session.hxx>
#include <NXOpen/Part.hxx>
#include <NXOpen/PartCollection.hxx>
#include <NXOpen/BasePart.hxx>
#include <NXOpen/Body.hxx>
#include <NXOpen/BodyCollection.hxx>
#include <NXOpen/Features_Feature.hxx>
#include <NXOpen/Features_FeatureCollection.hxx>
#include <NXOpen/Features_BlockFeatureBuilder.hxx>
#include <NXOpen/ListingWindow.hxx>
#include <NXOpen/ugmath.hxx>
#include <NXOpen/NXException.hxx>

namespace {

  // ---- 参数：改这里 ----------------------------------------------------------
  struct Params
  {
    int    count;    // 凸台数量
    double width;    // X 向宽度
    double length;   // Y 向长度
    double height;   // Z 向高度
    double pitch;    // 相邻凸台中心距（X）
    double offX;     // 第一个凸台的 X 起点
    double offY;     // Y 起点
    double offZ;     // Z 起点（贴住毛坯底面时通常是 0）
  };

  const Params kParams = {
    3,      // count
    20.0,   // width
    40.0,   // length
    10.0,   // height
    60.0,   // pitch
    0.0,    // offX
    0.0,    // offY
    0.0     // offZ
  };
  // ---------------------------------------------------------------------------

  std::string num(double v)
  {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.6g", v);
    return std::string(buf);
  }

  NXOpen::Body* FirstSolidBody(NXOpen::Part* part)
  {
    if (!part) return NULL;
    NXOpen::BodyCollection* bodies = part->Bodies();
    if (!bodies) return NULL;
    for (NXOpen::BodyCollection::iterator it = bodies->begin(); it != bodies->end(); ++it)
    {
      NXOpen::Body* body = *it;
      if (body && body->IsSolidBody()) return body;
    }
    return NULL;
  }
}

extern "C" void ufusr(char* param, int* retcod, int param_len)
{
  (void)param;
  (void)param_len;
  int failures = 0;

  NXOpen::Session* session = NXOpen::Session::GetSession();
  if (!session) { if (retcod) *retcod = 1; return; }

  NXOpen::ListingWindow* lw = session->ListingWindow();
  if (lw && !lw->IsOpen()) lw->Open();

  NXOpen::Part* part = session->Parts()->Work();
  if (!part)
  {
    if (lw) lw->WriteLine("chuck_pad: no work part");
    if (retcod) *retcod = 1;
    return;
  }

  NXOpen::Body* target = FirstSolidBody(part);
  if (!target)
  {
    if (lw) lw->WriteLine("chuck_pad: no solid body in the work part");
    if (retcod) *retcod = 1;
    return;
  }

  NXOpen::Features::FeatureCollection* features = part->Features();
  if (!features)
  {
    if (lw) lw->WriteLine("chuck_pad: FeatureCollection unavailable");
    if (retcod) *retcod = 1;
    return;
  }

  const std::string wStr = num(kParams.width);
  const std::string lStr = num(kParams.length);
  const std::string hStr = num(kParams.height);

  if (lw)
  {
    lw->WriteLine("=== chuck_pad v0.1 ===");
    const std::string head = "count=" + num(kParams.count) +
                             " w=" + wStr + " l=" + lStr + " h=" + hStr +
                             " pitch=" + num(kParams.pitch);
    lw->WriteLine(head.c_str());
  }

  for (int i = 0; i < kParams.count; ++i)
  {
    const double x = kParams.offX + i * kParams.pitch;
    NXOpen::Point3d origin(x, kParams.offY, kParams.offZ);

    NXOpen::Features::BlockFeatureBuilder* builder = NULL;
    try
    {
      builder = features->CreateBlockFeatureBuilder(NULL);
      if (!builder) { ++failures; continue; }

      builder->SetOriginAndLengths(origin, wStr.c_str(), lStr.c_str(), hStr.c_str());
      builder->SetBooleanOperationAndTarget(
          NXOpen::Features::Feature::BooleanTypeUnite, target);

      NXOpen::Features::Feature* feat = builder->CommitFeature();
      builder->Destroy();
      builder = NULL;

      if (!feat) { ++failures; }
      else if (lw)
      {
        const std::string msg = "  pad " + num(i + 1) + " at x=" + num(x) + "  OK";
        lw->WriteLine(msg.c_str());
      }
    }
    catch (const NXOpen::NXException& e)
    {
      if (builder) { try { builder->Destroy(); } catch (...) {} }
      ++failures;
      if (lw)
      {
        const std::string msg = std::string("  pad ") + num(i + 1) + " FAILED: " + e.what();
        lw->WriteLine(msg.c_str());
      }
    }
  }

  if (lw)
  {
    const std::string done = "done: " + num(kParams.count - failures) +
                             " created, " + num(failures) + " failed";
    lw->WriteLine(done.c_str());
  }
  if (retcod) *retcod = failures;
}

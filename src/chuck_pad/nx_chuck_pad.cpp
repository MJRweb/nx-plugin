//------------------------------------------------------------------------------
// nx_chuck_pad — 夹持凸台批量生成器（v0.2）
//
// v0.2 改动：按目标实体的包围盒自动排布，不再写死坐标。
//   - X 方向均布 count 个凸台
//   - Y 方向居中
//   - 凸台从零件底面（zmin）向下生长，顶端嵌入 10% 保证有体积交集
//   - 尺寸过大时自动缩小到能放得下
//
// 在 NX 中运行：Ctrl+U 选中本 DLL
//------------------------------------------------------------------------------

#include <cstdio>
#include <string>

#include <uf.h>
#include <uf_ugopenint.h>
#include <uf_modl_utilities.h>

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
    double width;    // X 向宽度（上限，放不下会自动缩）
    double length;   // Y 向长度（上限）
    double height;   // Z 向高度
    double marginX;  // 两端留边比例（0~0.4）
  };

  const Params kParams = {
    3,      // count
    20.0,   // width
    40.0,   // length
    10.0,   // height
    0.0     // marginX
  };
  // ---------------------------------------------------------------------------

  std::string num(double v)
  {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.4g", v);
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

  // 诊断：拿不到实体时把部件状态打出来，方便判断是空零件还是片体
  if (!target && lw)
  {
    lw->WriteLine("chuck_pad: no solid body in the work part");
    const char* pn = part->FullPath().GetText();
    lw->WriteLine((std::string("  work part : ") + (pn ? pn : "(unnamed)")).c_str());

    int total = 0, solids = 0;
    NXOpen::BodyCollection* bodies = part->Bodies();
    if (bodies)
    {
      for (NXOpen::BodyCollection::iterator it = bodies->begin(); it != bodies->end(); ++it)
      {
        ++total;
        if (*it && (*it)->IsSolidBody()) ++solids;
      }
    }
    char buf[160];
    std::snprintf(buf, sizeof(buf), "  bodies    : %d total, %d solid", total, solids);
    lw->WriteLine(buf);
    lw->WriteLine("  hint      : open a part that contains at least one solid body");
  }
  if (!target)
  {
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

  // ---- 包围盒 --------------------------------------------------------------
  double bbox[6] = { 0, 0, 0, 0, 0, 0 };
  const int rc = UF_MODL_ask_bounding_box(target->Tag(), bbox);
  if (rc != 0)
  {
    if (lw) lw->WriteLine("chuck_pad: bounding box failed");
    if (retcod) *retcod = 1;
    return;
  }

  const double xmin = bbox[0], ymin = bbox[1], zmin = bbox[2];
  const double xmax = bbox[3], ymax = bbox[4], zmax = bbox[5];
  const double spanX = xmax - xmin;
  const double spanY = ymax - ymin;

  // ---- 自适应尺寸 ----------------------------------------------------------
  const int    n = (kParams.count > 0) ? kParams.count : 1;
  const double slot = spanX / n;                     // 每个凸台的可用槽宽

  double padW = kParams.width;
  if (padW > slot * 0.8) padW = slot * 0.8;

  double padL = kParams.length;
  if (padL > spanY * 0.6) padL = spanY * 0.6;

  const double padH = kParams.height;
  const double overlap = padH * 0.1;                 // 顶端嵌入零件，保证有体积交集

  const double startX = xmin + kParams.marginX * spanX + slot / 2.0;
  const double centerY = ymin + (spanY - padL) / 2.0;
  const double originZ = zmin - padH + overlap;

  if (lw)
  {
    lw->WriteLine("=== chuck_pad v0.2 ===");
    const std::string info =
        "bbox x[" + num(xmin) + "," + num(xmax) + "] y[" + num(ymin) + "," + num(ymax) +
        "] z[" + num(zmin) + "," + num(zmax) + "]";
    lw->WriteLine(info.c_str());
    const std::string sz =
        "count=" + num(n) + "  pad=" + num(padW) + "x" + num(padL) + "x" + num(padH) +
        "  slot=" + num(slot);
    lw->WriteLine(sz.c_str());
  }

  const std::string wStr = num(padW);
  const std::string lStr = num(padL);
  const std::string hStr = num(padH);

  for (int i = 0; i < n; ++i)
  {
    const double cx = startX + i * slot;             // 凸台中心 X
    NXOpen::Point3d origin(cx - padW / 2.0, centerY, originZ);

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
        const std::string msg = "  pad " + num(i + 1) + " at cx=" + num(cx) + "  OK";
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
    const std::string done = "done: " + num(n - failures) + " created, " + num(failures) + " failed";
    lw->WriteLine(done.c_str());
  }
  if (retcod) *retcod = failures;
}

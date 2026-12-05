//------------------------------------------------------------------------------
// nx_chuck — 夹持凸台生成器（合并版）
//
// 两种截面，一个 DLL：
//   Rect      → 矩形凸台，BlockFeatureBuilder（快、简单）
//   Dovetail  → 燕尾凸台，ExtrudeBuilder + 梯形截面（带倒扣，夹持更牢）
//
// 几何约定（两种模式一致）：
//   - 沿 X 方向均布 count 个，按零件包围盒自动算槽宽
//   - Y 方向居中
//   - 顶面贴在零件底面 zmin，向 Z 负方向生长
//
// 改 kMode 切换形状，改 kParams 调尺寸，重编译即可。
// 在 NX 中运行：Ctrl+U 选中本 DLL
//------------------------------------------------------------------------------

#include <cstdio>
#include <string>
#include <vector>

#include <uf.h>
#include <uf_ugopenint.h>
#include <uf_modl_utilities.h>

#include <NXOpen/Session.hxx>
#include <NXOpen/Part.hxx>
#include <NXOpen/PartCollection.hxx>
#include <NXOpen/BasePart.hxx>
#include <NXOpen/Body.hxx>
#include <NXOpen/BodyCollection.hxx>
#include <NXOpen/CurveCollection.hxx>
#include <NXOpen/Line.hxx>
#include <NXOpen/Section.hxx>
#include <NXOpen/SectionCollection.hxx>
#include <NXOpen/Direction.hxx>
#include <NXOpen/DirectionCollection.hxx>
#include <NXOpen/SmartObject.hxx>
#include <NXOpen/Features_Feature.hxx>
#include <NXOpen/Features_FeatureCollection.hxx>
#include <NXOpen/Features_BlockFeatureBuilder.hxx>
#include <NXOpen/Features_ExtrudeBuilder.hxx>
#include <NXOpen/GeometricUtilities_Limits.hxx>
#include <NXOpen/GeometricUtilities_Extend.hxx>
#include <NXOpen/GeometricUtilities_BooleanOperation.hxx>
#include <NXOpen/ListingWindow.hxx>
#include <NXOpen/ugmath.hxx>
#include <NXOpen/NXException.hxx>

namespace {

  enum PadMode { ModeRect, ModeDovetail };

  // ---- 参数：改这里 ----------------------------------------------------------
  const PadMode kMode = ModeDovetail;   // Rect 或 Dovetail

  struct ChuckParams
  {
    int    count;   // 凸台数量
    double wTop;    // 顶宽（贴零件那一面）；Rect 模式下就是宽度
    double wBot;    // 底宽；仅 Dovetail 用，等于 wTop 就退化成矩形
    double height;  // 高度（向 Z 负方向生长）
    double length;  // 沿 Y 的长度
    double margin;  // 两端留边比例 0~0.4
  };

  const ChuckParams kParams = {
    3,      // count
    20.0,   // wTop
    30.0,   // wBot   (Dovetail only)
    10.0,   // height
    40.0,   // length
    0.0     // margin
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

  // 矩形凸台
  bool MakeRect(NXOpen::Part* part, NXOpen::Body* target,
                double cx, double cy, double zmin, double w, double l, double h,
                std::string& err)
  {
    NXOpen::Features::BlockFeatureBuilder* bb = NULL;
    try
    {
      bb = part->Features()->CreateBlockFeatureBuilder(NULL);
      if (!bb) { err = "CreateBlockFeatureBuilder returned null"; return false; }

      NXOpen::Point3d origin(cx - w / 2.0, cy, zmin - h);
      bb->SetOriginAndLengths(origin, num(w).c_str(), num(l).c_str(), num(h).c_str());
      bb->SetBooleanOperationAndTarget(
          NXOpen::Features::Feature::BooleanTypeUnite, target);

      NXOpen::Features::Feature* f = bb->CommitFeature();
      bb->Destroy();
      if (!f) { err = "CommitFeature returned null"; return false; }
      return true;
    }
    catch (const NXOpen::NXException& e)
    {
      if (bb) { try { bb->Destroy(); } catch (...) {} }
      err = e.what();
      return false;
    }
  }

  // 燕尾凸台：梯形截面沿 Y 拉伸
  bool MakeDovetail(NXOpen::Part* part, NXOpen::Body* target,
                    double cx, double cy, double zmin,
                    double wTop, double wBot, double l, double h,
                    std::string& err)
  {
    NXOpen::Features::ExtrudeBuilder* eb = NULL;
    try
    {
      NXOpen::CurveCollection* curves = part->Curves();

      NXOpen::Point3d p1(cx - wTop / 2.0, cy, zmin);
      NXOpen::Point3d p2(cx + wTop / 2.0, cy, zmin);
      NXOpen::Point3d p3(cx + wBot / 2.0, cy, zmin - h);
      NXOpen::Point3d p4(cx - wBot / 2.0, cy, zmin - h);

      NXOpen::Line* l1 = curves->CreateLine(p1, p2);
      NXOpen::Line* l2 = curves->CreateLine(p2, p3);
      NXOpen::Line* l3 = curves->CreateLine(p3, p4);
      NXOpen::Line* l4 = curves->CreateLine(p4, p1);

      std::vector<NXOpen::NXObject*> crvs;
      crvs.push_back(l1); crvs.push_back(l2); crvs.push_back(l3); crvs.push_back(l4);

      std::vector<NXOpen::Section*> secs;
      part->Sections()->CreateSectionsUsingCurves(
          crvs, NXOpen::SectionCollection::LoopOptionSeparate, 0.01, 0.01, 0.5, secs);

      if (secs.empty()) { err = "no closed section from 4 lines"; return false; }

      eb = part->Features()->CreateExtrudeBuilder(NULL);
      if (!eb) { err = "CreateExtrudeBuilder returned null"; return false; }

      eb->SetSection(secs[0]);

      NXOpen::Direction* dir = part->Directions()->CreateDirection(
          NXOpen::Point3d(0, 0, 0), NXOpen::Vector3d(0, 1, 0),
          NXOpen::SmartObject::UpdateOptionWithinModeling);
      eb->SetDirection(dir);

      const std::string half = num(l / 2.0);
      eb->Limits()->StartExtend()->SetTrimType(NXOpen::GeometricUtilities::Extend::ExtendTypeValue);
      eb->Limits()->StartExtend()->SetValue(("-" + half).c_str());
      eb->Limits()->EndExtend()->SetTrimType(NXOpen::GeometricUtilities::Extend::ExtendTypeValue);
      eb->Limits()->EndExtend()->SetValue(half.c_str());

      eb->BooleanOperation()->SetType(
          NXOpen::GeometricUtilities::BooleanOperation::BooleanTypeUnite);
      std::vector<NXOpen::Body*> targets;
      targets.push_back(target);
      eb->BooleanOperation()->SetTargetBodies(targets);

      NXOpen::Features::Feature* f = eb->CommitFeature();
      eb->Destroy();
      if (!f) { err = "CommitFeature returned null"; return false; }
      return true;
    }
    catch (const NXOpen::NXException& e)
    {
      if (eb) { try { eb->Destroy(); } catch (...) {} }
      err = e.what();
      return false;
    }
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
    if (lw) lw->WriteLine("nx_chuck: no work part");
    if (retcod) *retcod = 1;
    return;
  }

  NXOpen::Body* target = FirstSolidBody(part);
  if (!target)
  {
    if (lw) lw->WriteLine("nx_chuck: no solid body in the work part");
    if (retcod) *retcod = 1;
    return;
  }

  double bbox[6] = { 0, 0, 0, 0, 0, 0 };
  if (UF_MODL_ask_bounding_box(target->Tag(), bbox) != 0)
  {
    if (lw) lw->WriteLine("nx_chuck: bounding box failed");
    if (retcod) *retcod = 1;
    return;
  }

  const double xmin = bbox[0], ymin = bbox[1], zmin = bbox[2];
  const double xmax = bbox[3], ymax = bbox[4];
  const double spanX = xmax - xmin;
  const double spanY = ymax - ymin;
  const double cy = ymin + (spanY - kParams.length) / 2.0;

  const int    n = (kParams.count > 0) ? kParams.count : 1;
  const double slot = spanX / n;
  const double startX = xmin + kParams.margin * spanX + slot / 2.0;

  const char* modeName = (kMode == ModeDovetail) ? "dovetail" : "rect";

  if (lw)
  {
    lw->WriteLine((std::string("=== nx_chuck (") + modeName + ") ===").c_str());
    const std::string info =
        "bbox x[" + num(xmin) + "," + num(xmax) + "]  y[" + num(ymin) + "," + num(ymax) +
        "]  zmin=" + num(zmin) + "  slot=" + num(slot);
    lw->WriteLine(info.c_str());
    const std::string dims =
        "count=" + num(n) + "  wTop=" + num(kParams.wTop) +
        " wBot=" + num((kMode == ModeDovetail) ? kParams.wBot : kParams.wTop) +
        " h=" + num(kParams.height) + " L=" + num(kParams.length);
    lw->WriteLine(dims.c_str());
  }

  for (int i = 0; i < n; ++i)
  {
    const double cx = startX + i * slot;
    std::string err;
    bool ok = false;

    if (kMode == ModeDovetail)
    {
      ok = MakeDovetail(part, target, cx, cy, zmin,
                        kParams.wTop, kParams.wBot, kParams.length, kParams.height, err);
    }
    else
    {
      ok = MakeRect(part, target, cx, cy, zmin,
                    kParams.wTop, kParams.length, kParams.height, err);
    }

    if (ok)
    {
      if (lw) lw->WriteLine((std::string("  #") + num(i + 1) + " at cx=" + num(cx) + "  OK").c_str());
    }
    else
    {
      ++failures;
      if (lw) lw->WriteLine((std::string("  #") + num(i + 1) + " FAILED: " + err).c_str());
    }
  }

  if (lw)
  {
    lw->WriteLine((std::string("done: ") + num(n - failures) + " created, " + num(failures) + " failed").c_str());
  }
  if (retcod) *retcod = failures;
}

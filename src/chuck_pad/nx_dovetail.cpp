//------------------------------------------------------------------------------
// nx_dovetail — 燕尾夹持凸台生成器（v0.1）
//
// 与 nx_chuck_pad 的区别：截面是梯形（底宽 > 顶宽），用 ExtrudeBuilder 拉伸，
// 得到真正有倒扣的燕尾，而不是矩形方块。
//
// 几何约定：
//   - 截面画在 XZ 平面（y 固定），沿 Y 拉伸
//   - 顶面贴在零件底面 zmin，底面在 zmin - h（向下生长）
//   - 梯形：顶宽 wTop、底宽 wBot、高 h  → 侧面带斜度
//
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
#include <NXOpen/Features_ExtrudeBuilder.hxx>
#include <NXOpen/GeometricUtilities_Limits.hxx>
#include <NXOpen/GeometricUtilities_Extend.hxx>
#include <NXOpen/GeometricUtilities_BooleanOperation.hxx>
#include <NXOpen/ListingWindow.hxx>
#include <NXOpen/ugmath.hxx>
#include <NXOpen/NXException.hxx>

namespace {

  // ---- 参数：改这里 ----------------------------------------------------------
  struct DovetailParams
  {
    int    count;   // 燕尾数量
    double wTop;    // 顶宽（贴零件那一面）
    double wBot;    // 底宽（越宽越倒扣；等于 wTop 就是矩形）
    double height;  // 高度（向下生长）
    double length;  // 沿 Y 的拉伸长度
  };

  const DovetailParams kDovetail = {
    3,      // count
    20.0,   // wTop
    30.0,   // wBot
    10.0,   // height
    40.0    // length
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
    if (lw) lw->WriteLine("dovetail: no work part");
    if (retcod) *retcod = 1;
    return;
  }

  NXOpen::Body* target = FirstSolidBody(part);
  if (!target)
  {
    if (lw) lw->WriteLine("dovetail: no solid body in the work part");
    if (retcod) *retcod = 1;
    return;
  }

  NXOpen::Features::FeatureCollection* features = part->Features();
  if (!features)
  {
    if (lw) lw->WriteLine("dovetail: FeatureCollection unavailable");
    if (retcod) *retcod = 1;
    return;
  }

  double bbox[6] = { 0, 0, 0, 0, 0, 0 };
  if (UF_MODL_ask_bounding_box(target->Tag(), bbox) != 0)
  {
    if (lw) lw->WriteLine("dovetail: bounding box failed");
    if (retcod) *retcod = 1;
    return;
  }

  const double xmin = bbox[0], ymin = bbox[1], zmin = bbox[2];
  const double xmax = bbox[3], ymax = bbox[4];
  const double spanX = xmax - xmin;
  const double cy = (ymin + ymax) / 2.0;

  const int    n = (kDovetail.count > 0) ? kDovetail.count : 1;
  const double slot = spanX / n;
  const double startX = xmin + slot / 2.0;

  if (lw)
  {
    lw->WriteLine("=== dovetail v0.1 ===");
    const std::string info =
        "bbox x[" + num(xmin) + "," + num(xmax) + "]  slot=" + num(slot) +
        "  wTop=" + num(kDovetail.wTop) + " wBot=" + num(kDovetail.wBot) +
        " h=" + num(kDovetail.height);
    lw->WriteLine(info.c_str());
  }

  NXOpen::CurveCollection*     curves     = part->Curves();
  NXOpen::SectionCollection*   sections   = part->Sections();
  NXOpen::DirectionCollection* directions = part->Directions();

  const std::string halfLen = num(kDovetail.length / 2.0);

  for (int i = 0; i < n; ++i)
  {
    const double cx = startX + i * slot;

    NXOpen::Features::ExtrudeBuilder* eb = NULL;
    try
    {
      // 梯形四点：顶面贴 zmin，底面在 zmin - h
      NXOpen::Point3d p1(cx - kDovetail.wTop / 2.0, cy, zmin);
      NXOpen::Point3d p2(cx + kDovetail.wTop / 2.0, cy, zmin);
      NXOpen::Point3d p3(cx + kDovetail.wBot / 2.0, cy, zmin - kDovetail.height);
      NXOpen::Point3d p4(cx - kDovetail.wBot / 2.0, cy, zmin - kDovetail.height);

      NXOpen::Line* l1 = curves->CreateLine(p1, p2);
      NXOpen::Line* l2 = curves->CreateLine(p2, p3);
      NXOpen::Line* l3 = curves->CreateLine(p3, p4);
      NXOpen::Line* l4 = curves->CreateLine(p4, p1);

      std::vector<NXOpen::NXObject*> crvs;
      crvs.push_back(l1); crvs.push_back(l2); crvs.push_back(l3); crvs.push_back(l4);

      std::vector<NXOpen::Section*> secs;
      sections->CreateSectionsUsingCurves(
          crvs, NXOpen::SectionCollection::LoopOptionSeparate, 0.01, 0.01, 0.5, secs);

      if (secs.empty())
      {
        ++failures;
        if (lw) lw->WriteLine((std::string("  dt ") + num(i + 1) + " FAILED: no section from curves").c_str());
        continue;
      }

      eb = features->CreateExtrudeBuilder(NULL);
      eb->SetSection(secs[0]);

      NXOpen::Direction* dir = directions->CreateDirection(
          NXOpen::Point3d(0, 0, 0), NXOpen::Vector3d(0, 1, 0),
          NXOpen::SmartObject::UpdateOptionWithinModeling);
      eb->SetDirection(dir);

      eb->Limits()->StartExtend()->SetTrimType(NXOpen::GeometricUtilities::Extend::ExtendTypeValue);
      eb->Limits()->StartExtend()->SetValue(("-" + halfLen).c_str());
      eb->Limits()->EndExtend()->SetTrimType(NXOpen::GeometricUtilities::Extend::ExtendTypeValue);
      eb->Limits()->EndExtend()->SetValue(halfLen.c_str());

      eb->BooleanOperation()->SetType(
          NXOpen::GeometricUtilities::BooleanOperation::BooleanTypeUnite);
      std::vector<NXOpen::Body*> boolTargets;
      boolTargets.push_back(target);
      eb->BooleanOperation()->SetTargetBodies(boolTargets);

      NXOpen::Features::Feature* feat = eb->CommitFeature();
      eb->Destroy();
      eb = NULL;

      if (!feat) { ++failures; }
      else if (lw)
      {
        lw->WriteLine((std::string("  dt ") + num(i + 1) + " at cx=" + num(cx) + "  OK").c_str());
      }
    }
    catch (const NXOpen::NXException& e)
    {
      if (eb) { try { eb->Destroy(); } catch (...) {} }
      ++failures;
      if (lw)
      {
        lw->WriteLine((std::string("  dt ") + num(i + 1) + " FAILED: " + e.what()).c_str());
      }
    }
  }

  if (lw)
  {
    lw->WriteLine((std::string("done: ") + num(n - failures) + " created, " + num(failures) + " failed").c_str());
  }
  if (retcod) *retcod = failures;
}

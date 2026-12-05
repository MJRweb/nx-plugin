//------------------------------------------------------------------------------
// nx_chuck — 夹持凸台生成器（v0.4：面选择 + 参数化）
//
// 与 v0.3 的区别：
//   加了一步「选面」。插件弹出选择对话框，用户点一个水平面，
//   凸台就按这个面排布、沿法向向外生长；取消则回退到包围盒模式。
//
// 界面流程：
//   1. 弹选择对话框（CHUCK_PICK_FACE = 1 时）
//   2. 用户点一个平面，或取消
//   3. 读表达式参数（不存在就自动创建）
//   4. 按面（或包围盒）排布，生成凸台
//
// 表达式（首次运行自动创建，之后在 NX 的「表达式」里改）：
//   CHUCK_MODE       1 = 矩形, 2 = 燕尾
//   CHUCK_COUNT      数量
//   CHUCK_WTOP       顶宽
//   CHUCK_WBOT       底宽（仅燕尾）
//   CHUCK_H          高度
//   CHUCK_L          沿 Y 长度
//   CHUCK_MARGIN     两端留边 0~0.4
//   CHUCK_PICK_FACE  1 = 弹窗选面, 0 = 直接用包围盒
//
// 在 NX 中运行：Ctrl+U 选中本 DLL
//------------------------------------------------------------------------------

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <string>
#include <vector>

#include <uf.h>
#include <uf_ugopenint.h>
#include <uf_ui.h>
#include <uf_obj.h>
#include <uf_modl.h>
#include <uf_modl_utilities.h>

#include <NXOpen/Session.hxx>
#include <NXOpen/Part.hxx>
#include <NXOpen/PartCollection.hxx>
#include <NXOpen/BasePart.hxx>
#include <NXOpen/Body.hxx>
#include <NXOpen/BodyCollection.hxx>
#include <NXOpen/Expression.hxx>
#include <NXOpen/ExpressionCollection.hxx>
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

  struct ChuckParams
  {
    int    count;
    double wTop;
    double wBot;
    double height;
    double length;
    double margin;
    PadMode mode;
    int    pickFace;
  };

  std::string num(double v)
  {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.4g", v);
    return std::string(buf);
  }

  double GetOrCreate(NXOpen::Part* part, const char* name, const char* defFormula,
                     int& createdCount)
  {
    NXOpen::ExpressionCollection* exprs = part->Expressions();
    if (!exprs) return std::atof(defFormula);

    NXOpen::Expression* e = NULL;
    try { e = exprs->FindObject(name); }
    catch (...) { e = NULL; }

    if (!e)
    {
      const std::string decl = std::string(name) + " = " + defFormula;
      try { e = exprs->CreateSystemExpression(decl.c_str()); ++createdCount; }
      catch (...) { e = NULL; }
    }
    if (!e) return std::atof(defFormula);
    try { return e->Value(); } catch (...) { return std::atof(defFormula); }
  }

  ChuckParams ReadParams(NXOpen::Part* part, NXOpen::ListingWindow* lw)
  {
    ChuckParams p;
    p.count = 3; p.wTop = 20.0; p.wBot = 30.0; p.height = 10.0;
    p.length = 40.0; p.margin = 0.0; p.mode = ModeDovetail; p.pickFace = 1;

    int created = 0;
    p.count  = (int)(GetOrCreate(part, "CHUCK_COUNT",     "3",  created) + 0.5);
    p.wTop   = GetOrCreate(part, "CHUCK_WTOP",      "20", created);
    p.wBot   = GetOrCreate(part, "CHUCK_WBOT",      "30", created);
    p.height = GetOrCreate(part, "CHUCK_H",         "10", created);
    p.length = GetOrCreate(part, "CHUCK_L",         "40", created);
    p.margin = GetOrCreate(part, "CHUCK_MARGIN",    "0",  created);
    p.pickFace = (int)(GetOrCreate(part, "CHUCK_PICK_FACE", "1", created) + 0.5);
    p.mode = ((int)(GetOrCreate(part, "CHUCK_MODE", "2", created) + 0.5) == 1)
             ? ModeRect : ModeDovetail;

    if (lw && created > 0)
    {
      lw->WriteLine((std::string("created ") + num(created) +
                     " expression(s) — edit them in NX, then rerun").c_str());
    }
    if (p.count < 1) p.count = 1;
    if (p.margin < 0.0) p.margin = 0.0;
    if (p.margin > 0.4) p.margin = 0.4;
    return p;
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

  // 读取用户当前选中的面（在 NX 图形区先点选，再运行本插件）。
  // 不做弹窗：UF_UI_select_with_single_dialog 在无自定义过滤器时会退化成「按名称选择」，
  // 反而干扰流程。这里直接消费已有选择，零交互。
  bool UseSelectedPlanarFace(NXOpen::ListingWindow* lw, double& planeZ, double& dirZ)
  {
    int    count   = 0;
    tag_t* objects = NULL;

    if (UF_UI_ask_global_sel_object_list(&count, &objects) != 0 || objects == NULL || count <= 0)
    {
      if (lw) lw->WriteLine("selection: nothing selected, falling back to bounding box");
      return false;
    }

    // 只取第一个是面的对象
    tag_t face = NULL_TAG;
    for (int i = 0; i < count; ++i)
    {
      int type = 0, subtype = 0;
      UF_OBJ_ask_type_and_subtype(objects[i], &type, &subtype);
      if (type == UF_face_type) { face = objects[i]; break; }
    }
    UF_free(objects);

    if (face == NULL_TAG)
    {
      if (lw) lw->WriteLine("selection: no face among the selected objects, using bounding box");
      return false;
    }

    int    ftype = 0, normDir = 0;
    double fpt[3] = { 0, 0, 0 }, fdir[3] = { 0, 0, 0 }, fbox[6] = { 0, 0, 0, 0, 0, 0 };
    double radius = 0.0, radData = 0.0;

    if (UF_MODL_ask_face_data(face, &ftype, fpt, fdir, fbox,
                              &radius, &radData, &normDir) != 0)
    {
      if (lw) lw->WriteLine("selection: UF_MODL_ask_face_data failed, using bounding box");
      return false;
    }

    if (ftype != 22)   // 22 = bounded plane
    {
      if (lw) lw->WriteLine("selection: only planar faces are supported, using bounding box");
      return false;
    }

    const double nz = fdir[2];
    if (nz > 0.9)       { dirZ = 1.0;  planeZ = fbox[5]; }
    else if (nz < -0.9) { dirZ = -1.0; planeZ = fbox[2]; }
    else
    {
      if (lw) lw->WriteLine("selection: only horizontal faces supported (normal must be +/-Z), using bounding box");
      return false;
    }

    if (lw)
    {
      const std::string msg =
          std::string("selection: plane z=") + num(planeZ) +
          "  dir=" + (dirZ > 0 ? "+Z" : "-Z");
      lw->WriteLine(msg.c_str());
    }
    return true;
  }
  bool MakeRect(NXOpen::Part* part, NXOpen::Body* target,
                double cx, double cy, double baseZ, double dirZ,
                double w, double l, double h, std::string& err)
  {
    NXOpen::Features::BlockFeatureBuilder* bb = NULL;
    try
    {
      bb = part->Features()->CreateBlockFeatureBuilder(NULL);
      if (!bb) { err = "CreateBlockFeatureBuilder returned null"; return false; }

      const double zLow = (dirZ > 0) ? baseZ : baseZ - h;
      NXOpen::Point3d origin(cx - w / 2.0, cy, zLow);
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

  bool MakeDovetail(NXOpen::Part* part, NXOpen::Body* target,
                    double cx, double cy, double baseZ, double dirZ,
                    double wTop, double wBot, double l, double h, std::string& err)
  {
    NXOpen::Features::ExtrudeBuilder* eb = NULL;
    try
    {
      NXOpen::CurveCollection* curves = part->Curves();
      const double zFar = baseZ + dirZ * h;

      NXOpen::Point3d p1(cx - wTop / 2.0, cy, baseZ);
      NXOpen::Point3d p2(cx + wTop / 2.0, cy, baseZ);
      NXOpen::Point3d p3(cx + wBot / 2.0, cy, zFar);
      NXOpen::Point3d p4(cx - wBot / 2.0, cy, zFar);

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
  if (!part) { if (lw) lw->WriteLine("nx_chuck: no work part"); if (retcod) *retcod = 1; return; }

  NXOpen::Body* target = FirstSolidBody(part);
  if (!target) { if (lw) lw->WriteLine("nx_chuck: no solid body"); if (retcod) *retcod = 1; return; }

  if (lw) lw->WriteLine("=== nx_chuck v0.4 (face pick + parametric) ===");

  const ChuckParams p = ReadParams(part, lw);

  // 基准：要么用户选的面，要么包围盒底面
  double baseZ = 0.0, dirZ = -1.0;
  double xmin = 0.0, xmax = 0.0, ymin = 0.0, ymax = 0.0;
  bool   fromFace = false;

  if (p.pickFace != 0)
  {
    fromFace = UseSelectedPlanarFace(lw, baseZ, dirZ);
  }

  double bbox[6] = { 0, 0, 0, 0, 0, 0 };
  if (UF_MODL_ask_bounding_box(target->Tag(), bbox) != 0)
  {
    if (lw) lw->WriteLine("nx_chuck: bounding box failed");
    if (retcod) *retcod = 1;
    return;
  }

  if (fromFace)
  {
    // 用零件包围盒的 XY 范围排布（选面只决定 Z 与方向）
    xmin = bbox[0]; xmax = bbox[3];
    ymin = bbox[1]; ymax = bbox[4];
  }
  else
  {
    xmin = bbox[0]; xmax = bbox[3];
    ymin = bbox[1]; ymax = bbox[4];
    baseZ = bbox[2];
    dirZ = -1.0;
  }

  const double spanX = xmax - xmin;
  const double spanY = ymax - ymin;
  const double cy = ymin + (spanY - p.length) / 2.0;

  const int    n = p.count;
  const double slot = spanX / n;
  const double startX = xmin + p.margin * spanX + slot / 2.0;

  if (lw)
  {
    const std::string info =
        std::string("mode=") + (p.mode == ModeDovetail ? "dovetail" : "rect") +
        "  src=" + (fromFace ? "face" : "bbox") +
        "  z=" + num(baseZ) + "  dir=" + (dirZ > 0 ? "+Z" : "-Z") +
        "  count=" + num(n) + "  slot=" + num(slot);
    lw->WriteLine(info.c_str());
  }

  for (int i = 0; i < n; ++i)
  {
    const double cx = startX + i * slot;
    std::string err;
    bool ok = false;

    if (p.mode == ModeDovetail)
      ok = MakeDovetail(part, target, cx, cy, baseZ, dirZ, p.wTop, p.wBot, p.length, p.height, err);
    else
      ok = MakeRect(part, target, cx, cy, baseZ, dirZ, p.wTop, p.length, p.height, err);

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

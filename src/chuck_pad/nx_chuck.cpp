//------------------------------------------------------------------------------
// nx_chuck — 夹持凸台生成器（v0.6：先拉伸、后选择性布尔）
//
// 与 v0.5 的区别：
//   不再「拉伸时直接求和」。改为：
//     1. 拉伸成独立实体（BooleanTypeCreate），几何一定落地
//     2. 再由 CHUCK_BOOLEAN 决定要不要合成一个体
//       0 = 只拉伸，保留独立体（默认；便于目视检查、手动挑着合）
//       1 = 拉伸后立刻 Unite 到目标体
//
//   好处：布尔失败不会把整个特征回滚——几何已经在模型里了，用户自己在
//   NX 里选体求和即可。
//
// 坐标系：任意面 → 局部坐标系
//   n = 面法向（凸台高度方向，贴合面）
//   u = 排布方向（切向 1）
//   v = n × u（拉伸方向，与法向垂直）
//
// 表达式（首次运行自动创建）：
//   CHUCK_MODE       1 = 矩形, 2 = 燕尾
//   CHUCK_COUNT      数量
//   CHUCK_WTOP       顶宽（贴面侧）
//   CHUCK_WBOT       底宽（仅燕尾）
//   CHUCK_H          高度（沿 n）
//   CHUCK_L          长度（沿 v）
//   CHUCK_MARGIN     两端留边 0~0.4
//   CHUCK_PICK_FACE  1 = 弹窗选面, 0 = 包围盒
//   CHUCK_FLIP       1 = 沿 -n 生长
//   CHUCK_BOOLEAN    0 = 只拉伸（默认）, 1 = 拉伸后求和
//
// 在 NX 中运行：Ctrl+U 选中本 DLL
//------------------------------------------------------------------------------

#include <cstdio>
#include <cstring>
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
#include <NXOpen/Features_BooleanBuilder.hxx>
#include <NXOpen/GeometricUtilities_Limits.hxx>
#include <NXOpen/GeometricUtilities_Extend.hxx>
#include <NXOpen/GeometricUtilities_BooleanOperation.hxx>
#include <NXOpen/ListingWindow.hxx>
#include <NXOpen/ugmath.hxx>
#include <NXOpen/NXException.hxx>

namespace {

  enum PadMode { ModeRect, ModeDovetail };

  // ---------- 向量运算（Vector3d 无运算符重载） ----------
  NXOpen::Vector3d V(double x, double y, double z) { return NXOpen::Vector3d(x, y, z); }

  double Dot(const NXOpen::Vector3d& a, const NXOpen::Vector3d& b)
  { return a.X * b.X + a.Y * b.Y + a.Z * b.Z; }

  NXOpen::Vector3d Cross(const NXOpen::Vector3d& a, const NXOpen::Vector3d& b)
  { return V(a.Y * b.Z - a.Z * b.Y, a.Z * b.X - a.X * b.Z, a.X * b.Y - a.Y * b.X); }

  double Length(const NXOpen::Vector3d& a) { return std::sqrt(Dot(a, a)); }

  NXOpen::Vector3d Unit(const NXOpen::Vector3d& a)
  {
    const double len = Length(a);
    if (len < 1e-12) return V(0, 0, 0);
    return V(a.X / len, a.Y / len, a.Z / len);
  }

  struct Frame
  {
    NXOpen::Point3d  origin;
    NXOpen::Vector3d n, u, v;
    double uMin, uMax, vMin, vMax;
    double box[6];          // 面/体的轴对齐包围盒，旋转后重新投影用
    bool   valid;
    Frame() : uMin(0), uMax(0), vMin(0), vMax(0), valid(false)
    { box[0]=box[1]=box[2]=box[3]=box[4]=box[5]=0.0; }
  };

  NXOpen::Point3d Pt(const Frame& f, double du, double dn, double dv)
  {
    return NXOpen::Point3d(
        f.origin.X + f.u.X * du + f.n.X * dn + f.v.X * dv,
        f.origin.Y + f.u.Y * du + f.n.Y * dn + f.v.Y * dv,
        f.origin.Z + f.u.Z * du + f.n.Z * dn + f.v.Z * dv);
  }

  struct ChuckParams
  {
    int    count;
    double wTop, wBot, height, length, margin;
    PadMode mode;
    int    pickFace, flip, doBoolean;
    double angle;   // 面内旋转角（度），绕法向
    int    autofit; // 1 = 尺寸超出面时自动缩到 80%
    double draft;   // 燕尾斜角（度）；>0 时用它反算 WBOT，忽略 CHUCK_WBOT
  };

  std::string num(double v)
  {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.4g", v);
    return std::string(buf);
  }

  std::string PadName(const char* kind, int idx)
  {
    return std::string("CHUCK_") + kind + "_" + num((double)idx);
  }

  // 删除所有名字以 CHUCK_ 开头的特征（插件生成物）
  int CleanupChuckFeatures(NXOpen::Part* part, NXOpen::ListingWindow* lw)
  {
    NXOpen::Features::FeatureCollection* feats = part->Features();
    if (!feats) return 0;

    std::vector<NXOpen::Features::Feature*> hits;
    for (NXOpen::Features::FeatureCollection::iterator it = feats->begin();
         it != feats->end(); ++it)
    {
      NXOpen::Features::Feature* ft = *it;
      if (!ft) continue;
      try
      {
        const char* t = ft->Name().GetText();
        if (t && std::strncmp(t, "CHUCK_", 6) == 0) hits.push_back(ft);
      }
      catch (...) {}
    }

    int removed = 0;
    for (size_t i = 0; i < hits.size(); ++i)
    {
      if (UF_OBJ_delete_object(hits[i]->Tag()) == 0) ++removed;
    }
    if (lw)
      lw->WriteLine((std::string("cleanup: removed ") + num(removed) +
                     " of " + num((double)hits.size()) + " CHUCK_* features").c_str());
    return removed;
  }
  bool SetFormula(NXOpen::Part* part, const char* name, const char* formula)
  {
    try
    {
      NXOpen::Expression* e = part->Expressions()->FindObject(name);
      if (!e) return false;
      e->SetFormula(formula);
      return true;
    }
    catch (...) { return false; }
  }
  double GetOrCreate(NXOpen::Part* part, const char* name, const char* defFormula,
                     int& createdCount)
  {
    NXOpen::ExpressionCollection* exprs = part->Expressions();
    if (!exprs) return std::atof(defFormula);

    NXOpen::Expression* e = NULL;
    try { e = exprs->FindObject(name); } catch (...) { e = NULL; }

    if (!e)
    {
      const std::string decl = std::string(name) + " = " + defFormula;
      try { e = exprs->CreateSystemExpression(decl.c_str()); ++createdCount; }
      catch (...) { e = NULL; }
    }
    else
    {
      // 自愈：表达式存在但公式为空（常见于中途失败留下的空壳），补回默认值
      bool empty = false;
      try
      {
        NXOpen::NXString f = e->GetFormula();
        const char* t = f.GetText();
        empty = (t == NULL || t[0] == '\0');
      }
      catch (...) { empty = true; }

      if (empty)
      {
        try { e->SetFormula(defFormula); ++createdCount; }
        catch (...) {}
      }
    }
    if (!e) return std::atof(defFormula);
    try { return e->Value(); } catch (...) { return std::atof(defFormula); }
  }

  ChuckParams ReadParams(NXOpen::Part* part, NXOpen::ListingWindow* lw)
  {
    ChuckParams p;
    p.count = 3; p.wTop = 12.0; p.wBot = 18.0; p.height = 6.0;
    p.length = 20.0; p.margin = 0.0; p.mode = ModeDovetail;
    p.pickFace = 1; p.flip = 0; p.doBoolean = 0; p.angle = 0.0; p.autofit = 1; p.draft = 0.0;

    int created = 0;
    p.count     = (int)(GetOrCreate(part, "CHUCK_COUNT",     "3",  created) + 0.5);
    p.wTop      = GetOrCreate(part, "CHUCK_WTOP",      "12", created);
    p.wBot      = GetOrCreate(part, "CHUCK_WBOT",      "18", created);
    p.height    = GetOrCreate(part, "CHUCK_H",         "6",  created);
    p.length    = GetOrCreate(part, "CHUCK_L",         "20", created);
    p.margin    = GetOrCreate(part, "CHUCK_MARGIN",    "0",  created);
    p.pickFace  = (int)(GetOrCreate(part, "CHUCK_PICK_FACE", "1", created) + 0.5);
    p.flip      = (int)(GetOrCreate(part, "CHUCK_FLIP",      "0", created) + 0.5);
    p.doBoolean = (int)(GetOrCreate(part, "CHUCK_BOOLEAN",   "0", created) + 0.5);
    p.angle     = GetOrCreate(part, "CHUCK_ANGLE",     "0",  created);
    p.autofit   = (int)(GetOrCreate(part, "CHUCK_AUTOFIT", "1", created) + 0.5);
    p.draft     = GetOrCreate(part, "CHUCK_DRAFT", "0", created);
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

  int InitSelectFace(UF_UI_selection_p_t select, void* /*userData*/)
  {
    UF_UI_mask_t mask;
    mask.object_type    = UF_face_type;
    mask.object_subtype = UF_all_subtype;
    mask.solid_type     = 0;
    const int rc = UF_UI_set_sel_mask(
        select, UF_UI_SEL_MASK_CLEAR_AND_ENABLE_SPECIFIC, 1, &mask);
    return (rc == 0) ? UF_UI_SEL_SUCCESS : UF_UI_SEL_FAILURE;
  }

  void ProjectBoxToFrame(const double box[6], Frame& f)
  {
    f.uMin = f.uMax = f.vMin = f.vMax = 0.0;
    bool first = true;
    for (int i = 0; i < 8; ++i)
    {
      const double x = (i & 1) ? box[3] : box[0];
      const double y = (i & 2) ? box[4] : box[1];
      const double z = (i & 4) ? box[5] : box[2];
      const NXOpen::Vector3d d(x - f.origin.X, y - f.origin.Y, z - f.origin.Z);
      const double pu = Dot(d, f.u), pv = Dot(d, f.v);
      if (first) { f.uMin = f.uMax = pu; f.vMin = f.vMax = pv; first = false; }
      else
      {
        if (pu < f.uMin) f.uMin = pu;
        if (pu > f.uMax) f.uMax = pu;
        if (pv < f.vMin) f.vMin = pv;
        if (pv > f.vMax) f.vMax = pv;
      }
    }
  }

  bool BuildFrameFromFace(tag_t face, double flipSign, Frame& f,
                          NXOpen::ListingWindow* lw)
  {
    int    ftype = 0, normDir = 0;
    double fpt[3] = { 0, 0, 0 }, fdir[3] = { 0, 0, 0 }, fbox[6] = { 0, 0, 0, 0, 0, 0 };
    double radius = 0.0, radData = 0.0;

    if (UF_MODL_ask_face_data(face, &ftype, fpt, fdir, fbox,
                              &radius, &radData, &normDir) != 0)
    { if (lw) lw->WriteLine("face: ask_face_data failed"); return false; }

    NXOpen::Vector3d n = Unit(V(fdir[0], fdir[1], fdir[2]));
    if (Length(n) < 1e-9) { if (lw) lw->WriteLine("face: degenerate normal"); return false; }
    if (flipSign < 0) n = V(-n.X, -n.Y, -n.Z);

    NXOpen::Vector3d ref = (std::fabs(n.Z) < 0.9) ? V(0, 0, 1) : V(1, 0, 0);
    NXOpen::Vector3d u = Unit(Cross(n, ref));
    if (Length(u) < 1e-9) { ref = V(0, 1, 0); u = Unit(Cross(n, ref)); }
    if (Length(u) < 1e-9) { if (lw) lw->WriteLine("face: cannot build tangent frame"); return false; }

    const NXOpen::Vector3d v = Unit(Cross(n, u));

    const NXOpen::Point3d c((fbox[0] + fbox[3]) / 2.0,
                            (fbox[1] + fbox[4]) / 2.0,
                            (fbox[2] + fbox[5]) / 2.0);
    const NXOpen::Vector3d toC(c.X - fpt[0], c.Y - fpt[1], c.Z - fpt[2]);
    const double t = Dot(toC, n);

    f.origin = NXOpen::Point3d(fpt[0] + n.X * t, fpt[1] + n.Y * t, fpt[2] + n.Z * t);
    f.n = n; f.u = u; f.v = v; f.valid = true;
    for (int i = 0; i < 6; ++i) f.box[i] = fbox[i];
    ProjectBoxToFrame(fbox, f);

    if (lw)
    {
      lw->WriteLine((std::string("face: type=") + num(ftype) +
          "  n=(" + num(n.X) + "," + num(n.Y) + "," + num(n.Z) + ")" +
          "  u=(" + num(u.X) + "," + num(u.Y) + "," + num(u.Z) + ")" +
          "  v=(" + num(v.X) + "," + num(v.Y) + "," + num(v.Z) + ")").c_str());
      lw->WriteLine((std::string("face: span u=") + num(f.uMax - f.uMin) +
                     "  v=" + num(f.vMax - f.vMin)).c_str());
    }
    return true;
  }

  void BuildFrameFromBoundingBox(const double bbox[6], Frame& f)
  {
    f.origin = NXOpen::Point3d((bbox[0] + bbox[3]) / 2.0,
                               (bbox[1] + bbox[4]) / 2.0,
                               bbox[2]);
    f.n = V(0, 0, -1); f.u = V(1, 0, 0); f.v = V(0, 1, 0);
    f.uMin = bbox[0] - f.origin.X; f.uMax = bbox[3] - f.origin.X;
    f.vMin = bbox[1] - f.origin.Y; f.vMax = bbox[4] - f.origin.Y;
    f.valid = true;
    for (int i = 0; i < 6; ++i) f.box[i] = bbox[i];
  }

  // 绕法向旋转 u/v（面内转角），旋转后按新轴重新投影包围盒
  void RotateFrameAroundNormal(Frame& f, double deg)
  {
    if (std::fabs(deg) < 1e-9 || !f.valid) return;

    const double th = deg * 3.14159265358979323846 / 180.0;
    const double c  = std::cos(th);
    const double s  = std::sin(th);
    const NXOpen::Vector3d u0 = f.u;
    const NXOpen::Vector3d v0 = f.v;

    f.u = Unit(V(u0.X * c + v0.X * s, u0.Y * c + v0.Y * s, u0.Z * c + v0.Z * s));
    f.v = Unit(V(-u0.X * s + v0.X * c, -u0.Y * s + v0.Y * c, -u0.Z * s + v0.Z * c));

    ProjectBoxToFrame(f.box, f);
  }

  bool PickPlanarFaceByDialog(NXOpen::ListingWindow* lw, tag_t& outFace)
  {
    tag_t  face = NULL_TAG;
    int    response = 0;
    double cursor[3] = { 0, 0, 0 };
    tag_t  view = NULL_TAG;

    const int rc = UF_UI_select_with_single_dialog(
        (char*)"Select any face (pads align to its normal)",
        (char*)"Chuck Pad",
        UF_UI_SEL_SCOPE_WORK_PART,
        InitSelectFace, NULL,
        &response, &face, cursor, &view);

    if (rc != 0 || response != UF_UI_OBJECT_SELECTED || face == NULL_TAG)
    { if (lw) lw->WriteLine("pick: cancelled -> bounding box"); return false; }
    outFace = face;
    return true;
  }

  // 拉伸完成后，按需对目标体求和（失败不回滚几何）
  bool ApplyBoolean(NXOpen::Part* part, NXOpen::Body* target,
                    NXOpen::Features::Feature* feat, std::string& err)
  {
    if (!feat) { err = "no feature"; return false; }
    std::vector<NXOpen::Body*> bodies;
    try { bodies = feat->GetBodies(); } catch (...) { bodies.clear(); }
    if (bodies.empty()) { err = "feature produced no body"; return false; }

    NXOpen::Features::BooleanBuilder* bb = NULL;
    try
    {
      bb = part->Features()->CreateBooleanBuilder(NULL);
      if (!bb) { err = "CreateBooleanBuilder returned null"; return false; }
      bb->SetOperation(NXOpen::Features::Feature::BooleanTypeUnite);
      bb->SetTarget(target);
      bb->SetTool(bodies[0]);
      NXOpen::Features::Feature* bf = bb->CommitFeature();
      bb->Destroy();
      if (!bf) { err = "boolean commit returned null (body kept standalone)"; return false; }
      return true;
    }
    catch (const NXOpen::NXException& e)
    {
      if (bb) { try { bb->Destroy(); } catch (...) {} }
      err = std::string("boolean failed: ") + e.what() + " (body kept standalone)";
      return false;
    }
  }

  // 矩形：先 Create，再按需布尔
  bool MakeRect(NXOpen::Part* part, NXOpen::Body* target, const Frame& f,
                double du, double w, double l, double h, bool doBoolean, int index,
                std::string& err)
  {
    NXOpen::Features::BlockFeatureBuilder* bb = NULL;
    try
    {
      bb = part->Features()->CreateBlockFeatureBuilder(NULL);
      if (!bb) { err = "CreateBlockFeatureBuilder returned null"; return false; }

      bb->SetOrientation(f.u, f.v);
      const NXOpen::Point3d origin = Pt(f, du - w / 2.0, 0.0, -l / 2.0);
      bb->SetOriginAndLengths(origin, num(w).c_str(), num(l).c_str(), num(h).c_str());
      bb->SetBooleanType(NXOpen::Features::Feature::BooleanTypeCreate);

      NXOpen::Features::Feature* feat = bb->CommitFeature();
      bb->Destroy();
      bb = NULL;
      if (!feat) { err = "CommitFeature returned null"; return false; }
      try { feat->SetName(PadName("RECT", index).c_str()); } catch (...) {}

      if (doBoolean) return ApplyBoolean(part, target, feat, err);
      return true;
    }
    catch (const NXOpen::NXException& e)
    {
      if (bb) { try { bb->Destroy(); } catch (...) {} }
      err = e.what();
      return false;
    }
  }

  // 燕尾：梯形截面在 n-u 平面，沿 v 拉伸；先 Create，再按需布尔
  bool MakeDovetail(NXOpen::Part* part, NXOpen::Body* target, const Frame& f,
                    double du, double wTop, double wBot, double l, double h,
                    bool doBoolean, int index, std::string& err)
  {
    NXOpen::Features::ExtrudeBuilder* eb = NULL;
    try
    {
      NXOpen::CurveCollection* curves = part->Curves();

      const NXOpen::Point3d p1 = Pt(f, du - wTop / 2.0, 0.0, 0.0);
      const NXOpen::Point3d p2 = Pt(f, du + wTop / 2.0, 0.0, 0.0);
      const NXOpen::Point3d p3 = Pt(f, du + wBot / 2.0, h,    0.0);
      const NXOpen::Point3d p4 = Pt(f, du - wBot / 2.0, h,    0.0);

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
          NXOpen::Point3d(0, 0, 0), f.v,
          NXOpen::SmartObject::UpdateOptionWithinModeling);
      eb->SetDirection(dir);

      const std::string half = num(l / 2.0);
      eb->Limits()->StartExtend()->SetTrimType(NXOpen::GeometricUtilities::Extend::ExtendTypeValue);
      eb->Limits()->StartExtend()->SetValue(("-" + half).c_str());
      eb->Limits()->EndExtend()->SetTrimType(NXOpen::GeometricUtilities::Extend::ExtendTypeValue);
      eb->Limits()->EndExtend()->SetValue(half.c_str());

      // 先只拉伸，不求和
      eb->BooleanOperation()->SetType(
          NXOpen::GeometricUtilities::BooleanOperation::BooleanTypeCreate);

      NXOpen::Features::Feature* feat = eb->CommitFeature();
      eb->Destroy();
      eb = NULL;
      if (!feat) { err = "CommitFeature returned null"; return false; }
      try { feat->SetName(PadName("DT", index).c_str()); } catch (...) {}

      if (doBoolean) return ApplyBoolean(part, target, feat, err);
      return true;
    }
    catch (const NXOpen::NXException& e)
    {
      if (eb) { try { eb->Destroy(); } catch (...) {} }
      err = e.what();
      return false;
    }
  }
  // 自测：设 undo 基准 → 依次测 0/30/90 度 → 每次撤销 → 最后整体回退到测试前
  void RunSelfTest(NXOpen::Session* session, NXOpen::Part* part,
                   NXOpen::Body* target, NXOpen::ListingWindow* lw)
  {
    const char* kNames[] = {
      "CHUCK_MODE","CHUCK_COUNT","CHUCK_WTOP","CHUCK_WBOT","CHUCK_H",
      "CHUCK_L","CHUCK_MARGIN","CHUCK_PICK_FACE","CHUCK_FLIP",
      "CHUCK_BOOLEAN","CHUCK_ANGLE","CHUCK_SELFTEST"
    };
    const int kNum = 12;

    std::string orig[12];
    for (int i = 0; i < kNum; ++i)
    {
      try
      {
        NXOpen::Expression* e = part->Expressions()->FindObject(kNames[i]);
        if (e) orig[i] = e->GetFormula().GetText();
      }
      catch (...) {}
    }

    const NXOpen::Session::UndoMarkId markBase = session->SetUndoMark(
        NXOpen::Session::MarkVisibilityInvisible, "chuck_selftest_base");

    // 强制走包围盒、不布尔，避免弹窗和布尔噪声
    SetFormula(part, "CHUCK_PICK_FACE", "0");
    SetFormula(part, "CHUCK_BOOLEAN",  "0");
    SetFormula(part, "CHUCK_COUNT",    "3");

    double bbox[6] = { 0, 0, 0, 0, 0, 0 };
    if (UF_MODL_ask_bounding_box(target->Tag(), bbox) != 0)
    {
      if (lw) lw->WriteLine("selftest: bounding box failed");
      return;
    }

    const double angles[] = { 0.0, 30.0, 90.0 };
    for (int a = 0; a < 3; ++a)
    {
      SetFormula(part, "CHUCK_ANGLE", num(angles[a]).c_str());

      const NXOpen::Session::UndoMarkId markCase = session->SetUndoMark(
          NXOpen::Session::MarkVisibilityInvisible, "chuck_selftest_case");

      ChuckParams p = ReadParams(part, lw);

      Frame f;
      BuildFrameFromBoundingBox(bbox, f);
      RotateFrameAroundNormal(f, p.angle);

      const double spanU = f.uMax - f.uMin;
      const double slot  = spanU / p.count;
      const double startU = f.uMin + slot / 2.0;

      int ok = 0;
      for (int i = 0; i < p.count; ++i)
      {
        std::string err;
        if (MakeDovetail(part, target, f, startU + i * slot,
                         p.wTop, p.wBot, p.length, p.height, false, i + 1, err))
          ++ok;
        else if (lw)
          lw->WriteLine((std::string("  case fail: ") + err).c_str());
      }

      if (lw)
      {
        lw->WriteLine((std::string("selftest angle=") + num(angles[a]) +
            "  u=(" + num(f.u.X) + "," + num(f.u.Y) + "," + num(f.u.Z) + ")" +
            "  v=(" + num(f.v.X) + "," + num(f.v.Y) + "," + num(f.v.Z) + ")" +
            "  created=" + num(ok) + "/" + num(p.count)).c_str());
      }

      session->UndoToMark(markCase, "chuck_selftest_case");
    }

    // 整体回退到测试前（连同表达式改动一起撤销）
    session->UndoToMark(markBase, "chuck_selftest_base");

    // 保险：把表达式显式写回原值
    for (int i = 0; i < kNum; ++i)
    {
      if (!orig[i].empty()) SetFormula(part, kNames[i], orig[i].c_str());
    }

    if (lw) lw->WriteLine("selftest: DONE, model and expressions restored");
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

  if (lw) lw->WriteLine("=== nx_chuck v0.8 (any face, rotatable frame, selftest) ===");

  {
    int stCreated = 0;
    const int selftest = (int)(GetOrCreate(part, "CHUCK_SELFTEST", "0", stCreated) + 0.5);
    if (selftest != 0)
    {
      if (lw) lw->WriteLine("selftest mode: will restore the model when finished");
      RunSelfTest(session, part, target, lw);
      if (retcod) *retcod = 0;
      return;
    }
  }

  {
    int clCreated = 0;
    const int cleanup = (int)(GetOrCreate(part, "CHUCK_CLEANUP", "0", clCreated) + 0.5);
    if (cleanup != 0)
    {
      const int n = CleanupChuckFeatures(part, lw);
      try { SetFormula(part, "CHUCK_CLEANUP", "0"); } catch (...) {}
      if (lw) lw->WriteLine("cleanup mode: done, CHUCK_CLEANUP reset to 0");
      if (retcod) *retcod = (n >= 0) ? 0 : 1;
      return;
    }
  }

  ChuckParams p = ReadParams(part, lw);

  double bbox[6] = { 0, 0, 0, 0, 0, 0 };
  if (UF_MODL_ask_bounding_box(target->Tag(), bbox) != 0)
  {
    if (lw) lw->WriteLine("nx_chuck: bounding box failed");
    if (retcod) *retcod = 1;
    return;
  }

  Frame frame;
  bool  fromFace = false;

  if (p.pickFace != 0)
  {
    tag_t face = NULL_TAG;
    if (PickPlanarFaceByDialog(lw, face))
      fromFace = BuildFrameFromFace(face, (p.flip != 0) ? -1.0 : 1.0, frame, lw);
  }

  if (!fromFace)
  {
    BuildFrameFromBoundingBox(bbox, frame);
    if (lw) lw->WriteLine("frame: bounding box, n=(0,0,-1) u=(1,0,0) v=(0,1,0)");
  }

  // 面内旋转：CHUCK_ANGLE（度），绕法向转 u/v。0 = 自动正交基准
  if (std::fabs(p.angle) > 1e-9)
  {
    RotateFrameAroundNormal(frame, p.angle);
    if (lw)
    {
      lw->WriteLine((std::string("frame: rotated ") + num(p.angle) + " deg  u=(" +
          num(frame.u.X) + "," + num(frame.u.Y) + "," + num(frame.u.Z) + ")  v=(" +
          num(frame.v.X) + "," + num(frame.v.Y) + "," + num(frame.v.Z) + ")").c_str());
    }
  }

  const double spanU = frame.uMax - frame.uMin;
  const int    n = p.count;
  const double slot = spanU / n;
  const double startU = frame.uMin + p.margin * spanU + slot / 2.0;


  // 斜角优先：CHUCK_DRAFT > 0 时用「顶宽 + 高度 + 斜角」反算底宽
  if (p.draft > 0.1 && p.height > 1e-9)
  {
    const double rad = p.draft * 3.14159265358979323846 / 180.0;
    p.wBot = p.wTop + 2.0 * p.height * std::tan(rad);
  }

  // 自动适配：尺寸超出可用空间时按比例缩到 80%，避免一上来就撑满整面
  {
    const double spanVraw = frame.vMax - frame.vMin;
    if (p.autofit != 0)
    {
      const double maxW = slot * 0.8;
      if (p.wBot > maxW && p.wBot > 1e-9)
      {
        const double k = maxW / p.wBot;
        p.wBot *= k;
        p.wTop *= k;
      }
      const double maxL = spanVraw * 0.8;
      if (p.length > maxL) p.length = maxL;
    }
  }
  if (lw)
  {
    lw->WriteLine((std::string("mode=") + (p.mode == ModeDovetail ? "dovetail" : "rect") +
        "  src=" + (fromFace ? "face" : "bbox") +
        "  angle=" + num(p.angle) +
        "  boolean=" + (p.doBoolean ? "unite" : "off") +
        "  slot=" + num(slot) + "  count=" + num(n)).c_str());

    const double spanV = frame.vMax - frame.vMin;
    const double padW  = (p.mode == ModeDovetail) ? p.wBot : p.wTop;
    const double draftDeg = (p.height > 1e-9)
        ? (std::atan((p.wBot - p.wTop) / 2.0 / p.height) * 180.0 / 3.14159265358979323846)
        : 0.0;
    lw->WriteLine((std::string("pad: W=") + num(p.wTop) + "~" + num(padW) +
        "  H=" + num(p.height) + "  L=" + num(p.length) +
        "  draft=" + num(draftDeg) + "deg" +
        "   |  face  U=" + num(spanU) + " V=" + num(spanV) +
        "   |  coverage  width " + num(100.0 * padW / (spanU > 1e-9 ? spanU : 1.0)) + "%" +
        "  length " + num(100.0 * p.length / (spanV > 1e-9 ? spanV : 1.0)) + "%").c_str());
  }

  for (int i = 0; i < n; ++i)
  {
    const double du = startU + i * slot;
    std::string err;
    bool ok = false;

    if (p.mode == ModeDovetail)
      ok = MakeDovetail(part, target, frame, du, p.wTop, p.wBot, p.length, p.height,
                        p.doBoolean != 0, i + 1, err);
    else
      ok = MakeRect(part, target, frame, du, p.wTop, p.length, p.height,
                    p.doBoolean != 0, i + 1, err);

    if (ok)
    {
      if (lw) lw->WriteLine((std::string("  #") + num(i + 1) + " at u=" + num(du) + "  OK").c_str());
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
    if (p.doBoolean == 0)
      lw->WriteLine("note: bodies are standalone — select them and Unite manually, or set CHUCK_BOOLEAN=1");
  }
  if (retcod) *retcod = failures;
}

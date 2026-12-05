//------------------------------------------------------------------------------
// nx_chuck_ui — 夹持凸台生成器（对话框版 v1.0）
//
// 与 nx_chuck.cpp 的区别：
//   参数从 Block UI Styler 对话框读，不再依赖 NX 表达式。
//   对话框定义在 ChuckPad.dlx（与 DLL 同目录，或 $UGII_USER_DIR/application）
//
// 控件（Block ID 必须与 dlx 一致）：
//   faceSel    Face Collector  「基准面」
//   dTop       Double          「顶宽」
//   dBot       Double          「底宽」
//   dHeight    Double          「高度」
//   dLength    Double          「长度」
//   dCount     Double          「数量」
//   dAngle     Double          「面内角度」
//   tDovetail  Toggle          「燕尾（否则矩形）」
//   tBoolean   Toggle          「自动求和」
//   tAutofit   Toggle          「自动适配尺寸」
//
// 在 NX 中运行：Ctrl+U 选中本 DLL
//------------------------------------------------------------------------------

#include <cstdio>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>

#include <uf.h>
#include <uf_ugopenint.h>
#include <uf_obj.h>
#include <uf_modl.h>
#include <uf_modl_utilities.h>

#include <NXOpen/Session.hxx>
#include <NXOpen/Part.hxx>
#include <NXOpen/PartCollection.hxx>
#include <NXOpen/BasePart.hxx>
#include <NXOpen/Body.hxx>
#include <NXOpen/BodyCollection.hxx>
#include <NXOpen/Face.hxx>
#include <NXOpen/UI.hxx>
#include <NXOpen/NXMessageBox.hxx>
#include <NXOpen/Callback.hxx>
#include <NXOpen/NXException.hxx>
#include <NXOpen/CurveCollection.hxx>
#include <NXOpen/Line.hxx>
#include <NXOpen/Section.hxx>
#include <NXOpen/SectionCollection.hxx>
#include <NXOpen/Direction.hxx>
#include <NXOpen/DirectionCollection.hxx>
#include <NXOpen/SmartObject.hxx>
#include <NXOpen/NXObjectManager.hxx>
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
#include <NXOpen/BlockStyler_SpecifyOrientation.hxx>
#include <NXOpen/BlockStyler_SpecifyPoint.hxx>
#include <NXOpen/BlockStyler_SpecifyVector.hxx>
#include <NXOpen/BlockStyler_BlockDialog.hxx>
#include <NXOpen/BlockStyler_UIBlock.hxx>
#include <NXOpen/BlockStyler_PropertyList.hxx>

using namespace NXOpen;
using namespace NXOpen::BlockStyler;

#define PI_D 3.14159265358979323846

namespace {

  // ---------------- 向量工具 ----------------
  Vector3d V(double x, double y, double z) { return Vector3d(x, y, z); }
  double Dot(const Vector3d& a, const Vector3d& b) { return a.X*b.X + a.Y*b.Y + a.Z*b.Z; }
  Vector3d Cross(const Vector3d& a, const Vector3d& b)
  { return V(a.Y*b.Z - a.Z*b.Y, a.Z*b.X - a.X*b.Z, a.X*b.Y - a.Y*b.X); }
  double Len(const Vector3d& a) { return std::sqrt(Dot(a, a)); }
  Vector3d Norm(const Vector3d& a)
  {
    const double l = Len(a);
    if (l < 1e-12) return V(0,0,0);
    return V(a.X/l, a.Y/l, a.Z/l);
  }

  struct Frame
  {
    Point3d origin;
    Vector3d n, u, v;
    double uMin, uMax, vMin, vMax;
    double box[6];
    bool valid;
    Frame() : uMin(0), uMax(0), vMin(0), vMax(0), valid(false)
    { box[0]=box[1]=box[2]=box[3]=box[4]=box[5]=0.0; }
  };

  Point3d Pt(const Frame& f, double du, double dn, double dv)
  {
    return Point3d(f.origin.X + f.u.X*du + f.n.X*dn + f.v.X*dv,
                   f.origin.Y + f.u.Y*du + f.n.Y*dn + f.v.Y*dv,
                   f.origin.Z + f.u.Z*du + f.n.Z*dn + f.v.Z*dv);
  }

  std::string num(double v)
  {
    char b[64]; std::snprintf(b, sizeof(b), "%.4g", v); return std::string(b);
  }

  // 预览创建的特征标签；下次刷新前先删掉，保证数量/形状变化时不留残骸
  std::vector<tag_t> gPreviewTags;
  bool gIsPreview = false;   // 预览生成的特征名带 _PREV_ 前缀

  void ClearPreviewTags()
  {
    {
      Session* sL = Session::GetSession();
      ListingWindow* lwL = sL ? sL->ListingWindow() : NULL;
      if (lwL) lwL->WriteLine("---------- CLEANUP START ----------");
    }
    // 1) 按记录的 tag 删
    int killedByTag = 0;
    for (size_t i = 0; i < gPreviewTags.size(); ++i)
      if (gPreviewTags[i] != NULL_TAG) { try { if (UF_OBJ_delete_object(gPreviewTags[i]) == 0) ++killedByTag; } catch (...) {} }
    gPreviewTags.clear();
    {
      Session* sT = Session::GetSession();
      ListingWindow* lwT = sT ? sT->ListingWindow() : NULL;
      if (lwT) lwT->WriteLine((std::string("CLEANUP byTag killed=") + std::to_string((long long)killedByTag) + " recorded=" + std::to_string((long long)gPreviewTags.size())).c_str());
    }

    // 2) 兜底：遍历 part 里所有特征，删掉名字以 CHUCK_PREV 开头的
    Session* s = Session::GetSession();
    Part* p = s ? s->Parts()->Work() : NULL;
    if (!p) return;
    ListingWindow* lwK = s->ListingWindow();
    if (lwK && !lwK->IsOpen()) lwK->Open();
    tag_t obj = NULL_TAG;
    int killed = 0;
    int scanned = 0;
    while (UF_OBJ_cycle_objs_in_part(p->Tag(), UF_feature_type, &obj) == 0 && obj != NULL_TAG)
    {
      ++scanned;
      std::string nmStr;
      try {
        TaggedObject* o = NXObjectManager::Get(obj);
        Features::Feature* ft = dynamic_cast<Features::Feature*>(o);
        if (ft) { NXString ns = ft->Name(); const char* np = ns.GetText(); if (np) nmStr = np; }
      } catch (...) {}
      if (lwK) lwK->WriteLine((std::string("feat: ") + (nmStr.empty() ? std::string("(noname)") : nmStr)).c_str());
      if (nmStr.size() >= 4 && nmStr.compare(0, 4, "PRE_") == 0)
      {
        if (UF_OBJ_delete_object(obj) == 0) ++killed;
      }
    }
    if (lwK) lwK->WriteLine((std::string("---------- CLEANUP END scanned=") + std::to_string((long long)scanned) + " killed=" + std::to_string((long long)killed) + " ----------").c_str());
  }
  void ProjectBox(const double box[6], Frame& f)
  {
    f.uMin = f.uMax = f.vMin = f.vMax = 0.0;
    bool first = true;
    for (int i = 0; i < 8; ++i)
    {
      const double x = (i & 1) ? box[3] : box[0];
      const double y = (i & 2) ? box[4] : box[1];
      const double z = (i & 4) ? box[5] : box[2];
      const Vector3d d(x - f.origin.X, y - f.origin.Y, z - f.origin.Z);
      const double pu = Dot(d, f.u), pv = Dot(d, f.v);
      if (first) { f.uMin = f.uMax = pu; f.vMin = f.vMax = pv; first = false; }
      else
      {
        if (pu < f.uMin) f.uMin = pu; if (pu > f.uMax) f.uMax = pu;
        if (pv < f.vMin) f.vMin = pv; if (pv > f.vMax) f.vMax = pv;
      }
    }
  }

  bool BuildFrameFromFace(TaggedObject* obj, double flipSign, Frame& f, ListingWindow* lw)
  {
    Face* face = dynamic_cast<Face*>(obj);
    if (!face) { if (lw) lw->WriteLine("frame: selection is not a face"); return false; }

    int    ftype = 0, normDir = 0;
    double fpt[3] = {0,0,0}, fdir[3] = {0,0,0}, fbox[6] = {0,0,0,0,0,0};
    double radius = 0.0, radData = 0.0;

    if (UF_MODL_ask_face_data(face->Tag(), &ftype, fpt, fdir, fbox,
                              &radius, &radData, &normDir) != 0)
    { if (lw) lw->WriteLine("frame: ask_face_data failed"); return false; }

    Vector3d n = Norm(V(fdir[0], fdir[1], fdir[2]));
    if (Len(n) < 1e-9) { if (lw) lw->WriteLine("frame: degenerate normal"); return false; }
    if (flipSign < 0) n = V(-n.X, -n.Y, -n.Z);

    Vector3d ref = (std::fabs(n.Z) < 0.9) ? V(0,0,1) : V(1,0,0);
    Vector3d u = Norm(Cross(n, ref));
    if (Len(u) < 1e-9) { ref = V(0,1,0); u = Norm(Cross(n, ref)); }
    if (Len(u) < 1e-9) { if (lw) lw->WriteLine("frame: no tangent"); return false; }
    const Vector3d v = Norm(Cross(n, u));

    const Point3d c((fbox[0]+fbox[3])/2.0, (fbox[1]+fbox[4])/2.0, (fbox[2]+fbox[5])/2.0);
    const Vector3d toC(c.X - fpt[0], c.Y - fpt[1], c.Z - fpt[2]);
    const double t = Dot(toC, n);

    f.origin = Point3d(fpt[0] + n.X*t, fpt[1] + n.Y*t, fpt[2] + n.Z*t);
    f.n = n; f.u = u; f.v = v; f.valid = true;
    for (int i = 0; i < 6; ++i) f.box[i] = fbox[i];
    ProjectBox(fbox, f);
    return true;
  }

  void BuildFrameFromBBox(const double bbox[6], Frame& f)
  {
    f.origin = Point3d((bbox[0]+bbox[3])/2.0, (bbox[1]+bbox[4])/2.0, bbox[2]);
    f.n = V(0,0,-1); f.u = V(1,0,0); f.v = V(0,1,0);
    f.uMin = bbox[0]-f.origin.X; f.uMax = bbox[3]-f.origin.X;
    f.vMin = bbox[1]-f.origin.Y; f.vMax = bbox[4]-f.origin.Y;
    f.valid = true;
    for (int i = 0; i < 6; ++i) f.box[i] = bbox[i];
  }

  void RotateFrame(Frame& f, double deg)
  {
    if (std::fabs(deg) < 1e-9 || !f.valid) return;
    const double th = deg * PI_D / 180.0, c = std::cos(th), s = std::sin(th);
    const Vector3d u0 = f.u, v0 = f.v;
    f.u = Norm(V(u0.X*c + v0.X*s, u0.Y*c + v0.Y*s, u0.Z*c + v0.Z*s));
    f.v = Norm(V(-u0.X*s + v0.X*c, -u0.Y*s + v0.Y*c, -u0.Z*s + v0.Z*c));
    ProjectBox(f.box, f);
  }

  Body* FirstSolidBody(Part* part)
  {
    if (!part) return NULL;
    BodyCollection* bodies = part->Bodies();
    if (!bodies) return NULL;
    for (BodyCollection::iterator it = bodies->begin(); it != bodies->end(); ++it)
      if (*it && (*it)->IsSolidBody()) return *it;
    return NULL;
  }

  bool ApplyBoolean(Part* part, Body* target, Features::Feature* feat, int boolType, std::string& err)
  {
    if (!feat) { err = "no feature"; return false; }
    if (boolType == 0) return true;   // 只创建，不做布尔
    Features::Feature::BooleanType bt = Features::Feature::BooleanTypeUnite;
    if (boolType == 2) bt = Features::Feature::BooleanTypeSubtract;
    else if (boolType == 3) bt = Features::Feature::BooleanTypeIntersect;
    std::vector<Body*> bodies;
    try { bodies = feat->GetBodies(); } catch (...) { bodies.clear(); }
    if (bodies.empty()) { err = "no body"; return false; }

    Features::BooleanBuilder* bb = NULL;
    try
    {
      bb = part->Features()->CreateBooleanBuilder(NULL);
      if (!bb) { err = "CreateBooleanBuilder null"; return false; }
      bb->SetOperation(bt);
      bb->SetTarget(target);
      bb->SetTool(bodies[0]);
      Features::Feature* bf = bb->CommitFeature();
      bb->Destroy();
      if (!bf) { err = "boolean commit null"; return false; }
      return true;
    }
    catch (const NXException& e)
    {
      if (bb) { try { bb->Destroy(); } catch (...) {} }
      err = std::string("boolean failed: ") + e.what();
      return false;
    }
  }

  bool MakeRect(Part* part, Body* target, const Frame& f,
                double du, double w, double l, double h, int boolType, int idx, std::string& err)
  {
    Features::BlockFeatureBuilder* bb = NULL;
    try
    {
      bb = part->Features()->CreateBlockFeatureBuilder(NULL);
      if (!bb) { err = "block builder null"; return false; }
      bb->SetOrientation(f.u, f.v);
      bb->SetOriginAndLengths(Pt(f, du - w/2.0, 0.0, -l/2.0),
                              num(w).c_str(), num(l).c_str(), num(h).c_str());
      bb->SetBooleanType(Features::Feature::BooleanTypeCreate);
      Features::Feature* feat = bb->CommitFeature();
      bb->Destroy(); bb = NULL;
      if (!feat) { err = "commit null"; return false; }
      char nm[64]; std::snprintf(nm, sizeof(nm), gIsPreview ? "PRR_%d" : "PAD_%d", idx);
      try { feat->SetName(nm); } catch (...) {}
      gPreviewTags.push_back(feat->Tag());
      if (boolType != 0) return ApplyBoolean(part, target, feat, boolType, err);
      return true;
    }
    catch (const NXException& e)
    {
      if (bb) { try { bb->Destroy(); } catch (...) {} }
      err = e.what(); return false;
    }
  }

  bool MakeDovetail(Part* part, Body* target, const Frame& f,
                    double du, double wTop, double wBot, double l, double h,
                    int boolType, int idx, std::string& err)
  {
    Features::ExtrudeBuilder* eb = NULL;
    try
    {
      CurveCollection* curves = part->Curves();
      // 贴面那侧用 WBOT（根部宽），外端用 WTOP（凸出端宽）
      const Point3d p1 = Pt(f, du - wBot/2.0, 0.0, 0.0);
      const Point3d p2 = Pt(f, du + wBot/2.0, 0.0, 0.0);
      const Point3d p3 = Pt(f, du + wTop/2.0, h,   0.0);
      const Point3d p4 = Pt(f, du - wTop/2.0, h,   0.0);

      Line* l1 = curves->CreateLine(p1, p2);
      Line* l2 = curves->CreateLine(p2, p3);
      Line* l3 = curves->CreateLine(p3, p4);
      Line* l4 = curves->CreateLine(p4, p1);

      std::vector<NXObject*> crvs;
      crvs.push_back(l1); crvs.push_back(l2); crvs.push_back(l3); crvs.push_back(l4);

      std::vector<Section*> secs;
      part->Sections()->CreateSectionsUsingCurves(
          crvs, SectionCollection::LoopOptionSeparate, 0.01, 0.01, 0.5, secs);
      if (secs.empty()) { err = "no closed section"; return false; }

      eb = part->Features()->CreateExtrudeBuilder(NULL);
      if (!eb) { err = "extrude builder null"; return false; }
      eb->SetSection(secs[0]);

      Direction* dir = part->Directions()->CreateDirection(
          Point3d(0,0,0), f.v, SmartObject::UpdateOptionWithinModeling);
      eb->SetDirection(dir);

      const std::string half = num(l/2.0);
      eb->Limits()->StartExtend()->SetTrimType(GeometricUtilities::Extend::ExtendTypeValue);
      eb->Limits()->StartExtend()->SetValue(("-" + half).c_str());
      eb->Limits()->EndExtend()->SetTrimType(GeometricUtilities::Extend::ExtendTypeValue);
      eb->Limits()->EndExtend()->SetValue(half.c_str());

      eb->BooleanOperation()->SetType(GeometricUtilities::BooleanOperation::BooleanTypeCreate);

      Features::Feature* feat = eb->CommitFeature();
      eb->Destroy(); eb = NULL;
      if (!feat) { err = "commit null"; return false; }
      {
        Session* sN = Session::GetSession();
        ListingWindow* lwN = sN ? sN->ListingWindow() : NULL;
        if (lwN) lwN->WriteLine((std::string("NAME-DEBUG gIsPreview=") + (gIsPreview ? "1" : "0")).c_str());
      }
      char nm[64]; std::snprintf(nm, sizeof(nm), gIsPreview ? "PRE_%d" : "PAD_%d", idx);
      try { feat->SetName(nm); } catch (...) {}
      gPreviewTags.push_back(feat->Tag());

      // 隐藏截面曲线，避免图形区一堆绿线
      try {
        UF_OBJ_set_blank_status(l1->Tag(), UF_OBJ_BLANKED);
        UF_OBJ_set_blank_status(l2->Tag(), UF_OBJ_BLANKED);
        UF_OBJ_set_blank_status(l3->Tag(), UF_OBJ_BLANKED);
        UF_OBJ_set_blank_status(l4->Tag(), UF_OBJ_BLANKED);
      } catch (...) {}
      if (boolType != 0) return ApplyBoolean(part, target, feat, boolType, err);
      return true;
    }
    catch (const NXException& e)
    {
      if (eb) { try { eb->Destroy(); } catch (...) {} }
      err = e.what(); return false;
    }
  }
}

//==============================================================================
class ChuckPadDialog
{
public:
  static Session* theSession;
  static UI* theUI;

  ChuckPadDialog();
  ~ChuckPadDialog();

  BlockDialog::DialogResponse Launch();

  void initialize_cb();
  void dialogShown_cb();
  int  apply_cb();
  int  ok_cb();
  int  update_cb(UIBlock* block);
  int  cancel_cb();
  bool enableOk_cb();

private:
  std::string theDialogName;
  BlockDialog* theDialog;

  UIBlock* faceSel;
  UIBlock* orient;
  UIBlock* pOrigin;
  UIBlock* bClearPoint;
  UIBlock* bApplyNow;
  UIBlock* dTop;
  UIBlock* dBot;
  UIBlock* dHeight;
  UIBlock* dLength;
  UIBlock* dCount;
  UIBlock* dAngle;
  UIBlock* dOffset;
  UIBlock* dMargin;
  UIBlock* tBotManual;
  UIBlock* dMarginV;
  UIBlock* tDovetail;
  UIBlock* eBoolean;
  UIBlock* tAutofit;
  UIBlock* tRemoveParams;
  UIBlock* tPreview;
  UIBlock* tHandleOnly;
  UIBlock* tShowHandle;

  // 预览状态
  Session::UndoMarkId mPrevMark;
  bool mHasPreview;
  bool GenerateAll();
  bool mQuiet;   // 预览时压制日志
  bool mUsePoint;      // true=用指定点，false=用方位手柄
  bool mHandleTouched; // 用户是否真的拖过手柄
  Point3d mLastPadPos; // 上一次生成的凸台底部中心
  bool mHasLastPad;
  bool mIsPreview;   // true=本次是预览，false=应用/确定（要转正）
};

Session* ChuckPadDialog::theSession = NULL;
UI*      ChuckPadDialog::theUI      = NULL;
static ChuckPadDialog* theChuckPad = NULL;

ChuckPadDialog::ChuckPadDialog()
{
  try
  {
    theSession = Session::GetSession();
    theUI      = UI::GetUI();
    theDialogName = "ChuckPad.dlx";
    theDialog = theUI->CreateDialog(theDialogName.c_str());
    mPrevMark = (Session::UndoMarkId)0;
    mQuiet = false;
    mUsePoint = false;
    mHandleTouched = false;
    mHasPreview = false;
    mHasLastPad = false;
    mIsPreview = false;

    theDialog->AddApplyHandler(make_callback(this, &ChuckPadDialog::apply_cb));
    theDialog->AddOkHandler(make_callback(this, &ChuckPadDialog::ok_cb));
    theDialog->AddUpdateHandler(make_callback(this, &ChuckPadDialog::update_cb));
    theDialog->AddInitializeHandler(make_callback(this, &ChuckPadDialog::initialize_cb));
    theDialog->AddDialogShownHandler(make_callback(this, &ChuckPadDialog::dialogShown_cb));
    theDialog->AddCancelHandler(make_callback(this, &ChuckPadDialog::cancel_cb));
    theDialog->AddEnableOKButtonHandler(make_callback(this, &ChuckPadDialog::enableOk_cb));
  }
  catch (std::exception&)
  {
    throw;
  }
}

ChuckPadDialog::~ChuckPadDialog()
{
  if (theDialog != NULL) { delete theDialog; theDialog = NULL; }
}

BlockDialog::DialogResponse ChuckPadDialog::Launch()
{
  BlockDialog::DialogResponse r = BlockDialog::DialogResponseInvalid;
  try { r = theDialog->Launch(); }
  catch (std::exception& ex)
  {
    theUI->NXMessageBox()->Show("Chuck Pad", NXMessageBox::DialogTypeError, ex.what());
  }
  return r;
}

void ChuckPadDialog::initialize_cb()
{
  try
  {
    faceSel   = theDialog->TopBlock()->FindBlock("faceSel");
    orient    = theDialog->TopBlock()->FindBlock("orient");
    pOrigin   = theDialog->TopBlock()->FindBlock("pOrigin");
    bClearPoint = theDialog->TopBlock()->FindBlock("bClearPoint");
    bApplyNow   = theDialog->TopBlock()->FindBlock("bApplyNow");
    dTop      = theDialog->TopBlock()->FindBlock("dTop");
    dBot      = theDialog->TopBlock()->FindBlock("dBot");
    dHeight   = theDialog->TopBlock()->FindBlock("dHeight");
    dLength   = theDialog->TopBlock()->FindBlock("dLength");
    dCount    = theDialog->TopBlock()->FindBlock("dCount");
    dAngle    = theDialog->TopBlock()->FindBlock("dAngle");
    dOffset   = theDialog->TopBlock()->FindBlock("dOffset");
    dMargin   = theDialog->TopBlock()->FindBlock("dMargin");
    tBotManual = theDialog->TopBlock()->FindBlock("tBotManual");
    dMarginV  = theDialog->TopBlock()->FindBlock("dMarginV");
    tDovetail = theDialog->TopBlock()->FindBlock("tDovetail");
    eBoolean  = theDialog->TopBlock()->FindBlock("eBoolean");
    tAutofit  = theDialog->TopBlock()->FindBlock("tAutofit");
    tRemoveParams = theDialog->TopBlock()->FindBlock("tRemoveParams");
    tPreview  = theDialog->TopBlock()->FindBlock("tPreview");
    tHandleOnly = theDialog->TopBlock()->FindBlock("tHandleOnly");
    tShowHandle = theDialog->TopBlock()->FindBlock("tShowHandle");

    // 标题强制（dlx 的 title 属性 NX 不认，走 BlockProperties）
    try {
      PropertyList* dp = theDialog->GetBlockProperties("Dialog");
      if (dp) { dp->SetString("Title", "夹持位"); delete dp; }
    } catch (...) {}

    // 高度默认值强制 5（dlx 里改过但可能被 NX 缓存成旧值）
    if (dHeight) { PropertyList* hpD = dHeight->GetProperties(); hpD->SetDouble("Value", 5.0); delete hpD; }

    // 主动激活方位手柄（dlx 里 Sensitivity 默认 False，需要代码打开）
    if (orient)
    {
      SpecifyOrientation* so = dynamic_cast<SpecifyOrientation*>(orient);
      if (so)
      {
        try {
          so->SetOriginSpecified(false);           // 开局不显示手柄，勾选「显示方位手柄」才出现
          so->SetOrigin(Point3d(0, 0, 100));       // 给个有效非零点
          try {
            PropertyList* op = orient->GetProperties();
            if (op) { op->SetLogical("Sensitivity", true); delete op; }   // 关键：控件使能，否则 NX 判定对话框不完整
          } catch (...) {}
          so->SetWCSCoordinates(false);
          so->SetVisibleManipulatorHandles(0x3ff);
          so->SetEnableFacetSelection(false);
        } catch (...) {}
      }
      // 打开控件可交互性
      try {
        PropertyList* pp = orient->GetProperties();
        if (pp) { pp->SetLogical("Enable", true); delete pp; }
      } catch (...) {}
    }
  }
  catch (std::exception& ex)
  {
    theUI->NXMessageBox()->Show("Chuck Pad", NXMessageBox::DialogTypeError, ex.what());
  }
}

void ChuckPadDialog::dialogShown_cb()
{
  {
    Session* sV = Session::GetSession();
    ListingWindow* lwV = sV ? sV->ListingWindow() : NULL;
    if (lwV) { if (!lwV->IsOpen()) lwV->Open(); lwV->WriteLine("########## BUILD v2026-12-06-CLEANUP ##########"); }
    // dialogShown 时再压一次手柄（initialize 时控件可能还没建好）
    if (orient) {
      SpecifyOrientation* soD = dynamic_cast<SpecifyOrientation*>(orient);
      if (soD) { try { soD->SetOriginSpecified(false); } catch (...) {} }
    }
  }
  try { }
  catch (std::exception& ex)
  {
    theUI->NXMessageBox()->Show("Chuck Pad", NXMessageBox::DialogTypeError, ex.what());
  }
}

int ChuckPadDialog::update_cb(UIBlock* block)
{
  try
  {
    // 识别触发更新的控件
    NXString srcName = block ? block->Name() : NXString("");
    const char* srcEarly = srcName.GetText();
    // 除了"生成实体"按钮，其它任何触发都先清掉上一批预览
    if (!srcEarly || std::strcmp(srcEarly, "bApplyNow") != 0)
    {
      ClearPreviewTags();
    }
    const char* src = srcName.GetText();

    // 诊断：把每次 update 的来源和点坐标打到信息窗口
    {
      Session* s = Session::GetSession();
      ListingWindow* lw2 = s ? s->ListingWindow() : NULL;
      if (lw2) {
        if (!lw2->IsOpen()) lw2->Open();
        std::string msg = std::string("update src=") + (src ? src : "(null)");
        if (pOrigin) {
          SpecifyPoint* sp0 = dynamic_cast<SpecifyPoint*>(pOrigin);
          if (sp0) {
            Point3d p0 = sp0->Point();
            msg += "  pt=(" + num(p0.X) + "," + num(p0.Y) + "," + num(p0.Z) + ")";
          }
        }
        if (orient) {
          SpecifyOrientation* so0 = dynamic_cast<SpecifyOrientation*>(orient);
          if (so0) {
            Point3d o0 = so0->Origin();
            bool spec0 = false;
            try { spec0 = so0->IsOriginSpecified(); } catch (...) {}
            msg += "  spec=" + std::string(spec0 ? "1" : "0") + " org=(" + num(o0.X) + "," + num(o0.Y) + "," + num(o0.Z) + ")";
          }
        }
        lw2->WriteLine(msg.c_str());
      }
    }

    // 顶宽/高度变化 -> 未勾「手动底宽」时按国标 55° 自动重算底宽
    {
      bool manualBot = false;
      if (tBotManual) { PropertyList* mb = tBotManual->GetProperties(); manualBot = mb->GetLogical("Value"); delete mb; }
      if (!manualBot && dTop && dHeight && dBot)
      {
        PropertyList* p1 = dTop->GetProperties();    double wv = p1->GetDouble("Value"); delete p1;
        PropertyList* p2 = dHeight->GetProperties(); double hv = p2->GetDouble("Value"); delete p2;
        double bv = wv - 2.0 * hv / std::tan(55.0 * PI_D / 180.0);
        if (bv < 0.1) bv = 0.1;
        PropertyList* p3 = dBot->GetProperties(); p3->SetDouble("Value", bv); delete p3;
      }
    }

    // 选面 / 角度 / 留边距 / 高度 变化 → 重算自动尺寸
    const bool needAuto =
        (src && (std::strcmp(src, "faceSel") == 0 ||
                 std::strcmp(src, "dAngle")  == 0 ||
                 std::strcmp(src, "dMargin") == 0 ||
                 std::strcmp(src, "dMarginV")== 0 ||
                 std::strcmp(src, "tAutofit")== 0));
    if (needAuto)
    {
      const bool isFaceSel = (src && std::strcmp(src, "faceSel") == 0);
      // 只有勾选「自动适配尺寸」才按面自动填值
      bool autoOn = false;
      if (tAutofit) { PropertyList* ap = tAutofit->GetProperties(); autoOn = ap->GetLogical("Value"); delete ap; }
      if (autoOn)
      try {
        std::vector<TaggedObject*> fsv;
        if (faceSel) { PropertyList* p = faceSel->GetProperties(); fsv = p->GetTaggedObjectVector("SelectedObjects"); delete p; }
        if (!fsv.empty()) {
          double bb[6];
          Session* sp2 = Session::GetSession();
          Part* pp2 = sp2 ? sp2->Parts()->Work() : NULL;
          Body* bb2 = pp2 ? FirstSolidBody(pp2) : NULL;
          tag_t bodyTag = bb2 ? bb2->Tag() : NULL_TAG;
          if (bodyTag != NULL_TAG && UF_MODL_ask_bounding_box(bodyTag, bb) == 0) {
            Frame fr;
            if (BuildFrameFromFace(fsv[0], 1.0, fr, NULL)) {
              // 按当前「面内角度」旋转后重新投影，长度/宽度跟着转
              double ang = 0.0;
              if (dAngle) { PropertyList* ap3 = dAngle->GetProperties(); ang = ap3->GetDouble("Value"); delete ap3; }
              if (std::fabs(ang) > 1e-9) {
                RotateFrame(fr, ang);
                if (UF_MODL_ask_bounding_box(bodyTag, bb) == 0) ProjectBox(bb, fr);
              }
              double spanU = fr.uMax - fr.uMin;
              double spanV = fr.vMax - fr.vMin;
              double mgU = 0.0, mgV = 0.0;   // 留边距 U/V 独立
              if (dMargin)  { PropertyList* mp  = dMargin->GetProperties();  mgU = mp->GetDouble("Value");  delete mp;  }
              if (dMarginV) { PropertyList* mp2 = dMarginV->GetProperties(); mgV = mp2->GetDouble("Value"); delete mp2; }
              double w = spanU - 2.0 * mgU;   // 顶宽 = 面宽 - 2*U边距
              double l = spanV - 2.0 * mgV;   // 长度 = 面长 - 2*V边距
              double mg = mgU;                // 日志沿用
              if (w < 0.5) w = 0.5;
              if (l < 0.5) l = 0.5;
              // 高度：只在为空/无效时补 5，用户改过的不覆盖
              double h = 5.0;
              if (dHeight) {
                PropertyList* hp2 = dHeight->GetProperties();
                double curH = hp2->GetDouble("Value");
                if (curH < 0.1) { hp2->SetDouble("Value", 5.0); curH = 5.0; }
                delete hp2;
                h = curH;
              }
              // 国标燕尾 55°：顶宽(外端)大，底宽(根部)小 => 底宽 = 顶宽 - 2*H/tan(55°)
              double b = w - 2.0 * h / std::tan(55.0 * PI_D / 180.0);
              if (b < 0.5) b = 0.5;
              if (dTop)    { PropertyList* q = dTop->GetProperties();    q->SetDouble("Value", w); delete q; }
              if (dLength) { PropertyList* q = dLength->GetProperties(); q->SetDouble("Value", l); delete q; }
              if (dBot)    { PropertyList* q = dBot->GetProperties();    q->SetDouble("Value", b); delete q; }
              Session* s6 = Session::GetSession();
              ListingWindow* lw6 = s6 ? s6->ListingWindow() : NULL;
              if (lw6) lw6->WriteLine((std::string("AUTO: face ") + num(spanU) + "x" + num(spanV) + " ang=" + num(ang) + " mg=" + num(mg) + " -> W=" + num(w) + " L=" + num(l) + " H=" + num(h) + " B=" + num(b)).c_str());
            }
          }
        }
      } catch (...) {}
      if (isFaceSel) { mUsePoint = false; mHandleTouched = false; }
      if (isFaceSel && pOrigin) {
        SpecifyPoint* spF = dynamic_cast<SpecifyPoint*>(pOrigin);
        if (spF) { try { spF->SetPoint(Point3d(0,0,0)); } catch (...) {} }
      }
      if (orient) {
        SpecifyOrientation* soF = dynamic_cast<SpecifyOrientation*>(orient);
        try {
          PropertyList* op = orient->GetProperties();
          if (op) { op->SetLogical("Visibility", false); delete op; }
        } catch (...) {}
      }
    }

    // 点/手柄互斥：谁最后被操作，谁生效
    if (src && std::strcmp(src, "pOrigin") == 0)
    {
      mUsePoint = true;
      mHandleTouched = false;
      if (orient) {
        SpecifyOrientation* so1 = dynamic_cast<SpecifyOrientation*>(orient);
        try {
          PropertyList* op = orient->GetProperties();
          if (op) { op->SetLogical("Visibility", false); delete op; }
        } catch (...) {}
      }
    }

    // 拖「方位手柄」→ 只更新状态，不生成几何（点应用才生成）
    if (src && std::strcmp(src, "orient") == 0)
    {
      mHandleTouched = true;
      mUsePoint = false;
      SpecifyPoint* sp = dynamic_cast<SpecifyPoint*>(pOrigin);
      if (sp) { try { sp->SetPoint(Point3d(0,0,0)); } catch (...) {} }
      // 继续走预览流程（不 return）
    }

    // 点「清除点」按钮 → 清掉指定点，交回手柄
    if (src && std::strcmp(src, "bClearPoint") == 0)
    {
      if (pOrigin) {
        SpecifyPoint* sp = dynamic_cast<SpecifyPoint*>(pOrigin);
        if (sp) { try { sp->SetPoint(Point3d(0,0,0)); } catch (...) {} }
      }
    }

    // 「生 成 实 体」按钮：立刻累积生成一批，转正后清引用
    if (src && std::strcmp(src, "bApplyNow") == 0)
    {
      mQuiet = false;
      apply_cb();
      gPreviewTags.clear();   // 转正：这批不再被下次预览删除
      mHasPreview = false;
      return 0;
    }

    if (!tPreview) return 0;

    PropertyList* pp = tPreview->GetProperties();
    const bool on = pp->GetLogical("Value");
    delete pp;

    if (!on) return 0;

    // 删掉上一份预览的几何（UndoToMark 在 update 回调里不可靠，会留下残骸）
    // 「只移动手柄」：勾选时只更新手柄，不生成几何
    bool handleOnly = false;
    if (tHandleOnly) {
      PropertyList* hp = tHandleOnly->GetProperties();
      handleOnly = hp->GetLogical("Value");
      delete hp;
    }

    // 「显示方位手柄」：只切手柄可见性，绝不生成几何
    if (src && std::strcmp(src, "tShowHandle") == 0 && orient)
    {
      SpecifyOrientation* so2 = dynamic_cast<SpecifyOrientation*>(orient);
      if (so2 && tShowHandle) {
        PropertyList* shp = tShowHandle->GetProperties();
        const bool show = shp->GetLogical("Value");
        delete shp;
        try {
          so2->SetOriginSpecified(show);
          if (show) {
            if (mHasLastPad) { so2->SetOrigin(mLastPadPos); mHandleTouched = true; mUsePoint = false; }
          } else {
            mHandleTouched = false;
          }
        } catch (...) {}
      }
      return 0;   // 开关手柄不生成几何
    }

    if (handleOnly) {
      return 0;   // 只移动手柄：不生成几何
    }

    mHasPreview = true;
    mQuiet = true;
    mIsPreview = true;      // 标记为预览
    gIsPreview = true;
    GenerateAll();
    mIsPreview = false;
    gIsPreview = false;
  }
  catch (...) { }
  return 0;
}

// 强制让「确定 / 应用」永远可用：UICOMP_manip 的空 origin 会让 NX 判 Validate 失败，
// 进而把两个按钮置灰。这里直接返回 1 覆盖掉。
bool ChuckPadDialog::enableOk_cb()
{
  Session* sD = Session::GetSession();
  ListingWindow* lwD = sD ? sD->ListingWindow() : NULL;
  if (lwD) lwD->WriteLine("enableOk_cb -> true");
  return true;
}

int ChuckPadDialog::cancel_cb()
{
  try
  {
    ClearPreviewTags();
    mHasPreview = false;
  }
  catch (...) { }
  return 0;
}

bool ChuckPadDialog::GenerateAll()
{
  return apply_cb() == 0;
}
int ChuckPadDialog::apply_cb()
{
  int err = 0;
  try
    {
      Session* sE = Session::GetSession();
      ListingWindow* lwE = sE ? sE->ListingWindow() : NULL;
      if (lwE) lwE->WriteLine("=== apply_cb ENTER ===");
    // 「应用」= 累积：只删掉本次还没转正的预览批，然后生成新的并保留
    gIsPreview = mIsPreview;   // 应用时 false -> 生成 PAD_ 前缀
    if (mHasPreview) { ClearPreviewTags(); mHasPreview = false; }

    Session* s = Session::GetSession();
    ListingWindow* lw = s->ListingWindow();
    if (lw && !lw->IsOpen()) lw->Open();

    Part* part = s->Parts()->Work();
    if (!part) { if (lw) lw->WriteLine("chuck_ui: no work part"); return 1; }

    Body* target = FirstSolidBody(part);
    if (!target) { if (lw) lw->WriteLine("chuck_ui: no solid body"); return 1; }

    // 读控件
    double wTop = 12, wBot = 18, hh = 6, ll = 20, angle = 0, offN = 0;
    int cnt = 3;
    bool dovetail = true, autofit = true;
    int  boolType = 1;
    std::vector<TaggedObject*> faces;

    if (dTop) { PropertyList* p = dTop->GetProperties(); wTop = p->GetDouble("Value"); delete p; }
    if (dBot) { PropertyList* p = dBot->GetProperties(); wBot = p->GetDouble("Value"); delete p; }
    if (dHeight) { PropertyList* p = dHeight->GetProperties(); hh = p->GetDouble("Value"); delete p; }
    if (dLength) { PropertyList* p = dLength->GetProperties(); ll = p->GetDouble("Value"); delete p; }
    if (dAngle) { PropertyList* p = dAngle->GetProperties(); angle = p->GetDouble("Value"); delete p; }
    if (dOffset) { PropertyList* p = dOffset->GetProperties(); offN = p->GetDouble("Value"); delete p; }
    if (dCount) { PropertyList* p = dCount->GetProperties(); cnt = (int)(p->GetDouble("Value") + 0.5); delete p; }
    if (tDovetail) { PropertyList* p = tDovetail->GetProperties(); dovetail = p->GetLogical("Value"); delete p; }
    if (eBoolean)
    {
      PropertyList* p = eBoolean->GetProperties();
      NXString ev = p->GetEnumAsString("Value");
      const char* et = ev.GetText();
      if (et)
      {
        if      (std::strcmp(et, "求和") == 0) boolType = 1;
        else if (std::strcmp(et, "减去") == 0) boolType = 2;
        else if (std::strcmp(et, "求交") == 0) boolType = 3;
        else                                   boolType = 0;
      }
      delete p;
    }
    if (tAutofit) { PropertyList* p = tAutofit->GetProperties(); autofit = p->GetLogical("Value"); delete p; }
    if (faceSel) { PropertyList* p = faceSel->GetProperties(); faces = p->GetTaggedObjectVector("SelectedObjects"); delete p; }

    if (cnt < 1) cnt = 1;

    // 点/手柄二选一：mUsePoint 决定用哪个
    Point3d  manualPt(0,0,0);
    Vector3d manualX(1,0,0), manualY(0,1,0);
    bool hasHandle = false;

    if (mUsePoint && pOrigin) {
      SpecifyPoint* sp = dynamic_cast<SpecifyPoint*>(pOrigin);
      if (sp) {
        const Point3d pt = sp->Point();
        if (std::fabs(pt.X)+std::fabs(pt.Y)+std::fabs(pt.Z) > 1e-9) {
          manualPt = pt; hasHandle = true;
          if (lw && !mQuiet) lw->WriteLine((std::string("src=point  (") + num(pt.X) + "," + num(pt.Y) + "," + num(pt.Z) + ")").c_str());
        }
      }
    } else if (orient && mHandleTouched) {
      SpecifyOrientation* so = dynamic_cast<SpecifyOrientation*>(orient);
      if (so) {
        // 只有用户真正拖过手柄（OriginSpecified 为 true）才接管，否则让面定位生效
        bool specified = false;
        try { specified = so->IsOriginSpecified(); } catch (...) { specified = false; }
        if (specified) {
          manualPt = so->Origin();
          manualX  = so->XAxis();
          manualY  = so->YAxis();
          hasHandle = (Len(manualX) > 1e-6 && Len(manualY) > 1e-6);
        }
      }
    }

    Frame frame;
    bool fromFace = false;
    if (!faces.empty())
    {
      fromFace = BuildFrameFromFace(faces[0], 1.0, frame, lw);
    }
    if (!fromFace)
    {
      double bbox[6] = {0,0,0,0,0,0};
      if (UF_MODL_ask_bounding_box(target->Tag(), bbox) != 0)
      { if (lw) lw->WriteLine("chuck_ui: bbox failed"); return 1; }
      BuildFrameFromBBox(bbox, frame);
      if (lw && !mQuiet) lw->WriteLine("frame: from bounding box (no face selected)");
    }

    // 三轴手柄覆盖：X→排布方向(u)，Y→拉伸方向(v)，Z=X×Y→法向(n)
    if (hasHandle)
    {
      // 位置：只要有点就绝对生效
      frame.origin = manualPt;
      {
        Session* s2 = Session::GetSession();
        ListingWindow* lwF = s2 ? s2->ListingWindow() : NULL;
        if (lwF)
        {
          std::string fm = std::string("[FORCE] usePt=") + (mUsePoint ? "1" : "0")
                         + " hasH=" + (hasHandle ? "1" : "0")
                         + " origin=(" + num(frame.origin.X) + "," + num(frame.origin.Y) + "," + num(frame.origin.Z) + ")";
          lwF->WriteLine(fm.c_str());
        }
      }

      // 方向：仅当 X/Y 轴都有效时才换（否则沿用面/包围盒算出来的）
      const Vector3d ax = Norm(manualX);
      const Vector3d ay = Norm(manualY);
      const Vector3d az = Norm(Cross(ax, ay));
      if (Len(ax) > 1e-6 && Len(ay) > 1e-6 && Len(az) > 1e-6)
      {
        frame.u = ax;
        frame.v = ay;
        frame.n = az;
      }

      double bb[6];
      if (UF_MODL_ask_bounding_box(target->Tag(), bb) == 0) ProjectBox(bb, frame);

      // 关键：把 span 居中，让凸台中心对准 manualPt，而不是从 uMin 起算
      {
        const double halfU = (frame.uMax - frame.uMin) / 2.0;
        const double halfV = (frame.vMax - frame.vMin) / 2.0;
        frame.uMin = -halfU;  frame.uMax = halfU;
        frame.vMin = -halfV;  frame.vMax = halfV;
        Session* s3 = Session::GetSession();
        ListingWindow* lw3 = s3 ? s3->ListingWindow() : NULL;
        if (lw3) {
          std::string m3 = std::string("[CENTERED] halfU=") + num(halfU) + " halfV=" + num(halfV)
                         + "  pt=(" + num(frame.origin.X) + "," + num(frame.origin.Y) + "," + num(frame.origin.Z) + ")";
          lw3->WriteLine(m3.c_str());
        }
      }
      if (lw && !mQuiet)
        lw->WriteLine((std::string("handle: origin=(") + num(frame.origin.X) + "," + num(frame.origin.Y) + "," + num(frame.origin.Z) + ")" +
                       "  n=(" + num(frame.n.X) + "," + num(frame.n.Y) + "," + num(frame.n.Z) + ")").c_str());
    }

    if (std::fabs(angle) > 1e-9) RotateFrame(frame, angle);

    // 沿法向整体平移：正值外移（离开面），负值嵌入
    if (std::fabs(offN) > 1e-9)
    {
      frame.origin = Point3d(frame.origin.X + frame.n.X * offN,
                             frame.origin.Y + frame.n.Y * offN,
                             frame.origin.Z + frame.n.Z * offN);
      if (lw && !mQuiet)
        lw->WriteLine((std::string("offset: moved along normal by ") + num(offN)).c_str());
    }

    const double spanU = frame.uMax - frame.uMin;
    const double spanV = frame.vMax - frame.vMin;
    const double slot  = spanU / cnt;
    const double startU = frame.uMin + slot / 2.0;

    // 参数守卫：0 或负数会让拉伸退化（长度=0 就完全没实体）
    if (ll < 1e-6)
    {
      ll = (wBot > wTop) ? wBot : wTop;
      if (ll < 1e-6) ll = 20.0;
      if (lw && !mQuiet)
        lw->WriteLine((std::string("WARN: length L was 0 -> fallback to ") + num(ll)).c_str());
    }
    if (hh < 1e-6)
    {
      hh = 3.0;
      if (lw && !mQuiet) lw->WriteLine("WARN: height H was 0 -> fallback to 3");
    }
    if (wTop < 1e-6) wTop = 1.0;
    if (wBot < 1e-6) wBot = 1.0;
    if (autofit)
    {
      // 只在真正超出可用空间时才缩（留 2% 余量），不改用户输入的合法尺寸
      const double widest = (wTop > wBot) ? wTop : wBot;
      if (widest > slot && widest > 1e-9)
      {
        const double k = slot * 0.98 / widest;
        wTop *= k;
        wBot *= k;
      }
      if (ll > spanV) ll = spanV * 0.98;
    }

    if (lw)
    {
      lw->WriteLine("=== nx_chuck_ui v1.0 ===");
      lw->WriteLine((std::string("mode=") + (dovetail ? "dovetail" : "rect") +
          "  src=" + (fromFace ? "face" : "bbox") +
          "  count=" + num(cnt) + "  slot=" + num(slot) +
          "  bool=" + (boolType == 0 ? "create" : boolType == 1 ? "unite" : boolType == 2 ? "subtract" : "intersect") +
          "  offset=" + num(offN)).c_str());
      const double draftDeg = (hh > 1e-9)
          ? (std::atan((wTop - wBot) / 2.0 / hh) * 180.0 / PI_D) : 0.0;
      lw->WriteLine((std::string("pad: W(root)=") + num(wBot) + " -> W(tip)=" + num(wTop) +
          "  H=" + num(hh) + "  L=" + num(ll) + "  draft=" + num(draftDeg) + "deg" +
          "   |  coverage width " + num(100.0 * wBot / (spanU > 1e-9 ? spanU : 1.0)) + "%").c_str());
    }

    int fails = 0;
    for (int i = 0; i < cnt; ++i)
    {
      const double du = startU + i * slot;
      std::string e;
      bool ok = dovetail
          ? MakeDovetail(part, target, frame, du, wTop, wBot, ll, hh, boolType, i + 1, e)
          : MakeRect(part, target, frame, du, wTop, ll, hh, boolType, i + 1, e);
      if (ok)
      {
        if (lw) lw->WriteLine((std::string("  #") + num(i + 1) + "  OK").c_str());
      }
      else
      {
        ++fails;
        if (lw) lw->WriteLine((std::string("  #") + num(i + 1) + " FAILED: " + e).c_str());
      }
    }
    if (lw && !mQuiet) lw->WriteLine((std::string("done: ") + num(cnt - fails) + " created, " + num(fails) + " failed").c_str());
    if (fails == 0 && cnt > 0)
    {
      mLastPadPos = frame.origin;   // 记住本批凸台的底部中心
      mHasLastPad = true;
      if (!mIsPreview) {            // 只有"应用/确定"才转正，预览不转正
        gPreviewTags.clear();
        mHasPreview = false;
      }
    }

    // 「布尔后移除参数」：把本批生成的特征参数抹掉，变成无参数实体
    if (fails == 0 && cnt > 0) {
      bool rm = false;
      if (tRemoveParams) { PropertyList* rp = tRemoveParams->GetProperties(); rm = rp->GetLogical("Value"); delete rp; }
      if (rm) {
        int rmCount = 0;
        std::vector<tag_t> objs;
        tag_t objR = NULL_TAG;
        while (UF_OBJ_cycle_objs_in_part(part->Tag(), UF_feature_type, &objR) == 0 && objR != NULL_TAG) {
          std::string nm;
          try { TaggedObject* o = NXObjectManager::Get(objR); Features::Feature* ft = dynamic_cast<Features::Feature*>(o);
                if (ft) { NXString ns = ft->Name(); const char* np = ns.GetText(); if (np) nm = np; } } catch (...) {}
          if (nm.size() >= 4 && (nm.compare(0,4,"PAD_")==0 || nm.compare(0,4,"PRE_")==0)) objs.push_back(objR);
        }
        for (size_t i = 0; i < objs.size(); ++i) {
          try { TaggedObject* o = NXObjectManager::Get(objs[i]); Features::Feature* ft = dynamic_cast<Features::Feature*>(o);
                if (ft) { ft->RemoveParameters(); ++rmCount; } } catch (...) {}
        }
        if (lw) lw->WriteLine((std::string("removeParams: ") + num(rmCount) + " features").c_str());
      }
    }

    err = fails;
  }
  catch (std::exception& ex)
  {
    theUI->NXMessageBox()->Show("Chuck Pad", NXMessageBox::DialogTypeError, ex.what());
    err = 1;
  }
  return err;
}

int ChuckPadDialog::ok_cb()
{
  // 预览结果直接保留：清掉标记，让 cancel 不再撤销
  mHasPreview = false;
  // 若预览关闭，则需要真正生成一次
  if (!mHasPreview)
  {
    PropertyList* pp = tPreview ? tPreview->GetProperties() : NULL;
    const bool on = pp ? pp->GetLogical("Value") : false;
    if (pp) delete pp;
    if (!on) return apply_cb();
  }
  return 0;
}

//==============================================================================
extern "C" DllExport void ufusr(char* param, int* retcod, int param_len)
{
  (void)param; (void)param_len;
  try
  {
    theChuckPad = new ChuckPadDialog();
    theChuckPad->Launch();
  }
  catch (std::exception& ex)
  {
    UI::GetUI()->NXMessageBox()->Show("Chuck Pad",
        NXMessageBox::DialogTypeError,
        std::string("Failed to load ChuckPad.dlx: ").append(ex.what()).c_str());
    if (retcod) *retcod = 1;
  }
  delete theChuckPad;
  theChuckPad = NULL;
}

extern "C" DllExport int ufusr_ask_unload()
{
  return (int)Session::LibraryUnloadOptionImmediately;
}

extern "C" DllExport void ufusr_cleanup(void) {}

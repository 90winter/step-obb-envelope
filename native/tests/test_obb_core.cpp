#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "obb_core_api.h"
#include "obb_engine.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include <BRep_Tool.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <gp_Ax1.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <Interface_Static.hxx>
#include <Poly_Triangulation.hxx>
#include <Quantity_Color.hxx>
#include <Quantity_TypeOfColor.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <STEPControl_StepModelType.hxx>
#include <TCollection_ExtendedString.hxx>
#include <TDataStd_Name.hxx>
#include <TDocStd_Document.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Vertex.hxx>
#include <XCAFApp_Application.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_ColorType.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>

namespace fs = std::filesystem;

namespace {

constexpr double kPi = 3.14159265358979323846;

void assert_true(bool cond, const std::string& msg) {
    if (!cond) {
        throw std::runtime_error("ASSERT FAILED: " + msg);
    }
}

void assert_near(double got, double exp, double delta, const std::string& msg) {
    if (std::fabs(got - exp) > delta) {
        std::ostringstream oss;
        oss << "ASSERT NEAR FAILED: " << msg << " (got=" << got << ", exp=" << exp << ", delta=" << delta << ")";
        throw std::runtime_error(oss.str());
    }
}

TopoDS_Shape rotate_euler(
    const TopoDS_Shape& shape,
    double rx_deg, double ry_deg, double rz_deg,
    double ox = 0.0, double oy = 0.0, double oz = 0.0) {
    TopoDS_Shape s = shape;
    struct AxisDeg { double x, y, z, deg; };
    const AxisDeg steps[3] = {
        {1.0, 0.0, 0.0, rx_deg},
        {0.0, 1.0, 0.0, ry_deg},
        {0.0, 0.0, 1.0, rz_deg}
    };
    for (const auto& st : steps) {
        if (std::fabs(st.deg) > 1e-9) {
            gp_Trsf tr;
            tr.SetRotation(gp_Ax1(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(st.x, st.y, st.z)), st.deg * kPi / 180.0);
            s = BRepBuilderAPI_Transform(s, tr, Standard_True).Shape();
        }
    }
    if (std::fabs(ox) > 1e-9 || std::fabs(oy) > 1e-9 || std::fabs(oz) > 1e-9) {
        gp_Trsf tr;
        tr.SetTranslation(gp_Vec(ox, oy, oz));
        s = BRepBuilderAPI_Transform(s, tr, Standard_True).Shape();
    }
    return s;
}

std::vector<obb_math::Vec3> collect_vertices(const TopoDS_Shape& shape) {
    BRepMesh_IncrementalMesh(shape, 0.05, Standard_False, 0.1, Standard_True);
    std::vector<obb_math::Vec3> pts;
    for (TopExp_Explorer fexp(shape, TopAbs_FACE); fexp.More(); fexp.Next()) {
        TopoDS_Face face = TopoDS::Face(fexp.Current());
        TopLoc_Location loc;
        Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
        if (!tri.IsNull()) {
            bool has_trsf = !loc.IsIdentity();
            gp_Trsf trsf = loc.Transformation();
            for (Standard_Integer i = 1; i <= tri->NbNodes(); ++i) {
                gp_Pnt p = tri->Node(i);
                if (has_trsf) p.Transform(trsf);
                pts.push_back({p.X(), p.Y(), p.Z()});
            }
        }
    }
    for (TopExp_Explorer vexp(shape, TopAbs_VERTEX); vexp.More(); vexp.Next()) {
        gp_Pnt p = BRep_Tool::Pnt(TopoDS::Vertex(vexp.Current()));
        pts.push_back({p.X(), p.Y(), p.Z()});
    }
    return pts;
}

void assert_containment(const TopoDS_Shape& shape, const obb_engine::ObbResult& obb, double tol = 1e-2) {
    auto pts = collect_vertices(shape);
    assert_true(!pts.empty(), "collected vertices non-empty");
    double half[3] = {obb.sizes[0] * 0.5, obb.sizes[1] * 0.5, obb.sizes[2] * 0.5};
    double max_over = -1e30;
    for (const auto& p : pts) {
        obb_math::Vec3 local = obb_math::mul_vec(obb.axes, p - obb.center);
        for (int k = 0; k < 3; ++k) {
            double over = std::fabs(local[k]) - half[k];
            if (over > max_over) max_over = over;
        }
    }
    if (max_over > tol) {
        std::ostringstream oss;
        oss << "Shape " << obb_engine::wide_to_utf8(obb.name)
            << " protrudes outside OBB by " << max_over << " mm (tol=" << tol << ")";
        throw std::runtime_error(oss.str());
    }
}

void write_multi_solid_step(const fs::path& target_path) {
    TopoDS_Shape box = rotate_euler(BRepPrimAPI_MakeBox(100.0, 40.0, 20.0).Shape(),
                                    37.0, 53.0, 21.0, 15.0, -25.0, 10.0);
    TopoDS_Shape cyl = rotate_euler(BRepPrimAPI_MakeCylinder(15.0, 80.0).Shape(),
                                    45.0, 30.0, 0.0, 120.0, 40.0, -10.0);
    TopoDS_Shape arm1 = BRepPrimAPI_MakeBox(60.0, 20.0, 15.0).Shape();
    TopoDS_Shape arm2 = BRepPrimAPI_MakeBox(20.0, 50.0, 15.0).Shape();
    TopoDS_Shape l_bracket = rotate_euler(BRepAlgoAPI_Fuse(arm1, arm2).Shape(),
                                          25.0, -18.0, 40.0, -80.0, 50.0, 30.0);

    Interface_Static::SetCVal("write.step.unit", "MM");
    Interface_Static::SetCVal("write.step.schema", "AP214");
    Handle(XCAFApp_Application) app = XCAFApp_Application::GetApplication();
    Handle(TDocStd_Document) doc;
    app->NewDocument(TCollection_ExtendedString("MDTV-XCAF"), doc);
    Handle(XCAFDoc_ShapeTool) st = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
    Handle(XCAFDoc_ColorTool) ct = XCAFDoc_DocumentTool::ColorTool(doc->Main());

    TDF_Label root = st->NewShape();
    TDataStd_Name::Set(root, TCollection_ExtendedString(obb_engine::wide_to_utf8(L"测试装配体").c_str(), Standard_True));

    struct PartDef {
        std::wstring name;
        TopoDS_Shape shp;
        double r, g, b;
    };
    const PartDef parts[3] = {
        {L"斜方体_Box", box, 0.2, 0.5, 0.85},
        {L"斜圆柱_Cyl", cyl, 0.25, 0.75, 0.4},
        {L"L型支架_Bracket", l_bracket, 0.7, 0.7, 0.75},
    };
    for (const auto& pd : parts) {
        TDF_Label lbl = st->AddShape(pd.shp, Standard_False);
        TDataStd_Name::Set(lbl, TCollection_ExtendedString(obb_engine::wide_to_utf8(pd.name).c_str(), Standard_True));
        ct->SetColor(lbl, Quantity_Color(pd.r, pd.g, pd.b, Quantity_TOC_RGB), XCAFDoc_ColorSurf);
        st->AddComponent(root, lbl, TopLoc_Location());
    }
    st->UpdateAssemblies();

    fs::path tmp_stp = fs::temp_directory_path() / ("test_step_gen_" + std::to_string(GetCurrentProcessId()) + ".stp");
    STEPCAFControl_Writer w;
    w.SetNameMode(Standard_True);
    w.SetColorMode(Standard_True);
    assert_true(w.Transfer(doc, STEPControl_AsIs), "test step writer transfer");
    assert_true(w.Write(tmp_stp.string().c_str()) == IFSelect_RetDone, "test step writer write");
    CopyFileW(tmp_stp.wstring().c_str(), target_path.wstring().c_str(), FALSE);
    std::error_code ec;
    fs::remove(tmp_stp, ec);
}

struct ScopedTempDir {
    fs::path path;
    ScopedTempDir() {
        wchar_t base[MAX_PATH] = {0};
        GetTempPathW(MAX_PATH, base);
        path = fs::path(base) / (L"obb_cpp_test_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount()));
        fs::create_directories(path);
    }
    ~ScopedTempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void test_rotated_box_accuracy() {
    TopoDS_Shape box = rotate_euler(BRepPrimAPI_MakeBox(100.0, 40.0, 20.0).Shape(), 37.0, 53.0, 21.0);
    auto obb = obb_engine::compute_obb(box, 1, L"RotBox", L"逐实体", 0.0, "exact");
    assert_near(obb.sizes[0], 100.0, 0.05, "RotBox L");
    assert_near(obb.sizes[1], 40.0, 0.05, "RotBox W");
    assert_near(obb.sizes[2], 20.0, 0.05, "RotBox H");
    assert_near(obb.obb_volume, 80000.0, 80.0, "RotBox Vol");
    assert_containment(box, obb, 1e-2);
}

void test_tilted_cylinder_accuracy() {
    TopoDS_Shape cyl = rotate_euler(BRepPrimAPI_MakeCylinder(15.0, 80.0).Shape(), 45.0, 30.0, 0.0);
    auto obb = obb_engine::compute_obb(cyl, 1, L"TiltCyl", L"逐实体", 0.0, "exact");
    assert_near(obb.sizes[0], 80.0, 0.1, "TiltCyl L");
    assert_near(obb.sizes[1], 30.0, 0.1, "TiltCyl W");
    assert_near(obb.sizes[2], 30.0, 0.1, "TiltCyl H");
    assert_containment(cyl, obb, 1e-2);
}

void test_multi_solid_chinese_path_and_modes() {
    ScopedTempDir tmp;
    fs::path in_stp = tmp.path / L"测试_多实体_斜放.stp";
    write_multi_solid_step(in_stp);

    // 1. per_solid
    fs::path out_per = tmp.path / L"输出_逐实体.stp";
    fs::path csv_per = tmp.path / L"输出_逐实体.csv";
    auto r_per = obb_engine::process_step_file(
        in_stp.wstring(), out_per.wstring(), "per_solid", 0.0, "exact", {1.0, 0.45, 0.05}, csv_per.wstring());
    assert_true(r_per.solids.size() == 3, "per_solid solids==3");
    assert_true(r_per.obbs.size() == 3, "per_solid obbs==3");
    auto rel_per = obb_engine::load_step_solids(out_per.wstring());
    assert_true(rel_per.first.size() == 6, "per_solid reloaded==6");
    for (size_t i = 0; i < r_per.solids.size(); ++i) {
        assert_containment(r_per.solids[i].shape, r_per.obbs[i], 1e-2);
    }

    // 2. overall
    fs::path out_all = tmp.path / L"输出_整体.stp";
    auto r_all = obb_engine::process_step_file(
        in_stp.wstring(), out_all.wstring(), "overall", 0.0, "exact");
    assert_true(r_all.obbs.size() == 1, "overall obbs==1");
    auto rel_all = obb_engine::load_step_solids(out_all.wstring());
    assert_true(rel_all.first.size() == 4, "overall reloaded==4");
    for (const auto& si : r_all.solids) {
        assert_containment(si.shape, r_all.obbs[0], 1e-2);
    }

    // 3. both + margin=2.0 + CSV
    fs::path out_both = tmp.path / L"输出_两者.stp";
    fs::path csv_both = tmp.path / L"输出_两者.csv";
    auto r_both = obb_engine::process_step_file(
        in_stp.wstring(), out_both.wstring(), "both", 2.0, "exact", {1.0, 0.45, 0.05}, csv_both.wstring());
    assert_true(r_both.obbs.size() == 4, "both obbs==4");
    auto rel_both = obb_engine::load_step_solids(out_both.wstring());
    assert_true(rel_both.first.size() == 7, "both reloaded==7");

    for (size_t i = 0; i < 3; ++i) {
        for (int k = 0; k < 3; ++k) {
            assert_near(r_both.obbs[i].sizes[k] - r_per.obbs[i].sizes[k], 4.0, 1e-3, "margin=2.0 adds 4mm");
        }
    }

    // Verify UTF-8 BOM and 5 lines
    std::ifstream fb(csv_both, std::ios::binary);
    std::string raw((std::istreambuf_iterator<char>(fb)), std::istreambuf_iterator<char>());
    assert_true(raw.size() >= 3 &&
                static_cast<unsigned char>(raw[0]) == 0xEF &&
                static_cast<unsigned char>(raw[1]) == 0xBB &&
                static_cast<unsigned char>(raw[2]) == 0xBF,
                "CSV starts with UTF-8 BOM");
    int line_count = 0;
    std::istringstream iss(raw);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line != "\r") ++line_count;
    }
    assert_true(line_count == 5, "CSV has 5 non-empty lines (1 header + 4 rows)");

    // Verify names & colors survived STEP round-trip
    bool has_overall = false, has_box = false;
    int obb_cnt = 0;
    bool first_obb_has_color = false;
    for (const auto& s : rel_both.first) {
        if (s.name == L"OBB_Overall") has_overall = true;
        if (s.name == L"OBB_斜方体_Box") has_box = true;
        if (s.name.rfind(L"OBB_", 0) == 0) {
            if (obb_cnt == 0) first_obb_has_color = s.color_rgb.has_value();
            ++obb_cnt;
        }
    }
    assert_true(has_overall, "reloaded has OBB_Overall");
    assert_true(has_box, "reloaded has OBB_斜方体_Box");
    assert_true(obb_cnt == 4, "reloaded has 4 OBB solids");
    assert_true(first_obb_has_color, "reloaded OBB has color");
}

void test_fast_mode_containment() {
    TopoDS_Shape cyl = rotate_euler(BRepPrimAPI_MakeCylinder(15.0, 80.0).Shape(), 45.0, 30.0, 0.0);
    auto obb = obb_engine::compute_obb(cyl, 1, L"FastCyl", L"逐实体", 0.0, "fast");
    assert_containment(cyl, obb, 1e-2);
}

void test_aabb_vehicle_coordinates() {
    TopoDS_Shape box = rotate_euler(BRepPrimAPI_MakeBox(100.0, 40.0, 20.0).Shape(), 0.0, 0.0, 45.0);
    auto aabb = obb_engine::compute_aabb(box, 1, L"VehBox", L"逐实体 / AABB(整车)");
    double exp_xy = (100.0 + 40.0) * std::sqrt(2.0) * 0.5;
    assert_near(aabb.sizes[0], exp_xy, 0.02, "VehBox dX");
    assert_near(aabb.sizes[1], exp_xy, 0.02, "VehBox dY");
    assert_near(aabb.sizes[2], 20.0, 0.02, "VehBox dZ");
    assert_near(aabb.axes.m[0][0], 1.0, 1e-9, "AABB identity");
    assert_near(aabb.axes.m[1][1], 1.0, 1e-9, "AABB identity");
    assert_near(aabb.axes.m[2][2], 1.0, 1e-9, "AABB identity");
    assert_containment(box, aabb, 1e-2);

    TopoDS_Shape tall = BRepPrimAPI_MakeBox(10.0, 50.0, 80.0).Shape();
    auto tall_aabb = obb_engine::compute_aabb(tall, 1, L"Tall", L"逐实体 / AABB(整车)");
    assert_near(tall_aabb.sizes[0], 10.0, 1e-3, "Tall dX");
    assert_near(tall_aabb.sizes[1], 50.0, 1e-3, "Tall dY");
    assert_near(tall_aabb.sizes[2], 80.0, 1e-3, "Tall dZ");

    ScopedTempDir tmp;
    fs::path in_stp = tmp.path / L"测试_整车AABB.stp";
    write_multi_solid_step(in_stp);

    fs::path out_aabb = tmp.path / L"输出_整车AABB.stp";
    auto r_aabb = obb_engine::process_step_file(
        in_stp.wstring(), out_aabb.wstring(), "both", 0.0, "exact", {1.0, 0.45, 0.05}, L"", nullptr, nullptr, "aabb");
    assert_true(r_aabb.obbs.size() == 4, "aabb both==4");
    auto rel_aabb = obb_engine::load_step_solids(out_aabb.wstring());
    assert_true(rel_aabb.first.size() == 7, "aabb reloaded==7");
    int aabb_cnt = 0;
    bool has_overall = false;
    for (const auto& s : rel_aabb.first) {
        if (s.name.rfind(L"AABB_", 0) == 0) ++aabb_cnt;
        if (s.name == L"AABB_Overall") has_overall = true;
    }
    assert_true(aabb_cnt == 4, "reloaded has 4 AABB solids");
    assert_true(has_overall, "reloaded has AABB_Overall");

    fs::path out_cmp = tmp.path / L"输出_对比.stp";
    auto r_cmp = obb_engine::process_step_file(
        in_stp.wstring(), out_cmp.wstring(), "overall", 0.0, "exact", {1.0, 0.45, 0.05}, L"", nullptr, nullptr, "both");
    assert_true(r_cmp.obbs.size() == 2, "cmp obbs==2");
    auto rel_cmp = obb_engine::load_step_solids(out_cmp.wstring());
    assert_true(rel_cmp.first.size() == 5, "cmp reloaded==5");
    assert_true(r_cmp.obbs[0].obb_volume <= r_cmp.obbs[1].obb_volume + 1e-3, "OBB vol <= AABB vol");
}

static void __stdcall dummy_progress(int32_t pct, const wchar_t* msg, void* user_data) {
    int* last_pct = static_cast<int*>(user_data);
    if (last_pct) *last_pct = pct;
    (void)msg;
}

void test_dll_c_api_end_to_end() {
    ScopedTempDir tmp;
    fs::path in_stp = tmp.path / L"测试_DLL接口.stp";
    fs::path out_stp = tmp.path / L"输出_DLL接口.stp";
    fs::path csv_p = tmp.path / L"输出_DLL接口.csv";
    write_multi_solid_step(in_stp);

    std::wstring in_w = in_stp.wstring();
    std::wstring out_w = out_stp.wstring();
    std::wstring csv_w = csv_p.wstring();

    ObbProcessOptions opts{};
    opts.input_path = in_w.c_str();
    opts.output_path = out_w.c_str();
    opts.csv_path = csv_w.c_str();
    opts.box_type = 2;  // both
    opts.mode = 2;      // both
    opts.precision = 0; // exact
    opts.margin = 1.5;
    opts.color_r = 1.0;
    opts.color_g = 0.45;
    opts.color_b = 0.05;

    int last_pct = -1;
    volatile int32_t cancel = 0;
    ObbJobHandle* handle = nullptr;
    wchar_t err_buf[1024] = {0};

    int32_t rc = obb_job_run(&opts, dummy_progress, &last_pct, &cancel, &handle, err_buf, 1024);
    assert_true(rc == 0, "obb_job_run rc==0");
    assert_true(handle != nullptr, "handle != null");
    assert_true(last_pct == 100, "progress reached 100");
    assert_true(obb_job_get_solid_count(handle) == 3, "solid count==3");
    assert_true(obb_job_get_result_count(handle) == 8, "result count==8 (3+1)*(obb+aabb)");

    ObbResultRecord rec{};
    assert_true(obb_job_get_result(handle, 0, &rec) == 0, "get_result(0)==0");
    assert_true(std::wstring(rec.name) == L"斜方体_Box", "first solid Chinese name intact");
    assert_near(rec.sizes[0], 103.0, 0.05, "DLL margin 1.5 L=103");
    assert_near(rec.sizes[1], 43.0, 0.05, "DLL margin 1.5 W=43");
    assert_near(rec.sizes[2], 23.0, 0.05, "DLL margin 1.5 H=23");

    fs::path csv2 = tmp.path / L"手动导出.csv";
    assert_true(obb_job_export_csv(handle, csv2.wstring().c_str(), err_buf, 1024) == 0, "export_csv rc==0");
    assert_true(fs::exists(csv2), "manual csv exists");
    obb_job_free(handle);

    // Regression: NaN / Infinity / negative margin must be rejected with -2
    const double bad_margins[3] = {
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::infinity(),
        -0.5
    };
    for (double bm : bad_margins) {
        opts.margin = bm;
        ObbJobHandle* bad_h = nullptr;
        int32_t bad_rc = obb_job_run(&opts, nullptr, nullptr, nullptr, &bad_h, err_buf, 1024);
        assert_true(bad_rc == -2 && bad_h == nullptr, "bad margin rejected with -2");
    }

    // Regression: CSV formula-injection guard prefixes leading '=' on text columns, not negative numbers
    obb_engine::ObbResult inj;
    inj.index = 1;
    inj.name = L"=SUM(A1:A2)";
    inj.mode_label = L"+test";
    inj.sizes = {10.0, 20.0, 30.0};
    inj.center = {-12.5, 0.0, -3.25};
    inj.solid_volume = 6000.0;
    inj.obb_volume = 6000.0;
    inj.fill_ratio = 100.0;
    inj.margin = 0.0;
    fs::path csv_inj = tmp.path / L"注入防护.csv";
    obb_engine::export_csv_report({inj}, csv_inj.wstring());
    std::ifstream fi(csv_inj, std::ios::binary);
    std::string raw_inj((std::istreambuf_iterator<char>(fi)), std::istreambuf_iterator<char>());
    assert_true(raw_inj.find("'=SUM(A1:A2)") != std::string::npos, "CSV neutralizes leading '='");
    assert_true(raw_inj.find("'+test") != std::string::npos, "CSV neutralizes leading '+'");
    assert_true(raw_inj.find(",-12.5000,") != std::string::npos, "CSV leaves negative numbers untouched");
}

} // namespace

int main() {
    SetConsoleOutputCP(CP_UTF8);
    struct TestEntry {
        const char* name;
        void (*fn)();
    };
    const TestEntry tests[] = {
        {"test_rotated_box_accuracy", test_rotated_box_accuracy},
        {"test_tilted_cylinder_accuracy", test_tilted_cylinder_accuracy},
        {"test_multi_solid_chinese_path_and_modes", test_multi_solid_chinese_path_and_modes},
        {"test_fast_mode_containment", test_fast_mode_containment},
        {"test_aabb_vehicle_coordinates", test_aabb_vehicle_coordinates},
        {"test_dll_c_api_end_to_end", test_dll_c_api_end_to_end},
    };
    int failed = 0;
    for (const auto& t : tests) {
        try {
            t.fn();
            std::cout << "[PASS] " << t.name << std::endl;
        } catch (const std::exception& ex) {
            std::cerr << "[FAIL] " << t.name << ": " << ex.what() << std::endl;
            ++failed;
        }
    }
    std::cout << "Summary: " << (6 - failed) << "/6 passed" << std::endl;
    return failed ? 1 : 0;
}

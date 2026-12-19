#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "obb_engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <unordered_map>

#include <Bnd_Box.hxx>
#include <Bnd_OBB.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepGProp.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <GeomAbs_SurfaceType.hxx>
#include <gp_Ax2.hxx>
#include <gp_Cone.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Dir.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <GProp_GProps.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <IMeshTools_Parameters.hxx>
#include <Interface_Static.hxx>
#include <Message_ProgressIndicator.hxx>
#include <Message_ProgressRange.hxx>
#include <Poly_Triangulation.hxx>
#include <Quantity_Color.hxx>
#include <Quantity_TypeOfColor.hxx>
#include <Standard_Failure.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <STEPControl_Reader.hxx>
#include <STEPControl_StepModelType.hxx>
#include <TCollection_ExtendedString.hxx>
#include <TDataStd_Name.hxx>
#include <TDF_Label.hxx>
#include <TDF_LabelSequence.hxx>
#include <TDocStd_Document.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Vertex.hxx>
#include <XCAFApp_Application.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_ColorType.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>

namespace obb_engine {

namespace {

namespace fs = std::filesystem;

inline void check_cancel(volatile int32_t* cancel_flag) {
    if (cancel_flag != nullptr && *cancel_flag != 0) {
        throw OperationCancelled();
    }
}

class CancelProgressIndicator : public Message_ProgressIndicator {
public:
    explicit CancelProgressIndicator(volatile int32_t* cancel_flag) : cancel_flag_(cancel_flag) {}

    void Show(const Message_ProgressScope& /*theScope*/, const Standard_Boolean /*isForce*/) override {}

    Standard_Boolean UserBreak() override {
        return (cancel_flag_ != nullptr && *cancel_flag_ != 0) ? Standard_True : Standard_False;
    }

private:
    volatile int32_t* cancel_flag_;
};

class ScopedXcafDoc {
public:
    ScopedXcafDoc() {
        app_ = XCAFApp_Application::GetApplication();
        app_->NewDocument(TCollection_ExtendedString("MDTV-XCAF"), doc_);
    }

    ~ScopedXcafDoc() {
        if (!app_.IsNull() && !doc_.IsNull()) {
            app_->Close(doc_);
        }
    }

    ScopedXcafDoc(const ScopedXcafDoc&) = delete;
    ScopedXcafDoc& operator=(const ScopedXcafDoc&) = delete;

    const Handle(TDocStd_Document)& doc() const { return doc_; }

private:
    Handle(XCAFApp_Application) app_;
    Handle(TDocStd_Document) doc_;
};

class TempStagingDir {
public:
    explicit TempStagingDir(const wchar_t* prefix) {
        wchar_t tmp_base[MAX_PATH] = {0};
        DWORD len = GetTempPathW(MAX_PATH, tmp_base);
        if (len == 0 || len >= MAX_PATH) {
            throw std::runtime_error("获取系统临时目录失败");
        }
        static std::atomic<uint64_t> counter{0};
        uint64_t id = ++counter;
        DWORD pid = GetCurrentProcessId();
        DWORD tick = GetTickCount();
        for (int attempt = 0; attempt < 32; ++attempt) {
            wchar_t buf[MAX_PATH] = {0};
            swprintf_s(buf, L"%s%s%lu_%lu_%llu_%d", tmp_base, prefix, pid, tick,
                       static_cast<unsigned long long>(id), attempt);
            if (CreateDirectoryW(buf, nullptr)) {
                dir_ = buf;
                return;
            }
        }
        throw std::runtime_error("创建临时中转目录失败");
    }

    ~TempStagingDir() {
        if (!dir_.empty()) {
            std::error_code ec;
            fs::remove_all(fs::path(dir_), ec);
        }
    }

    TempStagingDir(const TempStagingDir&) = delete;
    TempStagingDir& operator=(const TempStagingDir&) = delete;

    std::wstring path_for(const wchar_t* filename) const {
        return (fs::path(dir_) / filename).wstring();
    }

private:
    std::wstring dir_;
};

std::string to_occt_utf8_path(const std::wstring& wp) {
    // OCCT 7.x OSD_OpenStream interprets narrow-char paths as UTF-8 on Windows.
    return wide_to_utf8(wp);
}

std::wstring trim_ws(const std::wstring& s) {
    size_t start = 0;
    while (start < s.size() && iswspace(s[start])) ++start;
    size_t end = s.size();
    while (end > start && iswspace(s[end - 1])) --end;
    return s.substr(start, end - start);
}

std::wstring ext_string_to_wstring(const TCollection_ExtendedString& ext) {
    const Standard_ExtString raw = ext.ToExtString();
    if (!raw) {
        return {};
    }
    static_assert(sizeof(Standard_ExtCharacter) == sizeof(wchar_t), "Expected 16-bit wchar_t");
    return std::wstring(reinterpret_cast<const wchar_t*>(raw), static_cast<size_t>(ext.Length()));
}

TCollection_ExtendedString wstring_to_ext_string(const std::wstring& ws) {
    std::string u8 = wide_to_utf8(ws);
    return TCollection_ExtendedString(u8.c_str(), Standard_True);
}

std::wstring read_label_name(const TDF_Label& label) {
    Handle(TDataStd_Name) attr;
    if (label.FindAttribute(TDataStd_Name::GetID(), attr)) {
        return trim_ws(ext_string_to_wstring(attr->Get()));
    }
    return {};
}

std::optional<ColorRGB> read_label_color(const Handle(XCAFDoc_ColorTool)& color_tool, const TDF_Label& label) {
    if (color_tool.IsNull()) {
        return std::nullopt;
    }
    Quantity_Color qcol;
    const XCAFDoc_ColorType types[3] = {XCAFDoc_ColorSurf, XCAFDoc_ColorGen, XCAFDoc_ColorCurv};
    for (auto t : types) {
        if (color_tool->GetColor(label, t, qcol)) {
            return ColorRGB{qcol.Red(), qcol.Green(), qcol.Blue()};
        }
    }
    return std::nullopt;
}

std::optional<ColorRGB> read_shape_color(const Handle(XCAFDoc_ColorTool)& color_tool, const TopoDS_Shape& shape) {
    if (color_tool.IsNull()) {
        return std::nullopt;
    }
    Quantity_Color qcol;
    const XCAFDoc_ColorType types[3] = {XCAFDoc_ColorSurf, XCAFDoc_ColorGen, XCAFDoc_ColorCurv};
    for (auto t : types) {
        if (color_tool->GetColor(shape, t, qcol)) {
            return ColorRGB{qcol.Red(), qcol.Green(), qcol.Blue()};
        }
    }
    return std::nullopt;
}

TopoDS_Shape bake_location(const TopoDS_Shape& shape, const TopLoc_Location& loc) {
    if (loc.IsIdentity()) {
        return shape;
    }
    BRepBuilderAPI_Transform xform(shape, loc.Transformation(), Standard_True);
    return xform.Shape();
}

int extract_solids_from_shape(
    const TopoDS_Shape& raw_shape,
    const TopLoc_Location& acc_loc,
    const std::wstring& base_name,
    const std::optional<ColorRGB>& base_color,
    const Handle(XCAFDoc_ColorTool)& color_tool,
    std::vector<SolidItem>& results) {
    std::vector<TopoDS_Shape> found;
    for (TopExp_Explorer exp(raw_shape, TopAbs_SOLID); exp.More(); exp.Next()) {
        found.push_back(TopoDS::Solid(exp.Current()));
    }
    if (found.empty()) {
        return 0;
    }
    for (size_t k = 0; k < found.size(); ++k) {
        std::wstring name = (found.size() == 1)
            ? base_name
            : (base_name + L"_" + std::to_wstring(k + 1));
        // Read per-solid color from the original raw TShape BEFORE baking location
        auto col = base_color;
        if (!col.has_value() && !color_tool.IsNull()) {
            col = read_shape_color(color_tool, found[k]);
        }
        SolidItem item;
        item.index = static_cast<int>(results.size()) + 1;
        item.name = std::move(name);
        item.shape = bake_location(found[k], acc_loc);
        item.color_rgb = col;
        results.push_back(std::move(item));
    }
    return static_cast<int>(found.size());
}

void traverse_xcaf(
    const TDF_Label& label,
    const TopLoc_Location& acc_loc,
    const std::wstring& inherited_name,
    const std::optional<ColorRGB>& inherited_color,
    const Handle(XCAFDoc_ColorTool)& color_tool,
    std::vector<SolidItem>& items) {
    std::wstring lbl_name = read_label_name(label);
    auto lbl_color = read_label_color(color_tool, label);

    if (XCAFDoc_ShapeTool::IsReference(label)) {
        TDF_Label ref_label;
        if (XCAFDoc_ShapeTool::GetReferredShape(label, ref_label)) {
            TopLoc_Location inst_loc = XCAFDoc_ShapeTool::GetLocation(label);
            TopLoc_Location next_loc = acc_loc.Multiplied(inst_loc);
            std::wstring ref_name = !lbl_name.empty() ? lbl_name
                                  : (!read_label_name(ref_label).empty() ? read_label_name(ref_label) : inherited_name);
            auto ref_color = lbl_color.has_value() ? lbl_color
                           : (read_label_color(color_tool, ref_label).has_value() ? read_label_color(color_tool, ref_label) : inherited_color);
            traverse_xcaf(ref_label, next_loc, ref_name, ref_color, color_tool, items);
            return;
        }
    }

    std::wstring cur_name = !lbl_name.empty() ? lbl_name : inherited_name;
    auto cur_color = lbl_color.has_value() ? lbl_color : inherited_color;

    if (XCAFDoc_ShapeTool::IsAssembly(label)) {
        TDF_LabelSequence comps;
        XCAFDoc_ShapeTool::GetComponents(label, comps, Standard_False);
        for (Standard_Integer i = 1; i <= comps.Length(); ++i) {
            traverse_xcaf(comps.Value(i), acc_loc, cur_name, cur_color, color_tool, items);
        }
        return;
    }

    TopoDS_Shape raw_shape;
    if (!XCAFDoc_ShapeTool::GetShape(label, raw_shape) || raw_shape.IsNull()) {
        return;
    }

    std::wstring base_name = !cur_name.empty() ? cur_name : (L"Solid_" + std::to_wstring(items.size() + 1));
    if (!cur_color.has_value()) {
        cur_color = read_shape_color(color_tool, raw_shape);
    }
    extract_solids_from_shape(raw_shape, acc_loc, base_name, cur_color, color_tool, items);
}

obb_math::Mat3 occt_obb_axes(const TopoDS_Shape& shape) {
    Bnd_OBB obb;
    BRepBndLib::AddOBB(shape, obb, Standard_True, Standard_True, Standard_True);
    const gp_XYZ& xd = obb.XDirection();
    const gp_XYZ& yd = obb.YDirection();
    const gp_XYZ& zd = obb.ZDirection();
    obb_math::Mat3 R;
    R.set_row(0, {xd.X(), xd.Y(), xd.Z()});
    R.set_row(1, {yd.X(), yd.Y(), yd.Z()});
    R.set_row(2, {zd.X(), zd.Y(), zd.Z()});
    return obb_math::make_right_handed(R);
}

void sample_shape_points_and_cad_axes(
    const TopoDS_Shape& shape,
    std::vector<obb_math::Vec3>& out_pts,
    std::vector<obb_math::Vec3>& out_cad_axes,
    volatile int32_t* cancel_flag) {
    Bnd_Box aabb;
    BRepBndLib::AddOptimal(shape, aabb, Standard_False, Standard_False);
    if (aabb.IsVoid()) {
        throw std::runtime_error("空几何实体（包围盒为空）");
    }
    double xmin = 0, ymin = 0, zmin = 0, xmax = 0, ymax = 0, zmax = 0;
    aabb.Get(xmin, ymin, zmin, xmax, ymax, zmax);
    double dx = xmax - xmin, dy = ymax - ymin, dz = zmax - zmin;
    double diag = std::sqrt(dx * dx + dy * dy + dz * dz);
    double deflection = (diag > 0.0) ? std::max(std::min(diag * 1e-3, 1.0), 1e-3) : 1e-2;

    IMeshTools_Parameters mp;
    mp.Deflection = deflection;
    mp.Relative = Standard_False;
    mp.Angle = 0.2;
    mp.InParallel = Standard_True;
    CancelProgressIndicator prog(cancel_flag);
    BRepMesh_IncrementalMesh mesher(shape, mp, prog.Start());
    check_cancel(cancel_flag);

    out_pts.clear();
    out_cad_axes.clear();

    for (TopExp_Explorer face_exp(shape, TopAbs_FACE); face_exp.More(); face_exp.Next()) {
        TopoDS_Face face = TopoDS::Face(face_exp.Current());
        TopLoc_Location loc;
        Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
        if (!tri.IsNull() && tri->NbNodes() > 0) {
            bool has_trsf = !loc.IsIdentity();
            gp_Trsf trsf = loc.Transformation();
            for (Standard_Integer i = 1; i <= tri->NbNodes(); ++i) {
                gp_Pnt p = tri->Node(i);
                if (has_trsf) {
                    p.Transform(trsf);
                }
                out_pts.push_back({p.X(), p.Y(), p.Z()});
            }
        }

        try {
            BRepAdaptor_Surface surf(face);
            GeomAbs_SurfaceType stype = surf.GetType();
            if (stype == GeomAbs_Plane) {
                gp_Dir d = surf.Plane().Axis().Direction();
                out_cad_axes.push_back({d.X(), d.Y(), d.Z()});
            } else if (stype == GeomAbs_Cylinder) {
                gp_Dir d = surf.Cylinder().Axis().Direction();
                out_cad_axes.push_back({d.X(), d.Y(), d.Z()});
            } else if (stype == GeomAbs_Cone) {
                gp_Dir d = surf.Cone().Axis().Direction();
                out_cad_axes.push_back({d.X(), d.Y(), d.Z()});
            }
        } catch (const Standard_Failure&) {
        } catch (const std::exception&) {
        }
    }

    // Always include exact B-Rep vertices
    for (TopExp_Explorer vtx_exp(shape, TopAbs_VERTEX); vtx_exp.More(); vtx_exp.Next()) {
        gp_Pnt p = BRep_Tool::Pnt(TopoDS::Vertex(vtx_exp.Current()));
        out_pts.push_back({p.X(), p.Y(), p.Z()});
    }

    if (out_pts.empty()) {
        out_pts = {
            {xmin, ymin, zmin}, {xmax, ymin, zmin},
            {xmin, ymax, zmin}, {xmax, ymax, zmin},
            {xmin, ymin, zmax}, {xmax, ymin, zmax},
            {xmin, ymax, zmax}, {xmax, ymax, zmax},
        };
    }
}

obb_math::Mat3 solve_exact_frame(const TopoDS_Shape& shape, volatile int32_t* cancel_flag) {
    obb_math::Mat3 occt_R = occt_obb_axes(shape);
    std::vector<obb_math::Vec3> pts;
    std::vector<obb_math::Vec3> cad_axes;
    sample_shape_points_and_cad_axes(shape, pts, cad_axes, cancel_flag);
    check_cancel(cancel_flag);

    if (pts.size() > 150000) {
        size_t step = (pts.size() + 99999) / 100000;
        std::vector<obb_math::Vec3> ds;
        ds.reserve((pts.size() + step - 1) / step);
        for (size_t i = 0; i < pts.size(); i += step) {
            ds.push_back(pts[i]);
        }
        pts.swap(ds);
    }

    std::vector<obb_math::Vec3> hull_pts = pts;
    std::vector<obb_math::Vec3> hull_normals;
    if (pts.size() >= 4) {
        try {
            auto h3 = obb_math::convex_hull_3d(pts);
            hull_pts = std::move(h3.hull_pts);
            if (!h3.normals.empty()) {
                std::vector<size_t> order(h3.normals.size());
                for (size_t i = 0; i < order.size(); ++i) order[i] = i;
                std::sort(order.begin(), order.end(), [&](size_t a, size_t b) {
                    return h3.areas[a] > h3.areas[b];
                });
                std::vector<obb_math::Vec3> sorted_normals;
                sorted_normals.reserve(order.size());
                for (size_t idx : order) sorted_normals.push_back(h3.normals[idx]);

                auto deduped = obb_math::dedup_directions(sorted_normals, 0.9999);
                if (deduped.size() > 600) {
                    std::vector<obb_math::Vec3> capped;
                    capped.reserve(600);
                    for (size_t i = 0; i < 400; ++i) capped.push_back(deduped[i]);
                    size_t rest_n = deduped.size() - 400;
                    size_t stride = std::max<size_t>(1, rest_n / 200);
                    for (size_t i = 400; i < deduped.size() && capped.size() < 600; i += stride) {
                        capped.push_back(deduped[i]);
                    }
                    deduped.swap(capped);
                }
                hull_normals = std::move(deduped);
            }
        } catch (const Standard_Failure&) {
            hull_pts = pts;
        } catch (const std::exception&) {
            hull_pts = pts;
        }
    }

    // PCA axes of hull points
    std::vector<obb_math::Vec3> pca_axes;
    if (hull_pts.size() >= 3) {
        obb_math::Vec3 mean{0.0, 0.0, 0.0};
        for (const auto& p : hull_pts) mean = mean + p;
        mean = mean / static_cast<double>(hull_pts.size());
        double cov[3][3] = {{0.0}};
        for (const auto& p : hull_pts) {
            obb_math::Vec3 d = p - mean;
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) {
                    cov[r][c] += d[r] * d[c];
                }
            }
        }
        auto eig = obb_math::symmetric_eigen_3x3(cov);
        pca_axes = {eig[0], eig[1], eig[2]};
    }

    std::vector<obb_math::Vec3> all_dirs;
    all_dirs.reserve(cad_axes.size() + hull_normals.size() + pca_axes.size() + 6);
    all_dirs.insert(all_dirs.end(), cad_axes.begin(), cad_axes.end());
    all_dirs.insert(all_dirs.end(), hull_normals.begin(), hull_normals.end());
    all_dirs.insert(all_dirs.end(), pca_axes.begin(), pca_axes.end());
    all_dirs.push_back(occt_R.row(0));
    all_dirs.push_back(occt_R.row(1));
    all_dirs.push_back(occt_R.row(2));
    all_dirs.push_back({1.0, 0.0, 0.0});
    all_dirs.push_back({0.0, 1.0, 0.0});
    all_dirs.push_back({0.0, 0.0, 1.0});

    auto candidate_dirs = obb_math::dedup_directions(all_dirs, 0.99995);

    double best_vol = std::numeric_limits<double>::infinity();
    double best_area_2d = std::numeric_limits<double>::infinity();
    obb_math::Mat3 best_R = occt_R;
    if (!hull_pts.empty()) {
        best_vol = obb_math::eval_projected_volume(hull_pts, occt_R);
        best_R = occt_R;
    }

    std::vector<obb_math::Vec2> pts_2d(hull_pts.size());
    for (size_t idx = 0; idx < candidate_dirs.size(); ++idx) {
        if ((idx & 31) == 0) {
            check_cancel(cancel_flag);
        }
        obb_math::Vec3 e1, e2, uz;
        obb_math::basis_from_z(candidate_dirs[idx], e1, e2, uz);

        double min_z = std::numeric_limits<double>::infinity();
        double max_z = -std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < hull_pts.size(); ++i) {
            const auto& p = hull_pts[i];
            double zv = obb_math::dot(p, uz);
            if (zv < min_z) min_z = zv;
            if (zv > max_z) max_z = zv;
            pts_2d[i] = {obb_math::dot(p, e1), obb_math::dot(p, e2)};
        }
        double dz = max_z - min_z;
        auto hull_2d = obb_math::convex_hull_2d(pts_2d);
        obb_math::Vec2 u2d, v2d;
        double area_2d = obb_math::min_rect_2d(hull_2d, u2d, v2d);
        double vol = area_2d * dz;
        bool better = (vol < best_vol - 1e-9) ||
                      (vol <= 1e-9 && best_vol <= 1e-9 && area_2d < best_area_2d);
        if (better) {
            best_vol = vol;
            best_area_2d = area_2d;
            obb_math::Vec3 ux = e1 * u2d.x + e2 * u2d.y;
            obb_math::Vec3 uy = e1 * v2d.x + e2 * v2d.y;
            obb_math::Mat3 cand;
            cand.set_row(0, ux);
            cand.set_row(1, uy);
            cand.set_row(2, uz);
            best_R = obb_math::make_right_handed(cand);
        }
    }

    check_cancel(cancel_flag);
    if (hull_pts.size() >= 4) {
        auto refined = obb_math::refine_frame_3d(hull_pts, best_R, best_vol);
        best_R = refined.first;
    }
    return best_R;
}

void exact_brep_projection(
    const TopoDS_Shape& shape,
    const obb_math::Mat3& R_in,
    double margin,
    obb_math::Vec3& out_world_center,
    obb_math::Mat3& out_sorted_R,
    std::array<double, 3>& out_sorted_sizes) {
    obb_math::Mat3 R = obb_math::make_right_handed(R_in);
    // CRITICAL: Rows of R are ux, uy, uz, so p_local = R * p_world.
    // Pass row elements directly into gp_Trsf::SetValues (NOT R^T).
    gp_Trsf trsf;
    trsf.SetValues(
        R.m[0][0], R.m[0][1], R.m[0][2], 0.0,
        R.m[1][0], R.m[1][1], R.m[1][2], 0.0,
        R.m[2][0], R.m[2][1], R.m[2][2], 0.0);
    // Lightweight location move avoids deep-copying the entire B-Rep geometry
    TopoDS_Shape rot_shape = shape.Moved(TopLoc_Location(trsf));

    Bnd_Box box;
    BRepBndLib::AddOptimal(rot_shape, box, Standard_False, Standard_False);
    if (box.IsVoid()) {
        throw std::runtime_error("空几何实体（包围盒为空）");
    }
    double xmin = 0, ymin = 0, zmin = 0, xmax = 0, ymax = 0, zmax = 0;
    box.Get(xmin, ymin, zmin, xmax, ymax, zmax);

    double raw_sizes[3] = {
        std::max((xmax - xmin) + 2.0 * margin, 1e-4),
        std::max((ymax - ymin) + 2.0 * margin, 1e-4),
        std::max((zmax - zmin) + 2.0 * margin, 1e-4)
    };
    obb_math::Vec3 local_center{
        0.5 * (xmin + xmax),
        0.5 * (ymin + ymax),
        0.5 * (zmin + zmax)
    };
    out_world_center = obb_math::mul_transpose_vec(R, local_center);

    // Sort axes descending so L >= W >= H while preserving det(R) = +1
    int perm[3] = {0, 1, 2};
    std::sort(perm, perm + 3, [&](int a, int b) {
        return raw_sizes[a] > raw_sizes[b];
    });
    for (int i = 0; i < 3; ++i) {
        out_sorted_sizes[i] = raw_sizes[perm[i]];
        out_sorted_R.set_row(i, R.row(perm[i]));
    }
    if (obb_math::det(out_sorted_R) < 0.0) {
        out_sorted_R.set_row(2, -out_sorted_R.row(2));
    }
}

TopoDS_Shape make_obb_solid(const ObbResult& obb) {
    double L = obb.sizes[0], W = obb.sizes[1], H = obb.sizes[2];
    obb_math::Vec3 ux = obb.axes.row(0);
    obb_math::Vec3 uy = obb.axes.row(1);
    obb_math::Vec3 uz = obb.axes.row(2);
    obb_math::Vec3 p0 = obb.center - ux * (0.5 * L) - uy * (0.5 * W) - uz * (0.5 * H);
    gp_Ax2 ax2(
        gp_Pnt(p0.x, p0.y, p0.z),
        gp_Dir(uz.x, uz.y, uz.z),
        gp_Dir(ux.x, ux.y, ux.z));
    return BRepPrimAPI_MakeBox(ax2, L, W, H).Shape();
}

double compute_solid_volume(const TopoDS_Shape& shape) {
    GProp_GProps props;
    BRepGProp::VolumeProperties(shape, props);
    return std::max(0.0, props.Mass());
}

ColorRGB contrasting_aabb_color(const ColorRGB& obb_color) {
    const double cr = 0.05, cg = 0.65, cb = 0.95;
    double dist2 = (obb_color.r - cr) * (obb_color.r - cr)
                 + (obb_color.g - cg) * (obb_color.g - cg)
                 + (obb_color.b - cb) * (obb_color.b - cb);
    if (dist2 < 0.08) {
        return {0.15, 0.78, 0.28};
    }
    return {0.05, 0.55, 0.95};
}

std::string sanitize_csv_text(const std::string& field) {
    if (!field.empty()) {
        char c = field[0];
        if (c == '=' || c == '+' || c == '-' || c == '@' || c == '\t' || c == '\r') {
            return "'" + field;
        }
    }
    return field;
}

std::string csv_escape(const std::string& field) {
    bool need_quote = false;
    for (char ch : field) {
        if (ch == ',' || ch == '"' || ch == '\r' || ch == '\n') {
            need_quote = true;
            break;
        }
    }
    if (!need_quote) {
        return field;
    }
    std::string out;
    out.reserve(field.size() + 4);
    out.push_back('"');
    for (char ch : field) {
        if (ch == '"') out.push_back('"');
        out.push_back(ch);
    }
    out.push_back('"');
    return out;
}

std::string fmt_fixed(double v, int digits) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%.*f", digits, v);
    return std::string(buf);
}

std::string fmt_vec3(const obb_math::Vec3& v) {
    char buf[128];
    snprintf(buf, sizeof(buf), "(%.6f, %.6f, %.6f)", v.x, v.y, v.z);
    return std::string(buf);
}

void write_csv_row(std::ofstream& out, const std::vector<std::string>& cols) {
    for (size_t i = 0; i < cols.size(); ++i) {
        if (i > 0) out.put(',');
        out << csv_escape(cols[i]);
    }
    out << "\r\n";
}

} // namespace

std::string wide_to_utf8(const std::wstring& ws) {
    if (ws.empty()) return {};
    int need = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()),
                                   nullptr, 0, nullptr, nullptr);
    if (need <= 0) return {};
    std::string out(need, '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()),
                        out.data(), need, nullptr, nullptr);
    return out;
}

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int need = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                                   nullptr, 0);
    if (need <= 0) return {};
    std::wstring out(need, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                        out.data(), need);
    return out;
}

std::pair<std::vector<SolidItem>, std::vector<std::wstring>> load_step_solids(
    const std::wstring& input_path,
    volatile int32_t* cancel_flag) {
    DWORD attrs = GetFileAttributesW(input_path.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
        throw std::runtime_error("输入文件不存在: " + wide_to_utf8(input_path));
    }

    std::vector<std::wstring> warnings;
    TempStagingDir tmp(L"stp_obb_in_");

    std::wstring ext = fs::path(input_path).extension().wstring();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
    if (ext != L".stp" && ext != L".step") {
        ext = L".stp";
    }
    std::wstring staged_in_w = tmp.path_for((L"input" + ext).c_str());
    if (!CopyFileW(input_path.c_str(), staged_in_w.c_str(), FALSE)) {
        DWORD err = GetLastError();
        throw std::runtime_error("拷贝输入 STEP 文件至临时目录失败 (错误码: " + std::to_string(err) + ")");
    }
    std::string staged_in = to_occt_utf8_path(staged_in_w);

    ScopedXcafDoc xcaf;
    const Handle(TDocStd_Document)& doc = xcaf.doc();
    STEPCAFControl_Reader reader;
    // Initialize STEP controller before calling Interface_Static::SetCVal
    Interface_Static::SetCVal("xstep.cascade.unit", "MM");
    reader.SetNameMode(Standard_True);
    reader.SetColorMode(Standard_True);

    IFSelect_ReturnStatus status = reader.ReadFile(staged_in.c_str());
    if (status != IFSelect_RetDone) {
        throw std::runtime_error("读取 STEP 文件失败 (状态码: " + std::to_string(static_cast<int>(status)) + ")");
    }
    check_cancel(cancel_flag);

    std::vector<SolidItem> items;
    CancelProgressIndicator prog(cancel_flag);
    if (reader.Transfer(doc, prog.Start())) {
        check_cancel(cancel_flag);
        Handle(XCAFDoc_ShapeTool) shape_tool = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
        Handle(XCAFDoc_ColorTool) color_tool = XCAFDoc_DocumentTool::ColorTool(doc->Main());
        TDF_LabelSequence free_labels;
        shape_tool->GetFreeShapes(free_labels);
        for (Standard_Integer idx = 1; idx <= free_labels.Length(); ++idx) {
            traverse_xcaf(free_labels.Value(idx), TopLoc_Location(), L"", std::nullopt, color_tool, items);
        }
    }
    check_cancel(cancel_flag);

    // Fallback to plain STEPControl_Reader if XCAF yielded no solids
    if (items.empty()) {
        STEPControl_Reader plain_reader;
        if (plain_reader.ReadFile(staged_in.c_str()) == IFSelect_RetDone) {
            check_cancel(cancel_flag);
            CancelProgressIndicator plain_prog(cancel_flag);
            plain_reader.TransferRoots(plain_prog.Start());
            check_cancel(cancel_flag);
            TopoDS_Shape one_shape = plain_reader.OneShape();
            if (!one_shape.IsNull()) {
                extract_solids_from_shape(one_shape, TopLoc_Location(), L"Solid", std::nullopt, Handle(XCAFDoc_ColorTool)(), items);
                if (items.empty()) {
                    std::vector<TopoDS_Shape> shells;
                    for (TopExp_Explorer exp(one_shape, TopAbs_SHELL); exp.More(); exp.Next()) {
                        shells.push_back(TopoDS::Shell(exp.Current()));
                    }
                    if (!shells.empty()) {
                        warnings.push_back(L"模型中未检测到封闭实体(Solid)，已回退为壳体(Shell)计算包络。");
                        for (size_t k = 0; k < shells.size(); ++k) {
                            SolidItem si;
                            si.index = static_cast<int>(k + 1);
                            si.name = L"Shell_" + std::to_wstring(k + 1);
                            si.shape = shells[k];
                            items.push_back(std::move(si));
                        }
                    } else {
                        warnings.push_back(L"模型中未检测到封闭实体(Solid)，已按整体几何形状计算包络。");
                        SolidItem si;
                        si.index = 1;
                        si.name = L"Shape_1";
                        si.shape = one_shape;
                        items.push_back(std::move(si));
                    }
                }
            }
        }
    }

    // Ensure unique non-empty names
    std::unordered_map<std::wstring, int> seen;
    for (auto& item : items) {
        std::wstring nm = !item.name.empty() ? item.name : (L"Solid_" + std::to_wstring(item.index));
        int count = ++seen[nm];
        item.name = (count > 1) ? (nm + L"_" + std::to_wstring(count)) : nm;
    }

    if (items.empty()) {
        throw std::runtime_error("未能从 STEP 文件中解析出任何有效三维几何体。");
    }
    return {std::move(items), std::move(warnings)};
}

ObbResult compute_obb(
    const TopoDS_Shape& shape,
    int index,
    const std::wstring& name,
    const std::wstring& mode_label,
    double margin,
    const std::string& precision,
    volatile int32_t* cancel_flag) {
    check_cancel(cancel_flag);
    obb_math::Mat3 R = (precision == "fast")
        ? occt_obb_axes(shape)
        : solve_exact_frame(shape, cancel_flag);

    check_cancel(cancel_flag);
    ObbResult res;
    res.index = index;
    res.name = name;
    res.mode_label = mode_label;
    res.margin = margin;
    res.box_type = "obb";
    exact_brep_projection(shape, R, margin, res.center, res.axes, res.sizes);
    res.obb_volume = res.sizes[0] * res.sizes[1] * res.sizes[2];
    res.solid_volume = compute_solid_volume(shape);
    res.fill_ratio = (res.obb_volume > 1e-12) ? (res.solid_volume / res.obb_volume * 100.0) : 0.0;
    res.obb_shape = make_obb_solid(res);
    return res;
}

ObbResult compute_aabb(
    const TopoDS_Shape& shape,
    int index,
    const std::wstring& name,
    const std::wstring& mode_label,
    double margin,
    volatile int32_t* cancel_flag) {
    check_cancel(cancel_flag);
    Bnd_Box box;
    BRepBndLib::AddOptimal(shape, box, Standard_False, Standard_False);
    if (box.IsVoid()) {
        throw std::runtime_error("空几何实体（包围盒为空）");
    }
    double xmin = 0, ymin = 0, zmin = 0, xmax = 0, ymax = 0, zmax = 0;
    box.Get(xmin, ymin, zmin, xmax, ymax, zmax);

    ObbResult res;
    res.index = index;
    res.name = name;
    res.mode_label = mode_label;
    res.axes = obb_math::Mat3::identity();
    res.sizes = {
        std::max((xmax - xmin) + 2.0 * margin, 1e-4),
        std::max((ymax - ymin) + 2.0 * margin, 1e-4),
        std::max((zmax - zmin) + 2.0 * margin, 1e-4)
    };
    res.center = {
        0.5 * (xmin + xmax),
        0.5 * (ymin + ymax),
        0.5 * (zmin + zmax)
    };
    res.obb_volume = res.sizes[0] * res.sizes[1] * res.sizes[2];
    res.solid_volume = compute_solid_volume(shape);
    res.fill_ratio = (res.obb_volume > 1e-12) ? (res.solid_volume / res.obb_volume * 100.0) : 0.0;
    res.margin = margin;
    res.box_type = "aabb";
    res.obb_shape = make_obb_solid(res);
    return res;
}

void export_step_with_obb(
    const std::vector<SolidItem>& solids,
    const std::vector<ObbResult>& obbs,
    const std::wstring& output_path,
    ColorRGB obb_color_rgb,
    volatile int32_t* cancel_flag) {
    fs::path out_p(output_path);
    if (out_p.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(out_p.parent_path(), ec);
    }

    ScopedXcafDoc xcaf;
    const Handle(TDocStd_Document)& doc = xcaf.doc();
    Handle(XCAFDoc_ShapeTool) shape_tool = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
    Handle(XCAFDoc_ColorTool) color_tool = XCAFDoc_DocumentTool::ColorTool(doc->Main());

    TDF_Label root_lbl = shape_tool->NewShape();
    TDataStd_Name::Set(root_lbl, wstring_to_ext_string(L"OBB_Result"));

    TDF_Label orig_asm = shape_tool->NewShape();
    TDataStd_Name::Set(orig_asm, wstring_to_ext_string(L"Original_Solids"));

    for (const auto& item : solids) {
        TDF_Label part_lbl = shape_tool->AddShape(item.shape, Standard_False);
        TDataStd_Name::Set(part_lbl, wstring_to_ext_string(item.name));
        if (item.color_rgb.has_value()) {
            const auto& c = *item.color_rgb;
            color_tool->SetColor(part_lbl, Quantity_Color(c.r, c.g, c.b, Quantity_TOC_RGB), XCAFDoc_ColorSurf);
        }
        TDF_Label comp_lbl = shape_tool->AddComponent(orig_asm, part_lbl, TopLoc_Location());
        TDataStd_Name::Set(comp_lbl, wstring_to_ext_string(item.name));
    }
    shape_tool->AddComponent(root_lbl, orig_asm, TopLoc_Location());

    std::vector<const ObbResult*> obb_items;
    std::vector<const ObbResult*> aabb_items;
    for (const auto& b : obbs) {
        if (b.box_type == "aabb") {
            aabb_items.push_back(&b);
        } else {
            obb_items.push_back(&b);
        }
    }

    auto add_group = [&](const std::wstring& group_name,
                         const std::vector<const ObbResult*>& list,
                         const std::wstring& prefix,
                         ColorRGB rgb) {
        if (list.empty()) return;
        TDF_Label asm_lbl = shape_tool->NewShape();
        TDataStd_Name::Set(asm_lbl, wstring_to_ext_string(group_name));
        Quantity_Color qcol(rgb.r, rgb.g, rgb.b, Quantity_TOC_RGB);
        for (const ObbResult* box_item : list) {
            TopoDS_Shape box_shape = !box_item->obb_shape.IsNull() ? box_item->obb_shape : make_obb_solid(*box_item);
            std::wstring box_name = prefix + L"_" + box_item->name;
            TDF_Label part_lbl = shape_tool->AddShape(box_shape, Standard_False);
            TDataStd_Name::Set(part_lbl, wstring_to_ext_string(box_name));
            color_tool->SetColor(part_lbl, qcol, XCAFDoc_ColorSurf);
            TDF_Label comp_lbl = shape_tool->AddComponent(asm_lbl, part_lbl, TopLoc_Location());
            TDataStd_Name::Set(comp_lbl, wstring_to_ext_string(box_name));
        }
        shape_tool->AddComponent(root_lbl, asm_lbl, TopLoc_Location());
    };

    add_group(L"OBB_Envelopes", obb_items, L"OBB", obb_color_rgb);
    ColorRGB aabb_rgb = !obb_items.empty() ? contrasting_aabb_color(obb_color_rgb) : obb_color_rgb;
    add_group(L"AABB_Vehicle_Envelopes", aabb_items, L"AABB", aabb_rgb);

    shape_tool->UpdateAssemblies();

    TempStagingDir tmp(L"stp_obb_out_");
    std::wstring staged_out_w = tmp.path_for(L"output.stp");
    std::string staged_out = to_occt_utf8_path(staged_out_w);

    STEPCAFControl_Writer writer;
    // Initialize STEP controller before calling Interface_Static::SetCVal
    Interface_Static::SetCVal("write.step.unit", "MM");
    Interface_Static::SetCVal("write.step.schema", "AP214");
    writer.SetNameMode(Standard_True);
    writer.SetColorMode(Standard_True);
    CancelProgressIndicator prog(cancel_flag);
    if (!writer.Transfer(doc, STEPControl_AsIs, nullptr, prog.Start())) {
        check_cancel(cancel_flag);
        throw std::runtime_error("STEPCAFControl_Writer Transfer 失败");
    }
    check_cancel(cancel_flag);
    if (writer.Write(staged_out.c_str()) != IFSelect_RetDone) {
        throw std::runtime_error("STEPCAFControl_Writer Write 失败");
    }
    if (!CopyFileW(staged_out_w.c_str(), output_path.c_str(), FALSE)) {
        DWORD err = GetLastError();
        throw std::runtime_error("拷贝输出 STEP 文件到目标路径失败: " + wide_to_utf8(output_path) +
                                 " (错误码: " + std::to_string(err) + ")");
    }
}

void export_csv_report(const std::vector<ObbResult>& obbs, const std::wstring& csv_path) {
    fs::path cp(csv_path);
    if (cp.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(cp.parent_path(), ec);
    }

    std::ofstream out(cp, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        throw std::runtime_error("无法写入 CSV 文件: " + wide_to_utf8(csv_path));
    }

    // Write UTF-8 BOM for Windows Excel compatibility
    const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
    out.write(reinterpret_cast<const char*>(bom), 3);

    write_csv_row(out, {
        wide_to_utf8(L"序号"),
        wide_to_utf8(L"名称"),
        wide_to_utf8(L"模式"),
        wide_to_utf8(L"长/X_mm"),
        wide_to_utf8(L"宽/Y_mm"),
        wide_to_utf8(L"高/Z_mm"),
        wide_to_utf8(L"实体体积_mm3"),
        wide_to_utf8(L"包络体积_mm3"),
        wide_to_utf8(L"填充率_%"),
        wide_to_utf8(L"中心X_mm"),
        wide_to_utf8(L"中心Y_mm"),
        wide_to_utf8(L"中心Z_mm"),
        wide_to_utf8(L"X轴方向"),
        wide_to_utf8(L"Y轴方向"),
        wide_to_utf8(L"Z轴方向"),
        wide_to_utf8(L"余量_mm"),
    });

    for (const auto& obb : obbs) {
        write_csv_row(out, {
            std::to_string(obb.index),
            sanitize_csv_text(wide_to_utf8(obb.name)),
            sanitize_csv_text(wide_to_utf8(obb.mode_label)),
            fmt_fixed(obb.sizes[0], 4),
            fmt_fixed(obb.sizes[1], 4),
            fmt_fixed(obb.sizes[2], 4),
            fmt_fixed(obb.solid_volume, 4),
            fmt_fixed(obb.obb_volume, 4),
            fmt_fixed(obb.fill_ratio, 2),
            fmt_fixed(obb.center.x, 4),
            fmt_fixed(obb.center.y, 4),
            fmt_fixed(obb.center.z, 4),
            fmt_vec3(obb.axes.row(0)),
            fmt_vec3(obb.axes.row(1)),
            fmt_vec3(obb.axes.row(2)),
            fmt_fixed(obb.margin, 4),
        });
    }
    out.flush();
    if (!out) {
        throw std::runtime_error("写入 CSV 文件时发生 I/O 错误");
    }
}

ProcessOutput process_step_file(
    const std::wstring& input_path,
    const std::wstring& output_path,
    const std::string& mode,
    double margin,
    const std::string& precision,
    ColorRGB obb_color_rgb,
    const std::wstring& csv_path,
    const ProgressCallback& progress_cb,
    volatile int32_t* cancel_flag,
    const std::string& box_type) {
    if (mode != "per_solid" && mode != "overall" && mode != "both") {
        throw std::invalid_argument("不支持的模式: " + mode);
    }
    if (precision != "exact" && precision != "fast") {
        throw std::invalid_argument("不支持的精度模式: " + precision);
    }
    if (box_type != "obb" && box_type != "aabb" && box_type != "both") {
        throw std::invalid_argument("不支持的包络类型: " + box_type);
    }

    auto report = [&](int pct, const std::wstring& msg) {
        if (progress_cb) {
            progress_cb(pct, msg);
        }
    };

    report(5, L"正在读取 STEP 模型...");
    check_cancel(cancel_flag);
    auto loaded = load_step_solids(input_path, cancel_flag);
    check_cancel(cancel_flag);

    ProcessOutput result;
    result.solids = std::move(loaded.first);
    result.warnings = std::move(loaded.second);

    const bool do_obb = (box_type == "obb" || box_type == "both");
    const bool do_aabb = (box_type == "aabb" || box_type == "both");
    const int n_types = (do_obb ? 1 : 0) + (do_aabb ? 1 : 0);
    const int n_solids = static_cast<int>(result.solids.size());
    const int total_tasks =
        (((mode == "per_solid" || mode == "both") ? n_solids : 0) +
         ((mode == "overall" || mode == "both") ? 1 : 0)) * n_types;
    int done_tasks = 0;

    if (mode == "per_solid" || mode == "both") {
        for (const auto& item : result.solids) {
            Bnd_Box chk_box;
            BRepBndLib::AddOptimal(item.shape, chk_box, Standard_False, Standard_False);
            if (chk_box.IsVoid()) {
                result.warnings.push_back(L"已跳过空几何实体: " + item.name);
                done_tasks += n_types;
                continue;
            }
            if (do_obb) {
                check_cancel(cancel_flag);
                int pct = 10 + 70 * done_tasks / std::max(1, total_tasks);
                report(pct, L"正在计算逐实体 OBB (" + std::to_wstring(item.index) + L"/" +
                            std::to_wstring(n_solids) + L"): " + item.name);
                result.obbs.push_back(compute_obb(
                    item.shape,
                    static_cast<int>(result.obbs.size()) + 1,
                    item.name,
                    L"逐实体 / OBB",
                    margin,
                    precision,
                    cancel_flag));
                ++done_tasks;
            }
            if (do_aabb) {
                check_cancel(cancel_flag);
                int pct = 10 + 70 * done_tasks / std::max(1, total_tasks);
                report(pct, L"正在计算逐实体 整车AABB (" + std::to_wstring(item.index) + L"/" +
                            std::to_wstring(n_solids) + L"): " + item.name);
                result.obbs.push_back(compute_aabb(
                    item.shape,
                    static_cast<int>(result.obbs.size()) + 1,
                    item.name,
                    L"逐实体 / AABB(整车)",
                    margin,
                    cancel_flag));
                ++done_tasks;
            }
        }
    }

    if (mode == "overall" || mode == "both") {
        TopoDS_Compound compound;
        BRep_Builder builder;
        builder.MakeCompound(compound);
        for (const auto& item : result.solids) {
            builder.Add(compound, item.shape);
        }

        Bnd_Box ov_box;
        BRepBndLib::AddOptimal(compound, ov_box, Standard_False, Standard_False);
        if (ov_box.IsVoid()) {
            result.warnings.push_back(L"整体模型包围盒为空，已跳过整体包络计算。");
            done_tasks += n_types;
        } else {
            if (do_obb) {
                check_cancel(cancel_flag);
                int pct = 10 + 70 * done_tasks / std::max(1, total_tasks);
                report(pct, L"正在计算整体总 OBB 包络...");
                result.obbs.push_back(compute_obb(
                    compound,
                    static_cast<int>(result.obbs.size()) + 1,
                    L"Overall",
                    L"整体 / OBB",
                    margin,
                    precision,
                    cancel_flag));
                ++done_tasks;
            }
            if (do_aabb) {
                check_cancel(cancel_flag);
                int pct = 10 + 70 * done_tasks / std::max(1, total_tasks);
                report(pct, L"正在计算整体 整车AABB 包络...");
                result.obbs.push_back(compute_aabb(
                    compound,
                    static_cast<int>(result.obbs.size()) + 1,
                    L"Overall",
                    L"整体 / AABB(整车)",
                    margin,
                    cancel_flag));
                ++done_tasks;
            }
        }
    }

    if (result.obbs.empty()) {
        throw std::runtime_error("未能生成任何有效包络盒（所有实体可能为空几何）");
    }

    check_cancel(cancel_flag);
    report(85, L"正在导出 原实体 + 包络 STEP 文件...");
    export_step_with_obb(result.solids, result.obbs, output_path, obb_color_rgb, cancel_flag);

    // Do NOT check cancel after output STEP has already been written to target path.
    if (!csv_path.empty()) {
        report(95, L"正在导出 CSV 尺寸清单...");
        export_csv_report(result.obbs, csv_path);
    }

    report(100, L"完成：共处理 " + std::to_wstring(n_solids) + L" 个实体，生成 " +
                std::to_wstring(result.obbs.size()) + L" 个包络盒");
    return result;
}

} // namespace obb_engine

#pragma once

#include "obb_math.h"

#include <array>
#include <atomic>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <TopoDS_Shape.hxx>

namespace obb_engine {

struct OperationCancelled : public std::runtime_error {
    OperationCancelled() : std::runtime_error("任务已取消") {}
};

struct ColorRGB {
    double r = 1.0;
    double g = 0.45;
    double b = 0.05;
};

struct SolidItem {
    int index = 0;
    std::wstring name;
    TopoDS_Shape shape;
    std::optional<ColorRGB> color_rgb;
};

struct ObbResult {
    int index = 0;
    std::wstring name;
    std::wstring mode_label;
    obb_math::Vec3 center;
    obb_math::Mat3 axes;             // rows ux, uy, uz (det=+1)
    std::array<double, 3> sizes{};   // OBB: L>=W>=H; AABB: dX, dY, dZ
    double solid_volume = 0.0;
    double obb_volume = 0.0;
    double fill_ratio = 0.0;
    double margin = 0.0;
    std::string box_type = "obb";    // "obb" or "aabb"
    TopoDS_Shape obb_shape;
};

struct ProcessOutput {
    std::vector<SolidItem> solids;
    std::vector<ObbResult> obbs;
    std::vector<std::wstring> warnings;
};

using ProgressCallback = std::function<void(int, const std::wstring&)>;

std::string wide_to_utf8(const std::wstring& ws);
std::wstring utf8_to_wide(const std::string& s);

std::pair<std::vector<SolidItem>, std::vector<std::wstring>> load_step_solids(
    const std::wstring& input_path,
    volatile int32_t* cancel_flag = nullptr);

ObbResult compute_obb(
    const TopoDS_Shape& shape,
    int index,
    const std::wstring& name,
    const std::wstring& mode_label,
    double margin = 0.0,
    const std::string& precision = "exact",
    volatile int32_t* cancel_flag = nullptr);

ObbResult compute_aabb(
    const TopoDS_Shape& shape,
    int index,
    const std::wstring& name,
    const std::wstring& mode_label,
    double margin = 0.0,
    volatile int32_t* cancel_flag = nullptr);

void export_step_with_obb(
    const std::vector<SolidItem>& solids,
    const std::vector<ObbResult>& obbs,
    const std::wstring& output_path,
    ColorRGB obb_color_rgb = {1.0, 0.45, 0.05},
    volatile int32_t* cancel_flag = nullptr);

void export_csv_report(const std::vector<ObbResult>& obbs, const std::wstring& csv_path);

ProcessOutput process_step_file(
    const std::wstring& input_path,
    const std::wstring& output_path,
    const std::string& mode = "per_solid",
    double margin = 0.0,
    const std::string& precision = "exact",
    ColorRGB obb_color_rgb = {1.0, 0.45, 0.05},
    const std::wstring& csv_path = L"",
    const ProgressCallback& progress_cb = nullptr,
    volatile int32_t* cancel_flag = nullptr,
    const std::string& box_type = "obb");

} // namespace obb_engine

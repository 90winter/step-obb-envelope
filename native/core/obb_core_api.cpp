#include "obb_core_api.h"
#include "obb_engine.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwchar>
#include <memory>
#include <string>

#include <Standard_Failure.hxx>

struct ObbJobHandle {
    obb_engine::ProcessOutput output;
};

namespace {

void copy_wstr(wchar_t* dst, int32_t dst_len, const std::wstring& src) {
    if (!dst || dst_len <= 0) {
        return;
    }
    size_t max_chars = static_cast<size_t>(dst_len - 1);
    size_t n = (src.size() < max_chars) ? src.size() : max_chars;
    if (n > 0) {
        std::wmemcpy(dst, src.data(), n);
    }
    dst[n] = L'\0';
}

const char* box_type_str(int32_t v) {
    switch (v) {
        case 0: return "obb";
        case 1: return "aabb";
        case 2: return "both";
        default: return nullptr;
    }
}

const char* mode_str(int32_t v) {
    switch (v) {
        case 0: return "per_solid";
        case 1: return "overall";
        case 2: return "both";
        default: return nullptr;
    }
}

const char* precision_str(int32_t v) {
    switch (v) {
        case 0: return "exact";
        case 1: return "fast";
        default: return nullptr;
    }
}

} // namespace

extern "C" {

OBB_API int32_t __stdcall obb_job_run(
    const ObbProcessOptions* opts,
    ObbProgressCallback progress_cb,
    void* user_data,
    volatile int32_t* cancel_flag,
    ObbJobHandle** out_handle,
    wchar_t* err_buf,
    int32_t err_buf_len) {
    if (out_handle) {
        *out_handle = nullptr;
    }
    if (err_buf && err_buf_len > 0) {
        err_buf[0] = L'\0';
    }
    if (!opts || !opts->input_path || !opts->output_path || !out_handle) {
        copy_wstr(err_buf, err_buf_len, L"无效的输入参数");
        return -2;
    }
    const char* bt = box_type_str(opts->box_type);
    const char* md = mode_str(opts->mode);
    const char* pr = precision_str(opts->precision);
    if (!bt || !md || !pr) {
        copy_wstr(err_buf, err_buf_len, L"无效的枚举参数（box_type / mode / precision）");
        return -2;
    }
    if (!std::isfinite(opts->margin) || opts->margin < 0.0) {
        copy_wstr(err_buf, err_buf_len, L"单边余量必须是大于等于 0 的有限数值");
        return -2;
    }
    if (!std::isfinite(opts->color_r) || !std::isfinite(opts->color_g) || !std::isfinite(opts->color_b)) {
        copy_wstr(err_buf, err_buf_len, L"颜色分量必须是有限数值");
        return -2;
    }

    try {
        obb_engine::ProgressCallback cb;
        if (progress_cb) {
            cb = [progress_cb, user_data](int pct, const std::wstring& msg) {
                progress_cb(pct, msg.c_str(), user_data);
            };
        }

        std::wstring csv_p = (opts->csv_path && opts->csv_path[0] != L'\0')
            ? std::wstring(opts->csv_path)
            : std::wstring();
        obb_engine::ColorRGB rgb{
            std::clamp(opts->color_r, 0.0, 1.0),
            std::clamp(opts->color_g, 0.0, 1.0),
            std::clamp(opts->color_b, 0.0, 1.0)
        };

        auto handle = std::make_unique<ObbJobHandle>();
        handle->output = obb_engine::process_step_file(
            opts->input_path,
            opts->output_path,
            md,
            opts->margin,
            pr,
            rgb,
            csv_p,
            cb,
            cancel_flag,
            bt);
        *out_handle = handle.release();
        return 0;
    } catch (const obb_engine::OperationCancelled&) {
        copy_wstr(err_buf, err_buf_len, L"任务已取消");
        return 1;
    } catch (const Standard_Failure& ex) {
        const char* raw_msg = ex.GetMessageString();
        std::string msg;
        if (raw_msg && raw_msg[0] != '\0') {
            msg = raw_msg;
        } else if (!ex.DynamicType().IsNull() && ex.DynamicType()->Name() && ex.DynamicType()->Name()[0] != '\0') {
            msg = ex.DynamicType()->Name();
        } else {
            msg = "OCCT 内部错误";
        }
        copy_wstr(err_buf, err_buf_len, obb_engine::utf8_to_wide(msg));
        return -1;
    } catch (const std::exception& ex) {
        copy_wstr(err_buf, err_buf_len, obb_engine::utf8_to_wide(ex.what()));
        return -1;
    } catch (...) {
        copy_wstr(err_buf, err_buf_len, L"发生未知异常");
        return -1;
    }
}

OBB_API int32_t __stdcall obb_job_get_solid_count(const ObbJobHandle* handle) {
    if (!handle) return 0;
    return static_cast<int32_t>(handle->output.solids.size());
}

OBB_API int32_t __stdcall obb_job_get_result_count(const ObbJobHandle* handle) {
    if (!handle) return 0;
    return static_cast<int32_t>(handle->output.obbs.size());
}

OBB_API int32_t __stdcall obb_job_get_result(const ObbJobHandle* handle, int32_t idx, ObbResultRecord* out_rec) {
    if (!handle || !out_rec || idx < 0 || static_cast<size_t>(idx) >= handle->output.obbs.size()) {
        return -1;
    }
    const auto& src = handle->output.obbs[static_cast<size_t>(idx)];
    std::memset(out_rec, 0, sizeof(ObbResultRecord));
    out_rec->index = src.index;
    copy_wstr(out_rec->name, 256, src.name);
    copy_wstr(out_rec->mode_label, 64, src.mode_label);
    out_rec->box_type = (src.box_type == "aabb") ? 1 : 0;
    for (int i = 0; i < 3; ++i) {
        out_rec->sizes[i] = src.sizes[i];
        out_rec->center[i] = src.center[i];
    }
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            out_rec->axes[r * 3 + c] = src.axes.m[r][c];
        }
    }
    out_rec->solid_volume = src.solid_volume;
    out_rec->obb_volume = src.obb_volume;
    out_rec->fill_ratio = src.fill_ratio;
    out_rec->margin = src.margin;
    return 0;
}

OBB_API int32_t __stdcall obb_job_get_warning_count(const ObbJobHandle* handle) {
    if (!handle) return 0;
    return static_cast<int32_t>(handle->output.warnings.size());
}

OBB_API int32_t __stdcall obb_job_get_warning(const ObbJobHandle* handle, int32_t idx, wchar_t* buf, int32_t buf_len) {
    if (!handle || !buf || buf_len <= 0 || idx < 0 || static_cast<size_t>(idx) >= handle->output.warnings.size()) {
        return -1;
    }
    copy_wstr(buf, buf_len, handle->output.warnings[static_cast<size_t>(idx)]);
    return 0;
}

OBB_API int32_t __stdcall obb_job_export_csv(
    const ObbJobHandle* handle,
    const wchar_t* csv_path,
    wchar_t* err_buf,
    int32_t err_buf_len) {
    if (err_buf && err_buf_len > 0) err_buf[0] = L'\0';
    if (!handle || !csv_path || csv_path[0] == L'\0') {
        copy_wstr(err_buf, err_buf_len, L"无效的句柄或 CSV 路径");
        return -2;
    }
    try {
        obb_engine::export_csv_report(handle->output.obbs, csv_path);
        return 0;
    } catch (const std::exception& ex) {
        copy_wstr(err_buf, err_buf_len, obb_engine::utf8_to_wide(ex.what()));
        return -1;
    } catch (...) {
        copy_wstr(err_buf, err_buf_len, L"导出 CSV 时发生未知异常");
        return -1;
    }
}

OBB_API void __stdcall obb_job_free(ObbJobHandle* handle) {
    delete handle;
}

} // extern "C"

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(OBB_CORE_EXPORTS)
#define OBB_API __declspec(dllexport)
#elif defined(OBB_CORE_STATIC)
#define OBB_API
#else
#define OBB_API __declspec(dllimport)
#endif

#pragma pack(push, 8)

typedef struct ObbProcessOptions {
    const wchar_t* input_path;
    const wchar_t* output_path;
    const wchar_t* csv_path;   /* nullable */
    int32_t box_type;          /* 0 = obb, 1 = aabb, 2 = both */
    int32_t mode;              /* 0 = per_solid, 1 = overall, 2 = both */
    int32_t precision;         /* 0 = exact, 1 = fast */
    double margin;             /* single-side margin in mm */
    double color_r;            /* 0..1 */
    double color_g;            /* 0..1 */
    double color_b;            /* 0..1 */
} ObbProcessOptions;

typedef struct ObbResultRecord {
    int32_t index;
    wchar_t name[256];
    wchar_t mode_label[64];
    int32_t box_type;          /* 0 = obb, 1 = aabb */
    double sizes[3];           /* OBB: L>=W>=H; AABB: dX, dY, dZ */
    double center[3];
    double axes[9];            /* row-major ux, uy, uz (right-handed, det=+1) */
    double solid_volume;
    double obb_volume;
    double fill_ratio;         /* percentage 0..100 */
    double margin;
} ObbResultRecord;

#pragma pack(pop)

typedef void (__stdcall *ObbProgressCallback)(int32_t pct, const wchar_t* msg, void* user_data);

typedef struct ObbJobHandle ObbJobHandle;

/* Returns 0 on success, 1 if cancelled, <0 on error */
OBB_API int32_t __stdcall obb_job_run(
    const ObbProcessOptions* opts,
    ObbProgressCallback progress_cb,
    void* user_data,
    volatile int32_t* cancel_flag,
    ObbJobHandle** out_handle,
    wchar_t* err_buf,
    int32_t err_buf_len);

OBB_API int32_t __stdcall obb_job_get_solid_count(const ObbJobHandle* handle);
OBB_API int32_t __stdcall obb_job_get_result_count(const ObbJobHandle* handle);
OBB_API int32_t __stdcall obb_job_get_result(const ObbJobHandle* handle, int32_t idx, ObbResultRecord* out_rec);
OBB_API int32_t __stdcall obb_job_get_warning_count(const ObbJobHandle* handle);
OBB_API int32_t __stdcall obb_job_get_warning(const ObbJobHandle* handle, int32_t idx, wchar_t* buf, int32_t buf_len);
OBB_API int32_t __stdcall obb_job_export_csv(
    const ObbJobHandle* handle,
    const wchar_t* csv_path,
    wchar_t* err_buf,
    int32_t err_buf_len);
OBB_API void __stdcall obb_job_free(ObbJobHandle* handle);

#ifdef __cplusplus
}
#endif

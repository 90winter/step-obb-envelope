#pragma once

#include <array>
#include <cmath>
#include <vector>

namespace obb_math {

struct Vec2 {
    double x = 0.0;
    double y = 0.0;
};

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    double operator[](int i) const {
        return (i == 0) ? x : ((i == 1) ? y : z);
    }
    double& operator[](int i) {
        return (i == 0) ? x : ((i == 1) ? y : z);
    }
};

struct Mat3 {
    // Row-major: m[r][c]
    double m[3][3] = {
        {1.0, 0.0, 0.0},
        {0.0, 1.0, 0.0},
        {0.0, 0.0, 1.0}
    };

    static Mat3 identity() {
        return Mat3{};
    }

    Vec3 row(int r) const {
        return {m[r][0], m[r][1], m[r][2]};
    }

    void set_row(int r, const Vec3& v) {
        m[r][0] = v.x;
        m[r][1] = v.y;
        m[r][2] = v.z;
    }
};

inline Vec3 operator+(const Vec3& a, const Vec3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline Vec3 operator-(const Vec3& a, const Vec3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline Vec3 operator-(const Vec3& a) {
    return {-a.x, -a.y, -a.z};
}
inline Vec3 operator*(const Vec3& a, double s) {
    return {a.x * s, a.y * s, a.z * s};
}
inline Vec3 operator*(double s, const Vec3& a) {
    return {a.x * s, a.y * s, a.z * s};
}
inline Vec3 operator/(const Vec3& a, double s) {
    return {a.x / s, a.y / s, a.z / s};
}

inline double dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

inline double norm2(const Vec3& a) {
    return dot(a, a);
}

inline double norm(const Vec3& a) {
    return std::sqrt(norm2(a));
}

inline bool normalize(const Vec3& v, Vec3& out) {
    double n = norm(v);
    if (n < 1e-12 || !std::isfinite(n)) {
        return false;
    }
    out = v / n;
    return true;
}

inline Vec3 mul_vec(const Mat3& R, const Vec3& v) {
    return {
        R.m[0][0] * v.x + R.m[0][1] * v.y + R.m[0][2] * v.z,
        R.m[1][0] * v.x + R.m[1][1] * v.y + R.m[1][2] * v.z,
        R.m[2][0] * v.x + R.m[2][1] * v.y + R.m[2][2] * v.z
    };
}

inline Vec3 mul_transpose_vec(const Mat3& R, const Vec3& v) {
    return {
        R.m[0][0] * v.x + R.m[1][0] * v.y + R.m[2][0] * v.z,
        R.m[0][1] * v.x + R.m[1][1] * v.y + R.m[2][1] * v.z,
        R.m[0][2] * v.x + R.m[1][2] * v.y + R.m[2][2] * v.z
    };
}

inline Mat3 mul_mat(const Mat3& A, const Mat3& B) {
    Mat3 C;
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            C.m[r][c] = A.m[r][0] * B.m[0][c]
                      + A.m[r][1] * B.m[1][c]
                      + A.m[r][2] * B.m[2][c];
        }
    }
    return C;
}

inline double det(const Mat3& R) {
    return R.m[0][0] * (R.m[1][1] * R.m[2][2] - R.m[1][2] * R.m[2][1])
         - R.m[0][1] * (R.m[1][0] * R.m[2][2] - R.m[1][2] * R.m[2][0])
         + R.m[0][2] * (R.m[1][0] * R.m[2][1] - R.m[1][1] * R.m[2][0]);
}

void basis_from_z(const Vec3& uz_in, Vec3& e1, Vec3& e2, Vec3& uz);
Mat3 make_right_handed(const Mat3& axes_rows);
Mat3 euler_matrix(double rx, double ry, double rz);
std::vector<Vec3> dedup_directions(const std::vector<Vec3>& dirs, double cos_tol = 0.99995);

std::vector<Vec2> convex_hull_2d(const std::vector<Vec2>& pts_2d);
double min_rect_2d(const std::vector<Vec2>& hull_2d, Vec2& dir_u, Vec2& dir_v);

struct Hull3DResult {
    std::vector<Vec3> hull_pts;
    std::vector<Vec3> normals;
    std::vector<double> areas;
};

Hull3DResult convex_hull_3d(const std::vector<Vec3>& pts_in);

std::array<Vec3, 3> symmetric_eigen_3x3(const double A_in[3][3]);

double eval_projected_volume(const std::vector<Vec3>& pts, const Mat3& R);

std::pair<Mat3, double> refine_frame_3d(
    const std::vector<Vec3>& hull_pts,
    const Mat3& base_R,
    double best_vol);

} // namespace obb_math

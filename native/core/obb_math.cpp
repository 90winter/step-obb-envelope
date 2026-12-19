#include "obb_math.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <unordered_map>
#include <unordered_set>

namespace obb_math {

namespace {

struct EdgeKey {
    int a;
    int b;
    bool operator==(const EdgeKey& o) const { return a == o.a && b == o.b; }
};

struct EdgeKeyHash {
    size_t operator()(const EdgeKey& k) const {
        return (static_cast<size_t>(k.a) << 32) ^ static_cast<size_t>(k.b);
    }
};

struct RoundedPtKey {
    int64_t x;
    int64_t y;
    int64_t z;
    bool operator==(const RoundedPtKey& o) const {
        return x == o.x && y == o.y && z == o.z;
    }
};

struct RoundedPtKeyHash {
    size_t operator()(const RoundedPtKey& k) const {
        size_t h = static_cast<size_t>(k.x) * 73856093ULL;
        h ^= static_cast<size_t>(k.y) * 19349663ULL;
        h ^= static_cast<size_t>(k.z) * 83492791ULL;
        return h;
    }
};

static inline double cross2d(const Vec2& o, const Vec2& a, const Vec2& b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

struct HullFace {
    int a, b, c;
    Vec3 normal;
    double d;
    double area;
    std::vector<int> outside;
};

} // namespace

void basis_from_z(const Vec3& uz_in, Vec3& e1, Vec3& e2, Vec3& uz) {
    if (!normalize(uz_in, uz)) {
        e1 = {1.0, 0.0, 0.0};
        e2 = {0.0, 1.0, 0.0};
        uz = {0.0, 0.0, 1.0};
        return;
    }
    Vec3 ref = (std::fabs(uz.x) < 0.8) ? Vec3{1.0, 0.0, 0.0} : Vec3{0.0, 1.0, 0.0};
    normalize(cross(ref, uz), e1);
    normalize(cross(uz, e1), e2);
}

Mat3 make_right_handed(const Mat3& axes_rows) {
    Vec3 u;
    if (!normalize(axes_rows.row(0), u)) {
        return Mat3::identity();
    }
    Vec3 r1 = axes_rows.row(1);
    Vec3 v = r1 - u * dot(r1, u);
    Vec3 vn;
    if (!normalize(v, vn)) {
        Vec3 e1, e2, w;
        basis_from_z(u, e1, e2, w);
        Mat3 R;
        R.set_row(0, e1);
        R.set_row(1, e2);
        R.set_row(2, w);
        return R;
    }
    Vec3 w;
    normalize(cross(u, vn), w);
    Mat3 R;
    R.set_row(0, u);
    R.set_row(1, vn);
    R.set_row(2, w);
    if (det(R) < 0.0) {
        R.set_row(2, -w);
    }
    return R;
}

Mat3 euler_matrix(double rx, double ry, double rz) {
    double cx = std::cos(rx), sx = std::sin(rx);
    double cy = std::cos(ry), sy = std::sin(ry);
    double cz = std::cos(rz), sz = std::sin(rz);

    Mat3 Rx;
    Rx.m[0][0] = 1.0; Rx.m[0][1] = 0.0; Rx.m[0][2] = 0.0;
    Rx.m[1][0] = 0.0; Rx.m[1][1] = cx;  Rx.m[1][2] = -sx;
    Rx.m[2][0] = 0.0; Rx.m[2][1] = sx;  Rx.m[2][2] = cx;

    Mat3 Ry;
    Ry.m[0][0] = cy;  Ry.m[0][1] = 0.0; Ry.m[0][2] = sy;
    Ry.m[1][0] = 0.0; Ry.m[1][1] = 1.0; Ry.m[1][2] = 0.0;
    Ry.m[2][0] = -sy; Ry.m[2][1] = 0.0; Ry.m[2][2] = cy;

    Mat3 Rz;
    Rz.m[0][0] = cz;  Rz.m[0][1] = -sz; Rz.m[0][2] = 0.0;
    Rz.m[1][0] = sz;  Rz.m[1][1] = cz;  Rz.m[1][2] = 0.0;
    Rz.m[2][0] = 0.0; Rz.m[2][1] = 0.0; Rz.m[2][2] = 1.0;

    return mul_mat(mul_mat(Rz, Ry), Rx);
}

std::vector<Vec3> dedup_directions(const std::vector<Vec3>& dirs, double cos_tol) {
    std::vector<Vec3> kept;
    kept.reserve(dirs.size());
    for (const auto& raw : dirs) {
        Vec3 u;
        if (!normalize(raw, u)) {
            continue;
        }
        bool dup = false;
        for (const auto& k : kept) {
            if (std::fabs(dot(u, k)) > cos_tol) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            kept.push_back(u);
        }
    }
    if (kept.empty()) {
        kept.push_back({1.0, 0.0, 0.0});
        kept.push_back({0.0, 1.0, 0.0});
        kept.push_back({0.0, 0.0, 1.0});
    }
    return kept;
}

std::vector<Vec2> convex_hull_2d(const std::vector<Vec2>& pts_2d) {
    if (pts_2d.size() <= 2) {
        return pts_2d;
    }
    std::vector<Vec2> sorted = pts_2d;
    std::sort(sorted.begin(), sorted.end(), [](const Vec2& a, const Vec2& b) {
        if (a.x != b.x) return a.x < b.x;
        return a.y < b.y;
    });

    std::vector<Vec2> pts;
    pts.reserve(sorted.size());
    pts.push_back(sorted[0]);
    for (size_t i = 1; i < sorted.size(); ++i) {
        if (std::fabs(sorted[i].x - pts.back().x) > 1e-11 ||
            std::fabs(sorted[i].y - pts.back().y) > 1e-11) {
            pts.push_back(sorted[i]);
        }
    }
    if (pts.size() <= 2) {
        return pts;
    }

    std::vector<Vec2> lower;
    lower.reserve(pts.size());
    for (const auto& p : pts) {
        while (lower.size() >= 2 &&
               cross2d(lower[lower.size() - 2], lower[lower.size() - 1], p) <= 1e-12) {
            lower.pop_back();
        }
        lower.push_back(p);
    }

    std::vector<Vec2> upper;
    upper.reserve(pts.size());
    for (auto it = pts.rbegin(); it != pts.rend(); ++it) {
        while (upper.size() >= 2 &&
               cross2d(upper[upper.size() - 2], upper[upper.size() - 1], *it) <= 1e-12) {
            upper.pop_back();
        }
        upper.push_back(*it);
    }

    lower.pop_back();
    upper.pop_back();
    lower.insert(lower.end(), upper.begin(), upper.end());
    if (lower.empty()) {
        lower.push_back(pts[0]);
    }
    return lower;
}

double min_rect_2d(const std::vector<Vec2>& hull_2d, Vec2& dir_u, Vec2& dir_v) {
    const size_t m = hull_2d.size();
    dir_u = {1.0, 0.0};
    dir_v = {0.0, 1.0};
    if (m <= 1) {
        return 0.0;
    }
    if (m == 2) {
        double dx = hull_2d[1].x - hull_2d[0].x;
        double dy = hull_2d[1].y - hull_2d[0].y;
        double nrm = std::sqrt(dx * dx + dy * dy);
        if (nrm < 1e-12) {
            return 0.0;
        }
        dir_u = {dx / nrm, dy / nrm};
        dir_v = {-dir_u.y, dir_u.x};
        return 0.0;
    }

    double best_area = std::numeric_limits<double>::infinity();
    bool found = false;

    for (size_t i = 0; i < m; ++i) {
        const Vec2& p0 = hull_2d[i];
        const Vec2& p1 = hull_2d[(i + 1) % m];
        double ex = p1.x - p0.x;
        double ey = p1.y - p0.y;
        double len = std::sqrt(ex * ex + ey * ey);
        if (len <= 1e-12) {
            continue;
        }
        double ux = ex / len;
        double uy = ey / len;
        double vx = -uy;
        double vy = ux;

        double min_u = std::numeric_limits<double>::infinity();
        double max_u = -std::numeric_limits<double>::infinity();
        double min_v = std::numeric_limits<double>::infinity();
        double max_v = -std::numeric_limits<double>::infinity();
        for (size_t j = 0; j < m; ++j) {
            const Vec2& q = hull_2d[j];
            double pu = q.x * ux + q.y * uy;
            double pv = q.x * vx + q.y * vy;
            if (pu < min_u) min_u = pu;
            if (pu > max_u) max_u = pu;
            if (pv < min_v) min_v = pv;
            if (pv > max_v) max_v = pv;
        }
        double area = (max_u - min_u) * (max_v - min_v);
        if (area < best_area) {
            best_area = area;
            dir_u = {ux, uy};
            dir_v = {vx, vy};
            found = true;
        }
    }
    return found ? best_area : 0.0;
}

Hull3DResult convex_hull_3d(const std::vector<Vec3>& pts_in) {
    Hull3DResult res;
    if (pts_in.size() < 4) {
        res.hull_pts = pts_in;
        return res;
    }

    // Deduplicate points rounded to 7 decimals (matching Python np.round(pts, 7))
    std::vector<Vec3> pts;
    pts.reserve(pts_in.size());
    std::unordered_set<RoundedPtKey, RoundedPtKeyHash> seen;
    seen.reserve(pts_in.size() * 2);
    for (const auto& p : pts_in) {
        RoundedPtKey key{
            static_cast<int64_t>(std::llround(p.x * 1e7)),
            static_cast<int64_t>(std::llround(p.y * 1e7)),
            static_cast<int64_t>(std::llround(p.z * 1e7))
        };
        if (seen.insert(key).second) {
            pts.push_back(p);
        }
    }

    const int n_pts = static_cast<int>(pts.size());
    if (n_pts < 4) {
        res.hull_pts = pts;
        return res;
    }

    Vec3 bmin = pts[0], bmax = pts[0];
    int ext[6] = {0, 0, 0, 0, 0, 0};
    for (int i = 1; i < n_pts; ++i) {
        const auto& p = pts[i];
        if (p.x < bmin.x) { bmin.x = p.x; ext[0] = i; }
        if (p.x > bmax.x) { bmax.x = p.x; ext[1] = i; }
        if (p.y < bmin.y) { bmin.y = p.y; ext[2] = i; }
        if (p.y > bmax.y) { bmax.y = p.y; ext[3] = i; }
        if (p.z < bmin.z) { bmin.z = p.z; ext[4] = i; }
        if (p.z > bmax.z) { bmax.z = p.z; ext[5] = i; }
    }
    double scale = std::max(norm(bmax - bmin), 1.0);
    double eps = scale * 1e-9;

    std::vector<int> extrema;
    for (int idx : ext) {
        if (std::find(extrema.begin(), extrema.end(), idx) == extrema.end()) {
            extrema.push_back(idx);
        }
    }

    int p0 = extrema[0], p1 = extrema[0];
    double best_d2 = -1.0;
    for (size_t i = 0; i < extrema.size(); ++i) {
        for (size_t j = i + 1; j < extrema.size(); ++j) {
            double d2 = norm2(pts[extrema[j]] - pts[extrema[i]]);
            if (d2 > best_d2) {
                best_d2 = d2;
                p0 = extrema[i];
                p1 = extrema[j];
            }
        }
    }
    if (best_d2 <= eps * eps) {
        res.hull_pts = pts;
        return res;
    }

    Vec3 line_unit = (pts[p1] - pts[p0]) / std::sqrt(best_d2);
    int p2 = -1;
    double best_line_d = -1.0;
    for (int i = 0; i < n_pts; ++i) {
        Vec3 rel = pts[i] - pts[p0];
        Vec3 perp = rel - line_unit * dot(rel, line_unit);
        double d = norm(perp);
        if (d > best_line_d) {
            best_line_d = d;
            p2 = i;
        }
    }
    if (p2 < 0 || best_line_d <= eps) {
        res.hull_pts = pts;
        return res;
    }

    Vec3 tri_n_raw = cross(pts[p1] - pts[p0], pts[p2] - pts[p0]);
    double tri_n_len = norm(tri_n_raw);
    if (tri_n_len <= eps * eps) {
        res.hull_pts = pts;
        return res;
    }
    Vec3 tri_n = tri_n_raw / tri_n_len;
    int p3 = -1;
    double best_plane_d = -1.0;
    for (int i = 0; i < n_pts; ++i) {
        double d = std::fabs(dot(pts[i] - pts[p0], tri_n));
        if (d > best_plane_d) {
            best_plane_d = d;
            p3 = i;
        }
    }
    if (p3 < 0 || best_plane_d <= eps) {
        res.hull_pts = pts;
        return res;
    }

    Vec3 interior = (pts[p0] + pts[p1] + pts[p2] + pts[p3]) * 0.25;

    auto make_face = [&](int a, int b, int c, HullFace& out) -> bool {
        const Vec3& v0 = pts[a];
        const Vec3& v1 = pts[b];
        const Vec3& v2 = pts[c];
        Vec3 cr = cross(v1 - v0, v2 - v0);
        double area2 = norm(cr);
        if (area2 <= 1e-18) {
            return false;
        }
        Vec3 n = cr / area2;
        if (dot(v0 - interior, n) < 0.0) {
            std::swap(b, c);
            n = -n;
        }
        out.a = a;
        out.b = b;
        out.c = c;
        out.normal = n;
        out.d = dot(n, v0);
        out.area = 0.5 * area2;
        out.outside.clear();
        return true;
    };

    std::unordered_map<int, HullFace> faces;
    int next_fid = 0;
    const int init_tris[4][3] = {
        {p0, p1, p2},
        {p0, p1, p3},
        {p0, p2, p3},
        {p1, p2, p3}
    };
    std::vector<int> init_fids;
    for (const auto& t : init_tris) {
        HullFace f;
        if (make_face(t[0], t[1], t[2], f)) {
            faces.emplace(next_fid, std::move(f));
            init_fids.push_back(next_fid);
            ++next_fid;
        }
    }
    if (faces.size() < 4) {
        res.hull_pts = pts;
        return res;
    }

    auto assign_points = [&](const std::vector<int>& cand_idx, const std::vector<int>& target_fids) {
        if (cand_idx.empty() || target_fids.empty()) {
            return;
        }
        for (int pid : cand_idx) {
            const Vec3& p = pts[pid];
            double best_dist = eps;
            int best_fid = -1;
            for (int fid : target_fids) {
                const auto& f = faces[fid];
                double dist = dot(p, f.normal) - f.d;
                if (dist > best_dist) {
                    best_dist = dist;
                    best_fid = fid;
                }
            }
            if (best_fid >= 0) {
                faces[best_fid].outside.push_back(pid);
            }
        }
    };

    std::vector<int> rem_idx;
    rem_idx.reserve(n_pts - 4);
    for (int i = 0; i < n_pts; ++i) {
        if (i != p0 && i != p1 && i != p2 && i != p3) {
            rem_idx.push_back(i);
        }
    }
    assign_points(rem_idx, init_fids);

    for (int iter = 0; iter < 2500; ++iter) {
        int active_fid = -1;
        for (const auto& kv : faces) {
            if (!kv.second.outside.empty()) {
                active_fid = kv.first;
                break;
            }
        }
        if (active_fid < 0) {
            break;
        }

        const auto& active_face = faces[active_fid];
        int apex_pos = 0;
        double max_d = -std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < active_face.outside.size(); ++i) {
            double dist = dot(pts[active_face.outside[i]], active_face.normal) - active_face.d;
            if (dist > max_d) {
                max_d = dist;
                apex_pos = static_cast<int>(i);
            }
        }
        const int apex = active_face.outside[apex_pos];
        const Vec3 apex_pt = pts[apex];

        std::vector<int> vis_fids;
        bool has_active = false;
        for (const auto& kv : faces) {
            if (dot(kv.second.normal, apex_pt) - kv.second.d > eps * 0.5) {
                vis_fids.push_back(kv.first);
                if (kv.first == active_fid) has_active = true;
            }
        }
        if (!has_active) {
            vis_fids.push_back(active_fid);
        }

        std::unordered_set<EdgeKey, EdgeKeyHash> vis_edges;
        vis_edges.reserve(vis_fids.size() * 3);
        for (int fid : vis_fids) {
            const auto& f = faces[fid];
            vis_edges.insert({f.a, f.b});
            vis_edges.insert({f.b, f.c});
            vis_edges.insert({f.c, f.a});
        }

        std::vector<EdgeKey> horizon;
        for (const auto& e : vis_edges) {
            if (vis_edges.find({e.b, e.a}) == vis_edges.end()) {
                horizon.push_back(e);
            }
        }
        if (horizon.size() < 3) {
            auto& out_vec = faces[active_fid].outside;
            out_vec.erase(out_vec.begin() + apex_pos);
            continue;
        }

        std::vector<int> orphans;
        for (int fid : vis_fids) {
            const auto& out_vec = faces[fid].outside;
            orphans.insert(orphans.end(), out_vec.begin(), out_vec.end());
            faces.erase(fid);
        }

        std::vector<int> new_fids;
        new_fids.reserve(horizon.size());
        for (const auto& e : horizon) {
            HullFace f;
            if (make_face(e.a, e.b, apex, f)) {
                faces.emplace(next_fid, std::move(f));
                new_fids.push_back(next_fid);
                ++next_fid;
            }
        }

        if (!orphans.empty() && !new_fids.empty()) {
            std::sort(orphans.begin(), orphans.end());
            orphans.erase(std::unique(orphans.begin(), orphans.end()), orphans.end());
            orphans.erase(std::remove(orphans.begin(), orphans.end(), apex), orphans.end());
            assign_points(orphans, new_fids);
        }
    }

    if (faces.empty()) {
        res.hull_pts = pts;
        return res;
    }

    std::unordered_set<int> vert_set;
    res.normals.reserve(faces.size());
    res.areas.reserve(faces.size());
    bool hit_cap = false;
    for (const auto& kv : faces) {
        const auto& f = kv.second;
        vert_set.insert(f.a);
        vert_set.insert(f.b);
        vert_set.insert(f.c);
        if (!f.outside.empty()) {
            hit_cap = true;
            for (int pid : f.outside) {
                vert_set.insert(pid);
            }
        }
        res.normals.push_back(f.normal);
        res.areas.push_back(f.area);
    }
    (void)hit_cap;

    std::vector<int> sorted_verts(vert_set.begin(), vert_set.end());
    std::sort(sorted_verts.begin(), sorted_verts.end());
    res.hull_pts.reserve(sorted_verts.size());
    for (int idx : sorted_verts) {
        res.hull_pts.push_back(pts[idx]);
    }
    return res;
}

std::array<Vec3, 3> symmetric_eigen_3x3(const double A_in[3][3]) {
    double A[3][3];
    double V[3][3] = {
        {1.0, 0.0, 0.0},
        {0.0, 1.0, 0.0},
        {0.0, 0.0, 1.0}
    };
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            A[r][c] = A_in[r][c];
        }
    }

    // Cyclic Jacobi eigenvalue algorithm for 3x3 real symmetric matrix
    for (int sweep = 0; sweep < 50; ++sweep) {
        int p = 0, q = 1;
        double max_off = std::fabs(A[0][1]);
        if (std::fabs(A[0][2]) > max_off) { p = 0; q = 2; max_off = std::fabs(A[0][2]); }
        if (std::fabs(A[1][2]) > max_off) { p = 1; q = 2; max_off = std::fabs(A[1][2]); }
        if (max_off < 1e-15) {
            break;
        }
        double app = A[p][p];
        double aqq = A[q][q];
        double apq = A[p][q];
        double tau = (aqq - app) / (2.0 * apq);
        double t = (tau >= 0.0)
            ? (1.0 / (tau + std::sqrt(1.0 + tau * tau)))
            : (-1.0 / (-tau + std::sqrt(1.0 + tau * tau)));
        double c = 1.0 / std::sqrt(1.0 + t * t);
        double s = t * c;

        A[p][p] = app - t * apq;
        A[q][q] = aqq + t * apq;
        A[p][q] = 0.0;
        A[q][p] = 0.0;
        for (int r = 0; r < 3; ++r) {
            if (r != p && r != q) {
                double arp = A[r][p];
                double arq = A[r][q];
                A[r][p] = A[p][r] = c * arp - s * arq;
                A[r][q] = A[q][r] = s * arp + c * arq;
            }
        }
        for (int r = 0; r < 3; ++r) {
            double vrp = V[r][p];
            double vrq = V[r][q];
            V[r][p] = c * vrp - s * vrq;
            V[r][q] = s * vrp + c * vrq;
        }
    }

    return {
        Vec3{V[0][0], V[1][0], V[2][0]},
        Vec3{V[0][1], V[1][1], V[2][1]},
        Vec3{V[0][2], V[1][2], V[2][2]}
    };
}

double eval_projected_volume(const std::vector<Vec3>& pts, const Mat3& R) {
    if (pts.empty()) {
        return 0.0;
    }
    double min_x = std::numeric_limits<double>::infinity();
    double max_x = -std::numeric_limits<double>::infinity();
    double min_y = min_x, max_y = max_x;
    double min_z = min_x, max_z = max_x;
    for (const auto& p : pts) {
        double x = R.m[0][0] * p.x + R.m[0][1] * p.y + R.m[0][2] * p.z;
        double y = R.m[1][0] * p.x + R.m[1][1] * p.y + R.m[1][2] * p.z;
        double z = R.m[2][0] * p.x + R.m[2][1] * p.y + R.m[2][2] * p.z;
        if (x < min_x) min_x = x;
        if (x > max_x) max_x = x;
        if (y < min_y) min_y = y;
        if (y > max_y) max_y = y;
        if (z < min_z) min_z = z;
        if (z > max_z) max_z = z;
    }
    return (max_x - min_x) * (max_y - min_y) * (max_z - min_z);
}

std::pair<Mat3, double> refine_frame_3d(
    const std::vector<Vec3>& hull_pts,
    const Mat3& base_R,
    double best_vol) {
    auto eval_angles = [&](const Vec3& a) -> double {
        Mat3 R_cand = mul_mat(euler_matrix(a.x, a.y, a.z), base_R);
        return eval_projected_volume(hull_pts, R_cand);
    };

    Vec3 cur{0.0, 0.0, 0.0};
    double cur_val = best_vol;

    // Phase 1: Multi-scale coordinate pattern search
    const double steps[6] = {0.06, 0.02, 0.006, 0.002, 0.0005, 0.00015};
    for (double step : steps) {
        bool improved = true;
        int iters = 0;
        while (improved && iters < 6) {
            improved = false;
            ++iters;
            for (int ax = 0; ax < 3; ++ax) {
                for (int s = 0; s < 2; ++s) {
                    double sgn = (s == 0) ? -1.0 : 1.0;
                    Vec3 cand = cur;
                    cand[ax] += sgn * step;
                    double val = eval_angles(cand);
                    if (val < cur_val - 1e-9) {
                        cur = cand;
                        cur_val = val;
                        improved = true;
                    }
                }
            }
        }
    }

    // Phase 2: 3D Nelder-Mead simplex polish
    std::array<Vec3, 4> simplex;
    simplex[0] = cur;
    for (int ax = 0; ax < 3; ++ax) {
        Vec3 v = cur;
        v[ax] += 0.003;
        simplex[ax + 1] = v;
    }
    std::array<double, 4> vals;
    for (int i = 0; i < 4; ++i) {
        vals[i] = eval_angles(simplex[i]);
    }

    for (int iter = 0; iter < 70; ++iter) {
        std::array<int, 4> ord = {0, 1, 2, 3};
        std::sort(ord.begin(), ord.end(), [&](int i, int j) { return vals[i] < vals[j]; });
        std::array<Vec3, 4> ns;
        std::array<double, 4> nv;
        for (int i = 0; i < 4; ++i) {
            ns[i] = simplex[ord[i]];
            nv[i] = vals[ord[i]];
        }
        simplex = ns;
        vals = nv;

        if (vals[3] - vals[0] <= 1e-7 * std::max(1.0, vals[0])) {
            break;
        }
        Vec3 centroid = (simplex[0] + simplex[1] + simplex[2]) / 3.0;
        Vec3 xr = centroid + (centroid - simplex[3]);
        double vr = eval_angles(xr);
        if (vals[0] <= vr && vr < vals[2]) {
            simplex[3] = xr;
            vals[3] = vr;
        } else if (vr < vals[0]) {
            Vec3 xe = centroid + (xr - centroid) * 2.0;
            double ve = eval_angles(xe);
            if (ve < vr) {
                simplex[3] = xe;
                vals[3] = ve;
            } else {
                simplex[3] = xr;
                vals[3] = vr;
            }
        } else {
            Vec3 xc = centroid + (simplex[3] - centroid) * 0.5;
            double vc = eval_angles(xc);
            if (vc < vals[3]) {
                simplex[3] = xc;
                vals[3] = vc;
            } else {
                for (int i = 1; i < 4; ++i) {
                    simplex[i] = simplex[0] + (simplex[i] - simplex[0]) * 0.5;
                    vals[i] = eval_angles(simplex[i]);
                }
            }
        }
    }

    if (vals[0] < cur_val) {
        cur = simplex[0];
        cur_val = vals[0];
    }

    if (cur_val < best_vol) {
        Mat3 R_best = make_right_handed(mul_mat(euler_matrix(cur.x, cur.y, cur.z), base_R));
        return {R_best, cur_val};
    }
    return {base_R, best_vol};
}

} // namespace obb_math

#include "pose.h"
#include <algorithm>
#include <cmath>
#include <cstring>

static float dot3(V3 a, V3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static V3 cross3(V3 a, V3 b) {
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

Pose Pose::operator*(const Pose& b) const {
    Pose r;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            r.R[i * 3 + j] = R[i * 3] * b.R[j] + R[i * 3 + 1] * b.R[3 + j] + R[i * 3 + 2] * b.R[6 + j];
        }
    }
    r.t = rot(b.t) + t;
    return r;
}

Pose Pose::inverse() const {
    Pose r;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            r.R[i * 3 + j] = R[j * 3 + i];
        }
    }
    r.t = unrot(t) * -1;
    return r;
}

float Pose::angle() const {
    return std::acos(std::max(-1.f, std::min(1.f, (R[0] + R[4] + R[8] - 1) / 2))) * 57.29578f;
}

// Turn (about the up axis), then tilt, then roll.
void Pose::euler(float& y, float& p, float& r) const {
    p = std::asin(std::max(-1.f, std::min(1.f, -R[5])));
    y = std::atan2(R[2], R[8]);
    r = std::atan2(R[3], R[4]);
}

Pose Pose::fromEuler(float y, float p, float r) {
    float cy = std::cos(y), sy = std::sin(y), cp = std::cos(p), sp = std::sin(p), cr = std::cos(r),
          sr = std::sin(r);
    Pose q;
    float m[9] = { cy * cr + sy * sp * sr,  -cy * sr + sy * sp * cr, sy * cp, cp * sr, cp * cr, -sp,
                   -sy * cr + cy * sp * sr, sy * sr + cy * sp * cr,  cy * cp };
    memcpy(q.R, m, sizeof m);
    return q;
}

static Pose twist(V3 w, V3 t) { // small rotation vector + shift
    float a = std::sqrt(dot3(w, w));
    Pose p;
    p.t = t;
    if (a < 1e-9f) {
        return p;
    }
    V3 k = w * (1 / a);
    float c = std::cos(a), s = std::sin(a), C = 1 - c;
    float m[9] = { c + k.x * k.x * C,       k.x * k.y * C - k.z * s, k.x * k.z * C + k.y * s,
                   k.y * k.x * C + k.z * s, c + k.y * k.y * C,       k.y * k.z * C - k.x * s,
                   k.z * k.x * C - k.y * s, k.z * k.y * C + k.x * s, c + k.z * k.z * C };
    memcpy(p.R, m, sizeof m);
    return p;
}

static V3 rotvec(const Pose& p) {
    float c = std::max(-1.f, std::min(1.f, (p.R[0] + p.R[4] + p.R[8] - 1) / 2)), a = std::acos(c);
    V3 v{ p.R[7] - p.R[5], p.R[2] - p.R[6], p.R[3] - p.R[1] };
    float s = std::sqrt(dot3(v, v));
    return s < 1e-9f ? V3() : v * (a / s);
}

Pose Pose::mix(const Pose& a, const Pose& b, float f) {
    Pose d = a.inverse() * b;
    V3 w = rotvec(d);
    Pose r = a;
    r.t = V3();
    Pose s = r * twist(w * f, V3());
    s.t = a.t + (b.t - a.t) * f;
    return s;
}

void Inverse::build(const Calib& c) {
    px.assign(N * N * 2, -1);
    if (c.ray.size() < (size_t)DW * DH * 2) {
        return;
    }
    const float* r = c.ray.data();
    // Start from a plain lens fitted to the middle of the picture, then correct with the real table.
    int a = 212 * DW + 160, b = 212 * DW + 352, e = 110 * DW + 256, g = 314 * DW + 256;
    float fx = 192 / (r[b * 2] - r[a * 2]), fy = 204 / (r[g * 2 + 1] - r[e * 2 + 1]),
          cx = 160 - r[a * 2] * fx, cy = 110 - r[e * 2 + 1] * fy;
    if (!std::isfinite(fx) || !std::isfinite(fy)) {
        return;
    }
    for (int j = 0; j < N; j++) {
        for (int i = 0; i < N; i++) {
            float x = (i / (N - 1.f) * 2 - 1) * span, y = (j / (N - 1.f) * 2 - 1) * span, u = x * fx + cx,
                  v = y * fy + cy;
            for (int k = 0; k < 8; k++) {
                float uu = std::max(0.f, std::min(DW - 1.001f, u)),
                      vv = std::max(0.f, std::min(DH - 1.001f, v));
                int p = (int)uu, q = (int)vv;
                float s = uu - p, t = vv - q;
                const float* m = r + (q * DW + p) * 2;
                auto L = [&](int o) {
                    return (m[o] * (1 - s) + m[2 + o] * s) * (1 - t) +
                        (m[DW * 2 + o] * (1 - s) + m[DW * 2 + 2 + o] * s) * t;
                };
                float ex = x - L(0) - (u - uu) / fx, ey = y - L(1) - (v - vv) / fy;
                u += ex * fx;
                v += ey * fy;
            }
            px[(j * N + i) * 2] = u;
            px[(j * N + i) * 2 + 1] = v;
        }
    }
}

bool Inverse::at(float x, float y, float& u, float& v) const {
    float a = (x / span + 1) * .5f * (N - 1), b = (y / span + 1) * .5f * (N - 1);
    if (!(a >= 0 && b >= 0 && a < N - 1 && b < N - 1)) {
        return false;
    }
    int i = (int)a, j = (int)b;
    float s = a - i, t = b - j;
    const float* m = &px[(j * N + i) * 2];
    u = (m[0] * (1 - s) + m[2] * s) * (1 - t) + (m[N * 2] * (1 - s) + m[N * 2 + 2] * s) * t;
    v = (m[1] * (1 - s) + m[3] * s) * (1 - t) + (m[N * 2 + 1] * (1 - s) + m[N * 2 + 3] * s) * t;
    return u > -.5f && v > -.5f && u < DW - .5f && v < DH - .5f;
}

void Surface::fromDepth(const uint16_t* d, const Calib& c, float zmin, float zmax) {
    p.assign(W * H, V3());
    n.assign(W * H, V3());
    const int a = (int)(zmin * 1000), b = (int)(zmax * 1000);
    for (int j = 1; j < H - 1; j++) {
        for (int i = 1; i < W - 1; i++) { // average a 3 x 3 neighbourhood of the same surface
            int o = (j * 2) * DW + i * 2, z = d[o];
            if (z < a || z > b) {
                continue;
            }
            int s = 0, k = 0, lim = 12 + z / 100;
            for (int y = -1; y <= 1; y++) {
                for (int x = -1; x <= 1; x++) {
                    int q = d[o + y * DW + x];
                    if (q && std::abs(q - z) < lim) {
                        s += q;
                        k++;
                    }
                }
            }
            if (k < 5) {
                continue;
            }
            float m = s * .001f / k;
            p[j * W + i] = { c.ray[o * 2] * m, c.ray[o * 2 + 1] * m, m };
        }
    }
    for (int j = 2; j < H - 2; j++) {
        for (int i = 2; i < W - 2; i++) {
            int o = j * W + i;
            if (p[o].z <= 0) {
                continue;
            }
            V3 l = p[o - 2], r = p[o + 2], t = p[o - 2 * W], q = p[o + 2 * W];
            float g = .04f * p[o].z + .02f;
            if (l.z <= 0 || r.z <= 0 || t.z <= 0 || q.z <= 0 || std::fabs(l.z - r.z) > 2 * g ||
                std::fabs(t.z - q.z) > 2 * g) {
                continue;
            }
            V3 m = cross3(r - l, q - t);
            float e = std::sqrt(dot3(m, m));
            if (e < 1e-9f) {
                continue;
            }
            m = m * (1 / e);
            if (dot3(m, p[o]) > 0) {
                m = m * -1;
            }
            n[o] = m;
        }
    }
}

int Surface::count() const {
    int k = 0;
    for (auto& v : n) {
        k += v.x || v.y || v.z;
    }
    return k;
}

struct Sums {
    double A[21] = {}, b[6] = {};
    double err = 0;
    int in = 0, all = 0;
};

static bool solve(const Sums& s, double damp, V3& w, V3& t) {
    double M[6][7];
    int k = 0;
    for (int i = 0; i < 6; i++) {
        for (int j = i; j < 6; j++) {
            M[i][j] = M[j][i] = s.A[k++];
        }
    }
    for (int i = 0; i < 6; i++) {
        M[i][i] += damp;
        M[i][6] = s.b[i];
    }
    for (int i = 0; i < 6; i++) {
        int p = i;
        for (int r = i + 1; r < 6; r++) {
            if (std::fabs(M[r][i]) > std::fabs(M[p][i])) {
                p = r;
            }
        }
        if (std::fabs(M[p][i]) < 1e-12) {
            return false;
        }
        if (p != i) {
            for (int q = 0; q < 7; q++) {
                std::swap(M[i][q], M[p][q]);
            }
        }
        for (int r = 0; r < 6; r++) {
            if (r != i) {
                double f = M[r][i] / M[i][i];
                for (int q = i; q < 7; q++) {
                    M[r][q] -= f * M[i][q];
                }
            }
        }
    }
    double x[6];
    for (int i = 0; i < 6; i++) {
        x[i] = M[i][6] / M[i][i];
    }
    w = { (float)x[0], (float)x[1], (float)x[2] };
    t = { (float)x[3], (float)x[4], (float)x[5] };
    return std::isfinite(x[0] + x[1] + x[2] + x[3] + x[4] + x[5]);
}

IcpResult align(const Surface& cur, const Surface& ref, const Pose& refPose, const Inverse& inv, Pose& pose,
                float reach, const std::function<bool(V3)>* keep) {
    const Pose back = refPose.inverse();
    IcpResult res;
    const int W = Surface::W, H = Surface::H;
    static const int cores = std::max(1, std::min(6, (int)std::thread::hardware_concurrency() - 1));
    auto pass = [&](int step, float span_, Sums& out) {
        auto part = [&](int y0, int y1, Sums& s) {
            for (int j = y0; j < y1; j += step) {
                for (int i = (j / step & 1) * step / 2; i < W; i += step) {
                    int o = j * W + i;
                    V3 n = cur.n[o];
                    if (!n.x && !n.y && !n.z) {
                        continue;
                    }
                    V3 w = pose * cur.p[o];
                    if (keep && !(*keep)(w)) {
                        continue;
                    }
                    s.all++;
                    V3 q = back * w;
                    if (q.z < .1f) {
                        continue;
                    }
                    float u, v;
                    if (!inv.at(q.x / q.z, q.y / q.z, u, v)) {
                        continue;
                    }
                    int a = (int)(u * .5f + .25f), b = (int)(v * .5f + .25f);
                    if (a < 0 || b < 0 || a >= W || b >= H) {
                        continue;
                    }
                    int k = b * W + a;
                    V3 m = ref.n[k];
                    if (!m.x && !m.y && !m.z) {
                        continue;
                    }
                    V3 d = ref.p[k] - w;
                    if (dot3(d, d) > span_ * span_) {
                        continue;
                    }
                    if (dot3(pose.rot(n), m) < .75f) {
                        continue;
                    }
                    float e = dot3(m, d);
                    s.in++;
                    s.err += e * e;
                    float z = cur.p[o].z, h = .004f + .002f * z * z,
                          g = 1 / (h * h) * (std::fabs(e) < 2 * h ? 1.f : 2 * h / std::fabs(e));
                    V3 r = w - pose.t;
                    V3 x = cross3(r, m);
                    double J[6] = { x.x, x.y, x.z, m.x, m.y, m.z };
                    int c = 0;
                    for (int p = 0; p < 6; p++) {
                        for (int t = p; t < 6; t++) {
                            s.A[c++] += g * J[p] * J[t];
                        }
                        s.b[p] += g * J[p] * e;
                    }
                }
            }
        };
        int T = step == 1 ? cores : 1;
        if (T == 1) {
            part(0, H, out);
            return;
        }
        std::vector<Sums> s(T);
        std::vector<std::thread> th;
        int rows = (H + T - 1) / T;
        for (int k = 1; k < T; k++) {
            th.emplace_back([&, k] { part(k * rows, std::min(H, (k + 1) * rows), s[k]); });
        }
        part(0, rows, s[0]);
        for (auto& x : th) {
            x.join();
        }
        for (auto& x : s) {
            for (int i = 0; i < 21; i++) {
                out.A[i] += x.A[i];
            }
            for (int i = 0; i < 6; i++) {
                out.b[i] += x.b[i];
            }
            out.err += x.err;
            out.in += x.in;
            out.all += x.all;
        }
    };

    const struct {
        int step, n;
        float span_;
    } L[3] = { { 4, 8, 1 }, { 2, 6, .6f }, { 1, 4, .35f } };

    for (auto& l : L) {
        for (int k = 0; k < l.n; k++) {
            Sums s;
            pass(l.step, reach * l.span_, s);
            if (s.in < 60 / l.step + 20) {
                res.inliers = s.all ? (float)s.in / s.all : 0;
                return res;
            }
            V3 w, t;
            if (!solve(s, s.in * 1.0, w, t)) {
                return res; // the damping keeps directions still that the scene says nothing about, e.g.
                            // sliding along one flat wall
            }
            Pose d = twist(w, V3());
            V3 c = pose.t;
            Pose r;
            r = d;
            Pose q;
            for (int i = 0; i < 9; i++) {
                q.R[i] = pose.R[i];
            }
            q.t = V3();
            q = r * q;
            q.t = c + t;
            pose = q;
            res.inliers = (float)s.in / std::max(1, s.all);
            res.error = (float)std::sqrt(s.err / s.in);
            if (dot3(w, w) < 1e-9f && dot3(t, t) < 1e-9f) {
                break;
            }
        }
    }
    // tidy up rounding in the rotation
    {
        V3 a{ pose.R[0], pose.R[1], pose.R[2] }, b{ pose.R[3], pose.R[4], pose.R[5] };
        a = a * (1 / std::sqrt(dot3(a, a)));
        b = b - a * dot3(a, b);
        b = b * (1 / std::sqrt(dot3(b, b)));
        V3 c = cross3(a, b);
        float m[9] = { a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z };
        memcpy(pose.R, m, sizeof m);
    }
    res.ok = true;
    return res;
}

static void toWorld(Surface& s, const Pose& p) {
    for (size_t i = 0; i < s.p.size(); i++) {
        if (s.p[i].z > 0) {
            s.p[i] = p * s.p[i];
        }
        if (s.n[i].x || s.n[i].y || s.n[i].z) {
            s.n[i] = p.rot(s.n[i]);
        }
    }
}

bool MotionTracker::step(const uint16_t* d) {
    if (!calib_) {
        return false;
    }
    cur_.fromDepth(d, *calib_, .4f, 8);
    if (cur_.count() < 1500) {
        lost_++;
        return false;
    }
    if (keys_.empty()) {
        Key k;
        k.pose = last_;
        k.s = cur_;
        toWorld(k.s, last_);
        keys_.push_back(std::move(k));
        use_ = 0;
        return true;
    }
    // 25 cm counts like 10 degrees
    auto away = [&](int k, const Pose& p) {
        Pose r = keys_[k].pose.inverse() * p;
        return r.angle() + std::sqrt(dot3(r.t, r.t)) * 40;
    };
    Pose best;
    IcpResult rb;
    auto attempt = [&](int k, Pose p) {
        IcpResult r = align(cur_, keys_[k].s, keys_[k].pose, inv_, p, .22f);
        if (r.ok && r.inliers > rb.inliers + .02f) {
            rb = r;
            best = p;
            use_ = k;
        }
    };
    Pose guess = last_ * vel_;
    attempt(use_, guess);
    if (rb.inliers < .5f) {
        attempt(use_, last_);
    }
    if (rb.inliers < .35f || lost_ > 0) {
        for (int k = 0; k < (int)keys_.size(); k++) {
            attempt(k, lost_ > 3 ? keys_[k].pose : last_);
        }
    }
    if (rb.inliers < .22f) {
        lost_++;
        vel_ = Pose();
        return false;
    }
    Pose v = last_.inverse() * best;
    if (lost_ == 0 && (v.angle() > 25 || dot3(v.t, v.t) > .16f)) {
        lost_++;
        vel_ = Pose();
        return false;
    }
    lost_ = 0;
    vel_ = v;
    last_ = best;
    // Prefer the remembered view that is closest; remember a new one when all are distant.
    int near_ = use_;
    float dn = away(use_, last_);
    for (int k = 0; k < (int)keys_.size(); k++) {
        float a = away(k, last_);
        if (a + 3 < dn) {
            dn = a;
            near_ = k;
        }
    }
    if (near_ != use_) {
        use_ = near_;
    }
    if (dn > 14 && rb.inliers > .3f) {
        Key k;
        k.pose = last_;
        k.s = cur_;
        toWorld(k.s, last_);
        if (keys_.size() >= 40) {
            int f = 1;
            for (int i = 1; i < (int)keys_.size(); i++) {
                if (away(i, last_) > away(f, last_)) {
                    f = i;
                }
            }
            keys_[f] = std::move(k);
            use_ = f;
        } else {
            keys_.push_back(std::move(k));
            use_ = (int)keys_.size() - 1;
        }
    }
    return true;
}

void MotionJob::start(XefFile* f, const Calib& c) {
    stop();
    f_ = f;
    c_ = c;
    n_ = f->count();
    if (n_ < 1) {
        return;
    }
    p_.assign(n_, Pose());
    done_ = 0;
    stop_ = fin_ = false;
    on_ = true;
    th_ = std::thread([this] {
        MotionTracker t;
        t.setCalib(c_);
        std::vector<uint16_t> d(DW * DH);
        for (int i = 0; i < n_ && !stop_; i++) {
            FramePtr f = f_->load(i, 1u << kDepth);
            if (f && f->data[kDepth]) {
                memcpy(d.data(), f->data[kDepth], DW * DH * 2);
                t.step(d.data());
            }
            {
                std::lock_guard<std::mutex> l(mx_);
                p_[i] = t.pose();
            }
            done_ = i + 1;
        }
        fin_ = !stop_;
    });
}

void MotionJob::stop() {
    stop_ = true;
    if (th_.joinable()) {
        th_.join();
    }
    on_ = false;
}

bool MotionJob::frame(int i, Pose& p) {
    std::lock_guard<std::mutex> l(mx_);
    if (!on_ || i < 0 || i >= done_) {
        return false;
    }
    p = p_[i];
    if (i > 0 && i + 1 < done_) {
        p = Pose::mix(p, Pose::mix(p_[i - 1], p_[i + 1], .5f), .5f);
    }
    return true;
}

bool MotionJob::at(XefFile& f, double t, Pose& p) {
    int i = f.frameAt(t);
    if (i < 0) {
        return false;
    }
    double a = f.timeOf(i);
    int j = t < a ? i - 1 : i + 1;
    if (std::fabs(t - a) < 1e-4 || j < 0 || j >= n_) {
        return frame(i, p);
    }
    double b = f.timeOf(j);
    Pose x, y;
    if (!frame(i, x)) {
        return false;
    }
    if (!frame(j, y)) {
        p = x;
        return true;
    }
    p = Pose::mix(x, y, (float)std::min(1., std::fabs((t - a) / (b - a))));
    return true;
}

#include "pair.h"
#include <algorithm>
// head, neck base, shoulders, elbows, wrists, knees, ankles
static const int USE[] = { 3, 20, 4, 5, 6, 8, 9, 10, 13, 14, 17, 18 };

static int other(int j) {
    return j >= 4 && j <= 7  ? j + 4
        : j >= 8 && j <= 11  ? j - 4
        : j >= 12 && j <= 15 ? j + 4
        : j >= 16 && j <= 19 ? j - 4
                             : j;
}

bool BodyMatch::add(const BodyFrameRec& a, const BodyFrameRec& b) {
    auto one = [](const BodyFrameRec& f) {
        int k = -1;
        for (int i = 0; i < 6; i++) {
            if (f.body[i].tracked == 1) {
                if (k >= 0) {
                    return -2;
                }
                k = i;
            }
        }
        return k;
    };
    int i = one(a), j = one(b);
    if (i < 0 || j < 0) {
        return false;
    }
    Sample s{};
    int n = 0;
    for (int k = 0; k < 25; k++) {
        auto &p = a.body[i].pos[k], &q = b.body[j].pos[k];
        s.a[k] = { p.x, p.y, p.z };
        s.b[k] = { q.x, q.y, q.z };
        if (a.body[i].state[k] == 2) {
            s.ok |= 1u << k;
        }
    }
    uint32_t okb = 0;
    for (int k = 0; k < 25; k++) {
        if (b.body[j].state[k] == 2) {
            okb |= 1u << k;
        }
    }
    for (int k : USE) {
        n += (s.ok >> k & 1) && (okb >> k & 1);
    }
    if (n < 6) {
        return false;
    }
    s.ok &= 0x1FFFFFF;
    uint32_t both = 0;
    for (int k : USE) {
        if ((s.ok >> k & 1) && (okb >> k & 1) && (okb >> other(k) & 1)) {
            both |= 1u << k;
        }
    }
    s.ok = both;
    if (!both) {
        return false;
    }
    s.fa = a.floor;
    s.fb = b.floor;
    if (s_.size() < 2000) {
        s_.push_back(s);
    }
    return true;
}

// Best rigid fit of matched points (Horn's quaternion method).
Pose BodyMatch::fit(const std::vector<V3>& from, const std::vector<V3>& to) {
    V3 ca, cb;
    const float n = 1.f / from.size();
    for (size_t i = 0; i < from.size(); i++) {
        ca = ca + from[i] * n;
        cb = cb + to[i] * n;
    }
    double S[3][3] = {};
    for (size_t i = 0; i < from.size(); i++) {
        V3 p = from[i] - ca, q = to[i] - cb;
        double P[3] = { p.x, p.y, p.z }, Q[3] = { q.x, q.y, q.z };
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++) {
                S[r][c] += P[r] * Q[c];
            }
        }
    }
    double N[4][4] = { { S[0][0] + S[1][1] + S[2][2], S[1][2] - S[2][1], S[2][0] - S[0][2],
                         S[0][1] - S[1][0] },
                       { 0, S[0][0] - S[1][1] - S[2][2], S[0][1] + S[1][0], S[2][0] + S[0][2] },
                       { 0, 0, -S[0][0] + S[1][1] - S[2][2], S[1][2] + S[2][1] },
                       { 0, 0, 0, -S[0][0] - S[1][1] + S[2][2] } };
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < r; c++) {
            N[r][c] = N[c][r];
        }
    }
    double V[4][4] = { { 1 }, { 0, 1 }, { 0, 0, 1 }, { 0, 0, 0, 1 } };
    for (int it = 0; it < 40; it++) {
        for (int p = 0; p < 3; p++) {
            for (int q = p + 1; q < 4; q++) {
                if (std::fabs(N[p][q]) < 1e-15) {
                    continue;
                }
                double th = (N[q][q] - N[p][p]) / (2 * N[p][q]),
                       t = (th >= 0 ? 1 : -1) / (std::fabs(th) + std::sqrt(th * th + 1)),
                       c = 1 / std::sqrt(t * t + 1), s = t * c;
                for (int k = 0; k < 4; k++) {
                    double a = N[k][p], b = N[k][q];
                    N[k][p] = c * a - s * b;
                    N[k][q] = s * a + c * b;
                }
                for (int k = 0; k < 4; k++) {
                    double a = N[p][k], b = N[q][k];
                    N[p][k] = c * a - s * b;
                    N[q][k] = s * a + c * b;
                }
                for (int k = 0; k < 4; k++) {
                    double a = V[k][p], b = V[k][q];
                    V[k][p] = c * a - s * b;
                    V[k][q] = s * a + c * b;
                }
            }
        }
    }
    int m = 0;
    for (int i = 1; i < 4; i++) {
        if (N[i][i] > N[m][m]) {
            m = i;
        }
    }
    double w = V[0][m], x = V[1][m], y = V[2][m], z = V[3][m];
    Pose o;
    const double R[9] = { 1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w),
                          2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
                          2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y) };
    for (int i = 0; i < 9; i++) {
        o.R[i] = (float)R[i];
    }
    o.t = cb - o.rot(ca);
    return o;
}

bool BodyMatch::solve(Pose& out, float& err, bool& opposite) const {
    if (s_.size() < 10) {
        return false;
    }
    float best = 1e9f;
    for (int sw = 0; sw < 2;
         sw++) { // both trackers think the person faces them, so from behind left and right are swapped
        std::vector<V3> f, t;
        for (auto& s : s_) {
            for (int k : USE) {
                if (s.ok >> k & 1) {
                    t.push_back(s.a[k]);
                    f.push_back(s.b[sw ? other(k) : k]);
                }
            }
        }
        if (f.size() < 60) {
            continue;
        }
        Pose p = fit(f, t);
        float e = 0;
        for (int r = 0; r < 4; r++) {
            std::vector<float> d(f.size());
            for (size_t i = 0; i < f.size(); i++) {
                V3 q = p * f[i] - t[i];
                d[i] = std::sqrt(dot(q, q));
            }
            auto s = d;
            std::nth_element(s.begin(), s.begin() + s.size() / 2, s.end());
            e = s[s.size() / 2];
            float lim = std::max(.03f, e * 2.2f);
            std::vector<V3> f2, t2;
            for (size_t i = 0; i < f.size(); i++) {
                if (d[i] < lim) {
                    f2.push_back(f[i]);
                    t2.push_back(t[i]);
                }
            }
            if (f2.size() < 40) {
                break;
            }
            p = fit(f2, t2);
        }
        if (e < best) {
            best = e;
            out = p;
            opposite = sw;
        }
    }
    if (best > 1e8f) {
        return false;
    }
    err = best;
    // Both sensors also know the floor. It settles tilt and height better than joints can.
    V3 na, nb;
    float ha = 0, hb = 0;
    int n = 0;
    for (auto& s : s_) {
        if (s.fa.w > .1f && s.fb.w > .1f && s.fa.y > .5f && s.fb.y > .5f) {
            na = na + V3{ s.fa.x, s.fa.y, s.fa.z };
            nb = nb + V3{ s.fb.x, s.fb.y, s.fb.z };
            ha += s.fa.w;
            hb += s.fb.w;
            n++;
        }
    }
    // a point on b's floor must lie on a's floor
    if (n > 5) {
        na = norm(na);
        V3 g = out.rot(norm(nb)), ax = cross(g, na);
        float si = std::sqrt(dot(ax, ax)), c = dot(g, na);
        if (c > .97f) {
            V3 mid;
            int k = 0;
            for (auto& s : s_) {
                mid = mid + s.a[20];
                k++;
            }
            mid = mid * (1.f / k);
            Pose q;
            if (si > 1e-5f) {
                ax = ax * (1 / si);
                float C = 1 - c;
                const float R[9] = { c + ax.x * ax.x * C,         ax.x * ax.y * C - ax.z * si,
                                     ax.x * ax.z * C + ax.y * si, ax.y * ax.x * C + ax.z * si,
                                     c + ax.y * ax.y * C,         ax.y * ax.z * C - ax.x * si,
                                     ax.z * ax.x * C - ax.y * si, ax.z * ax.y * C + ax.x * si,
                                     c + ax.z * ax.z * C };
                for (int i = 0; i < 9; i++) {
                    q.R[i] = R[i];
                }
            }
            q.t = mid - q.rot(mid);
            Pose o = q * out;
            float lift = (hb / n - dot(na, o.t)) - ha / n;
            if (std::fabs(lift) < .12f) {
                o.t = o.t + na * lift;
                out = o;
            }
        }
    }
    return true;
}

#include "track.h"
#include <algorithm>
#include <cstring>
#include <future>
#include <deque>
static const float F = 365.5f;

static V3 lift(const Calib& c, float u, float v, float z) {
    int x = std::max(0, std::min(DW - 1, (int)std::lround(u))),
        y = std::max(0, std::min(DH - 1, (int)std::lround(v))), i = y * DW + x;
    return { c.ray[i * 2] * z, c.ray[i * 2 + 1] * z, z };
}

bool PatchTracker::sample(const uint16_t* d, const uint16_t* ir, float u, float v, float z, Patch& p) const {
    float s = F * r_ / z / (G / 2);
    int n = 0;
    double m = 0, q = 0;
    for (int j = 0; j < G; j++) {
        for (int i = 0; i < G; i++) {
            int k = j * G + i, x = (int)std::lround(u + (i - G / 2) * s),
                y = (int)std::lround(v + (j - G / 2) * s);
            p.ok[k] = false;
            p.ir[k] = 0;
            p.dz[k] = 1.5f;
            if (x < 0 || y < 0 || x >= DW || y >= DH) {
                continue;
            }
            uint16_t dd = d[y * DW + x];
            if (!dd) {
                continue;
            }
            float e = (dd * .001f - z) / r_;
            p.dz[k] = std::max(-1.5f, std::min(1.5f, e));
            if (std::fabs(e) > 1.5f) {
                continue;
            }
            p.ok[k] = true;
            if (ir) {
                p.ir[k] = std::log(1.f + ir[y * DW + x]);
                m += p.ir[k];
                q += p.ir[k] * p.ir[k];
            }
            n++;
        }
    }
    if (n < N / 6) {
        return false;
    }
    if (ir) {
        m /= n;
        float sd = (float)std::sqrt(std::max(1e-4, q / n - m * m));
        for (int k = 0; k < N; k++) {
            p.ir[k] = p.ok[k] ? (p.ir[k] - (float)m) / sd : 0;
        }
    }
    return true;
}

float PatchTracker::compare(const Patch& a, const Patch& b) const {
    float ic = 0, ia = 0, ib = 0, e = 0;
    int n = 0;
    for (int k = 0; k < N; k++) {
        if (a.ok[k] && b.ok[k]) {
            ic += a.ir[k] * b.ir[k];
            ia += a.ir[k] * a.ir[k];
            ib += b.ir[k] * b.ir[k];
            n++;
        }
        e += std::min(1.f, std::fabs(a.dz[k] - b.dz[k]));
    }
    float shape = 1 - 1.6f * e / N;
    if (!useIr_ || n < N / 6) {
        return shape;
    }
    return .5f * shape + .5f * ic / std::sqrt(std::max(1e-6f, ia * ib));
}

bool PatchTracker::start(const uint16_t* d, const uint16_t* ir, const Calib& c, V3 p, float r) {
    r_ = r;
    z_ = std::max(.3f, p.z);
    float best = 1e9f;
    for (int i = 0; i < DW * DH; i++) {
        float ex = c.ray[i * 2] - p.x / z_, ey = c.ray[i * 2 + 1] - p.y / z_, e = ex * ex + ey * ey;
        if (e < best) {
            best = e;
            u_ = (float)(i % DW);
            v_ = (float)(i / DW);
        }
    }
    du_ = dv_ = 0;
    miss_ = 0;
    score_ = 1;
    pos_ = p;
    useIr_ = false;
    if (ir) {
        double m = 0, q = 0;
        int n = 0;
        float s = F * r / z_;
        for (int y = std::max(0, (int)(v_ - s)); y < std::min(DH, (int)(v_ + s)); y++) {
            for (int x = std::max(0, (int)(u_ - s)); x < std::min(DW, (int)(u_ + s)); x++) {
                double l = std::log(1. + ir[y * DW + x]);
                m += l;
                q += l * l;
                n++;
            }
        }
        useIr_ = n > 20 && q / n - m / n * m / n > .002;
    }
    if (!sample(d, useIr_ ? ir : nullptr, u_, v_, z_, ref_)) {
        return false;
    }
    cur_ = ref_;
    return true;
}

bool PatchTracker::step(const uint16_t* d, const uint16_t* ir, const Calib& c) {
    if (!useIr_) {
        ir = nullptr;
    }
    float pu = u_ + du_ * .8f, pv = v_ + dv_ * .8f, px = F / z_;
    float R = std::max(5.f, std::min(90.f, px * .07f + 1.2f * std::hypot(du_, dv_) + miss_ * 5.f)),
          st = std::max(1.f, std::round(R / 7)), bu = pu, bv = pv, bz = z_, bs = -9;
    Patch p, bp = cur_;
    auto test = [&](float u, float v) {
        float z = z_;
        for (int it = 0; it < 2; it++) {
            if (!sample(d, ir, u, v, z, p)) {
                return;
            }
            if (it) {
                break;
            }
            float a[N];
            int n = 0;
            for (int k = 0; k < N; k++) {
                if (p.ok[k] && cur_.ok[k]) {
                    a[n++] = p.dz[k] - cur_.dz[k];
                }
            }
            if (n < N / 6) {
                return;
            }
            std::nth_element(a, a + n / 2, a + n);
            if (std::fabs(a[n / 2]) < .02f) {
                break;
            }
            z += std::max(-.15f, std::min(.15f, a[n / 2] * r_));
        }
        float s = std::max(compare(p, cur_), compare(p, ref_) * .98f) -
            .06f * std::hypot(u - pu, v - pv) / R - .15f * std::fabs(z - z_);
        if (s > bs) {
            bs = s;
            bu = u;
            bv = v;
            bz = z;
            bp = p;
        }
    };
    for (float y = -R; y <= R; y += st) {
        for (float x = -R; x <= R; x += st) {
            if (x * x + y * y <= R * R + 1) {
                test(pu + x, pv + y);
            }
        }
    }
    for (st *= .5f; st >= .5f; st *= .5f) {
        float cu = bu, cv = bv;
        for (int y = -1; y <= 1; y++) {
            for (int x = -1; x <= 1; x++) {
                if (x || y) {
                    test(cu + x * st, cv + y * st);
                }
            }
        }
    }
    score_ = bs;
    if (bs < .45f) {
        miss_ = std::min(miss_ + 1, 15);
        du_ *= .7f;
        dv_ *= .7f;
        return false;
    }
    miss_ = 0;
    du_ = .5f * du_ + .5f * (bu - u_);
    dv_ = .5f * dv_ + .5f * (bv - v_);
    u_ = bu;
    v_ = bv;
    z_ = bz;
    pos_ = lift(c, u_, v_, z_);
    if (bs > .6f) {
        for (int k = 0; k < N; k++) {
            float a = .08f;
            if (bp.ok[k] && cur_.ok[k]) {
                cur_.ir[k] += (bp.ir[k] - cur_.ir[k]) * a;
                cur_.dz[k] += (bp.dz[k] - cur_.dz[k]) * a;
            } else if (bp.ok[k]) {
                cur_.ok[k] = true;
                cur_.ir[k] = bp.ir[k];
                cur_.dz[k] = bp.dz[k];
            }
        }
    }
    return true;
}

int nearestBody(const BodyFrameRec& b, V3 p) {
    int best = -1;
    float bd = 1e9f;
    for (int i = 0; i < 6; i++) {
        if (b.body[i].tracked && b.body[i].state[3]) {
            V3 h{ b.body[i].pos[3].x, b.body[i].pos[3].y, b.body[i].pos[3].z };
            V3 e = h - p;
            float d = dot(e, e);
            if (d < bd) {
                bd = d;
                best = i;
            }
        }
    }
    return best;
}

void TrackJob::start(XefFile* f, const Calib& c, int i, V3 p, float r, bool head) {
    stop();
    f_ = f;
    c_ = c;
    i0_ = i;
    p0_ = p;
    r_ = r;
    head_ = head;
    n_ = f->count();
    pos_.assign(n_, p);
    st_.assign(n_, 0);
    time_.resize(n_);
    for (int k = 0; k < n_; k++) {
        time_[k] = f->timeOf(k);
    }
    done_ = 0;
    fin_ = false;
    stop_ = false;
    on_ = n_ > 0;
    if (on_) {
        th_ = std::thread([this] { run(); });
    }
}

void TrackJob::stop() {
    stop_ = true;
    if (th_.joinable()) {
        th_.join();
    }
    on_ = false;
}

void TrackJob::run() {
    unsigned k = head_ ? 1u << kDepth | 1u << kSkel : 1u << kDepth | 1u << kIR;
    std::vector<uint16_t> tmp(DW * DH);
    auto depth = [&](const FramePtr& f) {
        const uint8_t* p = f->data[kDepth];
        if (p && ((uintptr_t)p & 1)) {
            memcpy(tmp.data(), p, DW * DH * 2);
            return (const uint16_t*)tmp.data();
        }
        return (const uint16_t*)p;
    };
    std::vector<uint16_t> ti(DW * DH);
    auto infra = [&](const FramePtr& f) {
        const uint8_t* p = f->data[kIR];
        if (p && ((uintptr_t)p & 1)) {
            memcpy(ti.data(), p, DW * DH * 2);
            return (const uint16_t*)ti.data();
        }
        return (const uint16_t*)p;
    };
    PatchTracker t0;
    {
        FramePtr f = f_->load(i0_, k);
        if (!f || !f->data[kDepth]) {
            fin_ = true;
            return;
        }
        if (!head_ && !t0.start(depth(f), infra(f), c_, p0_, r_)) {
            fin_ = true;
            return;
        }
    }
    for (int dir : { 1, -1 }) {
        PatchTracker tr = t0;
        V3 last = p0_;
        std::deque<std::future<FramePtr>> ahead;
        int next = dir > 0 ? i0_ : i0_ - 1, cur = next;
        auto ok = [&](int i) {
            return i >= 0 && i < n_;
        };
        while (ok(cur) && !stop_) {
            while (ahead.size() < 8 && ok(next)) {
                int i = next;
                ahead.push_back(std::async(std::launch::async, [this, i, k] { return f_->load(i, k); }));
                next += dir;
            }
            FramePtr f = ahead.front().get();
            ahead.pop_front();
            bool found = false;
            if (f && head_) {
                if (f->data[kSkel]) {
                    BodyFrameRec b;
                    memcpy(&b, f->data[kSkel], sizeof b);
                    int j = nearestBody(b, last);
                    if (j >= 0) {
                        V3 h{ b.body[j].pos[3].x, b.body[j].pos[3].y, b.body[j].pos[3].z }, e = h - last;
                        if (dot(e, e) < .5f || cur == i0_) {
                            last = h;
                            found = true;
                        }
                    }
                }
            } else if (f && f->data[kDepth]) {
                found = cur == i0_ || tr.step(depth(f), infra(f), c_);
                last = tr.pos();
            }
            {
                std::lock_guard<std::mutex> l(mx_);
                pos_[cur] = last;
                st_[cur] = found ? 2 : 1;
            }
            done_++;
            cur += dir;
        }
        for (auto& a : ahead) {
            a.wait();
        }
    }
    fin_ = true;
}

bool TrackJob::sureAt(int i) {
    std::lock_guard<std::mutex> l(mx_);
    return i >= 0 && i < (int)st_.size() && st_[i] == 2;
}

bool TrackJob::at(XefFile& f, double t, float s, V3& out, const std::function<V3(int, V3)>* turn) {
    if (!on_) {
        return false;
    }
    int i = f.frameAt(t);
    std::lock_guard<std::mutex> l(mx_);
    if (i < 0 || i >= n_) {
        return false;
    }
    if (!st_[i]) {
        int a = i;
        while (a > 0 && !st_[a]) {
            a--;
        }
        int b = i;
        while (b < n_ - 1 && !st_[b]) {
            b++;
        }
        i = st_[a] ? a : b;
        if (!st_[i]) {
            return false;
        }
        t = time_[i];
    }
    float sg = std::max(.02f, s * .5f);
    V3 sum;
    float w = 0;
    auto add = [&](int k) {
        float e = (float)(time_[k] - t) / sg;
        if (std::fabs(e) > 3) {
            return false;
        }
        if (st_[k]) {
            float g = std::exp(-.5f * e * e) * (st_[k] == 2 ? 1 : .15f);
            sum = sum + (turn ? (*turn)(k, pos_[k]) : pos_[k]) * g;
            w += g;
        }
        return true;
    };
    for (int k = i; k < n_ && add(k); k++) {
    }
    for (int k = i - 1; k >= 0 && add(k); k--) {
    }
    if (w <= 0) {
        out = turn ? (*turn)(i, pos_[i]) : pos_[i];
        return true;
    }
    out = sum * (1 / w);
    return true;
}

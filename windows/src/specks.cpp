// Two passes, both working on the depth picture, where neighbours in space are also neighbours in the
// picture:
//   1. a point with too few neighbours at its own depth is a stray (the idea of Open3D's radius filter)
//   2. the points that are left are joined into groups, and groups that are too small are dropped
#include "specks.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

static constexpr int kMinNeighbours = 4;   // of the 24 around a point: a steep floor still has a full row
static constexpr int kMinGroup = 12;       // far away, a few points already cover several centimetres
static constexpr float kFocalLength = 365; // of the depth camera, in pixels

// How far apart in depth two neighbours of one surface may be, in millimetres. Far depths are shakier.
static int depthStep(int z, bool coarse) {
    return 10 + (int)((int64_t)z * z / (coarse ? 200000 : 400000));
}

const uint8_t* SpeckFilter::apply(const uint8_t* src, float size, bool coarse) {
    if (!src) {
        return src;
    }
    out_.resize(DW * DH);
    near_.assign(DW * DH, 0);
    memcpy(out_.data(), src, DW * DH * 2);
    uint16_t* d = out_.data();

    // 1. Count neighbours. Each pair is looked at once and counts for both points.
    std::vector<int>& steps = count_;
    steps.resize(65536 / 16);
    for (int i = 0; i < (int)steps.size(); i++) {
        steps[i] = depthStep(i * 16, coarse);
    }
    for (int dy = 0; dy <= 2; dy++) {
        for (int dx = dy ? -2 : 1; dx <= 2; dx++) {
            const int other = dy * DW + dx;
            for (int y = 0; y < DH - dy; y++) {
                const int from = y * DW + std::max(0, -dx), to = y * DW + DW - std::max(0, dx);
                for (int i = from; i < to; i++) {
                    const int a = d[i], b = d[i + other];
                    const int together = (a != 0) & (b != 0) & (std::abs(a - b) <= 2 * steps[a >> 4]);
                    near_[i] += together;
                    near_[i + other] += together;
                }
            }
        }
    }
    for (int i = 0; i < DW * DH; i++) {
        if (near_[i] < kMinNeighbours) {
            d[i] = 0;
        }
    }

    // 2. Join touching points at nearly the same depth into groups. Every point refers to an earlier one of
    // its group, and the first one stands for the whole group.
    group_.resize(DW * DH);
    auto first = [&](int i) {
        while (group_[i] != i) {
            i = group_[i] = group_[group_[i]];
        }
        return i;
    };
    for (int y = 0; y < DH; y++) {
        for (int x = 0; x < DW; x++) {
            const int i = y * DW + x, z = d[i];
            group_[i] = i;
            if (!z) {
                continue;
            }
            const int step = steps[z >> 4];
            auto join = [&](int j) {
                if (d[j] && std::abs(d[j] - z) <= step) {
                    int a = first(i), b = first(j);
                    group_[std::max(a, b)] = std::min(a, b);
                }
            };
            if (x) {
                join(i - 1);
            }
            if (y) {
                join(i - DW);
                if (x) {
                    join(i - DW - 1);
                }
                if (x < DW - 1) {
                    join(i - DW + 1);
                }
            }
        }
    }
    count_.assign(DW * DH, 0);
    for (int i = 0; i < DW * DH; i++) {
        if (d[i]) {
            count_[group_[i] = first(i)]++;
        }
    }
    for (int i = 0; i < DW * DH; i++) {
        if (d[i]) {
            // the group's first point says how far away it is, so how many points the size comes to
            uint16_t z;
            memcpy(&z, src + group_[i] * 2, 2);
            const float across = size * 10 * kFocalLength / z;
            if (count_[group_[i]] < std::max((float)kMinGroup, across * across * .785f)) {
                d[i] = 0;
            }
        }
    }
    return (const uint8_t*)d;
}

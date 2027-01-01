#include "room.h"
#include <algorithm>
#include <cstring>
static const char MAGIC[8] = { 'K', 'R', 'O', 'O', 'M', '1', 0, 0 };

void Room::add(const uint8_t* d, const uint8_t* who) {
    if (n_ >= MAX || !d) {
        return;
    }
    smp_.resize((size_t)(n_ + 1) * DW * DH);
    uint16_t* o = &smp_[(size_t)n_ * DW * DH];
    memcpy(o, d, DW * DH * 2);
    n_++;
    if (who) {
        for (int y = 0; y < DH; y++) {
            for (int x = 0; x < DW; x++) {
                if (who[y * DW + x] != 255) {
                    for (int k = std::max(0, x - 4); k <= std::min(DW - 1, x + 4); k++) {
                        o[y * DW + k] = 0;
                    }
                }
            }
        }
    }
}

bool Room::finish(bool people) {
    if (n_ < 3) {
        return false;
    }
    std::vector<uint16_t> b(DW * DH, 0);
    uint16_t s[MAX];
    for (int i = 0; i < DW * DH; i++) {
        int k = 0;
        for (int j = 0; j < n_; j++) {
            if (uint16_t v = smp_[(size_t)j * DW * DH + i]) {
                s[k++] = v;
            }
        }
        if (k < std::max(2, n_ / 10)) {
            continue;
        }
        int q = people ? (k - 1) * 95 / 100 : (k - 1) / 10;
        std::nth_element(s, s + q, s + k);
        b[i] = s[q];
    }
    // The nearest neighbour counts too, so the shaky outlines of furniture do not come back as specks.
    bg_ = b;
    for (int y = 1; y < DH - 1; y++) {
        for (int x = 1; x < DW - 1; x++) {
            uint16_t m = b[y * DW + x];
            if (!m) {
                continue;
            }
            for (int o : { -DW - 1, -DW, -DW + 1, -1, 1, DW - 1, DW, DW + 1 }) {
                if (uint16_t v = b[y * DW + x + o]) {
                    m = std::min(m, v);
                }
            }
            bg_[y * DW + x] = m;
        }
    }
    smp_.clear();
    smp_.shrink_to_fit();
    n_ = 0;
    return true;
}

const uint8_t* Room::apply(const uint8_t* src, bool coarse) {
    if (!on || !have() || !src) {
        return src;
    }
    out_.resize(DW * DH);
    tmp_.resize(DW * DH);
    memcpy(out_.data(), src, DW * DH * 2);
    const int m = (int)(margin * 10);
    // far depths are shakier
    for (int i = 0; i < DW * DH; i++) {
        int z = out_[i], b = bg_[i];
        bool k = z && (!b || z < b - m - (int)((int64_t)z * z / (coarse ? 250000 : 700000)));
        tmp_[i] = k;
        if (!k) {
            out_[i] = 0;
        }
    }
    if (clean > 0) { // a real thing has neighbours: count them in 5 x 5 pixels
        const int need = clean == 1 ? 5 : clean == 2 ? 9 : 13;
        std::vector<uint8_t> r(DW * DH, 0);
        for (int y = 0; y < DH; y++) {
            for (int x = 2; x < DW - 2; x++) {
                const uint8_t* p = &tmp_[y * DW + x];
                r[y * DW + x] = p[-2] + p[-1] + p[0] + p[1] + p[2];
            }
        }
        for (int y = 0; y < DH; y++) {
            for (int x = 0; x < DW; x++) {
                int i = y * DW + x;
                if (!out_[i]) {
                    continue;
                }
                int c = 0;
                for (int k = -2; k <= 2; k++) {
                    if (y + k >= 0 && y + k < DH) {
                        c += r[i + k * DW];
                    }
                }
                if (c < need) {
                    out_[i] = 0;
                }
            }
        }
    }
    return (const uint8_t*)out_.data();
}

bool Room::save(const std::string& p) const {
    if (!have()) {
        return false;
    }
    std::vector<uint8_t> b(8 + DW * DH * 2);
    memcpy(b.data(), MAGIC, 8);
    memcpy(b.data() + 8, bg_.data(), DW * DH * 2);
    return plat::writeFile(p, b.data(), b.size());
}

bool Room::load(const std::string& p) {
    std::vector<uint8_t> b;
    if (!plat::exists(p) || !plat::readFile(p, b) || b.size() < 8 + DW * DH * 2 ||
        memcmp(b.data(), MAGIC, 8)) {
        return false;
    }
    bg_.resize(DW * DH);
    memcpy(bg_.data(), b.data() + 8, DW * DH * 2);
    return true;
}

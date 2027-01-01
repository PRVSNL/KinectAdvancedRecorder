#include "xef.h"
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <zlib.h>
using plat::kAlign;

// Buffers are recycled: page-faulting in 4 MB per color frame is slower than the NVMe read itself.
static std::mutex poolMx;
static std::vector<uint8_t*> pool_[kKinds];

static size_t cap(int k) {
    return (kFrameBytes[k] + 2 * kAlign + kAlign - 1) & ~(kAlign - 1);
}

uint8_t* Frame::alloc(Kind k) {
    if (mem[k]) {
        return mem[k];
    }
    {
        std::lock_guard<std::mutex> l(poolMx);
        if (!pool_[k].empty()) {
            mem[k] = pool_[k].back();
            pool_[k].pop_back();
        }
    }
    if (!mem[k]) {
        mem[k] = (uint8_t*)plat::alignedAlloc(cap(k));
    }
    if (!mem[k]) {
        throw std::bad_alloc();
    }
    data[k] = mem[k];
    return mem[k];
}

Frame::~Frame() {
    std::lock_guard<std::mutex> l(poolMx);
    for (int k = 0; k < kKinds; k++) {
        if (mem[k]) {
            if (pool_[k].size() < 24) {
                pool_[k].push_back(mem[k]);
            } else {
                plat::alignedFree(mem[k]);
            }
        }
    }
}

// Stream type GUIDs in on-disk (little-endian) byte order.
static const uint8_t G_DEPTH[16] = { 0xd6, 0x14, 0x39, 0x0a, 0x16, 0x3b, 0xe1, 0x11,
                                     0xaa, 0xc3, 0x00, 0x1e, 0x4f, 0xd5, 0x8c, 0x0f };
static const uint8_t G_IR[16] = { 0xd7, 0x14, 0x39, 0x0a, 0x16, 0x3b, 0xe1, 0x11,
                                  0xaa, 0xc3, 0x00, 0x1e, 0x4f, 0xd5, 0x8c, 0x0f };
static const uint8_t G_CCOL[16] = { 0xdc, 0x14, 0x39, 0x0a, 0x16, 0x3b, 0xe1, 0x11,
                                    0xaa, 0xc3, 0x00, 0x1e, 0x4f, 0xd5, 0x8c, 0x0f };
static const uint8_t G_RAWIR[16] = { 0xe2, 0x14, 0x39, 0x0a, 0x16, 0x3b, 0xe1, 0x11,
                                     0xaa, 0xc3, 0x00, 0x1e, 0x4f, 0xd5, 0x8c, 0x0f };
static const uint8_t G_COLOR[16] = { 0x7d, 0xd6, 0xa0, 0x2b, 0x11, 0xbe, 0x34, 0x45,
                                     0x94, 0x44, 0x3f, 0xb2, 0x1a, 0xe0, 0xf0, 0x8b };
static const uint8_t G_SKEL[16] = { 0x79, 0x51, 0xc4, 0xa0, 0x68, 0x51, 0x75, 0x48,
                                    0xa7, 0x5c, 0xf8, 0xf1, 0x76, 0x0f, 0x63, 0x7c };
static const uint8_t G_CAL[16] = { 0x9c, 0xca, 0x78, 0x8f, 0xc0, 0xc1, 0x73, 0x46,
                                   0x8e, 0x51, 0x36, 0x48, 0x4f, 0x7e, 0x74, 0x92 };
static const uint8_t G_OURCAL[16] = { 0x31, 0x7c, 0x52, 0xe4, 0x9a, 0x06, 0x4d, 0x4b,
                                      0x8f, 0x21, 0x5d, 0xc3, 0x70, 0x1e, 0xa8, 0x66 };
static const uint8_t G_BODY[16] = { 0xac, 0xff, 0x82, 0xdf, 0x33, 0xb5, 0x38, 0x44,
                                    0x95, 0x4a, 0x68, 0x6a, 0x1e, 0x20, 0xf4, 0xaa };

bool XefFile::open(const std::string& path, std::string& err) {
    close();
    if (!idx_.open(path, false)) {
        err = "Could not open the file.";
        return false;
    }
    size_ = idx_.size();
    uint8_t h[24];
    if (idx_.readAt(0, h, 24) != 24 || memcmp(h, "EVENTS1", 7)) {
        err = "This is not a Kinect Studio .xef recording.";
        idx_.close();
        return false;
    }
    if (!raw_.open(path, true)) {
        raw_.open(path, false);
    }
    uint32_t n;
    memcpy(&n, h + 12, 4);
    footer_ = n > 0 && n < 256 ? (int)n : -1;
    win_.resize(1 << 16);
    winLen_ = 0;
    stop_ = false;
    indexing_ = true;
    pos_ = 24;
    note_.clear();
    ccol_ = false;
    th_ = std::thread([this] { indexThread(); });
    return true;
}

void XefFile::close() {
    stop_ = true;
    if (th_.joinable()) {
        th_.join();
    }
    idx_.close();
    raw_.close();
    for (auto& e : ent_) {
        e.clear();
    }
    streams_.clear();
    cal_.clear();
    size_ = 0;
    pos_ = 0;
    bytesRead = 0;
}

size_t XefFile::buffered(uint64_t off, void* d, size_t n) {
    if (off < winOff_ || off + n > winOff_ + winLen_) {
        winOff_ = off;
        winLen_ = idx_.readAt(off, win_.data(), n > 4096 ? win_.size() : 4096);
        if (winLen_ < n) {
            n = winLen_;
        }
    }
    memcpy(d, win_.data() + (off - winOff_), n);
    return n;
}

bool XefFile::hdr(uint64_t p, Hdr& h) {
    uint8_t b[24];
    if (p + 24 > size_ || buffered(p, b, 24) != 24) {
        return false;
    }
    memcpy(&h.idx, b, 2);
    memcpy(&h.flags, b + 2, 2);
    memcpy(&h.size, b + 4, 4);
    memcpy(&h.time, b + 8, 8);
    memcpy(&h.unk, b + 16, 4);
    memcpy(&h.full, b + 20, 4);
    return true;
}

// Is there a stream description at p?  header(24) tag(24: index, flags, type GUID, 0) data(name[128] utf16,
// …)
bool XefFile::describes(uint64_t p, const Hdr& h, Stream& s, std::string& name) {
    if (h.size < 262 || h.size > 65536 || p + 48 + h.size > size_) {
        return false;
    }
    uint8_t b[24 + 262];
    if (buffered(p + 24, b, sizeof b) != sizeof b) {
        return false;
    }
    uint16_t idx, flags, tag;
    memcpy(&idx, b, 2);
    memcpy(&flags, b + 2, 2);
    memcpy(&tag, b + 24 + 258, 2);
    if (idx != h.idx) {
        return false;
    }
    name.clear();
    for (int i = 0; i < 128; i++) {
        uint16_t c;
        memcpy(&c, b + 24 + i * 2, 2);
        if (!c) {
            break;
        }
        if (c < 32 || c > 126) {
            return false;
        }
        name += (char)c;
    }
    if (name.size() < 2) {
        return false;
    }
    s.tag = tag;
    s.zip = flags & 1;
    s.kind = -1;
    const uint8_t* g = b + 4;
    if (!memcmp(g, G_DEPTH, 16)) {
        s.kind = kDepth;
    } else if (!memcmp(g, G_COLOR, 16)) {
        s.kind = kColor;
    } else if (!memcmp(g, G_IR, 16)) {
        s.kind = kIR;
    } else if (!memcmp(g, G_BODY, 16)) {
        s.kind = kBody;
    } else if (!memcmp(g, G_SKEL, 16)) {
        s.kind = kSkel;
    } else if (!memcmp(g, G_CCOL, 16)) {
        s.kind = -2;
    } else if (!memcmp(g, G_RAWIR, 16)) {
        s.kind = -3;
    } else if (!memcmp(g, G_CAL, 16) || !memcmp(g, G_OURCAL, 16)) {
        s.kind = -4;
    }
    return tag <= 4096;
}

bool XefFile::valid(uint64_t p, const Hdr& h) {
    if (h.idx == 0xFFFF) {
        return h.flags == 0 && h.unk == 0 && h.full == 0;
    }
    if ((int)h.idx == footer_) {
        return true;
    }
    auto it = streams_.find(h.idx);
    if (it == streams_.end()) {
        Stream s;
        std::string n;
        return describes(p, h, s, n);
    }
    const Stream& s = it->second;
    if (h.size > (64u << 20) || p + 24 + s.tag + h.size > size_ || h.time < 0) {
        return false;
    }
    if (h.idx == 0) {
        return h.size > 0 && h.size < (1u << 20);
    }
    if (!s.zip && h.size != h.full) {
        return false;
    }
    if (s.kind == kSkel ? h.full < 6272 || h.full > 8192 : s.kind >= 0 && h.full != kFrameBytes[s.kind]) {
        return false;
    }
    return true;
}

void XefFile::indexThread() {
    uint64_t p = 24;
    bool ccol = false, rawir = false, sawDepth = false;
    Hdr h;
    std::string warn;
    while (!stop_ && hdr(p, h)) {
        pos_ = p;
        if (!valid(p, h)) {
            // Damaged or unknown block: look a little further for something that parses strictly.
            bool ok = false;
            for (uint64_t q = p + 2; q < p + (1 << 20) && !stop_; q += 2) {
                Hdr t;
                if (!hdr(q, t)) {
                    break;
                }
                if (t.idx && (int)t.idx != footer_ && t.idx != 0xFFFF && valid(q, t)) {
                    p = q;
                    ok = true;
                    break;
                }
            }
            if (!ok) {
                if (size_ - p > (4u << 20)) {
                    warn = "Part of this recording could not be read; playing what was found.";
                }
                break;
            }
            continue;
        }
        {
            Stream s;
            std::string n;
            if ((int)h.idx == footer_ && !streams_.count(h.idx) && !describes(p, h, s, n)) {
                break;
            }
        }
        if (h.idx == 0xFFFF) { // index/cache record of unknown, page-multiple length
            uint64_t q = p + 24 + 0x1000, end = p + 0x200000;
            bool ok = false;
            for (; q < end; q += 0x1000) {
                Hdr t;
                if (!hdr(q, t)) {
                    break;
                }
                if (valid(q, t)) {
                    ok = true;
                    break;
                }
            }
            if (!ok) {
                break;
            }
            p = q;
            continue;
        }
        auto it = streams_.find(h.idx);
        if (it == streams_.end()) {
            Stream s;
            std::string name;
            if (!describes(p, h, s, name)) {
                break;
            }
            p += 48 + h.size + (s.zip ? 8 : 0);
            Hdr g;
            if (!hdr(p, g)) {
                break;
            }
            p += 48 + (uint64_t)g.size; // second half of the description
            ccol |= s.kind == -2;
            rawir |= s.kind == -3;
            sawDepth |= s.kind == kDepth;
            streams_[h.idx] = s;
            continue;
        }
        const Stream& s = it->second;
        uint64_t data = p + 24 + s.tag;
        if (s.kind == -4 && cal_.empty() && h.full > 1000000 && h.full < 8000000) {
            std::vector<uint8_t> z(h.size), o;
            if (idx_.readAt(data, z.data(), z.size()) == z.size()) {
                if (s.zip) {
                    o.resize(h.full);
                    uLongf n = h.full;
                    if (uncompress(o.data(), &n, z.data(), h.size) != Z_OK) {
                        o.clear();
                    }
                } else {
                    o.swap(z);
                }
                std::lock_guard<std::mutex> l(mx_);
                cal_.swap(o);
            }
        }
        if (s.kind >= 0) {
            std::lock_guard<std::mutex> l(mx_);
            ent_[s.kind].push_back({ data, h.size, s.zip, h.time });
        }
        p = data + h.size;
    }
    std::lock_guard<std::mutex> l(mx_);
    for (auto& e : ent_) {
        if (!std::is_sorted(e.begin(), e.end(),
                            [](const Entry& a, const Entry& b) { return a.time < b.time; })) {
            std::stable_sort(e.begin(), e.end(),
                             [](const Entry& a, const Entry& b) { return a.time < b.time; });
        }
    }
    if (ent_[kDepth].empty() && !stop_) {
        warn = rawir && !sawDepth
            ? "This recording only holds raw IR. Convert it with KSConvert.exe from the Kinect SDK first."
            : "No depth stream was found in this recording.";
    } else if (ccol && ent_[kColor].empty()) {
        warn = "Color is stored compressed. It can be decoded with the Kinect SDK's converter.";
    }
    ccol_ = ccol && ent_[kColor].empty();
    note_ = warn;
    pos_ = size_;
    indexing_ = false;
}

int XefFile::count() {
    std::lock_guard<std::mutex> l(mx_);
    return (int)ent_[kDepth].size();
}

bool XefFile::has(Kind k) {
    std::lock_guard<std::mutex> l(mx_);
    return !ent_[k].empty();
}

std::vector<uint8_t> XefFile::calibration() {
    std::lock_guard<std::mutex> l(mx_);
    return cal_;
}

std::string XefFile::note() {
    std::lock_guard<std::mutex> l(mx_);
    return note_;
}

double XefFile::timeOf(int i) {
    std::lock_guard<std::mutex> l(mx_);
    auto& e = ent_[kDepth];
    if (e.empty()) {
        return 0;
    }
    i = std::max(0, std::min(i, (int)e.size() - 1));
    return (e[i].time - e[0].time) * 1e-7;
}

double XefFile::duration() {
    std::lock_guard<std::mutex> l(mx_);
    auto& e = ent_[kDepth];
    return e.size() < 2 ? 0 : (e.back().time - e[0].time) * 1e-7;
}

int XefFile::nearest(Kind k, int64_t t) {
    auto& e = ent_[k];
    if (e.empty()) {
        return -1;
    }
    int i =
        (int)(std::lower_bound(e.begin(), e.end(), t, [](const Entry& a, int64_t v) { return a.time < v; }) -
              e.begin());
    if (i == (int)e.size()) {
        return i - 1;
    }
    if (i > 0 && t - e[i - 1].time <= e[i].time - t) {
        i--;
    }
    return i;
}

int XefFile::frameAt(double s) {
    std::lock_guard<std::mutex> l(mx_);
    if (ent_[kDepth].empty()) {
        return -1;
    }
    return nearest(kDepth, ent_[kDepth][0].time + (int64_t)(s * 1e7));
}

FramePtr XefFile::load(int i, unsigned kinds) {
    Entry e[kKinds];
    bool on[kKinds] = {};
    int64_t t;
    {
        std::lock_guard<std::mutex> l(mx_);
        if (i < 0 || i >= (int)ent_[kDepth].size()) {
            return nullptr;
        }
        t = ent_[kDepth][i].time;
        for (int k = 0; k < kKinds; k++) {
            if (kinds >> k & 1) {
                int j = k == kDepth ? i : nearest((Kind)k, t);
                if (j >= 0 && llabs(ent_[k][j].time - t) < 5000000) {
                    e[k] = ent_[k][j];
                    on[k] = true;
                }
            }
        }
    }
    auto f = std::make_shared<Frame>();
    f->time = t;
    f->index = i;
    for (int k = 0; k < kKinds; k++) {
        if (on[k]) {
            uint64_t a = e[k].off & ~(uint64_t)(kAlign - 1);
            size_t lead = (size_t)(e[k].off - a), need = lead + e[k].size,
                   rd = (need + kAlign - 1) & ~(kAlign - 1);
            if (!e[k].zip) {
                uint8_t* m = f->alloc((Kind)k);
                if (raw_.readAt(a, m, rd) < need) {
                    f->data[k] = nullptr;
                    continue;
                }
                f->data[k] = m + lead; // no copy: the GPU upload reads straight from here
            } else {
                uint8_t* tmp = (uint8_t*)plat::alignedAlloc(rd);
                uint8_t* m = f->alloc((Kind)k);
                uLongf n = (uLongf)cap(k);
                bool ok = raw_.readAt(a, tmp, rd) >= need &&
                    uncompress(m, &n, tmp + lead, e[k].size) == Z_OK &&
                    n >= (k == kSkel ? 6272 : kFrameBytes[k]);
                plat::alignedFree(tmp);
                if (!ok) {
                    f->data[k] = nullptr;
                }
            }
            bytesRead += rd;
        }
    }
    return f;
}

void FrameCache::start(XefFile* f, int n) {
    stop();
    f_ = f;
    stop_ = false;
    cur_ = 0;
    a_ = 0;
    b_ = -1;
    for (int i = 0; i < n; i++) {
        th_.emplace_back([this] { worker(); });
    }
}

void FrameCache::stop() {
    {
        std::lock_guard<std::mutex> l(mx_);
        stop_ = true;
    }
    cv_.notify_all();
    done_.notify_all();
    for (auto& t : th_) {
        t.join();
    }
    th_.clear();
    map_.clear();
    gen_++;
}

void FrameCache::aim(int cur, int a, int b, bool loop, unsigned kinds, size_t budget) {
    std::lock_guard<std::mutex> l(mx_);
    if (cur == cur_ && a == a_ && b == b_ && loop == loop_ && kinds == kinds_ && budget == budget_) {
        return;
    }
    if (kinds != kinds_) {
        map_.clear();
        gen_++;
    }
    cur_ = cur;
    a_ = a;
    b_ = b;
    loop_ = loop;
    kinds_ = kinds;
    budget_ = budget;
    auto w = wanted();
    std::sort(w.begin(), w.end());
    for (auto it = map_.begin(); it != map_.end();) {
        if (it->second && !std::binary_search(w.begin(), w.end(), it->first)) {
            it = map_.erase(it);
        } else {
            ++it;
        }
    }
    cv_.notify_all();
}

std::vector<int> FrameCache::wanted() { // in priority order
    size_t per = 0;
    for (int k = 0; k < kKinds; k++) {
        if (kinds_ >> k & 1) {
            per += cap(k);
        }
    }
    int n = (int)std::max<size_t>(8, budget_ / std::max<size_t>(per, 1)), back = std::min(n / 8, 15);
    std::vector<int> r;
    if (b_ < a_) {
        return r;
    }
    n = std::min(n, 2000);
    int i = cur_;
    for (int c = 0; c < n - back; c++) {
        r.push_back(i);
        if (++i > b_) {
            if (!loop_) {
                break;
            }
            i = a_;
        }
        if (i == cur_) {
            break;
        }
    }
    for (int j = 1; j <= back && cur_ - j >= a_; j++) {
        r.push_back(cur_ - j);
    }
    return r;
}

void FrameCache::worker() {
    std::unique_lock<std::mutex> l(mx_);
    while (!stop_) {
        int pick = -1;
        for (int i : wanted()) {
            if (!map_.count(i)) {
                pick = i;
                break;
            }
        }
        if (pick < 0) {
            cv_.wait(l);
            continue;
        }
        map_[pick] = nullptr;
        unsigned k = kinds_;
        int g = gen_;
        l.unlock();
        FramePtr f = f_->load(pick, k);
        if (!f) {
            plat::sleepMs(5);
        }
        l.lock();
        if (g == gen_) {
            if (f) {
                map_[pick] = f;
            } else {
                map_.erase(pick);
            }
        }
        done_.notify_all();
    }
}

FramePtr FrameCache::get(int i) {
    std::lock_guard<std::mutex> l(mx_);
    auto it = map_.find(i);
    return it == map_.end() ? nullptr : it->second;
}

FramePtr FrameCache::wait(int i, double s) {
    std::unique_lock<std::mutex> l(mx_);
    FramePtr f;
    done_.wait_for(l, std::chrono::duration<double>(s), [&] {
        auto it = map_.find(i);
        if (it != map_.end()) {
            f = it->second;
        }
        return f || stop_;
    });
    return f;
}

int FrameCache::readyAhead() {
    std::lock_guard<std::mutex> l(mx_);
    int n = 0;
    for (int i = cur_; i <= b_; i++) {
        auto it = map_.find(i);
        if (it == map_.end() || !it->second) {
            break;
        }
        n++;
    }
    return n;
}

// ---- writer: mirrors the layout the reader above understands ----
static const struct {
    Kind k;
    int idx;
    const char* name;
    const uint8_t* g;
} OUT[] = { { kColor, 1, "Nui Uncompressed Color", G_COLOR },
            { kDepth, 2, "Nui Depth", G_DEPTH },
            { kIR, 3, "Nui IR", G_IR },
            { kBody, 4, "Nui Body Index", G_BODY },
            { kSkel, 5, "Nui Body Frame", G_SKEL } };

void XefWriter::put(const void* p, size_t n) {
    if (ok_ && !f_.write(p, n)) {
        ok_ = false;
    }
    bytes_ += n;
}

void XefWriter::event(int idx, const void* tag, size_t tn, const void* d, size_t n, int64_t t) {
    uint8_t h[24] = {};
    uint16_t i = (uint16_t)idx;
    uint32_t z = (uint32_t)n;
    memcpy(h, &i, 2);
    memcpy(h + 4, &z, 4);
    memcpy(h + 8, &t, 8);
    memcpy(h + 20, &z, 4);
    put(h, 24);
    put(tag, tn);
    put(d, n);
}

bool XefWriter::start(const std::string& path, unsigned kinds, const std::vector<uint8_t>& calib) {
    stop();
    if (!f_.open(path)) {
        return false;
    }
    ok_ = true;
    end_ = false;
    bytes_ = 0;
    secs_ = 0;
    dropped_ = 0;
    kinds_ = kinds | 1u << kDepth;
    q_.clear();
    uint8_t h[24] = "EVENTS1";
    uint32_t five = 5, n = 7;
    memcpy(h + 8, &five, 4);
    memcpy(h + 12, &n, 4);
    put(h, 24);
    auto desc = [&](int idx, const char* name, const uint8_t* g, uint16_t tagSize) {
        uint8_t tag[24] = {}, d[292] = {};
        uint16_t i = (uint16_t)idx, m = 0x3333;
        memcpy(tag, &i, 2);
        memcpy(tag + 4, g, 16);
        for (int c = 0; name[c]; c++) {
            d[c * 2] = (uint8_t)name[c];
        }
        memcpy(d + 256, &m, 2);
        memcpy(d + 258, &tagSize, 2);
        memcpy(d + 268, &i, 2);
        event(idx, tag, 24, d, 292, 0);
        uint8_t z[24] = {}, e[98] = {};
        e[0] = 1;
        char s[40];
        snprintf(s, 40, "{%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X}", g[3], g[2],
                 g[1], g[0], g[5], g[4], g[7], g[6], g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15]);
        for (int c = 0; c < 38; c++) {
            e[4 + c * 2] = (uint8_t)s[c];
        }
        event(0, z, 24, e, 98, 0);
    };
    static const uint8_t G_PROP[16] = { 0x2f, 0xa3, 0x83, 0x80, 0xb4, 0xd7, 0x9b, 0x44,
                                        0x99, 0xb9, 0x44, 0xc6, 0xfc, 0xd9, 0x75, 0x70 };
    desc(0, "Properties", G_PROP, 24);
    for (auto& o : OUT) {
        desc(o.idx, o.name, o.g, 4);
    }
    desc(6, "KinectCloud Calibration", G_OURCAL, 4);
    if (!calib.empty()) {
        uint32_t z = 0;
        event(6, &z, 4, calib.data(), calib.size(), 0);
    }
    if (!ok_) {
        f_.close();
        return false;
    }
    on_ = true;
    th_ = std::thread([this] { loop(); });
    return true;
}

void XefWriter::push(const FramePtr& f) {
    if (!on_) {
        return;
    }
    std::lock_guard<std::mutex> l(mx_);
    if (end_) {
        return;
    }
    if (q_.size() >= 150) {
        dropped_++;
        return;
    }
    q_.push_back(f);
    cv_.notify_one();
}

void XefWriter::loop() {
    int64_t t0 = -1, last = -1;
    uint32_t n = 0;
    for (;;) {
        std::vector<FramePtr> b;
        {
            std::unique_lock<std::mutex> l(mx_);
            cv_.wait(l, [&] { return end_ || !q_.empty(); });
            b.swap(q_);
            if (b.empty()) {
                break;
            }
        }
        for (auto& f : b) {
            if (t0 < 0) {
                t0 = f->time;
                zero_ = f->at;
            }
            int64_t t = f->time - t0;
            if (t <= last) {
                t = last + 1;
            }
            last = t;
            secs_ = t * 1e-7;
            for (auto& o : OUT) {
                if ((kinds_ >> o.k & 1) && f->data[o.k]) {
                    event(o.idx, &n, 4, f->data[o.k], kFrameBytes[o.k], t);
                }
            }
            n++;
            f.reset();
        }
    }
}

bool XefWriter::stop() {
    if (!on_) {
        return false;
    }
    {
        std::lock_guard<std::mutex> l(mx_);
        end_ = true;
    }
    cv_.notify_all();
    th_.join();
    on_ = false;
    uint16_t foot = 7;
    uint8_t ff[0x6B0];
    memset(ff, 0xFF, sizeof ff);
    put(&foot, 2);
    put(ff, sizeof ff);
    uint64_t total = bytes_;
    if (!f_.writeAt(16, &total, 8)) {
        ok_ = false;
    }
    if (!f_.close()) {
        ok_ = false;
    }
    return ok_;
}

// Writes .xef files that follow Microsoft's layout. There is no description of it, so this was worked out
// from recordings made by Kinect Studio. The whole file is a row of blocks:
//   24 bytes: stream number, flags, size, time, checksum, size before packing
//   a tag (the frame number, for pictures), then the data.
// The first blocks describe the streams. Every 1024 blocks of a stream an index page follows, and the file
// ends with a summary that says where those pages are.
#include "live.h"
#include <algorithm>
#include <cstring>
#include <zlib.h>

static constexpr uint32_t kPage = 1024; // blocks per index page
static constexpr uint16_t kMarker = 0xFFFF;
// Which device the data came from: these two stand for "the file itself" and "the Kinect v2 sensor".
static const char* kFileSource = "{3de356b7-7d66-49e7-866e-017445d3c6ff}";
static const uint8_t kFileSourceKind[16] = { 0x4e, 0x59, 0xff, 0x3a, 0x09, 0x78, 0x70, 0x44,
                                             0x92, 0x0c, 0xe1, 0xee, 0x34, 0x99, 0x8e, 0x8d };
static const char* kSensorSource = "{905b2a89-3b38-48b5-94eb-5dd02b056402}";
static const uint8_t kSensorSourceKind[16] = { 0xd2, 0x13, 0x10, 0xd4, 0xcb, 0x47, 0x57, 0x49,
                                               0xbb, 0x5f, 0x8b, 0xb4, 0xf7, 0x1a, 0x9d, 0x73 };
static const uint8_t kProperties[16] = { 0x2f, 0xa3, 0x83, 0x80, 0xb4, 0xd7, 0x9b, 0x44,
                                         0x99, 0xb9, 0x44, 0xc6, 0xfc, 0xd9, 0x75, 0x70 };

static uint32_t checksum(const void* tag, size_t tagSize, const void* data, size_t n) {
    uLong a = adler32(0, nullptr, 0);
    if (tagSize) {
        a = adler32(a, (const Bytef*)tag, (uInt)tagSize);
    }
    return (uint32_t)(n ? adler32(a, (const Bytef*)data, (uInt)n) : a);
}

// Builds a block of bytes piece by piece. Numbers are stored lowest byte first, as on every PC and Mac.
struct Bytes : std::vector<uint8_t> {
    template <class T>
    Bytes& add(T v) {
        return add(&v, sizeof v);
    }

    Bytes& add(const void* p, size_t n) {
        const uint8_t* b = (const uint8_t*)p;
        insert(end(), b, b + n);
        return *this;
    }

    Bytes& text(const std::string& s, size_t fill = 0) { // two bytes per letter, ending with a zero
        for (char c : s) {
            add((uint16_t)(uint8_t)c);
        }
        add((uint16_t)0);
        while (size() < fill) {
            push_back(0);
        }
        return *this;
    }
};

static Bytes blockHeader(uint16_t stream, uint32_t size, int64_t time, uint32_t sum) {
    Bytes h;
    h.add(stream).add((uint16_t)0).add(size).add(time).add(sum).add(size);
    return h;
}

void XefContainer::put(const void* p, size_t n) {
    if (ok_ && n && !f_.write(p, n)) {
        ok_ = false;
    }
    at_ += n;
}

// Notes a block in the index of its stream, and writes the index page when it is full.
void XefContainer::remember(int stream, const Entry& e, const void* tag) {
    Index& x = index_[(size_t)stream];
    const uint8_t* t = (const uint8_t*)tag;
    std::vector<uint8_t> bytes(x.tagSize, 0);
    if (t) {
        bytes.assign(t, t + x.tagSize);
    }
    x.page.push_back(e);
    x.pageTags.insert(x.pageTags.end(), bytes.begin(), bytes.end());
    if (x.count < 3) {
        x.first[x.count] = e;
    }
    if (x.count == 2) {
        x.firstTag = bytes;
    }
    if (x.count >= 2) { // the first two blocks only describe the stream
        x.last = e;
        x.lastTag = bytes;
        x.largest = std::max(x.largest, e.size);
    }
    x.count++;
    if (x.page.size() == kPage) {
        writePage(x);
    }
}

void XefContainer::writePage(Index& x) {
    if (x.page.empty()) {
        return;
    }
    const uint32_t used = (uint32_t)x.page.size();
    Bytes b;
    for (auto& e : x.page) {
        b.add(e.at).add(e.time).add(e.size).add(e.fullSize);
    }
    b.resize((size_t)kPage * 24); // a page always takes its full size
    b.add(x.pageTags.data(), x.pageTags.size());
    b.resize((size_t)kPage * (24u + x.tagSize));
    Bytes h;
    h.add(kMarker).add((uint16_t)0).add(used).add(checksum(nullptr, 0, b.data(), b.size()));
    h.resize(24);
    x.pagesAt.push_back(at_);
    put(h.data(), h.size());
    put(b.data(), b.size());
    x.page.clear();
    x.pageTags.clear();
}

void XefContainer::event(int stream, const void* tag, const void* data, size_t n, int64_t time) {
    const size_t tagSize = index_[(size_t)stream].tagSize;
    const Entry e = { at_, time, (uint32_t)n, (uint32_t)n };
    const Bytes h = blockHeader((uint16_t)stream, (uint32_t)n, time, checksum(tag, tagSize, data, n));
    put(h.data(), h.size());
    put(tag, tagSize);
    put(data, n);
    remember(stream, e, tag);
}

// A property has its own short tag, with a checksum of its name in small letters.
void XefContainer::property(uint16_t kind, uint16_t stream, uint32_t type, const std::string& name,
                            const std::vector<uint8_t>& value, uint64_t stamp) {
    std::string small = name;
    for (char& c : small) {
        c = c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
    }
    Bytes lower, tag, data;
    lower.text(small);
    data.add(type).text(name).add(value.data(), value.size());
    tag.add(kind)
        .add(stream)
        .add((uint32_t)0)
        .add(checksum(nullptr, 0, lower.data(), lower.size() - 2))
        .add((uint32_t)lower.size())
        .add(stamp);
    event(0, tag.data(), data.data(), data.size(), 0);
}

bool XefContainer::open(const std::string& path, const std::vector<Stream>& streams,
                        const std::vector<Property>& about, uint64_t fileStamp) {
    if (!f_.open(path)) {
        return false;
    }
    ok_ = true;
    at_ = 0;
    index_.clear();
    std::vector<Stream> all = { { "Properties", kProperties, 0x60, 24 } };
    all.insert(all.end(), streams.begin(), streams.end());
    for (auto& s : all) {
        Index x;
        x.tagSize = s.tagSize;
        x.firstTag.assign(s.tagSize, 0);
        x.lastTag = x.firstTag;
        index_.push_back(x);
    }
    Bytes h;
    h.add("EVENTS1", 8)
        .add((uint32_t)5)
        .add((uint32_t)all.size())
        .add((uint64_t)0); // where the summary starts, filled in last
    put(h.data(), h.size());
    for (size_t i = 0; i < all.size(); i++) {
        const Stream& s = all[i];
        Bytes d;
        d.add((uint16_t)i).add(s.flags).add(s.type, 16).add((uint32_t)0);
        d.text(s.name, 24 + 256);
        d.add((uint16_t)0x3333).add(s.tagSize).add(kPage).add((uint32_t)0);
        const Entry about1 = { at_, 0, (uint32_t)d.size(), (uint32_t)d.size() };
        const Bytes h1 =
            blockHeader((uint16_t)i, (uint32_t)d.size(), 0, checksum(nullptr, 0, d.data(), d.size()));
        put(h1.data(), h1.size());
        put(d.data(), d.size());
        remember((int)i, about1, nullptr);
        const Entry about2 = { at_, 0, 0, 0 };
        const Bytes h2 = blockHeader((uint16_t)i, 0, 0, 1);
        put(h2.data(), h2.size());
        remember((int)i, about2, nullptr);
        const uint8_t* kind = i ? kSensorSourceKind : kFileSourceKind;
        property(0x11, i ? (uint16_t)i : kMarker, 0x401, i ? kSensorSource : kFileSource,
                 std::vector<uint8_t>(kind, kind + 16), i ? 0 : fileStamp);
        for (size_t k = 0; !i && k < about.size(); k++) {
            Bytes v;
            v.text(about[k].value);
            property(0x10, kMarker, 12, about[k].name, v, about[k].stamp);
        }
    }
    return ok_;
}

bool XefContainer::close() {
    for (auto& x : index_) {
        writePage(x);
    }
    Bytes end;
    end.add((uint16_t)index_.size());
    for (size_t i = 0; i < index_.size(); i++) {
        const Index& x = index_[i];
        Bytes b;
        b.add((uint32_t)0xFFFFFFFF).add((uint16_t)i).add(x.tagSize).add(x.count).add(x.largest).add(kPage);
        b.add((uint32_t)x.pagesAt.size());
        for (const Entry& e : { x.first[0], x.first[1], x.first[2], x.last }) {
            b.add(e.at).add(e.time).add(e.size).add(e.fullSize);
        }
        b.add(x.firstTag.data(), x.firstTag.size()).add(x.lastTag.data(), x.lastTag.size());
        for (uint64_t p : x.pagesAt) {
            b.add(p);
        }
        b.add(checksum(nullptr, 0, b.data(), b.size()));
        end.add(b.data(), b.size());
    }
    const uint64_t summary = at_;
    put(end.data(), end.size());
    if (!f_.writeAt(16, &summary, 8)) {
        ok_ = false;
    }
    if (!f_.close()) {
        ok_ = false;
    }
    index_.clear();
    return ok_;
}

// ---- the live recorder ----
extern const uint8_t G_DEPTH[16], G_IR[16], G_COLOR[16], G_BODY[16], G_SKEL[16], G_CAL[16];

static const struct {
    Kind kind;
    XefContainer::Stream stream;
} kPictures[] = { { kDepth, { "Nui Depth", G_DEPTH, 0, 4 } },
                  { kIR, { "Nui IR", G_IR, 0, 4 } },
                  { kSkel, { "Nui Body Frame", G_SKEL, 0, 4 } },
                  { kBody, { "Nui Body Index", G_BODY, 0, 4 } },
                  { kColor, { "Nui Uncompressed Color", G_COLOR, 0, 4 } } };

static constexpr int kCalibration = 1;

bool XefWriter::start(const std::string& path, unsigned kinds, const std::vector<uint8_t>& calib) {
    stop();
    std::vector<XefContainer::Stream> streams = { { "Nui Calibration Data", G_CAL, 0x80, 4 } };
    std::fill(std::begin(streamOf_), std::end(streamOf_), -1);
    for (auto& p : kPictures) {
        if ((kinds | 1u << kDepth) >> p.kind & 1) {
            streams.push_back(p.stream);
            streamOf_[p.kind] = (int)streams.size();
        }
    }
    // Kinect Studio writes the versions of the software that knows this kind of file, so the same ones go
    // here.
    const std::vector<XefContainer::Property> about = { { "_KStudioVersion", "2.0.1410.19000" },
                                                        { "_KinectSensorVersion", "4.0.3917.0" },
                                                        { "_KinectProductCode", "PV" },
                                                        { "_KinectSensorBasicHwVersion", "7" },
                                                        { "_KinectServiceVersion", "2.0.1410.18000" },
                                                        { "_KinectSensorSerialNumber",
                                                          serial.empty() ? "000000000000" : serial } };
    if (!file_.open(path, streams, about)) {
        return false;
    }
    end_ = false;
    bytes_ = 0;
    secs_ = 0;
    dropped_ = 0;
    q_.clear();
    if (!calib.empty()) {
        const uint32_t frame = 0;
        file_.event(kCalibration, &frame, calib.data(), calib.size(), 0);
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
            const int64_t t = std::max(f->time - t0, last + 1);
            last = t;
            secs_ = t * 1e-7;
            for (auto& p : kPictures) {
                if (streamOf_[p.kind] > 0 && f->data[p.kind]) {
                    file_.event(streamOf_[p.kind], &n, f->data[p.kind], kFrameBytes[p.kind], t);
                }
            }
            bytes_ = file_.bytes();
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
    return file_.close();
}

std::string repairXef(const std::string& from, const std::string& to) {
    XefFile in;
    std::string error;
    if (from == to || plat::exists(to)) {
        return "Choose a new name for the repaired file.";
    }
    if (!in.open(from, error)) {
        return error;
    }
    while (in.indexing()) {
        plat::sleepMs(20);
    }
    Calib lens = Calib::typical();
    const auto stored = in.calibration();
    if (!stored.empty()) {
        lens.fromXef(stored.data(), stored.size());
    }
    unsigned kinds = 0;
    auto first = in.load(0, ~0u);
    for (int k = 0; first && k < kKinds; k++) {
        kinds |= first->data[k] ? 1u << k : 0;
    }
    if (!(kinds >> kDepth & 1)) {
        return "There is no depth in this recording.";
    }
    first.reset();
    XefWriter out;
    if (!out.start(to, kinds, lens.pack())) {
        return "The new file could not be created.";
    }
    for (int i = 0; i < in.count(); i++) {
        while (out.waiting() > 30) {
            plat::sleepMs(2);
        }
        if (auto f = in.load(i, kinds)) {
            out.push(f);
        }
    }
    return out.stop() ? "" : "The new file could not be written completely.";
}

// Kinect Studio .xef reader (no SDK needed) + parallel read-ahead cache.
#pragma once
#include "platform.h"
#include "body.h"
#include <atomic>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

constexpr int DW = 512, DH = 424, CW = 1920, CH = 1080;

// kBody = body index image, kSkel = skeletons + floor plane
enum Kind { kDepth, kColor, kIR, kBody, kSkel, kKinds };

constexpr size_t kFrameBytes[kKinds] = { DW * DH * 2, CW* CH * 2, DW* DH * 2, DW* DH, 6288 };

// One moment in time: any of depth(u16 mm) / color(YUY2) / infrared(u16) / body index(u8, 255 = nobody)
struct Frame {
    uint8_t* mem[kKinds] = {};
    const uint8_t* data[kKinds] = {};
    int64_t time = 0;
    int index = -1;
    double at = 0; // at: plat::now() when a live frame arrived
    ~Frame();
    uint8_t* alloc(Kind k); // aligned, with room for unaligned file offsets
};

using FramePtr = std::shared_ptr<Frame>;

class XefFile {
public:
    struct Entry {
        uint64_t off;
        uint32_t size;
        bool zip;
        int64_t time;
    };

    ~XefFile() { close(); }

    bool open(const std::string& path, std::string& err);
    void close();
    int count();       // depth frames indexed so far
    double duration(); // seconds
    double timeOf(int i);
    int frameAt(double sec); // nearest depth frame
    bool has(Kind k);

    bool indexing() const { return indexing_; }

    float progress() const { return size_ ? (float)((double)pos_ / (double)size_) : 1.f; }

    bool compressedColor() const { return ccol_; }

    std::vector<uint8_t> calibration();   // raw calibration event, empty until found
    std::string note();                   // human-readable remark (compressed color, …)
    FramePtr load(int i, unsigned kinds); // thread-safe, blocking
    std::atomic<uint64_t> bytesRead{ 0 };

private:
    struct Stream {
        int tag = 24;
        bool zip = false;
        int kind = -1;
    };

    struct Hdr {
        uint16_t idx, flags;
        uint32_t size;
        int64_t time;
        uint32_t unk, full;
    };

    void indexThread();
    bool hdr(uint64_t p, Hdr& h);
    bool valid(uint64_t p, const Hdr& h);
    bool describes(uint64_t p, const Hdr& h, Stream& s, std::string& name);
    size_t buffered(uint64_t off, void* d, size_t n);
    int nearest(Kind k, int64_t t);
    plat::File idx_, raw_;
    uint64_t size_ = 0;
    std::atomic<uint64_t> pos_{ 0 };
    std::atomic<bool> indexing_{ false }, stop_{ false };
    std::thread th_;
    std::mutex mx_;
    std::vector<Entry> ent_[kKinds];
    std::map<int, Stream> streams_;
    int footer_ = -1;
    std::vector<uint8_t> win_;
    uint64_t winOff_ = 0;
    size_t winLen_ = 0;
    std::vector<uint8_t> cal_;
    std::string note_;
    std::atomic<bool> ccol_{ false };
};

class FrameCache {
public:
    ~FrameCache() { stop(); }

    void start(XefFile* f, int threads);
    void stop();
    // Tell the workers where the playhead is; [a,b] is the loop range.
    void aim(int cur, int a, int b, bool loop, unsigned kinds, size_t budgetBytes);
    FramePtr get(int i); // null when not loaded yet
    FramePtr wait(int i, double timeoutSec);
    int readyAhead();

private:
    void worker();
    std::vector<int> wanted();
    XefFile* f_ = nullptr;
    std::vector<std::thread> th_;
    bool stop_ = false;
    std::mutex mx_;
    std::condition_variable cv_, done_;
    std::map<int, FramePtr> map_; // null value = load in flight
    int cur_ = 0, a_ = 0, b_ = -1;
    bool loop_ = true;
    unsigned kinds_ = 1;
    size_t budget_ = 1u << 30;
    int gen_ = 0;
};

// The outer shape of an .xef file, the way Microsoft's own recorder writes it: blocks with checksums, an
// index per stream and a summary at the end. Kinect Studio needs all of it.
class XefContainer {
public:
    struct Stream {
        const char* name;
        const uint8_t* type; // 16 bytes that say what kind of data this is
        uint16_t flags, tagSize;
    };

    struct Property { // a name and a text about the whole file, such as the Kinect's serial number
        std::string name, value;
        uint64_t stamp = 0; // Microsoft leaves leftover memory here, and nothing reads it
    };

    bool open(const std::string& path, const std::vector<Stream>& streams, const std::vector<Property>& about,
              uint64_t fileStamp = 0);
    void event(int stream, const void* tag, const void* data, size_t n, int64_t time);
    bool close(); // writes the index; true when everything reached the disk

    bool ok() const { return ok_; }

    uint64_t bytes() const { return at_; }

private:
    struct Entry {
        uint64_t at;
        int64_t time;
        uint32_t size, fullSize;
    };

    struct Index {
        uint16_t tagSize;
        uint32_t count = 0, largest = 0;
        std::vector<Entry> page;
        std::vector<uint8_t> pageTags;
        Entry first[3] = {}, last = {};
        std::vector<uint8_t> firstTag, lastTag;
        std::vector<uint64_t> pagesAt;
    };

    void put(const void* p, size_t n);
    void remember(int stream, const Entry& e, const void* tag);
    void writePage(Index& x);
    void property(uint16_t kind, uint16_t stream, uint32_t type, const std::string& name,
                  const std::vector<uint8_t>& value, uint64_t stamp);
    plat::OutFile f_;
    std::vector<Index> index_;
    uint64_t at_ = 0;
    bool ok_ = true;
};

// Writes an older recording of this app again in Microsoft's layout. Returns an error text, or nothing when
// it worked.
std::string repairXef(const std::string& from, const std::string& to);

// Records live frames to an .xef file on its own thread.
class XefWriter {
public:
    ~XefWriter() { stop(); }

    std::string serial; // the Kinect's own number, stored in the file when known
    bool start(const std::string& path, unsigned kinds, const std::vector<uint8_t>& calib = {});
    void push(const FramePtr& f); // any thread, never blocks on the disk
    bool stop();                  // true when everything was written

    bool active() const { return on_; }

    uint64_t bytes() const { return bytes_; }

    double seconds() const { return secs_; }

    int dropped() const { return dropped_; }

    size_t waiting() {
        std::lock_guard<std::mutex> l(mx_);
        return q_.size();
    }

    double zero() const { return zero_; } // when its first frame arrived
private:
    void loop();
    XefContainer file_;
    int streamOf_[8]; // which stream each kind of picture goes to, -1 for none
    std::thread th_;
    std::mutex mx_;
    std::condition_variable cv_;
    std::vector<FramePtr> q_;
    bool end_ = false;
    std::atomic<bool> on_{ false };
    std::atomic<uint64_t> bytes_{ 0 };
    std::atomic<double> secs_{ 0 }, zero_{ 0 };
    std::atomic<int> dropped_{ 0 };
};

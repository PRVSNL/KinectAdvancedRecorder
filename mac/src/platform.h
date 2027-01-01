// OS layer: files, processes, dialogs. Windows is the target; the POSIX half exists so
// the reader / renderer / recorder can be tested off-Windows.
#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace plat {
// Positioned reads that are safe to issue from many threads at once.
// direct=true bypasses the OS file cache (FILE_FLAG_NO_BUFFERING): offset, size and
// pointer must be multiples of kAlign, which is what gives an NVMe drive real queue depth.
constexpr size_t kAlign = 4096;

class File {
public:
    ~File() { close(); }

    bool open(const std::string& utf8, bool direct);
    void close();

    bool isOpen() const { return h_ != -1; }

    uint64_t size() const { return size_; }

    size_t readAt(uint64_t off, void* dst, size_t n) const; // returns bytes read
private:
    intptr_t h_ = -1;
    uint64_t size_ = 0;
};

// Sequential writer for big recordings.
class OutFile {
public:
    ~OutFile() { close(); }

    bool open(const std::string& utf8);
    bool write(const void* p, size_t n);
    bool writeAt(uint64_t off, const void* p, size_t n);
    bool close();

private:
    void* f_ = nullptr;
    std::vector<char> buf_;
};

void* alignedAlloc(size_t n);
void alignedFree(void* p);

// Child process with a pipe to stdin; stdout+stderr go to a log file.
class Process {
public:
    ~Process();
    bool start(const std::vector<std::string>& args, const std::string& logPath);
    bool write(const void* p, size_t n);
    void closeStdin();
    int wait();             // exit code
    bool exited(int& code); // true once it has ended (does not block)

    bool running() const { return proc_ != 0; }

    void kill();

private:
    intptr_t in_ = -1, proc_ = 0;
};

double now(); // seconds, monotonic
void sleepMs(int ms);
std::vector<std::string> args(int argc, char** argv);
std::string exeDir();
std::string configDir(); // created on demand
std::string videosDir();
std::string timestamp(); // 2026-01-31_18-05-09
bool exists(const std::string& p);
bool makeDir(const std::string& p); // true if it is there afterwards
#ifdef KAR_MAC
extern void (*whileWaiting)(); // called while a system dialog is open
extern bool dialogOpen;
#endif
std::string openDialog(void* hwnd);
std::string saveDialog(void* hwnd, const std::string& initial);
std::string modelDialog(void* hwnd, const std::string& initial, int kind); // 0 PLY, 1 OBJ, 2 STL, 3 GLB
std::string folderDialog(void* hwnd, const std::string& start);
void removeFile(const std::string& p);
bool moveFile(const std::string& from, const std::string& to); // never overwrites; copies across drives
std::string env(const char* name);
std::string findFile(const std::string& dir, const std::string& name, int depth); // "" if absent
double freeGB(const std::string& dir);
void firewallPage(); // Windows' own "allow an app through the firewall" list
void openUrl(const std::string& url);
void reveal(const std::string& p); // show in Explorer
std::string readText(const std::string& p);
bool writeFile(const std::string& p, const void* d, size_t n);
// namespace plat
bool readFile(const std::string& p, std::vector<uint8_t>& out);
} // namespace plat

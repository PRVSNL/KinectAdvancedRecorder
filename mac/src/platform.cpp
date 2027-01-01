#ifdef _WIN32
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "platform.h"
#include <chrono>
#include <thread>
#include <cstring>
#include <ctime>
#include <algorithm>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <malloc.h>
#else
#include <sys/statvfs.h>
#include <cerrno>
#include <filesystem>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <signal.h>
#include <cstdlib>
#endif
namespace plat {
double now() {
    using namespace std::chrono;
    static auto t0 = steady_clock::now();
    return duration<double>(steady_clock::now() - t0).count();
}

void sleepMs(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

std::string timestamp() {
    time_t t = time(nullptr);
    char b[64];
    strftime(b, 64, "%Y-%m-%d_%H-%M-%S", localtime(&t));
    return b;
}

std::string readText(const std::string& p) {
    std::vector<uint8_t> d;
    if (!readFile(p, d)) {
        return "";
    }
    return std::string(d.begin(), d.end());
}

#ifdef _WIN32
static std::wstring W(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), 0, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

static std::string U(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), 0, 0, 0, 0);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, 0, 0);
    return s;
}

bool File::open(const std::string& p, bool direct) {
    close();
    HANDLE h = CreateFileW(W(p).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING,
                           FILE_FLAG_OVERLAPPED | (direct ? FILE_FLAG_NO_BUFFERING : 0), 0);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER s;
    GetFileSizeEx(h, &s);
    size_ = s.QuadPart;
    h_ = (intptr_t)h;
    return true;
}

void File::close() {
    if (h_ != -1) {
        CloseHandle((HANDLE)h_);
    }
    h_ = -1;
}

size_t File::readAt(uint64_t off, void* dst, size_t n) const {
    // One event per thread: overlapped handles let several reads be in flight on one file.
    struct Ev {
        HANDLE e = CreateEventW(0, TRUE, FALSE, 0);

        ~Ev() { CloseHandle(e); }
    };

    static thread_local Ev ev;
    OVERLAPPED o{};
    o.Offset = (DWORD)off;
    o.OffsetHigh = (DWORD)(off >> 32);
    o.hEvent = ev.e;
    DWORD got = 0;
    if (!ReadFile((HANDLE)h_, dst, (DWORD)n, nullptr, &o) && GetLastError() != ERROR_IO_PENDING) {
        return 0;
    }
    if (!GetOverlappedResult((HANDLE)h_, &o, &got, TRUE)) {
        return 0;
    }
    return got;
}

void* alignedAlloc(size_t n) {
    return _aligned_malloc(n, kAlign);
}

void alignedFree(void* p) {
    _aligned_free(p);
}

static std::wstring quote(const std::string& a) {
    std::wstring s = W(a), r = L"\"";
    int bs = 0;
    for (wchar_t c : s) {
        if (c == L'\\') {
            bs++;
            continue;
        }
        if (c == L'"') {
            r.append(bs * 2 + 1, L'\\');
        } else {
            r.append(bs, L'\\');
        }
        bs = 0;
        r += c;
    }
    r.append(bs * 2, L'\\');
    return r + L"\"";
}

bool Process::start(const std::vector<std::string>& a, const std::string& log) {
    SECURITY_ATTRIBUTES sa{ sizeof sa, nullptr, TRUE };
    HANDLE r, w;
    if (!CreatePipe(&r, &w, &sa, 32u << 20)) {
        return false;
    }
    SetHandleInformation(w, HANDLE_FLAG_INHERIT, 0);
    HANDLE l = CreateFileW(W(log).c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                           CREATE_ALWAYS, 0, 0);
    std::wstring cmd;
    for (auto& s : a) {
        if (!cmd.empty()) {
            cmd += L' ';
        }
        cmd += quote(s);
    }
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = r;
    si.hStdOutput = l;
    si.hStdError = l;
    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(0, &cmd[0], 0, 0, TRUE, CREATE_NO_WINDOW, 0, 0, &si, &pi);
    CloseHandle(r);
    if (l != INVALID_HANDLE_VALUE) {
        CloseHandle(l);
    }
    if (!ok) {
        CloseHandle(w);
        return false;
    }
    CloseHandle(pi.hThread);
    in_ = (intptr_t)w;
    proc_ = (intptr_t)pi.hProcess;
    return true;
}

bool Process::write(const void* p, size_t n) {
    const char* c = (const char*)p;
    while (n) {
        DWORD g = 0;
        if (in_ == -1 || !WriteFile((HANDLE)in_, c, (DWORD)std::min<size_t>(n, 8u << 20), &g, 0) || !g) {
            return false;
        }
        c += g;
        n -= g;
    }
    return true;
}

void Process::closeStdin() {
    if (in_ != -1) {
        CloseHandle((HANDLE)in_);
    }
    in_ = -1;
}

int Process::wait() {
    closeStdin();
    if (!proc_) {
        return -1;
    }
    WaitForSingleObject((HANDLE)proc_, INFINITE);
    DWORD c = 1;
    GetExitCodeProcess((HANDLE)proc_, &c);
    CloseHandle((HANDLE)proc_);
    proc_ = 0;
    return (int)c;
}

bool Process::exited(int& c) {
    if (!proc_) {
        return true;
    }
    if (WaitForSingleObject((HANDLE)proc_, 0) != WAIT_OBJECT_0) {
        return false;
    }
    c = wait();
    return true;
}

void Process::kill() {
    if (proc_) {
        TerminateProcess((HANDLE)proc_, 1);
    }
}

Process::~Process() {
    if (proc_) {
        wait();
    }
}

std::vector<std::string> args(int, char**) {
    int n;
    LPWSTR* v = CommandLineToArgvW(GetCommandLineW(), &n);
    std::vector<std::string> r;
    for (int i = 0; i < n; i++) {
        r.push_back(U(v[i]));
    }
    LocalFree(v);
    return r;
}

std::string exeDir() {
    wchar_t b[4096];
    GetModuleFileNameW(0, b, 4096);
    std::string s = U(b);
    return s.substr(0, s.find_last_of("\\/"));
}

static std::string known(int id) {
    wchar_t b[MAX_PATH] = L"";
    SHGetFolderPathW(0, id | CSIDL_FLAG_CREATE, 0, 0, b);
    return U(b);
}

// Keeps its first name, so settings and presets survive the rename to Kinect Advanced Recorder.
std::string configDir() {
    std::string d = known(CSIDL_APPDATA) + "\\KinectCloud";
    CreateDirectoryW(W(d).c_str(), 0);
    return d;
}

std::string videosDir() {
    return known(CSIDL_MYVIDEO);
}

bool exists(const std::string& p) {
    return GetFileAttributesW(W(p).c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool makeDir(const std::string& p) {
    return CreateDirectoryW(W(p).c_str(), 0) || GetLastError() == ERROR_ALREADY_EXISTS;
}

static std::string dlg(void* hwnd, bool save, const std::string& init, int model = -1) {
    wchar_t b[4096] = L"";
    if (init.size() < 4000) {
        wcscpy(b, W(init).c_str());
    }
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = (HWND)hwnd;
    o.lpstrFile = b;
    o.nMaxFile = 4096;
    o.lpstrFilter = save ? L"Video\0*.mp4;*.mov;*.mkv;*.png\0"
                         : L"Kinect recordings and point clouds\0*.xef;*.xrf;*.ply;*.obj\0All files\0*.*\0";
    std::wstring ext =
        save && init.rfind('.') != std::string::npos ? W(init.substr(init.rfind('.') + 1)) : L"mp4";
    o.lpstrDefExt = save ? ext.c_str() : nullptr;
    if (model >= 0) {
        static const wchar_t *const N[] = { L"PLY model\0*.ply\0", L"OBJ model\0*.obj\0",
                                            L"STL model\0*.stl\0", L"GLB model\0*.glb\0" },
                                    *const X[] = { L"ply", L"obj", L"stl", L"glb" };
        o.lpstrFilter = N[model];
        o.lpstrDefExt = X[model];
    }
    o.Flags =
        OFN_NOCHANGEDIR | OFN_EXPLORER | (save ? OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST : OFN_FILEMUSTEXIST);
    return (save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o)) ? U(b) : "";
}

std::string openDialog(void* h) {
    return dlg(h, false, "");
}

std::string saveDialog(void* h, const std::string& i) {
    return dlg(h, true, i);
}

std::string modelDialog(void* h, const std::string& i, int k) {
    return dlg(h, true, i, k);
}

std::string folderDialog(void* h, const std::string& start) { // the normal Explorer-style folder picker
    std::string r;
    CoInitializeEx(0, COINIT_APARTMENTTHREADED);
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, 0, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) {
        return r;
    }
    DWORD o = 0;
    d->GetOptions(&o);
    d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    std::wstring w = W(start);
    for (auto& c : w) {
        if (c == L'/') {
            c = L'\\';
        }
    }
    IShellItem* s = nullptr;
    if (!start.empty() && SUCCEEDED(SHCreateItemFromParsingName(w.c_str(), 0, IID_PPV_ARGS(&s)))) {
        d->SetFolder(s);
        s->Release();
    }
    if (SUCCEEDED(d->Show((HWND)h)) && SUCCEEDED(d->GetResult(&s))) {
        wchar_t* p = nullptr;
        if (SUCCEEDED(s->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
            r = U(p);
            CoTaskMemFree(p);
        }
        s->Release();
    }
    d->Release();
    return r;
}

bool moveFile(const std::string& a, const std::string& b) {
    return MoveFileExW(W(a).c_str(), W(b).c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH);
}

std::string env(const char* n) {
    const wchar_t* v = _wgetenv(W(n).c_str());
    return v ? U(v) : "";
}

std::string findFile(const std::string& d, const std::string& n, int depth) {
    if (d.empty()) {
        return "";
    }
    if (exists(d + "\\" + n)) {
        return d + "\\" + n;
    }
    if (depth <= 0) {
        return "";
    }
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(W(d + "\\*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) {
        return "";
    }
    std::string r;
    do {
        if ((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && f.cFileName[0] != L'.') {
            r = findFile(d + "\\" + U(f.cFileName), n, depth - 1);
        }
    } while (r.empty() && FindNextFileW(h, &f));
    FindClose(h);
    return r;
}

double freeGB(const std::string& d) {
    ULARGE_INTEGER a;
    return GetDiskFreeSpaceExW(W(d).c_str(), &a, 0, 0) ? a.QuadPart / 1e9 : 0;
}

void firewallPage() {
    ShellExecuteW(0, L"open", L"control.exe", L"/name Microsoft.WindowsFirewall /page pageConfigureApps", 0,
                  SW_SHOW);
}

void removeFile(const std::string& p) {
    DeleteFileW(W(p).c_str());
}

void openUrl(const std::string& u) {
    ShellExecuteW(0, L"open", W(u).c_str(), 0, 0, SW_SHOW);
}

void reveal(const std::string& p) {
    std::wstring a = L"/select,\"" + W(p) + L"\"";
    ShellExecuteW(0, L"open", L"explorer.exe", a.c_str(), 0, SW_SHOW);
}

static FILE* fop(const std::string& p, const wchar_t* m) {
    return _wfopen(W(p).c_str(), m);
}

#define RB L"rb"
#define WB L"wb"
#define FTELL _ftelli64
#define FSEEK _fseeki64
#else
bool File::open(const std::string& p, bool) {
    close();
    int f = ::open(p.c_str(), O_RDONLY);
    if (f < 0) {
        return false;
    }
    struct stat s;
    fstat(f, &s);
    size_ = s.st_size;
    h_ = f;
    return true;
}

void File::close() {
    if (h_ != -1) {
        ::close((int)h_);
    }
    h_ = -1;
}

size_t File::readAt(uint64_t off, void* d, size_t n) const {
    size_t t = 0;
    while (t < n) {
        ssize_t g = pread((int)h_, (char*)d + t, n - t, off + t);
        if (g <= 0) {
            break;
        }
        t += g;
    }
    return t;
}

void* alignedAlloc(size_t n) {
    return aligned_alloc(kAlign, (n + kAlign - 1) & ~(kAlign - 1));
}

void alignedFree(void* p) {
    free(p);
}

bool Process::start(const std::vector<std::string>& a, const std::string& log) {
    int p[2];
    if (pipe(p)) {
        return false;
    }
    fcntl(p[0], F_SETFD, FD_CLOEXEC);
    fcntl(p[1], F_SETFD, FD_CLOEXEC);
    signal(SIGPIPE, SIG_IGN);
    pid_t c = fork();
    if (!c) {
        dup2(p[0], 0);
        int l = ::open(log.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0644);
        dup2(l, 1);
        dup2(l, 2);
        std::vector<char*> v;
        for (auto& s : a) {
            v.push_back((char*)s.c_str());
        }
        v.push_back(0);
        execvp(v[0], v.data());
        _exit(127);
    }
    ::close(p[0]);
    in_ = p[1];
    proc_ = c;
    return true;
}

bool Process::write(const void* p, size_t n) {
    const char* c = (const char*)p;
    while (n) {
        ssize_t g = ::write((int)in_, c, n);
        if (g <= 0) {
            return false;
        }
        c += g;
        n -= g;
    }
    return true;
}

void Process::closeStdin() {
    if (in_ != -1) {
        ::close((int)in_);
    }
    in_ = -1;
}

int Process::wait() {
    closeStdin();
    if (!proc_) {
        return -1;
    }
    int s = 0;
    waitpid((pid_t)proc_, &s, 0);
    proc_ = 0;
    return WIFEXITED(s) ? WEXITSTATUS(s) : -1;
}

bool Process::exited(int& c) {
    if (!proc_) {
        return true;
    }
    int s = 0;
    if (waitpid((pid_t)proc_, &s, WNOHANG) != proc_) {
        return false;
    }
    proc_ = 0;
    closeStdin();
    c = WIFEXITED(s) ? WEXITSTATUS(s) : -1;
    return true;
}

void Process::kill() {
    if (proc_) {
        ::kill((pid_t)proc_, 9);
    }
}

Process::~Process() {
    if (proc_) {
        wait();
    }
}

std::vector<std::string> args(int c, char** v) {
    return std::vector<std::string>(v, v + c);
}

std::string exeDir() {
    char b[4096] = "";
#ifdef __APPLE__
    uint32_t n = sizeof b;
    _NSGetExecutablePath(b, &n);
#else
    ssize_t n = readlink("/proc/self/exe", b, 4095);
    b[n > 0 ? n : 0] = 0;
#endif
    std::string s = b;
    return s.substr(0, s.rfind('/'));
}

static std::string home() {
    return getenv("HOME") ? getenv("HOME") : "/tmp";
}

std::string configDir() {
#ifdef KAR_MAC
    makeDir(home() + "/Library");
    makeDir(home() + "/Library/Application Support");
    std::string d = home() + "/Library/Application Support/Kinect Advanced Recorder";
#else
    std::string d = home() + "/.kinectcloud";
#endif
    makeDir(d);
    return d;
}

std::string videosDir() {
#ifdef KAR_MAC
    makeDir(home() + "/Movies");
    std::string d = home() + "/Movies/Kinect Advanced Recorder";
    makeDir(d);
    return d;
#else
    return "/tmp";
#endif
}

bool exists(const std::string& p) {
    return access(p.c_str(), F_OK) == 0;
}

bool makeDir(const std::string& p) {
    return !mkdir(p.c_str(), 0755) || errno == EEXIST;
}

#ifdef KAR_MAC
void (*whileWaiting)() = nullptr;
bool dialogOpen = false;

// Runs a Mac system tool and returns what it prints. The window keeps answering in the meantime.
static std::string ask(const std::vector<std::string>& a) {
    int p[2];
    if (pipe(p)) {
        return "";
    }
    pid_t c = fork();
    if (!c) {
        dup2(p[1], 1);
        ::close(p[0]);
        ::close(p[1]);
        std::vector<char*> v;
        for (auto& s : a) {
            v.push_back((char*)s.c_str());
        }
        v.push_back(nullptr);
        execv(v[0], v.data());
        _exit(127);
    }
    ::close(p[1]);
    fcntl(p[0], F_SETFL, O_NONBLOCK);
    std::string out;
    char b[1024];
    while (c > 0) {
        ssize_t n = ::read(p[0], b, sizeof b);
        if (n > 0) {
            out.append(b, (size_t)n);
        } else if (n == 0) {
            break;
        } else {
            if (whileWaiting) {
                whileWaiting();
            }
            sleepMs(15);
        }
    }
    ::close(p[0]);
    if (c > 0) {
        waitpid(c, nullptr, 0);
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) {
        out.pop_back();
    }
    return out;
}

// Text inside an AppleScript command.
static std::string quoted(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
        }
        o += c;
    }
    return o + "\"";
}

static std::string dialog(const std::string& command) {
    dialogOpen = true;
    std::string answer =
        ask({ "/usr/bin/osascript", "-e", "tell me to activate", "-e", "POSIX path of (" + command + ")" });
    dialogOpen = false;
    return answer;
}

static std::string startingIn(const std::string& folder) {
    return folder.empty() || !exists(folder) ? "" : " default location (POSIX file " + quoted(folder) + ")";
}

std::string openDialog(void*) {
    return dialog(
        "choose file with prompt \"Choose a Kinect recording (.xef) or a point cloud (.ply, .obj)\"");
}

std::string saveDialog(void*, const std::string& i) {
    const size_t cut = i.rfind('/');
    const std::string folder = cut == std::string::npos ? videosDir() : i.substr(0, cut),
                      name = cut == std::string::npos ? i : i.substr(cut + 1);
    std::string p =
        dialog("choose file name with prompt \"Save as\" default name " + quoted(name) + startingIn(folder));
    const size_t dot = name.rfind('.');
    if (!p.empty() && dot != std::string::npos) { // the dialog does not add the file ending by itself
        const std::string end = name.substr(dot);
        if (p.size() < end.size() || p.compare(p.size() - end.size(), end.size(), end)) {
            p += end;
        }
    }
    return p;
}

std::string modelDialog(void* w, const std::string& i, int) {
    return saveDialog(w, i);
}

std::string folderDialog(void*, const std::string& start) {
    std::string p = dialog("choose folder with prompt \"Choose a folder\"" + startingIn(start));
    while (p.size() > 1 && p.back() == '/') {
        p.pop_back();
    }
    return p;
}

void openUrl(const std::string& u) {
    ask({ "/usr/bin/open", u });
}

// Which apps may talk to other devices on the network.
void firewallPage() {
    openUrl("x-apple.systempreferences:com.apple.preference.security?Privacy_LocalNetwork");
}

// Shows a file in Finder.
void reveal(const std::string& p) {
    ask({ "/usr/bin/open", "-R", p });
}
#else
std::string openDialog(void*) {
    return "";
}

std::string saveDialog(void*, const std::string& i) {
    return i;
}

std::string modelDialog(void*, const std::string& i, int) {
    return i;
}

void openUrl(const std::string&) {}

void firewallPage() {}

void reveal(const std::string&) {}

std::string folderDialog(void*, const std::string&) {
    return "";
}
#endif

void removeFile(const std::string& p) {
    unlink(p.c_str());
}

bool moveFile(const std::string& a, const std::string& b) {
    if (exists(b)) {
        return false;
    }
    if (rename(a.c_str(), b.c_str()) == 0) {
        return true;
    }
    if (errno != EXDEV) {
        return false;
    }
    std::error_code e; // another drive: copy first, and only then remove the original
    if (!std::filesystem::copy_file(a, b, e) || e) {
        unlink(b.c_str());
        return false;
    }
    unlink(a.c_str());
    return true;
}

std::string env(const char* n) {
    const char* v = getenv(n);
    return v ? v : "";
}

std::string findFile(const std::string& d, const std::string& n, int) {
    return !d.empty() && exists(d + "/" + n) ? d + "/" + n : "";
}

double freeGB(const std::string& p) {
    struct statvfs v;
    return statvfs(p.empty() ? videosDir().c_str() : p.c_str(), &v)
        ? 0
        : (double)v.f_bavail * (double)v.f_frsize / 1e9;
}

static FILE* fop(const std::string& p, const char* m) {
    return fopen(p.c_str(), m);
}

#define RB "rb"
#define WB "wb"
#define FTELL ftello
#define FSEEK fseeko
#endif
bool OutFile::open(const std::string& p) {
    close();
    f_ = fop(p, WB);
    if (!f_) {
        return false;
    }
    buf_.resize(4 << 20);
    setvbuf((FILE*)f_, buf_.data(), _IOFBF, buf_.size());
    return true;
}

bool OutFile::write(const void* p, size_t n) {
    return f_ && fwrite(p, 1, n, (FILE*)f_) == n;
}

bool OutFile::writeAt(uint64_t o, const void* p, size_t n) {
    return f_ && !fflush((FILE*)f_) && !FSEEK((FILE*)f_, o, SEEK_SET) && fwrite(p, 1, n, (FILE*)f_) == n;
}

bool OutFile::close() {
    if (!f_) {
        return true;
    }
    bool ok = fclose((FILE*)f_) == 0;
    f_ = nullptr;
    return ok;
}

bool writeFile(const std::string& p, const void* d, size_t n) {
    FILE* f = fop(p, WB);
    if (!f) {
        return false;
    }
    bool ok = fwrite(d, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}

// namespace plat
bool readFile(const std::string& p, std::vector<uint8_t>& o) {
    FILE* f = fop(p, RB);
    if (!f) {
        return false;
    }
    fseek(f, 0, SEEK_END);
    long long n = FTELL(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || n > (1ll << 31) - 1) {
        fclose(f);
        return false;
    }
    o.resize((size_t)n);
    size_t g = fread(o.data(), 1, o.size(), f);
    fclose(f);
    return g == o.size();
}
} // namespace plat

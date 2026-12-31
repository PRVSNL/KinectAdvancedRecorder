// Point cloud sequence: one binary PLY per frame, written in the background, plus a script that plays them in
// Blender.
#pragma once
#include "render.h"
#include <condition_variable>
#include <deque>

class CloudWriter {
public:
    ~CloudWriter() {
        if (on_) {
            finish(0);
        }
    }

    bool start(const std::string& dir, const std::string& name, int fps, int count, int axis,
               std::string& err); // axis: 0 Z up (Blender, Unreal), 1 Y up (TouchDesigner, Unity)
    void add(std::vector<Renderer::CloudPoint>&& v); // waits when the disk is far behind
    bool finish(int count);

    bool failed() const { return fail_; }

    std::string script() const { return script_; }

private:
    void loop();
    std::string frame(int n) const;
    void writeScript(int count);
    std::string dir_, name_, script_;
    int fps_ = 30, axis_ = 0, next_ = 1;
    bool on_ = false, end_ = false;
    std::atomic<bool> fail_{ false };
    std::deque<std::pair<int, std::vector<Renderer::CloudPoint>>> q_;
    std::mutex mx_;
    std::condition_variable cv_;
    std::vector<std::thread> th_;
};

// Microphones and speakers: record from any Windows device (the Kinect's microphones are one), listen along live, and play back sound saved with a recording.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
class Audio {
public:
    struct Dev { std::string name; bool kinect = false, def = false; };
    Audio(); ~Audio(); void init();                                    // after the window system has started, which must set up COM first
    void refresh(); std::vector<Dev> ins, outs;                         // fills the lists; quick, but not for every frame
    bool openMic(const std::string& name, std::string& err);           // "" = the Kinect if it has a microphone here, otherwise the Windows default
    void closeMic(); bool mic() const { return micOn_; } const std::string& micName() const { return micName_; }
    bool openOut(const std::string& name, std::string& err); void closeOut(); bool out() const { return outOn_; }
    bool dropped();                                                    // true once after a device has gone away
    std::atomic<float> gain{ 1 }, volume{ .8f }; std::atomic<bool> listen{ false }; float level();   // loudest recent sample, 0..1
    // Recording to a .wav file. `heard` takes the played-back track instead of the microphone.
    struct Take; std::shared_ptr<Take> begin(const std::string& wav, bool heard, std::string& err); static bool end(std::shared_ptr<Take>& t, double& start, double& seconds);   // start: plat::now() of the first sample
    // The track that belongs to an opened recording.
    bool loadTrack(const std::string& wav); void dropTrack(); bool track() const { return !!track_; } double trackSeconds() const;
    void play(double t, bool on);                                      // call every frame with the playhead
    static bool shift(const std::string& wav, double seconds);         // moves the sound later (+) or earlier (-) by padding or cutting its start
    static constexpr int RATE = 48000;
private:
    struct Impl; std::unique_ptr<Impl> p_; bool micOn_ = false, outOn_ = false; std::string micName_; std::shared_ptr<std::vector<int16_t>> track_;
};

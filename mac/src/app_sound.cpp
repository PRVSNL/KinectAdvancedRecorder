// Microphone, listening, and adding sound to finished videos.
#include "app.h"

// Called every frame: keeps the microphone and listening in step with the settings.
void App::pollSound() {
    if (audio.dropped()) {
        audio.closeMic();
        audio.closeOut();
        showMessage("An audio device was unplugged or changed.", true);
        micRetry = speakerRetry = plat::now() + 1;
    }
    audio.gain = std::pow(10.f, micBoost / 20);
    audio.volume = std::pow(listenVolume / 100, 2.f);
    audio.listen = listening && audio.mic();
    double now = plat::now();
    bool wantMic = (recordSound && !ownSound()) || (listening && recordSound),
         wantOut = (listening && recordSound) || ownSound();
    std::string e;
    if (wantMic && !audio.mic() && now > micRetry) {
        if (!audio.openMic(chosenMic, e)) {
            showMessage(e, true);
            micRetry = now + 5;
        }
    }
    if (!wantMic && audio.mic() && !videoSound && !xefSound) {
        audio.closeMic();
    }
    if (wantOut && !audio.out() && now > speakerRetry) {
        if (!audio.openOut(chosenSpeaker, e)) {
            showMessage(e, true);
            speakerRetry = now + 5;
        }
    }
    if (!wantOut && audio.out()) {
        audio.closeOut();
    }
    if (ownSound()) {
        audio.play(playhead - soundDelayMs * .001,
                   playing && !buffering && !exporting && std::fabs(speed - 1) < .01f &&
                       scanner.state() != Scanner::Scanning);
    }
    if (xefSound && xefSoundZero == 0 && xefOn() &&
        (sdkRecording ? xefSeconds > 0 : live.writer.seconds() > 0)) {
        xefSoundZero = now - xefSeconds;
    }
}

// Swaps the file ending, for example video.xef to video.wav.
std::string App::withEnding(const std::string& p, const char* e) {
    size_t d = p.find_last_of('.');
    return p.substr(0, d) + e;
}

std::string App::soundFileFor(const std::string& p) {
    size_t d = p.find_last_of('.');
    return p.substr(0, d) + ".wav";
}

// Starts recording sound to go with an .xef recording.
void App::startXefSound() {
    if (!recordSound || xefSound) {
        return;
    }
    std::string e;
    if (!audio.mic() && !audio.openMic(chosenMic, e)) {
        showMessage(e + " The recording has no sound.", true);
        return;
    }
    xefSoundZero = 0;
    xefSound = audio.begin(soundFileFor(xefPath), false, e);
    if (!xefSound) {
        showMessage(e, true);
    }
}

// Stops the sound that goes with an .xef recording, and saves it if keep is true.
void App::finishXefSound(bool keep) {
    if (!xefSound) {
        return;
    }
    double a, n;
    std::string w = soundFileFor(xefPath);
    bool ok = Audio::end(xefSound, a, n);
    if (!ok || !keep) {
        removeFile(w);
        return;
    }
    if (xefSoundZero > 0) {
        Audio::shift(w, a - xefSoundZero);
    }
}

const char* App::videoEnding(int i) {
    static const char* const X[] = { ".mp4", ".mov", ".mkv", ".mov", ".png" };
    return X[i];
}

bool App::addSound(const std::string& video, const std::string& wav, double late, double secs, bool own) {
    // pictures keep their sound beside them
    if (recorder.kind() == kPngFiles) {
        soundJobVideo = soundFileFor(video);
        soundJobTemp = withEnding(video, "_sound.wav");
        soundJobWav.clear();
        soundJobOwnsWav = false;
        std::vector<std::string> a = { encoders.ffmpeg, "-hide_banner", "-loglevel", "error", "-y" };
        char b[64];
        if (late < 0) {
            snprintf(b, 64, "%.4f", -late);
            a.insert(a.end(), { "-ss", b });
        }
        snprintf(b, 64, "adelay=%d:all=1,apad", (int)std::lround(std::max(0., late) * 1000));
        a.insert(a.end(), { "-i", wav, "-af", b });
        snprintf(b, 64, "%.4f", secs);
        a.insert(a.end(), { "-t", b, "-c:a", "pcm_s16le", soundJobTemp });
        return soundJob.start(a, plat::configDir() + "/sound.log");
    }
    size_t d = video.find_last_of('.');
    soundJobVideo = video;
    soundJobTemp = video.substr(0, d) + "_sound" + video.substr(d);
    soundJobWav = wav;
    soundJobOwnsWav = own;
    std::vector<std::string> a = { encoders.ffmpeg, "-hide_banner", "-loglevel", "error", "-y", "-i", video };
    char b[64];
    if (late < 0) {
        snprintf(b, 64, "%.4f", -late);
        a.insert(a.end(), { "-ss", b });
    }
    a.insert(a.end(),
             { "-i", wav, "-map", "0:v:0", "-map", "1:a:0", "-c:v", "copy", "-c:a",
               recorder.kind() == kProResFile ? "pcm_s16le" : "aac", "-b:a", "256k" });
    if (late > .0005) {
        snprintf(b, 64, "adelay=%d:all=1,apad", (int)std::lround(late * 1000));
        a.insert(a.end(), { "-af", b });
    } else {
        a.insert(a.end(), { "-af", "apad" });
    }
    snprintf(b, 64, "%.4f", secs);
    a.insert(a.end(), { "-t", b });
    if (video.substr(d) != ".mkv") {
        a.insert(a.end(), { "-movflags", "+faststart" });
    }
    a.push_back(soundJobTemp);
    return soundJob.start(a, plat::configDir() + "/sound.log");
}

// Waits for ffmpeg to finish adding the sound to a video.
void App::pollSoundJob() {
    int c;
    if (soundJobVideo.empty() || !soundJob.exited(c)) {
        return;
    }
    bool ok = !c && plat::exists(soundJobTemp);
    if (ok) {
        ok = removeFile(soundJobVideo) && plat::moveFile(soundJobTemp, soundJobVideo);
    } else {
        removeFile(soundJobTemp);
    }
    if (ok) {
        if (soundJobOwnsWav) {
            removeFile(soundJobWav);
        }
        showMessage(soundJobMessage);
    } else {
        soundJobOwnsWav = false;
        showMessage("The sound could not be added. The video has no sound; the sound is beside it as a .wav "
                    "file.",
                    true);
    }
    savedFile = soundJobVideo;
    if (soundJobAsksName) {
        filesToName.push_back(soundJobVideo);
        nameBoxIsNew = true;
    }
    soundJobVideo.clear();
}

bool App::removeFile(const std::string& p) {
    plat::removeFile(p);
    return !plat::exists(p);
}

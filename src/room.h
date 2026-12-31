// Background removal: remembers how far away everything in the empty room is, then keeps only what is nearer
// than that.
#pragma once
#include "xef.h"

class Room {
public:
    bool on = false;
    float margin = 6;
    int clean = 2; // cm in front of the background; how eagerly loose specks are dropped (0 to 3)

    bool have() const { return !bg_.empty(); }

    void clear() {
        bg_.clear();
        smp_.clear();
        n_ = 0;
        on = false;
    }

    void begin() {
        smp_.clear();
        n_ = 0;
    }

    int samples() const { return n_; }

    void add(const uint8_t* depth,
             const uint8_t* people = nullptr); // people: body index picture; whoever is in it is left out
                                               // one more look at the room, up to 48
    bool finish(bool people); // people: somebody moves around in the samples, so trust the farthest depths
    const uint8_t* apply(const uint8_t* depth,
                         bool coarse); // depth with the background set to 0; valid until the next call
    bool save(const std::string& path) const;
    bool load(const std::string& path);

private:
    static constexpr int MAX = 48;
    std::vector<uint16_t> bg_, smp_, out_;
    std::vector<uint8_t> tmp_;
    int n_ = 0;
};

// Two Kinects: works out where the second one stands by comparing the body that both of them see.
#pragma once
#include "pose.h"
#include "body.h"

class BodyMatch {
public:
    void clear() { s_.clear(); }

    int count() const { return (int)s_.size(); }

    bool add(const BodyFrameRec& a,
             const BodyFrameRec& b); // false: not exactly one well-tracked person in both
    // b -> a. `error`: how far apart the matched joints still are, in metres. `opposite`: they see the person
    // from opposite sides.
    bool solve(Pose& bToA, float& error, bool& opposite) const;
    static Pose fit(const std::vector<V3>& from, const std::vector<V3>& to);

private:
    struct Sample {
        V3 a[25], b[25];
        uint32_t ok;
        BodyVec fa, fb;
    };

    std::vector<Sample> s_;
};

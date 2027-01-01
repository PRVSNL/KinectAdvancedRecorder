// Removes floating specks: single points and small clumps that hang in the air, away from every real surface.
#pragma once
#include "xef.h"

class SpeckFilter {
public:
    // The depth picture without its specks; valid until the next call. size: clumps narrower than this many
    // centimetres are dropped. coarse: the picture comes from a Kinect 360, whose depth has bigger steps.
    const uint8_t* apply(const uint8_t* depth, float size, bool coarse);

private:
    std::vector<uint16_t> out_;
    std::vector<uint8_t> near_;
    std::vector<int> group_, count_;
};

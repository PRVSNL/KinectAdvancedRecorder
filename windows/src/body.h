// Body stream frame, in the memory layout used inside .xef files (live frames are stored the same way).
#pragma once
#include <cstdint>
#include <cstring>

struct BodyVec {
    float x, y, z, w;
};

#pragma pack(push, 4)

struct BodyRec {
    BodyVec pos[25], rot[25];
    int32_t state[25]; // state: 0 not tracked, 1 inferred, 2 tracked
    int32_t expression[20];
    int32_t handL[3], handR[3]; // [0]: 0 open, 1 closed, 2 lasso, 3 unknown
    int32_t pad;
    uint64_t id;
    int32_t tracked;
    float lean[2];
    uint32_t leanRes;
    int32_t leanState;
    uint32_t quality;
};

struct BodyFrameRec {
    BodyVec floor, up;
    BodyRec body[6];
    uint32_t quality, pad[3];
};

#pragma pack(pop)
static_assert(sizeof(BodyRec) == 1040 && sizeof(BodyFrameRec) == 6288, "body layout");

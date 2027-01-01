// The slice of the Kinect SDK 1.8 interface (Kinect for Xbox 360 / Kinect for Windows v1) this app calls.
// Method order is the ABI, checked against NuiSensor.h from SDK 1.8. Unused slots are placeholders.
#pragma once

struct Vec4f {
    float x, y, z, w;
};

struct NuiLocked {
    INT Pitch, size;
    void* bits;
};

struct NuiFrame {
    LARGE_INTEGER time;
    DWORD number;
    int type, resolution;
    struct INuiFrameTexture* tex;
    DWORD flags;
    int zoom;
    LONG cx, cy;
};

struct NuiSkel {
    int state;
    DWORD id, enroll, user;
    Vec4f pos, joint[20];
    int jointState[20];
    DWORD quality;
};

struct NuiSkelFrame {
    LARGE_INTEGER time;
    DWORD number, flags;
    Vec4f floor, gravity;
    NuiSkel s[6];
};

struct NuiDepthPixel {
    USHORT player, depth;
};

struct NuiColorPoint {
    LONG x, y;
};

#define SLOT(n) virtual HRESULT STDMETHODCALLTYPE unused##n() = 0;
#define FN virtual HRESULT STDMETHODCALLTYPE

struct INuiFrameTexture : IUnknown {
    SLOT(0) SLOT(1) FN LockRect(UINT, NuiLocked*, RECT*, DWORD) = 0;
    SLOT(3) FN UnlockRect(UINT) = 0;
};

struct INuiCoordinateMapper : IUnknown {
    SLOT(0)
    SLOT(1)
    SLOT(2)
    SLOT(3) FN MapDepthFrameToColorFrame(int, DWORD, NuiDepthPixel*, int, int, DWORD, NuiColorPoint*) = 0;
};

struct INuiSensor : IUnknown {
    FN NuiInitialize(DWORD) = 0;
    virtual void STDMETHODCALLTYPE NuiShutdown() = 0;
    SLOT(2) FN NuiImageStreamOpen(int, int, DWORD, DWORD, HANDLE, HANDLE*) = 0;
    SLOT(4) SLOT(5) FN NuiImageStreamGetNextFrame(HANDLE, DWORD, NuiFrame*) = 0;
    FN NuiImageStreamReleaseFrame(HANDLE, NuiFrame*) = 0;
    SLOT(8) SLOT(9) SLOT(10) FN NuiCameraElevationSetAngle(LONG) = 0;
    SLOT(12)
    FN NuiSkeletonTrackingEnable(HANDLE, DWORD) = 0;
    SLOT(14) SLOT(15) FN NuiSkeletonGetNextFrame(DWORD, NuiSkelFrame*) = 0;
    SLOT(17)
    SLOT(18)
    SLOT(19)
    SLOT(20) SLOT(21) SLOT(22) SLOT(23) SLOT(24) FN NuiGetCoordinateMapper(INuiCoordinateMapper**) = 0;
};

#undef SLOT
#undef FN

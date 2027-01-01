// The slice of the Kinect SDK 2.0 COM interface this app calls. Method ORDER is the ABI, so
// unused slots are kept as placeholders. Reference: "Kinect API Reference" on learn.microsoft.com.
#pragma once

struct PointF {
    float X, Y;
};

struct ColorSpacePoint {
    float X, Y;
};

#define SLOT(n) virtual HRESULT STDMETHODCALLTYPE unused##n() = 0;
#define FN virtual HRESULT STDMETHODCALLTYPE

struct IDepthFrame : IUnknown {
    FN CopyFrameDataToArray(UINT, UINT16*) = 0;
    SLOT(1) SLOT(2) FN get_RelativeTime(INT64*) = 0;
};

struct IInfraredFrame : IUnknown {
    FN CopyFrameDataToArray(UINT, UINT16*) = 0;
};

struct IBodyIndexFrame : IUnknown {
    FN CopyFrameDataToArray(UINT, BYTE*) = 0;
};

struct IColorFrame : IUnknown {
    FN get_RawColorImageFormat(int*) = 0;
    SLOT(1) FN CopyRawFrameDataToArray(UINT, BYTE*) = 0;
    SLOT(3) FN CopyConvertedFrameDataToArray(UINT, BYTE*, int) = 0;
};

struct SdkJoint {
    int type;
    float x, y, z;
    int state;
};

struct SdkRot {
    int type;
    float x, y, z, w;
};

struct SdkVec4 {
    float x, y, z, w;
};

struct IBody : IUnknown {
    FN GetJoints(UINT, SdkJoint*) = 0;
    FN GetJointOrientations(UINT, SdkRot*) = 0;
    SLOT(2) SLOT(3) SLOT(4) SLOT(5) FN get_HandLeftState(int*) = 0;
    SLOT(7) FN get_HandRightState(int*) = 0;
    SLOT(9) SLOT(10) FN get_TrackingId(UINT64*) = 0;
    FN get_IsTracked(BOOLEAN*) = 0;
};

struct IBodyFrame : IUnknown {
    FN GetAndRefreshBodyData(UINT, IBody**) = 0;
    FN get_FloorClipPlane(SdkVec4*) = 0;
};

struct IBodyFrameReference : IUnknown {
    FN AcquireFrame(IBodyFrame**) = 0;
};

struct IDepthFrameReference : IUnknown {
    FN AcquireFrame(IDepthFrame**) = 0;
};

struct IColorFrameReference : IUnknown {
    FN AcquireFrame(IColorFrame**) = 0;
};

struct IInfraredFrameReference : IUnknown {
    FN AcquireFrame(IInfraredFrame**) = 0;
};

struct IBodyIndexFrameReference : IUnknown {
    FN AcquireFrame(IBodyIndexFrame**) = 0;
};

struct IMultiSourceFrame : IUnknown {
    FN get_ColorFrameReference(IColorFrameReference**) = 0;
    FN get_DepthFrameReference(IDepthFrameReference**) = 0;
    FN get_BodyFrameReference(IBodyFrameReference**) = 0;
    FN get_BodyIndexFrameReference(IBodyIndexFrameReference**) = 0;
    FN get_InfraredFrameReference(IInfraredFrameReference**) = 0;
};

struct IMultiSourceFrameReader : IUnknown {
    SLOT(0) SLOT(1) SLOT(2) FN AcquireLatestFrame(IMultiSourceFrame**) = 0;
};

struct ICoordinateMapper : IUnknown {
    SLOT(0)
    SLOT(1)
    SLOT(2)
    SLOT(3)
    SLOT(4)
    SLOT(5) SLOT(6) SLOT(7) SLOT(8) SLOT(9) SLOT(10) SLOT(11) FN
        MapDepthFrameToColorSpace(UINT, UINT16*, UINT, ColorSpacePoint*) = 0;
    SLOT(13) SLOT(14) FN GetDepthFrameToCameraSpaceTable(UINT32*, PointF**) = 0;
};

struct IKinectSensor : IUnknown {
    SLOT(0) SLOT(1) SLOT(2) FN Open() = 0;
    FN Close() = 0;
    SLOT(5)
    SLOT(6)
    SLOT(7)
    SLOT(8)
    SLOT(9)
    SLOT(10) SLOT(11) SLOT(12) SLOT(13) FN OpenMultiSourceFrameReader(DWORD, IMultiSourceFrameReader**) = 0;
    FN get_CoordinateMapper(ICoordinateMapper**) = 0;
};

#undef SLOT
#undef FN

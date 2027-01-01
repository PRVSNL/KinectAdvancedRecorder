// Kinect Studio's "Accessories" and "Body" layers: frustum, floor plane, orientation cube, skeletons.
#pragma once
#include "render.h"

// Defaults are Kinect Studio's own colors.
struct Extras {
    float frustumC[3] = { 1, 0, 0 }, rayC[3] = { .5f, .5f, .5f }, floorA[3] = { .396f, .604f, .471f },
          floorB[3] = { .765f, .765f, .765f }, floorAlpha = .25f, bodyC[3] = { 1, 1, 1 },
          jointC[3] = { 0, 1, 0 };
    bool bodyOwn = false, cubeMono = false;
    bool frustum = false, floor = false, cube = false, bodies = false, orient = false, hands = false,
         info = false;

    bool any() const { return frustum || floor || cube || bodies || orient || hands || info; }

    bool needBody() const { return floor || bodies || orient || hands || info; }
};

class Overlay {
public:
    float fine = 1; // same meaning as Renderer::fine
    const struct Pose* pose = nullptr;
    const float* box = nullptr; // box: centre x,y,z and size of the scan area
    const char* init();
    void setBody(const BodyFrameRec* b); // null = this moment has no body data

    void clear() {
        hasBody_ = hasFloor_ = est_ = false;
        tick_ = 0;
    }

    void estimateFloor(const uint16_t* depth, const Calib& c); // used when the recording holds no floor plane
    void draw(GLuint fbo, int w, int h, const Camera& cam, const Extras& e, bool mirror);

    bool hasBody() const { return hasBody_; }

    bool hasFloor() const { return hasFloor_ || est_; }

    bool estimated() const { return !hasFloor_ && est_; }

    float sensorHeight() const { return hasFloor_ ? body_.floor.w : estPlane_.w; }

private:
    struct Vtx {
        V3 a, b;
        float t, s, width;
        float c[4];
    };

    void line(V3 a, V3 b, float width, const float* c, float alpha = 1);
    void tri(V3 a, V3 b, V3 c, const float* col, float alpha);
    void text(const char* s, V3 o, V3 r, V3 u, float size, float width, const float* c);
    void flush(const float* m, int w, int h, bool depth, bool mirror);
    std::vector<Vtx> v_;
    GLuint prog_ = 0, vao_ = 0, vbo_ = 0;
    BodyFrameRec body_{};
    bool hasBody_ = false, hasFloor_ = false, est_ = false;
    BodyVec estPlane_{};
    int tick_ = 0;
    float proj_ = 1;
    bool still_ = false;
};

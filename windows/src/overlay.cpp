#include "overlay.h"
#include "pose.h"
#include <algorithm>
// Each line is a screen-space capsule built in the vertex shader. width > 0: pixels at 1080p; width < 0:
// metres; width == 0: plain triangle corner.
static const char* VS = R"(#version 450 core
layout(location = 0) in vec3 a;
layout(location = 1) in vec3 b;
layout(location = 2) in vec3 k;
layout(location = 3) in vec4 c;
uniform mat4 uM, uPose;
uniform vec2 uV;
uniform float uP, uMir, uF;
out vec4 vC;
noperspective out vec2 vP;
flat out vec4 vS;
flat out float vR;

void main() {
    vC = c;
    vR = 0;
    vP = vec2(0);
    vS = vec4(0);
    vec3 m = vec3(uMir, 1, 1);
    vec4 A = uM * vec4((uPose * vec4(a, 1)).xyz * m, 1);
    if (k.z == 0) {
        gl_Position = A;
        return;
    }
    vec4 B = uM * vec4((uPose * vec4(b, 1)).xyz * m, 1);
    float n = .03;
    if (A.w < n && B.w < n) {
        gl_Position = vec4(2, 2, 2, 1);
        return;
    }
    if (A.w < n) {
        A = mix(A, B, (n - A.w) / (B.w - A.w));
    } else if (B.w < n) {
        B = mix(B, A, (n - B.w) / (A.w - B.w));
    }
    vec2 h = uV * .5, p = A.xy / A.w * h, q = B.xy / B.w * h;
    vec4 E = k.x < .5 ? A : B;
    float r = k.z == 1 ? .5 * max(1., round(uV.y / 1080. * uF))
        : k.z > 0      ? k.z * .5 * max(uV.y / 1080. * uF, .6)
                       : -k.z * uP * h.y / E.w;
    vec2 d = q - p;
    d = dot(d, d) < 1e-6 ? vec2(1, 0) : normalize(d);
    vec2 s = vec2(-d.y, d.x);
    float R = r + 1.;
    vec2 o = (k.x < .5 ? p - d * R : q + d * R) + s * (k.y * R);
    vP = o;
    vS = vec4(p, q);
    vR = k.z == 1 ? -r : r;
    gl_Position = vec4(o / h * E.w, E.z, E.w);
}
)";
static const char* FS = R"(#version 450 core
in vec4 vC;
noperspective in vec2 vP;
flat in vec4 vS;
flat in float vR;
out vec4 o;

void main() {
    float a = 1, l = 1;
    if (vR < 0) {
        vec2 e = vS.zw - vS.xy, p = vP - vS.xy;
        bool X = abs(e.x) >= abs(e.y);
        float t = X ? p.x / e.x : p.y / e.y, d = X ? p.y - t * e.y : p.x - t * e.x;
        if (t < 0 || t > 1 || d < vR || d >= -vR) {
            discard;
        }
    }
    if (vR > 0) {
        vec2 e = vS.zw - vS.xy, p = vP - vS.xy;
        float t = clamp(dot(p, e) / max(dot(e, e), 1e-6), 0, 1);
        float d = length(p - e * t);
        a = clamp(vR - d + .5, 0, 1);
        if (vR > 3.5) {
            l = .45 + .55 * sqrt(max(0., 1. - d * d / (vR * vR)));
        }
    }
    o = vec4(vC.rgb * l, vC.a * a);
    if (o.a <= 0) {
        discard;
    }
}
)";

const char* Overlay::init() {
    static std::string err;
    prog_ = buildProgram(VS, FS, 0, err);
    if (!err.empty()) {
        return err.c_str();
    }
    G.CreateBuffers(1, &vbo_);
    G.CreateVertexArrays(1, &vao_);
    G.VertexArrayVertexBuffer(vao_, 0, vbo_, 0, sizeof(Vtx));
    int n[4] = { 3, 3, 3, 4 }, off = 0;
    for (int i = 0; i < 4; i++) {
        G.EnableVertexArrayAttrib(vao_, i);
        G.VertexArrayAttribFormat(vao_, i, n[i], GL_FLOAT, GL_FALSE, off);
        G.VertexArrayAttribBinding(vao_, i, 0);
        off += n[i] * 4;
    }
    return nullptr;
}

void Overlay::line(V3 a, V3 b, float w, const float* c, float al) {
    float t[6][2] = { { 0, -1 }, { 0, 1 }, { 1, -1 }, { 1, -1 }, { 0, 1 }, { 1, 1 } };
    for (auto& k : t) {
        v_.push_back({ a, b, k[0], k[1], w, { c[0], c[1], c[2], al } });
    }
}

void Overlay::tri(V3 a, V3 b, V3 d, const float* c, float al) {
    for (V3 p : { a, b, d }) {
        v_.push_back({ p, p, 0, 0, 0, { c[0], c[1], c[2], al } });
    }
}

// Tiny stroke font on a 4 x 6 grid: pairs of points per segment.
void Overlay::text(const char* s, V3 o, V3 r, V3 u, float size, float w, const float* c) {
    auto g = [](char ch) -> const char* {
        switch (ch) {
        case 'X': return "00460640";
        case 'Y': return "0624462424 20";
        case 'Z': return "0646460000 40";
        case '+': return "03432125";
        case '-': return "0343";
        case '0': return "0040404646060600";
        case '1': return "20261526";
        case '2': return "06464643430303000040";
        case '3': return "0646464000400343";
        case '4': return "060303434640";
        case '5': return "46060603034343404000";
        case '6': return "46060600004040434303";
        case 'B': return "00060646464003430040";
        case 'O': return "0040404646060600";
        case 'D': return "000606363644444242303000";
        default: return "";
        }
    };
    float x = 0;
    for (; *s; s++) {
        const char* q = g(*s);
        std::string d;
        for (; *q; q++) {
            if (*q != ' ') {
                d += *q;
            }
        }
        for (size_t i = 0; i + 3 < d.size(); i += 4) {
            auto P = [&](int j) {
                return o + r * ((x + (d[j] - '0')) * size) + u * ((d[j + 1] - '0') * size);
            };
            line(P((int)i), P((int)i + 2), w, c);
        }
        x += 5.5f;
    }
}

void Overlay::setBody(const BodyFrameRec* b) {
    hasBody_ = b;
    if (b) {
        body_ = *b;
        hasFloor_ = b->floor.w != 0;
    } else {
        hasFloor_ = false;
    }
}

void Overlay::estimateFloor(const uint16_t* d, const Calib& c) {
    if (tick_++ % 10) {
        return;
    }
    std::vector<V3> p;
    p.reserve(4000);
    for (int v = 4; v < DH; v += 7) {
        for (int u = 4; u < DW; u += 7) {
            int i = v * DW + u;
            float z = d[i] * .001f;
            if (z > .4f && z < 7) {
                p.push_back({ c.ray[i * 2] * z, c.ray[i * 2 + 1] * z, z });
            }
        }
    }
    est_ = false;
    if (p.size() < 300) {
        return;
    }
    uint32_t rnd = 12345;
    auto R = [&] {
        rnd = rnd * 1664525u + 1013904223u;
        return (rnd >> 8) % p.size();
    };
    int best = 0;
    BodyVec bp{};
    for (int k = 0; k < 300; k++) { // find the big, roughly horizontal plane that has nothing underneath it
        V3 a = p[R()], n = norm(cross(p[R()] - a, p[R()] - a));
        if (n.y < 0) {
            n = n * -1;
        }
        if (n.y < .75f) {
            continue;
        }
        float w = -dot(n, a);
        if (w < .15f) {
            continue;
        }
        int in = 0, below = 0;
        for (auto& q : p) {
            float e = dot(n, q) + w;
            in += std::fabs(e) < .03f;
            below += e < -.08f;
        }
        if (below < (int)p.size() / 25 && in > best) {
            best = in;
            bp = { n.x, n.y, n.z, w };
        }
    }
    if (best > (int)p.size() / 20) {
        estPlane_ = bp;
        est_ = true;
    }
}

void Overlay::flush(const float* m, int w, int h, bool depth, bool mirror) {
    if (v_.empty()) {
        return;
    }
    if (depth) {
        glEnable(GL_DEPTH_TEST);
    } else {
        glDisable(GL_DEPTH_TEST);
    }
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    G.BlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    G.UseProgram(prog_);
    G.UniformMatrix4fv(G.GetUniformLocation(prog_, "uM"), 1, 0, m);
    {
        static const Pose still;
        const Pose& P = pose && !still_ ? *pose : still;
        const float* r = P.R;
        float q[16] = {
            r[0], r[3], r[6], 0, r[1], r[4], r[7], 0, r[2], r[5], r[8], 0, P.t.x, P.t.y, P.t.z, 1
        };
        G.UniformMatrix4fv(G.GetUniformLocation(prog_, "uPose"), 1, 0, q);
    }
    G.Uniform2f(G.GetUniformLocation(prog_, "uV"), (float)w, (float)h);
    G.Uniform1f(G.GetUniformLocation(prog_, "uMir"), mirror ? -1.f : 1.f);
    G.Uniform1f(G.GetUniformLocation(prog_, "uP"), proj_);
    G.Uniform1f(G.GetUniformLocation(prog_, "uF"), fine);
    G.NamedBufferData(vbo_, v_.size() * sizeof(Vtx), v_.data(), GL_STREAM_DRAW);
    G.BindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)v_.size());
    v_.clear();
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glDisable(GL_DEPTH_TEST);
}

// same six colors as Kinect Studio
static const float BC[6][3] = { { 1, 0, 0 },    { 0, 1, 0 },    { .25f, 1, 1 },
                                { 1, 1, .25f }, { 1, .25f, 1 }, { .5f, .5f, 1 } };
static const int BONE[24][2] = { { 3, 2 },   { 2, 20 },  { 20, 1 },  { 1, 0 },   { 20, 4 },  { 4, 5 },
                                 { 5, 6 },   { 6, 7 },   { 7, 21 },  { 6, 22 },  { 20, 8 },  { 8, 9 },
                                 { 9, 10 },  { 10, 11 }, { 11, 23 }, { 10, 24 }, { 0, 12 },  { 12, 13 },
                                 { 13, 14 }, { 14, 15 }, { 0, 16 },  { 16, 17 }, { 17, 18 }, { 18, 19 } };

void Overlay::draw(GLuint fbo, int w, int h, const Camera& cam, const Extras& e, bool mirror) {
    if (!e.any() && !box) {
        return;
    }
    still_ = false;
    G.BindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, w, h);
    glDepthFunc(GL_LEQUAL);
    proj_ = 1 / std::tan(cam.fov * .0174533f / 2);
    float m[16];
    cam.matrix((float)w / h, m);
    if (e.frustum) { // 70 x 60 degrees: rays to a frame at 0.5 m, then a box out to 8 m
        const float tx = std::tan(35 * .0174533f), ty = std::tan(30 * .0174533f);
        V3 p[2][4];
        float zs[2] = { .5f, 8 };
        for (int i = 0; i < 2; i++) {
            for (int j = 0; j < 4; j++) {
                p[i][j] = { (j == 1 || j == 2 ? tx : -tx) * zs[i], (j > 1 ? ty : -ty) * zs[i], zs[i] };
            }
        }
        for (int j = 0; j < 4; j++) {
            line({ 0, 0, 0 }, p[0][j], 1, e.rayC);
            line(p[0][j], p[0][(j + 1) % 4], 1, e.frustumC);
            line(p[0][j], p[1][j], 1, e.frustumC);
            line(p[1][j], p[1][(j + 1) % 4], 1, e.frustumC);
        }
        flush(m, w, h, true, mirror);
    }
    if (e.floor && hasFloor()) { // 4 x 4 m see-through checkerboard, 24 squares a side, centred 2 m in front
                                 // of the sensor
        BodyVec f = hasFloor_ ? body_.floor : estPlane_;
        V3 n{ f.x, f.y, f.z };
        float l = std::sqrt(dot(n, n));
        if (l > 0 && std::fabs(n.y) > .05f) {
            n = n * (1 / l);
            float d = f.w / l;
            V3 o{ 0, -(2 * n.z + d) / n.y, 2 }, z = norm(V3{ 0, 0, 1 } - n * n.z), x = cross(n, z);
            const float q = 4 / 24.f;
            for (int i = 0; i < 24; i++) {
                for (int j = 0; j < 24; j++) {
                    const float* c = (i + j) & 1 ? e.floorB : e.floorA;
                    auto P = [&](int a, int b) {
                        return o + x * (-2 + a * q) + z * (-2 + b * q);
                    };
                    tri(P(i, j), P(i + 1, j), P(i + 1, j + 1), c, e.floorAlpha);
                    tri(P(i, j), P(i + 1, j + 1), P(i, j + 1), c, e.floorAlpha);
                }
            }
        }
        flush(m, w, h, true, mirror);
    }
    if (hasBody_) {
        for (int i = 0; i < 6; i++) {
            const BodyRec& b = body_.body[i];
            if (!b.tracked) {
                continue;
            }
            const float* c = e.bodyOwn ? e.bodyC : BC[i];
            auto J = [&](int j) {
                return V3{ b.pos[j].x, b.pos[j].y, b.pos[j].z };
            };
            if (e.hands) {
                for (int k = 0; k < 2; k++) {
                    static const float H[4][3] = {
                        { 0, 1, 0 }, { 1, 0, 0 }, { .2f, .35f, 1 }, { .6f, .6f, .6f }
                    };
                    int s = k ? b.handR[0] : b.handL[0], j = k ? 11 : 7;
                    if (s < 0 || s > 3) {
                        s = 3;
                    }
                    if (b.state[j]) {
                        line(J(j), J(j), -.09f, H[s], .4f);
                    }
                }
            }
            if (e.bodies) { // lit rods and balls; guessed ("inferred") parts are thinner
                for (auto& q : BONE) {
                    int t = std::min(b.state[q[0]], b.state[q[1]]);
                    if (t > 0) {
                        line(J(q[0]), J(q[1]), t == 2 ? -.02f : -.007f, c);
                    }
                }
                for (int j = 0; j < 25; j++) {
                    if (b.state[j]) {
                        line(J(j), J(j), b.state[j] == 2 ? -.028f : -.016f, e.jointC);
                    }
                }
            }
            if (e.orient) {
                for (int j = 0; j < 25; j++) {
                    if (b.state[j]) {
                        BodyVec q = b.rot[j];
                        if (q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w < .5f) {
                            continue;
                        }
                        V3 u{ q.x, q.y, q.z };
                        for (int a = 0; a < 3; a++) {
                            V3 v{ a == 0 ? 1.f : 0.f, a == 1 ? 1.f : 0.f, a == 2 ? 1.f : 0.f };
                            V3 t = cross(u, v) * 2;
                            v = v + t * q.w + cross(u, t);
                            const float k[3] = { a == 0 ? 1.f : .2f, a == 1 ? 1.f : .2f, a == 2 ? 1.f : .3f };
                            line(J(j), J(j) + v * .08f, 2.5f, k);
                        }
                    }
                }
            }
            if (e.info && b.state[3]) {
                Camera k = cam;
                V3 r, u;
                k.axes(r, u);
                if (mirror) {
                    r.x = -r.x;
                    u.x = -u.x;
                }
                char s[16];
                snprintf(s, 16, "BODY %d", i + 1);
                std::string t = s;
                float sz = .016f;
                text("BODY", J(3) + u * .2f - r * (.016f * 14), r, u, sz, 2.5f, c);
                char d[2] = { (char)('1' + i), 0 };
                text(d, J(3) + u * .2f + r * (.016f * 9.5f), r, u, sz, 2.5f, c);
            }
            flush(m, w, h, false, mirror);
        }
    }
    if (box) {
        still_ = true;
        float s = box[3] / 2;
        static const float C[3] = { .35f, .75f, 1 };
        for (int a = 0; a < 3; a++) {
            for (int k = 0; k < 4; k++) {
                float p[3], q[3];
                int u = (a + 1) % 3, v = (a + 2) % 3;
                for (int j = 0; j < 3; j++) {
                    p[j] = q[j] = box[j];
                }
                p[a] -= s;
                q[a] += s;
                p[u] += k & 1 ? s : -s;
                q[u] = p[u];
                p[v] += k & 2 ? s : -s;
                q[v] = p[v];
                line({ p[0], p[1], p[2] }, { q[0], q[1], q[2] }, 1, C);
            }
        }
        flush(m, w, h, true, mirror);
        still_ = false;
    }
    if (e.cube) {
        still_ = true; // drawn in its own small orthographic view, top right
        V3 r, u, f = cam.forward();
        cam.axes(r, u);
        float px = std::min(w, h) * .042f, cx = 1 - 2 * px * 2 / w, cy = 1 - 2 * px * 2 / h, sx = 2 * px / w,
              sy = 2 * px / h, zz = .1f;
        float o[16] = { r.x * sx, u.x * sy, f.x * zz, 0, r.y * sx, u.y * sy, f.y * zz, 0,
                        r.z * sx, u.z * sy, f.z * zz, 0, cx,       cy,       0,        1 };
        static const char* L[6] = { "+X", "-X", "+Y", "-Y", "+Z", "-Z" };
        static const float C[6][3] = { { .93f, .11f, .14f }, { .53f, 0, .08f }, { 0, .85f, 0 },
                                       { 0, .5f, 0 },        { 0, 0, 1 },       { 0, 0, .5f } },
                           M[6][3] = { { .42f, .42f, .42f }, { .3f, .3f, .3f },    { .6f, .6f, .6f },
                                       { .5f, .5f, .5f },    { .26f, .26f, .26f }, { .18f, .18f, .18f } },
                           blk[3] = { 0, 0, 0 };
        const float wh[3] = { 1, 1, 1 };
        for (int i = 0; i < 6; i++) {
            int a = i / 2;
            float s = i & 1 ? -1.f : 1.f;
            V3 n{ a == 0 ? s : 0, a == 1 ? s : 0, a == 2 ? s : 0 }, wn = n;
            if (mirror) {
                wn.x = -wn.x;
            }
            float face = -dot(wn, f);
            if (face <= .02f) {
                continue;
            }
            V3 up = a == 1 ? V3{ 0, 0, 1 } : V3{ 0, 1, 0 }, rt = cross(up, n);
            V3 sr = rt;
            if (mirror) {
                sr.x = -sr.x;
            }
            if (dot(sr, r) < 0 && a != 1) {
                rt = rt * -1;
            }
            V3 su = up;
            if (a == 1) {
                if (dot(su, u) < 0) {
                    up = up * -1;
                }
                rt = cross(up, n);
                sr = rt;
                if (mirror) {
                    sr.x = -sr.x;
                }
                if (dot(sr, r) < 0) {
                    rt = rt * -1;
                }
            }
            const float* col = e.cubeMono ? M[i] : C[i];
            V3 A = n - rt - up, B = n + rt - up, D = n + rt + up, E = n - rt + up;
            tri(A, B, D, col, 1);
            tri(A, D, E, col, 1);
            for (auto& q : { std::pair<V3, V3>{ A, B }, { B, D }, { D, E }, { E, A } }) {
                line(q.first, q.second, 1.6f, blk);
            }
            text(L[i], n * 1.01f - rt * .6f - up * .4f, rt, up, .13f, 2, wh);
        }
        flush(o, w, h, false, mirror);
    }
    G.BindFramebuffer(GL_FRAMEBUFFER, 0);
    glDepthFunc(GL_LESS);
}

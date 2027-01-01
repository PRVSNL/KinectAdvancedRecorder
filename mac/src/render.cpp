#include "render.h"
#include "pose.h"
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <sstream>
#ifndef KAR_MAC
GLFns G;

const char* GLFns::load(void* (*get)(const char*)) {
#define X(n)                       \
    n = (decltype(n))get("gl" #n); \
    if (!n)                        \
        return "gl" #n;
    GL_FUNCS(X)
#undef X
    return nullptr;
}
#endif

void Camera::axes(V3& r, V3& u) const {
    V3 f = forward();
    r = norm(cross(f, { 0, 1, 0 }));
    u = cross(r, f);
    float a = roll * .0174533f, c = std::cos(a), s = std::sin(a);
    V3 r2 = r * c + u * s;
    u = u * c - r * s;
    r = r2;
}

void Camera::matrix(float asp, float* m) const {
    V3 r, u, f = forward(), e = eye();
    axes(r, u);
    float t = 1 / std::tan(fov * .0174533f / 2), n = .02f, z = 60;
    float v[16] = { r.x, u.x, -f.x, 0, r.y,        u.y,        -f.y,      0,
                    r.z, u.z, -f.z, 0, -dot(r, e), -dot(u, e), dot(f, e), 1 };
    float p[16] = { t / asp, 0, 0, 0, 0, t, 0, 0, 0, 0, (z + n) / (n - z), -1, 0, 0, 2 * z * n / (n - z), 0 };
    for (int c = 0; c < 4; c++) {
        for (int i = 0; i < 4; i++) {
            float s = 0;
            for (int k = 0; k < 4; k++) {
                s += p[k * 4 + i] * v[c * 4 + k];
            }
            m[c * 4 + i] = s;
        }
    }
}

// Finds how each part of the depth picture moves to the next frame: one 7 x 7 patch every 4 pixels, coarse to
// fine. Only the patch's own surface has to match, so a person's outline moves with the person and the wall
// behind stays put.
static const char* CS_FLOW = R"(#version 450 core
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform usampler2D a;
layout(binding = 1) uniform usampler2D b;
layout(rgba32f, binding = 0) writeonly uniform image2D o;
const ivec2 S = ivec2(512, 424);

float A(ivec2 p) {
    return any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, S)) ? 0.
                                                                     : float(texelFetch(a, p, 0).r) * .001;
}

float B(ivec2 p) {
    return any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, S)) ? 0.
                                                                     : float(texelFetch(b, p, 0).r) * .001;
}

float D[49];
ivec2 c;
float z;
int own;

float cost(ivec2 v) {
    float s = 0;
    int k = 0;
    for (int y = -3; y <= 3; y++) {
        for (int x = -3; x <= 3; x++, k++) {
            float d = D[k], n = B(c + ivec2(x, y) * 2 + v);
            if (d <= 0) {
                continue;
            }
            if (abs(d - z) < .12) {
                s += n <= 0 ? .08
                    : n < d - .15
                    ? .004 * d
                    : min(abs(n - d),
                          .15); // something nearer now covers it: that says nothing about its own motion
            } else if (d > z + .22 && n > 0 && abs(n - z) < .12) {
                s += .15;
            }
        }
    }
    return s + .004 * length(vec2(v));
}

void main() {
    ivec2 g = ivec2(gl_GlobalInvocationID.xy);
    if (any(greaterThanEqual(g, imageSize(o)))) {
        return;
    }
    c = g * 4 + 2;
    z = A(c);
    vec2 r = vec2(0);
    float sure = .004;
    own = 0;
    if (z > 0) {
        int k = 0;
        for (int y = -3; y <= 3; y++) {
            for (int x = -3; x <= 3; x++, k++) {
                D[k] = A(c + ivec2(x, y) * 2);
                if (D[k] > 0 && abs(D[k] - z) < .12) {
                    own++;
                }
            }
        }
        float m = cost(ivec2(0)), m0 = m;
        if (own > 6 && m > float(own) * .004 * z) {
            ivec2 v = ivec2(0);
            for (int y = -4; y <= 4; y++) {
                for (int x = -4; x <= 4; x++) {
                    ivec2 t = ivec2(x, y) * 4;
                    float q = cost(t);
                    if (q < m) {
                        m = q;
                        v = t;
                    }
                }
            }
            for (int st = 2; st > 0; st--) {
                ivec2 h = v;
                for (int y = -1; y <= 1; y++) {
                    for (int x = -1; x <= 1; x++) {
                        ivec2 t = h + ivec2(x, y) * st;
                        float q = cost(t);
                        if (q < m) {
                            m = q;
                            v = t;
                        }
                    }
                }
            }
            if (m < m0 * .75) {
                r = vec2(v);
                for (int a = 0; a < 2; a++) {
                    ivec2 u = a == 0 ? ivec2(1, 0) : ivec2(0, 1);
                    float l = cost(v - u) - m, h = cost(v + u) - m;
                    r[a] += clamp(.5 * (l - h) / max(max(l, h), 1e-5), -.5, .5);
                }
                sure = min((m0 - m) / float(own), .1);
            }
        }
    }
    imageStore(o, ivec2(g), vec4(r, sure, z));
}
)";
// Neighbouring patches of one surface agree on a direction: clear matches (edges) lead, flat areas follow.
static const char* CS_CALM = R"(#version 450 core
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform sampler2D a;
layout(rgba32f, binding = 0) writeonly uniform image2D o;
uniform int uStep;

void main() {
    ivec2 g = ivec2(gl_GlobalInvocationID.xy), S = imageSize(o);
    if (any(greaterThanEqual(g, S))) {
        return;
    }
    vec4 c = texelFetch(a, g, 0);
    vec2 v = vec2(0);
    float w = 0, n = 0, q = 0;
    if (c.w > 0) {
        for (int y = -3; y <= 3; y++) {
            for (int x = -3; x <= 3; x++) {
                ivec2 p = g + ivec2(x, y) * uStep;
                if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, S))) {
                    continue;
                }
                vec4 t = texelFetch(a, p, 0);
                if (t.w <= 0 || abs(t.w - c.w) > .15) {
                    continue;
                }
                float k = exp(-float(x * x + y * y) * .12);
                v += t.xy * t.z * k;
                w += t.z * k;
                q += t.z * k;
                n += k;
            }
        }
    }
    imageStore(o, g, vec4(w > 0 ? v / w : c.xy, n > 0 ? q / n : c.z, c.w));
}
)";
// One motion for every depth pixel: sideways in pixels, nearer/farther in metres, and whether the point still
// exists in the next frame. Depth change is averaged over the surface, so a generated frame keeps the grain
// of a real one instead of a blend of two.
static const char* CS_FIELD = R"(#version 450 core
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform usampler2D a;
layout(binding = 1) uniform usampler2D b;
layout(binding = 2) uniform sampler2D fl;
layout(rgba32f, binding = 0) writeonly uniform image2D o;
const ivec2 S = ivec2(512, 424);

float A(ivec2 p) {
    return any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, S)) ? 0.
                                                                     : float(texelFetch(a, p, 0).r) * .001;
}

float B(ivec2 p) {
    return any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, S)) ? 0.
                                                                     : float(texelFetch(b, p, 0).r) * .001;
}

void main() {
    ivec2 c = ivec2(gl_GlobalInvocationID.xy);
    if (any(greaterThanEqual(c, S))) {
        return;
    }
    float z = A(c);
    if (z <= 0) {
        imageStore(o, c, vec4(0));
        return;
    }
    vec2 g = (vec2(c) - 2.) / 4.;
    ivec2 q0 = ivec2(floor(g));
    vec2 k = g - vec2(q0), v = vec2(0);
    float w = 0;
    for (int i = 0; i < 4; i++) {
        ivec2 u = ivec2(i & 1, i >> 1), q = clamp(q0 + u, ivec2(0), ivec2(127, 105));
        vec4 t = texelFetch(fl, q, 0);
        if (t.w <= 0 || abs(t.w - z) > .12) {
            continue;
        }
        float s = (u.x == 1 ? k.x : 1. - k.x) * (u.y == 1 ? k.y : 1. - k.y) + .001;
        v += t.xy * s;
        w += s;
    }
    bool own = w > 0;
    if (own) {
        v /= w;
    } else {
        float m = 1e9;
        for (int y = -1; y <= 2; y++) {
            for (int x = -1; x <= 2; x++) {
                vec4 t = texelFetch(fl, clamp(q0 + ivec2(x, y), ivec2(0), ivec2(127, 105)), 0);
                if (t.w <= 0) {
                    continue;
                }
                float d = t.w - z, e = (d > 0 ? 3. * d : -d) + .02 * length(vec2(x, y) - k);
                if (e < m) {
                    m = e;
                    v = t.xy;
                }
            }
        }
    } // outline pixels at a half-way depth travel with the nearer surface
    ivec2 h = ivec2(floor(v + .5));
    float dz = 0, n = 0;
    for (int y = -2; y <= 2; y++) {
        for (int x = -2; x <= 2; x++) {
            ivec2 e = c + ivec2(x, y);
            float p = A(e), r = B(e + h);
            if (p <= 0 || r <= 0 || abs(p - z) > .12 || abs(r - p) > .12) {
                continue;
            }
            dz += r - p;
            n++;
        }
    }
    if (n > 0) {
        dz /= n;
    }
    float keep = 0;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            float r = B(c + h + ivec2(x, y));
            if (r > 0 && r < z + dz + .15) {
                keep = 1;
            }
        }
    }
    if (n > 4) {
        keep = 1;
    }
    imageStore(o, c, vec4(v, dz, keep));
}
)";
// Shared by both point programs: sizing and grading.
static const char* COMMON = R"(#version 450 core
uniform mat4 uVP;
uniform vec2 uView;
uniform float uProjY;
uniform int uSizeMode;
uniform float uSize;
uniform float uMinPx;
uniform vec3 uCropMin, uCropMax;
uniform float uExposure, uContrast, uSat;
uniform int uColorMode;
uniform vec3 uSolid, uGradA, uGradB;
uniform int uTurbo;
uniform float uDensity;
uniform float uMirror;
uniform vec3 uEye;
uniform int uCrisp;
uniform float uFine;
out vec3 vCol;
flat out float vSize;
out vec4 vPos;

void kill() {
    vPos = vec4(0);
    gl_Position = vec4(2, 2, 2, 1);
    gl_PointSize = 1;
    vCol = vec3(0);
    vSize = 1;
}

float hash(uint n) {
    n = (n << 13U) ^ n;
    n = n * (n * n * 15731U + 789221U) + 1376312589U;
    return float(n & 0x7fffffffU) / float(0x7fffffff);
}

vec3 turbo(float x) {
    x = clamp(x, 0, 1);
    vec4 v = vec4(1, x, x * x, x * x * x);
    vec2 w = v.zw * v.z;
    return clamp(vec3(dot(v, vec4(.13572138, 4.61539260, -42.66032258, 132.13108234)) +
                          dot(w, vec2(-152.94239396, 59.28637943)),
                      dot(v, vec4(.09140261, 2.19418839, 4.84296658, -14.18503333)) +
                          dot(w, vec2(4.27729857, 2.82956604)),
                      dot(v, vec4(.10667330, 12.64194608, -60.58204836, 110.36276771)) +
                          dot(w, vec2(-89.90310912, 27.34824973))),
                 0, 1);
}

vec3 ramp(float z) {
    float t = (z - uCropMin.z) / max(uCropMax.z - uCropMin.z, .001);
    return uTurbo != 0 ? turbo(1 - t) : mix(uGradA, uGradB, clamp(t, 0, 1));
}

// Kinect Studio's ramps: both restart every 4 m from 0.5 m. Grey runs white to black; color runs once round the hue circle.
float ksRamp(float z) {
    return fract((z - .5) * .25);
}

vec3 greyRamp(float z) {
    return vec3(1. - floor(ksRamp(z) * 255.) / 255.);
}

vec3 hueRamp(float z) {
    float h = ksRamp(z) * 6.;
    return clamp(vec3(abs(h - 3.) - 1., 2. - abs(h - 2.), 2. - abs(h - 4.)), 0, 1);
}

vec3 bodyColor(uint b) {
    return b == 0u ? vec3(1, 0, 0)
        : b == 1u  ? vec3(0, 1, 0)
        : b == 2u  ? vec3(.25, 1, 1)
        : b == 3u  ? vec3(1, 1, .25)
        : b == 4u  ? vec3(1, .25, 1)
        : b == 5u  ? vec3(.5, .5, 1)
                   : vec3(1);
}

uniform float uFade, uNear;

vec3 fadeCol(float z) {
    float f = exp(-max(z - uNear, 0.) / max(uFade, .02));
    return uSolid * mix(vec3(1, .9, .87), vec3(1), f) * f;
}

vec3 grade(vec3 c) {
    c = (c - .5) * uContrast + .5;
    float l = dot(c, vec3(.2126, .7152, .0722));
    return max(mix(vec3(l), c, uSat) * uExposure, 0);
}

uniform mat4 uPose;

void place(vec3 p, float footprint) {
    p = (uPose * vec4(p, 1)).xyz;
    if (uMirror > 0) {
        p.x = -p.x;
    }
    vPos = vec4(p, 1);
    gl_Position = uVP * vec4(p, 1);
    float w = max(gl_Position.w, .001);
    float px = uSizeMode == 2
        ? uSize * uView.y / 1080.
        : (uSizeMode == 1 ? uSize * .001 : uSize * footprint) * uProjY * uView.y * .5 / w;
    px *= uFine;
    vSize = clamp(px, uMinPx, 512.);
    if (uCrisp != 0) {
        vSize = max(1., round(vSize));
    }
    gl_PointSize = vSize;
}
)";
static const char* VS_DEPTH = R"(
layout(binding = 0) uniform usampler2D tDepth;
layout(binding = 1) uniform sampler2D tRay;
layout(binding = 2) uniform sampler2D tCol;
layout(binding = 3) uniform sampler2D tColor;
layout(binding = 4) uniform usampler2D tIR;
layout(binding = 5) uniform usampler2D tBody;
uniform int uUp;
uniform float uEdge, uShade, uIrAmp, uIrGamma, uSmooth;
uniform vec2 uOff;
uniform int uPeople, uHide, uHasColor, uHasIR, uGhost, uSurf, uHasBody;
uniform vec2 uColSize;
uniform float uLightX, uGap, uScatter, uMix;
uniform int uReveal;
layout(binding = 6) uniform usampler2D tNext;
layout(binding = 7) uniform sampler2D tFlow;
uniform vec3 uCamR, uCamU, uCamF;

// Kinect Studio's surface light: four-neighbour normal, lamp fixed to the camera, diffuse .5 plus specular^25.
vec3 cross4(vec3 p, vec3 a, vec3 b) {
    return cross(a - p, b - p);
}

float dep(ivec2 p);
float sdep(ivec2 p);

vec3 at(ivec2 c, vec3 p) {
    float z = sdep(c);
    return z <= 0 ? p : vec3(texelFetch(tRay, clamp(c, ivec2(0), ivec2(511, 423)), 0).rg * z, z);
}

float ksLight(ivec2 c, vec3 p) {
    vec3 t = at(c - ivec2(0, 1), p), b = at(c + ivec2(0, 1), p), l = at(c - ivec2(1, 0), p),
         r = at(c + ivec2(1, 0), p);
    vec3 n = cross4(p, l, t) + cross4(p, t, r) + cross4(p, r, b) + cross4(p, b, l);
    if (dot(n, n) <= 0) {
        return 0.;
    }
    n = normalize(n);
    vec3 V = normalize(uEye - p);
    if (dot(n, V) < 0) {
        n = -n;
    }
    vec3 L = -normalize(uCamR * .5 + uCamU * .3 + uCamF * 1.5), H = normalize(L + V);
    return .5 * max(dot(n, L), 0.) + pow(max(dot(n, H), 0.), 25.);
}

const ivec2 S = ivec2(512, 424);

float dep(ivec2 p) {
    if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, S))) {
        return 0.;
    }
    return float(texelFetch(tDepth, p, 0).r) * .001;
}

float sdep(ivec2 p) {
    float z = dep(p);
    if (uSmooth <= 0 || z <= 0) {
        return z;
    }
    float s = z, w = 1;
    float r = .012 * z; // edge-preserving blur
    for (int y = -2; y <= 2; y++) {
        for (int x = -2; x <= 2; x++) {
            if (x == 0 && y == 0) {
                continue;
            }
            float d = dep(p + ivec2(x, y));
            if (d <= 0) {
                continue;
            }
            float k = uSmooth * exp(-float(x * x + y * y) * .3 - (d - z) * (d - z) / (r * r));
            s += d * k;
            w += k;
        }
    }
    return s / w;
}

vec3 yuy2(ivec2 p) {
    p = clamp(p, ivec2(0), ivec2(1919, 1079));
    vec4 t = texelFetch(tColor, ivec2(p.x >> 1, p.y), 0);
    float y = (p.x & 1) == 0 ? t.r : t.b, u = t.g - .501961, v = t.a - .501961;
    return clamp(vec3(y + 1.568648 * v, y - .186593 * u - .466296 * v, y + 1.848352 * u), 0, 1);
}

float nxt(ivec2 p) {
    return any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, S))
        ? 0.
        : float(texelFetch(tNext, p, 0).r) * .001;
}

// Where this point is at time uMix between the two frames.
vec3 moved(vec3 p, ivec2 c, vec2 f) {
    vec4 m = texelFetch(tFlow, c, 0);
    vec3 v = m.xyz;
    if (f != vec2(0)) {
        ivec2 d = ivec2(f.x < 0 ? -1 : 1, f.y < 0 ? -1 : 1);
        vec2 k = abs(f);
        vec3 q[3];
        for (int i = 0; i < 3; i++) {
            ivec2 e = c + (i == 0 ? ivec2(d.x, 0) : i == 1 ? ivec2(0, d.y) : d);
            float z = dep(e);
            q[i] = z > 0 && abs(z - p.z) < .05 ? texelFetch(tFlow, e, 0).xyz : m.xyz;
        }
        v = mix(mix(m.xyz, q[0], k.x), mix(q[1], q[2], k.x), k.y);
    }
    float z = p.z + v.z * uMix;
    return vec3(texture(tRay, (vec2(c) + .5 + f + v.xy * uMix) / vec2(S)).rg * z, z);
}

bool gone(ivec2 c) {
    return uMix >= .5 && uReveal == 0 && texelFetch(tFlow, c, 0).w < .5;
}

// Second pass, drawn from the next frame: only what the subject uncovers.
bool known(ivec2 c, float z) {
    if (uReveal == 0) {
        return false;
    }
    float o = nxt(c);
    if (o > 0) {
        return o > z - .12;
    }
    if (uMix < .5) {
        return true;
    }
    return nxt(c + ivec2(1, 0)) > 0 || nxt(c - ivec2(1, 0)) > 0 || nxt(c + ivec2(0, 1)) > 0 ||
        nxt(c - ivec2(0, 1)) > 0;
}

bool bad(ivec2 c, float z) {
    float e = uEdge * .001 * max(z * .5, .5);
    if (uEdge <= 0) {
        return false;
    }
    float l = dep(c - ivec2(1, 0)), r = dep(c + ivec2(1, 0)), t = dep(c - ivec2(0, 1)),
          b = dep(c + ivec2(0, 1));
    return int(l <= 0 || abs(l - z) > e) + int(r <= 0 || abs(r - z) > e) + int(t <= 0 || abs(t - z) > e) +
        int(b <= 0 || abs(b - z) > e) >
        1;
}

bool usable(ivec2 c) {
    float z = dep(c);
    if (z <= 0 || bad(c, z) || (uMix > 0 && gone(c))) {
        return false;
    }
    if (uPeople != 0 && texelFetch(tBody, c, 0).r == 255u) {
        return false;
    }
    vec3 p = vec3(texelFetch(tRay, c, 0).rg * z, z);
    return !(any(lessThan(p, uCropMin)) || any(greaterThan(p, uCropMax)));
}

void main() {
    int up = uUp;
    ivec2 c;
    vec2 f = vec2(0);
    if (uSurf != 0) {
        up = 1;
        int q = gl_VertexID / 6, k = gl_VertexID % 6;
        ivec2 o = ivec2(q % 511, q / 511);
        ivec2 T[3] = k < 3 ? ivec2[3](o, o + ivec2(1, 0), o + ivec2(0, 1))
                           : ivec2[3](o + ivec2(1, 0), o + ivec2(1, 1), o + ivec2(0, 1));
        float a = dep(o), b = dep(o + ivec2(1, 0)), d = dep(o + ivec2(0, 1)), e4 = dep(o + 1),
              lo = min(min(a, e4), min(b, d)), hi = max(max(a, e4), max(b, d));
        if (lo <= 0 || hi - lo > uGap || !usable(T[0]) || !usable(T[1]) || !usable(T[2]) ||
            (uReveal != 0 && known(T[0], dep(T[0])) && known(T[1], dep(T[1])) && known(T[2], dep(T[2])))) {
            kill();
            return;
        }
        c = T[k % 3];
    } else {
        int id = gl_VertexID;
        int q = id / up, k = id % up, n = int(sqrt(float(up)) + .5);
        c = ivec2(q % 512, q / 512);
        if (n * n == up) {
            f = (vec2(k % n, k / n) + .5) / float(n) - .5;
        } else {
            f = vec2((float(k) + .5) / float(up),
                     fract((float(k) *
                                (up == 5      ? 2.
                                     : up > 5 ? 3.
                                              : 1.) +
                            .5) /
                           float(up))) -
                .5; // square grids where they fit, even diagonal lattices otherwise
        }
        if (uScatter > 0) {
            f += (vec2(hash(uint(id) * 2u + 7u), hash(uint(id) * 2u + 91u)) - .5) * uScatter /
                sqrt(float(up)); // position inside the depth pixel
        }
        if (uDensity < 1 && hash(uint(id)) > uDensity) {
            kill();
            return;
        }
        if (uPeople != 0 && texelFetch(tBody, c, 0).r == 255u) {
            kill();
            return;
        }
    }
    float z = dep(c);
    if (z <= 0) {
        kill();
        return;
    }
    float e = uEdge * .001 * max(z * .5, .5);
    float l = dep(c - ivec2(1, 0)), r = dep(c + ivec2(1, 0)), t = dep(c - ivec2(0, 1)),
          b = dep(c + ivec2(0, 1));
    if (uSurf == 0 && bad(c, z)) {
        kill();
        return;
    }
    if (uSurf == 0 && (known(c, z) || (uMix > 0 && gone(c)))) {
        kill();
        return;
    }
    z = sdep(c);
    if (up > 1 || (uSurf == 0 && uScatter > 0)) {
        ivec2 d = ivec2(f.x < 0 ? -1 : 1, f.y < 0 ? -1 : 1);
        float a = sdep(c + ivec2(d.x, 0)), bb = sdep(c + ivec2(0, d.y)), cc = sdep(c + d);
        float lim = e > 0 ? e : .05;
        vec2 k = abs(f);
        if (a <= 0 || abs(a - z) > lim) {
            a = z;
        }
        if (bb <= 0 || abs(bb - z) > lim) {
            bb = z;
        }
        if (cc <= 0 || abs(cc - z) > lim) {
            cc = (a + bb) * .5;
        }
        z = mix(mix(z, a, k.x), mix(bb, cc, k.x), k.y);
    }
    vec2 uv = (vec2(c) + .5 + f) / vec2(S);
    vec3 p = vec3(texture(tRay, uv).rg * z, z);
    if (uSurf == 0 && (any(lessThan(p, uCropMin)) || any(greaterThan(p, uCropMax)))) {
        kill();
        return;
    }
    vec3 col = uSolid;
    bool hid = false;
    // The color camera sits 52 mm beside the depth camera, so it cannot see some points: something nearer
    // covers them, and they would wear its color. Find that occluder along the row and drop the point.
    if (uGhost != 0 && uColorMode == 0 && uHasColor != 0) {
        vec4 k0 = texelFetch(tCol, c, 0);
        float s = (texelFetch(tCol, min(c + ivec2(1, 0), S - 1), 0).x -
                   texelFetch(tCol, max(c - ivec2(1, 0), ivec2(0)), 0).x) *
            .5;
        float pd = k0.z / max(s, .5);
        int n = int(min(abs(pd) * (1. / max(uCropMin.z, .5) - 1. / z) + 1., 40.)), dir = pd > 0 ? -1 : 1;
        for (int i = 1; i <= n; i++) {
            float q = dep(c + ivec2(dir * i, 0));
            if (q > 0 && q < z - .08 && abs(abs(pd) * (1. / q - 1. / z) - float(i)) < 1.6) {
                if (uSurf == 0) {
                    kill();
                    return;
                }
                hid = true;
                break;
            }
        }
    }
    if (uColorMode == 0) {
        if (uHasColor != 0) {
            vec4 k = texture(tCol, uv);
            vec2 q = k.xy + k.zw / z + uOff;
            bool in_ = all(greaterThanEqual(q, vec2(0))) && all(lessThan(q, uColSize));
            if (!in_ && uHide != 0 && uSurf == 0) {
                kill();
                return;
            }
            col = in_ ? grade(yuy2(ivec2(q + .5))) : vec3(uHide != 0 ? 0. : .18);
        } else {
            col = grade(ramp(z));
        }
    } else if (uColorMode == 1) {
        col = grade(ramp(z));
    } else if (uColorMode == 2) {
        col =
            grade(uHasIR != 0 ? vec3(min(1., uIrAmp * pow(float(texelFetch(tIR, c, 0).r) / 65535., uIrGamma)))
                              : greyRamp(z));
    } else if (uColorMode == 4) {
        col = grade((uHasBody != 0 ? bodyColor(texelFetch(tBody, c, 0).r) : vec3(1)) *
                    (uSurf != 0 ? ksLight(c, p) : 1.));
    } else if (uColorMode == 8) {
        col = grade(fadeCol(z));
    } else if (uColorMode == 5) {
        col = grade(greyRamp(z));
    } else if (uColorMode == 6) {
        col = grade(hueRamp(z));
    } else if (uColorMode == 7) {
        col = grade(vec3(ksLight(c, p)));
    } else {
        col = grade(uSolid);
    }
    if (hid) {
        col = vec3(0);
    }
    if (uShade > 0 && uColorMode != 7) {
        float wide = 1.;
        if (uSmooth > 0) {
            wide = 3.;
            l = sdep(c - ivec2(3, 0));
            r = sdep(c + ivec2(3, 0));
            t = sdep(c - ivec2(0, 3));
            b = sdep(c + ivec2(0, 3));
        }
        float dl = l > 0 && abs(l - z) < .1 ? l : z, dr = r > 0 && abs(r - z) < .1 ? r : z,
              dt = t > 0 && abs(t - z) < .1 ? t : z, db = b > 0 && abs(b - z) < .1 ? b : z;
        float s = 2. * wide * z / 365.5;
        vec3 n = normalize(vec3((dr - dl) / s, -(db - dt) / s, -1));
        float d = clamp(dot(n, normalize(vec3(uLightX, .5, -.8))), 0, 1);
        col *= mix(1, .25 + .95 * d, uShade);
    }
    if (uMix > 0 && uReveal == 0) {
        p = moved(p, c, f);
    }
    vCol = col;
    place(p, z / 365.5 / sqrt(float(up)) * (uDensity < 1 ? inversesqrt(uDensity) : 1));
}
)";
static const char* VS_CLOUD = R"(
layout(location = 0) in vec3 aP;
layout(location = 1) in vec4 aC;
uniform float uSpacing;

void main() {
    if ((uDensity < 1 && hash(uint(gl_VertexID)) > uDensity)) {
        kill();
        return;
    }
    vCol = grade(uColorMode == 0       ? aC.rgb
                     : uColorMode == 3 ? uSolid
                     : uColorMode == 5 ? greyRamp(aP.z)
                     : uColorMode == 6 ? hueRamp(aP.z)
                     : uColorMode == 8 ? fadeCol(aP.z)
                                       : ramp(aP.z));
    place(aP, uSpacing * (uDensity < 1 ? inversesqrt(uDensity) : 1));
}
)";
static const char* FS_POINT = R"(#version 450 core
in vec3 vCol;
flat in float vSize;
uniform int uRound;
uniform float uOpacity, uSoft;
layout(location = 0) out vec4 o;

void main() {
    if (uSoft > 0) {
        float r = length(gl_PointCoord - .5) * 2., e = vSize > 2 ? 1. - smoothstep(1. - uSoft, 1., r) : 1.;
        if (e <= .01) {
            discard;
        }
        o = vec4(vCol * e * mix(1., .38, uSoft) * uOpacity, 1);
        return;
    }
    float a = 1;
    if (uRound != 0 && vSize > 1.5) {
        float d = length(gl_PointCoord - .5) * vSize;
        a = clamp(vSize * .5 - d + .5, 0, 1);
        if (a <= .02) {
            discard;
        }
    }
    o = vec4(vCol, a * uOpacity);
}
)";
static const char* VS_FULL =
    "#version 450 core\nvoid main(){ gl_Position=vec4(gl_VertexID==1?3:-1,gl_VertexID==2?3:-1,0,1); }";
// Eye-dome lighting: darkens points that sit behind their neighbours, so shape reads without normals.
static const char* FS_POST = R"(#version 450 core
layout(binding = 0) uniform sampler2D tC;
layout(binding = 1) uniform sampler2D tD;
uniform float uEdl;
uniform float uH;
uniform float uFringe;
uniform int uAlpha;
out vec4 o;

// Average over a few dots: the fringe should follow shapes, not tint every single point.
vec3 soft(vec2 q, vec2 z) {
    vec3 a = vec3(0);
    float w = 0, u = uH / 1080.;
    for (int y = -2; y <= 2; y++) {
        for (int x = -3; x <= 3; x++) {
            float g = exp(-float(x * x) * .16 - float(y * y) * .3);
            a += g * textureLod(tC, (q + vec2(x, y) * 1.5 * u) / z, 0).rgb;
            w += g;
        }
    }
    return a / w;
}

float lin(float d) {
    float n = .02, f = 60.;
    return 2. * n * f / (f + n - (d * 2. - 1.) * (f - n));
}

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy), s = textureSize(tC, 0);
    vec3 c = texelFetch(tC, p, 0).rgb;
    if (uFringe > 0) {
        float k = uFringe * uH / 1080.;
        vec3 m = soft(vec2(p) + .5, vec2(s));
        c.r += max(0., soft(vec2(p) + .5 - vec2(k, 0), vec2(s)).r - m.r);
        c.b += max(0., soft(vec2(p) + .5 + vec2(k, 0), vec2(s)).b - m.b);
        c.g = min(c.g, max(c.r, c.b));
    } /* light is only added, never taken away: no green */
    float d = texelFetch(tD, p, 0).r;
    if (uEdl > 0 && d < 1) {
        float z = log2(lin(d)), a = 0;
        float R = max(1., uH / 720.);
        for (int i = 0; i < 8; i++) {
            float t = float(i) * .7853982;
            ivec2 q = clamp(p + ivec2(round(vec2(cos(t), sin(t)) * R * 1.5)), ivec2(0), s - 1);
            a += max(0., z - log2(lin(texelFetch(tD, q, 0).r)));
        }
        c *= exp(-a / 8. * uEdl * 60.);
    }
    float A = 1;
    if (uAlpha != 0) {
        c = min(c, 1.);
        float a = texelFetch(tC, p, 0).a;
        if (uAlpha == 2) {
            a = a > 0 ? 1 : 0;
        }
        if (uAlpha == 3) {
            a = 0;
        }
        A = clamp(max(a, max(c.r, max(c.g, c.b))), 0, 1);
    } // glowing dots are pure light: as opaque as they are bright
    o = vec4(c, A);
}
)";
// Kinect Studio's 2D view: the sensor image itself.
static const char* FS_IMG = R"(#version 450 core
layout(binding = 0) uniform usampler2D tDepth;
layout(binding = 3) uniform sampler2D tColor;
layout(binding = 4) uniform usampler2D tIR;
layout(binding = 5) uniform usampler2D tBody;
out vec4 o;
uniform vec2 uV, uPan;
uniform float uZoom, uIrAmp, uIrGamma, uExposure, uContrast, uSat, uMirror;
uniform int uColorMode, uHasColor, uHasIR, uHasBody, uAlpha;
uniform vec3 uBg, uSolid;

vec3 body(uint b) {
    return b == 0u ? vec3(1, 0, 0)
        : b == 1u  ? vec3(0, 1, 0)
        : b == 2u  ? vec3(.25, 1, 1)
        : b == 3u  ? vec3(1, 1, .25)
        : b == 4u  ? vec3(1, .25, 1)
        : b == 5u  ? vec3(.5, .5, 1)
                   : vec3(0);
}

void main() {
    bool rgb = uColorMode == 0 && uHasColor != 0;
    vec2 S = rgb ? vec2(1920, 1080) : vec2(512, 424);
    float s = min(uV.x / S.x, uV.y / S.y) * uZoom;
    vec2 q = (vec2(gl_FragCoord.x, uV.y - gl_FragCoord.y) - uV * .5 - uPan * uV.y) / s;
    if (uMirror <= 0) {
        q.x = -q.x;
    }
    q += S * .5;
    if (any(lessThan(q, vec2(0))) || any(greaterThanEqual(q, S))) {
        o = uAlpha != 0 ? vec4(0) : vec4(uBg, 1);
        return;
    }
    ivec2 p = ivec2(q);
    vec3 c;
    if (rgb) {
        vec4 t = texelFetch(tColor, ivec2(p.x >> 1, p.y), 0);
        float y = (p.x & 1) == 0 ? t.r : t.b, u = t.g - .501961, v = t.a - .501961;
        c = clamp(vec3(y + 1.568648 * v, y - .186593 * u - .466296 * v, y + 1.848352 * u), 0, 1);
    } else if (uColorMode == 2 && uHasIR != 0) {
        c = vec3(min(1., uIrAmp * pow(float(texelFetch(tIR, p, 0).r) / 65535., uIrGamma)));
    } else if (uColorMode == 4 && uHasBody != 0) {
        c = body(texelFetch(tBody, p, 0).r);
    } else {
        float z = float(texelFetch(tDepth, p, 0).r) * .001, k = fract((z - .5) * .25);
        float h = k * 6.;
        c = z < .5 || z > 8. ? vec3(0)
            : uColorMode == 1 || uColorMode == 6
            ? clamp(vec3(abs(h - 3.) - 1., 2. - abs(h - 2.), 2. - abs(h - 4.)), 0, 1)
            : vec3(1 - k);
    }
    c = (c - .5) * uContrast + .5;
    float l = dot(c, vec3(.2126, .7152, .0722));
    o = vec4(clamp(mix(vec3(l), c, uSat) * uExposure, 0, 1), 1);
    if (uAlpha != 0 && !rgb && uColorMode != 2 && texelFetch(tDepth, p, 0).r == 0u) {
        o = vec4(0);
    }
}
)";
static const char* FS_TRAIL =
    "#version 450 core\nlayout(binding=0) uniform sampler2D c; layout(binding=1) uniform sampler2D t; "
    "uniform float k; out vec4 o;\nvoid main(){ ivec2 p=ivec2(gl_FragCoord.xy); vec4 "
    "a=texelFetch(c,p,0),b=texelFetch(t,p,0)*k; o=max(a,b); }";

#ifdef KAR_MAC
// The motion shaders are written as compute shaders with one result per pixel, so they turn into ordinary
// pixel shaders by changing where they read their position and where they put the result.
static std::string pixelShader(std::string s, int w, int h) {
    auto swap = [&](const std::string& a, const std::string& b) {
        for (size_t i; (i = s.find(a)) != std::string::npos;) {
            s.replace(i, a.size(), b);
        }
    };
    const std::string size = "ivec2(" + std::to_string(w) + ", " + std::to_string(h) + ")";
    swap("layout(local_size_x = 8, local_size_y = 8) in;", "layout(location = 0) out vec4 result;");
    swap("layout(rgba32f, binding = 0) writeonly uniform image2D o;", "");
    swap("gl_GlobalInvocationID.xy", "gl_FragCoord.xy");
    swap("imageSize(o)", size);
    for (const char* at : { "imageStore(o, ivec2(g), ", "imageStore(o, g, ", "imageStore(o, c, " }) {
        swap(at, "result = (");
    }
    return s;
}
#endif

#ifdef KAR_MAC
static constexpr GLbitfield kReadBack = 0;
#else
static constexpr GLbitfield kReadBack = GL_CLIENT_STORAGE_BIT | GL_DYNAMIC_STORAGE_BIT;
#endif

GLuint buildProgram(const char* a, const char* b, const char* cs, std::string& err, bool capture) {
    GLuint p = G.CreateProgram();
    char log[4096];
    auto add = [&](GLenum t, const char* s1, const char* s2) {
        GLuint s = G.CreateShader(t);
        const char* src[2] = { s1, s2 ? s2 : "" };
        G.ShaderSource(s, 2, src, 0);
        G.CompileShader(s);
        GLint ok;
        G.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            G.GetShaderInfoLog(s, 4096, 0, log);
            err += log;
        }
        G.AttachShader(p, s);
        G.DeleteShader(s);
    };
#ifndef KAR_MAC
    if (cs) {
        add(GL_COMPUTE_SHADER, cs, 0);
    } else
#endif
    {
        if (a[0] == '#') {
            add(GL_VERTEX_SHADER, a, 0);
        } else {
            add(GL_VERTEX_SHADER, COMMON, a);
        }
        add(GL_FRAGMENT_SHADER, b, 0);
    }
    if (capture) {
        const char* v[2] = { "vPos", "vCol" };
        G.TransformFeedbackVaryings(p, 2, v, GL_INTERLEAVED_ATTRIBS);
    }
    G.LinkProgram(p);
    GLint ok;
    G.GetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        G.GetProgramInfoLog(p, 4096, 0, log);
        err += log;
    }
#ifdef KAR_MAC
    setTextureUnits(p, std::string(a[0] == '#' ? "" : COMMON) + a + b);
#endif
    return p;
}

static GLuint tex(GLenum fmt, int w, int h, GLenum filt) {
    GLuint t;
    G.CreateTextures(GL_TEXTURE_2D, 1, &t);
    G.TextureStorage2D(t, 1, fmt, w, h);
    G.TextureParameteri(t, GL_TEXTURE_MIN_FILTER, filt);
    G.TextureParameteri(t, GL_TEXTURE_MAG_FILTER, filt);
    G.TextureParameteri(t, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    G.TextureParameteri(t, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

const char* Renderer::init() {
    static std::string err;
    pts_ = buildProgram(VS_DEPTH, FS_POINT, 0, err, true);
    cloudP_ = buildProgram(VS_CLOUD, FS_POINT, 0, err);
    post_ = buildProgram(VS_FULL, FS_POST, 0, err);
    img_ = buildProgram(VS_FULL, FS_IMG, 0, err);
    trailP_ = buildProgram(VS_FULL, FS_TRAIL, 0, err);
#ifdef KAR_MAC
    flowP_ = buildProgram(VS_FULL, pixelShader(CS_FLOW, 128, 106).c_str(), 0, err);
    calmP_ = buildProgram(VS_FULL, pixelShader(CS_CALM, 128, 106).c_str(), 0, err);
    fieldP_ = buildProgram(VS_FULL, pixelShader(CS_FIELD, DW, DH).c_str(), 0, err);
#else
    flowP_ = buildProgram(0, 0, CS_FLOW, err);
    calmP_ = buildProgram(0, 0, CS_CALM, err);
    fieldP_ = buildProgram(0, 0, CS_FIELD, err);
#endif
    if (!err.empty()) {
        return err.c_str();
    }
    G.CreateVertexArrays(1, &vao_);
    G.CreateQueries(GL_TIME_ELAPSED, 4, q_);
    tDepth_ = tex(GL_R16UI, DW, DH, GL_NEAREST);
    tNext_ = tex(GL_R16UI, DW, DH, GL_NEAREST);
    tField_ = tex(GL_RGBA32F, DW, DH, GL_NEAREST);
    tNextC_ = tex(GL_RGBA8, CW / 2, CH, GL_NEAREST);
    tNextI_ = tex(GL_R16UI, DW, DH, GL_NEAREST);
    tNextB_ = tex(GL_R8UI, DW, DH, GL_NEAREST);
    tFlow2_ = tex(GL_RGBA32F, 128, 106, GL_NEAREST);
    tFlow_ = tex(GL_RGBA32F, 128, 106, GL_NEAREST);
    tIR_ = tex(GL_R16UI, DW, DH, GL_NEAREST);
    tBody_ = tex(GL_R8UI, DW, DH, GL_NEAREST);
    tColor_ = tex(GL_RGBA8, CW / 2, CH, GL_NEAREST);
    tRay_ = tex(GL_RG32F, DW, DH, GL_LINEAR);
    tCol_ = tex(GL_RGBA32F, DW, DH, GL_LINEAR);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    return nullptr;
}

void Renderer::setCalib2(const Calib& c) {
    if (!b_.ray) {
        b_.depth = tex(GL_R16UI, DW, DH, GL_NEAREST);
        b_.ir = tex(GL_R16UI, DW, DH, GL_NEAREST);
        b_.body = tex(GL_R8UI, DW, DH, GL_NEAREST);
        b_.color = tex(GL_RGBA8, CW / 2, CH, GL_NEAREST);
        b_.ray = tex(GL_RG32F, DW, DH, GL_LINEAR);
        b_.col = tex(GL_RGBA32F, DW, DH, GL_LINEAR);
    }
    b_.cw = c.cw;
    b_.ch = c.ch;
    G.TextureSubImage2D(b_.ray, 0, 0, 0, DW, DH, GL_RG, GL_FLOAT, c.ray.data());
    G.TextureSubImage2D(b_.col, 0, 0, 0, DW, DH, GL_RGBA, GL_FLOAT, c.col.data());
}

void Renderer::upload2(const Frame& f, const uint8_t* d) {
    if (!b_.ray) {
        return;
    }
    if (!d) {
        d = f.data[kDepth];
    }
    if (d) {
        G.TextureSubImage2D(b_.depth, 0, 0, 0, DW, DH, GL_RED_INTEGER, GL_UNSIGNED_SHORT, d);
        b_.hd = true;
    }
    if (f.data[kColor]) {
        G.TextureSubImage2D(b_.color, 0, 0, 0, CW / 2, CH, GL_RGBA, GL_UNSIGNED_BYTE, f.data[kColor]);
        b_.hc = true;
    }
    if (f.data[kIR]) {
        G.TextureSubImage2D(b_.ir, 0, 0, 0, DW, DH, GL_RED_INTEGER, GL_UNSIGNED_SHORT, f.data[kIR]);
        b_.hi = true;
    }
    if (f.data[kBody]) {
        G.TextureSubImage2D(b_.body, 0, 0, 0, DW, DH, GL_RED_INTEGER, GL_UNSIGNED_BYTE, f.data[kBody]);
        b_.hb = true;
    }
}

void Renderer::setCalib(const Calib& c) {
    colW = c.cw;
    colH = c.ch;
    G.TextureSubImage2D(tRay_, 0, 0, 0, DW, DH, GL_RG, GL_FLOAT, c.ray.data());
    G.TextureSubImage2D(tCol_, 0, 0, 0, DW, DH, GL_RGBA, GL_FLOAT, c.col.data());
}

void Renderer::upload(const Frame& f, const uint8_t* d) {
    if (!d) {
        d = f.data[kDepth];
    }
    if (d) {
        G.TextureSubImage2D(tDepth_, 0, 0, 0, DW, DH, GL_RED_INTEGER, GL_UNSIGNED_SHORT, d);
        hasDepth_ = true;
        mix = 0;
    }
    // A missing color frame keeps the previous one (the Kinect drops to 15 fps color in dim rooms).
    if (f.data[kColor]) {
        G.TextureSubImage2D(tColor_, 0, 0, 0, CW / 2, CH, GL_RGBA, GL_UNSIGNED_BYTE, f.data[kColor]);
        hasColor_ = true;
    }
    if (f.data[kIR]) {
        G.TextureSubImage2D(tIR_, 0, 0, 0, DW, DH, GL_RED_INTEGER, GL_UNSIGNED_SHORT, f.data[kIR]);
        hasIR_ = true;
    }
    if (f.data[kBody]) {
        G.TextureSubImage2D(tBody_, 0, 0, 0, DW, DH, GL_RED_INTEGER, GL_UNSIGNED_BYTE, f.data[kBody]);
        hasBody_ = true;
    }
}

void Renderer::setNext(const Frame& f, const uint8_t* d) {
    G.TextureSubImage2D(tNext_, 0, 0, 0, DW, DH, GL_RED_INTEGER, GL_UNSIGNED_SHORT, d ? d : f.data[kDepth]);
    flowDirty_ = true;
    nextC_ = f.data[kColor];
    nextI_ = f.data[kIR];
    nextB_ = f.data[kBody];
    if (nextC_) {
        G.TextureSubImage2D(tNextC_, 0, 0, 0, CW / 2, CH, GL_RGBA, GL_UNSIGNED_BYTE, f.data[kColor]);
    }
    if (nextI_) {
        G.TextureSubImage2D(tNextI_, 0, 0, 0, DW, DH, GL_RED_INTEGER, GL_UNSIGNED_SHORT, f.data[kIR]);
    }
    if (nextB_) {
        G.TextureSubImage2D(tNextB_, 0, 0, 0, DW, DH, GL_RED_INTEGER, GL_UNSIGNED_BYTE, f.data[kBody]);
    }
}

void Renderer::findMotion() {
    flowDirty_ = false;
    G.UseProgram(flowP_);
    G.BindTextureUnit(0, tDepth_);
    G.BindTextureUnit(1, tNext_);
    auto run = [&](GLuint out) {
#ifdef KAR_MAC
        PixelPass pass(128, 106);
        pass.into({ out });
        pass.run();
#else
        G.BindImageTexture(0, out, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
        G.DispatchCompute(16, 14, 1);
        G.MemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
#endif
    };
    run(tFlow_);
    G.UseProgram(calmP_);
    GLint st = G.GetUniformLocation(calmP_, "uStep");
    const int step[4] = { 1, 3, 2, 1 };
    for (int i = 0; i < 4; i++) {
        G.Uniform1i(st, step[i]);
        G.BindTextureUnit(0, i & 1 ? tFlow2_ : tFlow_);
        run(i & 1 ? tFlow_ : tFlow2_);
    }
    G.UseProgram(fieldP_);
    G.BindTextureUnit(0, tDepth_);
    G.BindTextureUnit(1, tNext_);
    G.BindTextureUnit(2, tFlow_);
#ifdef KAR_MAC
    PixelPass pass(DW, DH);
    pass.into({ tField_ });
    pass.run();
#else
    G.BindImageTexture(0, tField_, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
    G.DispatchCompute(64, 53, 1);
    G.MemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT);
#endif
}

void Renderer::useSet(int k) {
    if (k == set_) {
        return;
    }
    Set& a = sets_[set_];
    GLuint *T[5] = { &msC_, &msD_, &rsC_, &rsD_, &out_ }, *F[4] = { &fbMs_, &fbRs_, &fbOut_, &fbOv_ };
    for (int i = 0; i < 5; i++) {
        a.t[i] = *T[i];
    }
    for (int i = 0; i < 4; i++) {
        a.fb[i] = *F[i];
    }
    for (int i = 0; i < 2; i++) {
        a.trail[i] = tTrail_[i];
        a.fbt[i] = fbTrail_[i];
    }
    for (int i = 0; i < 3; i++) {
        a.sm[i] = sm_[i];
        a.fbs[i] = fbSm_[i];
    }
    a.w = w_;
    a.h = h_;
    a.ms = ms__;
    a.ti = ti_;
    a.trailOk = trailOk_;
    Set& b = sets_[set_ = k];
    for (int i = 0; i < 5; i++) {
        *T[i] = b.t[i];
    }
    for (int i = 0; i < 4; i++) {
        *F[i] = b.fb[i];
    }
    for (int i = 0; i < 2; i++) {
        tTrail_[i] = b.trail[i];
        fbTrail_[i] = b.fbt[i];
    }
    for (int i = 0; i < 3; i++) {
        sm_[i] = b.sm[i];
        fbSm_[i] = b.fbs[i];
    }
    w_ = b.w;
    h_ = b.h;
    ms__ = b.ms;
    ti_ = b.ti;
    trailOk_ = b.trailOk;
}

void Renderer::target(int w, int h, int ms) {
    if (w == w_ && h == h_ && ms == ms__) {
        return;
    }
    if (!fbMs_) {
        G.CreateFramebuffers(1, &fbMs_);
        G.CreateFramebuffers(1, &fbRs_);
        G.CreateFramebuffers(1, &fbOut_);
        G.CreateFramebuffers(1, &fbOv_);
        G.CreateFramebuffers(2, fbTrail_);
    }
    GLuint t[5] = { msC_, msD_, rsC_, rsD_, out_ };
    glDeleteTextures(5, t);
    if (tTrail_[0]) {
        glDeleteTextures(2, tTrail_);
    }
    tTrail_[0] = tTrail_[1] = 0;
    trailOk_ = false;
    w_ = w;
    h_ = h;
    ms__ = ms;
    for (auto& s : sm_) {
        if (s) {
            glDeleteTextures(1, &s);
            s = 0;
        }
    }
    msC_ = msD_ = 0;
    if (ms > 1) { // with one sample we draw straight into plain textures: drivers may round a 1-sample
                  // multisample texture up, which splits single-pixel points
        G.CreateTextures(GL_TEXTURE_2D_MULTISAMPLE, 1, &msC_);
        G.TextureStorage2DMultisample(msC_, ms, GL_RGBA8, w, h, GL_TRUE);
        G.CreateTextures(GL_TEXTURE_2D_MULTISAMPLE, 1, &msD_);
        G.TextureStorage2DMultisample(msD_, ms, GL_DEPTH_COMPONENT32F, w, h, GL_TRUE);
    }
    rsC_ = tex(GL_RGBA8, w, h, GL_LINEAR);
    rsD_ = tex(GL_DEPTH_COMPONENT32F, w, h, GL_NEAREST);
    out_ = tex(GL_RGBA8, w, h, GL_LINEAR);
    G.NamedFramebufferTexture(fbMs_, GL_COLOR_ATTACHMENT0, ms > 1 ? msC_ : rsC_, 0);
    G.NamedFramebufferTexture(fbMs_, GL_DEPTH_ATTACHMENT, ms > 1 ? msD_ : rsD_, 0);
    G.NamedFramebufferTexture(fbRs_, GL_COLOR_ATTACHMENT0, rsC_, 0);
    G.NamedFramebufferTexture(fbRs_, GL_DEPTH_ATTACHMENT, rsD_, 0);
    G.NamedFramebufferTexture(fbOut_, GL_COLOR_ATTACHMENT0, out_, 0);
    G.NamedFramebufferTexture(fbOv_, GL_COLOR_ATTACHMENT0, out_, 0);
    G.NamedFramebufferTexture(fbOv_, GL_DEPTH_ATTACHMENT, rsD_, 0);
}

// Halves the picture until it is less than twice the size it is shown at, so thin points do not flicker in
// the preview.
GLuint Renderer::small(int w) {
    GLuint last = out_, fb = fbOut_;
    int a = w_, b = h_;
    for (int i = 0; i < 3 && a >= w * 1.5f && w > 0; i++) {
        int c = std::max(1, a / 2), d = std::max(1, b / 2);
        if (!sm_[i]) {
            if (!fbSm_[i]) {
                G.CreateFramebuffers(1, &fbSm_[i]);
            }
            sm_[i] = tex(GL_RGBA8, c, d, GL_LINEAR);
            G.NamedFramebufferTexture(fbSm_[i], GL_COLOR_ATTACHMENT0, sm_[i], 0);
        }
        G.BlitNamedFramebuffer(fb, fbSm_[i], 0, 0, a, b, 0, 0, c, d, GL_COLOR_BUFFER_BIT, GL_LINEAR);
        last = sm_[i];
        fb = fbSm_[i];
        a = c;
        b = d;
    }
    return last;
}

void Renderer::drawPoints(const float* m, int w, int h, const Camera& cam, const Look& L,
                          const std::function<void(int)>* cap) {
    points_ = 0;
    static const Pose still;
    auto go = [&](GLenum mode, int n) {
        if (!cap) {
            glDrawArrays(mode, 0, n);
            return;
        }
        G.BindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, tf_);
        G.BeginTransformFeedback(GL_POINTS);
        glDrawArrays(mode, 0, n);
        G.EndTransformFeedback();
        (*cap)(n);
    };
    auto common = [&](GLuint p, const Pose& P, float near_) {
        G.UseProgram(p);
        auto U = [p](const char* n) {
            return G.GetUniformLocation(p, n);
        };
        G.UniformMatrix4fv(U("uVP"), 1, 0, m);
        {
            const float* r = P.R;
            float q[16] = { r[0], r[3], r[6], 0, r[1],  r[4],  r[7],  0,
                            r[2], r[5], r[8], 0, P.t.x, P.t.y, P.t.z, 1 };
            G.UniformMatrix4fv(U("uPose"), 1, 0, q);
        }
        G.Uniform2f(U("uView"), (float)w, (float)h);
        G.Uniform1f(U("uProjY"), 1 / std::tan(cam.fov * .0174533f / 2));
        G.Uniform1i(U("uSizeMode"), L.sizeMode);
        G.Uniform1f(U("uSize"), L.sizeMode == 0 ? L.size : L.sizeMode == 1 ? L.sizeMm : L.sizePx);
        G.Uniform1f(U("uMinPx"), std::max(1.f, h / 1080.f * fine) * (L.sizeMode == 2 ? .5f : 1.f));
        G.Uniform1f(U("uFine"), fine);
        G.Uniform3f(U("uCropMin"), L.xmin, L.ymin, L.zmin);
        G.Uniform3f(U("uCropMax"), L.xmax, L.ymax, L.zmax);
        G.Uniform1f(U("uExposure"), L.exposure);
        G.Uniform1f(U("uContrast"), L.contrast);
        G.Uniform1f(U("uSat"), L.saturation);
        G.Uniform1i(U("uColorMode"), L.color);
        G.Uniform3f(U("uSolid"), L.solid[0], L.solid[1], L.solid[2]);
        G.Uniform3f(U("uGradA"), L.gradNear[0], L.gradNear[1], L.gradNear[2]);
        G.Uniform3f(U("uGradB"), L.gradFar[0], L.gradFar[1], L.gradFar[2]);
        G.Uniform1i(U("uTurbo"), L.turbo);
        G.Uniform1f(U("uDensity"), L.density);
        G.Uniform1f(U("uMirror"), L.mirror ? 1.f : 0.f);
        G.Uniform1i(U("uRound"), L.round && !L.crisp && !(L.surface && !cloudN_));
        G.Uniform1i(U("uCrisp"), L.crisp);
        G.Uniform1f(U("uFade"), L.fade);
        G.Uniform1f(U("uNear"), cloudN_ ? 1.4f : L.fadeAuto ? near_ : L.fadeStart);
        {
            V3 ey = cam.eye();
            if (L.mirror) {
                ey.x = -ey.x;
            }
            ey = P.inverse() * ey;
            G.Uniform3f(U("uEye"), ey.x, ey.y, ey.z);
        }
        G.Uniform1f(U("uOpacity"), L.opacity);
        G.Uniform1f(U("uSoft"), L.surface || L.crisp ? 0 : L.soft);
        return U;
    };
    if (mix > 0 && flowDirty_ && !cloudN_) {
        findMotion();
    }
    if (cloudN_) {
        auto U = common(cloudP_, still, 1);
        G.Uniform1f(U("uSpacing"), cloudSpacing_);
        G.BindVertexArray(cvao_);
        glDrawArrays(GL_POINTS, 0, cloudN_);
        points_ = cloudN_;
    } else if (points_on) {
        for (int which = 0; which < 2; which++) { // the Kinect, and a second one if there is one
            const In in = which ? b_ : In{ tDepth_,   tRay_,     tCol_,  tColor_,  tIR_, tBody_,
                                           hasDepth_, hasColor_, hasIR_, hasBody_, colW, colH };
            if (!in.hd || !(which ? show2 : show1)) {
                continue;
            }
            const Pose& P = which ? (pose2 ? *pose2 : still) : pose ? *pose : still;
            const float mix = which ? 0 : this->mix;
            const bool people = L.people && in.hb;
            auto U = common(pts_, P, which ? nearZ2 : nearZ);
            G.Uniform2f(U("uColSize"), in.cw, in.ch);
            G.Uniform1i(U("uUp"), L.points);
            G.Uniform1f(U("uEdge"), L.edge);
            G.Uniform1f(U("uShade"), L.shade);
            G.Uniform1f(U("uIrAmp"), L.irAmp);
            G.Uniform1f(U("uIrGamma"), L.irGamma);
            G.Uniform1i(U("uSurf"), L.surface);
            G.Uniform1f(U("uGap"), L.gap);
            G.Uniform1f(U("uScatter"), L.scatter);
            {
                V3 r, u, f = cam.forward();
                cam.axes(r, u);
                if (L.mirror) {
                    r.x = -r.x;
                    u.x = -u.x;
                    f.x = -f.x;
                }
                r = P.unrot(r);
                u = P.unrot(u);
                f = P.unrot(f);
                G.Uniform3f(U("uCamR"), r.x, r.y, r.z);
                G.Uniform3f(U("uCamU"), u.x, u.y, u.z);
                G.Uniform3f(U("uCamF"), f.x, f.y, f.z);
            }
            G.Uniform1f(U("uLightX"), L.mirror ? L.lightX : -L.lightX); /* side as seen on screen */
            G.Uniform1i(U("uHasBody"), in.hb);
            G.Uniform1f(U("uSmooth"), L.smooth);
            G.Uniform2f(U("uOff"), L.offX, L.offY);
            G.Uniform1i(U("uPeople"), people);
            G.Uniform1i(U("uHide"), L.hideUncolored);
            G.Uniform1i(U("uGhost"), L.noGhost);
            G.Uniform1i(U("uHasColor"), in.hc);
            G.Uniform1i(U("uHasIR"), in.hi);
            GLuint t[6] = { in.depth, in.ray, in.col, in.color, in.ir, in.body };
            for (int i = 0; i < 6; i++) {
                G.BindTextureUnit(i, t[i]);
            }
            G.BindTextureUnit(6, tNext_);
            G.BindTextureUnit(7, tField_);
            G.Uniform1f(U("uMix"), mix);
            G.Uniform1i(U("uReveal"), 0);
            const int n = DW * DH * (L.surface ? 1 : L.points);
            points_ += n;
            G.BindVertexArray(vao_);
            if (L.surface) {
                go(GL_TRIANGLES, 511 * 423 * 6);
            } else {
                go(GL_POINTS, n);
            }
            // What a moving subject uncovers only exists in the next frame, with that frame's own color,
            // infrared and people.
            if (mix > 0) {
                G.BindTextureUnit(0, tNext_);
                G.BindTextureUnit(6, tDepth_);
                if (nextC_) {
                    G.BindTextureUnit(3, tNextC_);
                }
                if (nextI_) {
                    G.BindTextureUnit(4, tNextI_);
                }
                if (nextB_) {
                    G.BindTextureUnit(5, tNextB_);
                }
                G.Uniform1i(U("uReveal"), 1);
                if (L.surface) {
                    go(GL_TRIANGLES, 511 * 423 * 6);
                } else {
                    go(GL_POINTS, n);
                }
            }
        }
    }
}

// The points of this moment as 3D data: the same shader, stopped before it draws.
void Renderer::capture(const Camera& cam, const Look& look, std::vector<CloudPoint>& out) {
    out.clear();
    Look L = look;
    L.surface = false;
    L.points = std::max(1, L.points);
    const size_t need = (size_t)DW * DH * L.points * 28;
    if (need > tfSize_) {
        if (tf_) {
            G.DeleteBuffers(1, &tf_);
        }
        G.CreateBuffers(1, &tf_);
        G.NamedBufferStorage(tf_, need, nullptr, kReadBack);
        tfSize_ = need;
    }
    std::vector<float> v;
    std::function<void(int)> take = [&](int n) {
        v.resize((size_t)n * 7);
        G.GetNamedBufferSubData(tf_, 0, (GLsizeiptr)n * 28, v.data());
        for (int i = 0; i < n; i++) {
            const float* p = &v[(size_t)i * 7];
            if (p[3] < .5f) {
                continue;
            }
            auto c = [](float x) {
                return (uint8_t)(std::max(0.f, std::min(1.f, x)) * 255 + .5f);
            };
            out.push_back({ p[0], p[1], p[2], c(p[4]), c(p[5]), c(p[6]) });
        }
    };
    float m[16];
    cam.matrix(1920 / 1080.f, m);
    glEnable(GL_RASTERIZER_DISCARD);
    drawPoints(m, 1920, 1080, cam, L, &take);
    glDisable(GL_RASTERIZER_DISCARD);
    G.BindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
}

void Renderer::draw(int w, int h, const Camera& cam, const Look& L, int msaa) {
    if (L.crisp && !L.surface) {
        msaa = 1; // antialiasing would smear single-pixel points
    }
    static GLint most = 0;
    if (!most) {
        GLint c = 0, d = 0;
        glGetIntegerv(0x910E, &c);
        glGetIntegerv(0x910F, &d);
        most = std::max(1, std::min(c, d));
    }
    msaa = std::min(msaa, (int)most); // GL_MAX_COLOR_ / DEPTH_TEXTURE_SAMPLES
    target(w, h, msaa);
    unsigned q = qi_++ % 4;
    if (qi_ > 4) {
        GLint av = 0;
        G.GetQueryObjectiv(q_[q], GL_QUERY_RESULT_AVAILABLE, &av);
        if (av) {
            GLuint64 n;
            G.GetQueryObjectui64v(q_[q], GL_QUERY_RESULT, &n);
            ms_ = ms_ * .9f + n * 1e-6f * .1f;
        }
    }
    G.BeginQuery(GL_TIME_ELAPSED, q_[q]);
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glEnable(GL_PROGRAM_POINT_SIZE);
    if (msaa > 1) {
        glEnable(GL_MULTISAMPLE);
        glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    } else {
        glDisable(GL_MULTISAMPLE);
        glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    }
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    G.BindFramebuffer(GL_FRAMEBUFFER, fbMs_);
    float cc[4] = { L.bg[0], L.bg[1], L.bg[2], 1 }, one = 1;
    if (alpha) {
        cc[0] = cc[1] = cc[2] = cc[3] = 0;
        if (msaa > 1) {
            glEnable(GL_SAMPLE_ALPHA_TO_ONE);
        }
    }
    G.ClearNamedFramebufferfv(fbMs_, GL_COLOR, 0, cc);
    G.ClearNamedFramebufferfv(fbMs_, GL_DEPTH, 0, &one);
    if (L.flat && !cloudN_ && hasDepth_) {
        glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        glDisable(GL_DEPTH_TEST);
        G.BindFramebuffer(GL_FRAMEBUFFER, fbOut_);
        G.UseProgram(img_);
        auto U = [&](const char* n) {
            return G.GetUniformLocation(img_, n);
        };
        G.BindTextureUnit(0, tDepth_);
        G.BindTextureUnit(3, tColor_);
        G.BindTextureUnit(4, tIR_);
        G.BindTextureUnit(5, tBody_);
        G.Uniform2f(U("uV"), (float)w, (float)h);
        G.Uniform2f(U("uPan"), pan[0], pan[1]);
        G.Uniform1f(U("uZoom"), zoom);
        G.Uniform1f(U("uIrAmp"), L.irAmp);
        G.Uniform1f(U("uIrGamma"), L.irGamma);
        G.Uniform1f(U("uExposure"), L.exposure);
        G.Uniform1f(U("uContrast"), L.contrast);
        G.Uniform1f(U("uSat"), L.saturation);
        G.Uniform1f(U("uMirror"), L.mirror ? 1.f : 0.f);
        G.Uniform1i(U("uColorMode"), L.color);
        G.Uniform1i(U("uHasColor"), hasColor_);
        G.Uniform1i(U("uHasIR"), hasIR_);
        G.Uniform1i(U("uHasBody"), hasBody_);
        G.Uniform3f(U("uBg"), L.bg[0], L.bg[1], L.bg[2]);
        G.Uniform1i(U("uAlpha"), alpha);
        glDisable(GL_SAMPLE_ALPHA_TO_ONE);
        G.BindVertexArray(vao_);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        points_ = 0;
        G.EndQuery(GL_TIME_ELAPSED);
        G.BindFramebuffer(GL_FRAMEBUFFER, 0);
        return;
    }
    const bool soft = L.soft > 0 && !L.surface &&
        !L.crisp; // light adds up where soft dots overlap (screen blend), so nothing hides anything
    if (soft) {
        glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        glEnable(GL_BLEND);
        G.BlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_COLOR, GL_ONE, GL_ONE);
        glDepthFunc(GL_ALWAYS);
    }
    float m[16];
    cam.matrix((float)w / h, m);
    if (under) {
        V3 e = cam.eye();
        under(m, e);
        glEnable(GL_DEPTH_TEST);
    }
    drawPoints(m, w, h, cam, L, nullptr);
    points_ = (long long)(points_ * std::min(1.f, L.density));
    glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    glDisable(GL_SAMPLE_ALPHA_TO_ONE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDepthFunc(GL_LESS);
    if (msaa > 1) {
        G.BlitNamedFramebuffer(fbMs_, fbRs_, 0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        G.BlitNamedFramebuffer(fbMs_, fbRs_, 0, 0, w, h, 0, 0, w, h, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    }
    G.BindFramebuffer(GL_FRAMEBUFFER, fbOut_);
    G.UseProgram(post_);
    G.BindTextureUnit(0, rsC_);
    G.BindTextureUnit(1, rsD_);
    G.Uniform1f(G.GetUniformLocation(post_, "uEdl"), L.edl);
    G.Uniform1f(G.GetUniformLocation(post_, "uH"), (float)h);
    G.Uniform1f(G.GetUniformLocation(post_, "uFringe"), L.fringe);
    G.Uniform1i(G.GetUniformLocation(post_, "uAlpha"), !alpha ? 0 : soft ? 3 : msaa > 1 ? 1 : 2);
    G.BindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (L.trail >
        0) { // afterimage: the brightest recent light, dying away over L.trail seconds of video time
        if (!tTrail_[0]) {
            for (int i = 0; i < 2; i++) {
                tTrail_[i] = tex(GL_RGBA16F, w, h, GL_NEAREST);
                G.NamedFramebufferTexture(fbTrail_[i], GL_COLOR_ATTACHMENT0, tTrail_[i], 0);
            }
        }
        int a = ti_, b = 1 - ti_;
        ti_ = b;
        G.UseProgram(trailP_);
        GLint k = G.GetUniformLocation(trailP_, "k");
        G.BindFramebuffer(GL_FRAMEBUFFER, fbTrail_[b]);
        G.BindTextureUnit(0, out_);
        G.BindTextureUnit(1, tTrail_[a]);
        G.Uniform1f(k, trailOk_ ? std::exp(-dt / L.trail) : 0.f);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        trailOk_ = true;
        G.BlitNamedFramebuffer(fbOut_, fbRs_, 0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        G.BindFramebuffer(GL_FRAMEBUFFER, fbOut_);
        G.BindTextureUnit(0, rsC_);
        G.BindTextureUnit(1, tTrail_[b]);
        G.Uniform1f(k, L.trailMix);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    } else {
        trailOk_ = false;
    }
    G.EndQuery(GL_TIME_ELAPSED);
    G.BindFramebuffer(GL_FRAMEBUFFER, 0);
}

// ---- static clouds: PLY (ascii / binary little-endian) and OBJ, e.g. Kinect Fusion exports ----
struct P {
    float x, y, z;
    uint8_t c[4];
};

bool Renderer::loadCloud(const std::string& path, std::string& err, V3& mid, float& rad) {
    std::vector<uint8_t> d;
    if (!plat::readFile(path, d)) {
        err = "Could not read the file (the limit for .ply/.obj is 2 GB).";
        return false;
    }
    d.push_back(0);
    std::vector<P> v;
    const char* s = (const char*)d.data();
    const char* end = s + d.size() - 1;
    if (!strncmp(s, "ply", 3)) {
        const char* hd = strstr(s, "end_header");
        if (!hd) {
            err = "Broken PLY header.";
            return false;
        }
        std::istringstream in(std::string(s, hd));
        std::string ln, fmt;
        size_t n = 0, skip = 0;
        bool vert = false, before = true;

        struct Pr {
            std::string t, n;
            int off;
        };

        std::vector<Pr> pr;
        int stride = 0;
        auto sz = [](const std::string& t) {
            return t == "char" || t == "uchar" || t == "int8" || t == "uint8"    ? 1
                : t == "short" || t == "ushort" || t == "int16" || t == "uint16" ? 2
                : t == "double" || t == "float64"                                ? 8
                                                                                 : 4;
        };
        while (std::getline(in, ln)) {
            std::istringstream l(ln);
            std::string k, a, b;
            l >> k >> a >> b;
            if (k == "format") {
                fmt = a;
            } else if (k == "element") {
                vert = a == "vertex";
                if (vert) {
                    n = strtoull(b.c_str(), 0, 10);
                    before = false;
                } else if (before) {
                    skip = 1;
                }
            } else if (k == "property" && vert) {
                if (a == "list") {
                    err = "Unsupported PLY layout.";
                    return false;
                }
                pr.push_back({ a, b, stride });
                stride += sz(a);
            }
        }
        if (skip || fmt == "binary_big_endian") {
            err = "Unsupported PLY layout (big-endian or unusual element order).";
            return false;
        }
        const char* p = strchr(hd, '\n');
        if (!p) {
            err = "Broken PLY header.";
            return false;
        }
        p++;
        int ix[6];
        const char* nm[6][2] = { { "x", "x" },   { "y", "y" },     { "z", "z" },
                                 { "red", "r" }, { "green", "g" }, { "blue", "b" } };
        for (int i = 0; i < 6; i++) {
            ix[i] = -1;
            for (int j = 0; j < (int)pr.size(); j++) {
                if (pr[j].n == nm[i][0] || pr[j].n == nm[i][1] ||
                    (i > 2 && pr[j].n == std::string("diffuse_") + nm[i][0])) {
                    ix[i] = j;
                }
            }
        }
        if (ix[0] < 0 || ix[1] < 0 || ix[2] < 0) {
            err = "This PLY has no x/y/z.";
            return false;
        }
        bool rgb = ix[3] >= 0 && ix[4] >= 0 && ix[5] >= 0;
        std::vector<double> val(pr.size());
        v.reserve(std::min<size_t>(n, d.size() / 4));
        for (size_t i = 0; i < n; i++) {
            if (fmt == "ascii") {
                char* e;
                bool ok = true;
                for (auto& x : val) {
                    x = strtod(p, &e);
                    if (e == p) {
                        ok = false;
                        break;
                    }
                    p = e;
                }
                if (!ok) {
                    break;
                }
                const char* q = strchr(p, '\n');
                p = q ? q + 1 : end;
            } else {
                if (p + stride > end) {
                    break;
                }
                for (size_t j = 0; j < pr.size(); j++) {
                    const char* q = p + pr[j].off;
                    const std::string& t = pr[j].t;
                    auto rd = [&](auto z) {
                        memcpy(&z, q, sizeof z);
                        return (double)z;
                    };
                    val[j] = t == "float" || t == "float32" ? rd(0.f)
                        : t == "double" || t == "float64"   ? rd(0.)
                        : t == "uchar" || t == "uint8"      ? rd(uint8_t(0))
                        : t == "char" || t == "int8"        ? rd(int8_t(0))
                        : t == "ushort" || t == "uint16"    ? rd(uint16_t(0))
                        : t == "short" || t == "int16"      ? rd(int16_t(0))
                        : t == "uint" || t == "uint32"      ? rd(uint32_t(0))
                                                            : rd(int32_t(0));
                }
                p += stride;
            }
            P o{ (float)val[ix[0]], (float)val[ix[1]], (float)val[ix[2]], { 220, 225, 235, 255 } };
            if (rgb) {
                for (int c = 0; c < 3; c++) {
                    double x = val[ix[3 + c]];
                    if (pr[ix[3 + c]].t[0] == 'f' || pr[ix[3 + c]].t[0] == 'd') {
                        x *= 255;
                    }
                    o.c[c] = (uint8_t)std::max(0., std::min(255., x));
                }
            }
            if (std::isfinite(o.x) && std::isfinite(o.y) && std::isfinite(o.z)) {
                v.push_back(o);
            }
        }
    } else {
        for (const char* p = s; p < end;) {
            if (p[0] == 'v' && (p[1] == ' ' || p[1] == '\t')) {
                float x[6];
                int n = 0;
                const char* q = p + 2;
                const char* nl = strchr(q, '\n');
                char* e;
                while (n < 6) {
                    float f = strtof(q, &e);
                    if (e == q || (nl && e > nl)) {
                        break;
                    }
                    x[n++] = f;
                    q = e;
                }
                if (n >= 3) {
                    P o{ x[0], x[1], x[2], { 220, 225, 235, 255 } };
                    if (n == 6) {
                        for (int c = 0; c < 3; c++) {
                            o.c[c] = (uint8_t)std::max(0.f, std::min(255.f, x[3 + c] * 255));
                        }
                    }
                    v.push_back(o);
                }
            }
            const char* q = strchr(p, '\n');
            if (!q) {
                break;
            }
            p = q + 1;
        }
    }
    if (v.empty()) {
        err = "No points were found in this file.";
        return false;
    }
    std::vector<float> a[3];
    size_t st = std::max<size_t>(1, v.size() / 100000);
    for (size_t i = 0; i < v.size(); i += st) {
        a[0].push_back(v[i].x);
        a[1].push_back(v[i].y);
        a[2].push_back(v[i].z);
    }
    float lo[3], hi[3];
    for (int i = 0; i < 3; i++) {
        std::sort(a[i].begin(), a[i].end());
        lo[i] = a[i][a[i].size() / 100];
        hi[i] = a[i][a[i].size() - 1 - a[i].size() / 100];
    }
    mid = { (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2 };
    rad = std::max(1e-4f,
                   std::sqrt((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) +
                             (hi[2] - lo[2]) * (hi[2] - lo[2])) /
                       2);
    // Files come in m, mm or arbitrary units: bring everything to a ~1 m radius around 2.2 m so the camera
    // controls feel the same.
    float k = rad > 0 ? 1.f / rad : 1;
    for (auto& p : v) {
        p.x = (p.x - mid.x) * k;
        p.y = (p.y - mid.y) * k;
        p.z = (p.z - mid.z) * k + 2.2f;
    }
    mid = { 0, 0, 2.2f };
    rad = 1;
    cloudSpacing_ = 2.2f / std::sqrt((float)v.size());
    if (cvbo_) {
        G.DeleteBuffers(1, &cvbo_);
        G.DeleteVertexArrays(1, &cvao_);
    }
    G.CreateBuffers(1, &cvbo_);
    G.NamedBufferStorage(cvbo_, v.size() * sizeof(P), v.data(), 0);
    G.CreateVertexArrays(1, &cvao_);
    G.VertexArrayVertexBuffer(cvao_, 0, cvbo_, 0, sizeof(P));
    G.EnableVertexArrayAttrib(cvao_, 0);
    G.VertexArrayAttribFormat(cvao_, 0, 3, GL_FLOAT, GL_FALSE, 0);
    G.VertexArrayAttribBinding(cvao_, 0, 0);
    G.EnableVertexArrayAttrib(cvao_, 1);
    G.VertexArrayAttribFormat(cvao_, 1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 12);
    G.VertexArrayAttribBinding(cvao_, 1, 0);
    cloudN_ = (int)v.size();
    return true;
}

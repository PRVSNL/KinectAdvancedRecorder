#include "scan.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>
#define VOLUME                                                                                               \
    "layout(binding=0) uniform sampler3D tVol; uniform vec3 uOrg; uniform float uSize,uCell,uTrunc;\n"       \
    "vec2 S(vec3 p){ return textureLod(tVol,(p-uOrg)/uSize,0).rg; }\n"                                       \
    "bool enter(vec3 o,vec3 d,out float a,out float b){ vec3 "                                               \
    "i=1./"                                                                                                  \
    "(d+vec3(equal(d,vec3(0)))*1e-9),x=(uOrg+uCell-o)*i,y=(uOrg+uSize-uCell-o)*i,l=min(x,y),h=max(x,y); "    \
    "a=max(max(l.x,l.y),max(l.z,.05)); b=min(h.x,min(h.y,h.z)); return a<b; }\n"                             \
    "bool hit(vec3 o,vec3 d,out vec3 p){ float a,b; if(!enter(o,d,a,b)) return false; float "                \
    "L=length(d),t=a,pv=1.,pt=a; bool had=false; for(int i=0;i<900&&t<b;i++){ vec2 s=S(o+d*t); bool "        \
    "ok=s.y>.4; if(ok&&had&&pv>0.&&s.x<=0.){ float u=pt+(t-pt)*pv/(pv-s.x); vec2 q=S(o+d*u); p=o+d*u; "      \
    "return q.y>.4; } had=ok; pv=s.x; pt=t; t+=max(uCell*.7,ok&&s.x>0.?s.x*uTrunc*.8:uCell*.9)/L; } return " \
    "false; }\n"                                                                                             \
    "vec3 grad(vec3 p){ float e=uCell; vec3 "                                                                \
    "g=vec3(S(p+vec3(e,0,0)).x-S(p-vec3(e,0,0)).x,S(p+vec3(0,e,0)).x-S(p-vec3(0,e,0)).x,S(p+vec3(0,0,e)).x-" \
    "S(p-vec3(0,0,e)).x); float l=length(g); return l>1e-6?g/l:vec3(0); }\n"
static const char* CS_INTEG = R"(#version 450 core
layout(local_size_x = 8, local_size_y = 8, local_size_z = 4) in;
layout(rg16f, binding = 0) uniform image3D v;
layout(rgba8, binding = 1) uniform image3D vc;
layout(binding = 0) uniform usampler2D tDepth;
layout(binding = 1) uniform sampler2D tInv;
layout(binding = 2) uniform sampler2D tColor;
layout(binding = 3) uniform sampler2D tMap;
uniform vec3 uOrg, uT;
uniform mat3 uR;
uniform float uCell, uTrunc, uSpan;
uniform int uHasColor;
uniform vec2 uColSize;

vec3 yuy2(ivec2 p) {
    vec4 t = texelFetch(tColor, ivec2(p.x >> 1, p.y), 0);
    float y = (p.x & 1) == 0 ? t.r : t.b, u = t.g - .501961, w = t.a - .501961;
    return clamp(vec3(y + 1.568648 * w, y - .186593 * u - .466296 * w, y + 1.848352 * u), 0, 1);
}

void main() {
    ivec3 g = ivec3(gl_GlobalInvocationID), N = imageSize(v);
    if (any(greaterThanEqual(g, N))) {
        return;
    }
    vec3 p = uR * (uOrg + (vec3(g) + .5) * uCell - uT);
    if (p.z < .3) {
        return;
    }
    vec2 q = p.xy / p.z;
    if (any(greaterThan(abs(q), vec2(uSpan * .99)))) {
        return;
    }
    vec2 I = vec2(textureSize(tInv, 0));
    vec2 px = textureLod(tInv, ((q / uSpan + 1.) * .5 * (I - 1.) + .5) / I, 0).rg;
    ivec2 c = ivec2(floor(px + .5));
    if (any(lessThan(c, ivec2(1))) || any(greaterThan(c, ivec2(510, 422)))) {
        return;
    }
    int di = int(texelFetch(tDepth, c, 0).r);
    if (di == 0) {
        return;
    }
    float d = float(di) * .001;
    int lim = 20 + di / 60;
    for (int k = 0; k < 4; k++) {
        ivec2 o = k == 0 ? ivec2(1, 0) : k == 1 ? ivec2(-1, 0) : k == 2 ? ivec2(0, 1) : ivec2(0, -1);
        int n = int(texelFetch(tDepth, c + o, 0).r);
        if (n == 0 || abs(n - di) > lim) {
            return;
        }
    } // edges are unreliable
    float s = d - p.z;
    if (s < -uTrunc) {
        return;
    }
    float f = min(1., s / uTrunc), w = clamp(1. / (d * d), .15, 2.);
    vec2 o = imageLoad(v, g).rg;
    float W = min(o.y + w, 120.);
    imageStore(v, g, vec4((o.x * o.y + f * w) / (o.y + w), W, 0, 0));
    if (uHasColor != 0 && abs(s) < uTrunc * .7) {
        vec4 k = texelFetch(tMap, c, 0);
        vec2 q2 = k.xy + k.zw / d + .5;
        if (all(greaterThanEqual(q2, vec2(0))) && all(lessThan(q2, uColSize))) {
            vec3 col = yuy2(ivec2(q2));
            vec4 a = imageLoad(vc, g);
            float m = a.a * 255., r = 1. / (min(m, 40.) + 1.);
            imageStore(vc, g, vec4(mix(a.rgb, col, m < .5 ? 1. : max(r, .03)), min(m + 1., 255.) / 255.));
        }
    }
}
)";
#ifndef KAR_MAC
static const char* CS_CAST =
    "#version 450 core\nlayout(local_size_x=8,local_size_y=8) in; layout(rgba32f,binding=0) writeonly "
    "uniform image2D oP; layout(rgba32f,binding=1) writeonly uniform image2D oN; layout(binding=1) uniform "
    "sampler2D tRay; uniform mat3 uR; uniform vec3 uT;\n" VOLUME
    "void main(){ ivec2 g=ivec2(gl_GlobalInvocationID.xy); if(any(greaterThanEqual(g,imageSize(oP)))) "
    "return; vec2 r=texelFetch(tRay,g*2,0).rg; vec3 p,d=uR*vec3(r,1); vec4 a=vec4(0),b=vec4(0); "
    "if(hit(uT,d,p)){ vec3 n=grad(p); if(dot(n,n)>.1){ a=vec4(p,1); b=vec4(n,1); } } imageStore(oP,g,a); "
    "imageStore(oN,g,b); }\n";
#endif
#ifdef KAR_MAC
static const char* VS_WHOLE =
    "#version 450 core\nvoid main() { gl_Position = vec4(gl_VertexID == 1 ? 3 : -1, "
    "gl_VertexID == 2 ? 3 : -1, 0, 1); }";
static const char* FS_CAST =
    "#version 450 core\nlayout(location=0) out vec4 oP; layout(location=1) out vec4 oN; layout(binding=1) "
    "uniform "
    "sampler2D tRay; uniform mat3 uR; uniform vec3 uT;\n" VOLUME
    "void main(){ ivec2 g=ivec2(gl_FragCoord.xy); vec2 r=texelFetch(tRay,g*2,0).rg; vec3 p,d=uR*vec3(r,1); "
    "oP=vec4(0); oN=vec4(0); if(hit(uT,d,p)){ vec3 n=grad(p); if(dot(n,n)>.1){ oP=vec4(p,1); oN=vec4(n,1); } "
    "} }\n";

// The same averaging as a pixel shader. It cannot change the volume it reads, so it writes a second one,
// slice by slice, and the two swap places afterwards.
static std::string integratePixels() {
    std::string s = CS_INTEG;
    auto swap = [&](const std::string& a, const std::string& b) {
        for (size_t i; (i = s.find(a)) != std::string::npos;) {
            s.replace(i, a.size(), b);
        }
    };
    swap("layout(local_size_x = 8, local_size_y = 8, local_size_z = 4) in;",
         "layout(location = 0) out vec2 outV;\nlayout(location = 1) out vec4 outC;\nuniform int uLayer;");
    swap("layout(rg16f, binding = 0) uniform image3D v;", "layout(binding = 4) uniform sampler3D v;");
    swap("layout(rgba8, binding = 1) uniform image3D vc;", "layout(binding = 5) uniform sampler3D vc;");
    swap("ivec3 g = ivec3(gl_GlobalInvocationID), N = imageSize(v);",
         "ivec3 g = ivec3(ivec2(gl_FragCoord.xy), uLayer), N = textureSize(v, 0);\n"
         "    outV = texelFetch(v, g, 0).rg;\n    outC = texelFetch(vc, g, 0);");
    swap("vec2 o = imageLoad(v, g).rg;", "vec2 o = outV;");
    swap("imageStore(v, g, vec4((o.x * o.y + f * w) / (o.y + w), W, 0, 0));",
         "outV = vec2((o.x * o.y + f * w) / (o.y + w), W);");
    swap("vec4 a = imageLoad(vc, g);", "vec4 a = outC;");
    swap("imageStore(vc, g, vec4(", "outC = (vec4(");
    return s;
}
#endif
static const char* VS_VIEW = "#version 450 core\nout vec2 q; void main(){ "
                             "q=vec2(gl_VertexID==1?3:-1,gl_VertexID==2?3:-1); gl_Position=vec4(q,0,1); }";
static const char* FS_VIEW =
    "#version 450 core\nin vec2 q; out vec4 o; layout(depth_any) out float gl_FragDepth; layout(binding=1) "
    "uniform sampler3D tCol; uniform mat4 uVP,uInv; uniform vec3 uEye; uniform float uMir; uniform int "
    "uLook;\n" VOLUME
    "void main(){ vec4 f=uInv*vec4(q,1,1); vec3 d=normalize(f.xyz/f.w-uEye),e=uEye; d.x*=uMir; e.x*=uMir; "
    "vec3 p; if(!hit(e,d,p)) discard; vec3 n=grad(p); float l=max(dot(n,-d),0.); vec3 "
    "h=normalize(-d+vec3(.35*uMir,.7,0)); float s=.25+.6*l+.25*max(dot(n,h),0.); vec3 c=vec3(.78,.76,.73);\n"
    " if(uLook==0){ vec4 k=textureLod(tCol,(p-uOrg)/uSize,0); if(k.a>.002) c=k.rgb*1.05; s=.55+.5*l; } "
    "if(uLook==2){ c=n*.5+.5; s=1.; } o=vec4(c*s,1); vec3 m=p; m.x*=uMir; vec4 z=uVP*vec4(m,1); "
    "gl_FragDepth=clamp(z.z/z.w*.5+.5,0,1); }\n";

const char* Scanner::init() {
    static std::string err;
#ifdef KAR_MAC
    integ_ = buildProgram(VS_WHOLE, integratePixels().c_str(), 0, err);
    cast_ = buildProgram(VS_WHOLE, FS_CAST, 0, err);
#else
    integ_ = buildProgram(0, 0, CS_INTEG, err);
    cast_ = buildProgram(0, 0, CS_CAST, err);
#endif
    view_ = buildProgram(VS_VIEW, FS_VIEW, 0, err);
    if (!err.empty()) {
        return err.c_str();
    }
    auto t = [](GLenum f, int w, int h, GLenum fl) {
        GLuint x;
        G.CreateTextures(GL_TEXTURE_2D, 1, &x);
        G.TextureStorage2D(x, 1, f, w, h);
        G.TextureParameteri(x, GL_TEXTURE_MIN_FILTER, fl);
        G.TextureParameteri(x, GL_TEXTURE_MAG_FILTER, fl);
        G.TextureParameteri(x, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        G.TextureParameteri(x, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return x;
    };
    tInv_ = t(GL_RG32F, Inverse::N, Inverse::N, GL_LINEAR);
    tRay_ = t(GL_RG32F, DW, DH, GL_NEAREST);
    mapP_ = t(GL_RGBA32F, Surface::W, Surface::H, GL_NEAREST);
    mapN_ = t(GL_RGBA32F, Surface::W, Surface::H, GL_NEAREST);
    G.CreateVertexArrays(1, &vao_);
    return nullptr;
}

void Scanner::setCalib(const Calib& c) {
    cal_ = c;
    inv_.build(c);
    G.TextureSubImage2D(tInv_, 0, 0, 0, Inverse::N, Inverse::N, GL_RG, GL_FLOAT, inv_.px.data());
    G.TextureSubImage2D(tRay_, 0, 0, 0, DW, DH, GL_RG, GL_FLOAT, c.ray.data());
}

bool Scanner::start(const ScanSetup& s) {
    static const int N[] = { 128, 256, 384 };
    clear();
    n_ = N[std::max(0, std::min(2, s.detail))];
    if (!plat::env("KC_SCAN_N").empty()) {
        n_ = atoi(plat::env("KC_SCAN_N").c_str());
    }
    size_ = s.size;
    c_ = { s.side, s.height, s.distance };
    org_ = c_ - V3{ size_, size_, size_ } * .5f;
    trunc_ = std::max(4 * cell(), .008f);
    color_ = s.color;
    still_ = s.still;
    while (glGetError()) {
    }
    auto t = [&](GLenum f) {
        GLuint x;
        G.CreateTextures(GL_TEXTURE_3D, 1, &x);
        G.TextureStorage3D(x, 1, f, n_, n_, n_);
        G.TextureParameteri(x, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        G.TextureParameteri(x, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        for (GLenum w : { GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R }) {
            G.TextureParameteri(x, w, GL_CLAMP_TO_EDGE);
        }
        return x;
    };
    vol_ = t(GL_RG16F);
    colV_ = t(GL_RGBA8);
#ifdef KAR_MAC
    nextVol_ = t(GL_RG16F);
    nextColV_ = t(GL_RGBA8);
#endif
    if (glGetError()) {
        clear();
        return false;
    }
    float e[2] = { 1, 0 };
    uint8_t z[4] = {};
#ifdef KAR_MAC
    {
        PixelPass pass(n_, n_);
        const float empty[4] = { e[0], e[1], 0, 0 }, black[4] = {};
        for (int i = 0; i < n_; i++) {
            pass.into({ vol_, colV_ }, i);
            glClearBufferfv(GL_COLOR, 0, empty);
            glClearBufferfv(GL_COLOR, 1, black);
        }
        (void)z;
    }
#else
    G.ClearTexImage(vol_, 0, GL_RG, GL_FLOAT, e);
    G.ClearTexImage(colV_, 0, GL_RGBA, GL_UNSIGNED_BYTE, z);
#endif
    pose_ = vel_ = Pose();
    used_ = lost_ = 0;
    fit_ = 0;
    state_ = Scanning;
    return true;
}

void Scanner::clear() {
    if (vol_) {
        glDeleteTextures(1, &vol_);
        glDeleteTextures(1, &colV_);
        vol_ = colV_ = 0;
        glDeleteTextures(1, &nextVol_);
        glDeleteTextures(1, &nextColV_);
        nextVol_ = nextColV_ = 0;
    }
    state_ = Off;
    used_ = lost_ = 0;
}

// our matrices are stored by rows
static void mat3(GLuint p, const char* n, const float* R, bool transpose) {
    G.UniformMatrix3fv(G.GetUniformLocation(p, n), 1, transpose ? GL_FALSE : GL_TRUE, R);
}

void Scanner::integrate(GLuint d, GLuint col, GLuint map, bool hc) {
    G.UseProgram(integ_);
    auto U = [&](const char* n) {
        return G.GetUniformLocation(integ_, n);
    };
    G.Uniform3f(U("uOrg"), org_.x, org_.y, org_.z);
    G.Uniform3f(U("uT"), pose_.t.x, pose_.t.y, pose_.t.z);
    mat3(integ_, "uR", pose_.R, true);
    G.Uniform1f(U("uCell"), cell());
    G.Uniform1f(U("uTrunc"), trunc_);
    G.Uniform1f(U("uSpan"), inv_.span);
    G.Uniform1i(U("uHasColor"), hc && color_);
    G.Uniform2f(U("uColSize"), cal_.cw, cal_.ch);
#ifndef KAR_MAC
    G.BindImageTexture(0, vol_, 0, GL_TRUE, 0, GL_READ_WRITE, GL_RG16F);
    G.BindImageTexture(1, colV_, 0, GL_TRUE, 0, GL_READ_WRITE, GL_RGBA8);
#endif
    G.BindTextureUnit(0, d);
    G.BindTextureUnit(1, tInv_);
    G.BindTextureUnit(2, col);
    G.BindTextureUnit(3, map);
#ifdef KAR_MAC
    G.BindTextureUnit(4, vol_);
    G.BindTextureUnit(5, colV_);
    {
        PixelPass pass(n_, n_);
        for (int i = 0; i < n_; i++) {
            pass.into({ nextVol_, nextColV_ }, i);
            G.Uniform1i(U("uLayer"), i);
            pass.run();
        }
    }
    std::swap(vol_, nextVol_);
    std::swap(colV_, nextColV_);
#else
    G.DispatchCompute((n_ + 7) / 8, (n_ + 7) / 8, (n_ + 3) / 4);
    G.MemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT |
                    GL_TEXTURE_UPDATE_BARRIER_BIT);
#endif
    used_++;
}

void Scanner::predict() {
    G.UseProgram(cast_);
    auto U = [&](const char* n) {
        return G.GetUniformLocation(cast_, n);
    };
    G.Uniform3f(U("uOrg"), org_.x, org_.y, org_.z);
    G.Uniform1f(U("uSize"), size_);
    G.Uniform1f(U("uCell"), cell());
    G.Uniform1f(U("uTrunc"), trunc_);
    G.Uniform3f(U("uT"), pose_.t.x, pose_.t.y, pose_.t.z);
    mat3(cast_, "uR", pose_.R, false);
    G.BindTextureUnit(0, vol_);
    G.BindTextureUnit(1, tRay_);
#ifdef KAR_MAC
    {
        PixelPass pass(Surface::W, Surface::H);
        pass.into({ mapP_, mapN_ });
        pass.run();
    }
#else
    G.BindImageTexture(0, mapP_, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
    G.BindImageTexture(1, mapN_, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA32F);
    G.DispatchCompute((Surface::W + 7) / 8, (Surface::H + 7) / 8, 1);
    G.MemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
#endif
    const int m = Surface::W * Surface::H;
    std::vector<float> a(m * 4), b(m * 4);
    G.GetTextureImage(mapP_, 0, GL_RGBA, GL_FLOAT, (GLsizei)(a.size() * 4), a.data());
    G.GetTextureImage(mapN_, 0, GL_RGBA, GL_FLOAT, (GLsizei)(b.size() * 4), b.data());
    model_.p.assign(m, V3());
    model_.n.assign(m, V3());
    for (int i = 0; i < m; i++) {
        if (a[i * 4 + 3] > .5f) {
            model_.p[i] = { a[i * 4], a[i * 4 + 1], a[i * 4 + 2] };
            model_.n[i] = { b[i * 4], b[i * 4 + 1], b[i * 4 + 2] };
        }
    }
}

void Scanner::frame(const uint16_t* d, GLuint td, GLuint tc, GLuint tm, bool hc) {
    if (state_ != Scanning || !vol_) {
        return;
    }
    // When nothing moves there is nothing to line up, and the frames simply average out.
    if (used_ > 0 && !still_) {
        cur_.fromDepth(d, cal_, .4f, 6);
        predict();
        V3 lo = org_ - V3{ .03f, .03f, .03f }, hi = org_ + V3{ size_ + .03f, size_ + .03f, size_ + .03f };
        std::function<bool(V3)> in = [&](V3 p) {
            return p.x > lo.x && p.y > lo.y && p.z > lo.z && p.x < hi.x && p.y < hi.y && p.z < hi.z;
        };
        // Try several starting guesses, first tight and then wide, and keep the one that fits best.
        const float reach = std::max(.05f, size_ * .12f);
        Pose best = pose_;
        IcpResult rb;
        float score = -1;
        const Pose g[3] = { pose_ * vel_, pose_, pose_ * vel_ * vel_ };
        for (int k = 0; k < 6; k++) {
            Pose p = g[k % 3];
            IcpResult r = align(cur_, model_, pose_, inv_, p, k < 3 ? reach : reach * 2, &in);
            float q = r.ok ? r.inliers - r.error * 25 : -1;
            if (q > score) {
                score = q;
                rb = r;
                best = p;
            }
            if (rb.inliers > .85f && rb.error < .004f) {
                break;
            }
        }
        Pose v = pose_.inverse() * best, change = vel_.inverse() * v;
        float moved = std::sqrt(v.t.x * v.t.x + v.t.y * v.t.y + v.t.z * v.t.z);
        fit_ = rb.inliers;
        // Do not smear a bad guess into the model: it must fit well, and a sudden change of direction must
        // fit very well.
        const bool jerk = lost_ == 0 && used_ > 3 && change.angle() > 6;
        if (!rb.ok || rb.inliers < (jerk ? .85f : .6f) || rb.error > .008f || v.angle() > 14 ||
            moved > .25f) {
            lost_++;
            vel_ = Pose();
            return;
        }
        bool back = lost_ > 0;
        lost_ = 0;
        vel_ = back ? Pose() : v;
        pose_ = best;
        if (rb.inliers < .7f) {
            return;
        }
    }
    integrate(td, tc, tm, hc);
}

static void invert(const float* m, float* o) {
    double a[4][8];
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            a[r][c] = m[c * 4 + r];
            a[r][c + 4] = r == c;
        }
    }
    for (int i = 0; i < 4; i++) {
        int p = i;
        for (int r = i; r < 4; r++) {
            if (std::fabs(a[r][i]) > std::fabs(a[p][i])) {
                p = r;
            }
        }
        for (int c = 0; c < 8; c++) {
            std::swap(a[i][c], a[p][c]);
        }
        double d = a[i][i];
        for (int c = 0; c < 8; c++) {
            a[i][c] /= d;
        }
        for (int r = 0; r < 4; r++) {
            if (r != i) {
                double f = a[r][i];
                for (int c = 0; c < 8; c++) {
                    a[r][c] -= f * a[i][c];
                }
            }
        }
    }
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            o[c * 4 + r] = (float)a[r][c + 4];
        }
    }
}

void Scanner::draw(const float* vp, V3 e, bool mirror, int look) {
    if (!vol_ || !used_) {
        return;
    }
    float iv[16];
    invert(vp, iv);
    G.UseProgram(view_);
    auto U = [&](const char* n) {
        return G.GetUniformLocation(view_, n);
    };
    G.UniformMatrix4fv(U("uVP"), 1, 0, vp);
    G.UniformMatrix4fv(U("uInv"), 1, 0, iv);
    G.Uniform3f(U("uEye"), e.x, e.y, e.z);
    G.Uniform1f(U("uMir"), mirror ? -1.f : 1.f);
    G.Uniform1i(U("uLook"), look);
    G.Uniform3f(U("uOrg"), org_.x, org_.y, org_.z);
    G.Uniform1f(U("uSize"), size_);
    G.Uniform1f(U("uCell"), cell());
    G.Uniform1f(U("uTrunc"), trunc_);
    G.BindTextureUnit(0, vol_);
    G.BindTextureUnit(1, colV_);
    G.BindVertexArray(vao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

bool Scanner::read(std::vector<float>& tw, std::vector<uint8_t>& c) {
    if (!vol_ || !used_) {
        return false;
    }
    size_t m = (size_t)n_ * n_ * n_;
    tw.resize(m * 2);
    c.resize(m * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    G.MemoryBarrier(GL_TEXTURE_UPDATE_BARRIER_BIT);
    if (m * 8 > 0x7FFFFFFF) {
        return false;
    }
    G.GetTextureImage(vol_, 0, GL_RG, GL_FLOAT, (GLsizei)(m * 8), tw.data());
    G.GetTextureImage(colV_, 0, GL_RGBA, GL_UNSIGNED_BYTE, (GLsizei)(m * 4), c.data());
    return true;
}

// Surface nets: one point per cell that the surface crosses, joined by squares.
Mesh Scanner::extract(const std::vector<float>& tw, const std::vector<uint8_t>& col, int n, V3 org,
                      float cell, bool big, int smooth) {
    Mesh m;
    const size_t N = n;
    std::vector<int32_t> id(N * N * N, -1);
    auto at = [&](int x, int y, int z) {
        return ((size_t)z * N + y) * N + x;
    };
    const float need = 1.2f;
    for (int z = 0; z + 1 < n; z++) {
        for (int y = 0; y + 1 < n; y++) {
            for (int x = 0; x + 1 < n; x++) {
                float d[8];
                int neg = 0;
                bool ok = true;
                for (int k = 0; k < 8; k++) {
                    size_t q = at(x + (k & 1), y + (k >> 1 & 1), z + (k >> 2));
                    if (tw[q * 2 + 1] < need) {
                        ok = false;
                        break;
                    }
                    d[k] = tw[q * 2];
                    neg += d[k] < 0;
                }
                if (!ok || !neg || neg == 8) {
                    continue;
                }
                V3 s;
                int c = 0;
                static const int E[12][2] = { { 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 7 }, { 0, 2 }, { 1, 3 },
                                              { 4, 6 }, { 5, 7 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
                for (auto& e : E) {
                    float a = d[e[0]], b = d[e[1]];
                    if ((a < 0) == (b < 0)) {
                        continue;
                    }
                    float t = a / (a - b);
                    V3 p{ (float)(e[0] & 1), (float)(e[0] >> 1 & 1), (float)(e[0] >> 2) },
                        q{ (float)(e[1] & 1), (float)(e[1] >> 1 & 1), (float)(e[1] >> 2) };
                    s = s + p + (q - p) * t;
                    c++;
                }
                s = s * (1.f / c);
                V3 g{ d[1] + d[3] + d[5] + d[7] - d[0] - d[2] - d[4] - d[6],
                      d[2] + d[3] + d[6] + d[7] - d[0] - d[1] - d[4] - d[5],
                      d[4] + d[5] + d[6] + d[7] - d[0] - d[1] - d[2] - d[3] };
                float l = std::sqrt(g.x * g.x + g.y * g.y + g.z * g.z);
                if (l > 0) {
                    g = g * (1 / l);
                }
                float rgb[3] = {}, w = 0;
                for (int k = 0; k < 8; k++) {
                    size_t q = at(x + (k & 1), y + (k >> 1 & 1), z + (k >> 2));
                    float a = col[q * 4 + 3];
                    if (!a) {
                        continue;
                    }
                    a = std::min(a, 20.f) / (.1f + std::fabs(d[k]));
                    for (int j = 0; j < 3; j++) {
                        rgb[j] += a * col[q * 4 + j];
                    }
                    w += a;
                }
                id[at(x, y, z)] = (int32_t)m.v.size();
                m.v.push_back(org + (V3{ (float)x, (float)y, (float)z } + s + V3{ .5f, .5f, .5f }) * cell);
                m.n.push_back(g);
                for (int j = 0; j < 3; j++) {
                    m.c.push_back(w > 0 ? (uint8_t)(rgb[j] / w + .5f) : 200);
                }
            }
        }
    }
    for (int z = 1; z + 1 < n; z++) {
        for (int y = 1; y + 1 < n; y++) {
            for (int x = 1; x + 1 < n; x++) {
                size_t o = at(x, y, z);
                if (tw[o * 2 + 1] < need) {
                    continue;
                }
                bool a = tw[o * 2] < 0;
                for (int ax = 0; ax < 3; ax++) {
                    size_t p = at(x + (ax == 0), y + (ax == 1), z + (ax == 2));
                    if (tw[p * 2 + 1] < need || (tw[p * 2] < 0) == a) {
                        continue;
                    }
                    int u[3] = {}, v[3] = {};
                    u[(ax + 1) % 3] = 1;
                    v[(ax + 2) % 3] = 1;
                    int32_t q[4] = { id[at(x - u[0] - v[0], y - u[1] - v[1], z - u[2] - v[2])],
                                     id[at(x - v[0], y - v[1], z - v[2])], id[o],
                                     id[at(x - u[0], y - u[1], z - u[2])] };
                    if (q[0] < 0 || q[1] < 0 || q[2] < 0 || q[3] < 0) {
                        continue;
                    }
                    if (!a) {
                        std::swap(q[1], q[3]);
                    }
                    for (int k : { 0, 1, 2, 0, 2, 3 }) {
                        m.i.push_back(q[k]);
                    }
                }
            }
        }
    }
    std::vector<int32_t>().swap(id);
    // Drop crumbs: loose pieces that are tiny next to the main one.
    std::vector<uint32_t> p(m.v.size());
    std::iota(p.begin(), p.end(), 0);
    auto root = [&](uint32_t a) {
        while (p[a] != a) {
            a = p[a] = p[p[a]];
        }
        return a;
    };
    for (size_t k = 0; k < m.i.size(); k += 3) {
        uint32_t a = root(m.i[k]);
        p[root(m.i[k + 1])] = a;
        p[root(m.i[k + 2])] = a;
    }
    std::vector<uint32_t> cnt(m.v.size());
    for (size_t k = 0; k < m.i.size(); k += 3) {
        cnt[root(m.i[k])]++;
    }
    uint32_t top = 0;
    for (auto k : cnt) {
        top = std::max(top, k);
    }
    uint32_t lim = big ? top : std::max(30u, top / 50);
    std::vector<int32_t> map(m.v.size(), -1);
    Mesh r;
    for (size_t k = 0; k < m.i.size(); k += 3) {
        if (cnt[root(m.i[k])] < lim) {
            continue;
        }
        for (int j = 0; j < 3; j++) {
            uint32_t a = m.i[k + j];
            if (map[a] < 0) {
                map[a] = (int32_t)r.v.size();
                r.v.push_back(m.v[a]);
                r.n.push_back(m.n[a]);
                r.c.insert(r.c.end(), &m.c[a * 3], &m.c[a * 3] + 3);
            }
            r.i.push_back(map[a]);
        }
    }
    // Smooth without shrinking, then recompute the normals.
    if (smooth > 0 && !r.v.empty()) {
        std::vector<V3> s(r.v.size());
        std::vector<float> w(r.v.size());
        for (int it = 0; it < smooth * 2; it++) {
            float f = it & 1 ? -.53f : .5f;
            std::fill(s.begin(), s.end(), V3());
            std::fill(w.begin(), w.end(), 0.f);
            for (size_t k = 0; k < r.i.size(); k += 3) {
                for (int j = 0; j < 3; j++) {
                    uint32_t a = r.i[k + j], b = r.i[k + (j + 1) % 3];
                    s[a] = s[a] + r.v[b];
                    w[a]++;
                    s[b] = s[b] + r.v[a];
                    w[b]++;
                }
            }
            for (size_t k = 0; k < s.size(); k++) {
                if (w[k] > 0) {
                    r.v[k] = r.v[k] + (s[k] * (1 / w[k]) - r.v[k]) * f;
                }
            }
        }
    }
    std::vector<V3> nn(r.v.size());
    for (size_t k = 0; k < r.i.size(); k += 3) {
        V3 a = r.v[r.i[k]], b = r.v[r.i[k + 1]] - a, c = r.v[r.i[k + 2]] - a,
           f{ b.y * c.z - b.z * c.y, b.z * c.x - b.x * c.z, b.x * c.y - b.y * c.x };
        for (int j = 0; j < 3; j++) {
            nn[r.i[k + j]] = nn[r.i[k + j]] + f;
        }
    }
    for (size_t k = 0; k < nn.size(); k++) {
        float l = std::sqrt(nn[k].x * nn[k].x + nn[k].y * nn[k].y + nn[k].z * nn[k].z);
        if (l > 0) {
            r.n[k] = nn[k] * (1 / l);
        }
    }
    return r;
}

// Files stand on the ground, centred, front facing the viewer. glTF and OBJ are Y-up; PLY and STL are written
// Z-up, which is what Blender expects of each.
bool Scanner::write(const std::string& path, const Mesh& m, std::string& err) {
    if (m.i.empty()) {
        err = "There is no surface to save yet.";
        return false;
    }
    std::string e = path.size() > 4 ? path.substr(path.size() - 4) : "";
    for (auto& c : e) {
        c = (char)tolower(c);
    }
    bool ply = e == ".ply", obj = e == ".obj", stl = e == ".stl", glb = e == ".glb";
    if (!ply && !obj && !stl && !glb) {
        err = "Unknown file type.";
        return false;
    }
    V3 lo = m.v[0], hi = lo;
    for (auto& v : m.v) {
        lo = { std::min(lo.x, v.x), std::min(lo.y, v.y), std::min(lo.z, v.z) };
        hi = { std::max(hi.x, v.x), std::max(hi.y, v.y), std::max(hi.z, v.z) };
    }
    V3 c{ (lo.x + hi.x) / 2, lo.y, (lo.z + hi.z) / 2 };
    bool up = ply || stl;
    auto turn = [&](V3 p) {
        V3 a{ -p.x, p.y, -p.z };
        return up ? V3{ a.x, -a.z, a.y } : a;
    };
    std::vector<V3> v(m.v.size()), n(m.v.size());
    for (size_t i = 0; i < v.size(); i++) {
        v[i] = turn(m.v[i] - c);
        n[i] = turn(m.n[i]);
    }
    plat::OutFile f;
    if (!f.open(path)) {
        err = "Could not write to that folder.";
        return false;
    }
    std::vector<uint8_t> b;
    auto put = [&](const void* p, size_t k) {
        b.insert(b.end(), (const uint8_t*)p, (const uint8_t*)p + k);
    };
    char s[256];
    bool ok = true;
    auto flush = [&] {
        ok &= f.write(b.data(), b.size());
        b.clear();
    };
    if (ply) {
        int k = snprintf(s, 256,
                         "ply\nformat binary_little_endian 1.0\ncomment Kinect Advanced Recorder, "
                         "metres\nelement vertex %zu\n",
                         v.size());
        put(s, k);
        const char* h =
            "property float x\nproperty float y\nproperty float z\nproperty float nx\nproperty float "
            "ny\nproperty float nz\nproperty uchar red\nproperty uchar green\nproperty uchar blue\n";
        put(h, strlen(h));
        k = snprintf(s, 256, "element face %zu\nproperty list uchar int vertex_indices\nend_header\n",
                     m.i.size() / 3);
        put(s, k);
        for (size_t i = 0; i < v.size(); i++) {
            put(&v[i], 12);
            put(&n[i], 12);
            put(&m.c[i * 3], 3);
        }
        for (size_t i = 0; i < m.i.size(); i += 3) {
            uint8_t t = 3;
            put(&t, 1);
            put(&m.i[i], 12);
        }
    }
    if (obj) {
        const char* h = "# Kinect Advanced Recorder, metres, vertex colors\no Scan\n";
        put(h, strlen(h));
        for (size_t i = 0; i < v.size(); i++) {
            int k = snprintf(s, 256, "v %.6f %.6f %.6f %.4f %.4f %.4f\n", v[i].x, v[i].y, v[i].z,
                             m.c[i * 3] / 255., m.c[i * 3 + 1] / 255., m.c[i * 3 + 2] / 255.);
            put(s, k);
        }
        for (auto& a : n) {
            int k = snprintf(s, 256, "vn %.4f %.4f %.4f\n", a.x, a.y, a.z);
            put(s, k);
        }
        put("s 1\n", 4);
        for (size_t i = 0; i < m.i.size(); i += 3) {
            unsigned a = m.i[i] + 1, d = m.i[i + 1] + 1, g = m.i[i + 2] + 1;
            int k = snprintf(s, 256, "f %u//%u %u//%u %u//%u\n", a, a, d, d, g, g);
            put(s, k);
        }
    }
    if (stl) {
        char h[80] = "Kinect Advanced Recorder, metres";
        put(h, 80);
        uint32_t t = (uint32_t)(m.i.size() / 3);
        put(&t, 4);
        for (size_t i = 0; i < m.i.size(); i += 3) {
            V3 a = v[m.i[i]], p = v[m.i[i + 1]], q = v[m.i[i + 2]], x = p - a, y = q - a,
               z{ x.y * y.z - x.z * y.y, x.z * y.x - x.x * y.z, x.x * y.y - x.y * y.x };
            float l = std::sqrt(z.x * z.x + z.y * z.y + z.z * z.z);
            if (l > 0) {
                z = z * (1 / l);
            }
            put(&z, 12);
            put(&a, 12);
            put(&p, 12);
            put(&q, 12);
            uint16_t o = 0;
            put(&o, 2);
        }
    }
    if (glb) {
        size_t nv = v.size(), ni = m.i.size(), A = nv * 12, C = nv * 4, I = ni * 4, B = 2 * A + C + I;
        V3 a = v[0], d = a;
        for (auto& q : v) {
            a = { std::min(a.x, q.x), std::min(a.y, q.y), std::min(a.z, q.z) };
            d = { std::max(d.x, q.x), std::max(d.y, q.y), std::max(d.z, q.z) };
        }
        char j[1800];
        int k = snprintf(
            j, sizeof j,
            "{\"asset\":{\"version\":\"2.0\",\"generator\":\"Kinect Advanced "
            "Recorder\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0,\"name\":\"Scan\"}],"
            "\"materials\":[{\"pbrMetallicRoughness\":{\"metallicFactor\":0,\"roughnessFactor\":0.9},"
            "\"doubleSided\":true}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":"
            "1,\"COLOR_0\":2},\"indices\":3,\"material\":0}]}],\"accessors\":[{\"bufferView\":0,"
            "\"componentType\":5126,\"count\":%zu,\"type\":\"VEC3\",\"min\":[%f,%f,%f],\"max\":[%f,%f,%f]},{"
            "\"bufferView\":1,\"componentType\":5126,\"count\":%zu,\"type\":\"VEC3\"},{\"bufferView\":2,"
            "\"componentType\":5121,\"normalized\":true,\"count\":%zu,\"type\":\"VEC4\"},{\"bufferView\":3,"
            "\"componentType\":5125,\"count\":%zu,\"type\":\"SCALAR\"}],\"bufferViews\":[{\"buffer\":0,"
            "\"byteOffset\":0,\"byteLength\":%zu,\"target\":34962},{\"buffer\":0,\"byteOffset\":%zu,"
            "\"byteLength\":%zu,\"target\":34962},{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu,"
            "\"target\":34962},{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu,\"target\":34963}],"
            "\"buffers\":[{\"byteLength\":%zu}]}",
            nv, a.x, a.y, a.z, d.x, d.y, d.z, nv, nv, ni, A, A, A, 2 * A, C, 2 * A + C, I, B);
        while (k % 4) {
            j[k++] = ' ';
        }
        uint32_t H[5] = { 0x46546C67, 2, (uint32_t)(12 + 8 + k + 8 + B), (uint32_t)k, 0x4E4F534A },
                 D[2] = { (uint32_t)B, 0x004E4942 };
        put(H, 20);
        put(j, k);
        put(D, 8);
        put(v.data(), A);
        put(n.data(), A);
        uint8_t lin[256];
        // glTF wants linear color
        for (int i = 0; i < 256; i++) {
            double x = i / 255.;
            lin[i] = (uint8_t)(255 * (x <= .04045 ? x / 12.92 : std::pow((x + .055) / 1.055, 2.4)) + .5);
        }
        for (size_t i = 0; i < nv; i++) {
            uint8_t q[4] = { lin[m.c[i * 3]], lin[m.c[i * 3 + 1]], lin[m.c[i * 3 + 2]], 255 };
            put(q, 4);
        }
        put(m.i.data(), I);
    }
    flush();
    if (!f.close()) {
        ok = false;
    }
    if (!ok) {
        err = "The disk refused the file. Is it full?";
    }
    return ok;
}

Mesh Scanner::mesh(bool big, int smooth) {
    std::vector<float> tw;
    std::vector<uint8_t> c;
    if (!read(tw, c)) {
        return {};
    }
    return extract(tw, c, n_, org_, cell(), big, smooth);
}

void Scanner::save(const std::string& path, bool big, int smooth) {
    if (saving_ || path.empty()) {
        return;
    }
    if (th_.joinable()) {
        th_.join();
    }
    auto tw = std::make_shared<std::vector<float>>();
    auto c = std::make_shared<std::vector<uint8_t>>();
    if (!read(*tw, *c)) {
        res_ = "There is no scan to save yet.";
        resOk_ = false;
        ready_ = true;
        return;
    }
    saving_ = true;
    int n = n_;
    V3 o = org_;
    float s = cell();
    th_ = std::thread([=] {
        std::string e;
        Mesh m = extract(*tw, *c, n, o, s, big, smooth);
        resOk_ = write(path, m, e);
        res_ = resOk_ ? "Saved " + path + " (" + std::to_string(m.i.size() / 3) + " triangles)" : e;
        saving_ = false;
        ready_ = true;
    });
}

bool Scanner::takeResult(std::string& s, bool& ok) {
    if (!ready_) {
        return false;
    }
    ready_ = false;
    s = res_;
    ok = resOk_;
    return true;
}

#include "render/RenderEngine.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <QOpenGLShaderProgram>
#include <QVector2D>
#include <QVector3D>
#include <QVector4D>

#include <algorithm>
#include <cmath>

namespace gui
{

namespace
{

constexpr double pi = 3.14159265358979323846;

QVector3D q3(sdf::V3 const& v)
{
    return QVector3D(float(v.x), float(v.y), float(v.z));
}

sdf::V3 direction(double azimuth, double elevation)
{
    return {std::cos(elevation) * std::cos(azimuth), std::cos(elevation) * std::sin(azimuth), std::sin(elevation)};
}

double halton(int index, int base)
{
    double f = 1, r = 0;
    while (index > 0) {
        f /= base;
        r += f * (index % base);
        index /= base;
    }
    return r;
}

std::string replaceAll(std::string s, std::string const& from, std::string const& to)
{
    size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos) {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
    return s;
}

float linear(float c)
{
    return std::pow(std::clamp(c, 0.0f, 1.0f), 2.2f);
}

// ---------------------------------------------------------------------------------------------------------
// shaders

char const* fullscreenVertex = R"GLSL(#version 330 core
void main()
{
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)GLSL";

char const* gbufferVertex = R"GLSL(#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_nrm;
uniform mat4 u_vp;
out vec3 v_pos;
out vec3 v_nrm;
void main()
{
    v_pos = a_pos;
    v_nrm = a_nrm;
    gl_Position = u_vp * vec4(a_pos, 1.0);
}
)GLSL";

char const* gbufferFragment = R"GLSL(#version 330 core
in vec3 v_pos;
in vec3 v_nrm;
uniform vec3 u_color;
uniform vec4 u_cut;
uniform int u_cutOn;
layout(location = 0) out vec4 o_nrm;
layout(location = 1) out vec4 o_alb;
void main()
{
    if (u_cutOn == 1 && dot(v_pos, u_cut.xyz) > u_cut.w) discard;
    o_nrm = vec4(normalize(v_nrm), 1.0);
    o_alb = vec4(u_color, 1.0);
}
)GLSL";

char const* displayFragment = R"GLSL(#version 330 core
uniform sampler2D u_src;
uniform vec2 u_res;
uniform float u_scale;
uniform float u_exposure;
uniform int u_tonemap;
out vec4 o_color;
vec3 aces(vec3 x)
{
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}
float dither(vec2 p)
{
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}
void main()
{
    vec2 uv = gl_FragCoord.xy / u_res;
    vec3 c = texture(u_src, uv * u_scale).rgb;
    if (u_tonemap == 1) c = aces(c * u_exposure);
    c = pow(max(c, 0.0), vec3(1.0 / 2.2));
    vec2 q = uv - 0.5;
    c *= 1.0 - 0.35 * dot(q, q);
    c += (dither(gl_FragCoord.xy) - 0.5) / 255.0;
    o_color = vec4(c, 1.0);
}
)GLSL";

char const* traceHeader = R"GLSL(#version 330 core
out vec4 o_color;
uniform mat4 u_invVP;
uniform vec3 u_eye;
uniform vec2 u_res;
uniform float u_pixelAngle;
uniform int u_frame;
uniform int u_path;
uniform int u_mode;
uniform vec3 u_sunDir;
uniform vec3 u_rimDir;
uniform vec3 u_fillDir;
uniform vec2 u_material;
uniform vec4 u_cut;
uniform int u_cutOn;
uniform float u_iso;
uniform float u_isoStep;
uniform float u_groundZ;
uniform int u_groundOn;
uniform vec3 u_center;
uniform float u_radius;
uniform vec3 u_sdfLo;
uniform vec3 u_sdfHi;
uniform vec3 u_allLo;
uniform vec3 u_allHi;
uniform float u_casterEps;
uniform int u_hasMeshes;
uniform sampler2D u_gNormal;
uniform sampler2D u_gAlbedo;
uniform sampler2D u_gDepth;

float gridSample(sampler3D t, vec3 uvw) { return texture(t, uvw).r; }

// tricubic B-spline filtering from 8 trilinear fetches (Sigg and Hadwiger, GPU Gems 2): smooth normals
// on distance grids, no voxel facets in the reflections
vec4 bsplineWeights(float v)
{
    vec4 n = vec4(1.0, 2.0, 3.0, 4.0) - v;
    vec4 s = n * n * n;
    float x = s.x;
    float y = s.y - 4.0 * s.x;
    float z = s.z - 4.0 * s.y + 6.0 * s.x;
    float w = 6.0 - x - y - z;
    return vec4(x, y, z, w) * (1.0 / 6.0);
}
float gridSampleSmooth(sampler3D t, vec3 uvw)
{
    vec3 res = vec3(textureSize(t, 0));
    vec3 c = uvw * res - 0.5;
    vec3 f = fract(c);
    c -= f;
    vec4 wx = bsplineWeights(f.x), wy = bsplineWeights(f.y), wz = bsplineWeights(f.z);
    vec3 s0 = vec3(wx.x + wx.y, wy.x + wy.y, wz.x + wz.y);
    vec3 s1 = vec3(wx.z + wx.w, wy.z + wy.w, wz.z + wz.w);
    vec3 o0 = (c - 0.5 + vec3(wx.y, wy.y, wz.y) / s0) / res;
    vec3 o1 = (c + 1.5 + vec3(wx.w, wy.w, wz.w) / s1) / res;
    vec3 g = s1 / (s0 + s1);
    float v000 = texture(t, vec3(o0.x, o0.y, o0.z)).r;
    float v100 = texture(t, vec3(o1.x, o0.y, o0.z)).r;
    float v010 = texture(t, vec3(o0.x, o1.y, o0.z)).r;
    float v110 = texture(t, vec3(o1.x, o1.y, o0.z)).r;
    float v001 = texture(t, vec3(o0.x, o0.y, o1.z)).r;
    float v101 = texture(t, vec3(o1.x, o0.y, o1.z)).r;
    float v011 = texture(t, vec3(o0.x, o1.y, o1.z)).r;
    float v111 = texture(t, vec3(o1.x, o1.y, o1.z)).r;
    return mix(mix(mix(v000, v100, g.x), mix(v010, v110, g.x), g.y),
               mix(mix(v001, v101, g.x), mix(v011, v111, g.x), g.y), g.z);
}
)GLSL";

char const* traceBody = R"GLSL(
const float PI = 3.14159265359;
const vec3 SUN = vec3(3.0, 2.85, 2.6);

uint hashU(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
float rnd(inout uint s)
{
    s = hashU(s);
    return float(s) * (1.0 / 4294967296.0);
}

vec2 boxHit(vec3 ro, vec3 rd, vec3 lo, vec3 hi)
{
    vec3 r = mix(rd, vec3(1e-9), lessThan(abs(rd), vec3(1e-9)));
    vec3 inv = 1.0 / r;
    vec3 t0 = (lo - ro) * inv, t1 = (hi - ro) * inv;
    vec3 a = min(t0, t1), b = max(t0, t1);
    return vec2(max(max(a.x, a.y), a.z), min(min(b.x, b.y), b.z));
}

vec3 tangentOf(vec3 w)
{
    vec3 a = abs(w.z) < 0.95 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
    return normalize(cross(a, w));
}

vec3 sampleCone(vec3 w, float cosMax, inout uint seed)
{
    float c = 1.0 - rnd(seed) * (1.0 - cosMax);
    float s = sqrt(max(1.0 - c * c, 0.0));
    float phi = 2.0 * PI * rnd(seed);
    vec3 u = tangentOf(w), v = cross(w, u);
    return normalize(u * (cos(phi) * s) + v * (sin(phi) * s) + w * c);
}

vec3 cosineSample(vec3 n, inout uint seed)
{
    float r = sqrt(rnd(seed));
    float phi = 2.0 * PI * rnd(seed);
    vec3 u = tangentOf(n), v = cross(n, u);
    return normalize(u * (r * cos(phi)) + v * (r * sin(phi)) + n * sqrt(max(1.0 - r * r, 0.0)));
}

vec3 randomUnit(inout uint seed)
{
    float z = 1.0 - 2.0 * rnd(seed);
    float r = sqrt(max(1.0 - z * z, 0.0));
    float phi = 2.0 * PI * rnd(seed);
    return vec3(r * cos(phi), r * sin(phi), z);
}

// ---- the studio: a backdrop with three soft boxes (key above the sun, a strip light behind, a fill)

float softbox(vec3 d, vec3 w, vec2 halfSize, float soft)
{
    float c = dot(d, w);
    if (c <= 0.05) return 0.0;
    vec3 u = tangentOf(w), v = cross(w, u);
    vec2 q = abs(vec2(dot(d, u), dot(d, v)) / c);
    vec2 e = 1.0 - smoothstep(halfSize - soft, halfSize + soft, q);
    return e.x * e.y;
}

vec3 backdrop(vec3 d)
{
    vec3 hor = vec3(0.62, 0.63, 0.65), top = vec3(0.40, 0.46, 0.55), bot = vec3(0.22, 0.21, 0.20);
    return d.z > 0.0 ? mix(hor, top, pow(clamp(d.z, 0.0, 1.0), 0.7))
                     : mix(hor, bot, pow(clamp(-d.z * 2.5, 0.0, 1.0), 0.8));
}

vec3 env(vec3 d, float rough)
{
    vec3 c = backdrop(d);
    float soft = 0.03 + rough * 0.9;
    float k = 1.0 / (1.0 + rough * 2.5);
    c += 7.0 * k * softbox(d, u_sunDir, vec2(0.55, 0.36), soft) * vec3(1.0, 0.96, 0.90);
    c += 4.0 * k * softbox(d, u_rimDir, vec2(0.09, 0.9), soft) * vec3(0.82, 0.9, 1.0);
    c += 1.2 * k * softbox(d, u_fillDir, vec2(0.7, 0.22), soft);
    return c;
}

vec3 irradiance(vec3 n)
{
    vec3 sky = mix(vec3(0.25, 0.24, 0.23), vec3(0.55, 0.58, 0.63), 0.5 + 0.5 * n.z);
    return sky + 1.6 * max(dot(n, u_sunDir), 0.0) * vec3(1.0, 0.96, 0.9)
               + 0.35 * max(dot(n, u_rimDir), 0.0) * vec3(0.82, 0.9, 1.0) + 0.25 * max(dot(n, u_fillDir), 0.0);
}

// ---- ray marching

bool marchScene(vec3 ro, vec3 rd, float tmax, out float t, out int id)
{
    id = -1;
    t = 0.0;
    vec2 tb = boxHit(ro, rd, u_sdfLo, u_sdfHi);
    if (tb.x > tb.y || tb.y < 0.0) return false;
    t = max(tb.x, 0.0);
    float tend = min(tb.y, tmax);
    float d = 1e10;
    for (int i = 0; i < 220; ++i) {
        d = mapScene(ro + rd * t, id);
        float eps = max(t * u_pixelAngle * 0.4, 1e-6 * u_radius);
        if (d < eps) return id >= 0;
        t += d * 0.92;
        if (t > tend) return false;
    }
    return d < 0.01 * u_radius && id >= 0;
}

// 1 if the ray reaches the light, 0 if something is in the way
float shadowRay(vec3 ro, vec3 rd)
{
    vec2 tb = boxHit(ro, rd, u_allLo, u_allHi);
    if (tb.x > tb.y || tb.y < 0.0) return 1.0;
    float t = max(tb.x, 0.0);
    for (int i = 0; i < 120; ++i) {
        float h = mapShadow(ro + rd * t);
        if (h < 2e-5 * u_radius + t * 2e-4) return 0.0;
        t += h * 0.95;
        if (t > tb.y) return 1.0;
    }
    return 1.0;
}

// soft shadow estimate from the closest approach of the ray (Quilez)
float softShadow(vec3 ro, vec3 rd, float k)
{
    vec2 tb = boxHit(ro, rd, u_allLo, u_allHi);
    if (tb.x > tb.y || tb.y < 0.0) return 1.0;
    float t = max(tb.x, 1e-4 * u_radius);
    float res = 1.0, ph = 1e20;
    for (int i = 0; i < 96; ++i) {
        float h = mapShadow(ro + rd * t);
        if (h < 1e-5 * u_radius) return 0.0;
        float y = h * h / (2.0 * ph);
        float d = sqrt(max(h * h - y * y, 0.0));
        res = min(res, k * d / max(t - y, 1e-6));
        ph = h;
        t += clamp(h, 2e-3 * u_radius, 0.2 * u_radius);
        if (t > tb.y) break;
    }
    res = clamp(res, 0.0, 1.0);
    return res * res * (3.0 - 2.0 * res);
}

bool hitAny(vec3 ro, vec3 rd, float tmax, out float t)
{
    t = 0.0;
    vec2 tb = boxHit(ro, rd, u_allLo, u_allHi);
    if (tb.x > tb.y || tb.y < 0.0) return false;
    t = max(tb.x, 0.0);
    float tend = min(tb.y, tmax);
    for (int i = 0; i < 90; ++i) {
        float h = mapShadow(ro + rd * t);
        if (h < 1e-4 * u_radius + t * 1e-3) return true;
        t += h * 0.95;
        if (t > tend) return false;
    }
    return false;
}

float calcAO(vec3 p, vec3 n)
{
    float scale = 0.35 * u_radius;
    float occ = 0.0, w = 1.0;
    for (int i = 0; i < 5; ++i) {
        float h = scale * (0.01 + 0.11 * float(i) / 4.0);
        float d = mapShadow(p + n * h);
        occ += (h - d) / scale * w;
        w *= 0.85;
    }
    return clamp(1.0 - 3.5 * occ, 0.0, 1.0);
}

vec3 normalScene(vec3 p, float e)
{
    const vec2 k = vec2(1.0, -1.0);
    return normalize(k.xyy * mapScene_s(p + k.xyy * e) + k.yyx * mapScene_s(p + k.yyx * e) +
                     k.yxy * mapScene_s(p + k.yxy * e) + k.xxx * mapScene_s(p + k.xxx * e));
}

vec3 normalShadow(vec3 p, float e)
{
    const vec2 k = vec2(1.0, -1.0);
    return normalize(k.xyy * mapShadow(p + k.xyy * e) + k.yyx * mapShadow(p + k.yyx * e) +
                     k.yxy * mapShadow(p + k.yxy * e) + k.xxx * mapShadow(p + k.xxx * e));
}

// ---- shading

float D_GGX(float nh, float a)
{
    float a2 = a * a;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}
float V_Smith(float nv, float nl, float a)
{
    float k = a * 0.5;
    return 0.25 / ((nv * (1.0 - k) + k) * (nl * (1.0 - k) + k));
}
vec3 F_Schlick(float c, vec3 f0)
{
    return f0 + (1.0 - f0) * pow(1.0 - c, 5.0);
}

vec3 objectColor(int id)
{
    int i = id >= 1000 ? id - 1000 : id;
    return i >= 0 ? u_colors[i] : vec3(0.6);
}

// what a reflection ray sees: the environment or a simply lit surface
vec3 reflected(vec3 ro, vec3 rd)
{
    float t;
    if (hitAny(ro, rd, 3.0 * u_radius, t)) {
        vec3 p = ro + rd * t;
        int id;
        float ds = mapScene(p, id);
        vec3 alb = (ds < 0.01 * u_radius && id >= 0) ? objectColor(id) : vec3(0.55);
        vec3 n = normalShadow(p, 1e-3 * u_radius);
        return alb * (0.25 * irradiance(n) + 0.3 * SUN * max(dot(n, u_sunDir), 0.0));
    }
    if (u_groundOn == 1 && rd.z < 0.0) {
        float tg = (u_groundZ - ro.z) / rd.z;
        vec3 pg = ro + rd * tg;
        float fade = smoothstep(2.0 * u_radius, 7.0 * u_radius, length(pg.xy - u_center.xy));
        return mix(vec3(0.5) * (0.35 + 0.35 * SUN * u_sunDir.z), backdrop(rd), fade);
    }
    return env(rd, 0.0);
}

vec3 shadeSurface(vec3 p, vec3 n, vec3 v, vec3 albedo, float metal, float rough, float offs, inout uint seed)
{
    rough = clamp(rough, 0.06, 1.0);
    float a = rough * rough;
    vec3 f0 = mix(vec3(0.04), albedo, metal);
    vec3 dif = albedo * (1.0 - metal);
    float nv = max(dot(n, v), 1e-4);
    vec3 ro = p + n * offs;

    vec3 l = u_sunDir;
    float sh;
    if (u_path == 1) {
        l = sampleCone(u_sunDir, 0.9975, seed); // a sun of about 4 degrees
        sh = dot(n, l) > 0.0 ? shadowRay(ro, l) : 0.0;
    } else {
        sh = dot(n, l) > 0.0 ? softShadow(ro, l, 12.0) : 0.0;
    }
    float nl = max(dot(n, l), 0.0);
    vec3 h = normalize(l + v);
    vec3 F = F_Schlick(max(dot(h, v), 0.0), f0);
    vec3 spec = D_GGX(max(dot(n, h), 0.0), a) * V_Smith(nv, nl, a) * F;
    vec3 col = (dif * (1.0 - F) / PI + spec) * SUN * nl * sh;

    vec3 Fr = f0 + (max(vec3(1.0 - rough), f0) - f0) * pow(1.0 - nv, 5.0);
    if (u_path == 1) {
        vec3 d = cosineSample(n, seed);
        float th;
        vec3 sky = hitAny(ro, d, 1.5 * u_radius, th) ? 0.12 * albedo + 0.03 : env(d, 0.0);
        col += dif * (1.0 - Fr) * sky;
        vec3 r = normalize(reflect(-v, n) + a * randomUnit(seed));
        if (dot(r, n) < 0.0) r = reflect(r, n);
        col += Fr * reflected(ro, r);
    } else {
        float ao = calcAO(p, n);
        col += dif * (1.0 - Fr) * irradiance(n) * ao;
        col += Fr * env(reflect(-v, n), rough) * mix(ao, 1.0, 0.35);
    }
    return col;
}

vec3 shadeGround(vec3 p, vec3 rd, inout uint seed)
{
    vec3 n = vec3(0.0, 0.0, 1.0);
    vec3 ro = p + n * (1e-3 * u_radius);
    float sh, ao;
    if (u_path == 1) {
        sh = shadowRay(ro, sampleCone(u_sunDir, 0.9975, seed));
        float th;
        ao = hitAny(ro, cosineSample(n, seed), 1.5 * u_radius, th) ? 0.0 : 1.0;
    } else {
        sh = softShadow(ro, u_sunDir, 12.0);
        ao = calcAO(p, n);
    }
    vec3 albedo = vec3(0.52);
    vec3 col = albedo / PI * SUN * max(u_sunDir.z, 0.0) * sh + albedo * irradiance(n) * (0.25 + 0.75 * ao);
    float fade = smoothstep(2.0 * u_radius, 7.0 * u_radius, length(p.xy - u_center.xy));
    return mix(col, backdrop(rd), fade);
}

// the signed distance as colors: warm inside, cool outside, an iso-line every u_isoStep, the surface (0)
// black and the offset surface white
vec3 fieldColor(vec3 p, float t)
{
    float f = mapField(p);
    float s = u_isoStep;
    float k = clamp(abs(f) / (10.0 * s), 0.0, 1.0);
    vec3 c = f < 0.0 ? mix(vec3(0.99, 0.80, 0.62), vec3(0.62, 0.16, 0.08), k)
                     : mix(vec3(0.80, 0.90, 0.99), vec3(0.10, 0.27, 0.58), k);
    float px = max(t * u_pixelAngle / s, 1e-5);
    float g = abs(fract(f / s + 0.5) - 0.5);
    c *= 1.0 - 0.55 * (1.0 - smoothstep(0.6 * px, 1.6 * px, g));
    float g5 = abs(fract(f / (5.0 * s) + 0.5) - 0.5) * 5.0;
    c *= 1.0 - 0.35 * (1.0 - smoothstep(0.9 * px, 2.2 * px, g5));
    c = mix(c, vec3(0.02), 1.0 - smoothstep(1.2 * px, 2.6 * px, abs(f) / s));
    if (u_iso != 0.0) {
        c = mix(c, vec3(1.0), 1.0 - smoothstep(1.0 * px, 2.4 * px, abs(f - u_iso) / s));
    }
    return c;
}

vec3 xray(vec3 ro, vec3 rd, float tMesh, vec3 meshN)
{
    vec3 c = vec3(0.012, 0.018, 0.03) + vec3(0.02, 0.035, 0.06) * (1.0 - abs(rd.z));
    float tau = 0.0, edges = 0.0;
    vec2 tb = boxHit(ro, rd, u_sdfLo, u_sdfHi);
    if (tb.x < tb.y && tb.y > 0.0) {
        float t = max(tb.x, 0.0), tend = min(tb.y, tMesh);
        float minStep = u_radius * 0.002;
        int id;
        float prev = mapScene(ro + rd * t, id);
        for (int i = 0; i < 500 && t < tend; ++i) {
            float d = mapScene(ro + rd * t, id);
            float st = max(abs(d) * 0.9, minStep);
            if (d < 0.0) tau += st;
            if ((d < 0.0) != (prev < 0.0)) edges += 1.0;
            prev = d;
            t += st;
        }
    }
    c += vec3(0.30, 0.72, 1.0) * (1.0 - exp(-tau * 5.0 / u_radius)) + vec3(0.75, 0.9, 1.0) * 0.045 * edges;
    if (tMesh < 1e19) {
        float fr = pow(1.0 - abs(dot(normalize(meshN), rd)), 3.0);
        c += vec3(1.0, 0.65, 0.3) * (0.05 + 0.35 * fr);
    }
    return c;
}

void main()
{
    uint seed = hashU(uint(gl_FragCoord.x) * 1973u + uint(gl_FragCoord.y) * 9277u + uint(u_frame) * 26699u) | 1u;
    vec2 ndc = gl_FragCoord.xy / u_res * 2.0 - 1.0;
    vec4 a = u_invVP * vec4(ndc, -1.0, 1.0);
    vec4 b = u_invVP * vec4(ndc, 1.0, 1.0);
    vec3 ro = u_eye;
    vec3 rd = normalize(b.xyz / b.w - a.xyz / a.w);

    ivec2 ip = ivec2(gl_FragCoord.xy);
    float tMesh = 1e20;
    vec3 meshN = vec3(0.0, 0.0, 1.0), meshAlb = vec3(0.6);
    if (u_hasMeshes == 1) {
        float depth = texelFetch(u_gDepth, ip, 0).r;
        if (depth < 1.0) {
            vec4 w = u_invVP * vec4(ndc, depth * 2.0 - 1.0, 1.0);
            tMesh = length(w.xyz / w.w - ro);
            meshN = texelFetch(u_gNormal, ip, 0).xyz;
            meshAlb = texelFetch(u_gAlbedo, ip, 0).rgb;
        }
    }

    if (u_mode == 2) {
        o_color = vec4(xray(ro, rd, tMesh, meshN), 1.0);
        return;
    }
    bool clay = u_mode == 1 || u_mode == 3;

    float metal = u_material.x, rough = u_material.y;
    if (clay) {
        metal = 0.0;
        rough = 0.6;
    }
    vec3 v = -rd;
    float t;
    int id;
    vec3 col;
    bool hit = marchScene(ro, rd, tMesh, t, id);
    if (u_mode == 3) {
        // the distance field on the section plane, in front of everything it is in front of
        float tSurface = hit ? t : tMesh;
        float dn = dot(rd, u_cut.xyz);
        float tp = abs(dn) > 1e-6 ? (u_cut.w - dot(ro, u_cut.xyz)) / dn : -1.0;
        vec3 q = ro + rd * tp;
        vec3 ext = 0.3 * (u_allHi - u_allLo) + vec3(0.15 * u_radius);
        bool inside = all(greaterThan(q, u_allLo - ext)) && all(lessThan(q, u_allHi + ext));
        float tol = max(6.0 * tSurface * u_pixelAngle, 2e-4 * u_radius);
        if (tp > 0.0 && inside && (tp <= tSurface + tol || id >= 1000)) {
            o_color = vec4(pow(fieldColor(q, tp), vec3(2.2)), 1.0); // display colors, back to linear
            return;
        }
    }
    if (hit) {
        vec3 p = ro + rd * t;
        vec3 alb = clay ? vec3(0.78, 0.77, 0.75) : objectColor(id);
        vec3 n;
        if (id >= 1000) {
            n = u_cut.xyz; // the section: flat, matte, in a section color
            alb = mix(alb, vec3(0.80, 0.26, 0.10), clay ? 0.55 : 0.75);
            metal = 0.0;
            rough = 0.75;
        } else {
            n = normalScene(p, max(t * u_pixelAngle, 2e-5 * u_radius));
        }
        float offs = max(4.0 * t * u_pixelAngle, 4e-5 * u_radius) + u_casterEps * 0.25;
        col = shadeSurface(p, n, v, alb, metal, rough, offs, seed);
    } else if (tMesh < 1e19) {
        vec3 p = ro + rd * tMesh;
        vec3 n = normalize(meshN);
        if (dot(n, rd) > 0.0) n = -n; // open surfaces are lit from both sides
        vec3 alb = clay ? vec3(0.78, 0.77, 0.75) : meshAlb;
        float offs = u_casterEps * 1.5 + 2.0 * tMesh * u_pixelAngle;
        col = shadeSurface(p, n, v, alb, metal, rough, offs, seed);
    } else if (u_groundOn == 1 && rd.z < 0.0 && ro.z > u_groundZ) {
        col = shadeGround(ro + rd * ((u_groundZ - ro.z) / rd.z), rd, seed);
    } else {
        col = backdrop(rd);
    }
    o_color = vec4(col, 1.0);
}
)GLSL";

} // namespace

// ---------------------------------------------------------------------------------------------------------
// camera

sdf::V3 RenderCamera::eye() const
{
    return target + direction(yaw, pitch) * distance;
}

void RenderCamera::fit(sdf::Box3 const& box, double aspect)
{
    if (box.isEmpty() || box.isInfinite()) {
        return;
    }
    target = box.center();
    sdf::V3 back = direction(yaw, pitch);
    sdf::V3 right = sdf::normalize(sdf::cross(-back, sdf::V3(0, 0, 1)));
    sdf::V3 up = sdf::cross(right, -back);
    double tanV = std::tan(0.5 * fovDeg * pi / 180.0), tanH = tanV * std::max(aspect, 0.1);
    double d = 1e-6;
    for (sdf::V3 const& c : box.corners()) {
        sdf::V3 q = c - target;
        double z = sdf::dot(q, back);
        d = std::max({d, z + std::fabs(sdf::dot(q, right)) / tanH, z + std::fabs(sdf::dot(q, up)) / tanV});
    }
    distance = d * 1.1;
}

void RenderCamera::setDirection(sdf::V3 const& d)
{
    sdf::V3 n = sdf::normalize(d);
    pitch = std::asin(std::clamp(n.z, -0.99, 0.99));
    yaw = std::atan2(n.y, n.x);
}

// ---------------------------------------------------------------------------------------------------------
// engine

RenderEngine::RenderEngine() = default;

RenderEngine::~RenderEngine() = default;

std::unique_ptr<QOpenGLShaderProgram> RenderEngine::compile(std::string const& vertex, std::string const& fragment,
                                                            std::string const& what)
{
    auto program = std::make_unique<QOpenGLShaderProgram>();
    if (!program->addShaderFromSourceCode(QOpenGLShader::Vertex, QByteArray::fromStdString(vertex)) ||
        !program->addShaderFromSourceCode(QOpenGLShader::Fragment, QByteArray::fromStdString(fragment)) ||
        !program->link()) {
        m_error = what + ": " + program->log().toStdString();
        return nullptr;
    }
    return program;
}

bool RenderEngine::initialize()
{
    if (m_initialized) {
        return true;
    }
    if (!initializeOpenGLFunctions()) {
        m_error = "OpenGL 3.3 is not available";
        return false;
    }
    m_gbufferProgram = compile(gbufferVertex, gbufferFragment, "G-buffer shader");
    m_displayProgram = compile(fullscreenVertex, displayFragment, "display shader");
    if (!m_gbufferProgram || !m_displayProgram) {
        return false;
    }
    glGenVertexArrays(1, &m_emptyVao);
    m_initialized = true;
    m_traceCode.clear();
    setScene(m_scene);
    return true;
}

void RenderEngine::release()
{
    if (!m_initialized) {
        return;
    }
    deleteTargets();
    for (auto& [key, mesh] : m_meshes) {
        glDeleteVertexArrays(1, &mesh.vao);
        glDeleteBuffers(1, &mesh.vbo);
        glDeleteBuffers(1, &mesh.ebo);
    }
    m_meshes.clear();
    for (auto& [key, grid] : m_grids) {
        glDeleteTextures(1, &grid.texture);
    }
    m_grids.clear();
    glDeleteVertexArrays(1, &m_emptyVao);
    m_gbufferProgram.reset();
    m_traceProgram.reset();
    m_displayProgram.reset();
    m_traceCode.clear();
    m_initialized = false;
}

void RenderEngine::invalidate()
{
    m_previewValid = false;
    m_samples = 0;
}

void RenderEngine::setSettings(RenderSettings const& settings)
{
    m_settings = settings;
    invalidate();
}

void RenderEngine::setCamera(RenderCamera const& camera)
{
    m_camera = camera;
    m_camera.pitch = std::clamp(m_camera.pitch, -1.5, 1.5);
    invalidate();
}

void RenderEngine::setScene(RenderScene const& scene)
{
    m_scene = scene;
    m_bounds = scene.bounds();
    m_sdfBounds = sdf::Box3();
    for (auto const& s : scene.sdfs) {
        m_sdfBounds.add(s.node->bounds());
    }
    m_shadowBounds = m_sdfBounds;
    m_casterEps = 0;
    for (auto const& m : scene.meshes) {
        if (m.caster) {
            m_shadowBounds.add(m.caster->solidBounds());
            m_casterEps = std::max(m_casterEps, m.caster->spacing());
        }
    }
    invalidate();
    if (!m_initialized) {
        return;
    }

    // the scene as GLSL: every node a function; the scene, its smooth twin (normals) and the shadow casters
    sdf::Codegen cg;
    std::vector<std::string> items, casters;
    for (auto const& s : scene.sdfs) {
        items.push_back(cg.function(s.node));
    }
    for (auto const& m : scene.meshes) {
        if (m.caster) {
            casters.push_back(cg.function(sdf::gridNode(m.caster)));
        }
    }
    int paramVec4s = std::max<int>(1, static_cast<int>((cg.params().size() + 3) / 4));
    std::string code = "uniform vec4 " + std::string(sdf::Codegen::paramArray) + "[" + std::to_string(paramVec4s) + "];\n";
    for (size_t i = 0; i < cg.grids().size(); ++i) {
        code += "uniform sampler3D u_grid" + std::to_string(i) + ";\n";
    }
    code += "uniform vec3 u_colors[" + std::to_string(std::max<size_t>(1, items.size())) + "];\n";
    code += sdf::glslPrelude();
    code += replaceAll(cg.code(), "$S", "");
    code += replaceAll(cg.code(), "$S", "_s");
    code += "float cutTerm(vec3 p) { return u_cutOn == 1 ? dot(p, u_cut.xyz) - u_cut.w : -1e10; }\n";
    code += "float mapScene(vec3 p, out int id)\n{\n    float d = 1e10, e;\n    id = -1;\n";
    for (size_t i = 0; i < items.size(); ++i) {
        code += "    e = " + replaceAll(items[i], "$S", "") + "(p) - u_iso; if (e < d) { d = e; id = " + std::to_string(i) +
                "; }\n";
    }
    code += "    float c = cutTerm(p);\n    if (c > d) { d = c; if (id >= 0) id += 1000; }\n    return d;\n}\n";
    code += "float mapScene_s(vec3 p)\n{\n    float d = 1e10;\n";
    for (auto const& f : items) {
        code += "    d = min(d, " + replaceAll(f, "$S", "_s") + "(p) - u_iso);\n";
    }
    code += "    return max(d, cutTerm(p));\n}\n";
    // the distance field of the visible objects (SDF solids, and BRep shapes through their coarse grids)
    code += "float mapField(vec3 p)\n{\n    sdfExact = true;\n    float d = 1e10;\n";
    for (auto const& f : items) {
        code += "    d = min(d, " + replaceAll(f, "$S", "") + "(p));\n";
    }
    for (auto const& f : casters) {
        code += "    d = min(d, " + replaceAll(f, "$S", "") + "(p));\n";
    }
    code += "    sdfExact = false;\n    return d;\n}\n";
    code += "float mapShadow(vec3 p)\n{\n    float d = 1e10;\n";
    for (auto const& f : items) {
        code += "    d = min(d, " + replaceAll(f, "$S", "") + "(p) - u_iso);\n";
    }
    for (auto const& f : casters) {
        code += "    d = min(d, " + replaceAll(f, "$S", "") + "(p));\n";
    }
    code += "    return max(d, cutTerm(p));\n}\n";

    m_params = cg.params();
    m_traceGrids = cg.grids();
    m_nodeFunctions = 0;
    for (size_t pos = 0; (pos = cg.code().find("float n", pos)) != std::string::npos; ++pos) {
        ++m_nodeFunctions;
    }

    if (code != m_traceCode || !m_traceProgram) {
        GLint units = 16;
        glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &units);
        GLint components = 1024;
        glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_COMPONENTS, &components);
        if (static_cast<int>(m_traceGrids.size()) + 3 > units) {
            m_error = "the scene has " + std::to_string(m_traceGrids.size()) + " distance grids, the GPU can sample " +
                      std::to_string(units - 3);
            m_traceProgram.reset();
        }
        else if (paramVec4s * 4 + 256 > components) {
            m_error = "the SDF trees have too many numbers for the GPU (" + std::to_string(m_params.size()) + ")";
            m_traceProgram.reset();
        }
        else {
            m_error.clear();
            m_traceProgram = compile(fullscreenVertex, traceHeader + code + traceBody, "ray marching shader");
            // GEOML_GUI_SHADER_DUMP=<file>: write the generated shader, for debugging
            if (char const* dump = std::getenv("GEOML_GUI_SHADER_DUMP")) {
                std::ofstream(dump) << traceHeader << code << traceBody;
            }
        }
        m_traceCode = code;
    }

    // upload what is new, free what is gone
    std::map<sdf::TriangleMesh const*, bool> usedMeshes;
    for (auto const& m : scene.meshes) {
        gpuMesh(m.mesh);
        usedMeshes[m.mesh.get()] = true;
    }
    for (auto it = m_meshes.begin(); it != m_meshes.end();) {
        if (!usedMeshes.count(it->first)) {
            glDeleteVertexArrays(1, &it->second.vao);
            glDeleteBuffers(1, &it->second.vbo);
            glDeleteBuffers(1, &it->second.ebo);
            it = m_meshes.erase(it);
        }
        else {
            ++it;
        }
    }
    std::map<sdf::Grid const*, bool> usedGrids;
    for (auto const& g : m_traceGrids) {
        gridTexture(g);
        usedGrids[g.get()] = true;
    }
    for (auto it = m_grids.begin(); it != m_grids.end();) {
        if (!usedGrids.count(it->first)) {
            glDeleteTextures(1, &it->second.texture);
            it = m_grids.erase(it);
        }
        else {
            ++it;
        }
    }
}

unsigned int RenderEngine::gridTexture(sdf::GridPtr const& grid)
{
    auto it = m_grids.find(grid.get());
    if (it != m_grids.end()) {
        return it->second.texture;
    }
    GpuGrid g;
    g.grid = grid;
    glGenTextures(1, &g.texture);
    glBindTexture(GL_TEXTURE_3D, g.texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage3D(GL_TEXTURE_3D, 0, GL_R16F, grid->nx(), grid->ny(), grid->nz(), 0, GL_RED, GL_FLOAT,
                 grid->values().data());
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_3D, 0);
    m_grids[grid.get()] = g;
    return g.texture;
}

RenderEngine::GpuMesh& RenderEngine::gpuMesh(std::shared_ptr<sdf::TriangleMesh const> const& mesh)
{
    auto it = m_meshes.find(mesh.get());
    if (it != m_meshes.end()) {
        return it->second;
    }
    GpuMesh g;
    g.mesh = mesh;
    std::vector<float> data;
    data.reserve(mesh->vertices.size() * 6);
    bool normals = mesh->normals.size() == mesh->vertices.size();
    for (size_t i = 0; i < mesh->vertices.size(); ++i) {
        sdf::V3 const& p = mesh->vertices[i];
        sdf::V3 n = normals ? mesh->normals[i] : sdf::V3(0, 0, 1);
        data.insert(data.end(), {float(p.x), float(p.y), float(p.z), float(n.x), float(n.y), float(n.z)});
    }
    std::vector<unsigned int> indices;
    indices.reserve(mesh->triangles.size() * 3);
    for (auto const& t : mesh->triangles) {
        indices.insert(indices.end(), {unsigned(t[0]), unsigned(t[1]), unsigned(t[2])});
    }
    glGenVertexArrays(1, &g.vao);
    glBindVertexArray(g.vao);
    glGenBuffers(1, &g.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g.vbo);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(data.size() * sizeof(float)), data.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &g.ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(indices.size() * sizeof(unsigned int)), indices.data(),
                 GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    glBindVertexArray(0);
    g.indexCount = static_cast<int>(indices.size());
    m_meshes[mesh.get()] = g;
    return m_meshes[mesh.get()];
}

void RenderEngine::resize(int width, int height)
{
    width = std::max(width, 1);
    height = std::max(height, 1);
    if (width == m_width && height == m_height) {
        return;
    }
    m_width = width;
    m_height = height;
    if (m_initialized) {
        deleteTargets();
        createTargets();
    }
    invalidate();
}

void RenderEngine::createTargets()
{
    auto texture2d = [&](GLenum internal, GLenum format, GLenum type, GLenum filter) {
        GLuint t = 0;
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, internal, m_width, m_height, 0, format, type, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        return t;
    };
    m_gNormal = texture2d(GL_RGBA16F, GL_RGBA, GL_FLOAT, GL_NEAREST);
    m_gAlbedo = texture2d(GL_RGBA16F, GL_RGBA, GL_FLOAT, GL_NEAREST);
    m_gDepth = texture2d(GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_FLOAT, GL_NEAREST);
    glGenFramebuffers(1, &m_gbufferFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_gbufferFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_gNormal, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, m_gAlbedo, 0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_gDepth, 0);

    m_accum = texture2d(GL_RGBA32F, GL_RGBA, GL_FLOAT, GL_LINEAR);
    glGenFramebuffers(1, &m_accumFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_accumFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_accum, 0);

    m_preview = texture2d(GL_RGBA16F, GL_RGBA, GL_FLOAT, GL_LINEAR);
    glGenFramebuffers(1, &m_previewFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_previewFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_preview, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void RenderEngine::deleteTargets()
{
    GLuint fbos[] = {m_gbufferFbo, m_accumFbo, m_previewFbo};
    GLuint textures[] = {m_gNormal, m_gAlbedo, m_gDepth, m_accum, m_preview};
    if (m_gbufferFbo) {
        glDeleteFramebuffers(3, fbos);
        glDeleteTextures(5, textures);
    }
    m_gbufferFbo = m_accumFbo = m_previewFbo = 0;
    m_gNormal = m_gAlbedo = m_gDepth = m_accum = m_preview = 0;
}

void RenderEngine::drawGBuffer(QMatrix4x4 const& viewProj, int w, int h)
{
    glBindFramebuffer(GL_FRAMEBUFFER, m_gbufferFbo);
    GLenum buffers[] = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
    glDrawBuffers(2, buffers);
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 0);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (m_scene.meshes.empty()) {
        return;
    }
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDisable(GL_CULL_FACE);
    m_gbufferProgram->bind();
    m_gbufferProgram->setUniformValue("u_vp", viewProj);
    sdf::Box3 b = m_bounds;
    int axis = std::clamp(m_settings.cutAxis, 0, 2);
    QVector3D n(axis == 0, axis == 1, axis == 2);
    double value = b.lo[axis] + m_settings.cutPosition * (b.hi[axis] - b.lo[axis]);
    if (m_settings.cutFlip) {
        n = -n;
        value = -value;
    }
    m_gbufferProgram->setUniformValue("u_cut", QVector4D(n, float(value)));
    m_gbufferProgram->setUniformValue("u_cutOn", sectionOn() ? 1 : 0);
    for (auto const& item : m_scene.meshes) {
        GpuMesh& g = gpuMesh(item.mesh);
        m_gbufferProgram->setUniformValue("u_color",
                                          QVector3D(linear(item.color.r), linear(item.color.g), linear(item.color.b)));
        glBindVertexArray(g.vao);
        glDrawElements(GL_TRIANGLES, g.indexCount, GL_UNSIGNED_INT, nullptr);
    }
    glBindVertexArray(0);
    m_gbufferProgram->release();
    glDisable(GL_DEPTH_TEST);
}

void RenderEngine::trace(QMatrix4x4 const& viewProj, int w, int h, bool path)
{
    glBindFramebuffer(GL_FRAMEBUFFER, path ? m_accumFbo : m_previewFbo);
    GLenum buffers[] = {GL_COLOR_ATTACHMENT0};
    glDrawBuffers(1, buffers);
    glViewport(0, 0, w, h);
    if (!m_traceProgram) {
        glClearColor(0.62f, 0.63f, 0.65f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        return;
    }
    if (path) {
        glEnable(GL_BLEND);
        glBlendColor(0, 0, 0, 1.0f / float(m_samples + 1));
        glBlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
    }
    QOpenGLShaderProgram& p = *m_traceProgram;
    p.bind();

    sdf::Box3 b = m_bounds.isEmpty() ? sdf::Box3::around(sdf::V3(), sdf::V3(1, 1, 1)) : m_bounds;
    double radius = std::max(0.5 * sdf::length(b.size()), 1e-6);
    sdf::V3 eye = m_camera.eye();
    double yaw = m_camera.yaw;
    double az = yaw + m_settings.sunAzimuth * pi / 180.0, el = m_settings.sunElevation * pi / 180.0;

    p.setUniformValue("u_invVP", viewProj.inverted());
    p.setUniformValue("u_eye", q3(eye));
    p.setUniformValue("u_res", QVector2D(float(w), float(h)));
    p.setUniformValue("u_pixelAngle", float(2.0 * std::tan(0.5 * m_camera.fovDeg * pi / 180.0) / h));
    p.setUniformValue("u_frame", m_frame);
    p.setUniformValue("u_path", path ? 1 : 0);
    p.setUniformValue("u_mode", static_cast<int>(m_settings.mode));
    p.setUniformValue("u_sunDir", q3(direction(az, el)));
    p.setUniformValue("u_rimDir", q3(direction(yaw + pi - 0.7, 0.3)));
    p.setUniformValue("u_fillDir", q3(direction(yaw - 1.5, 0.12)));
    float metal = 1, rough = 0.35;
    switch (m_settings.material) {
    case RenderSettings::Material::PolishedMetal: metal = 1; rough = 0.14f; break;
    case RenderSettings::Material::BrushedMetal: metal = 1; rough = 0.36f; break;
    case RenderSettings::Material::Ceramic: metal = 0; rough = 0.5f; break;
    case RenderSettings::Material::Plastic: metal = 0; rough = 0.28f; break;
    }
    p.setUniformValue("u_material", QVector2D(metal, rough));
    int axis = std::clamp(m_settings.cutAxis, 0, 2);
    QVector3D n(axis == 0, axis == 1, axis == 2);
    double value = b.lo[axis] + m_settings.cutPosition * (b.hi[axis] - b.lo[axis]);
    if (m_settings.cutFlip) {
        n = -n;
        value = -value;
    }
    p.setUniformValue("u_cut", QVector4D(n, float(value)));
    p.setUniformValue("u_cutOn", sectionOn() ? 1 : 0);
    p.setUniformValue("u_iso", float(m_settings.offset));
    p.setUniformValue("u_isoStep", float(isoStep(radius)));
    p.setUniformValue("u_groundZ", float(b.lo.z - 1e-4 * radius));
    p.setUniformValue("u_groundOn", m_settings.ground ? 1 : 0);
    p.setUniformValue("u_center", q3(b.center()));
    p.setUniformValue("u_radius", float(radius));
    double grow = std::max(m_settings.offset, 0.0);
    sdf::Box3 sb = m_sdfBounds.isEmpty() ? sdf::Box3{sdf::V3(1e30, 1e30, 1e30), sdf::V3(-1e30, -1e30, -1e30)}
                                         : m_sdfBounds.grown(1e-3 * radius + grow);
    sdf::Box3 ab = m_shadowBounds.isEmpty() ? sb : m_shadowBounds.grown(1e-3 * radius + grow);
    p.setUniformValue("u_sdfLo", q3(sb.lo));
    p.setUniformValue("u_sdfHi", q3(sb.hi));
    p.setUniformValue("u_allLo", q3(ab.lo));
    p.setUniformValue("u_allHi", q3(ab.hi));
    p.setUniformValue("u_casterEps", float(m_casterEps));
    p.setUniformValue("u_hasMeshes", m_scene.meshes.empty() ? 0 : 1);
    std::vector<float> params = m_params;
    params.resize(std::max<size_t>(4, (params.size() + 3) / 4 * 4), 0.0f);
    p.setUniformValueArray(sdf::Codegen::paramArray, params.data(), int(params.size() / 4), 4);
    std::vector<float> colors;
    for (auto const& s : m_scene.sdfs) {
        colors.insert(colors.end(), {linear(s.color.r), linear(s.color.g), linear(s.color.b)});
    }
    if (!colors.empty()) {
        p.setUniformValueArray("u_colors", colors.data(), int(colors.size() / 3), 3);
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_gNormal);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_gAlbedo);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, m_gDepth);
    p.setUniformValue("u_gNormal", 0);
    p.setUniformValue("u_gAlbedo", 1);
    p.setUniformValue("u_gDepth", 2);
    for (size_t i = 0; i < m_traceGrids.size(); ++i) {
        glActiveTexture(GLenum(GL_TEXTURE3 + i));
        glBindTexture(GL_TEXTURE_3D, gridTexture(m_traceGrids[i]));
        p.setUniformValue(("u_grid" + std::to_string(i)).c_str(), int(3 + i));
    }

    glBindVertexArray(m_emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    p.release();
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_BLEND);
}

bool RenderEngine::sectionOn() const
{
    return m_settings.cut || m_settings.mode == RenderSettings::Mode::Field;
}

double RenderEngine::isoStep(double radius) const
{
    if (m_settings.isoStep > 0) {
        return m_settings.isoStep;
    }
    // about 25 lines across the scene, at a round number: 1, 2 or 5 times a power of ten
    double raw = 2.0 * radius / 25.0;
    double e = std::pow(10.0, std::floor(std::log10(raw)));
    double m = raw / e;
    return e * (m < 1.5 ? 1.0 : m < 3.5 ? 2.0 : m < 7.5 ? 5.0 : 10.0);
}

void RenderEngine::display(unsigned int targetFbo)
{
    glBindFramebuffer(GL_FRAMEBUFFER, targetFbo);
    glViewport(0, 0, m_width, m_height);
    bool accumulated = m_samples >= 4;
    m_displayProgram->bind();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, accumulated ? m_accum : m_preview);
    m_displayProgram->setUniformValue("u_src", 0);
    m_displayProgram->setUniformValue("u_res", QVector2D(float(m_width), float(m_height)));
    m_displayProgram->setUniformValue("u_scale", float(accumulated ? 1.0 : m_previewScale));
    m_displayProgram->setUniformValue("u_exposure", float(m_settings.exposure));
    m_displayProgram->setUniformValue("u_tonemap", m_settings.mode == RenderSettings::Mode::XRay ? 0 : 1);
    glBindVertexArray(m_emptyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    m_displayProgram->release();
}

void RenderEngine::render(unsigned int targetFbo, bool interactive)
{
    if (!m_initialized || m_width <= 0) {
        return;
    }
    if (!m_gbufferFbo) {
        createTargets();
    }
    bool path = false;
    double scale = 1.0;
    if (interactive) {
        invalidate();
        scale = double(m_width) * m_height > 700.0 * 500.0 ? 0.5 : 1.0;
    }
    else if (m_previewValid && m_samples < m_settings.maxSamples) {
        path = true;
    }
    else if (m_previewValid) {
        display(targetFbo);
        return;
    }
    int w = std::max(1, int(std::lround(m_width * scale))), h = std::max(1, int(std::lround(m_height * scale)));

    sdf::Box3 b = m_bounds.isEmpty() ? sdf::Box3::around(sdf::V3(), sdf::V3(1, 1, 1)) : m_bounds;
    double radius = std::max(0.5 * sdf::length(b.size()), 1e-6);
    double d = sdf::length(m_camera.eye() - b.center());
    double nearPlane = std::max(d - 2.0 * radius, std::max(d, radius) * 1e-3);
    double farPlane = d + 2.0 * radius;
    QMatrix4x4 proj, view;
    proj.perspective(float(m_camera.fovDeg), float(m_width) / float(m_height), float(nearPlane), float(farPlane));
    if (path) {
        double jx = halton(m_samples % 1024 + 1, 2) - 0.5, jy = halton(m_samples % 1024 + 1, 3) - 0.5;
        proj(0, 2) -= float(2.0 * jx / w);
        proj(1, 2) -= float(2.0 * jy / h);
    }
    sdf::V3 eye = m_camera.eye();
    view.lookAt(q3(eye), q3(m_camera.target), QVector3D(0, 0, 1));
    QMatrix4x4 viewProj = proj * view;

    drawGBuffer(viewProj, w, h);
    trace(viewProj, w, h, path);
    if (path) {
        ++m_samples;
    }
    else {
        m_previewValid = !interactive;
        m_previewScale = scale;
        m_samples = 0;
    }
    ++m_frame;
    display(targetFbo);
}

} // namespace gui

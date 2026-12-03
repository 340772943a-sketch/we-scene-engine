#pragma once

namespace we::shaders {

inline constexpr const char* kCommonPrelude = R"GLSL(
#define GLSL 1
#define HLSL 0

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef M_PI_2
// In Wallpaper Engine's common.h, M_PI_2 is 2*PI (NOT PI/2)!
#define M_PI_2 6.28318530717958647692
#endif
#ifndef M_PI_HALF
#define M_PI_HALF 1.57079632679489661923
#endif
#ifndef M_PI_4
#define M_PI_4 0.785398163397448309616
#endif

#define CAST2(x) vec2(x)
#define CAST3(x) vec3(x)
#define CAST4(x) vec4(x)
#define CAST3X3(x) mat3(x)
#define CAST4X4(x) mat4(x)

#define frac fract
#define lerp mix
#define fmod mod
#define ddx dFdx
#define ddy dFdy

float _we_pow(float b, float e) { return pow(b, e); }
vec2 _we_pow(vec2 b, vec2 e) { return pow(b, e); }
vec3 _we_pow(vec3 b, vec3 e) { return pow(b, e); }
vec4 _we_pow(vec4 b, vec4 e) { return pow(b, e); }
vec2 _we_pow(vec2 b, float e) { return pow(b, vec2(e)); }
vec3 _we_pow(vec3 b, float e) { return pow(b, vec3(e)); }
vec4 _we_pow(vec4 b, float e) { return pow(b, vec4(e)); }
#define pow _we_pow

float saturate(float x) { return clamp(x, 0.0, 1.0); }
vec2 saturate(vec2 x) { return clamp(x, 0.0, 1.0); }
vec3 saturate(vec3 x) { return clamp(x, 0.0, 1.0); }
vec4 saturate(vec4 x) { return clamp(x, 0.0, 1.0); }

float atan2(float y, float x) { return atan(y, x); }
vec2 atan2(vec2 y, vec2 x) { return atan(y, x); }

vec4 mul(vec4 v, mat4 m) { return v * m; }
vec4 mul(mat4 m, vec4 v) { return m * v; }
vec3 mul(vec3 v, mat3 m) { return v * m; }
vec3 mul(mat3 m, vec3 v) { return m * v; }
vec2 mul(vec2 v, mat2 m) { return v * m; }
vec2 mul(mat2 m, vec2 v) { return m * v; }
mat4 mul(mat4 a, mat4 b) { return a * b; }
mat3 mul(mat3 a, mat3 b) { return a * b; }
mat2 mul(mat2 a, mat2 b) { return a * b; }

vec4 texSample2D(sampler2D s, vec2 uv) { return texture(s, uv); }
vec4 texSample2D(sampler2D s, vec3 uv) { return texture(s, uv.xy); }
vec4 texSample2D(sampler2D s, vec4 uv) { return texture(s, uv.xy); }
vec4 texSample2DLod(sampler2D s, vec2 uv, float lod) { return textureLod(s, uv, lod); }
vec4 texSample2DLod(sampler2D s, vec4 uv, float lod) { return textureLod(s, uv.xy, lod); }

vec3 rgb2hsv(vec3 c) {
    vec4 K = vec4(0.0, -1.0 / 3.0, 2.0 / 3.0, -1.0);
    vec4 p = mix(vec4(c.bg, K.wz), vec4(c.gb, K.xy), step(c.b, c.g));
    vec4 q = mix(vec4(p.xyw, c.r), vec4(c.r, p.yzx), step(p.x, c.r));
    float d = q.x - min(q.w, q.y);
    float e = 1.0e-10;
    return vec3(abs(q.z + (q.w - q.y) / (6.0 * d + e)), d / (q.x + e), q.x);
}

vec3 hsv2rgb(vec3 c) {
    vec4 K = vec4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    vec3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
    return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
}

float greyscale(vec3 c) {
    return dot(c, vec3(0.299, 0.587, 0.114));
}

vec2 rotateVec2(vec2 v, float angle) {
    float s = sin(angle);
    float c = cos(angle);
    return vec2(v.x * c - v.y * s, v.x * s + v.y * c);
}

float smoothStep(float a, float b, float x) {
    return smoothstep(a, b, x);
}

vec3 ContrastSaturationBrightness(vec3 color, float brt, float sat, float con) {
    vec3 brtColor = color * brt;
    vec3 intensity = vec3(dot(brtColor, vec3(0.2125, 0.7154, 0.0721)));
    vec3 satColor = mix(intensity, brtColor, sat);
    return mix(vec3(0.5), satColor, con);
}
)GLSL";

inline constexpr const char* kCommonBlending = R"GLSL(
#define BlendLinearDodge(base, blend) min((base) + (blend), vec3(1.0))
#define BlendScreen(base, blend) (1.0 - (1.0 - (base)) * (1.0 - (blend)))
#define BlendMultiply(base, blend) ((base) * (blend))
#define BlendDarken(base, blend) min((base), (blend))
#define BlendLighten(base, blend) max((base), (blend))
#define BlendDifference(base, blend) abs((base) - (blend))
#define BlendOverlay(base, blend) _we_blendOverlay((base), (blend))
#define BlendSoftLight(base, blend) _we_blendSoftLight((base), (blend))
#define BlendHardLight(base, blend) _we_blendHardLight((base), (blend))
#define BlendOpacity(base, blend, funcf, opacity) (funcf((base), (blend)) * (opacity) + (base) * (1.0 - (opacity)))

vec3 _we_blendOverlay(vec3 b, vec3 f) {
    return mix(2.0 * b * f, 1.0 - 2.0 * (1.0 - b) * (1.0 - f), step(0.5, b));
}

vec3 _we_blendSoftLight(vec3 b, vec3 f) {
    return mix(2.0 * b * f + b * b * (1.0 - 2.0 * f),
               sqrt(max(b, vec3(0.0))) * (2.0 * f - 1.0) + 2.0 * b * (1.0 - f),
               step(0.5, f));
}

vec3 _we_blendHardLight(vec3 b, vec3 f) {
    return _we_blendOverlay(f, b);
}

vec3 _we_blendColorDodge(vec3 b, vec3 f) {
    return min(vec3(1.0), b / max(vec3(0.0001), 1.0 - f));
}

vec3 _we_blendColorBurn(vec3 b, vec3 f) {
    return 1.0 - min(vec3(1.0), (1.0 - b) / max(vec3(0.0001), f));
}

vec3 _we_blendVividLight(vec3 b, vec3 f) {
    return mix(_we_blendColorBurn(b, 2.0 * f),
               _we_blendColorDodge(b, 2.0 * (f - 0.5)),
               step(0.5, f));
}

vec3 _we_blendLinearLight(vec3 b, vec3 f) {
    return clamp(b + 2.0 * f - 1.0, 0.0, 1.0);
}

vec3 _we_blendPinLight(vec3 b, vec3 f) {
    return mix(min(b, 2.0 * f), max(b, 2.0 * (f - 0.5)), step(0.5, f));
}

vec3 ApplyBlending(int mode, vec3 bg, vec3 fg, float alpha) {
    vec3 res = fg;
    if (mode == 0) { // Normal
        res = fg;
    } else if (mode == 1) { // Darken
        res = min(bg, fg);
    } else if (mode == 2) { // Multiply
        res = bg * fg;
    } else if (mode == 3) { // Color Burn
        res = _we_blendColorBurn(bg, fg);
    } else if (mode == 4) { // Linear Burn
        res = max(vec3(0.0), bg + fg - 1.0);
    } else if (mode == 5) { // Darker Color
        res = (greyscale(bg) < greyscale(fg)) ? bg : fg;
    } else if (mode == 6) { // Lighten
        res = max(bg, fg);
    } else if (mode == 7) { // Screen
        res = 1.0 - (1.0 - bg) * (1.0 - fg);
    } else if (mode == 8) { // Color Dodge
        res = _we_blendColorDodge(bg, fg);
    } else if (mode == 9) { // Linear Dodge (Add)
        res = bg + fg;
    } else if (mode == 10) { // Lighter Color
        res = (greyscale(bg) > greyscale(fg)) ? bg : fg;
    } else if (mode == 11) { // Overlay
        res = _we_blendOverlay(bg, fg);
    } else if (mode == 12) { // Soft Light
        res = _we_blendSoftLight(bg, fg);
    } else if (mode == 13) { // Hard Light
        res = _we_blendHardLight(bg, fg);
    } else if (mode == 14) { // Vivid Light
        res = _we_blendVividLight(bg, fg);
    } else if (mode == 15) { // Linear Light
        res = _we_blendLinearLight(bg, fg);
    } else if (mode == 16) { // Pin Light
        res = _we_blendPinLight(bg, fg);
    } else if (mode == 17) { // Hard Mix
        res = step(1.0, bg + fg);
    } else if (mode == 18) { // Difference
        res = abs(bg - fg);
    } else if (mode == 19) { // Exclusion
        res = bg + fg - 2.0 * bg * fg;
    } else if (mode == 20) { // Subtract
        res = max(vec3(0.0), bg - fg);
    } else if (mode == 21) { // Divide
        res = bg / max(vec3(0.0001), fg);
    } else if (mode == 22) { // Hue
        vec3 bh = rgb2hsv(bg);
        vec3 fh = rgb2hsv(fg);
        res = hsv2rgb(vec3(fh.x, bh.y, bh.z));
    } else if (mode == 23) { // Saturation
        vec3 bh = rgb2hsv(bg);
        vec3 fh = rgb2hsv(fg);
        res = hsv2rgb(vec3(bh.x, fh.y, bh.z));
    } else if (mode == 24) { // Color
        vec3 bh = rgb2hsv(bg);
        vec3 fh = rgb2hsv(fg);
        res = hsv2rgb(vec3(fh.x, fh.y, bh.z));
    } else if (mode == 25) { // Luminosity
        vec3 bh = rgb2hsv(bg);
        vec3 fh = rgb2hsv(fg);
        res = hsv2rgb(vec3(bh.x, bh.y, fh.z));
    } else if (mode == 26) { // Average
        res = (bg + fg) * 0.5;
    } else if (mode == 27) { // Negation
        res = 1.0 - abs(1.0 - bg - fg);
    } else if (mode == 28) { // Phoenix
        res = min(bg, fg) - max(bg, fg) + 1.0;
    } else if (mode == 29) { // Glow
        res = _we_blendColorDodge(fg, bg);
    } else if (mode == 30) { // Reflect
        res = _we_blendColorDodge(bg, fg);
    } else if (mode == 31) { // Additive (unclamped)
        return bg + fg * alpha;
    }
    return mix(bg, res, alpha);
}
)GLSL";

inline constexpr const char* kCommonComposite = R"GLSL(
#ifndef COMPOSITE
#define COMPOSITE 0
#endif
#ifndef BLENDMODE
#define BLENDMODE 0
#endif
#ifndef COMPOSITEMONO
#define COMPOSITEMONO 0
#endif

#if COMPOSITE != 0
uniform vec3 g_CompositeColor; // {"material":"compositecolor","default":"1 1 1"}
uniform float g_CompositeAlpha; // {"material":"compositealpha","default":1.0}
uniform vec2 g_CompositeOffset; // {"material":"compositeoffset","default":"0 0"}
#endif

vec2 ApplyCompositeOffset(vec2 uv, vec2 res) {
#if COMPOSITE != 0
    return uv + g_CompositeOffset / max(vec2(1.0), res);
#else
    return uv;
#endif
}

vec4 ApplyComposite(vec4 dst, vec4 src) {
#if COMPOSITEMONO
    src.rgb = vec3(greyscale(src.rgb));
#endif
#if COMPOSITE != 0
    src.rgb *= g_CompositeColor;
    src.a = saturate(src.a * g_CompositeAlpha);
#if COMPOSITE == 1
    return vec4(ApplyBlending(BLENDMODE, dst.rgb, src.rgb, src.a), max(dst.a, src.a));
#elif COMPOSITE == 2
    return vec4(ApplyBlending(BLENDMODE, src.rgb, dst.rgb, dst.a), max(dst.a, src.a));
#else
    return vec4(ApplyBlending(BLENDMODE, dst.rgb, src.rgb, dst.a), src.a * dst.a);
#endif
#else
    return src;
#endif
}
)GLSL";

inline constexpr const char* kCommonPerspective = R"GLSL(
mat3 squareToQuad(vec2 p0, vec2 p1, vec2 p2, vec2 p3) {
    vec2 d1 = p1 - p2;
    vec2 d2 = p3 - p2;
    vec2 s = p0 - p1 + p2 - p3;
    float denom = d1.x * d2.y - d2.x * d1.y;
    if (abs(denom) < 1e-6) {
        return mat3(1.0);
    }
    float g = (s.x * d2.y - d2.x * s.y) / denom;
    float h = (d1.x * s.y - s.x * d1.y) / denom;
    float a = p1.x - p0.x + g * p1.x;
    float b = p3.x - p0.x + h * p3.x;
    float c = p0.x;
    float d = p1.y - p0.y + g * p1.y;
    float e = p3.y - p0.y + h * p3.y;
    float f = p0.y;
    return mat3(
        a, d, g,
        b, e, h,
        c, f, 1.0
    );
}
)GLSL";

inline constexpr const char* kCommonBlur = R"GLSL(
#define blur3a(uv, dir) ( \
    texSample2D(g_Texture0, (uv)) * 0.5 + \
    texSample2D(g_Texture0, (uv) + (dir)) * 0.25 + \
    texSample2D(g_Texture0, (uv) - (dir)) * 0.25)
#define blur7a(uv, dir) ( \
    texSample2D(g_Texture0, (uv)) * 0.3125 + \
    texSample2D(g_Texture0, (uv) + (dir) * 1.0) * 0.234375 + \
    texSample2D(g_Texture0, (uv) - (dir) * 1.0) * 0.234375 + \
    texSample2D(g_Texture0, (uv) + (dir) * 2.0) * 0.09375 + \
    texSample2D(g_Texture0, (uv) - (dir) * 2.0) * 0.09375 + \
    texSample2D(g_Texture0, (uv) + (dir) * 3.0) * 0.015625 + \
    texSample2D(g_Texture0, (uv) - (dir) * 3.0) * 0.015625)
#define blur13a(uv, dir) ( \
    texSample2D(g_Texture0, (uv)) * 0.19648255 + \
    texSample2D(g_Texture0, (uv) + (dir) * 1.4117647) * 0.29690696 + \
    texSample2D(g_Texture0, (uv) - (dir) * 1.4117647) * 0.29690696 + \
    texSample2D(g_Texture0, (uv) + (dir) * 3.2941176) * 0.09447039 + \
    texSample2D(g_Texture0, (uv) - (dir) * 3.2941176) * 0.09447039 + \
    texSample2D(g_Texture0, (uv) + (dir) * 5.1764705) * 0.01038136 + \
    texSample2D(g_Texture0, (uv) - (dir) * 5.1764705) * 0.01038136)
#define blur3(uv, dir) (blur3a(uv, dir).rgb)
#define blur7(uv, dir) (blur7a(uv, dir).rgb)
#define blur13(uv, dir) (blur13a(uv, dir).rgb)
#define blurRadial3a(uv, center, scale) ( \
    texSample2D(g_Texture0, (uv)) * 0.5 + \
    texSample2D(g_Texture0, mix((uv), (center), 0.02 * (scale))) * 0.25 + \
    texSample2D(g_Texture0, mix((uv), (center), 0.04 * (scale))) * 0.25)
#define blurRadial7a(uv, center, scale) ( \
    texSample2D(g_Texture0, (uv)) * 0.3125 + \
    texSample2D(g_Texture0, mix((uv), (center), 0.015 * (scale))) * 0.234375 + \
    texSample2D(g_Texture0, mix((uv), (center), 0.030 * (scale))) * 0.234375 + \
    texSample2D(g_Texture0, mix((uv), (center), 0.045 * (scale))) * 0.09375 + \
    texSample2D(g_Texture0, mix((uv), (center), 0.060 * (scale))) * 0.09375 + \
    texSample2D(g_Texture0, mix((uv), (center), 0.075 * (scale))) * 0.015625 + \
    texSample2D(g_Texture0, mix((uv), (center), 0.090 * (scale))) * 0.015625)
#define blurRadial13a(uv, center, scale) blurRadial7a((uv), (center), (scale))
)GLSL";

// Built-in shaders
inline constexpr const char* kGenericImageVert = R"GLSL(
#version 330 core
layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec2 a_TexCoord;
uniform mat4 g_ModelViewProjectionMatrix;
uniform vec4 g_UvRect; // (u0, v0, uScale, vScale)
out vec2 v_TexCoord;
void main() {
    gl_Position = vec4(a_Position, 1.0) * g_ModelViewProjectionMatrix;
    v_TexCoord = a_TexCoord * g_UvRect.zw + g_UvRect.xy;
}
)GLSL";

inline constexpr const char* kGenericImageFrag = R"GLSL(
#version 330 core
in vec2 v_TexCoord;
uniform sampler2D g_Texture0;
uniform float g_Alpha;
uniform vec3 g_Color;
out vec4 FragColor;
void main() {
    vec4 c = texture(g_Texture0, v_TexCoord);
    FragColor = vec4(c.rgb * g_Color, c.a * g_Alpha);
}
)GLSL";

inline constexpr const char* kPuppetVert = R"GLSL(
#version 330 core
layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec2 a_TexCoord;
layout(location = 2) in uvec4 a_BoneIndices;
layout(location = 3) in vec4 a_BoneWeights;

uniform mat4 g_ModelViewProjectionMatrix;
uniform int g_NumBones;
uniform mat4 g_Bones[128];

out vec2 v_TexCoord;

void main() {
    vec4 p = vec4(a_Position, 1.0);
    if (g_NumBones > 0) {
        vec4 skinned = vec4(0.0);
        float wsum = 0.0;
        for (int i = 0; i < 4; ++i) {
            float w = a_BoneWeights[i];
            if (w > 0.0) {
                uint bi = min(a_BoneIndices[i], uint(min(g_NumBones - 1, 127)));
                skinned += (g_Bones[bi] * p) * w;
                wsum += w;
            }
        }
        if (wsum > 0.0001) {
            p = skinned / wsum;
        }
    }
    gl_Position = p * g_ModelViewProjectionMatrix;
    v_TexCoord = a_TexCoord;
}
)GLSL";

inline constexpr const char* kParticleVert = R"GLSL(
#version 330 core
layout(location = 0) in vec2 a_QuadPos;
layout(location = 1) in vec2 a_TexCoord;
layout(location = 2) in vec3 a_InstPos;
layout(location = 3) in vec2 a_InstSize;
layout(location = 4) in float a_InstRot;
layout(location = 5) in vec4 a_InstColor;

uniform mat4 g_ViewProj;

out vec2 v_TexCoord;
out vec4 v_Color;

void main() {
    float c = cos(a_InstRot);
    float s = sin(a_InstRot);
    vec2 scaled = a_QuadPos * a_InstSize;
    vec2 rotated = vec2(scaled.x * c - scaled.y * s, scaled.x * s + scaled.y * c);
    vec3 worldPos = a_InstPos + vec3(rotated, 0.0);
    gl_Position = vec4(worldPos, 1.0) * g_ViewProj;
    v_TexCoord = a_TexCoord;
    v_Color = a_InstColor;
}
)GLSL";

inline constexpr const char* kParticleFrag = R"GLSL(
#version 330 core
in vec2 v_TexCoord;
in vec4 v_Color;
uniform sampler2D g_Texture0;
uniform float g_Overbright;
out vec4 FragColor;
void main() {
    vec4 tex = texture(g_Texture0, v_TexCoord);
    vec4 col = tex * v_Color;
    col.rgb *= g_Overbright;
    if (col.a <= 0.001) discard;
    FragColor = col;
}
)GLSL";

inline constexpr const char* kFullscreenVert = R"GLSL(
#version 330 core
layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec2 a_TexCoord;
out vec2 v_TexCoord;
void main() {
    gl_Position = vec4(a_Position.xy, 0.0, 1.0);
    v_TexCoord = a_TexCoord;
}
)GLSL";

inline constexpr const char* kBloomExtractFrag = R"GLSL(
#version 330 core
in vec2 v_TexCoord;
uniform sampler2D g_Texture0;
uniform float g_Threshold;
out vec4 FragColor;
void main() {
    vec3 c = texture(g_Texture0, v_TexCoord).rgb;
    float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float contrib = smoothstep(g_Threshold, g_Threshold + 0.25, lum);
    FragColor = vec4(c * contrib, 1.0);
}
)GLSL";

inline constexpr const char* kBloomBlurFrag = R"GLSL(
#version 330 core
in vec2 v_TexCoord;
uniform sampler2D g_Texture0;
uniform vec2 g_Direction;
out vec4 FragColor;
void main() {
    const float w[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);
    vec3 res = texture(g_Texture0, v_TexCoord).rgb * w[0];
    for (int i = 1; i < 5; ++i) {
        vec2 off = g_Direction * float(i) * 1.5;
        res += texture(g_Texture0, v_TexCoord + off).rgb * w[i];
        res += texture(g_Texture0, v_TexCoord - off).rgb * w[i];
    }
    FragColor = vec4(res, 1.0);
}
)GLSL";

inline constexpr const char* kBloomCombineFrag = R"GLSL(
#version 330 core
in vec2 v_TexCoord;
uniform sampler2D g_SceneTex;
uniform sampler2D g_BloomTex;
uniform float g_Strength;
uniform vec3 g_Tint;
uniform vec2 g_UvScale;
uniform vec2 g_UvOffset;
out vec4 FragColor;
void main() {
    vec2 uv = v_TexCoord * g_UvScale + g_UvOffset;
    vec3 scene = texture(g_SceneTex, uv).rgb;
    vec3 bloom = texture(g_BloomTex, uv).rgb;
    vec3 col = scene + bloom * g_Tint * g_Strength * 0.35;
    FragColor = vec4(col, 1.0);
}
)GLSL";

inline constexpr const char* kVideoNv12Frag = R"GLSL(
#version 330 core
in vec2 v_TexCoord;
uniform sampler2D g_TexY;
uniform sampler2D g_TexUV;
uniform int g_FullRange;
uniform int g_Bt709;
out vec4 FragColor;
void main() {
    float y = texture(g_TexY, v_TexCoord).r;
    vec2 uv = texture(g_TexUV, v_TexCoord).rg - vec2(0.5);
    if (g_FullRange == 0) {
        y = (y - 16.0 / 255.0) * (255.0 / 219.0);
        uv *= (255.0 / 224.0);
    }
    vec3 rgb;
    if (g_Bt709 != 0) {
        rgb = vec3(
            y + 1.5748 * uv.y,
            y - 0.187324 * uv.x - 0.468124 * uv.y,
            y + 1.8556 * uv.x
        );
    } else {
        rgb = vec3(
            y + 1.402 * uv.y,
            y - 0.344136 * uv.x - 0.714136 * uv.y,
            y + 1.772 * uv.x
        );
    }
    FragColor = vec4(clamp(rgb, 0.0, 1.0), 1.0);
}
)GLSL";

inline constexpr const char* kVideoYuv420Frag = R"GLSL(
#version 330 core
in vec2 v_TexCoord;
uniform sampler2D g_TexY;
uniform sampler2D g_TexU;
uniform sampler2D g_TexV;
uniform int g_FullRange;
uniform int g_Bt709;
out vec4 FragColor;
void main() {
    float y = texture(g_TexY, v_TexCoord).r;
    float u = texture(g_TexU, v_TexCoord).r - 0.5;
    float v = texture(g_TexV, v_TexCoord).r - 0.5;
    if (g_FullRange == 0) {
        y = (y - 16.0 / 255.0) * (255.0 / 219.0);
        u *= (255.0 / 224.0);
        v *= (255.0 / 224.0);
    }
    vec3 rgb;
    if (g_Bt709 != 0) {
        rgb = vec3(
            y + 1.5748 * v,
            y - 0.187324 * u - 0.468124 * v,
            y + 1.8556 * u
        );
    } else {
        rgb = vec3(
            y + 1.402 * v,
            y - 0.344136 * u - 0.714136 * v,
            y + 1.772 * u
        );
    }
    FragColor = vec4(clamp(rgb, 0.0, 1.0), 1.0);
}
)GLSL";

} // namespace we::shaders

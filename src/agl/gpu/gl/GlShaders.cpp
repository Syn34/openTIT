// openTIT - The GL backend's own shaders, chosen by the console programs' names.
#if defined(OPENTIT_HAS_SDL)

#include "agl/gpu/gl/GlShaders.h"

#include "agl/gpu/gl/GlMaterials.h"
#include "platform/Platform.h"

#include <algorithm>
#include <chrono>
#include <initializer_list>
#include <string_view>
#include <vector>

namespace agl::gpu::gl {

namespace {

// Vertex attributes: 0 position, 1 bone weights, 2 normal, 3 colour,
// 7 bone indices, 8 texture coordinates, 14 tangent, 15 binormal. The vertex
// and fragment constant registers are the ones the port's technique code
// uploads to (AglShaderClasses.cpp).

const char kVertexHeader[] = R"(
layout(std140) uniform VertexConstants { vec4 vc[468]; };
#ifdef VERTEX_LIGHTS
#define LIGHT(i) vc[16 + (i)]
#endif
)";

const char kVertexSource[] = R"(
layout(location = 0) in vec4 aPosition;
layout(location = 1) in vec4 aWeights;
layout(location = 2) in vec4 aNormal;
layout(location = 3) in vec4 aColor;
layout(location = 7) in vec4 aBones;
layout(location = 8) in vec4 aTexCoord;
layout(location = 14) in vec4 aTangent;
layout(location = 15) in vec4 aBinormal;
uniform int uAttributes;
uniform vec4 uClipScale;
uniform vec4 uClipOffset;
out vec4 vColor;
out vec2 vTexCoord;
out float vFog;
out vec3 vPosition;      // in the item's space, as the lights
out vec3 vNormal;
out vec3 vTangent;
out vec3 vBinormal;
out vec4 vClip;
#ifdef CLIP_PLANES
out float gl_ClipDistance[6];
#endif

void main()
{
    vec4 clip;
    vTexCoord = aTexCoord.xy;
    vFog = 0.0;
    vPosition = aPosition.xyz;
    vNormal = aNormal.xyz;
    vTangent = aTangent.xyz;
    vBinormal = aBinormal.xyz;
#ifdef SCREEN_PASS
    clip = aPosition;
    vColor = vc[1];
#ifdef CONSTANT_COLOR
    vColor = vc[CONSTANT_COLOR];
#endif
#ifdef UV_SHIFT
    vTexCoord += vc[UV_SHIFT].zw;
#endif
#else
    vec4 position = vec4(aPosition.xyz, 1.0);
#ifdef POSITION_SCALE
    position.xyz *= vc[POSITION_SCALE].x;
#endif
#ifdef EXTRUDE
    position.xyz += aNormal.xyz * vc[EXTRUDE].w;
#endif
#ifdef SKINNED
    // The palette starts at register 0x40, three rows per bone.
    // NOTE: the bone index attribute is assumed to hold plain bone numbers.
    vec4 rows[3] = vec4[3](vec4(0.0), vec4(0.0), vec4(0.0));
    for (int i = 0; i < 4; ++i) {
        int bone = 64 + 3 * int(aBones[i] + 0.5);
        for (int r = 0; r < 3; ++r)
            rows[r] += vc[min(bone + r, 467)] * aWeights[i];
    }
    position = vec4(dot(rows[0], position), dot(rows[1], position), dot(rows[2], position), 1.0);
    mat3 turn = transpose(mat3(rows[0].xyz, rows[1].xyz, rows[2].xyz));
    vNormal = turn * vNormal;
    vTangent = turn * vTangent;
    vBinormal = turn * vBinormal;
#endif
    vPosition = position.xyz;
    clip = vec4(dot(vc[0], position), dot(vc[1], position), dot(vc[2], position), dot(vc[3], position));
#ifdef LINE_DEPTH
    // Lines lie a little in front of what they outline: the depth of a point at the distance w + x,
    // with (x, .., 1 / near, (near - far) / (near * far)).
    clip.z = (1.0 / (clip.w + vc[LINE_DEPTH].x) - vc[LINE_DEPTH].z) / vc[LINE_DEPTH].w * clip.w;
#endif
    vColor = (uAttributes & 8) != 0 ? aColor : vec4(1.0);
#ifdef CONSTANT_COLOR
    vColor = vc[CONSTANT_COLOR];
#endif
#ifdef OPACITY
    vColor.a *= vc[OPACITY].a;
#endif
#ifdef UV_TRANSFORM
    vTexCoord = aTexCoord.x * vc[UV_TRANSFORM].xy + aTexCoord.y * vc[UV_TRANSFORM + 1].xy + vc[UV_TRANSFORM].zw;
#endif
#ifdef FOG
    vFog = clamp((clip.z - vc[32].x) * vc[32].y, 0.0, 1.0) * vc[32].w;
#endif
#endif
    vClip = clip;
#ifdef CLIP_PLANES
    for (int i = 0; i < 6; ++i)
        gl_ClipDistance[i] = dot(vc[CLIP_PLANES + i], clip);
#endif
    gl_Position = clip * uClipScale + clip.w * uClipOffset;
}
)";

// Lines of any width: core GL only draws thin ones. Each line becomes a rectangle that reaches
// half its width past both ends, which also closes the corners between lines.
const char kWideLineRename[] = "#define vColor vLineColor\n";
const char kWideLineSource[] = R"(
layout(lines) in;
layout(triangle_strip, max_vertices = 4) out;
in vec4 vLineColor[];
out vec4 vColor;
uniform vec4 uLine;      // line width, viewport size (pixels)
void main()
{
    vec4 a = gl_in[0].gl_Position;
    vec4 b = gl_in[1].gl_Position;
    // Cut off what lies behind the eye.
    const float kNear = 0.01;
    if (a.w < kNear && b.w < kNear)
        return;
    if (a.w < kNear)
        a = mix(a, b, (kNear - a.w) / (b.w - a.w));
    else if (b.w < kNear)
        b = mix(b, a, (kNear - b.w) / (a.w - b.w));
    vec2 along = (b.xy / b.w - a.xy / a.w) * uLine.yz;
    float size = length(along);
    along = size > 0.0001 ? along / size : vec2(1.0, 0.0);
    vec2 ahead = along * uLine.x / uLine.yz;
    vec2 aside = vec2(-along.y, along.x) * uLine.x / uLine.yz;
    vColor = vLineColor[0];
    gl_Position = vec4(a.xy + (aside - ahead) * a.w, a.zw); EmitVertex();
    gl_Position = vec4(a.xy - (aside + ahead) * a.w, a.zw); EmitVertex();
    vColor = vLineColor[1];
    gl_Position = vec4(b.xy + (aside + ahead) * b.w, b.zw); EmitVertex();
    gl_Position = vec4(b.xy + (ahead - aside) * b.w, b.zw); EmitVertex();
    EndPrimitive();
}
)";

const char kFragmentHeader[] = R"(
uniform vec4 fc[34];
#ifdef READS_VERTEX_CONSTANTS
layout(std140) uniform VertexConstants { vec4 vc[468]; };
#endif
uniform vec2 uDepthBounds;
#ifdef PIXEL_LIGHTS
#define LIGHT(i) fc[16 + (i)]
#endif
)";

// What every fragment shader starts with.
const char kFragmentCommon[] = R"(
uniform int uAttributes;
// Of each unit: the scale of its coordinates (images addressed in texels),
// whether it is stored in sRGB, whether it has an image at all.
uniform vec4 uUnits[6];
uniform vec2 uUnitOffsets[6];   // where a texture that is part of a surface starts in it
uniform sampler2D uTexture0;
uniform sampler2D uTexture1;
uniform sampler2D uTexture2;
uniform sampler2D uTexture3;
uniform sampler2D uTexture4;
uniform sampler2D uTexture5;
uniform samplerCube uCube;
uniform int uCubeUnit;     // the unit whose image is the cube, -1 = none
uniform int uAlphaFunc;
uniform float uAlphaRef;
layout(location = 0) out vec4 oColor;

vec4 Decode(vec4 texel, int unit)
{
    if (uUnits[unit].z < 0.5)
        return texel;
    vec3 low = texel.rgb / 12.92;
    vec3 high = pow((texel.rgb + 0.055) / 1.055, vec3(2.4));
    return vec4(mix(high, low, vec3(lessThanEqual(texel.rgb, vec3(0.04045)))), texel.a);
}
#define SAMPLE_(unit, uv) Decode(texture(uTexture##unit, (uv) * uUnits[unit].xy + uUnitOffsets[unit]), unit)
#define SAMPLE(unit, uv) SAMPLE_(unit, uv)
#define HAS_UNIT(unit) (uUnits[unit].w > 0.5)

vec4 Texture0(vec2 uv) { return SAMPLE(0, uv); }

bool AlphaTestPasses(float alpha)
{
    float a = floor(alpha * 255.0 + 0.5);
    switch (uAlphaFunc) {
    case 0: return false;
    case 1: return a < uAlphaRef;
    case 2: return a == uAlphaRef;
    case 3: return a <= uAlphaRef;
    case 4: return a > uAlphaRef;
    case 5: return a != uAlphaRef;
    case 6: return a >= uAlphaRef;
    default: return true;
    }
}

// Distance from the eye of a depth buffer value; 'terms' = (.., .., 1 / near, (near - far) / (near * far)).
float EyeDistance(float depth, vec4 terms) { return 1.0 / max(depth * terms.w + terms.z, 0.000001); }
)";

const char kFragmentSource[] = R"(
in vec4 vColor;
in vec2 vTexCoord;
in float vFog;
in vec3 vPosition;
in vec3 vNormal;
in vec4 vClip;

void main()
{
    vec4 color = vColor;
#if defined(FS_ANGLE_RAMP)
    // A ramp of colours by the angle at which the surface is seen (constant 3: the direction of
    // the view in the item's space).
    // NOTE: constant 0 (the material's first three values) is read as a tint when it has one.
    color = SAMPLE(1, vec2(abs(dot(normalize(vNormal), normalize(fc[3].xyz))), 0.5));
    if (dot(fc[0].rgb, fc[0].rgb) > 0.0)
        color.rgb *= fc[0].rgb;
    color *= vColor;
#elif defined(FS_TEXTURE)
    color = Texture0(vTexCoord);
#elif defined(FS_TEXTURE_COLOR)
    color = Texture0(vTexCoord) * vColor;
#elif defined(FS_TEXTURE_CONSTANT)
    color = Texture0(vTexCoord) * fc[0];
#elif defined(FS_TEXTURE_FADED)
    // An opaque picture laid over with one weight.
    color = vec4(Texture0(vTexCoord).rgb * float(FS_TEXTURE_FADED), fc[0].x);
#elif defined(FS_SHAPE)
    // The texture is a shape, filled with a colour.
    color = vec4(fc[0].rgb, Texture0(vTexCoord).a);
#elif defined(FS_BRIGHT_MASK)
    // Adds the second picture where the first is brighter than constant 0.
    color.rgb = Texture0(vTexCoord).rgb;
    color.rgb = min(color.rgb + SAMPLE(1, vTexCoord).rgb * vec3(greaterThan(color.rgb, fc[0].rgb)), 1.0);
    color.a = fc[0].a;
#elif defined(FS_THRESHOLD)
    color = Texture0(vTexCoord) - fc[0];
#elif defined(FS_BLUR)
    // The offsets of the samples are constants; their weights fall off as a Gaussian.
    vec4 sum = vec4(0.0);
    float total = 0.0;
    const float kSpread = FS_BLUR > 3 ? 2.05 : 0.85;    // in samples
    for (int tap = 0; tap < FS_BLUR; ++tap) {
        float x = float(tap - FS_BLUR / 2) / kSpread;
        float weight = exp(-0.5 * x * x);
        sum += Texture0(vTexCoord + fc[tap].xy) * weight;
        total += weight;
    }
    color = sum / total;
#elif defined(FS_MONOCHROME)
    float grey = dot(Texture0(vTexCoord).rgb, vec3(0.2125, 0.7154, 0.0721));
#ifdef INVERT
    grey = 1.0 - grey;
#endif
    color = vec4(grey * vColor.rgb, vColor.a);
#elif defined(FS_FOCUS)
    // The blurred frame, weighted by how far the pixel (depth in unit 1) is
    // out of focus: constant 1 = (focus distance, range, ..).
    float depth = texture(uTexture1, vTexCoord * uUnits[1].xy).r;
#ifdef DIRECTIONAL
    vec4 place = vec4(vTexCoord, depth, 1.0);
    vec4 view = vec4(dot(fc[2], place), dot(fc[3], place), dot(fc[4], place), dot(fc[5], place));
    float away = abs(dot(view.xyz / view.w, fc[6].xyz)) - fc[1].x;
#else
    float away = EyeDistance(depth, fc[1]) - fc[1].x;
#endif
    away /= max(fc[1].y, 0.0001);
#ifdef BOTH_SIDES
    float weight = abs(away);
#else
    float weight = clamp(away, 0.0, 1.0);
#endif
    color = vec4(Texture0(vTexCoord).rgb, HAS_UNIT(1) ? fc[0].a * weight : 0.0);
#elif defined(FS_CONSTANT)
    color = fc[FS_CONSTANT];
#elif defined(FS_DEPTH)
    gl_FragDepth = texture(uTexture0, vTexCoord * uUnits[0].xy).r;
#elif defined(FS_SHADOW)
    // One cascade of the sun's shadow: constant 0 = the shadow colour, 1 = (filter size, distance and
    // length of the fade), 2 = (1 / near, (near - far) / (near * far)); vertex constants 2..5 take a
    // pixel and its depth into the shadow map. TAPS samples (the fifth or third in the middle), each
    // blended from four compared texels as the console's shadow filter did.
    // CASTER_NEAR: weaker close to the caster (constant 7.x = where it is full; characters shade
    // themselves with it). CASTER_FAR: weaker far from it (7.w = where it starts, 7.z = how long).
    float depth = texture(uTexture0, vTexCoord * uUnits[0].xy).r;
    if (depth < uDepthBounds.x || depth > uDepthBounds.y)
        discard;
    vec4 pixel = vec4(vTexCoord, depth, 1.0);
    vec4 place = vec4(dot(vc[2], pixel), dot(vc[3], pixel), dot(vc[4], pixel), dot(vc[5], pixel));
    place.xyz /= place.w;
    float shade = 0.0;
    if (all(greaterThanEqual(place.xyz, vec3(0.0))) && all(lessThanEqual(place.xyz, vec3(1.0)))) {
        float casters = 1.0;
        for (int i = 0; i < TAPS; ++i) {
            vec2 offset = i == 4 || (TAPS & 1) == 1 && i == TAPS - 1 ? vec2(0.0)
                        : (i < 2 ? vec2(1.0) : vec2(1.0, -1.0)) * ((i & 1) == 0 ? 1.0 : -1.0);
            offset *= fc[1].xy * (TAPS == 2 ? 0.5 : 1.0);
            vec2 texel = (clamp(place.xy + offset, 0.0, 1.0) * uUnits[1].xy + uUnitOffsets[1]) *
                         vec2(textureSize(uTexture1, 0)) - 0.5;
            ivec2 base = ivec2(floor(texel));
            ivec2 last = textureSize(uTexture1, 0) - 1;
            vec4 depths = vec4(texelFetch(uTexture1, clamp(base, ivec2(0), last), 0).r,
                               texelFetch(uTexture1, clamp(base + ivec2(1, 0), ivec2(0), last), 0).r,
                               texelFetch(uTexture1, clamp(base + ivec2(0, 1), ivec2(0), last), 0).r,
                               texelFetch(uTexture1, clamp(base + ivec2(1, 1), ivec2(0), last), 0).r);
            vec4 behind = vec4(lessThan(depths, vec4(place.z)));
            vec2 part = fract(texel);
            shade += mix(mix(behind.x, behind.y, part.x), mix(behind.z, behind.w, part.x), part.y);
            casters = min(casters, min(min(depths.x, depths.y), min(depths.z, depths.w)));
        }
        shade /= float(TAPS);
#if defined(CASTER_NEAR)
        shade *= clamp((place.z - casters) / max(fc[7].x, 0.000001), 0.0, 1.0);
#elif defined(CASTER_FAR)
        shade *= 1.0 - clamp((place.z - casters - fc[7].w) / max(fc[7].z, 0.000001), 0.0, 1.0);
#endif
    }
    float away = 1.0 / max(fc[2].x + depth * fc[2].y, 0.000001);
    shade *= 1.0 - clamp((away - fc[1].z) / max(fc[1].w, 0.0001), 0.0, 1.0);
    color = vec4(fc[0].rgb, fc[0].a * shade);
#elif defined(FS_PROJECTED_LIGHT)
    // A light texture on whatever is behind the box being drawn: constants 0..3 take a pixel and its
    // depth into the texture, 4 = how long it fades in at its start and out at its end.
    vec2 screen = gl_FragCoord.xy / vec2(textureSize(uTexture0, 0));
    vec4 pixel = vec4(screen, texelFetch(uTexture0, ivec2(gl_FragCoord.xy), 0).r, 1.0);
    vec4 place = vec4(dot(fc[0], pixel), dot(fc[1], pixel), dot(fc[2], pixel), dot(fc[3], pixel));
    place.xyz /= place.w;
    if (any(lessThan(place.xyz, vec3(0.0))) || any(greaterThan(place.xyz, vec3(1.0))))
        discard;
    color = SAMPLE(1, place.xy) * vColor;
#ifdef DEPTH_CUT
    color *= min(clamp(place.z / fc[4].x, 0.0, 1.0), clamp((1.0 - place.z) / fc[4].y, 0.0, 1.0));
#endif
#elif defined(FS_DECAL)
    // Only on the surface that is seen: the depth image (unit 1) holds this triangle's depth, give or
    // take the rounding of the program that drew it.
    float slack = 0.5 * fwidth(gl_FragCoord.z) + 4e-6;
    if (abs(texelFetch(uTexture1, ivec2(gl_FragCoord.xy), 0).r - gl_FragCoord.z) > slack)
        discard;
    vec4 at = vec4(vPosition, 1.0);
    vec4 place = vec4(dot(vc[4], at), dot(vc[5], at), dot(vc[6], at), dot(vc[7], at));
    place.xyz /= place.w;
    if (place.w <= 0.0 || any(lessThan(place.xyz, vec3(0.0))) || any(greaterThan(place.xyz, vec3(1.0))))
        discard;
    color = SAMPLE(0, place.xy) * vColor;
#ifdef DECAL_FADE
    color *= min(clamp(place.z / vc[DECAL_FADE].x, 0.0, 1.0), clamp((1.0 - place.z) / vc[DECAL_FADE].y, 0.0, 1.0));
#endif
#elif defined(FS_SCREEN_WARP)
    // The frame behind, moved by two scrolling layers of the map in unit 1 (constants 1 and 2:
    // offset, strength, scale), as far as the mesh's opacity says. Alpha 1 marks what must not
    // be smeared: there the pixel keeps its place.
    vec2 screen = vec2(0.5 + 0.5 * vClip.x / vClip.w, 0.5 - 0.5 * vClip.y / vClip.w);
    vec2 shift = vec2(0.0);
    for (int layer = 1; layer <= 2; ++layer)
        shift += (SAMPLE(1, vTexCoord * fc[layer].w + fc[layer].xy).ab - 0.5) * fc[layer].z;
    color = Texture0(screen + shift * vColor.a);
    if (color.a < 1.0)
        color.rgb = Texture0(screen).rgb;
    color = vec4(color.rgb * vColor.rgb, 1.0);
#elif defined(FS_SCATTER)
    // Light smeared away from the sun (constant 0) in eight steps: constant 1 = (length, weight of
    // the first step, decay, brightness).
    vec2 stride = (vTexCoord - fc[0].xy) * fc[1].x / 8.0;
    vec3 sum = Texture0(vTexCoord).rgb;
    float weight = fc[1].y;
    for (int i = 1; i <= 8; ++i) {
        sum += Texture0(vTexCoord - stride * float(i)).rgb * weight;
        weight *= fc[1].z;
    }
    color = vec4(sum * fc[1].w * fc[2].rgb, fc[2].a);
#elif defined(FS_SMEAR)
    // The mean of four pictures along the movement.
    color = (Texture0(vTexCoord) + Texture0(vTexCoord + fc[0].xy) + Texture0(vTexCoord + 2.0 * fc[0].xy) +
             Texture0(vTexCoord + 3.0 * fc[0].xy)) * 0.25;
#elif defined(FS_DARKEN)
    // The world darkens with the distance: constant 1 = (where that starts, over what length, least
    // darkness).
    float away = EyeDistance(texture(uTexture0, vTexCoord * uUnits[0].xy).r, fc[0]);
    color = vec4(0.0, 0.0, 0.0, clamp((away - fc[1].x) / fc[1].y, 0.0, 1.0) / (1.0 - fc[1].z) + fc[1].z);
#elif defined(FS_NOISE)
    // Three moving layers of a noise texture (transforms in constants 0..8, weights in 9) in the
    // colour of constant 10, inside a mask whose edge waves (11, 12: width, waves, phase), over the
    // bloom.
    vec4 noise = vec4(0.0, 0.0, 0.0, 1.0);
    for (int layer = 0; layer < 3; ++layer)
        noise.rgb += SAMPLE(0, vTexCoord.x * fc[layer * 3].xy + vTexCoord.y * fc[layer * 3 + 1].xy + fc[layer * 3 + 2].xy).rgb * fc[9][layer];
    vec2 wave = vec2(sin(vTexCoord.y * fc[11].y + fc[11].z) * fc[11].x, sin(vTexCoord.x * fc[12].y + fc[12].z) * fc[12].x);
    color = noise * fc[10] * SAMPLE(1, vTexCoord + wave);
#ifdef WITH_BLOOM
    color.rgb = mix(SAMPLE(2, vTexCoord).rgb * fc[9].w * 4.0, color.rgb, color.a);
#endif
#elif defined(FS_THERMAL)
    // The picture in one tint (constant 0) with noise (2) and scan lines (3: darkest, brightest,
    // how close), inside a dark frame.
    // NOTE: the second kind of the program is drawn like the first.
    float level = mix(fc[2].x, fc[2].y, SAMPLE(1, vTexCoord * vc[1].zw + vc[1].xy).r);
    level *= mix(fc[3].x, fc[3].y, clamp(sin(vTexCoord.y * fc[3].z), 0.0, 1.0));
    color = vec4(Texture0(vTexCoord).rgb * SAMPLE(2, vTexCoord).rgb * level * fc[0].rgb * fc[0].a, 1.0);
#elif defined(FS_THERMAL_OBJECT)
    // Living things glow in the colours of a ramp: the brightness of the picture, more at their
    // outline (constant 4: exponent, strength, share, opacity), with the noise and scan lines of
    // the whole view.
    vec2 screen = vec2(0.5 + 0.5 * vClip.x / vClip.w, 0.5 - 0.5 * vClip.y / vClip.w);
    vec3 normal = normalize(cross(dFdx(vPosition), dFdy(vPosition)));
    float edge = pow(1.001 - clamp(abs(dot(normal, normalize(fc[0].xyz - vPosition))), 0.0, 1.0), fc[4].x);
    float heat = dot(Texture0(screen).rgb, vec3(0.2125, 0.7154, 0.0721)) + edge * fc[4].y * fc[4].z;
    float level = mix(fc[2].x, fc[2].y, SAMPLE(1, (screen + fc[1].xy) * fc[1].zw).r);
    level *= mix(fc[3].x, fc[3].y, clamp(sin(screen.y * fc[3].z), 0.0, 1.0));
    color = vec4(SAMPLE(3, vec2(heat, 0.0)).rgb * SAMPLE(2, screen).rgb * level, fc[4].w);
#endif
#ifdef ALPHA_SLOT
    // (lowest alpha, the item's opacity)
    color.a = max(color.a, fc[ALPHA_SLOT].x) * fc[ALPHA_SLOT].y;
#endif
#ifdef FOG
    color.rgb = mix(color.rgb, fc[32].rgb, vFog);
#endif
    if (!AlphaTestPasses(color.a))
        discard;
    oColor = color;
}
)";

const char kPresentVertexSource[] = R"(
out vec2 vTexCoord;
void main()
{
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));
    vTexCoord = vec2(corner.x, 1.0 - corner.y);   // row 0 of a frame is its top
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)";

const char kPresentFragmentSource[] = R"(
in vec2 vTexCoord;
uniform sampler2D uTexture0;
uniform float uAlphaRef;   // the display gamma
layout(location = 0) out vec4 oColor;
void main()
{
    oColor = vec4(pow(texture(uTexture0, vTexCoord).rgb, vec3(1.0 / uAlphaRef)), 1.0);
}
)";

// Morphological antialiasing, the pass the console ran on its SPUs (see AglMlaa.h) for one
// pixel: where a run of edges between two rows or columns bends, the pixel takes the share of
// the colour across the edge that the straightened outline cuts off it.
const char kSmoothFragmentSource[] = R"(
uniform sampler2D uTexture0;
layout(location = 0) out vec4 oColor;
const float kThreshold = float(0x59) / 255.0;
const int kMaxRun = 10;
ivec2 gSize;

vec4 At(ivec2 p) { return texelFetch(uTexture0, p, 0); }
bool Inside(ivec2 p) { return all(greaterThanEqual(p, ivec2(0))) && all(lessThan(p, gSize)); }
bool Edge(ivec2 a, ivec2 b)
{
    return Inside(a) && Inside(b) && any(greaterThan(abs(At(a) - At(b)), vec4(kThreshold)));
}

// How the outline ends: towards this pixel's line (0.5), the other one (-0.5) or straight on.
float EndHeight(ivec2 last, ivec2 next, ivec2 side)
{
    return Edge(last, next) ? 0.5 : (Edge(last + side, next + side) ? -0.5 : 0.0);
}

vec4 Share(ivec2 p, ivec2 side, ivec2 along)
{
    if (!Edge(p, p + side))
        return vec4(0.0);
    int before = 0, after = 0;
    while (before < kMaxRun && Edge(p - along * (before + 1), p - along * (before + 1) + side))
        ++before;
    while (after < kMaxRun && Edge(p + along * (after + 1), p + along * (after + 1) + side))
        ++after;
    float h0 = EndHeight(p - along * before, p - along * (before + 1), side);
    float h1 = EndHeight(p + along * after, p + along * (after + 1), side);
    float t = (float(before) + 0.5) / float(before + after + 1);
    float height;
    if (h0 * h1 < 0.0)
        height = mix(h0, h1, t);
    else
        height = t < 0.5 ? h0 * (1.0 - 2.0 * t) : h1 * (2.0 * t - 1.0);
    return (At(p + side) - At(p)) * clamp(height, 0.0, 0.5);
}

void main()
{
    gSize = textureSize(uTexture0, 0);
    ivec2 p = ivec2(gl_FragCoord.xy);
    oColor = At(p) + Share(p, ivec2(0, 1), ivec2(1, 0)) + Share(p, ivec2(0, -1), ivec2(1, 0)) +
             Share(p, ivec2(1, 0), ivec2(0, 1)) + Share(p, ivec2(-1, 0), ivec2(0, 1));
}
)";

// The 'bodies' follow the version line and the defines.
GLuint CompileStage(GLenum stage, const std::string& defines, std::initializer_list<const char*> bodies)
{
    const Functions& gl = g_gl;
    const GLuint shader = gl.CreateShader(stage);
    std::vector<const char*> parts = { "#version 330 core\n", defines.c_str() };
    parts.insert(parts.end(), bodies.begin(), bodies.end());
    gl.ShaderSource(shader, GLsizei(parts.size()), parts.data(), nullptr);
    gl.CompileShader(shader);
    return shader;
}

// Hands a program to the driver. Nothing is asked about it here: that would wait until it is
// done, which FinishProgram does.
GlProgram StartProgram(const std::string& defines, std::initializer_list<const char*> vertexBody,
                       std::initializer_list<const char*> fragmentBody, const char* geometryBody = nullptr)
{
    const Functions& gl = g_gl;
    GlProgram program;
    program.id = gl.CreateProgram();
    std::vector<GLuint> stages = { CompileStage(GL_VERTEX_SHADER, defines, vertexBody),
                                   CompileStage(GL_FRAGMENT_SHADER, defines, fragmentBody) };
    if (geometryBody)
        stages.push_back(CompileStage(GL_GEOMETRY_SHADER, defines, { geometryBody }));
    for (const GLuint stage : stages)
        gl.AttachShader(program.id, stage);
    gl.LinkProgram(program.id);
    for (const GLuint stage : stages)
        gl.DeleteShader(stage);     // goes with the program
    program.clipPlanes = defines.find("#define CLIP_PLANES") != std::string::npos;
    return program;
}

// Looks a started program's uniforms up; one that failed is reported and gets the id 0.
void FinishProgram(GlProgram& program, const std::string& defines)
{
    const Functions& gl = g_gl;
    GLint ok = 0;
    gl.GetProgramiv(program.id, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        gl.GetProgramInfoLog(program.id, sizeof(log), nullptr, log);
        plat::Log(plat::LogLevel::Error, "gpu(gl): program does not link:\n%s%s\n", defines.c_str(), log);
        GLuint stages[3] = {};
        GLsizei count = 0;
        gl.GetAttachedShaders(program.id, 3, &count, stages);
        for (GLsizei i = 0; i < count; ++i) {
            gl.GetShaderInfoLog(stages[i], sizeof(log), nullptr, log);
            if (log[0])
                plat::Log(plat::LogLevel::Error, "gpu(gl): its shader:\n%s\n", log);
        }
        gl.DeleteProgram(program.id);
        program.id = 0;
        return;
    }
    program.clipScale = gl.GetUniformLocation(program.id, "uClipScale");
    program.clipOffset = gl.GetUniformLocation(program.id, "uClipOffset");
    program.attributes = gl.GetUniformLocation(program.id, "uAttributes");
    program.branches = gl.GetUniformLocation(program.id, "uBranches");
    program.fragmentConstants = gl.GetUniformLocation(program.id, "fc");
    program.units = gl.GetUniformLocation(program.id, "uUnits");
    program.unitOffsets = gl.GetUniformLocation(program.id, "uUnitOffsets");
    program.cubeUnit = gl.GetUniformLocation(program.id, "uCubeUnit");
    program.alphaFunc = gl.GetUniformLocation(program.id, "uAlphaFunc");
    program.alphaRef = gl.GetUniformLocation(program.id, "uAlphaRef");
    program.line = gl.GetUniformLocation(program.id, "uLine");
    program.instanced = gl.GetUniformLocation(program.id, "uInstanced");
    program.depthBounds = gl.GetUniformLocation(program.id, "uDepthBounds");
    gl.UseProgram(program.id);
    for (int unit = 0; unit < kUsedTextureUnits; ++unit) {
        const std::string name = "uTexture" + std::to_string(unit);
        const GLint texture = gl.GetUniformLocation(program.id, name.c_str());
        if (texture < 0)
            continue;
        gl.Uniform1i(texture, unit);
        program.usedUnits |= 1u << unit;
    }
    if (const GLint cube = gl.GetUniformLocation(program.id, "uCube"); cube >= 0)
        gl.Uniform1i(cube, kCubeBindingUnit);
    const GLuint block = gl.GetUniformBlockIndex(program.id, "VertexConstants");
    if (block != GL_INVALID_INDEX)
        gl.UniformBlockBinding(program.id, block, kVertexConstantBinding);
}

GlProgram LinkProgram(std::initializer_list<const char*> vertexBody, std::initializer_list<const char*> fragmentBody)
{
    GlProgram program = StartProgram("", vertexBody, fragmentBody);
    FinishProgram(program, "");
    return program;
}

constexpr GLenum kCompletionStatus = 0x91B1;    // GL_COMPLETION_STATUS_KHR

// What a program name means: the #defines that build its replacement.
struct Recipe {
    Support support = Support::Unsupported;
    std::string defines;
};

struct NamedRecipe {
    const char* name;
    Support support;
    const char* defines;
};

// Programs with a replacement of their own, by fragment program name.
const NamedRecipe kRecipes[] = {
    // Primitives and the GUI.
    { "FlatColor", Support::Exact, "#define CONSTANT_COLOR 4\n" },
    { "PrimTxr", Support::Exact, "#define FS_TEXTURE_COLOR\n" },
    { "PrimNoTxr", Support::Exact, "" },
    { "SimpleColorTxr", Support::Exact, "#define CONSTANT_COLOR 4\n#define FS_TEXTURE_COLOR\n" },
    { "SimpleColorTxrUV", Support::Exact,
      "#define CONSTANT_COLOR 6\n#define UV_TRANSFORM 4\n#define FS_TEXTURE_COLOR\n#define ALPHA_SLOT 0\n" },
    // The ink lines of the outline pass: colour, position scale and the pull towards the eye.
    { "LineOutline", Support::Exact,
      "#define WIDE_LINES\n#define CONSTANT_COLOR 4\n#define POSITION_SCALE 5\n#define LINE_DEPTH 6\n" },
    { "Outline", Support::Exact, "#define EXTRUDE 4\n#define FS_CONSTANT 0\n" },
    { "PostProc_Warp", Support::Exact, "#define FS_TEXTURE_COLOR\n" },
    { "PostProc_ThermalObject", Support::Exact, "#define FS_THERMAL_OBJECT\n" },
    { "PostProc_ThermalObject_N", Support::Exact, "#define FS_THERMAL_OBJECT\n" },
    { "ProjTxr_Deferred", Support::Exact,
      "#define CONSTANT_COLOR 4\n#define FS_PROJECTED_LIGHT\n#define DEPTH_CUT\n" },
    { "ProjTxr_Deferred_NF", Support::Exact, "#define CONSTANT_COLOR 4\n#define FS_PROJECTED_LIGHT\n" },
    { "SlyProjTxr", Support::Exact,
      "#define DECAL_FADE 9\n#define CONSTANT_COLOR 8\n#define READS_VERTEX_CONSTANTS\n#define FS_DECAL\n#define CLIP_PLANES 33\n" },
    { "SlyProjTxr_SS", Support::Approximate,
      "#define DECAL_FADE 9\n#define CONSTANT_COLOR 8\n#define READS_VERTEX_CONSTANTS\n#define FS_DECAL\n#define CLIP_PLANES 33\n" },
    { "ProjTxr", Support::Approximate, "#define READS_VERTEX_CONSTANTS\n#define FS_DECAL\n#define CLIP_PLANES 33\n" },
    { "AngleIndex", Support::Approximate, "#define FS_ANGLE_RAMP\n#define FOG\n#define ALPHA_SLOT 2\n" },
    // Depth only: the colour is masked or does not matter.
    { "ZPass", Support::Exact, "" },
    { "ShadowMap_Depth", Support::Exact, "" },
    { "ShadowMap_Depth_SK", Support::Exact, "#define SKINNED\n" },
    { "StencilShadow", Support::Exact, "" },
    { "StencilShadow_DrawQuad", Support::Exact, "#define SCREEN_PASS\n#define CONSTANT_COLOR 0\n" },
    // Full screen passes.
    { "PostProc_Copy", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE\n" },
    { "PostProc_Fill", Support::Exact, "#define SCREEN_PASS\n" },
    { "PostProc_RenderTxr", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE_CONSTANT\n" },
    { "PostProc_RenderAlphaTxr", Support::Exact, "#define SCREEN_PASS\n#define FS_SHAPE\n" },
    { "PostProc_BlitMask", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE_CONSTANT\n" },
    { "PostProc_AdditiveMask", Support::Exact, "#define SCREEN_PASS\n#define FS_BRIGHT_MASK\n" },
    { "PostProc_CopyScale", Support::Exact, "#define SCREEN_PASS\n#define UV_SHIFT 0\n#define FS_TEXTURE_CONSTANT\n" },
    { "PostProc_UpSample4x", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE_FADED 1\n" },
    { "PostProc_BloomApply", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE_FADED 4\n" },
    { "PostProc_BloomUpSample4x", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE_CONSTANT\n" },
    { "PostProc_DownSampleDepth", Support::Exact, "#define SCREEN_PASS\n#define FS_DEPTH\n" },
    { "PostProc_GodRaysScatter", Support::Exact, "#define SCREEN_PASS\n#define FS_SCATTER\n" },
    { "PostProc_MotionTrailSmear", Support::Exact, "#define SCREEN_PASS\n#define FS_SMEAR\n" },
    { "Sly_PostProc_DarkScreen", Support::Exact, "#define SCREEN_PASS\n#define FS_DARKEN\n" },
    { "PostProc_BloomNoise", Support::Exact, "#define SCREEN_PASS\n#define FS_NOISE\n#define WITH_BLOOM\n" },
    { "PostProc_BloomNoise_NoBloom", Support::Exact, "#define SCREEN_PASS\n#define FS_NOISE\n" },
    { "PostProc_ThermalVision", Support::Exact,
      "#define SCREEN_PASS\n#define READS_VERTEX_CONSTANTS\n#define FS_THERMAL\n" },
    { "PostProc_ThermalVision_MN", Support::Approximate,
      "#define SCREEN_PASS\n#define READS_VERTEX_CONSTANTS\n#define FS_THERMAL\n" },
    { "PostProc_DownSample4x", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE\n" },
    { "PostProc_BloomDownSample4x", Support::Exact, "#define SCREEN_PASS\n#define FS_THRESHOLD\n" },
    { "PostProc_BloomCopyThreshold", Support::Exact, "#define SCREEN_PASS\n#define FS_THRESHOLD\n" },
    { "PostProc_GuassianBlur11H", Support::Exact, "#define SCREEN_PASS\n#define FS_BLUR 11\n" },
    { "PostProc_GuassianBlur11V", Support::Exact, "#define SCREEN_PASS\n#define FS_BLUR 11\n" },
    { "PostProc_GuassianBlur03H", Support::Exact, "#define SCREEN_PASS\n#define FS_BLUR 3\n" },
    { "PostProc_GuassianBlur03V", Support::Exact, "#define SCREEN_PASS\n#define FS_BLUR 3\n" },
    { "PostProc_DofApply", Support::Exact, "#define SCREEN_PASS\n#define FS_FOCUS\n" },
    { "PostProc_DofApply_NB", Support::Exact, "#define SCREEN_PASS\n#define FS_FOCUS\n#define BOTH_SIDES\n" },
    { "PostProc_DofApply_DIR", Support::Exact, "#define SCREEN_PASS\n#define FS_FOCUS\n#define DIRECTIONAL\n" },
    { "PostProc_DofApply_DIR_NB", Support::Exact,
      "#define SCREEN_PASS\n#define FS_FOCUS\n#define DIRECTIONAL\n#define BOTH_SIDES\n" },
    { "PostProc_Monochrome", Support::Exact, "#define SCREEN_PASS\n#define FS_MONOCHROME\n" },
    { "PostProc_InvMonochrome", Support::Exact, "#define SCREEN_PASS\n#define FS_MONOCHROME\n#define INVERT\n" },
};

bool StartsWith(std::string_view text, std::string_view prefix)
{
    return text.substr(0, prefix.size()) == prefix;
}

bool Contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

Recipe ChooseRecipe(std::string_view vertex, std::string_view fragment)
{
    Recipe recipe;
    const std::string skinned = Contains(vertex, "_SK") ? "#define SKINNED\n" : "";
    for (const NamedRecipe& named : kRecipes) {
        if (fragment != named.name)
            continue;
        recipe.support = named.support;
        recipe.defines = named.defines + skinned;
        return recipe;
    }
    if (StartsWith(fragment, "ShadowMap_DeferredShadow")) {
        recipe.support = Support::Exact;
        recipe.defines = "#define SCREEN_PASS\n#define READS_VERTEX_CONSTANTS\n#define FS_SHADOW\n";
        // The last character is the number of samples, one without it.
        const char last = fragment.back();
        recipe.defines += "#define TAPS " + std::string(1, last >= '2' && last <= '5' ? last : '1') + "\n";
        if (Contains(fragment, "_ONF"))
            recipe.defines += "#define CASTER_NEAR\n";
        else if (Contains(fragment, "_OFRF"))
            recipe.defines += "#define CASTER_FAR\n";
        return recipe;
    }
    if (StartsWith(fragment, "ScreenWarp") || StartsWith(fragment, "SlyScreenWarp")) {
        recipe.support = Support::Exact;
        recipe.defines = "#define FS_SCREEN_WARP\n";
        if (Contains(vertex, "_UVX"))
            recipe.defines += "#define UV_TRANSFORM 8\n";
        // NOTE: the lights of the "_Lit" programs are left out.
        if (StartsWith(fragment, "SlyScreenWarp"))
            recipe.defines += "#define OPACITY 4\n#define FOG\n";
        return recipe;
    }
    if (ChooseMaterial(vertex, fragment, recipe.defines))
        recipe.support = Support::Exact;
    return recipe;
}

} // namespace

ShaderLibrary::Entry& ShaderLibrary::Start(const std::string& defines)
{
    const auto [it, isNew] = m_programs.try_emplace(defines);
    if (isNew) {
        const bool wideLines = defines.find("#define WIDE_LINES") != std::string::npos;
        const bool material = defines.find("#define MATERIAL") == 0;
        it->second.program = material
            ? StartProgram(defines, { kVertexHeader, kMaterialLightSource, kMaterialVertexSource },
                           { kFragmentHeader, kMaterialLightSource, kFragmentCommon, kMaterialFragmentSource })
            : StartProgram(defines, { wideLines ? kWideLineRename : "", kVertexHeader, kVertexSource },
                           { kFragmentHeader, kFragmentCommon, kFragmentSource }, wideLines ? kWideLineSource : nullptr);
    }
    return it->second;
}

const GlProgram* ShaderLibrary::Build(const std::string& defines)
{
    Entry& entry = Start(defines);
    if (!entry.ready) {
        FinishProgram(entry.program, defines);
        entry.ready = true;
    }
    return entry.program.id ? &entry.program : nullptr;
}

void ShaderLibrary::Want(const char* vertexName, const char* fragmentName)
{
    Recipe recipe = ChooseRecipe(vertexName, fragmentName);
    if (recipe.support != Support::Unsupported && m_asked.insert(recipe.defines).second)
        m_wanted.push_back(std::move(recipe.defines));
}

void ShaderLibrary::WantEffects()
{
    for (const NamedRecipe& named : kRecipes)
        Want(named.name, named.name);
}

void ShaderLibrary::Advance()
{
    if (m_wanted.empty() && m_building.empty())
        return;
    using Clock = std::chrono::steady_clock;
    constexpr auto kLongest = std::chrono::milliseconds(3);
    const Clock::time_point start = Clock::now();
    if (!g_gl.parallelCompile) {
        // One at least; the driver may take longer than the time left for it.
        do {
            Build(m_wanted.front());
            m_wanted.pop_front();
        } while (!m_wanted.empty() && Clock::now() - start < kLongest);
        return;
    }
    // The driver has threads for this: all are handed over, and taken as they are done.
    while (!m_wanted.empty() && Clock::now() - start < kLongest) {
        m_building.push_back({ &Start(m_wanted.front()), m_wanted.front() });
        m_wanted.pop_front();
    }
    const auto finished = [&](const Building& b) {
        if (b.entry->ready)
            return true;
        if (Clock::now() - start >= kLongest)
            return false;
        GLint done = 0;
        g_gl.GetProgramiv(b.entry->program.id, kCompletionStatus, &done);
        if (done)
            Build(b.defines);
        return done != 0;
    };
    m_building.erase(std::remove_if(m_building.begin(), m_building.end(), finished), m_building.end());
}

const GlProgram* ShaderLibrary::Find(const ProgramInfo* vertex, const ProgramInfo* fragment)
{
    const auto key = std::make_pair(vertex, fragment);
    if (const auto it = m_pairs.find(key); it != m_pairs.end())
        return it->second;

    const char* vertexName = vertex ? vertex->name : "(unnamed)";
    const char* fragmentName = fragment ? fragment->name : "(unnamed)";
    const Recipe recipe = ChooseRecipe(vertexName, fragmentName);
    const GlProgram* program = recipe.support == Support::Unsupported ? nullptr : Build(recipe.defines);
    m_pairs[key] = program;
    if (recipe.support != Support::Exact && m_reported.insert(fragmentName).second) {
        plat::Log(plat::LogLevel::Warning, "gpu(gl): shader %s (vertex %s) %s\n", fragmentName, vertexName,
                  program ? "is approximated" : "is not supported, its draws are left out");
    }
    return program;
}

const GlProgram* ShaderLibrary::GetPresentProgram()
{
    if (m_present.id == 0)
        m_present = LinkProgram({ kPresentVertexSource }, { kPresentFragmentSource });
    return m_present.id ? &m_present : nullptr;
}

const GlProgram* ShaderLibrary::GetSmoothProgram()
{
    if (m_smooth.id == 0)
        m_smooth = LinkProgram({ kPresentVertexSource }, { kSmoothFragmentSource });
    return m_smooth.id ? &m_smooth : nullptr;
}

void ShaderLibrary::Destroy()
{
    if (m_smooth.id)
        g_gl.DeleteProgram(m_smooth.id);
    m_smooth = GlProgram{};
    for (auto& [defines, entry] : m_programs)
        g_gl.DeleteProgram(entry.program.id);
    m_wanted.clear();
    m_building.clear();
    m_asked.clear();
    if (m_present.id)
        g_gl.DeleteProgram(m_present.id);
    m_programs.clear();
    m_pairs.clear();
    m_present = GlProgram{};
}

} // namespace agl::gpu::gl

#endif

// openTIT - The GL backend's own shaders, chosen by the console programs' names.
#if defined(OPENTIT_HAS_SDL)

#include "agl/gpu/gl/GlShaders.h"

#include "platform/Platform.h"

#include <initializer_list>
#include <string_view>
#include <vector>

namespace agl::gpu::gl {

namespace {

// Vertex attributes: 0 position, 1 bone weights, 2 normal, 3 colour,
// 7 bone indices, 8 texture coordinates, 14 tangent, 15 binormal. The vertex
// and fragment constant registers are the ones the port's technique code
// uploads to (AglShaderClasses.cpp).

// Shared by both stages: the light constants as UploadLightBlock lays them
// out (ambient, sun colour, direction towards the sun, then position,
// colour and attenuation of each local light), all in the item's space.
const char kLightSource[] = R"(
uniform int uAttributes;

#ifdef LIGHT
vec3 LocalLight(int first, vec3 position, vec3 normal)
{
    vec4 place = LIGHT(first);
    vec4 fall = LIGHT(first + 2);
    // Directional lights come in the same slots, as a unit vector and an
    // attenuation of (1, 0, 0, w).
    // NOTE: told apart by those values; the console's test is not known.
    float size = dot(place.xyz, place.xyz);
    if (fall.x == 1.0 && fall.y == 0.0 && abs(size - 1.0) < 0.001)
        return LIGHT(first + 1).rgb * max(dot(normal, place.xyz), 0.0) * fall.w;
    vec3 towards = place.xyz - position;
    float range = max(length(towards), 0.0001);
    float strength = max(fall.w / max(fall.x + fall.y * range, 0.0001), 0.0);
    return LIGHT(first + 1).rgb * max(dot(normal, towards / range), 0.0) * strength;
}

vec3 Lights(vec3 position, vec3 normal)
{
    vec3 sum = LIGHT(0).rgb + LIGHT(1).rgb * max(dot(normal, LIGHT(2).xyz), 0.0);
    for (int i = 0; i < LOCAL_LIGHTS; ++i)
        sum += LocalLight(3 + 3 * i, position, normal);
    return sum;
}
#endif
)";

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
uniform vec4 uClipScale;
uniform vec4 uClipOffset;
out vec4 vColor;
out vec2 vTexCoord;
out vec2 vLayerCoord;
out float vFog;
out vec3 vPosition;      // in the item's space, as the lights
out vec3 vNormal;
out vec3 vTangent;
out vec3 vBinormal;
out vec3 vReflection;    // in view space
#ifdef CLIP_PLANES
out float gl_ClipDistance[6];
#endif

void main()
{
    vec4 clip;
    vTexCoord = aTexCoord.xy;
    vLayerCoord = aTexCoord.xy;
    vFog = 0.0;
    vPosition = aPosition.xyz;
    vNormal = aNormal.xyz;
    vTangent = aTangent.xyz;
    vBinormal = aBinormal.xyz;
    vReflection = vec3(0.0, 0.0, 1.0);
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
#ifdef SHELL
    // One shell of the fur: pushed out along the normal and bent the way the fur is combed.
    position.xyz += (aNormal.xyz + vc[SHELL].xyz) * vc[SHELL].w;
#endif
#ifdef WAVES
    // Two sine waves run over the water: (2 pi / length, height, phase, ..) from WAVES on, then
    // their directions. They are laid out in the world, so neighbouring pieces join up, and
    // raise the surface along its up axis (12).
    // NOTE: the last values of the two waves (30 and 15 by default) are read as the distance at
    // which the waves start to go down and the way it takes them, after how the game chooses
    // the programs without waves.
    {
        vec3 place = vec3(dot(vc[4], position), dot(vc[5], position), dot(vc[6], position));
        float ahead = dot(vc[8].xyz - position.xyz, vc[9].xyz);
        float size = 1.0 - clamp((ahead - vc[WAVES].w) / max(vc[WAVES + 1].w, 0.001), 0.0, 1.0);
        for (int i = 0; i < 2; ++i) {
            vec4 wave = vc[WAVES + i];
            vec3 along = vc[WAVES + 2 + i].xyz;
            float angle = dot(place, along) * wave.x + wave.z;
            position.xyz += vc[12].xyz * (sin(angle) * wave.y * size);
            vNormal -= along * (cos(angle) * wave.x * wave.y * size);
        }
    }
#endif
    vPosition = position.xyz;
#ifdef WORLD_MATRIX
    // Registers 0..3 are the view-projection alone.
    position = vec4(dot(vc[4], position), dot(vc[5], position), dot(vc[6], position), 1.0);
#endif
    clip = vec4(dot(vc[0], position), dot(vc[1], position), dot(vc[2], position), dot(vc[3], position));
#ifdef TOWARDS_EYE
    // Depth of a point a little closer to the eye: with the eye distance w the depth is a + b / w.
    float a = dot(vc[2].xyz, vc[3].xyz) / max(dot(vc[3].xyz, vc[3].xyz), 1e-12);
    float b = vc[2].w - a * vc[3].w;
    if (clip.w > 2.0 * vc[TOWARDS_EYE].x)
        clip.z = (a + b / (clip.w - vc[TOWARDS_EYE].x)) * clip.w;
#endif
    vColor = (uAttributes & 8) != 0 ? aColor : vec4(1.0);
#ifdef CONSTANT_COLOR
    vColor = vc[CONSTANT_COLOR];
#endif
#ifdef TINT
    vColor.rgb *= vc[TINT].rgb;
#endif
#ifdef FIN_EYE
    // Fins stand on the surface and only show where one looks along it.
    {
        float facing = abs(dot(normalize(vNormal), normalize(vc[FIN_EYE].xyz - vPosition)));
        vColor.a *= clamp(1.0 - 2.0 * facing, 0.0, 1.0);
    }
#endif
#ifdef TINT_ALPHA
    vColor.a *= vc[TINT_ALPHA].a;
#endif
#ifdef UV_TRANSFORM
    vTexCoord = aTexCoord.x * vc[UV_TRANSFORM].xy + aTexCoord.y * vc[UV_TRANSFORM + 1].xy + vc[UV_TRANSFORM].zw;
#endif
    if ((uAttributes & 4) != 0) {
        vec3 normal = normalize(vNormal);
#ifdef VERTEX_LIGHTS
        vec3 light = Lights(vPosition, normal);
#ifdef SUN
        // Fur also gets the scene's sun (colour, direction), which reaches round the hairs, and
        // the ambient cube, already in the material's tint.
        // NOTE: how these add up is the port's choice.
        light += vc[SUN].rgb * (0.5 + 0.5 * dot(normal, vc[SUN + 1].xyz));
#ifdef AMBIENT_CUBE
        vec3 world = normalize(vec3(dot(vc[WORLD_ROWS].xyz, normal), dot(vc[WORLD_ROWS + 1].xyz, normal), dot(vc[WORLD_ROWS + 2].xyz, normal)));
        ivec3 side = ivec3(lessThan(world, vec3(0.0)));
        light += world.x * world.x * vc[AMBIENT_CUBE + side.x].rgb + world.y * world.y * vc[AMBIENT_CUBE + 2 + side.y].rgb +
                 world.z * world.z * vc[AMBIENT_CUBE + 4 + side.z].rgb;
#endif
#endif
        vColor.rgb *= light;
#endif
#ifdef ENV_VERTEX_BASIS
        vec3 mirrored = reflect(normalize(vPosition - vc[ENV_VERTEX_BASIS + 3].xyz), normal);
        vReflection = mat3(vc[ENV_VERTEX_BASIS].xyz, vc[ENV_VERTEX_BASIS + 1].xyz, vc[ENV_VERTEX_BASIS + 2].xyz) * mirrored;
#endif
    }
#ifdef FOG
    vFog = clamp((clip.w - vc[32].x) * vc[32].y, 0.0, 1.0) * vc[32].w;
#endif
#endif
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

const char kFragmentSource[] = R"(
in vec4 vColor;
in vec2 vTexCoord;
in vec2 vLayerCoord;
in float vFog;
in vec3 vPosition;
in vec3 vNormal;
in vec3 vTangent;
in vec3 vBinormal;
in vec3 vReflection;
// Of each unit: the scale of its coordinates (images addressed in texels),
// whether it is stored in sRGB, whether it has an image at all.
uniform vec4 uUnits[6];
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
#define SAMPLE_(unit, uv) Decode(texture(uTexture##unit, (uv) * uUnits[unit].xy), unit)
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

#ifdef MATERIAL
vec3 SurfaceNormal()
{
    vec3 normal = normalize(vNormal);
#ifdef NORMAL_UNIT
    // Constant 0: x = depth of the bumps.
    // NOTE: only the first two channels are used; the third one is rebuilt.
    if (HAS_UNIT(NORMAL_UNIT)) {
        vec3 bump = vec3(SAMPLE(NORMAL_UNIT, vTexCoord).xy * 2.0 - 1.0, 0.0);
        bump.z = sqrt(max(1.0 - dot(bump.xy, bump.xy), 0.0));
#ifdef BUMP_DEPTH
        bump.xy *= BUMP_DEPTH;
#else
        bump.xy *= fc[0].x;
#endif
        vec3 tangent = vTangent;
        vec3 binormal = vBinormal;
        if ((uAttributes & 0xC000) != 0xC000) {
            // No tangents in the mesh: from how the coordinates run.
            vec3 px = dFdx(vPosition), py = dFdy(vPosition);
            vec2 tx = dFdx(vTexCoord), ty = dFdy(vTexCoord);
            vec3 a = cross(py, normal), b = cross(normal, px);
            tangent = a * tx.x + b * ty.x;
            binormal = a * tx.y + b * ty.y;
            float size = max(dot(tangent, tangent), dot(binormal, binormal));
            float scale = size > 0.0 ? inversesqrt(size) : 0.0;
            tangent *= scale;
            binormal *= scale;
        }
        normal = normalize(tangent * bump.x + binormal * bump.y + normal * bump.z);
    }
#endif
    return normal;
}

// NOTE: read as a sphere map, by its view space basis and the "S" in the
// names of the environment programs.
vec4 Environment(vec3 direction)
{
#ifdef ENV_UNIT
    if (uCubeUnit == ENV_UNIT)
        return Decode(texture(uCube, direction), ENV_UNIT);
    float m = 2.0 * length(direction + vec3(0.0, 0.0, 1.0));
    vec2 uv = direction.xy / max(m, 0.0001);
    return SAMPLE(ENV_UNIT, vec2(0.5 + uv.x, 0.5 - uv.y));
#else
    return vec4(0.0);
#endif
}

// Two layers of a scrolling map move the texture coordinates. Each layer has a transform of
// three rows (u axis, v axis, offset) and a strength in constant 1.
#ifdef WARP_ROW
#ifndef WARP_STRENGTH
#define WARP_STRENGTH fc[1]
#endif
vec2 WarpedCoord(vec2 uv)
{
    if (!HAS_UNIT(1))
        return uv;
    vec2 moved = uv;
    for (int layer = 0; layer < 2; ++layer) {
        vec2 at = uv.x * WARP_ROW(layer * 3).xy + uv.y * WARP_ROW(layer * 3 + 1).xy + WARP_ROW(layer * 3 + 2).xy;
        moved += (SAMPLE(1, at).xy * 2.0 - 1.0) * WARP_STRENGTH[layer];
    }
    return moved;
}
#else
vec2 WarpedCoord(vec2 uv) { return uv; }
#endif

vec4 Material()
{
    vec4 color = Texture0(WarpedCoord(vTexCoord));
    vec4 light = vColor;
    vec3 specular = vec3(0.0);
#ifdef DECAL_UNIT
    // NOTE: the switch in constant 3 is read as alpha blending (1) or
    // adding (0), after the material blend mode numbers.
    if (HAS_UNIT(DECAL_UNIT)) {
        vec4 decal = SAMPLE(DECAL_UNIT, vTexCoord);
        vec3 base = Texture0(vLayerCoord).rgb;
        color.a = Texture0(vLayerCoord).a;
        color.rgb = fc[3].x > 0.5 ? mix(base, decal.rgb, decal.a) : base + decal.rgb * decal.a;
    }
#endif
    vec3 normal = vec3(0.0, 0.0, 1.0);
    if ((uAttributes & 4) != 0)
        normal = SurfaceNormal();
#ifdef PIXEL_LIGHTS
    if ((uAttributes & 4) != 0) {
        vec3 lit = Lights(vPosition, normal);
#ifdef EYE_SLOT
        vec3 towardsEye = normalize(fc[EYE_SLOT].xyz - vPosition);
#ifdef SPECULAR_UNIT
        // Constant 0: y = the exponent, z = the strength.
        // NOTE: Blinn's highlight of the sun alone; the console's formula is not known.
        if (HAS_UNIT(SPECULAR_UNIT)) {
            float shine = max(dot(normal, normalize(towardsEye + LIGHT(2).xyz)), 0.0);
            specular = SAMPLE(SPECULAR_UNIT, vTexCoord).rgb * LIGHT(1).rgb * fc[0].z * pow(shine, max(fc[0].y, 1.0));
        }
#endif
#ifdef RIM_SLOT
        specular += fc[RIM_SLOT].rgb * pow(1.0 - clamp(dot(normal, towardsEye), 0.0, 1.0), max(fc[RIM_SLOT].w, 0.01));
#endif
#endif
        light.rgb *= lit;
    }
#endif
    color *= light;
#ifdef ENV_UNIT
    if ((uAttributes & 4) != 0 && (uCubeUnit == ENV_UNIT || HAS_UNIT(ENV_UNIT))) {
        vec3 direction = vReflection;
#ifdef ENV_FRAGMENT_BASIS
        vec3 mirrored = reflect(normalize(vPosition - fc[ENV_FRAGMENT_BASIS + 3].xyz), normal);
        direction = mat3(fc[ENV_FRAGMENT_BASIS].xyz, fc[ENV_FRAGMENT_BASIS + 1].xyz, fc[ENV_FRAGMENT_BASIS + 2].xyz) * mirrored;
#endif
        vec4 env = Environment(normalize(direction));
        // NOTE: constant 0.w is read as alpha blending (1) or adding (0),
        // the mask as the alpha of the first texture.
        float weight = 1.0;
#ifdef ENV_MASK_SLOT
        if (fc[ENV_MASK_SLOT].z > 0.5)
            weight = color.a;
#endif
        color.rgb = fc[0].w > 0.5 ? mix(color.rgb, env.rgb, env.a * weight) : color.rgb + env.rgb * weight;
    }
#endif
#ifdef MIRROR_UNIT
    // The reflected picture, projected onto the surface; laid over (1) or added (0) by constant 0.w.
    vec4 mirror = vec4(dot(vc[4], vec4(vPosition, 1.0)), dot(vc[5], vec4(vPosition, 1.0)), 0.0,
                       dot(vc[7], vec4(vPosition, 1.0)));
    if (HAS_UNIT(MIRROR_UNIT) && mirror.w > 0.0) {
        vec4 image = SAMPLE(MIRROR_UNIT, mirror.xy / mirror.w) * fc[2];
        color.rgb = fc[0].w > 0.5 ? mix(color.rgb, image.rgb, image.a) : color.rgb + image.rgb;
    }
#endif
#ifdef WATER_SHINE
    // The sun's glitter: (.., exponent, strength, share).
    // NOTE: Blinn's formula; the console's is not known.
    if ((uAttributes & 4) != 0) {
        vec3 between = normalize(normalize(WATER_EYE - vPosition) + WATER_SUN);
        specular += WATER_SUN_COLOR * (WATER_SHINE.z * WATER_SHINE.w * pow(max(dot(normal, between), 0.0), max(WATER_SHINE.y, 1.0)));
    }
#endif
#ifdef REFRACTION
    // What lies under the water: the frame so far (unit 5), moved by two scrolling layers of the
    // map in unit 3 (constants 3 and 4: offset, strength), seen through the water's colour.
    if (HAS_UNIT(5)) {
        vec2 shift = vec2(0.0);
        if (HAS_UNIT(3))
            for (int layer = 3; layer <= 4; ++layer)
                shift += (SAMPLE(3, vTexCoord + fc[layer].xy).xy * 2.0 - 1.0) * fc[layer].z;
        vec3 under = Decode(texture(uTexture5, gl_FragCoord.xy / vec2(textureSize(uTexture5, 0)) + shift), 5).rgb;
        color = vec4(mix(under, color.rgb, clamp(color.a, 0.0, 1.0)), 1.0);
    }
#endif
#ifdef FUR_EYE
    // Constant 1: colour and exponent of the rim light ("gps_vRimParams"); the eye is a vertex
    // constant. Unlit fur leaves it at zero.
    if ((uAttributes & 4) != 0) {
        vec3 view = normalize(vc[FUR_EYE].xyz - vPosition);
        specular += fc[1].rgb * pow(1.0 - clamp(dot(normal, view), 0.0, 1.0), max(fc[1].w, 0.01));
    }
#endif
#ifdef SHELL
    // Constant 0: place of the shell (0 = skin, 1 = tips), brightness there.
    // NOTE: read from how the values are made; the hairs thin out towards the tips.
    color.rgb *= fc[0].y;
    color.a *= (1.0 - fc[0].x) * SAMPLE(1, vTexCoord * vc[5].xy).a;
#endif
    color.rgb += specular;
    return color;
}
#endif

// Distance from the eye of a depth buffer value; 'terms' = (.., .., 1 / near, (near - far) / (near * far)).
float EyeDistance(float depth, vec4 terms) { return 1.0 / max(depth * terms.w + terms.z, 0.000001); }

void main()
{
    vec4 color = vColor;
#if defined(MATERIAL)
    color = Material();
#elif defined(FS_ANGLE_RAMP)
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
    color = Texture0(vTexCoord);
#ifdef SHOW_ALPHA
    // NOTE: read from the name: the alpha channel as a grey picture.
    color = vec4(color.aaa, 1.0);
#endif
    color *= fc[0];
#elif defined(FS_THRESHOLD)
    color = vec4(max(Texture0(vTexCoord).rgb - fc[0].rgb, 0.0), 1.0);
#elif defined(FS_BLUR)
    // The tap offsets are the console's (constants 0..); the weights are a
    // Gaussian of the port's own.
    vec4 sum = vec4(0.0);
    float total = 0.0;
    for (int tap = 0; tap < FS_BLUR; ++tap) {
        float x = float(tap - FS_BLUR / 2) / (0.25 * float(FS_BLUR));
        float weight = exp(-0.5 * x * x);
        sum += Texture0(vTexCoord + fc[tap].xy) * weight;
        total += weight;
    }
    color = sum / total;
#elif defined(FS_MONOCHROME)
    float grey = dot(Texture0(vTexCoord).rgb, vec3(0.299, 0.587, 0.114));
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
    float away = dot(view.xyz / view.w, fc[6].xyz) - fc[1].x;
#else
    float away = EyeDistance(depth, fc[1]) - fc[1].x;
#endif
#ifdef BOTH_SIDES
    away = abs(away);
#endif
    float weight = HAS_UNIT(1) ? clamp(away / max(fc[1].y, 0.0001), 0.0, 1.0) : 0.0;
    color = vec4(Texture0(vTexCoord).rgb * fc[0].rgb, fc[0].a * weight);
#elif defined(FS_CONSTANT)
    color = fc[FS_CONSTANT];
#elif defined(FS_DEPTH)
    gl_FragDepth = texture(uTexture0, vTexCoord * uUnits[0].xy).r;
#elif defined(FS_SHADOW)
    // One cascade of the sun's shadow: constant 0 = the shadow colour, 1 = (filter size, distance and
    // length of the fade), 2 = (1 / near, (near - far) / (near * far)); vertex constants 2..5 take a
    // pixel and its depth into the shadow map.
    // NOTE: four samples; the console's soft variants read the depths of the casters as well.
    float depth = texture(uTexture0, vTexCoord * uUnits[0].xy).r;
    if (depth < uDepthBounds.x || depth > uDepthBounds.y)
        discard;
    vec4 pixel = vec4(vTexCoord, depth, 1.0);
    vec4 place = vec4(dot(vc[2], pixel), dot(vc[3], pixel), dot(vc[4], pixel), dot(vc[5], pixel));
    place.xyz /= place.w;
    float shade = 0.0;
    if (all(greaterThanEqual(place.xyz, vec3(0.0))) && all(lessThanEqual(place.xyz, vec3(1.0)))) {
        for (int i = 0; i < 4; ++i) {
            vec2 offset = (vec2(float(i & 1), float(i >> 1)) - 0.5) * fc[1].xy;
            shade += texture(uTexture1, (place.xy + offset) * uUnits[1].xy).r < place.z - 0.0005 ? 0.25 : 0.0;
        }
    }
    float away = 1.0 / max(fc[2].x + depth * fc[2].y, 0.000001);
    shade *= clamp((fc[1].z + fc[1].w - away) / max(fc[1].w, 0.0001), 0.0, 1.0);
    color = vec4(fc[0].rgb, fc[0].a * shade);
#elif defined(FS_PROJECTED_LIGHT)
    // A light texture on whatever is behind the box being drawn: constants 0..3 take a pixel and its
    // depth into the texture, 4 = the depths between which the light ends.
    vec2 screen = gl_FragCoord.xy / vec2(textureSize(uTexture0, 0));
    vec4 pixel = vec4(screen, texelFetch(uTexture0, ivec2(gl_FragCoord.xy), 0).r, 1.0);
    vec4 place = vec4(dot(fc[0], pixel), dot(fc[1], pixel), dot(fc[2], pixel), dot(fc[3], pixel));
    place.xyz /= place.w;
    if (any(lessThan(place.xyz, vec3(0.0))) || any(greaterThan(place.xyz, vec3(1.0))))
        discard;
    color = SAMPLE(1, place.xy) * vColor;
#ifdef DEPTH_CUT
    color.a *= 1.0 - clamp((place.z - fc[4].x) / max(fc[4].y - fc[4].x, 0.00001), 0.0, 1.0);
#endif
#elif defined(FS_DECAL)
    vec4 at = vec4(vPosition, 1.0);
    vec4 place = vec4(dot(vc[4], at), dot(vc[5], at), dot(vc[6], at), dot(vc[7], at));
    place.xyz /= place.w;
    if (place.w <= 0.0 || any(lessThan(place.xyz, vec3(0.0))) || any(greaterThan(place.xyz, vec3(1.0))))
        discard;
    color = SAMPLE(0, place.xy) * vColor;
#elif defined(FS_SCREEN_WARP)
    // The frame behind, moved by two scrolling layers of the map in unit 1 (constants 1 and 2:
    // offset, strength).
    vec2 shift = vec2(0.0);
    if (HAS_UNIT(1))
        for (int layer = 1; layer <= 2; ++layer)
            shift += (SAMPLE(1, vTexCoord + fc[layer].xy).xy * 2.0 - 1.0) * fc[layer].z;
    color = vec4(Texture0(gl_FragCoord.xy / vec2(textureSize(uTexture0, 0)) + shift).rgb, vColor.a);
#elif defined(FS_HEIGHT_FOG)
    // The surface of a fog volume, denser the deeper the view goes on behind it.
    // NOTE: constant 1.x (5 by default) is read as the depth at which the fog is full; the ramp
    // texture and the moving layers are left out.
    color = HAS_UNIT(1) ? SAMPLE(1, vTexCoord) : vec4(1.0);
    float behind = texelFetch(uTexture4, ivec2(gl_FragCoord.xy), 0).r;
    color.a *= clamp((EyeDistance(behind, fc[0]) - EyeDistance(gl_FragCoord.z, fc[0])) / max(fc[1].x, 0.01), 0.0, 1.0);
#elif defined(FS_SCATTER)
    // Light smeared away from the sun (constant 0); constant 1 is read as (length, weight, decay, exposure).
    const int kSteps = 16;
    vec2 stride = (vTexCoord - fc[0].xy) * fc[1].x / float(kSteps);
    vec2 at = vTexCoord;
    float strength = 1.0;
    vec3 sum = vec3(0.0);
    for (int i = 0; i < kSteps; ++i) {
        sum += Texture0(at).rgb * strength * fc[1].y;
        strength *= fc[1].z;
        at -= stride;
    }
    color = vec4(sum * fc[1].w * fc[2].rgb, 1.0);
#elif defined(FS_SMEAR)
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 8; ++i)
        sum += Texture0(vTexCoord - fc[0].xy * float(i) / 8.0);
    color = sum / 8.0;
#elif defined(FS_DARKEN)
    // What lies beyond a distance darkens: constant 1 = (distance, length of the ramp, lowest brightness).
    float away = EyeDistance(texture(uTexture0, vTexCoord * uUnits[0].xy).r, fc[0]);
    color = vec4(0.0, 0.0, 0.0, max(1.0 - clamp((away - fc[1].x) / max(fc[1].y, 0.00001), 0.0, 1.0), fc[1].z));
#elif defined(FS_NOISE)
    // Three moving layers of two noise textures (transforms in constants 0..8, weights in 9) in the
    // colour of constant 10, over the bloom.
    float noise = 0.0;
    for (int layer = 0; layer < 3; ++layer) {
        vec2 at = vTexCoord.x * fc[layer * 3].xy + vTexCoord.y * fc[layer * 3 + 1].xy + fc[layer * 3 + 2].xy;
        noise += (layer == 1 ? SAMPLE(1, at).r : SAMPLE(0, at).r) * fc[9][layer];
    }
    color = noise * fc[10];
#ifdef WITH_BLOOM
    color.rgb += SAMPLE(2, vTexCoord).rgb * fc[9].w;
#endif
#elif defined(FS_THERMAL)
    // NOTE: the brightness of a doubled picture in the tint of constant 0, with noise (2) and scan
    // lines (3); the console's formula is not known.
    vec3 near = Texture0(vTexCoord + vec2(fc[1].x, 0.0)).rgb;
    vec3 far = Texture0(vTexCoord - vec2(fc[1].x, 0.0)).rgb;
    float level = dot(near + far, vec3(0.1495, 0.2935, 0.057));
    if (HAS_UNIT(1))
        level *= mix(fc[2].x, fc[2].y, SAMPLE(1, vTexCoord * vc[1].zw + vc[1].xy).r);
    level *= mix(fc[3].x, fc[3].y, 0.5 + 0.5 * sin(vTexCoord.y * fc[3].z * 3.14159));
    color = vec4(level * fc[0].rgb * 2.0, 1.0);
    if (HAS_UNIT(2)) {
        vec4 cover = SAMPLE(2, vTexCoord);
        color.rgb = mix(color.rgb, cover.rgb, cover.a);
    }
#elif defined(FS_THERMAL_OBJECT)
    // NOTE: brightest where the surface faces the eye (constant 0).
    float facing = (uAttributes & 4) != 0 ? abs(dot(normalize(vNormal), normalize(fc[0].xyz - vPosition))) : 1.0;
    color = vec4(vec3(0.35 + 0.65 * facing), 1.0);
#endif
#ifdef SOFT_UNIT
    // Fades out where it comes close to what is behind it.
    // NOTE: the distance over which the console fades is not known.
    if (HAS_UNIT(SOFT_UNIT)) {
        float behind = texelFetch(uTexture1, ivec2(gl_FragCoord.xy), 0).r;
        color.a *= clamp((EyeDistance(behind, fc[0]) - EyeDistance(gl_FragCoord.z, fc[0])) * 2.0, 0.0, 1.0);
    }
#endif
#ifdef ALPHA_SLOT
    // (blending forced, alpha): an opaque material faded by its item only
    // has the item's alpha.
    color.a = fc[ALPHA_SLOT].x > 0.5 ? fc[ALPHA_SLOT].y : color.a * fc[ALPHA_SLOT].y;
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
    GLint ok = 0;
    gl.GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        gl.GetShaderInfoLog(shader, sizeof(log), nullptr, log);
        plat::Log(plat::LogLevel::Error, "gpu(gl): shader does not compile:\n%s%s\n", defines.c_str(), log);
    }
    return shader;
}

GlProgram LinkProgram(const std::string& defines, std::initializer_list<const char*> vertexBody,
                      std::initializer_list<const char*> fragmentBody, const char* geometryBody = nullptr)
{
    const Functions& gl = g_gl;
    GlProgram program;
    const GLuint vertex = CompileStage(GL_VERTEX_SHADER, defines, vertexBody);
    const GLuint fragment = CompileStage(GL_FRAGMENT_SHADER, defines, fragmentBody);
    program.id = gl.CreateProgram();
    if (geometryBody) {
        const GLuint geometry = CompileStage(GL_GEOMETRY_SHADER, defines, { geometryBody });
        gl.AttachShader(program.id, geometry);
        gl.DeleteShader(geometry);
    }
    gl.AttachShader(program.id, vertex);
    gl.AttachShader(program.id, fragment);
    gl.LinkProgram(program.id);
    gl.DeleteShader(vertex);
    gl.DeleteShader(fragment);
    GLint ok = 0;
    gl.GetProgramiv(program.id, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        gl.GetProgramInfoLog(program.id, sizeof(log), nullptr, log);
        plat::Log(plat::LogLevel::Error, "gpu(gl): program does not link:\n%s\n", log);
        gl.DeleteProgram(program.id);
        program.id = 0;
        return program;
    }
    program.clipScale = gl.GetUniformLocation(program.id, "uClipScale");
    program.clipOffset = gl.GetUniformLocation(program.id, "uClipOffset");
    program.attributes = gl.GetUniformLocation(program.id, "uAttributes");
    program.fragmentConstants = gl.GetUniformLocation(program.id, "fc");
    program.units = gl.GetUniformLocation(program.id, "uUnits");
    program.cubeUnit = gl.GetUniformLocation(program.id, "uCubeUnit");
    program.alphaFunc = gl.GetUniformLocation(program.id, "uAlphaFunc");
    program.alphaRef = gl.GetUniformLocation(program.id, "uAlphaRef");
    program.line = gl.GetUniformLocation(program.id, "uLine");
    program.depthBounds = gl.GetUniformLocation(program.id, "uDepthBounds");
    program.clipPlanes = defines.find("#define CLIP_PLANES") != std::string::npos;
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
    return program;
}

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
    // NOTE: what the console's program does with constant 6 is inferred from its values.
    { "LineOutline", Support::Approximate,
      "#define WIDE_LINES\n#define CONSTANT_COLOR 4\n#define POSITION_SCALE 5\n#define TOWARDS_EYE 6\n" },
    { "Outline", Support::Approximate, "#define EXTRUDE 4\n#define FS_CONSTANT 0\n" },
    { "PostProc_Warp", Support::Exact, "#define FS_TEXTURE_COLOR\n" },
    { "PostProc_ThermalObject", Support::Approximate, "#define FS_THERMAL_OBJECT\n" },
    { "PostProc_ThermalObject_N", Support::Approximate, "#define FS_THERMAL_OBJECT\n" },
    { "ProjTxr_Deferred", Support::Approximate,
      "#define CONSTANT_COLOR 4\n#define FS_PROJECTED_LIGHT\n#define DEPTH_CUT\n" },
    { "ProjTxr_Deferred_NF", Support::Approximate, "#define CONSTANT_COLOR 4\n#define FS_PROJECTED_LIGHT\n" },
    { "SlyProjTxr", Support::Approximate,
      "#define CONSTANT_COLOR 8\n#define READS_VERTEX_CONSTANTS\n#define FS_DECAL\n#define CLIP_PLANES 33\n" },
    { "SlyProjTxr_SS", Support::Approximate,
      "#define CONSTANT_COLOR 8\n#define READS_VERTEX_CONSTANTS\n#define FS_DECAL\n#define CLIP_PLANES 33\n" },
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
    { "PostProc_RenderAlphaTxr", Support::Approximate, "#define SCREEN_PASS\n#define FS_TEXTURE_CONSTANT\n#define SHOW_ALPHA\n" },
    { "PostProc_CopyScale", Support::Exact, "#define SCREEN_PASS\n#define UV_SHIFT 0\n#define FS_TEXTURE_CONSTANT\n" },
    { "PostProc_UpSample4x", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE_CONSTANT\n" },
    { "PostProc_BloomApply", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE_CONSTANT\n" },
    { "PostProc_BloomUpSample4x", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE_CONSTANT\n" },
    { "PostProc_DownSampleDepth", Support::Approximate, "#define SCREEN_PASS\n#define FS_DEPTH\n" },
    { "PostProc_GodRaysScatter", Support::Approximate, "#define SCREEN_PASS\n#define FS_SCATTER\n" },
    { "PostProc_MotionTrailSmear", Support::Approximate, "#define SCREEN_PASS\n#define FS_SMEAR\n" },
    { "Sly_PostProc_DarkScreen", Support::Approximate, "#define SCREEN_PASS\n#define FS_DARKEN\n" },
    { "PostProc_BloomNoise", Support::Approximate, "#define SCREEN_PASS\n#define FS_NOISE\n#define WITH_BLOOM\n" },
    { "PostProc_BloomNoise_NoBloom", Support::Approximate, "#define SCREEN_PASS\n#define FS_NOISE\n" },
    { "PostProc_ThermalVision", Support::Approximate,
      "#define SCREEN_PASS\n#define READS_VERTEX_CONSTANTS\n#define FS_THERMAL\n" },
    { "PostProc_ThermalVision_MN", Support::Approximate,
      "#define SCREEN_PASS\n#define READS_VERTEX_CONSTANTS\n#define FS_THERMAL\n" },
    { "PostProc_DownSample4x", Support::Approximate, "#define SCREEN_PASS\n#define FS_TEXTURE\n" },
    { "PostProc_BloomDownSample4x", Support::Approximate, "#define SCREEN_PASS\n#define FS_THRESHOLD\n" },
    { "PostProc_BloomCopyThreshold", Support::Approximate, "#define SCREEN_PASS\n#define FS_THRESHOLD\n" },
    { "PostProc_GuassianBlur11H", Support::Approximate, "#define SCREEN_PASS\n#define FS_BLUR 11\n" },
    { "PostProc_GuassianBlur11V", Support::Approximate, "#define SCREEN_PASS\n#define FS_BLUR 11\n" },
    { "PostProc_GuassianBlur03H", Support::Approximate, "#define SCREEN_PASS\n#define FS_BLUR 3\n" },
    { "PostProc_GuassianBlur03V", Support::Approximate, "#define SCREEN_PASS\n#define FS_BLUR 3\n" },
    { "PostProc_DofApply", Support::Approximate, "#define SCREEN_PASS\n#define FS_FOCUS\n" },
    { "PostProc_DofApply_NB", Support::Approximate, "#define SCREEN_PASS\n#define FS_FOCUS\n#define BOTH_SIDES\n" },
    { "PostProc_DofApply_DIR", Support::Approximate, "#define SCREEN_PASS\n#define FS_FOCUS\n#define DIRECTIONAL\n" },
    { "PostProc_DofApply_DIR_NB", Support::Approximate,
      "#define SCREEN_PASS\n#define FS_FOCUS\n#define DIRECTIONAL\n#define BOTH_SIDES\n" },
    { "PostProc_Monochrome", Support::Approximate, "#define SCREEN_PASS\n#define FS_MONOCHROME\n" },
    { "PostProc_InvMonochrome", Support::Approximate, "#define SCREEN_PASS\n#define FS_MONOCHROME\n#define INVERT\n" },
};

// Material classes: the name their fragment programs start with, the
// constants their techniques upload (AglShaderClasses.cpp) and what their
// SetupMaterial puts into the texture units.
// NOTE: the "detail" layers are read as a normal map and a specular map: the
// level format calls the slots so, and a missing first one is replaced by
// the default normal map.
struct MaterialFamily {
    const char* prefix;
    int alphaSlot;          // item alpha, -1: ignores it
    int uvRegister;         // texture coordinate transform of the "_UVX" programs, 0 = none
    bool alwaysMovesUv;     // uploads the transform for every material
    int tintRegister;       // vertex constant of the item tint, 0 = none
    int normalUnit;         // of the per-pixel lit programs, 0 = none
    int specularUnit;       // of the "_Spec" programs, 0 = none
    int environmentUnit;    // 0 = none
    int environmentBasis;   // vertex constant of the environment basis
    int pixelBasis;         // fragment constant of it when lit per pixel, 0 = the vertex one
    const char* extra;
};
const MaterialFamily kMaterialFamilies[] = {
    { "Diffuse",               2, 4, true,  0, 1, 2, 0, 0,  0, "#define EYE_SLOT 1\n" },
    { "Decal",                -1, 4, true,  0, 0, 0, 0, 0,  0, "" },
    { "EnvMapS",               1, 4, true,  0, 2, 3, 1, 7,  2, "#define EYE_SLOT 5\n" },
    { "SprParticle",          -1, 0, false, 0, 0, 0, 0, 0,  0, "" },
    { "GeoParticle",          -1, 0, false, 0, 0, 0, 0, 0,  0, "#define CONSTANT_COLOR 4\n" },
    { "Sly2UV",               -1, 4, false, 0, 0, 0, 0, 0,  0, "" },
    { "SlyCaustics",          -1, 4, false, 0, 0, 0, 0, 0,  0, "" },
    { "SlyCharacter2",         2, 4, true,  0, 2, 3, 0, 0,  0, "#define EYE_SLOT 1\n#define RIM_SLOT 3\n" },
    { "SlyCharacterFakeFur",   2, 4, true,  0, 3, 4, 0, 0,  0, "#define EYE_SLOT 1\n#define RIM_SLOT 3\n" },
    { "SlyCharacterEye",       2, 0, false, 0, 0, 0, 0, 0,  0, "" },
    { "SlyCharacterFurFin",   -1, 0, false, 0, 0, 0, 0, 0,  0, "#define SUN 5\n" },
    { "SlyCharacterFur_S",    -1, 0, false, 0, 0, 0, 0, 0,  0, "#define SUN 6\n#define SHELL 4\n#define AMBIENT_CUBE 37\n#define WORLD_ROWS 33\n#define READS_VERTEX_CONSTANTS\n#define FUR_EYE 9\n" },
    { "SlyCharacterFur",      -1, 0, false, 0, 0, 0, 0, 0,  0, "#define SUN 6\n#define AMBIENT_CUBE 37\n#define WORLD_ROWS 33\n#define READS_VERTEX_CONSTANTS\n#define FUR_EYE 9\n" },
    { "SlyCharacter",          2, 4, true,  0, 2, 3, 1, 7,  0, "#define EYE_SLOT 1\n" },
    { "SlyDecal",             -1, 4, false, 0, 2, 4, 0, 0,  0, "#define EYE_SLOT 1\n#define DECAL_UNIT 1\n" },
    { "SlyEnvMap",             1, 4, false, 0, 2, 3, 1, 7,  2, "#define EYE_SLOT 5\n#define ENV_MASK_SLOT 1\n" },
    { "SlyMirror",             1, 8, false, 0, 2, 3, 0, 0,  0, "#define READS_VERTEX_CONSTANTS\n#define MIRROR_UNIT 1\n" },
    { "SlyTextureWarp",        2, 4, true,  0, 0, 0, 0, 0,  0, "#define READS_VERTEX_CONSTANTS\n#define WARP_ROW(i) vc[6 + (i)]\n" },
    { "SHO_TextureWarp",       8, 0, false, 0, 0, 0, 0, 0,  0, "#define WARP_ROW(i) fc[2 + (i)]\n" },
    { "TextureWarp",           8, 0, false, 0, 0, 0, 0, 0,  0, "#define WARP_ROW(i) fc[2 + (i)]\n" },
    { "SHO_",                  2, 4, false, 0, 0, 0, 0, 0,  0, "" },
    { "SAC_EnvMap",            1, 4, true,  0, 0, 0, 0, 0,  0, "" },
    { "SAC_",                  2, 4, true,  0, 0, 0, 0, 0,  0, "" },
    { "SelfLight",             2, 0, false, 0, 0, 0, 0, 0,  0, "" },
    { "SlyPanorama",           2, 4, false, 0, 1, 2, 0, 0,  0, "#define EYE_SLOT 1\n" },
    { "SlyProp",               2, 4, false, 7, 1, 2, 0, 0,  0, "#define EYE_SLOT 1\n" },
    { "SlyShrub",             -1, 0, false, 0, 0, 0, 0, 0,  0, "#define TINT_ALPHA 4\n" },
    { "SlyTerrainSnow",        0, 4, false, 0, 0, 0, 0, 0,  0, "" },
    { "SlyTerrain",            2, 4, false, 0, 1, 2, 0, 0,  0, "#define EYE_SLOT 1\n" },
    // NOTE: of the water, the foam is left out, and the refraction of the second kind.
    { "SlyWater2",            -1, 13, true, 33, 0, 0, 0, 0, 0,
      "#define TINT_ALPHA 33\n#define READS_VERTEX_CONSTANTS\n#define WARP_STRENGTH fc[0]\n"
      "#define WARP_ROW(i) vc[41 + (i)]\n#define WAVE_REGISTER 36\n" },
    { "SlyWater3",            -1, 13, true, 33, 0, 0, 0, 0, 0,
      "#define TINT_ALPHA 33\n#define READS_VERTEX_CONSTANTS\n#define WARP_STRENGTH fc[0]\n"
      "#define WARP_ROW(i) vc[40 + (i)]\n#define WAVE_REGISTER 35\n" },
    { "SlyWater",             -1, 9, false, 12, 0, 0, 0, 0, 0, "#define TINT_ALPHA 12\n#define WARP_ROW(i) fc[2 + (i)]\n" },
};

bool StartsWith(std::string_view text, std::string_view prefix)
{
    return text.substr(0, prefix.size()) == prefix;
}

bool Contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

bool EndsWith(std::string_view text, std::string_view suffix)
{
    return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

// Local lights of a lit program: the number at the end of its name (before
// the "_SK", "_UVX" and "_D" of vertex programs).
int LocalLightCount(std::string_view name)
{
    for (std::string_view suffix : { "_SK", "_UVX", "_D" })
        if (EndsWith(name, suffix))
            name.remove_suffix(suffix.size());
    if (name.size() < 2 || name[name.size() - 2] != '_')
        return 0;
    const char digit = name.back();
    return digit >= '1' && digit <= '4' ? digit - '0' : 0;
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
        recipe.support = Support::Approximate;
        recipe.defines = "#define SCREEN_PASS\n#define READS_VERTEX_CONSTANTS\n#define FS_SHADOW\n";
        return recipe;
    }
    const bool heightFog = StartsWith(fragment, "SlyHeightFog");
    const bool screenWarp = StartsWith(fragment, "ScreenWarp") || StartsWith(fragment, "SlyScreenWarp");
    if (heightFog || screenWarp) {
        recipe.support = Support::Approximate;
        recipe.defines = heightFog ? "#define WORLD_MATRIX\n#define FS_HEIGHT_FOG\n#define FOG\n#define ALPHA_SLOT 2\n"
                                   : "#define FS_SCREEN_WARP\n#define FOG\n";
        if (Contains(vertex, "_UVX"))
            recipe.defines += "#define UV_TRANSFORM 8\n";
        // NOTE: the lights of the "_Lit" programs are left out: the picture behind is lit already.
        if (StartsWith(fragment, "SlyScreenWarp"))
            recipe.defines += "#define CONSTANT_COLOR 4\n";
        return recipe;
    }
    for (const MaterialFamily& family : kMaterialFamilies) {
        if (!StartsWith(fragment, family.prefix))
            continue;
        recipe.support = Support::Approximate;
        recipe.defines = "#define MATERIAL\n" + skinned + family.extra;
        const auto define = [&recipe](const char* name, int value) {
            recipe.defines += std::string("#define ") + name + " " + std::to_string(value) + "\n";
        };
        if (family.uvRegister != 0 && (family.alwaysMovesUv || Contains(vertex, "_UVX")))
            define("UV_TRANSFORM", family.uvRegister);
        const bool perPixel = Contains(fragment, "PP_Lit");
        if (perPixel) {
            recipe.defines += "#define PIXEL_LIGHTS\n";
            define("LOCAL_LIGHTS", LocalLightCount(fragment));
            const bool layered = !StartsWith(fragment, "SlyCharacter2") && !StartsWith(fragment, "SlyCharacterFakeFur");
            if (family.normalUnit != 0 && (layered || Contains(fragment, "_Nrm")))
                define("NORMAL_UNIT", family.normalUnit);
            if (family.specularUnit != 0 && Contains(fragment, "_Spec"))
                define("SPECULAR_UNIT", family.specularUnit);
        } else if (Contains(vertex, "_Lit") || Contains(vertex, "Water2_0") || (LocalLightCount(vertex) != 0 && !StartsWith(vertex, "SlyWater_")) ||
                   Contains(vertex, "Water3_0") || Contains(vertex, "Fur_0") || Contains(vertex, "Fur_S_0")) {
            recipe.defines += "#define VERTEX_LIGHTS\n";
            define("LOCAL_LIGHTS", LocalLightCount(vertex));
        }
        if (family.environmentUnit != 0) {
            define("ENV_UNIT", family.environmentUnit);
            if (perPixel && family.pixelBasis != 0)
                define("ENV_FRAGMENT_BASIS", family.pixelBasis);
            else
                define("ENV_VERTEX_BASIS", family.environmentBasis);
        }
        if (Contains(fragment, "Particle_Soft"))
            define("SOFT_UNIT", 1);
        if (StartsWith(fragment, "SlyWater2") || StartsWith(fragment, "SlyWater3")) {
            if (EndsWith(vertex, "_D"))
                recipe.defines += "#define WORLD_MATRIX\n#define WAVES WAVE_REGISTER\n";
            if (Contains(fragment, "_W"))
                recipe.defines += "#define NORMAL_UNIT 2\n#define BUMP_DEPTH 1.0\n";
            if (StartsWith(fragment, "SlyWater3") && Contains(fragment, "_Refr"))
                recipe.defines += "#define REFRACTION\n";
            // The light block and the eye are there for lit water only.
            if (Contains(vertex, "Water2_") || Contains(vertex, "Water3_")) {
                const char number = vertex[std::string_view("SlyWater2_").size()];
                if (number >= '0' && number <= '3')
                    recipe.defines += "#define WATER_SHINE fc[1]\n#define WATER_EYE fc[2].xyz\n"
                                      "#define WATER_SUN vc[18].xyz\n#define WATER_SUN_COLOR vc[17].rgb\n";
            }
        } else if (StartsWith(fragment, "SlyWater") && EndsWith(fragment, "_1")) {
            recipe.defines += "#define WATER_SHINE fc[9]\n#define WATER_EYE fc[10].xyz\n"
                              "#define WATER_SUN fc[17].xyz\n#define WATER_SUN_COLOR fc[18].rgb\n";
        }
        if (StartsWith(vertex, "SlyCharacterFurFin_") && !StartsWith(vertex, "SlyCharacterFurFin_SK"))
            define("FIN_EYE", 4);
        if (!Contains(vertex, "_NoFog") && !Contains(fragment, "Particle"))
            recipe.defines += "#define FOG\n";
        if (family.alphaSlot >= 0)
            define("ALPHA_SLOT", family.alphaSlot);
        if (family.tintRegister != 0)
            define("TINT", family.tintRegister);
        return recipe;
    }
    return recipe;
}

} // namespace

const GlProgram* ShaderLibrary::Build(const std::string& defines)
{
    auto it = m_programs.find(defines);
    if (it == m_programs.end()) {
        const bool wideLines = defines.find("#define WIDE_LINES") != std::string::npos;
        it = m_programs.emplace(defines, LinkProgram(defines, { wideLines ? kWideLineRename : "", kVertexHeader, kLightSource, kVertexSource },
                                                { kFragmentHeader, kLightSource, kFragmentSource },
                                                wideLines ? kWideLineSource : nullptr)).first;
    }
    return it->second.id ? &it->second : nullptr;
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
        m_present = LinkProgram("", { kPresentVertexSource }, { kPresentFragmentSource });
    return m_present.id ? &m_present : nullptr;
}

const GlProgram* ShaderLibrary::GetSmoothProgram()
{
    if (m_smooth.id == 0)
        m_smooth = LinkProgram("", { kPresentVertexSource }, { kSmoothFragmentSource });
    return m_smooth.id ? &m_smooth : nullptr;
}

void ShaderLibrary::Destroy()
{
    if (m_smooth.id)
        g_gl.DeleteProgram(m_smooth.id);
    m_smooth = GlProgram{};
    for (auto& [defines, program] : m_programs)
        g_gl.DeleteProgram(program.id);
    if (m_present.id)
        g_gl.DeleteProgram(m_present.id);
    m_programs.clear();
    m_pairs.clear();
    m_present = GlProgram{};
}

} // namespace agl::gpu::gl

#endif

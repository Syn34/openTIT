// openTIT - GLSL of the scene's materials.
//
// One vertex and one fragment source, cut to size by #defines. A material is
// a base colour, light added to the vertex colour (the baked light), an
// optional reflection and highlights; characters also get a tone curve.
#if defined(OPENTIT_HAS_SDL)

#include "agl/gpu/gl/GlMaterials.h"

#include <initializer_list>

namespace agl::gpu::gl {

// Lights: LIGHT(0) ambient, (1) colour of the sun, (2) direction towards it and strength, then
// three values per local light: position, colour, (reach, slope of the fall-off). All in the
// item's space.
const char kMaterialLightSource[] = R"(
#ifdef LIGHT
// How much of local light i arrives at a place, and from where.
float LocalLight(int i, vec3 place, out vec3 towards)
{
    vec3 way = LIGHT(3 + 3 * i).xyz - place;
    float far = max(length(way), 0.00001);
    towards = way / far;
    return max((LIGHT(5 + 3 * i).x - far) * LIGHT(5 + 3 * i).y, 0.0);
}
#endif

float Facing(vec3 a, vec3 b) { return clamp(dot(a, b), 0.0, 1.0); }
vec2 Moved(vec2 uv, vec4 first, vec2 second) { return uv.x * first.xy + uv.y * second + first.zw; }
)";

const char kMaterialVertexSource[] = R"(
layout(location = 0) in vec4 aPosition;
layout(location = 1) in vec4 aWeights;
layout(location = 2) in vec4 aNormal;
layout(location = 3) in vec4 aColor;
layout(location = 7) in vec4 aBones;
layout(location = 8) in vec4 aTexCoord;
layout(location = 9) in vec4 aTexCoord2;
layout(location = 14) in vec4 aTangent;
layout(location = 15) in vec4 aBinormal;
#ifdef INSTANCED
layout(location = 4) in vec4 aInstanceRow0;
layout(location = 5) in vec4 aInstanceRow1;
layout(location = 6) in vec4 aInstanceRow2;
layout(location = 10) in vec4 aInstanceRow3;
layout(location = 11) in vec4 aInstanceColor;
uniform int uInstanced;         // these instead of the registers 0..4
#endif
uniform int uAttributes;        // attributes the mesh has, one bit each
uniform int uBranches;          // the item's switches
uniform vec4 uClipScale;
uniform vec4 uClipOffset;
out vec4 vColor;                // light (or tint) and opacity
out vec4 vShade;                // fur: shadow colour and weight; water: foam, share of the mirror
out vec4 vTexCoord;             // the base texture in xy, a second layer in zw
out vec4 vLayers;               // two more layers
out float vFog;
out vec3 vPosition;             // in the item's space, as the lights
out vec3 vNormal;
out vec3 vTangent;
out vec3 vBinormal;
out vec4 vClip;

#ifdef VERTEX_LIGHTS
vec3 SunLight(vec3 normal) { return LIGHT(1).rgb * Facing(normal, LIGHT(2).xyz) * LIGHT(2).w; }
vec3 LocalLights(vec3 place, vec3 normal)
{
    vec3 sum = vec3(0.0), towards;
    for (int i = 0; i < LOCAL_LIGHTS; ++i) {
        float share = LocalLight(i, place, towards);
        sum += min(LIGHT(4 + 3 * i).rgb * share * Facing(normal, towards), 1.0);
    }
    return sum;
}
#endif

#ifdef AMBIENT_CUBE
// Light from six sides, blended by the squares of the direction. Of each pair the first side
// is the negative one.
vec3 AmbientCube(vec3 normal)
{
    vec3 world = vec3(dot(vc[WORLD_ROWS].xyz, normal), dot(vc[WORLD_ROWS + 1].xyz, normal), dot(vc[WORLD_ROWS + 2].xyz, normal));
    ivec3 side = ivec3(greaterThanEqual(world, vec3(0.0)));
    world *= world;
    return world.x * vc[AMBIENT_CUBE + side.x].rgb + world.y * vc[AMBIENT_CUBE + 2 + side.y].rgb +
           world.z * vc[AMBIENT_CUBE + 4 + side.z].rgb;
}
#endif

void main()
{
    vec4 position = vec4(aPosition.xyz, 1.0);
    vec3 normal = aNormal.xyz;
    vec3 tangent = aTangent.xyz;
    vec3 binormal = aBinormal.xyz;
    vec4 color = (uAttributes & 8) != 0 ? aColor : vec4(1.0);
#ifdef SKINNED
    // The palette starts at register 0x40, three rows per bone.
    vec4 rows[3] = vec4[3](vec4(0.0), vec4(0.0), vec4(0.0));
    for (int i = 0; i < 4; ++i) {
        int bone = 64 + 3 * int(aBones[i] + 0.5);
        for (int r = 0; r < 3; ++r)
            rows[r] += vc[min(bone + r, 467)] * aWeights[i];
    }
    position = vec4(dot(rows[0], position), dot(rows[1], position), dot(rows[2], position), 1.0);
    mat3 turn = transpose(mat3(rows[0].xyz, rows[1].xyz, rows[2].xyz));
    normal = turn * normal;
    tangent = turn * tangent;
    binormal = turn * binormal;
#endif
#ifdef SHELL
    // One shell of the fur: along the way the fur is combed (tangent, binormal, normal), by w.
    position.xyz += normalize(tangent * vc[SHELL].x + binormal * vc[SHELL].y + normal * vc[SHELL].z) * vc[SHELL].w;
#endif
#ifdef SWAY
    // Plants lean with the wind, more the higher up. (reach, .., speed, time); SWAY - 1 = the place.
    position.x += sin((vc[SWAY - 1].x + position.x + vc[SWAY].w) * vc[SWAY].z) * position.y * vc[SWAY].x;
#endif
    vPosition = position.xyz;
    vNormal = normal;
    vTangent = tangent;
    vBinormal = binormal;
    vShade = vec4(0.0);

    vec4 uv = vec4(aTexCoord.xy, aTexCoord.xy);
#ifdef SECOND_UV
    uv.zw = aTexCoord2.xy;
#endif
    vLayers = vec4(0.0);
#ifdef CAUSTICS
    // Only the light moves, the ground stays: the turned coordinates and the offset of the frame.
    vLayers = vec4(aTexCoord.xy, 0.0, 0.0);
#ifdef UV_TRANSFORM
    vLayers = vec4(Moved(aTexCoord.xy, vec4(vc[UV_TRANSFORM].xy, 0.0, 0.0), vc[UV_TRANSFORM + 1].xy),
                   vc[UV_TRANSFORM].zw);
#endif
#elif defined(UV_TRANSFORM)
#ifdef MOVES_SECOND_LAYER
    uv.zw = Moved(uv.zw, vc[UV_TRANSFORM], vc[UV_TRANSFORM + 1].xy);
#else
    uv.xy = Moved(uv.xy, vc[UV_TRANSFORM], vc[UV_TRANSFORM + 1].xy);
#endif
#endif
#ifdef WARP_VERTEX
    // Two layers of a map that moves the coordinates, each with three rows (u, v, offset).
    vLayers.xy = Moved(uv.xy, vec4(vc[WARP_VERTEX].xy, vc[WARP_VERTEX + 2].xy), vc[WARP_VERTEX + 1].xy);
    vLayers.zw = Moved(uv.xy, vec4(vc[WARP_VERTEX + 3].xy, vc[WARP_VERTEX + 5].xy), vc[WARP_VERTEX + 4].xy);
#endif
#ifdef SPARKLE_SHIFT
    vLayers.xy = aTexCoord.xy + vc[SPARKLE_SHIFT].xy;
#endif

#ifdef WORLD_MATRIX
    // Registers 0..3 are the view-projection alone.
    vec4 world = vec4(dot(vc[4], position), dot(vc[5], position), dot(vc[6], position), 1.0);
#endif
#ifdef WAVES
    // Two sine waves in the world: (2 pi / length, height, phase, ..), then their directions.
    float ripple = 0.0;
    for (int i = 0; i < 2; ++i)
        ripple += sin(dot(world.xyz, vc[WAVES + 2 + i].xyz) * vc[WAVES + i].x + vc[WAVES + i].z) * vc[WAVES + i].y;
#endif
#ifdef WATER
    // The waves and the mirror fade between two distances (w of the two waves).
    vec3 look = position.xyz - vc[8].xyz;
    float near = 1.0 - clamp((-dot(look, vc[9].xyz) - vc[WATER].w) / vc[WATER + 1].w, 0.0, 1.0);
#ifdef WAVES
    world.y += ripple * near * color.z;
#endif
#elif defined(WAVES)
    world.y += ripple;
#endif
#ifdef WORLD_MATRIX
    position = world;
#endif
    vec4 clip = vec4(dot(vc[0], position), dot(vc[1], position), dot(vc[2], position), dot(vc[3], position));
#ifdef INSTANCED
    if (uInstanced != 0)
        clip = vec4(dot(aInstanceRow0, position), dot(aInstanceRow1, position), dot(aInstanceRow2, position),
                    dot(aInstanceRow3, position));
#endif
    vFog = 0.0;
#ifdef FOG
    vFog = clamp((clip.z - vc[32].x) * vc[32].y, 0.0, 1.0) * vc[32].w;
#endif

    vColor = color;
#ifdef TINT
#ifdef INSTANCED
    vColor *= uInstanced != 0 ? aInstanceColor : vc[TINT];
#else
    vColor *= vc[TINT];
#endif
#endif
#ifdef VERTEX_LIGHTS
    vColor.rgb = color.rgb + LIGHT(0).rgb + min(SunLight(normal), 1.0) + LocalLights(vPosition, normal);
#endif
#ifdef AMBIENT_CUBE
    // NOTE: characters take no baked light from their vertices.
    vColor.rgb = AmbientCube(normal);
#ifdef VERTEX_LIGHTS
    vColor.rgb += LIGHT(0).rgb + min(SunLight(normal), 1.0) + LocalLights(vPosition, normal);
#endif
#endif
#if defined(SNOW_COLORS) && defined(VERTEX_LIGHTS)
    // Snow is tinted from its dark to its light colour, by the side the sun is on.
    vColor.rgb *= mix(vc[SNOW_COLORS + 1].rgb, vc[SNOW_COLORS].rgb, clamp(0.5 + 0.5 * dot(normal, LIGHT(2).xyz), 0.0, 1.0));
#endif
#ifdef PROP_TINT
    // The object's own colour, over its light: markers of the map, the arrow at the player's feet.
    vColor.rgb *= vc[PROP_TINT].rgb;
#endif
#ifdef FUR_VERTEX
    // From here: the shadow's colour, its direction, (shells) how they fade, the eye.
    vShade = vec4(vc[FUR_VERTEX].rgb, Facing(normal, vc[FUR_VERTEX + 1].xyz) * vc[FUR_VERTEX].w);
#ifdef SHELL
    uv.zw = aTexCoord.xy * vc[SHELL + 1].xy;
    vColor.a *= (1.0 - pow(1.001 - Facing(normal, normalize(vc[FUR_VERTEX + 3].xyz - vPosition)), vc[FUR_VERTEX + 2].x)) * vc[FUR_VERTEX + 2].y;
#endif
#endif
#ifdef FIN
    // Fins stand on the surface and show where one looks along it: (exponent, strength).
    vColor *= vc[FIN + 3].y;
    vColor.a *= pow(1.001 - Facing(normal, normalize(vc[FIN].xyz - vPosition)), vc[FIN + 3].x);
#endif
#ifdef EYE
    // The iris is projected onto the eyeball; the lids turn about their pivots.
    vTexCoord = vec4(dot(vc[4], position), dot(vc[5], position), dot(vc[6], position), dot(vc[7], position));
    vec2 lid = vec2(dot(vc[9], position), dot(vc[10], position));
    vec2 upper = lid + vec2(0.0, 0.5 - vc[13].x) - vc[14].xy;
    vec2 lower = lid + vec2(0.0, vc[13].y - 0.5) - vc[14].zw;
    vLayers.xy = vc[14].xy + vec2(dot(upper, vc[33].xy), dot(upper, vc[34].xy));
    vLayers.zw = vc[14].zw + vec2(dot(lower, vc[36].xy), dot(lower, vc[37].xy));
    vColor.rgb *= max(dot(normal, vc[8].xyz), 0.0);
#endif
#ifdef PLAIN_WATER
    vColor = vec4(vc[PLAIN_WATER].rgb, color.a);
    vShade.x = color.x;
    uv.zw = aTexCoord.xy * vc[PLAIN_WATER + 1].xy;
#endif
#ifdef WATER
    // The colours of the mesh are data: foam, share of the mirror, height of the waves, opacity.
#ifdef VERTEX_LIGHTS
    vColor.rgb = min(LIGHT(0).rgb + SunLight(normal) + LocalLights(vPosition, normal), 1.0) * vc[33].rgb;
#else
    vColor.rgb = vc[33].rgb * vc[33].rgb;
#endif
    vColor.a = color.a;
    float mirror = color.y * vc[WATER + 4].x;
    mirror += vFog * (1.0 - mirror);
    if ((uBranches & 1) != 0) {
        float grazing = 1.0 - abs(dot(normalize(look), vc[12].xyz));
        mirror += grazing * grazing * (1.0 - mirror);
    }
    vShade.xy = vec2(color.x, mix(1.0, mirror, near));
    // The foam lies on the moved coordinates; with foam the base texture does not move.
    vec2 moved = Moved(aTexCoord.xy, vc[13], vc[14].xy);
#ifdef FOAM_UNIT
    uv = vec4(aTexCoord.xy, moved * vc[34].xy);
#else
    uv = vec4(moved, aTexCoord.xy);
#endif
    vLayers.xy = Moved(aTexCoord.xy, vec4(vc[WATER + 5].xy, vc[WATER + 7].xy), vc[WATER + 6].xy);
    vLayers.zw = Moved(aTexCoord.xy, vec4(vc[WATER + 8].xy, vc[WATER + 10].xy), vc[WATER + 9].xy);
#endif
#ifdef LAYERS_VERTEX
    // Decals over the base texture, each scaled and turned by one constant, placed by a mask.
    uv.zw = aTexCoord2.xy;
    vLayers.xy = Moved(aTexCoord.xy, vec4(vc[LAYERS_VERTEX].xy, 0.0, 0.0), vc[LAYERS_VERTEX].zw);
    vLayers.zw = Moved(aTexCoord.xy, vec4(vc[LAYERS_VERTEX + 1].xy, 0.0, 0.0), vc[LAYERS_VERTEX + 1].zw);
#ifdef THIRD_LAYER
    vShade.xy = Moved(aTexCoord.xy, vec4(vc[LAYERS_VERTEX + 2].xy, 0.0, 0.0), vc[LAYERS_VERTEX + 2].zw);
#endif
#endif
#ifdef ENV_VERTEX
    // The sphere map's coordinates: the mirrored view in the camera's space.
    vec3 mirrored = reflect(normalize(position.xyz - vc[ENV_VERTEX + 3].xyz), normal);
    uv.zw = vec2(0.5 + 0.5 * dot(mirrored, vc[ENV_VERTEX].xyz), 0.5 - 0.5 * dot(mirrored, vc[ENV_VERTEX + 1].xyz));
#endif
#ifdef MIRROR
    vLayers = vec4(dot(vc[4], position), dot(vc[5], position), dot(vc[6], position), dot(vc[7], position));
#endif
#ifndef EYE
    vTexCoord = uv;
#endif
    vClip = clip;
    gl_Position = clip * uClipScale + clip.w * uClipOffset;
}
)";

const char kMaterialFragmentSource[] = R"(
in vec4 vColor;
in vec4 vShade;
in vec4 vTexCoord;
in vec4 vLayers;
in float vFog;
in vec3 vPosition;
in vec3 vNormal;
in vec3 vTangent;
in vec3 vBinormal;
in vec4 vClip;

// A map that moves something: how far, from its blue and alpha.
vec2 Shift(vec4 texel) { return texel.ab - 0.5; }
vec2 Slope(vec4 texel) { return vec2(texel.r * texel.a, texel.g) * 2.0 - 1.0; }
float Highlight(vec3 normal, vec3 view, vec3 light, float exponent)
{
    return pow(Facing(normal, normalize(view + light)) + 0.001, exponent);
}

// The normal the bumps are added to (constant 0.x: their depth).
vec3 SurfaceNormal()
{
    vec3 normal = vNormal;
#ifdef NORMAL_UNIT
    vec2 slope = Slope(SAMPLE(NORMAL_UNIT, vTexCoord.xy));
#ifdef LAYER_NORMAL_UNIT
    slope = mix(Slope(SAMPLE(LAYER_NORMAL_UNIT, vTexCoord.xy)), slope, SAMPLE(1, vTexCoord.zw).a * vColor.a);
#endif
    normal = normalize(normal + (vTangent * slope.x + vBinormal * slope.y) * fc[0].x);
#endif
    return normal;
}

// What a surface sends back: light spread evenly, and highlights.
struct Lit {
    vec3 light;
    vec3 gloss;
};

#if defined(PIXEL_LIGHTS) && !defined(TONED)
// The sun and the local lights are each held at white.
Lit SurfaceLight()
{
    Lit lit = Lit(vec3(0.0), vec3(0.0));
    vec3 normal = SurfaceNormal();
#ifdef SPECULAR_UNIT
    vec3 view = normalize(fc[EYE_SLOT].xyz - vPosition);
    vec3 sunNormal = normal;
#else
    vec3 sunNormal = vNormal;
#endif
    float sun = Facing(sunNormal, LIGHT(2).xyz) * LIGHT(2).w;
    vec3 locals = vec3(0.0), towards;
    for (int i = 0; i < LOCAL_LIGHTS; ++i) {
        float share = LocalLight(i, vPosition, towards);
        share *= Facing(normal, towards);
        locals += LIGHT(4 + 3 * i).rgb * share;
#ifdef SPECULAR_UNIT
        lit.gloss += LIGHT(4 + 3 * i).rgb * share * Highlight(normal, view, towards, fc[0].y);
#endif
    }
#ifdef SPECULAR_UNIT
    // NOTE: the glossy materials count the ambient light twice, as the original does.
    locals += LIGHT(0).rgb;
    lit.gloss += LIGHT(1).rgb * sun * Highlight(normal, view, LIGHT(2).xyz, fc[0].y);
    lit.gloss *= SAMPLE(SPECULAR_UNIT, vTexCoord.xy).rgb * fc[0].z;
#endif
    lit.light = min(LIGHT(0).rgb + LIGHT(1).rgb * sun, 1.0) + min(locals, 1.0);
    return lit;
}
#else
Lit SurfaceLight() { return Lit(vec3(0.0), vec3(0.0)); }
#endif

#if defined(TONED) || defined(FUR)
vec3 Linear(vec3 color) { return pow(color + 0.001, vec3(2.2)); }
// The film curve of Hejl and Burgess-Dawson: linear light in, display values out.
vec3 Film(vec3 light)
{
    vec3 x = max(light - 0.004, 0.0);
    return (x * (6.2 * x + 0.5)) / (x * (6.2 * x + 1.7) + 0.06);
}
#endif

// Forced transparency: (lowest alpha, the item's opacity).
float Opacity(float alpha)
{
#ifdef ALPHA_SLOT
    return max(alpha, fc[ALPHA_SLOT].x) * fc[ALPHA_SLOT].y;
#else
    return alpha;
#endif
}

vec4 Material()
{
#if defined(EYE)
    // A lid covers the iris where its half of the texture reaches.
    vec4 lid = vLayers.y < 0.5 ? SAMPLE(1, vLayers.xy) : (vLayers.w >= 0.5 ? SAMPLE(1, vLayers.zw) : vec4(0.0));
    // The iris is one of several side by side: constant 3 = (how many, which one, shine).
    vec4 ball = vec4(0.0);
    if (vTexCoord.w > 0.0) {
        vec2 at = vTexCoord.xy / vTexCoord.w;
        float left = (fc[3].y - 1.0) / fc[3].x;
        ball = SAMPLE(0, vec2(clamp(left + at.x / fc[3].x, left, fc[3].y / fc[3].x), at.y));
    }
    vec4 color = vec4(mix(ball.rgb, lid.rgb, lid.a), ball.a);
    if (lid == vec4(0.0)) {
        vec3 mirrored = reflect(normalize(vPosition - fc[1].xyz), normalize(vPosition - fc[0].xyz));
        vec2 at = mirrored.xy / (2.0 * mirrored.z + 2.0);
        color.rgb += SAMPLE(2, vec2(0.5 + at.x, 0.5 - at.y)).rgb * fc[3].z;
    }
    color *= vColor;
    color.a = Opacity(color.a);
    return color;

#elif defined(FIN)
    vec4 color = SAMPLE(0, vTexCoord.xy);
    color = vec4(Linear(color.rgb), color.a) * vColor;
    color.rgb = mix(color.rgb, vShade.rgb, vShade.a);
    return color;

#elif defined(FUR)
    vec4 base = SAMPLE(0, vTexCoord.xy);
    vec3 view = normalize(vc[FUR_EYE].xyz - vPosition);
    vec3 rim = fc[1].rgb * pow(1.001 - Facing(vNormal, view), fc[1].w);
    vec4 color = vec4(Linear(base.rgb) * (vColor.rgb + rim), base.a * vColor.a);
#ifdef SHELL
    // The hairs, each cut off at its length: constant 0 = (height of the shell, brightness, strength, exponent).
    vec4 hair = SAMPLE(1, vTexCoord.zw);
    float height = clamp(fc[0].x / max(hair.b, 0.00001), 0.0, 1.0);
    color.rgb *= hair.r * fc[0].y;
    color.a *= fc[0].z * (1.0 - pow(height + 0.001, fc[0].w));
#endif
    color.rgb = mix(color.rgb, vShade.rgb, vShade.a);
    return color;

#elif defined(TONED)
    // Characters: constant 3 = rim light, 4 = (ambient, direct) strength. A ramp texture turns
    // the angle of the light into its brightness, the sun in its first row, local lights in the last.
    vec4 base = SAMPLE(0, vTexCoord.xy);
    vec3 albedo = Linear(base.rgb);
    vec3 light = (vColor.rgb + fc[16].rgb) * fc[4].x;
    vec3 gloss = vec3(0.0);
#ifdef PIXEL_LIGHTS
    vec3 view = normalize(fc[1].xyz - vPosition);
    float edge = 1.001 - Facing(vNormal, view);
#ifdef FAKE_FUR_UNIT
    // Towards the outline the fur shows: constant 5.x = how suddenly.
    vec4 hair = SAMPLE(FAKE_FUR_UNIT, vTexCoord.xy);
    float share = pow(edge, fc[5].x);
    albedo *= mix(vec3(1.0), Linear(hair.rgb), share);
    base.a *= mix(1.0, hair.a, share);
#endif
    vec3 normal = SurfaceNormal();
    float facing = Facing(normal, LIGHT(2).xyz);
    vec3 direct = SAMPLE(RAMP_UNIT, vec2(0.5 + 0.5 * facing, 0.0)).rgb * LIGHT(1).rgb * LIGHT(2).w;
    vec3 towards;
    for (int i = 0; i < LOCAL_LIGHTS; ++i) {
        float share = LocalLight(i, vPosition, towards);
        float local = Facing(normal, towards);
        direct += SAMPLE(RAMP_UNIT, vec2(0.5 + 0.5 * local, 1.0)).rgb * LIGHT(4 + 3 * i).rgb * share;
#ifdef SPECULAR_UNIT
        gloss += LIGHT(4 + 3 * i).rgb * share * local * Highlight(normal, view, towards, fc[0].y);
#endif
    }
    light += direct * fc[4].y + fc[3].rgb * pow(edge, fc[3].w);
#ifdef SPECULAR_UNIT
    gloss += LIGHT(1).rgb * facing * Highlight(normal, view, LIGHT(2).xyz, fc[0].y);
    gloss *= SAMPLE(SPECULAR_UNIT, vTexCoord.xy).rgb * fc[0].z;
#endif
#endif
    return vec4(Film(albedo * light + gloss), Opacity(base.a * vColor.a));

#elif defined(WATER)
    // Two moving layers of a bump map (constant 0: their strengths) shift the base texture, bend
    // the surface and with it the reflection, a map of the sky seen from below. The base texture
    // colours the reflection; foam lies on top.
    vec2 first = Shift(SAMPLE(1, vLayers.xy)) * fc[0].x;
    vec2 second = Shift(SAMPLE(1, vLayers.zw)) * fc[0].y;
    vec2 warp = first + second;
    vec3 normal = vec3(warp.x * 0.5, 0.0, warp.y * 0.5);
    normal.y = sqrt(max(1.0 - dot(normal, normal), 0.0));
    vec3 view = normalize(vPosition - fc[2].xyz);
    vec3 mirrored = reflect(view, normal);
    vec3 sky = SAMPLE(3, 0.5 - mirrored.xz / (2.0 * mirrored.y + 2.0)).rgb * fc[WATER_STRENGTH].x;
    vec4 base = SAMPLE(0, vTexCoord.xy + warp);
#ifdef DEEP_WATER
    // What lies below: a picture of the ground, bent by the surface.
    vec3 bent = view + normal * (dot(normal, view) * (fc[3].x - 1.0));
    vec3 under = SAMPLE(4, bent.xz / bent.y * (fc[3].y * fc[3].z + fc[3].w)).rgb * fc[WATER_STRENGTH].y;
    sky = mix(under, sky, vShade.y);
#endif
    vec3 color = base.rgb * sky;
#ifdef FOAM_UNIT
    vec4 foam = SAMPLE(FOAM_UNIT, vTexCoord.zw + warp * fc[1].w);
    color = mix(color, foam.rgb, vShade.x * foam.a);
#endif
    color *= vColor.rgb;
#ifdef CLEAR_WATER
    // What lies below: the frame so far (unit 5), moved by a map of its own (constants 3 and 4:
    // offset, strength, scale). Alpha 1 marks what stands in front of the water.
    vec2 screen = vec2(0.5 + 0.5 * vClip.x / vClip.w, 0.5 - 0.5 * vClip.y / vClip.w);
#ifdef FOAM_UNIT
    vec2 uv = vTexCoord.xy;
#else
    vec2 uv = vTexCoord.zw;
#endif
    vec2 away = vec2(0.0);
    for (int i = 3; i <= 4; ++i)
        away += Shift(SAMPLE(4, uv * fc[i].w + fc[i].xy)) * fc[i].z;
    vec4 under = SAMPLE(5, screen + away);
    if (under.a < 1.0)
        under.rgb = SAMPLE(5, screen).rgb;
    return vec4(mix(under.rgb * fc[WATER_STRENGTH].y, color, vShade.y), base.a);
#else
#if WATER_STRENGTH == 5
    return vec4(color, base.a);     // NOTE: the third water ignores the opacity of its vertices
#else
    return vec4(color, base.a * vColor.a);
#endif
#endif

#elif defined(PLAIN_WATER)
    vec2 at = vTexCoord.xy;
    vec2 warp = Shift(SAMPLE(1, Moved(at, vec4(fc[2].xy, fc[4].xy), fc[3].xy))) * fc[1].x +
                Shift(SAMPLE(1, Moved(at, vec4(fc[5].xy, fc[7].xy), fc[6].xy))) * fc[1].y;
    vec4 color = SAMPLE(0, at + warp) * vColor;
#ifdef SHINE
    vec3 normal = vec3(warp.x, sqrt(max(1.0 - warp.x * warp.x, 0.0)), warp.y);
    vec3 view = normalize(fc[10].xyz - vPosition);
    color.rgb += fc[17].rgb * Facing(normal, fc[18].xyz) * fc[18].w * Highlight(normal, view, fc[18].xyz, fc[9].y) * fc[9].z;
#endif
#ifdef FOAM_UNIT
    vec4 foam = SAMPLE(FOAM_UNIT, vTexCoord.zw + warp * fc[9].w);
    color.rgb = mix(color.rgb, foam.rgb, vShade.x * foam.a);
#endif
    return color;

#elif defined(HEIGHT_FOG)
    // The surface of a fog volume, denser the deeper the view goes on behind it: constant 1 =
    // (depth at which it is full, mix of the two layers, row of the ramp, least density).
    vec4 color = SAMPLE(0, vTexCoord.zw) * vColor;
    float behind = EyeDistance(texelFetch(uTexture4, ivec2(gl_FragCoord.xy), 0).r, fc[0]);
    float density = clamp(max((behind - vClip.w) / fc[1].x, fc[1].w), 0.0, 1.0);
#ifdef FOG_RAMP
    density = SAMPLE(2, vec2(density, fc[1].z)).r;
#else
    density *= density;
#endif
#ifdef FOG_LAYERS
    vec2 at = vTexCoord.xy;
    density *= mix(SAMPLE(1, Moved(at, vec4(fc[6].xy, fc[8].xy), fc[7].xy)).a,
                   SAMPLE(1, Moved(at, vec4(fc[3].xy, fc[5].xy), fc[4].xy)).b, fc[1].y);
#endif
    color.a *= density;
    return color;

#elif defined(CAUSTICS)
    // Moving light on the ground: one frame of a sheet of them, on top where the mesh asks for it.
    vec3 color = SAMPLE(0, vTexCoord.xy).rgb + SAMPLE(1, fract(vLayers.xy) * fc[0].xy + vLayers.zw).rgb * vColor.a;
    return vec4(color * vColor.rgb, 1.0);

#else
    Lit lit = SurfaceLight();
    vec3 light = vColor.rgb + lit.light;
#ifdef TWO_LAYERS
    // The second texture lies under the first where its alpha says so, blended (1) or added (0).
    vec4 under = SAMPLE(1, vTexCoord.zw);
    vec4 over = SAMPLE(0, vTexCoord.xy);
    float share = under.a * vColor.a;
    vec3 both = under.rgb * (1.0 - share * fc[TWO_LAYERS].x) + over.rgb * share;
    return vec4(both * light + lit.gloss, LAYERS_ALPHA(over.a * vColor.a));
#endif
    vec2 at = vTexCoord.xy;
#ifdef WARP_VERTEX
    at += Shift(SAMPLE(1, vLayers.xy)) * fc[1].x + Shift(SAMPLE(1, vLayers.zw)) * fc[1].y;
#endif
#ifdef WARP_FRAGMENT
    at += Shift(SAMPLE(1, Moved(vTexCoord.xy, vec4(fc[2].xy, fc[4].xy), fc[3].xy))) * fc[1].x +
          Shift(SAMPLE(1, Moved(vTexCoord.xy, vec4(fc[5].xy, fc[7].xy), fc[6].xy))) * fc[1].y;
#endif
    vec4 color = SAMPLE(0, at);
#ifdef MASK_UNIT
    // Decals one over the other, each where its channel of the mask lets it.
    vec4 mask = SAMPLE(MASK_UNIT, vTexCoord.zw);
    vec4 decal = SAMPLE(FIRST_DECAL, vLayers.xy);
    color.rgb = mix(color.rgb, decal.rgb, decal.a * mask.r);
    decal = SAMPLE(SECOND_DECAL, vLayers.zw);
    color.rgb = mix(color.rgb, decal.rgb, decal.a * mask.g);
#ifdef THIRD_LAYER
    decal = SAMPLE(THIRD_DECAL, vShade.xy);
    color.rgb = mix(color.rgb, decal.rgb, decal.a * mask.b);
#endif
#endif
#if defined(ENV_UNIT) || defined(MIRROR)
    // A reflection where the texture's alpha asks for it; constant 0.w: blended (1) or added (0).
    float weight = color.a;
#ifdef ENV_VISIBILITY
    // (.., opacity, whether the vertex alpha fades the item instead of its shine)
    weight *= mix(vColor.a, 1.0, fc[ENV_VISIBILITY].z);
#else
    weight *= vColor.a;
#endif
#ifdef MIRROR
    vec3 image = SAMPLE(1, vLayers.xy / vLayers.w).rgb;
#elif defined(ENV_BASIS)
    vec3 mirrored = reflect(normalize(vPosition - fc[ENV_BASIS + 3].xyz), SurfaceNormal());
    vec3 image = SAMPLE(ENV_UNIT, vec2(0.5 + 0.5 * dot(mirrored, fc[ENV_BASIS].xyz), 0.5 - 0.5 * dot(mirrored, fc[ENV_BASIS + 1].xyz))).rgb;
#else
    vec3 image = SAMPLE(ENV_UNIT, vTexCoord.zw).rgb;
#endif
    color.rgb = color.rgb * (1.0 - weight * fc[0].w) + image * weight;
#ifdef MIRROR
    return vec4((color.rgb + lit.gloss) * light, fc[1].y) * fc[2];
#elif defined(ENV_VISIBILITY)
    return vec4((color.rgb + lit.gloss) * light, fc[ENV_VISIBILITY].y * mix(1.0, vColor.a, fc[ENV_VISIBILITY].z));
#else
    return vec4(color.rgb * light + lit.gloss, Opacity(weight));
#endif
#endif
#ifdef LEAST_ALPHA
    color.a = max(color.a, fc[LEAST_ALPHA].w);
#endif
    color = vec4(color.rgb * light + lit.gloss, Opacity(color.a * vColor.a));
#ifdef SNOW_RIM
    // Snow lights up at its outline.
    float edge = 1.0 - Facing(vNormal, normalize(fc[SNOW_RIM].xyz - vPosition));
    color.rgb += fc[SNOW_RIM + 1].rgb * edge * edge;
#endif
#ifdef SPARKLES
    // Glitter: a map of points against the same map moved a little.
#ifdef MASK_UNIT
    vec3 glitter = SAMPLE(1, vTexCoord.xy).rgb * SAMPLE(1, vTexCoord.xy + fc[1].xy).a * fc[SPARKLES].x * mask.b;
    color.rgb += glitter * clamp((glitter - fc[SPARKLES].y) / fc[SPARKLES].z, 0.0, 1.0);
#else
    vec3 glitter = SAMPLE(1, vTexCoord.xy).rgb * SAMPLE(1, vLayers.xy).a * fc[SPARKLES].x;
    color.rgb += glitter * clamp(glitter * fc[SPARKLES].y + fc[SPARKLES].z, 0.0, 1.0);
#endif
#endif
    return color;
#endif
}

void main()
{
    vec4 color = Material();
#ifdef SOFT_UNIT
    // Fades out in the last unit before what is behind it.
    color.a *= clamp(EyeDistance(texelFetch(uTexture1, ivec2(gl_FragCoord.xy), 0).r, fc[0]) - vClip.w, 0.0, 1.0);
#endif
#ifdef FOG
    color.rgb = mix(color.rgb, fc[32].rgb, vFog);
#endif
#ifdef FUR
    color.rgb = Film(color.rgb);
#endif
    if (!AlphaTestPasses(color.a))
        discard;
    oColor = color;
}
)";

namespace {

bool StartsWith(std::string_view text, std::string_view prefix)
{
    return text.substr(0, prefix.size()) == prefix;
}

bool Contains(std::string_view text, std::string_view part)
{
    return text.find(part) != std::string_view::npos;
}

// Local lights of a lit program: the number at the end of its name (before
// the "_SK", "_UVX", "_D" and "_Refr" of vertex programs).
int LocalLightCount(std::string_view name)
{
    for (std::string_view suffix : { "_D", "_Refr", "_SK", "_UVX" })
        if (name.size() > suffix.size() && name.substr(name.size() - suffix.size()) == suffix)
            name.remove_suffix(suffix.size());
    if (name.size() < 2 || name[name.size() - 2] != '_')
        return 0;
    const char digit = name.back();
    return digit >= '1' && digit <= '4' ? digit - '0' : 0;
}

// What a family of programs has in common: the start of its fragment
// programs' names, its own #defines, and of the programs lit per pixel the
// units of the normal and the specular map (0 = none) and the slot of the eye.
struct Family {
    const char* prefix;
    const char* defines;
    int uvRegister;         // texture coordinate transform of the "_UVX" programs, 0 = none
    bool alwaysMovesUv;     // all its programs have it
    int normalUnit;
    int specularUnit;
    int eyeSlot;
};

const char kEnvironment[] =
    "#define ENV_UNIT 1\n#define ENV_VERTEX 7\n#define ENV_VISIBILITY 1\n#define FOG\n";
const char kPlain[] = "#define ALPHA_SLOT 2\n#define FOG\n";
const char kFur[] =
    "#define FUR\n#define FOG\n#define READS_VERTEX_CONSTANTS\n#define FUR_VERTEX 6\n#define FUR_EYE 9\n"
    "#define AMBIENT_CUBE 37\n#define WORLD_ROWS 33\n";
const char kFins[] = "#define FUR\n#define FOG\n#define FUR_VERTEX 5\n#define FIN 4\n";

// Longer names first where one starts with another.
const Family kFamilies[] = {
    { "SprParticle_Soft", "#define SOFT_UNIT 1\n", 0, false, 0, 0, 0 },
    { "SprParticle", "", 0, false, 0, 0, 0 },
    { "GeoParticle", "#define INSTANCED\n#define TINT 4\n#define LEAST_ALPHA 0\n#define FOG\n", 0, false, 0, 0, 0 },
    { "Sly2UV", "#define TWO_LAYERS 0\n#define SECOND_UV\n#define MOVES_SECOND_LAYER\n#define LAYERS_ALPHA(a) 1.0\n#define FOG\n", 4, false, 0, 0, 0 },
    { "SlyCaustics", "#define CAUSTICS\n#define FOG\n", 4, false, 0, 0, 0 },
    { "SlyCharacter2", "#define TONED\n#define RAMP_UNIT 1\n#define AMBIENT_CUBE 10\n#define WORLD_ROWS 6\n#define ALPHA_SLOT 2\n#define FOG\n",
      4, true, 2, 3, 1 },
    { "SlyCharacterFakeFur",
      "#define TONED\n#define FAKE_FUR_UNIT 1\n#define RAMP_UNIT 2\n#define AMBIENT_CUBE 10\n#define WORLD_ROWS 6\n#define ALPHA_SLOT 2\n#define FOG\n",
      4, true, 3, 4, 1 },
    { "SlyCharacterEye", "#define EYE\n#define ALPHA_SLOT 2\n", 0, false, 0, 0, 0 },
    { "SlyCharacterFurFin", kFins, 0, false, 0, 0, 0 },
    { "SlyCharacterFur", kFur, 0, false, 0, 0, 0 },
    { "SlyCharacter", "#define ENV_UNIT 1\n#define ENV_VERTEX 7\n#define ALPHA_SLOT 2\n#define FOG\n", 4, true, 2, 3, 1 },
    { "SlyDecal4", "#define LAYERS_VERTEX 4\n#define THIRD_LAYER\n#define MASK_UNIT 1\n#define FIRST_DECAL 2\n#define SECOND_DECAL 3\n#define THIRD_DECAL 4\n#define FOG\n",
      0, false, 0, 0, 0 },
    { "SlyDecal", "#define TWO_LAYERS 3\n#define MOVES_SECOND_LAYER\n#define LAYERS_ALPHA(a) a\n#define FOG\n", 4, false, 2, 4, 1 },
    { "SlyEnvMap", kEnvironment, 4, false, 2, 3, 5 },
    { "SlyHeightFog", "#define HEIGHT_FOG\n#define MOVES_SECOND_LAYER\n#define WORLD_MATRIX\n#define WAVES 11\n#define FOG\n", 8, false, 0, 0, 0 },
    { "SlyMirror", "#define MIRROR\n#define FOG\n", 8, false, 2, 3, 6 },
    { "SlyPanorama", kPlain, 4, false, 1, 2, 1 },
    { "SlyProp", "#define PROP_TINT 7\n#define ALPHA_SLOT 2\n#define FOG\n", 4, false, 1, 2, 1 },
    { "SlyShrub", "#define TINT 4\n#define SWAY 6\n#define FOG\n", 0, false, 0, 0, 0 },
    { "SlyTerrainSnowDecal", "#define LAYERS_VERTEX 8\n#define MASK_UNIT 2\n#define FIRST_DECAL 3\n#define SECOND_DECAL 4\n#define SNOW_COLORS 6\n#define ALPHA_SLOT 0\n#define FOG\n",
      4, false, 0, 0, 0 },
    { "SlyTerrainSnow", "#define SNOW_COLORS 6\n#define SPARKLE_SHIFT 8\n#define ALPHA_SLOT 0\n#define FOG\n", 4, false, 0, 0, 0 },
    { "SlyTerrain", "", 4, false, 1, 2, 1 },
    { "SlyTextureWarp", "#define WARP_VERTEX 6\n#define ALPHA_SLOT 2\n#define FOG\n", 4, true, 0, 0, 0 },
    { "TextureWarp", "#define WARP_FRAGMENT\n#define ALPHA_SLOT 8\n#define FOG\n", 0, false, 0, 0, 0 },
    { "SlyWater2", "#define WATER 36\n#define WATER_STRENGTH 4\n#define FOG\n", 0, false, 0, 0, 0 },
    { "SlyWater3", "#define WATER 35\n#define WATER_STRENGTH 5\n#define FOG\n", 0, false, 0, 0, 0 },
    { "SlyWater", "#define PLAIN_WATER 12\n#define FOG\n", 9, false, 0, 0, 0 },
    // Classes whose programs the game's archive does not have.
    { "Diffuse", kPlain, 4, true, 1, 2, 1 },
    { "Decal", "#define FOG\n", 4, true, 0, 0, 0 },
    { "EnvMapS", kEnvironment, 4, true, 2, 3, 5 },
    { "SHO_", kPlain, 4, false, 0, 0, 0 },
    { "SAC_", kPlain, 4, true, 0, 0, 0 },
    { "SelfLight", "#define ALPHA_SLOT 2\n#define FOG\n", 0, false, 0, 0, 0 },
};

void Define(std::string& defines, const char* name, int value)
{
    defines += std::string("#define ") + name + " " + std::to_string(value) + "\n";
}

// The parts of the water that single programs add.
void AddWater(std::string_view vertex, std::string_view fragment, std::string& defines)
{
    const bool second = StartsWith(fragment, "SlyWater2");
    if (Contains(fragment, "_W"))
        Define(defines, "FOAM_UNIT", 2);
    if (Contains(vertex, "_D"))
        defines += second ? "#define WORLD_MATRIX\n#define WAVES 36\n" : "#define WORLD_MATRIX\n#define WAVES 35\n";
    if (Contains(fragment, "_Refr"))
        defines += second ? "#define DEEP_WATER\n" : "#define CLEAR_WATER\n";
    const std::string_view kind = vertex.substr(0, std::string_view("SlyWater2_0").size());
    if (kind == "SlyWater2_0" || kind == "SlyWater2_1" || kind == "SlyWater2_2" || kind == "SlyWater2_3" ||
        kind == "SlyWater3_0" || kind == "SlyWater3_1" || kind == "SlyWater3_2" || kind == "SlyWater3_3") {
        defines += "#define VERTEX_LIGHTS\n";
        Define(defines, "LOCAL_LIGHTS", kind.back() - '0');
    }
}

} // namespace

bool ChooseMaterial(std::string_view vertex, std::string_view fragment, std::string& defines)
{
    const Family* family = nullptr;
    for (const Family& candidate : kFamilies) {
        if (StartsWith(fragment, candidate.prefix)) {
            family = &candidate;
            break;
        }
    }
    if (!family)
        return false;

    defines = "#define MATERIAL\n";
    defines += family->defines;
    if (Contains(vertex, "_SK"))
        defines += "#define SKINNED\n";
    if (family->uvRegister != 0 && (family->alwaysMovesUv || Contains(vertex, "_UVX")))
        Define(defines, "UV_TRANSFORM", family->uvRegister);

    const std::string_view name = family->prefix;
    if (name == "SlyWater2" || name == "SlyWater3") {
        AddWater(vertex, fragment, defines);
        return true;
    }
    if (name == "SlyWater") {
        if (Contains(fragment, "_W"))
            Define(defines, "FOAM_UNIT", 2);
        if (fragment.substr(fragment.size() - 2) == "_1")
            defines += "#define SHINE\n";
        return true;
    }
    if (name == "SlyHeightFog") {
        if (Contains(fragment, "_W"))
            defines += "#define FOG_LAYERS\n";
        if (Contains(fragment, "_R"))
            defines += "#define FOG_RAMP\n";
        return true;
    }

    const bool perPixel = Contains(fragment, "PP_Lit");
    if (perPixel) {
        const int lights = LocalLightCount(fragment);
        defines += "#define PIXEL_LIGHTS\n";
        Define(defines, "LOCAL_LIGHTS", lights);
        // Most materials have their bumps only where a local light shows them.
        const bool toned = name == "SlyCharacter2" || name == "SlyCharacterFakeFur";
        if (family->normalUnit != 0 && (toned ? Contains(fragment, "_Nrm") : lights != 0)) {
            Define(defines, "NORMAL_UNIT", family->normalUnit);
            if (name == "SlyDecal")
                Define(defines, "LAYER_NORMAL_UNIT", 3);
        }
        if (family->specularUnit != 0 && Contains(fragment, "_Spec"))
            Define(defines, "SPECULAR_UNIT", family->specularUnit);
        Define(defines, "EYE_SLOT", family->eyeSlot);
        if (name == "SlyEnvMap" || name == "EnvMapS")
            Define(defines, "ENV_BASIS", 2);
    } else if (Contains(vertex, "_Lit") || (name.substr(0, 15) == "SlyCharacterFur" && (LocalLightCount(vertex) != 0 || Contains(vertex, "_0")))) {
        defines += "#define VERTEX_LIGHTS\n";
        Define(defines, "LOCAL_LIGHTS", LocalLightCount(vertex));
    }

    if (name == "SlyTerrain") {
        if (!Contains(fragment, "_NoFade"))
            Define(defines, "ALPHA_SLOT", 2);
        if (!Contains(fragment, "_NoFog"))
            defines += "#define FOG\n";
    } else if (name == "SlyTerrainSnow") {
        if (Contains(fragment, "_Spark"))
            Define(defines, "SPARKLES", 1);
        if (Contains(fragment, "_Rim"))
            Define(defines, "SNOW_RIM", 2);
    } else if (name == "SlyTerrainSnowDecal") {
        if (Contains(fragment, "_Spark"))
            Define(defines, "SPARKLES", 2);
        if (Contains(fragment, "_Lit_Spark"))
            Define(defines, "SNOW_RIM", 3);
    } else if (name == "SlyCharacterFur" && Contains(fragment, "Fur_S")) {
        Define(defines, "SHELL", 4);
    }
    return true;
}

} // namespace agl::gpu::gl

#endif

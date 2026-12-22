// openTIT - The GL backend's own shaders, chosen by the console programs' names.
#if defined(OPENTIT_HAS_SDL)

#include "agl/gpu/gl/GlShaders.h"

#include "platform/Platform.h"

#include <string_view>

namespace agl::gpu::gl {

namespace {

// Vertex attributes: 0 position, 1 bone weights, 2 normal, 3 colour,
// 7 bone indices, 8 texture coordinates. The vertex constant registers are
// the ones the port's technique code uploads to (AglShaderClasses.cpp).
const char kVertexSource[] = R"(
layout(location = 0) in vec4 aPosition;
layout(location = 1) in vec4 aWeights;
layout(location = 2) in vec4 aNormal;
layout(location = 3) in vec4 aColor;
layout(location = 7) in vec4 aBones;
layout(location = 8) in vec4 aTexCoord;
layout(std140) uniform VertexConstants { vec4 vc[468]; };
uniform vec4 uClipScale;
uniform vec4 uClipOffset;
uniform int uAttributes;
out vec4 vColor;
out vec2 vTexCoord;
out float vFog;

void main()
{
    vec4 clip;
    vTexCoord = aTexCoord.xy;
    vFog = 0.0;
#ifdef SCREEN_PASS
    clip = aPosition;
    vColor = vc[1];
#else
    vec4 position = vec4(aPosition.xyz, 1.0);
    vec3 normal = aNormal.xyz;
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
    normal = vec3(dot(rows[0].xyz, normal), dot(rows[1].xyz, normal), dot(rows[2].xyz, normal));
#endif
    clip = vec4(dot(vc[0], position), dot(vc[1], position), dot(vc[2], position), dot(vc[3], position));
    vColor = (uAttributes & 8) != 0 ? aColor : vec4(1.0);
#ifdef CONSTANT_COLOR
    vColor = vc[CONSTANT_COLOR];
#endif
#ifdef TINT
    vColor.rgb *= vc[TINT].rgb;
#endif
#ifdef UV_TRANSFORM
    vTexCoord = aTexCoord.x * vc[4].xy + aTexCoord.y * vc[5].xy + vc[4].zw;
#endif
#ifdef LIT
    // Ambient, sun colour and the direction towards the sun; the local lights are left out.
    if ((uAttributes & 4) != 0) {
        float sun = max(dot(normalize(normal), vc[18].xyz), 0.0);
        vColor.rgb *= vc[16].rgb + vc[17].rgb * sun;
    }
#endif
#ifdef FOG
    vFog = clamp((clip.w - vc[32].x) * vc[32].y, 0.0, 1.0) * vc[32].w;
#endif
#endif
    gl_Position = clip * uClipScale + clip.w * uClipOffset;
}
)";

const char kFragmentSource[] = R"(
in vec4 vColor;
in vec2 vTexCoord;
in float vFog;
uniform vec4 fc[34];
uniform vec4 uTextureScale;
uniform sampler2D uTexture0;
uniform int uAlphaFunc;
uniform float uAlphaRef;
layout(location = 0) out vec4 oColor;

vec4 Texture0(vec2 uv) { return texture(uTexture0, uv * uTextureScale.xy); }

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

void main()
{
    vec4 color = vColor;
#if defined(FS_TEXTURE)
    color = Texture0(vTexCoord);
#elif defined(FS_TEXTURE_COLOR)
    color = Texture0(vTexCoord) * vColor;
#elif defined(FS_TEXTURE_CONSTANT)
    color = Texture0(vTexCoord) * fc[0];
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

GLuint CompileStage(GLenum stage, const std::string& defines, const char* body)
{
    const Functions& gl = g_gl;
    const GLuint shader = gl.CreateShader(stage);
    const char* parts[] = { "#version 330 core\n", defines.c_str(), body };
    gl.ShaderSource(shader, 3, parts, nullptr);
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

GlProgram LinkProgram(const std::string& defines, const char* vertexBody, const char* fragmentBody)
{
    const Functions& gl = g_gl;
    GlProgram program;
    const GLuint vertex = CompileStage(GL_VERTEX_SHADER, defines, vertexBody);
    const GLuint fragment = CompileStage(GL_FRAGMENT_SHADER, defines, fragmentBody);
    program.id = gl.CreateProgram();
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
    program.textureScale = gl.GetUniformLocation(program.id, "uTextureScale");
    program.alphaFunc = gl.GetUniformLocation(program.id, "uAlphaFunc");
    program.alphaRef = gl.GetUniformLocation(program.id, "uAlphaRef");
    gl.UseProgram(program.id);
    const GLint texture = gl.GetUniformLocation(program.id, "uTexture0");
    if (texture >= 0)
        gl.Uniform1i(texture, 0);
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
      "#define CONSTANT_COLOR 6\n#define UV_TRANSFORM\n#define FS_TEXTURE_COLOR\n#define ALPHA_SLOT 0\n" },
    // Depth only: the colour is masked or does not matter.
    { "ZPass", Support::Exact, "" },
    { "ShadowMap_Depth", Support::Exact, "" },
    // Full screen passes.
    { "PostProc_Copy", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE\n" },
    { "PostProc_Fill", Support::Exact, "#define SCREEN_PASS\n" },
    { "PostProc_RenderTxr", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE_CONSTANT\n" },
    { "PostProc_CopyScale", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE_CONSTANT\n" },
    { "PostProc_UpSample4x", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE_CONSTANT\n" },
    { "PostProc_BloomApply", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE_CONSTANT\n" },
    { "PostProc_BloomUpSample4x", Support::Exact, "#define SCREEN_PASS\n#define FS_TEXTURE_CONSTANT\n" },
    { "PostProc_DownSample4x", Support::Approximate, "#define SCREEN_PASS\n#define FS_TEXTURE\n" },
    { "PostProc_BloomDownSample4x", Support::Approximate, "#define SCREEN_PASS\n#define FS_THRESHOLD\n" },
    { "PostProc_BloomCopyThreshold", Support::Approximate, "#define SCREEN_PASS\n#define FS_THRESHOLD\n" },
    { "PostProc_GuassianBlur11H", Support::Approximate, "#define SCREEN_PASS\n#define FS_BLUR 11\n" },
    { "PostProc_GuassianBlur11V", Support::Approximate, "#define SCREEN_PASS\n#define FS_BLUR 11\n" },
    { "PostProc_GuassianBlur03H", Support::Approximate, "#define SCREEN_PASS\n#define FS_BLUR 3\n" },
    { "PostProc_GuassianBlur03V", Support::Approximate, "#define SCREEN_PASS\n#define FS_BLUR 3\n" },
    { "PostProc_Monochrome", Support::Approximate, "#define SCREEN_PASS\n#define FS_MONOCHROME\n" },
    { "PostProc_InvMonochrome", Support::Approximate, "#define SCREEN_PASS\n#define FS_MONOCHROME\n#define INVERT\n" },
};

// Material classes drawn as "first texture times colour": the name their
// fragment programs start with and the constant slot of the item alpha.
struct MaterialFamily {
    const char* prefix;
    int alphaSlot;        // -1: ignores the item alpha
    bool alwaysMovesUv;   // uploads the texture coordinate transform for every material
    int tintRegister;     // vertex constant of the item tint, 0 = none
};
const MaterialFamily kMaterialFamilies[] = {
    { "Diffuse", 2, true, 0 },
    { "Decal", -1, true, 0 },
    { "SprParticle", -1, false, 0 },
    { "GeoParticle", -1, false, 0 },
    { "SlyCharacter", 2, false, 0 },
    { "SlyDecal", -1, false, 0 },
    { "SlyEnvMap", 1, false, 0 },
    { "SlyPanorama", 2, false, 0 },
    { "SlyProp", 2, false, 7 },
    { "SlyTerrainSnow", 0, false, 0 },
    { "SlyTerrain", 2, false, 0 },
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
    for (const MaterialFamily& family : kMaterialFamilies) {
        if (!StartsWith(fragment, family.prefix))
            continue;
        // Shells and fins need geometry work the simple shader does not do.
        if (Contains(fragment, "FurFin") || Contains(vertex, "FurFin"))
            return recipe;
        recipe.support = Support::Approximate;
        recipe.defines = "#define FS_TEXTURE_COLOR\n" + skinned;
        if (family.alwaysMovesUv || Contains(vertex, "_UVX"))
            recipe.defines += "#define UV_TRANSFORM\n";
        if (Contains(vertex, "_Lit") || Contains(vertex, "PP"))
            recipe.defines += "#define LIT\n";
        if (!Contains(vertex, "_NoFog") && !Contains(fragment, "Particle"))
            recipe.defines += "#define FOG\n";
        if (family.alphaSlot >= 0)
            recipe.defines += "#define ALPHA_SLOT " + std::to_string(family.alphaSlot) + "\n";
        if (family.tintRegister != 0)
            recipe.defines += "#define TINT " + std::to_string(family.tintRegister) + "\n";
        return recipe;
    }
    return recipe;
}

} // namespace

const GlProgram* ShaderLibrary::Build(const std::string& defines)
{
    auto it = m_programs.find(defines);
    if (it == m_programs.end())
        it = m_programs.emplace(defines, LinkProgram(defines, kVertexSource, kFragmentSource)).first;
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
        m_present = LinkProgram("", kPresentVertexSource, kPresentFragmentSource);
    return m_present.id ? &m_present : nullptr;
}

void ShaderLibrary::Destroy()
{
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

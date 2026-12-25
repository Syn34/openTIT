// openTIT - The GL backend's own shaders, chosen by the console programs' names.
//
// The console's microcode is never run. Every vertex/fragment program pair is
// drawn with a GLSL program written for the port:
//
//  * Exact    the shader does what the port's code feeding it says it does
//             (primitives, GUI, copies, fills, scaled copies);
//  * Approximate  a look put together from the constants and textures the
//             port's code uploads: material classes show their first
//             texture times the vertex colour, the lights (per vertex or per
//             pixel), normal, specular and environment maps, item alpha and
//             fog; filters use kernels of the port's own;
//  * Unsupported  the draw is left out.
//
// The first use of every Approximate or Unsupported program is logged.
#pragma once

#include "agl/gpu/GpuTypes.h"
#include "agl/gpu/gl/GlFunctions.h"

#include <cstdint>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace agl::gpu::gl {

enum class Support { Exact, Approximate, Unsupported };

// One linked GLSL program and its uniform locations (-1 when unused).
struct GlProgram {
    GLuint id = 0;
    GLint clipScale = -1;
    GLint clipOffset = -1;
    GLint attributes = -1;
    GLint branches = -1;         // switches of the vertex program
    GLint fragmentConstants = -1;
    GLint units = -1;
    GLint unitOffsets = -1;
    GLint cubeUnit = -1;
    GLint alphaFunc = -1;
    GLint alphaRef = -1;
    GLint depthBounds = -1;      // the depth bounds test of the programs that do it themselves
    GLint line = -1;             // width of the lines the geometry stage widens
    GLint instanced = -1;        // whether matrix and colour come with the instance (programs that can)
    bool clipPlanes = false;     // writes the distances of the six user clip planes
    uint32_t usedUnits = 0;      // bit per texture unit the program reads
};

constexpr GLuint kVertexConstantBinding = 0;
constexpr int kUsedTextureUnits = 6;    // units the programs may read
constexpr int kCubeBindingUnit = 8;     // GL unit of the one cube texture of a draw

class ShaderLibrary {
public:
    // The GLSL program for a pair, compiled on first use unless it is ready
    // already; null when the pair is not supported.
    const GlProgram* Find(const ProgramInfo* vertex, const ProgramInfo* fragment);
    // A pair that will be drawn with: its program is made ahead of time by Advance.
    void Want(const char* vertexName, const char* fragmentName);
    // The same for every effect that has a replacement of its own.
    void WantEffects();
    // Goes on with the wanted programs, a few milliseconds at most. Once a frame or so.
    void Advance();
    // The program that shows the finished frame in the window.
    const GlProgram* GetPresentProgram();
    // The antialiasing pass over the finished frame.
    const GlProgram* GetSmoothProgram();
    void Destroy();

private:
    struct Entry {
        GlProgram program;
        bool ready = false;     // checked, and the uniforms looked up
    };

    struct Building {
        Entry* entry;
        std::string defines;
    };

    Entry& Start(const std::string& defines);
    const GlProgram* Build(const std::string& defines);

    std::map<std::string, Entry> m_programs;                           // by #define block
    std::deque<std::string> m_wanted;                                  // not started yet
    std::vector<Building> m_building;                                  // started, the driver works on them
    std::set<std::string> m_asked;                                     // all that were ever wanted
    std::map<std::pair<const ProgramInfo*, const ProgramInfo*>, const GlProgram*> m_pairs;
    std::set<std::string> m_reported;
    GlProgram m_present;
    GlProgram m_smooth;
};

} // namespace agl::gpu::gl

// openTIT - Stand-in shader programs for runs without the shader archive.
//
// The PC renderer never executes the console's shader microcode; it draws
// with its own shaders, chosen by the program's name. What Agl itself needs
// from a loaded program is its parameter table (which constants exist and
// where their values are kept). When System\Shaders.Zip is missing, that part
// is made up here: a program image with every constant the material class or
// pass asks for and no code behind it.
#pragma once

#include "agl/AglShader.h"
#include "agl/gpu/CgProgram.h"

namespace agl {

// From now on programs are made up instead of loaded.
void EnableStandInPrograms();
bool StandInProgramsEnabled();

// A vertex program image that accepts every vertex attribute.
gpu::CgProgram* MakeStandInVertexImage(const char* name);
// A fragment program image with the constants of the two parameter tables
// ('extra' may be null).
gpu::CgProgram* MakeStandInFragmentImage(const AglGlobalShaderParam* common, const AglGlobalShaderParam* extra);

} // namespace agl

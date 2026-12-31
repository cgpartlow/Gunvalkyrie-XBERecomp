#pragma once
// Shaders ahead of their first use. A shader is generated from what the title draws, and compiling one takes tens of
// milliseconds, so a scene's first frame used to stall while its shaders compiled. Two files beside the exe end that:
// - shader_cache\<hash>.bin: each compiled shader, so a shader compiles once on a PC (LoadCached, StoreCached); a file
//   is dated when read, and once every listed shader has been made or read in a run, those unused for two weeks are
//   removed (an older renderer's shaders, which no longer match any source);
// - shader_cache\programs.dat: the title's vertex programs this PC has loaded, so their listed shaders are made at
//   start too, not when their stage loads (kept with the compiled shaders, never in the list);
// - shaders.list: a recipe for every shader a play session needed, added to as new ones turn up (the Record calls). A
//   recipe is what the shader was generated from, not the shader: a pixel shader's key, a fixed function vertex
//   shader's key, and for one of the title's own vertex programs only the program's hash and how it was used. At
//   start (Start) worker threads generate and compile the listed shaders the cache lacks, in the background while the
//   title boots; a vertex program's are made once the title has loaded that program (NoteProgram), from the player's
//   own copy. The list can be shared with a release: it holds none of the title's code.
// - shader_lists\*.list: other PCs' shaders.list files, dropped here; at start their recipes the list lacks are added
//   to it and compiled, so a list played up on one PC (a Steam Deck, say) serves them all.
// - pipelines.list: the pipelines of the Direct3D 12 and Vulkan renderers, made at start once the shaders are (see
//   ListedPipelines and gpu/pipeline_warm.h);
//   other PCs' in pipeline_lists\*.list.
#include <cstdint>
#include <string>
#include <vector>

#ifndef _WIN32
#include <windows.h>  // Linux's stand-in comes first
#endif
#include <d3dcommon.h>
#include <wrl/client.h>

#include "gpu/shaders.h"

namespace gpu {

// a point sprite's program hands its point size to SpriteHlsl in tc3, whose coordinates the sprite makes
std::string SpriteSizeHlsl(std::string s);

namespace warm {

// a shader's cache name from its source, entry point and profile; check is a second hash of the source
// the compiler's flags for every shader, the renderer's and the background compiles' alike: the cache's entries are
// only right for these (a change of them needs a new kCacheMagic in shader_warm.cpp)
constexpr unsigned kCompileFlags = 0;  // D3DCOMPILE_OPTIMIZATION_LEVEL1, which d3dcompiler.h defines as 0
uint64_t ShaderHash(const std::string& src, const char* entry, const char* profile, uint64_t& check);
bool LoadCached(uint64_t hash, uint64_t check, size_t source_size, Microsoft::WRL::ComPtr<ID3DBlob>& code);
void StoreCached(uint64_t hash, uint64_t check, size_t source_size, ID3DBlob* code);

// One compile of a shader at a time: the renderer and the background compiles each claim a shader before compiling it
// and release it once it is in the cache (or failed). Claim waits while another has it and then says false: look in
// the cache again. TryClaim does not wait.
bool Claim(uint64_t hash);
bool TryClaim(uint64_t hash);
void Release(uint64_t hash);

// ShaderBuilds' compilers (gpu/shader_builds.h), any thread: from the cache, or compiled and put in it. Direct3D's
// bytecode, and SPIR-V for Vulkan. Null with the errors when a shader doesn't compile
Microsoft::WRL::ComPtr<ID3DBlob> CachedDxbc(const std::string& src, const std::string& entry,
                                            const std::string& profile, std::string& errors);
Microsoft::WRL::ComPtr<ID3DBlob> CachedSpirv(const std::string& src, const std::string& entry,
                                             const std::string& profile, std::string& errors);

// what the background compiles make: Direct3D's bytecode (D3DCompile, shader model 5) or SPIR-V for Vulkan (DXC,
// shader model 6). The cache keeps them apart, a shader's name hashing its profile
enum class Flavour { Dxbc, Spirv };
// reads shaders.list and starts compiling what the cache lacks, as the renderer starting wants them; again for the
// other flavour when the renderer is swapped
void Start(Flavour flavour = Flavour::Dxbc);
// the background compiles' progress: the current batch's shaders done of those queued, true while a batch has shaders
// to compile that were not in the cache (the game's "compiling shaders" notice); the pipelines made ahead count too,
// while one of them has taken long (a driver compiling it, not taking it from its own cache)
bool Progress(uint32_t& done, uint32_t& total);
// no shader queued or compiling: every listed shader is made (or waiting for its program)
bool Idle();

// Pipelines ahead of their first use: a renderer's pipeline (the shaders with the draw's state) is compiled by the
// driver when made, a stall again at a scene's first frame (long under Proton, whose translation compiles each one).
// pipelines.list keeps the key of every pipeline the renderer made, its shaders named by recipe so the list outlives
// a runtime generating them differently. The keys are opaque here and of the renderer's size (another size, another
// version: a new list starts). Other PCs' pipelines.list files dropped in pipeline_lists\ (or shader_lists\; under any
// name ending .list or .pipelines) are merged into it as the shader lists are. The renderer makes the listed ones in the background
// once Idle.
// grown_from: the key's size before fields were added at its end, 0 for none: a list of those is read (and written
// again) with the new fields 0
std::vector<std::vector<uint8_t>> ListedPipelines(uint32_t size, uint32_t grown_from = 0);
void RecordPipeline(const void* key, uint32_t size);
// a listed pipeline names its shaders by recipe (the Record calls' result), which outlives a runtime generating the
// shader differently: CurrentShader gives the recipe's shader as this runtime makes it, once a background compile or
// a draw has generated it this run (false until then: a vertex program's waits for the program)
bool CurrentShader(uint64_t recipe, uint64_t& shader);
// the recipe's shader as Vulkan has it, whose cache name differs from Direct3D's (the Record calls are given that one)
void ResolveSpirv(uint64_t recipe, uint64_t shader);
// recipes resolved so far: a pipeline waiting for its shaders is tried again when it changes
uint32_t ResolvedCount();
// a compiled shader by its cache name alone (a listed pipeline's, whose source is not to hand)
bool LoadCachedCode(uint64_t hash, Microsoft::WRL::ComPtr<ID3DBlob>& code);
// the pipelines being made ahead, for Progress: queued, and each one made (slow: it took the driver long)
void PipelineWork(uint32_t count);
void PipelineDone(bool slow);

// the title made or selected a vertex program: its listed shaders can be compiled now
void NoteProgram(const std::vector<uint32_t>& program);

// a shader the title just needed (its cache name and what it was generated from), added to the list when new; each
// returns the recipe's name, which pipelines.list uses for the shader
uint64_t RecordPixel(uint64_t shader, const PixelKey& key);
uint64_t RecordProgram(uint64_t shader, const std::vector<uint32_t>& program, uint16_t regs, uint64_t decode,
                       bool sprite, bool quad);
uint64_t RecordFixed(uint64_t shader, uint16_t regs, bool pretransformed, uint64_t decode, const FixedKey& key,
                     bool quad);

}  // namespace warm
}  // namespace gpu

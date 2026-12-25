#pragma once
// Parallax.h -- parallax occlusion on TR1-3 room surfaces (ParallaxShader.h),
// with depth derived from each texture's own shading. Render-only.
#include <cstdint>
#include <string>

namespace tr {
// shader_init: true when the fragment source was patched (compile-checked by
// the caller).
bool ParallaxPatchShader(std::string& fragment);
void ParallaxInvalidateProgram(uint32_t program);
// validate_draw, after the original has bound the program.
void ParallaxAfterValidate();
// Once per frame, after the last draw: also builds pending depth maps.
void ParallaxPresent();
// From the texture hooks (EnhancedEffects): a page slot was (re)created, or
// one layer of it uploaded; its depth map is rebuilt.
void ParallaxNoteTextureCreate(int slot);
void ParallaxNoteTextureUpload(int slot, int layer, int mip);
// The hand-picked material class of the texture just loaded into slot/layer
// (TR1, Tr1TextureClass.h: one of "NRGSMOPF"), or '-' when not known.
void ParallaxNoteTextureClass(int slot, int layer, char cls);
// DrawCreatureHD scope: whether this object may use parallax (scenery yes;
// Lara and creatures no). Returns the previous state for EndItemDraw.
int ParallaxBeginItemDraw(bool allow, int objectNumber, int hitPoints);
void ParallaxEndItemDraw(int previous);
} // namespace tr

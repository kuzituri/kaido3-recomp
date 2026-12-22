// Resource and vertex-input names of the two renderers (native/tools/compile_shaders.ps1 compiles every shader twice).
//   default       SDL_GPU: vertex uniforms b0 space1, textures / samplers space2, fragment uniforms b0 space3; the SPIR-V sets are
//                 the same numbers with combined image samplers; vertex inputs are TEXCOORD<location>.
//   KAIDO_NVRHI   everything in space0: VS uniforms b0, PS uniforms b1, t0 / s0, t1 / s1. The SPIR-V bindings come from the
//                 -fvk-*-shift options (NVRHI's default VulkanBindingOffsets: t 0, s 128, b 256). NVRHI's D3D12 input layout uses the
//                 semantic index for array elements only, so each vertex input has a name of its own.
#ifdef KAIDO_NVRHI
#define VS_UNIFORMS
#define PS_UNIFORMS
#define TEXTURE_SLOT(n)
#define REG_VS_UNIFORMS register(b0)
#define REG_PS_UNIFORMS register(b1)
#define REG_T(n) register(t##n)
#define REG_S(n) register(s##n)
#define VIN0 INA
#define VIN1 INB
#define VIN2 INC
#define VIN3 IND
#else
#define VS_UNIFORMS [[vk::binding(0, 1)]]
#define PS_UNIFORMS [[vk::binding(0, 3)]]
#define TEXTURE_SLOT(n) [[vk::combinedImageSampler]] [[vk::binding(n, 2)]]
#define REG_VS_UNIFORMS register(b0, space1)
#define REG_PS_UNIFORMS register(b0, space3)
#define REG_T(n) register(t##n, space2)
#define REG_S(n) register(s##n, space2)
#define VIN0 TEXCOORD0
#define VIN1 TEXCOORD1
#define VIN2 TEXCOORD2
#define VIN3 TEXCOORD3
#endif

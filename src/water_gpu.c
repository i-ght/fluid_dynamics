#include "water_gpu.h"

/* SPIR-V built from water.frag by build.sh. */
static const Uint32 water_spirv[] = {
#include "water.frag.inc"
};

bool water_gpu_init(struct water_gpu *const g, SDL_Renderer *const ren)
{
    *g = (struct water_gpu){ .ren = ren };

    SDL_GPUDevice *const device = SDL_GetGPURendererDevice(ren);
    if (!device)
        return false;

    g->shader = SDL_CreateGPUShader(device, &(SDL_GPUShaderCreateInfo){
        .code = (const Uint8 *)water_spirv,
        .code_size = sizeof water_spirv,
        .entrypoint = "main",
        .format = SDL_GPU_SHADERFORMAT_SPIRV,
        .stage = SDL_GPU_SHADERSTAGE_FRAGMENT,
        .num_samplers = 2,
        .num_uniform_buffers = 1,
    });
    g->sampler = SDL_CreateGPUSampler(device, &(SDL_GPUSamplerCreateInfo){
        .min_filter = SDL_GPU_FILTER_LINEAR,
        .mag_filter = SDL_GPU_FILTER_LINEAR,
        .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
        .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
        .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
    });
    g->quad = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                                SDL_TEXTUREACCESS_STATIC, 1, 1);
    if (!g->shader || !g->sampler || !g->quad) {
        water_gpu_quit(g);
        return false;
    }
    SDL_SetTextureBlendMode(g->quad, SDL_BLENDMODE_NONE);
    return true;
}

void water_gpu_quit(struct water_gpu *const g)
{
    if (g->ren) {
        SDL_GPUDevice *const device = SDL_GetGPURendererDevice(g->ren);

        SDL_DestroyTexture(g->quad);
        if (g->sampler)
            SDL_ReleaseGPUSampler(device, g->sampler);
        if (g->shader)
            SDL_ReleaseGPUShader(device, g->shader);
    }
    *g = (struct water_gpu){ 0 };
}

bool water_fields_init(struct water_fields *const f,
                       const struct water_gpu *const g,
                       const int w, const int h)
{
    *f = (struct water_fields){ .w = w, .h = h };
    SDL_GPUDevice *const device = SDL_GetGPURendererDevice(g->ren);

    f->data = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = 2 * w, .height = h,
        .layer_count_or_depth = 1, .num_levels = 1,
    });
    f->staging = SDL_CreateGPUTransferBuffer(device,
        &(SDL_GPUTransferBufferCreateInfo){
            .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
            .size = 2 * w * h * 4 * sizeof(float),
        });
    if (f->data) {
        const SDL_GPUTextureSamplerBinding binding = { f->data, g->sampler };

        f->state = SDL_CreateGPURenderState(g->ren,
            &(SDL_GPURenderStateCreateInfo){
                .fragment_shader = g->shader,
                .num_sampler_bindings = 1,
                .sampler_bindings = &binding,
            });
    }
    if (!f->staging || !f->state) {
        water_fields_quit(f, g);
        return false;
    }
    return true;
}

void water_fields_quit(struct water_fields *const f,
                       const struct water_gpu *const g)
{
    if (f->data || f->staging) {
        SDL_GPUDevice *const device = SDL_GetGPURendererDevice(g->ren);

        if (f->state)
            SDL_DestroyGPURenderState(f->state);
        if (f->data)
            SDL_ReleaseGPUTexture(device, f->data);
        if (f->staging)
            SDL_ReleaseGPUTransferBuffer(device, f->staging);
    }
    *f = (struct water_fields){ 0 };
}

void water_gpu_upload(const struct water_gpu *const g,
                      const struct water_fields *const f,
                      const struct water *const s)
{
    SDL_GPUDevice *const device = SDL_GetGPURendererDevice(g->ren);

    /* "Cycling" hands out fresh memory if the GPU is still reading the old. */
    float *const to = SDL_MapGPUTransferBuffer(device, f->staging, true);
    if (!to)
        return;
    water_pack(s, to, 2 * f->w * 4 * sizeof(float));
    SDL_UnmapGPUTransferBuffer(device, f->staging);

    SDL_GPUCommandBuffer *const cmd = SDL_AcquireGPUCommandBuffer(device);
    if (!cmd)
        return;
    SDL_GPUCopyPass *const pass = SDL_BeginGPUCopyPass(cmd);
    SDL_UploadToGPUTexture(pass,
        &(SDL_GPUTextureTransferInfo){ .transfer_buffer = f->staging },
        &(SDL_GPUTextureRegion){ .texture = f->data,
                                 .w = 2 * f->w, .h = f->h, .d = 1 },
        true);
    SDL_EndGPUCopyPass(pass);
    SDL_SubmitGPUCommandBuffer(cmd);
}

void water_gpu_draw(const struct water_gpu *const g,
                    const struct water_fields *const f,
                    const int out_w, const int out_h)
{
    const float sizes[4] = { f->w, f->h, out_w, out_h };

    SDL_SetGPURenderStateFragmentUniforms(f->state, 0, sizes, sizeof sizes);
    SDL_SetGPURenderState(g->ren, f->state);
    SDL_RenderTexture(g->ren, g->quad, NULL, NULL);
    SDL_SetGPURenderState(g->ren, NULL);
}

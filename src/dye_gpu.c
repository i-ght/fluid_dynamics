#include "dye_gpu.h"

#include <string.h>

/* SPIR-V built from dye.frag by build.sh. */
static const Uint32 dye_spirv[] = {
#include "dye.frag.inc"
};

static const Uint32 show_spirv[] = {
#include "show.frag.inc"
};

enum { DISC = 128 };

/* SDL takes colours given to a float target to be sRGB and linearises them.
 * The dye holds plain values, so encode first and the two cancel out. */
static struct rgb encode(const struct rgb c)
{
    const float v[3] = { c.r, c.g, c.b };
    float out[3];

    for (int k = 0; k < 3; k++) {
        out[k] = v[k] <= 0.0031308f
            ? 12.92f * v[k]
            : 1.055f * SDL_powf(v[k], 1.0f / 2.4f) - 0.055f;
    }
    return (struct rgb){ out[0], out[1], out[2] };
}

/* A texture that can be drawn into. Half floats are the finest format SDL's
 * renderer really provides; it quietly uses 8 bits for 16-bit integers. */
static SDL_Texture *dye_texture(SDL_Renderer *const ren, const int w, const int h)
{
    const SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER,
                          SDL_PIXELFORMAT_RGBA64_FLOAT);
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER,
                          SDL_TEXTUREACCESS_TARGET);
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, w);
    SDL_SetNumberProperty(p, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, h);
    SDL_Texture *const tex = SDL_CreateTextureWithProperties(ren, p);
    SDL_DestroyProperties(p);

    if (tex)
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE);
    return tex;
}

/* White, with alpha falling from 1 at the centre to 0 at the rim. */
static SDL_Texture *disc_texture(SDL_Renderer *const ren)
{
    static Uint8 pixels[DISC * DISC * 4];

    for (int j = 0; j < DISC; j++) {
        for (int i = 0; i < DISC; i++) {
            const float x = (i + 0.5f) * 2 / DISC - 1;
            const float y = (j + 0.5f) * 2 / DISC - 1;
            Uint8 *const p = &pixels[4 * (j * DISC + i)];
            p[0] = p[1] = p[2] = 255;
            p[3] = (Uint8)(255.0f * SDL_max(1 - x * x - y * y, 0.0f) + 0.5f);
        }
    }

    SDL_Texture *const tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                                               SDL_TEXTUREACCESS_STATIC,
                                               DISC, DISC);
    if (tex) {
        SDL_UpdateTexture(tex, NULL, pixels, DISC * 4);
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_ADD);
    }
    return tex;
}

bool dye_gpu_init(struct dye_gpu *const d, SDL_Renderer *const ren,
                  const int w, const int h, const int scale)
{
    *d = (struct dye_gpu){ .ren = ren, .w = w, .h = h, .scale = scale };

    SDL_GPUDevice *const device = SDL_GetGPURendererDevice(ren);
    if (!device)
        return false;

    d->shader = SDL_CreateGPUShader(device, &(SDL_GPUShaderCreateInfo){
        .code = (const Uint8 *)dye_spirv,
        .code_size = sizeof dye_spirv,
        .entrypoint = "main",
        .format = SDL_GPU_SHADERFORMAT_SPIRV,
        .stage = SDL_GPU_SHADERSTAGE_FRAGMENT,
        .num_samplers = 2,
        .num_uniform_buffers = 1,
    });
    d->show_shader = SDL_CreateGPUShader(device, &(SDL_GPUShaderCreateInfo){
        .code = (const Uint8 *)show_spirv,
        .code_size = sizeof show_spirv,
        .entrypoint = "main",
        .format = SDL_GPU_SHADERFORMAT_SPIRV,
        .stage = SDL_GPU_SHADERSTAGE_FRAGMENT,
        .num_samplers = 1,
    });
    if (d->show_shader) {
        d->show_state = SDL_CreateGPURenderState(ren,
            &(SDL_GPURenderStateCreateInfo){ .fragment_shader = d->show_shader });
    }
    d->sampler = SDL_CreateGPUSampler(device, &(SDL_GPUSamplerCreateInfo){
        .min_filter = SDL_GPU_FILTER_LINEAR,
        .mag_filter = SDL_GPU_FILTER_LINEAR,
        .address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
        .address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
        .address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
    });
    d->velocity = SDL_CreateGPUTexture(device, &(SDL_GPUTextureCreateInfo){
        .type = SDL_GPU_TEXTURETYPE_2D,
        .format = SDL_GPU_TEXTUREFORMAT_R32G32_FLOAT,
        .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
        .width = w, .height = h,
        .layer_count_or_depth = 1, .num_levels = 1,
    });
    d->staging = SDL_CreateGPUTransferBuffer(device,
        &(SDL_GPUTransferBufferCreateInfo){
            .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,
            .size = w * h * sizeof(struct vec2),
        });
    if (d->shader && d->sampler && d->velocity) {
        const SDL_GPUTextureSamplerBinding binding = { d->velocity, d->sampler };

        d->state = SDL_CreateGPURenderState(ren, &(SDL_GPURenderStateCreateInfo){
            .fragment_shader = d->shader,
            .num_sampler_bindings = 1,
            .sampler_bindings = &binding,
        });
    }
    d->now = dye_texture(ren, w * scale, h * scale);
    d->next = dye_texture(ren, w * scale, h * scale);
    d->disc = disc_texture(ren);

    if (!d->state || !d->show_state || !d->staging || !d->now || !d->next || !d->disc) {
        dye_gpu_quit(d);
        return false;
    }
    return true;
}

void dye_gpu_quit(struct dye_gpu *const d)
{
    if (d->ren) {
        SDL_GPUDevice *const device = SDL_GetGPURendererDevice(d->ren);

        SDL_DestroyTexture(d->disc);
        SDL_DestroyTexture(d->now);
        SDL_DestroyTexture(d->next);
        if (d->state)
            SDL_DestroyGPURenderState(d->state);
        if (d->show_state)
            SDL_DestroyGPURenderState(d->show_state);
        if (d->show_shader)
            SDL_ReleaseGPUShader(device, d->show_shader);
        if (d->staging)
            SDL_ReleaseGPUTransferBuffer(device, d->staging);
        if (d->velocity)
            SDL_ReleaseGPUTexture(device, d->velocity);
        if (d->sampler)
            SDL_ReleaseGPUSampler(device, d->sampler);
        if (d->shader)
            SDL_ReleaseGPUShader(device, d->shader);
    }
    *d = (struct dye_gpu){ 0 };
}

void dye_gpu_clear(struct dye_gpu *const d, const struct rgb colour)
{
    SDL_SetRenderTarget(d->ren, d->now);
    const struct rgb c = encode(colour);
    SDL_SetRenderDrawColorFloat(d->ren, c.r, c.g, c.b, 1.0f);
    SDL_RenderClear(d->ren);
    SDL_SetRenderTarget(d->ren, NULL);
}

void dye_gpu_splat(struct dye_gpu *const d, const float x, const float y,
                   const float radius, const struct rgb dye)
{
    const float r = radius * d->scale;
    const SDL_FRect area = { (x + 0.5f) * d->scale - r,
                             (y + 0.5f) * d->scale - r, 2 * r, 2 * r };

    SDL_SetRenderTarget(d->ren, d->now);
    const struct rgb c = encode(dye);
    SDL_SetTextureColorModFloat(d->disc, c.r, c.g, c.b);
    SDL_RenderTexture(d->ren, d->disc, NULL, &area);
    SDL_SetRenderTarget(d->ren, NULL);
}

static void paint(struct dye_gpu *const d, const SDL_FRect *const area,
                  const struct rgb colour, const float alpha,
                  const SDL_BlendMode blend)
{
    SDL_SetRenderTarget(d->ren, d->now);
    SDL_SetRenderDrawBlendMode(d->ren, blend);
    const struct rgb c = encode(colour);
    SDL_SetRenderDrawColorFloat(d->ren, c.r, c.g, c.b, alpha);
    SDL_RenderFillRect(d->ren, area);
    SDL_SetRenderTarget(d->ren, NULL);
}

void dye_gpu_fade(struct dye_gpu *const d, const struct rgb colour,
                  const float amount)
{
    paint(d, NULL, colour, amount, SDL_BLENDMODE_BLEND);
}

void dye_gpu_fill(struct dye_gpu *const d, const SDL_FRect area,
                  const struct rgb colour)
{
    paint(d, &area, colour, 1.0f, SDL_BLENDMODE_NONE);
}

void dye_gpu_set_velocity(struct dye_gpu *const d,
                          const struct fluid2d *const f)
{
    SDL_GPUDevice *const device = SDL_GetGPURendererDevice(d->ren);
    void *const to = SDL_MapGPUTransferBuffer(device, d->staging, true);
    if (!to)
        return;
    memcpy(to, f->vel, (size_t)d->w * (size_t)d->h * sizeof *f->vel);
    SDL_UnmapGPUTransferBuffer(device, d->staging);

    SDL_GPUCommandBuffer *const cmd = SDL_AcquireGPUCommandBuffer(device);
    if (!cmd)
        return;
    SDL_GPUCopyPass *const pass = SDL_BeginGPUCopyPass(cmd);
    SDL_UploadToGPUTexture(pass,
        &(SDL_GPUTextureTransferInfo){ .transfer_buffer = d->staging },
        &(SDL_GPUTextureRegion){ .texture = d->velocity,
                                 .w = d->w, .h = d->h, .d = 1 },
        true);
    SDL_EndGPUCopyPass(pass);
    SDL_SubmitGPUCommandBuffer(cmd);
}

void dye_gpu_advect(struct dye_gpu *const d, const float dt)
{
    const float step[4] = { dt, (float)d->scale, (float)(d->frame++ % 64) };

    SDL_SetRenderTarget(d->ren, d->next);
    SDL_SetGPURenderStateFragmentUniforms(d->state, 0, step, sizeof step);
    SDL_SetGPURenderState(d->ren, d->state);
    SDL_RenderTexture(d->ren, d->now, NULL, NULL);
    SDL_SetGPURenderState(d->ren, NULL);
    SDL_SetRenderTarget(d->ren, NULL);

    SDL_Texture *const t = d->now; d->now = d->next; d->next = t;
}

void dye_gpu_draw(const struct dye_gpu *const d)
{
    SDL_SetGPURenderState(d->ren, d->show_state);
    SDL_RenderTexture(d->ren, d->now, NULL, NULL);
    SDL_SetGPURenderState(d->ren, NULL);
}

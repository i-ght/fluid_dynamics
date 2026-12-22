#include "whirlpool.h"

/* SPIR-V built from whirlpool.frag by build.sh. */
static const Uint32 whirlpool_spirv[] = {
#include "whirlpool.frag.inc"
};

enum { POINTS = 20 };

/* All in inches, y down, the water surface at y = 0. */
static const float mouth_radius = 1.75f;      /* 3.5 across at the surface */
static const float needle_radius = 0.5f;
static const float turn_seconds = 1.1f;       /* once round, clockwise */

bool whirlpool_init(struct whirlpool *const w, SDL_Renderer *const ren)
{
    *w = (struct whirlpool){ .ren = ren };
    SDL_GPUDevice *const device = SDL_GetGPURendererDevice(ren);
    if (!device)
        return false;

    w->shader = SDL_CreateGPUShader(device, &(SDL_GPUShaderCreateInfo){
        .code = (const Uint8 *)whirlpool_spirv,
        .code_size = sizeof whirlpool_spirv,
        .entrypoint = "main",
        .format = SDL_GPU_SHADERFORMAT_SPIRV,
        .stage = SDL_GPU_SHADERSTAGE_FRAGMENT,
        .num_samplers = 1,
        .num_uniform_buffers = 1,
    });
    if (w->shader) {
        w->state = SDL_CreateGPURenderState(ren,
            &(SDL_GPURenderStateCreateInfo){ .fragment_shader = w->shader });
    }
    w->quad = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                                SDL_TEXTUREACCESS_STATIC, 1, 1);
    if (!w->state || !w->quad) {
        whirlpool_quit(w);
        return false;
    }
    return true;
}

void whirlpool_quit(struct whirlpool *const w)
{
    if (w->ren) {
        SDL_DestroyTexture(w->quad);
        if (w->state)
            SDL_DestroyGPURenderState(w->state);
        if (w->shader)
            SDL_ReleaseGPUShader(SDL_GetGPURendererDevice(w->ren), w->shader);
    }
    *w = (struct whirlpool){ 0 };
}

/* The middle of the air core, `t` from the surface (0) to deep in the pipe (1):
 * straight down at first, bending into the pipe's mouth, then along the pipe.
 * The mouth and slope are also in whirlpool.frag. */
static void core_at(const float t, float p[3])
{
    const float mouth[2] = { 0.8f, 7.5f }, slope[2] = { 0.94f, 0.342f };

    if (t < 0.55f) {
        const float u = t / 0.55f, v = 1 - u;
        const float control[2] = { mouth[0] - 5.0f * slope[0],
                                   mouth[1] - 5.0f * slope[1] };
        /* A curve from straight above, arriving in line with the pipe. */
        p[0] = 2 * v * u * SDL_max(control[0], 0.0f) + u * u * mouth[0];
        p[1] = 2 * v * u * control[1] + u * u * mouth[1];
    } else {
        const float along = (t - 0.55f) / 0.45f * 14.0f;
        p[0] = mouth[0] + along * slope[0];
        p[1] = mouth[1] + along * slope[1];
    }
    p[2] = 0;
}

void whirlpool_draw(const struct whirlpool *const w, const struct camera camera,
                    const float aspect, const float time, const bool see_through)
{
    const float cy = SDL_cosf(camera.yaw), sy = SDL_sinf(camera.yaw);
    const float cp = SDL_cosf(camera.pitch), sp = SDL_sinf(camera.pitch);
    const float zoom = 0.45f;
    const float distance = 0.17f * camera.distance;

    const float forward[3] = { sy * cp, sp, cy * cp };
    const float right[3] = { cy, 0, -sy };
    const float up[3] = { sy * sp, -cp, cy * sp };
    const float target[3] = { 1.5f, 3.5f, 0 };
    const float omega = 2 * SDL_PI_F / turn_seconds;

    float u[20 + 4 * POINTS] = { 0 };
    for (int a = 0; a < 3; a++) {
        u[a] = target[a] - forward[a] * distance;
        u[4 + a] = forward[a];
        u[8 + a] = right[a] * zoom * aspect;
        u[12 + a] = up[a] * zoom;
    }
    u[16] = time;
    u[17] = see_through;
    u[18] = omega;

    for (int k = 0; k < POINTS; k++) {
        const float t = (float)k / (POINTS - 1);
        float *const p = &u[20 + 4 * k];
        core_at(t, p);

        /* The core writhes, more the further from the surface. */
        const float sway = 0.12f * SDL_min(3 * t, 1.0f);
        p[0] += sway * SDL_cosf(9 * t + omega * time);
        p[2] += sway * SDL_sinf(9 * t + omega * time);

        /* Wide at the surface, soon a narrow needle, thinning to the end. */
        p[3] = needle_radius * (1 - 0.5f * t) +
               (mouth_radius - needle_radius) * SDL_expf(-t * 7.0f) +
               0.025f * SDL_sinf(23 * t - 2 * omega * time);
    }

    SDL_SetGPURenderStateFragmentUniforms(w->state, 0, u, sizeof u);
    SDL_SetGPURenderState(w->ren, w->state);
    SDL_RenderTexture(w->ren, w->quad, NULL, NULL);
    SDL_SetGPURenderState(w->ren, NULL);
}

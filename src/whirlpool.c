#include "whirlpool.h"

/* SPIR-V built from whirlpool.frag by build.sh. */
static const Uint32 whirlpool_spirv[] = {
#include "whirlpool.frag.inc"
};

enum { POINTS = 20, CHUNKS = 7, LEAVES = 5 };

/* All in inches, y down, the water surface at y = 0. */
static const float mouth_radius = 1.75f;      /* 3.5 across at the surface */
static const float needle_radius = 0.5f;
static const float turn_seconds = 1.1f;       /* once round, clockwise */
static const float ice_seconds = 14.0f;       /* from arriving to swallowed */
static const float ride_seconds = 24.0f;      /* a ride, before it repeats */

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

/* The radius of the air core `t` of the way down it: wide at the surface, soon
 * a narrow needle, thinning to the end. */
static float core_radius(const float t)
{
    return needle_radius * (1 - 0.5f * t) +
           (mouth_radius - needle_radius) * SDL_expf(-t * 7.0f);
}

/* Broken plate of ice `k`: where it is, how big, and how it is turned. It drifts in,
 * circles, spirals to the funnel and is pulled down the core into the pipe; then
 * it comes round again. The plates take turns. */
static void ice_at(const float time, const int k, float place[4], float turn[4])
{
    const float age = SDL_fmodf(time + k * ice_seconds / CHUNKS, ice_seconds);
    const float angle = 2.4f * k - 2 * SDL_PI_F / turn_seconds * time *
                        (0.8f + 0.05f * (k % 4));            /* clockwise */
    const float out[3] = { SDL_cosf(angle), 0, SDL_sinf(angle) };

    const float arrive = SDL_min(age / 3.0f, 1.0f);
    const float inward = SDL_clamp((age - 6.0f) / 4.0f, 0.0f, 1.0f);
    const float down = SDL_clamp((age - 10.0f) / 3.5f, 0.0f, 1.0f);
    const float orbit = 2.8f + 0.7f * (k % 3);
    const float radius = (orbit + 5.0f * (1 - arrive) * (1 - arrive)) *
                         (1 - inward * inward) + 0.4f * inward * inward;
    const float size = (1.1f + 0.22f * ((3 * k) % 5)) * arrive;

    float core[3];
    core_at(down * down, core);
    /* Swallowed, it winds down the outside of the air core. */
    for (int a = 0; a < 3; a++) {
        place[a] = core[a] + out[a] * (radius * (1 - down) +
                   (core_radius(down * down) + 0.35f) * down);
    }
    place[1] += -0.1f + 1.2f * inward * inward * (1 - down);
    place[3] = size * (1 - 0.65f * down);         /* broken up in the pipe */

    turn[0] = angle + 1.7f * k;                   /* yaw */
    /* Flat while afloat; tipping into the funnel; tumbling in the pipe. */
    turn[1] = 0.08f * SDL_sinf(1.3f * time + k) + 0.6f * inward + down * 5.0f;
    turn[2] = 0.06f * SDL_cosf(1.1f * time + 2 * k) + 0.4f * inward +
              down * 3.0f;
    turn[3] = 0;
}

/* The eye of someone riding: afloat and circling, then spiralling in, then
 * sliding down beside the air core into the pipe. */
static void ride_at(const float ride, float eye[3], float forward[3])
{
    const float age = SDL_fmodf(ride, ride_seconds);
    const float inward = SDL_clamp((age - 7.0f) / 5.0f, 0.0f, 1.0f);
    const float down = SDL_clamp((age - 12.0f) / 11.0f, 0.0f, 1.0f);
    /* Gentler than the water itself, which would be sickening to watch. */
    const float angle = -0.3f * 2 * SDL_PI_F / turn_seconds * age;
    const float out[3] = { SDL_cosf(angle), 0, SDL_sinf(angle) };
    const float round[3] = { out[2], 0, -out[0] };           /* clockwise */

    float core[3], ahead[3];
    core_at(down, core);
    core_at(SDL_min(down + 0.12f, 1.2f), ahead);

    const float beside = core_radius(down) + 0.8f - 0.35f * down;
    const float radius = 6.0f + (beside - 6.0f) * inward * (2 - inward);
    for (int a = 0; a < 3; a++)
        eye[a] = core[a] + out[a] * radius;
    eye[1] += -1.7f + 2.3f * inward * inward;

    /* Afloat: along the way round, and down into the funnel. Sinking: on
     * down the core, keeping it in view to one side. */
    const float afloat[3] = { round[0] - 0.9f * out[0], 0.55f + 0.2f * inward,
                              round[2] - 0.9f * out[2] };
    float length = 0;
    for (int a = 0; a < 3; a++) {
        const float sinking = ahead[a] - eye[a] + 0.8f * round[a] * (1 - down);
        forward[a] = afloat[a] + (sinking * 0.45f - afloat[a]) *
                     SDL_min(down * 5.0f, 1.0f);
        length += forward[a] * forward[a];
    }
    length = SDL_sqrtf(length);
    for (int a = 0; a < 3; a++)
        forward[a] /= length;
}

void whirlpool_draw(const struct whirlpool *const w, const struct camera camera,
                    const float aspect, const float time, const bool see_through,
                    const float ride)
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

    enum { ICE = 20, LEAF = ICE + 8 * CHUNKS, CORE = LEAF + 8 * LEAVES };
    float u[CORE + 4 * POINTS] = { 0 };
    for (int a = 0; a < 3; a++) {
        u[a] = target[a] - forward[a] * distance;
        u[4 + a] = forward[a];
        u[8 + a] = right[a] * zoom * aspect;
        u[12 + a] = up[a] * zoom;
    }
    /* Stay above the bed, which slopes (as in whirlpool.frag). */
    u[1] = SDL_min(u[1], 11.0f + 0.36f * (u[0] - 0.8f) - 1.0f);
    if (ride >= 0) {
        float eye[3], ahead[3];
        ride_at(ride, eye, ahead);
        const float flat = SDL_sqrtf(ahead[0] * ahead[0] + ahead[2] * ahead[2]);
        const float side[3] = { ahead[2] / flat, 0, -ahead[0] / flat };
        const float over[3] = { side[1] * ahead[2] - side[2] * ahead[1],
                                side[2] * ahead[0] - side[0] * ahead[2],
                                side[0] * ahead[1] - side[1] * ahead[0] };
        const float wide = 0.75f;
        for (int a = 0; a < 3; a++) {
            u[a] = eye[a];
            u[4 + a] = ahead[a];
            u[8 + a] = side[a] * wide * aspect;
            u[12 + a] = over[a] * wide;
        }
    }
    u[16] = time;
    u[17] = see_through && ride < 0;        /* from inside, the pipe is solid */
    u[18] = omega;

    for (int k = 0; k < CHUNKS; k++)
        ice_at(time, k, &u[ICE + 4 * k], &u[ICE + 4 * CHUNKS + 4 * k]);
    /* Leaves go the same way, out of step with the ice. */
    for (int k = 0; k < LEAVES; k++)
        ice_at(time + 0.9f, k, &u[LEAF + 4 * k], &u[LEAF + 4 * LEAVES + 4 * k]);

    for (int k = 0; k < POINTS; k++) {
        const float t = (float)k / (POINTS - 1);
        float *const p = &u[CORE + 4 * k];
        core_at(t, p);

        /* The core writhes, more the further from the surface. */
        const float sway = 0.12f * SDL_min(3 * t, 1.0f);
        p[0] += sway * SDL_cosf(9 * t + omega * time);
        p[2] += sway * SDL_sinf(9 * t + omega * time);

        p[3] = core_radius(t) + 0.025f * SDL_sinf(23 * t - 2 * omega * time);
    }

    SDL_SetGPURenderStateFragmentUniforms(w->state, 0, u, sizeof u);
    SDL_SetGPURenderState(w->ren, w->state);
    SDL_RenderTexture(w->ren, w->quad, NULL, NULL);
    SDL_SetGPURenderState(w->ren, NULL);
}

/*
 * Mel-spectrogram front-end for the MAX78000 - see mel_frontend.h.
 *
 * FFT: CMSIS-DSP arm_rfft_fast_f32 (1024-point real input = 512-point radix-8
 * complex core + split step). On the device this comes from the MSDK's prebuilt
 * libarm_cortexM4lf_math.a (LIB_CMSIS_DSP=1 in project.mk); the host test
 * compiles the same v1.16.2 sources (tools/CMSIS-DSP) so the numerics match.
 *
 * pow(): the reference computes pow(acc*acc, MAG_EXP). newlib's powf costs
 * ~500 cycles per call (96 per frame). fast_mag_pow() evaluates
 * |acc|^(2*MAG_EXP) = 2^(2*MAG_EXP*log2|acc|) with short polynomials
 * (~1e-7 relative error, i.e. well inside the int8 rounding step).
 */
#pragma GCC optimize("O3")

#include <math.h>
#include <string.h>

/* mxc_device.h (-> max78000.h) must be visible before arm_math.h: with
 * ARM_MATH_CM4 defined, arm_math.h includes CMSIS's generic core_cm4.h
 * directly (not Maxim's device header), which checks __FPU_PRESENT -
 * normally supplied by max78000.h - and warns under -Werror if it isn't
 * already defined. Without this include, the build is correct (this
 * device does have an FPU and -mfloat-abi=softfp -mfpu=fpv4-sp-d16 are
 * already passed) but the compiler can't see that from arm_math.h's own
 * include chain alone. Also suppress -Wcast-align strictly around this
 * one include: arm_math.h's __SIMD32_CONST macro (used by arm_pid_q15(),
 * a function this file never calls) is a long-standing CMSIS-DSP wart
 * that trips -Wcast-align merely by being declared in the header, not by
 * anything this file does - scoped tightly so it doesn't mask a real
 * cast-align issue in this file's own code. */
#include "mxc_device.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-align"
#include "arm_common_tables.h"
#include "arm_math.h"
#pragma GCC diagnostic pop

#include "mel_frontend.h"

/* ------------------------------------------------------------------ */
/* FFT                                                                */
/* ------------------------------------------------------------------ */

/* Relocates this scratch to SRAM1 instead of SRAM0 (see .detect_scratch
 * in build/max78000_arm.ld) - SRAM0 (.data+.bss) didn't have room left
 * for it; SRAM1 had ~28 KB sitting unused next to a 4 KB stack. Purely a
 * placement change - these buffers' sizes and lifetimes are unchanged. */
#define DETECT_SCRATCH __attribute__((section(".detect_scratch")))

static arm_rfft_fast_instance_f32 s_rfft DETECT_SCRATCH;

static float
    fft_in[FFT_N] DETECT_SCRATCH; /* windowed frame (scratch for the FFT) */
static float fft_out[FFT_N] DETECT_SCRATCH; /* [Re0, ReN/2, Re1, Im1, Re2, Im2,
                                               ...] CMSIS layout */

#if FFT_N != 1024
#error                                                                         \
    "mel_frontend_init()'s hand-rolled FFT setup below is hardcoded for a 1024-point real FFT - see its comment."
#endif

void mel_frontend_init(void)
{
    /* Equivalent to arm_rfft_fast_init_f32(&s_rfft, 1024), but without
     * calling that function. Confirmed by disassembling the prebuilt
     * libarm_cortexM4lf_math.a's arm_rfft_fast_init_f32.o: for fftLen=1024
     * it sets Sint = {512, twiddleCoef_512, armBitRevIndexTable512, 448},
     * fftLenRFFT = 1024, pTwiddleRFFT = twiddleCoef_rfft_1024.
     *
     * Why not just call arm_rfft_fast_init_f32() directly: its compiled
     * object has one function body handling every FFT size CMSIS-DSP
     * supports (16 through 4096), so linking it pulls in a compile-time
     * reference to EVERY size's twiddle/bit-reversal table from
     * arm_common_tables.o, regardless of which branch runs at runtime -
     * confirmed via the archive's relocation records. Measured cost:
     * 216,859 of the 221,676 bytes CMSIS-DSP contributed to the app image
     * were twiddle tables for sizes/precisions (q15/q31, every size other
     * than 512/1024) this code never uses.
     *
     * Also deliberately NOT using CMSIS's own arm_cfft_sR_f32_len512
     * (declared in arm_const_structs.h) as a shortcut for Sint: that
     * header *defines* (not just declares) one const struct per size,
     * each pulling in its own full-size twiddle table - including it
     * reintroduced the exact same problem one level up, inside this
     * object file instead of the library archive (confirmed empirically:
     * arm_common_tables.o came back at its full 216,859 bytes after
     * trying that). Building Sint from arm_common_tables.h's plain
     * extern declarations only (no header-defined structs) is what
     * actually lets --gc-sections discard the other sizes, since
     * arm_common_tables.o already has one section per table (confirmed
     * via readelf). This is a linking fix, not a numerical one; the
     * assigned values are byte-identical to what the generic call would
     * have produced. */
    s_rfft.Sint.fftLen = 512;
    s_rfft.Sint.pTwiddle =
        twiddleCoef_512; /* const float32_t*, matches field type */
    s_rfft.Sint.pBitRevTable =
        armBitRevIndexTable512; /* const uint16_t*, matches field type */
    s_rfft.Sint.bitRevLength = ARMBITREVINDEXTABLE_512_TABLE_LENGTH;
    s_rfft.fftLenRFFT        = 1024;
    /* pTwiddleRFFT is declared non-const (float32_t *, not const float32_t *)
     * in this SDK's arm_rfft_fast_instance_f32 - arm_rfft_fast_f32() only
     * ever reads through it, so discarding const here is safe. */
    s_rfft.pTwiddleRFFT      = (float32_t *)twiddleCoef_rfft_1024;
}

/* ------------------------------------------------------------------ */
/* Fast |x|^(2*MAG_EXP)                                               */
/* ------------------------------------------------------------------ */

typedef union
{
    float    f;
    uint32_t u;
    int32_t  i;
} f32_bits;

/* log2(x) for normal positive x: exponent + 2*atanh((m-1)/(m+1))/ln2, m in
 * [sqrt(.5), sqrt(2)). */
static inline float fast_log2f(float x)
{
    f32_bits b;
    b.f       = x;
    int32_t e = (int32_t)((b.u >> 23) & 0xffu) - 127;
    b.u       = (b.u & 0x007fffffu) | 0x3f800000u; /* m in [1, 2) */
    float m   = b.f;
    if (m > 1.41421356f)
    {
        m *= 0.5f;
        e += 1;
    }
    float s  = (m - 1.0f) / (m + 1.0f);
    float s2 = s * s;
    float l =
        s *
        (2.0f + s2 * (0.6666666667f +
                      s2 * (0.4f + s2 * (0.2857142857f + s2 * 0.2222222222f))));
    return (float)e + l * 1.44269504089f; /* ln(m) / ln(2) */
}

/* 2^y for |y| < 126 (cephes exp2f polynomial on [-0.5, 0.5], ~1e-7 rel.). */
static inline float fast_exp2f(float y)
{
    float n = (float)(int32_t)(y + (y >= 0.0f ? 0.5f : -0.5f));
    float f = y - n;
    float p = 1.535336188319500E-4f;
    p       = p * f + 1.339887440266574E-3f;
    p       = p * f + 9.618437357674640E-3f;
    p       = p * f + 5.550332471162809E-2f;
    p       = p * f + 2.402264791363012E-1f;
    p       = p * f + 6.931472028550421E-1f;
    p       = p * f + 1.0f;
    f32_bits b;
    b.i = ((int32_t)n + 127) << 23;
    return p * b.f;
}

/* pow(acc*acc, MAG_EXP). Below |acc| = 1e-6 the result quantises to -128 anyway
 * (needs |acc| >= ~1.7e-5 for round(v*64) >= 1), so return 0 there. */
static inline float fast_mag_pow(float acc)
{
    float a = fabsf(acc);
    if (a < 1e-6f)
        return 0.0f;
    return fast_exp2f((2.0f * MAG_EXP) * fast_log2f(a));
}

/* ------------------------------------------------------------------ */
/* One frame -> 96 mel values                                          */
/* ------------------------------------------------------------------ */

void mel_frontend_norm(int16_t pcm_min,
                       int16_t pcm_max,
                       float * norm_scale,
                       float * norm_offset)
{
    const float fmin = (float)pcm_min / 32768.0f;
    const float frange =
        (float)((int32_t)pcm_max - (int32_t)pcm_min) / 32768.0f;
    *norm_scale  = 2.0f / (frange + 1e-6f);
    *norm_offset = -fmin * *norm_scale - 1.0f;
}

void mel_frontend_frame(const int16_t frame[FFT_N],
                        float         norm_scale,
                        float         norm_offset,
                        float         mel_out[N_MELS])
{
    const float inv = 1.0f / 32768.0f;

    const float k   = inv * norm_scale;

    for (int n = 0; n < FFT_N; n++)
    {
        float x = (float)frame[n] * k + norm_offset; /* BirdNET min/max norm */
        fft_in[n] = x * hann_window[n];
    }
    arm_rfft_fast_f32(&s_rfft, fft_in, fft_out, 0);

    /* Real part of the spectrum -> mel -> square -> pow(MAG_EXP). Row 0 =
     * highest mel. CMSIS packs Re[k] at fft_out[2k] for 1 <= k < N/2; the mel
     * bank only uses bins 11..320, so the DC/Nyquist slots [0], [1] are never
     * touched. */
    for (int m = 0; m < N_MELS; m++)
    {
        const float *w   = &mel_weights[mel_offset[m]];
        const float *re  = &fft_out[2 * mel_start[m]];
        float        acc = 0.0f;
        for (int i = 0; i < mel_len[m]; i++)
            acc += re[2 * i] * w[i];
        mel_out[N_MELS - 1 - m] = fast_mag_pow(acc);
    }
}

/* ------------------------------------------------------------------ */
/* Full clip -> packed int8 CNN input                                  */
/* ------------------------------------------------------------------ */

static inline uint32_t quantize_spec(float v)
{
    /* q = clip(round(v * 64) - 128, -128, 127); round-half-even like numpy */
    long q = lrintf(v * SPEC_Q_SCALE) + SPEC_Q_OFFSET;
    if (q < -128)
        q = -128;
    if (q > 127)
        q = 127;
    return (uint32_t)(q & 0xff);
}

void mel_frontend_compute(const pcm_source_t *src,
                          int16_t             pcm_min,
                          int16_t             pcm_max,
                          uint32_t *          dst[CNN_IN_GROUPS])
{
    static int16_t frame[FFT_N] DETECT_SCRATCH;
    static float   mel[N_MELS] DETECT_SCRATCH;
    float          norm_scale, norm_offset;

    mel_frontend_norm(pcm_min, pcm_max, &norm_scale, &norm_offset);

    /* --- zero the packed output (padding frames become int8 -128 = 0x80 below)
     * --- */
    for (int g = 0; g < CNN_IN_GROUPS; g++)
        memset(dst[g], 0, CNN_IN_PIXELS * sizeof(uint32_t));

    /* --- frames --- */
    for (int t = 0; t < N_FRAMES_PADDED; t++)
    {
        const int w     = t / TIME_FOLD; /* CNN column           */
        const int c     = t % TIME_FOLD; /* folded channel 0..7  */
        const int g     = c / 4;
        const int shift = 8 * (c % 4);
        uint32_t *col   = dst[g] + w;

        if (t < N_FRAMES)
        {
            src->read(src->ctx, (uint32_t)t * HOP_LENGTH, frame, FFT_N);
            mel_frontend_frame(frame, norm_scale, norm_offset, mel);
            for (int h = 0; h < N_MELS; h++)
                col[h * CNN_IN_W] |= quantize_spec(mel[h]) << shift;
        }
        else
        {
            for (int h = 0; h < N_MELS; h++)
                col[h * CNN_IN_W] |= 0x80u
                                     << shift; /* zero spectrogram -> -128 */
        }
    }
}

/* ------------------------------------------------------------------ */
/* Chunked variant for cooperative schedulers (added for WildSonic_Firmware  */
/* integration; not part of the original ai8xize-adjacent reference code). */
/*                                                                      */
/* mel_frontend_compute() above costs ~704ms measured on real MAX78000      */
/* hardware (see doc/AI_DETECTION_INTEGRATION_DESIGN.md ss2.3) - far too   */
/* long for one call on a cooperative scheduler shared with real-time audio */
/* capture. These two functions split the same loop body (lines above) into */
/* N_FRAMES_PADDED independent steps, one per call, so a caller (DetectTask)  */
/* can run one step per scheduler pass. Running all steps 0..N_FRAMES_PADDED-1
 */
/* in order produces bit-identical output to mel_frontend_compute().         */
/* ------------------------------------------------------------------ */

void mel_frontend_step_begin(uint32_t *dst[CNN_IN_GROUPS])
{
    for (int g = 0; g < CNN_IN_GROUPS; g++)
        memset(dst[g], 0, CNN_IN_PIXELS * sizeof(uint32_t));
}

void mel_frontend_step(const pcm_source_t *src,
                       int16_t             pcm_min,
                       int16_t             pcm_max,
                       int                 t,
                       uint32_t *          dst[CNN_IN_GROUPS])
{
    static int16_t frame[FFT_N] DETECT_SCRATCH;
    static float   mel[N_MELS] DETECT_SCRATCH;
    float          norm_scale, norm_offset;

    /* Cheap (a couple of float divides) - recomputed per step rather than
     * threaded through as extra state, since it is negligible next to one
     * FFT frame's cost. */
    mel_frontend_norm(pcm_min, pcm_max, &norm_scale, &norm_offset);

    const int w     = t / TIME_FOLD;
    const int c     = t % TIME_FOLD;
    const int g     = c / 4;
    const int shift = 8 * (c % 4);
    uint32_t *col   = dst[g] + w;

    if (t < N_FRAMES)
    {
        src->read(src->ctx, (uint32_t)t * HOP_LENGTH, frame, FFT_N);
        mel_frontend_frame(frame, norm_scale, norm_offset, mel);
        for (int h = 0; h < N_MELS; h++)
            col[h * CNN_IN_W] |= quantize_spec(mel[h]) << shift;
    }
    else
    {
        for (int h = 0; h < N_MELS; h++)
            col[h * CNN_IN_W] |= 0x80u << shift; /* zero spectrogram -> -128 */
    }
}

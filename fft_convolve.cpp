#include "fft_convolve.h"
#include <fftw3.h>
#include <cstring>

// Round up to next power of 2 — FFTW handles any size but powers of 2 are fastest
static std::size_t nextPow2(std::size_t n) {
    std::size_t p = 1;
    while (p < n) p <<= 1;
    return p;
}

std::vector<float> fftConvolve(const std::vector<float>& input,
                               const std::vector<float>& impulse) {
    const std::size_t N = input.size();
    const std::size_t M = impulse.size();
    const std::size_t outLen = N + M - 1;

    // FFT size: round up to next power of 2 for speed
    const std::size_t fftSize = nextPow2(outLen);
    const std::size_t complexSize = fftSize / 2 + 1;

    // Allocate buffers — fftwf_malloc ensures proper SIMD alignment
    float* inputPadded   = static_cast<float*>(fftwf_malloc(sizeof(float) * fftSize));
    float* impulsePadded = static_cast<float*>(fftwf_malloc(sizeof(float) * fftSize));
    float* outputBuf     = static_cast<float*>(fftwf_malloc(sizeof(float) * fftSize));
    fftwf_complex* inputFreq   = static_cast<fftwf_complex*>(fftwf_malloc(sizeof(fftwf_complex) * complexSize));
    fftwf_complex* impulseFreq = static_cast<fftwf_complex*>(fftwf_malloc(sizeof(fftwf_complex) * complexSize));
    fftwf_complex* outputFreq  = static_cast<fftwf_complex*>(fftwf_malloc(sizeof(fftwf_complex) * complexSize));

    // Zero-pad both signals to fftSize
    std::memset(inputPadded, 0, sizeof(float) * fftSize);
    std::memset(impulsePadded, 0, sizeof(float) * fftSize);
    std::memcpy(inputPadded, input.data(), sizeof(float) * N);
    std::memcpy(impulsePadded, impulse.data(), sizeof(float) * M);

    // Create plans (FFTW_ESTIMATE picks a reasonable plan quickly;
    // FFTW_MEASURE would benchmark and pick the fastest, but takes longer)
    fftwf_plan planFwdInput   = fftwf_plan_dft_r2c_1d(fftSize, inputPadded,   inputFreq,   FFTW_ESTIMATE);
    fftwf_plan planFwdImpulse = fftwf_plan_dft_r2c_1d(fftSize, impulsePadded, impulseFreq, FFTW_ESTIMATE);
    fftwf_plan planInverse    = fftwf_plan_dft_c2r_1d(fftSize, outputFreq,    outputBuf,   FFTW_ESTIMATE);

    // Forward FFTs
    fftwf_execute(planFwdInput);
    fftwf_execute(planFwdImpulse);

    // Point-wise complex multiplication: outputFreq[k] = inputFreq[k] * impulseFreq[k]
    // For complex numbers (a + bi) * (c + di) = (ac - bd) + (ad + bc)i
    for (std::size_t k = 0; k < complexSize; k++) {
        float a = inputFreq[k][0];
        float b = inputFreq[k][1];
        float c = impulseFreq[k][0];
        float d = impulseFreq[k][1];
        outputFreq[k][0] = a * c - b * d;
        outputFreq[k][1] = a * d + b * c;
    }

    // Inverse FFT — gives unnormalized result, must divide by fftSize
    fftwf_execute(planInverse);

    // Copy result, normalizing by fftSize
    std::vector<float> result(outLen);
    const float norm = 1.0f / static_cast<float>(fftSize);
    for (std::size_t i = 0; i < outLen; i++) {
        result[i] = outputBuf[i] * norm;
    }

    // Clean up
    fftwf_destroy_plan(planFwdInput);
    fftwf_destroy_plan(planFwdImpulse);
    fftwf_destroy_plan(planInverse);
    fftwf_free(inputPadded);
    fftwf_free(impulsePadded);
    fftwf_free(outputBuf);
    fftwf_free(inputFreq);
    fftwf_free(impulseFreq);
    fftwf_free(outputFreq);

    return result;
}
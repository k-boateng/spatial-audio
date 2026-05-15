#include "streaming_convolver.h"
#include <cstring>
#include <stdexcept>
#include <algorithm>

static std::size_t nextPow2(std::size_t n) {
    std::size_t p = 1;
    while (p < n) p <<= 1;
    return p;
}

StreamingConvolver::StreamingConvolver(std::size_t bs, std::size_t impulseLen) {
    if (impulseLen == 0) throw std::runtime_error("impulseLen must be > 0");

    blockSize = bs;
    fftSize = nextPow2(blockSize + impulseLen - 1);
    complexSize = fftSize / 2 + 1;
    tailSize = fftSize - blockSize;
    normFactor = 1.0f / static_cast<float>(fftSize);

    inputBuf    = static_cast<float*>(fftwf_malloc(sizeof(float) * fftSize));
    outputBuf   = static_cast<float*>(fftwf_malloc(sizeof(float) * fftSize));
    inputFreq   = static_cast<fftwf_complex*>(fftwf_malloc(sizeof(fftwf_complex) * complexSize));
    outputFreq  = static_cast<fftwf_complex*>(fftwf_malloc(sizeof(fftwf_complex) * complexSize));
    impulseFreq = static_cast<fftwf_complex*>(fftwf_malloc(sizeof(fftwf_complex) * complexSize));

    planForward = fftwf_plan_dft_r2c_1d(fftSize, inputBuf, inputFreq, FFTW_MEASURE);
    planInverse = fftwf_plan_dft_c2r_1d(fftSize, outputFreq, outputBuf, FFTW_MEASURE);

    // Initialize impulseFreq to zero so first process() before setImpulseFreq()
    // produces silence rather than garbage
    std::memset(impulseFreq, 0, sizeof(fftwf_complex) * complexSize);

    carryover.assign(tailSize, 0.0f);
}

StreamingConvolver::~StreamingConvolver() {
    fftwf_destroy_plan(planForward);
    fftwf_destroy_plan(planInverse);
    fftwf_free(inputBuf);
    fftwf_free(outputBuf);
    fftwf_free(inputFreq);
    fftwf_free(outputFreq);
    fftwf_free(impulseFreq);

    if (impulsePlan)       fftwf_destroy_plan(impulsePlan);
    if (impulsePadScratch) fftwf_free(impulsePadScratch);
}

void StreamingConvolver::setImpulseFreq(const fftwf_complex* newFreq) {
    std::memcpy(impulseFreq, newFreq, sizeof(fftwf_complex) * complexSize);
}

void StreamingConvolver::fftImpulse(const std::vector<float>& timeImpulse,
                                    fftwf_complex* outFreqBuf) const {
    // Lazy-init the scratch buffer and plan on first use
    if (!impulsePadScratch) {
        impulsePadScratch = static_cast<float*>(fftwf_malloc(sizeof(float) * fftSize));
        impulsePlan = fftwf_plan_dft_r2c_1d(fftSize, impulsePadScratch, outFreqBuf, FFTW_ESTIMATE);
    }
    // FFTW plan binds to specific buffer addresses. To target an arbitrary
    // output buffer, we use the "new-array execute" API.
    std::memset(impulsePadScratch, 0, sizeof(float) * fftSize);
    std::memcpy(impulsePadScratch, timeImpulse.data(),
                sizeof(float) * std::min(timeImpulse.size(), fftSize));
    fftwf_execute_dft_r2c(impulsePlan, impulsePadScratch, outFreqBuf);
}

void StreamingConvolver::reset() {
    std::fill(carryover.begin(), carryover.end(), 0.0f);
}

void StreamingConvolver::process(const float* input, float* output) {
    // Zero-pad input
    std::memcpy(inputBuf, input, sizeof(float) * blockSize);
    std::memset(inputBuf + blockSize, 0, sizeof(float) * (fftSize - blockSize));

    fftwf_execute(planForward);

    // Complex multiply
    for (std::size_t k = 0; k < complexSize; k++) {
        float a = inputFreq[k][0];
        float b = inputFreq[k][1];
        float c = impulseFreq[k][0];
        float d = impulseFreq[k][1];
        outputFreq[k][0] = a * c - b * d;
        outputFreq[k][1] = a * d + b * c;
    }

    fftwf_execute(planInverse);

    // Write blockSize samples, adding in carryover from previous block
    for (std::size_t i = 0; i < blockSize; i++) {
        float val = outputBuf[i] * normFactor;
        if (i < tailSize) val += carryover[i];
        output[i] = val;
    }

    // Save the new carryover
    for (std::size_t i = 0; i < tailSize; i++) {
        carryover[i] = outputBuf[blockSize + i] * normFactor;
    }
}
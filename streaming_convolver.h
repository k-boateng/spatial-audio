#pragma once
#include <vector>
#include <cstddef>
#include <fftw3.h>

// Streaming overlap-add FFT convolver.
// Consumes pre-FFT'd impulse responses (frequency-domain) rather than
// time-domain. This enables the impulse to be changed cheaply per block
// without FFTing it inside the audio callback.
class StreamingConvolver {
public:
    // blockSize: input/output block length per process() call.
    // impulseLen: length of the time-domain impulse this convolver expects.
    StreamingConvolver(std::size_t blockSize, std::size_t impulseLen);
    ~StreamingConvolver();

    StreamingConvolver(const StreamingConvolver&) = delete;
    StreamingConvolver& operator=(const StreamingConvolver&) = delete;

    // FFT parameters (caller may need these to allocate freq-domain buffers)
    std::size_t getFFTSize()     const { return fftSize; }
    std::size_t getComplexSize() const { return complexSize; }

    // Set the impulse response in frequency domain.
    // Caller must provide complexSize fftwf_complex values.
    // This is a cheap memcpy — no FFT happens here.
    void setImpulseFreq(const fftwf_complex* impulseFreq);

    // Convenience helper: forward-FFT a time-domain impulse into a caller-
    // provided frequency-domain buffer. Used at load time, NOT in the
    // audio callback. The output buffer must hold complexSize complex numbers.
    void fftImpulse(const std::vector<float>& timeImpulse,
                    fftwf_complex* outFreqBuf) const;

    // Process one block. input and output both length blockSize.
    void process(const float* input, float* output);

    void reset();

private:
    std::size_t blockSize;
    std::size_t fftSize;
    std::size_t complexSize;
    std::size_t tailSize;

    fftwf_complex* impulseFreq;   // current impulse, frequency-domain
    float* inputBuf;
    fftwf_complex* inputFreq;
    fftwf_complex* outputFreq;
    float* outputBuf;
    std::vector<float> carryover;

    fftwf_plan planForward;
    fftwf_plan planInverse;

    float normFactor;

    // For fftImpulse() — a scratch padded buffer plus a one-off plan
    // are created lazily on first use. Tracked as mutable since they're
    // a cache rather than logical state.
    mutable float*       impulsePadScratch = nullptr;
    mutable fftwf_plan   impulsePlan       = nullptr;
};
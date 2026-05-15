#include "fft_convolve.h"
#include "streaming_convolver.h"
#include <cstdio>
#include <random>
#include <cmath>

int main() {
    constexpr std::size_t totalSamples = 44100;
    constexpr std::size_t blockSize    = 256;
    constexpr std::size_t impulseLen   = 128;

    std::mt19937 rng(42);
    std::uniform_real_distribution<float> dist(-0.5f, 0.5f);

    std::vector<float> input(totalSamples);
    std::vector<float> impulse(impulseLen);
    for (auto& s : input) s = dist(rng);
    for (auto& s : impulse) s = dist(rng);

    // Ground truth: batch FFT convolution
    std::vector<float> batchOutput = fftConvolve(input, impulse);

    // Streaming: process input one block at a time
    StreamingConvolver conv(blockSize, impulse);
    std::vector<float> streamOutput(totalSamples, 0.0f);

    const std::size_t numBlocks = totalSamples / blockSize;
    for (std::size_t b = 0; b < numBlocks; b++) {
        conv.process(&input[b * blockSize], &streamOutput[b * blockSize]);
    }

    // Compare: streaming output should match batch output for the first
    // numBlocks * blockSize samples
    const std::size_t compareLen = numBlocks * blockSize;
    float maxDiff = 0.0f;
    double sumSqDiff = 0.0;
    for (std::size_t i = 0; i < compareLen; i++) {
        float d = std::abs(batchOutput[i] - streamOutput[i]);
        if (d > maxDiff) maxDiff = d;
        sumSqDiff += d * d;
    }
    float rms = static_cast<float>(std::sqrt(sumSqDiff / compareLen));

    std::printf("Compared %zu samples (%zu blocks of %zu)\n", compareLen, numBlocks, blockSize);
    std::printf("Max difference: %.2e\n", maxDiff);
    std::printf("RMS difference: %.2e\n", rms);

    if (maxDiff < 1e-3f) {
        std::printf("PASS: streaming output matches batch output.\n");
        return 0;
    } else {
        std::printf("FAIL: streaming output differs from batch output.\n");
        std::printf("First 5 batch samples:    ");
        for (int i = 0; i < 5; i++) std::printf("%+.4f ", batchOutput[i]);
        std::printf("\nFirst 5 streaming samples:");
        for (int i = 0; i < 5; i++) std::printf("%+.4f ", streamOutput[i]);
        std::printf("\n");
        return 1;
    }
}
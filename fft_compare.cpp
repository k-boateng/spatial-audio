#include "convolve.h"
#include "fft_convolve.h"
#include <cstdio>
#include <random>
#include <cmath>
#include <chrono>

int main() {
    // Generate test signals
    std::mt19937 rng(42);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

    std::vector<float> input(44100);   // 1 second of "audio"
    std::vector<float> impulse(128);   // HRTF length

    for (auto& s : input) s = dist(rng);
    for (auto& s : impulse) s = dist(rng);

    // Naive convolution with timing
    auto t1 = std::chrono::steady_clock::now();
    std::vector<float> naive = convolve(input, impulse);
    auto t2 = std::chrono::steady_clock::now();

    // FFT convolution with timing
    auto t3 = std::chrono::steady_clock::now();
    std::vector<float> fft = fftConvolve(input, impulse);
    auto t4 = std::chrono::steady_clock::now();

    auto naiveMs = std::chrono::duration_cast<std::chrono::microseconds>(t2 - t1).count() / 1000.0;
    auto fftMs   = std::chrono::duration_cast<std::chrono::microseconds>(t4 - t3).count() / 1000.0;

    std::printf("Naive convolution: %.2f ms\n", naiveMs);
    std::printf("FFT convolution:   %.2f ms\n", fftMs);
    std::printf("Speedup:           %.1fx\n", naiveMs / fftMs);

    // Check correctness
    if (naive.size() != fft.size()) {
        std::printf("LENGTH MISMATCH: naive=%zu, fft=%zu\n", naive.size(), fft.size());
        return 1;
    }

    float maxDiff = 0.0f;
    double sumSqDiff = 0.0;
    for (std::size_t i = 0; i < naive.size(); i++) {
        float d = std::abs(naive[i] - fft[i]);
        if (d > maxDiff) maxDiff = d;
        sumSqDiff += d * d;
    }
    float rms = static_cast<float>(std::sqrt(sumSqDiff / naive.size()));

    std::printf("Max difference: %.2e\n", maxDiff);
    std::printf("RMS difference: %.2e\n", rms);

    if (maxDiff < 1e-3f) {
        std::printf("PASS: outputs match within floating-point tolerance.\n");
        return 0;
    } else {
        std::printf("FAIL: outputs differ significantly.\n");
        return 1;
    }
}
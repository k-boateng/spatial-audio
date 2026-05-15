#include "hrtf_loader.h"
#include <cstdio>
#include <cmath>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::printf("Usage: %s <hrtf_dir>\n", argv[0]);
        return 1;
    }

    try {
        HRTFDataset dataset;
        dataset.load(argv[1]);
        std::printf("\n");

        HRTFPair interp;
        interp.left.resize(128);
        interp.right.resize(128);

        // Test 1: Interpolating at exactly a measured point should match getNearest
        std::printf("Test 1: interpolation at measured point (0°, 30°)\n");
        const HRTFPair& exact = dataset.getNearest(0.0f, 30.0f);
        dataset.interpolate(0.0f, 30.0f, interp);
        float maxDiff = 0.0f;
        for (std::size_t i = 0; i < 128; i++) {
            maxDiff = std::max(maxDiff, std::abs(exact.left[i]  - interp.left[i]));
            maxDiff = std::max(maxDiff, std::abs(exact.right[i] - interp.right[i]));
        }
        std::printf("  Max difference vs nearest: %.2e %s\n\n",
                    maxDiff, (maxDiff < 1e-5f) ? "(PASS)" : "(FAIL)");

        // Test 2: Interpolating halfway between two measured points should be
        // the average of those two points
        std::printf("Test 2: interpolation halfway between (0°, 30°) and (0°, 35°)\n");
        const HRTFPair& p30 = dataset.getNearest(0.0f, 30.0f);
        const HRTFPair& p35 = dataset.getNearest(0.0f, 35.0f);
        dataset.interpolate(0.0f, 32.5f, interp);
        float avgDiff = 0.0f;
        for (std::size_t i = 0; i < 128; i++) {
            float expected = 0.5f * (p30.left[i] + p35.left[i]);
            avgDiff += std::abs(expected - interp.left[i]);
        }
        avgDiff /= 128.0f;
        std::printf("  Mean difference vs average of brackets: %.2e %s\n\n",
                    avgDiff, (avgDiff < 1e-5f) ? "(PASS)" : "(FAIL)");

        // Test 3: Smooth sweep — sample at 1° increments, look for discontinuities
        std::printf("Test 3: smooth sweep from 0° to 90° (no discontinuities expected)\n");
        HRTFPair prev;
        prev.left.resize(128);
        prev.right.resize(128);
        dataset.interpolate(0.0f, 0.0f, prev);
        float maxStepChange = 0.0f;
        for (int azDeg = 1; azDeg <= 90; azDeg++) {
            dataset.interpolate(0.0f, static_cast<float>(azDeg), interp);
            for (std::size_t i = 0; i < 128; i++) {
                maxStepChange = std::max(maxStepChange, std::abs(interp.left[i] - prev.left[i]));
            }
            prev.left = interp.left;
            prev.right = interp.right;
        }
        std::printf("  Largest sample change per 1° step: %.4f\n", maxStepChange);
        std::printf("  (Should be small — measured points should not cause spikes.)\n");

    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
        return 1;
    }

    return 0;
}
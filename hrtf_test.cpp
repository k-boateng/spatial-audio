#include "hrtf_loader.h"
#include <cstdio>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::printf("Usage: %s <path_to_hrtf_directory>\n", argv[0]);
        return 1;
    }

    try {
        HRTFDataset dataset;
        std::printf("Loading HRTFs from %s...\n", argv[1]);
        dataset.load(argv[1]);
        std::printf("\n");

        // Probe a few directions
        struct Probe { float elev, az; const char* desc; };
        Probe probes[] = {
            { 0.0f,   0.0f, "directly in front" },
            { 0.0f,  90.0f, "directly right" },
            { 0.0f, 180.0f, "directly behind" },
            { 0.0f, 270.0f, "directly left" },
            { 45.0f, 30.0f, "above and forward-right" },
            { -30.0f, 0.0f, "below and in front" },
            { 23.7f, 47.3f, "non-measured direction (snaps to nearest)" },
        };

        for (const auto& p : probes) {
            const HRTFPair& pair = dataset.getNearest(p.elev, p.az);
            std::printf("Direction (elev=%.1f°, az=%.1f°) — %s\n", p.elev, p.az, p.desc);
            std::printf("  Left IR length: %zu, first 5 samples:  ", pair.left.size());
            for (int i = 0; i < 5; i++) std::printf("%+.4f ", pair.left[i]);
            std::printf("\n  Right IR length: %zu, first 5 samples: ", pair.right.size());
            for (int i = 0; i < 5; i++) std::printf("%+.4f ", pair.right[i]);
            std::printf("\n\n");
        }

    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
        return 1;
    }

    return 0;
}
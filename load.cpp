#include "wav_loader.h"
#include <cstdio>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::printf("Usage: %s <path_to_wav>\n", argv[0]);
        return 1;
    }

    try {
        WavData wav = loadWav(argv[1]);

        std::printf("Loaded WAV: %s\n", argv[1]);
        std::printf("  Sample rate:    %u Hz\n", wav.sampleRate);
        std::printf("  Channels:       %u\n", wav.numChannels);
        std::printf("  Bits per sample: %u\n", wav.bitsPerSample);
        std::printf("  Sample count:   %zu\n", wav.samples.size());
        std::printf("  Duration:       %.2f seconds\n",
            static_cast<double>(wav.samples.size()) / (wav.sampleRate * wav.numChannels));

        // Print first 10 sample values as a sanity check
        std::printf("  First 10 samples: ");
        for (int i = 0; i < 10 && i < static_cast<int>(wav.samples.size()); i++) {
            std::printf("%.3f ", wav.samples[i]);
        }
        std::printf("\n");

    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
        return 1;
    }

    return 0;
}
#include "wav_loader.h"
#include "wav_writer.h"
#include "hrtf_loader.h"
#include "convolve.h"
#include <cstdio>
#include <algorithm>

int main(int argc, char** argv) {
    if (argc != 6) {
        std::printf("Usage: %s <input_mono.wav> <hrtf_dir> <elevation> <azimuth> <output_stereo.wav>\n",
                    argv[0]);
        std::printf("  elevation: -40 to 90 degrees\n");
        std::printf("  azimuth:   0 to 360 degrees (0=front, 90=right, 180=back, 270=left)\n");
        return 1;
    }

    const char* inputPath = argv[1];
    const char* hrtfDir = argv[2];
    float elevation = std::stof(argv[3]);
    float azimuth = std::stof(argv[4]);
    const char* outputPath = argv[5];

    try {
        // Load input
        std::printf("Loading input: %s\n", inputPath);
        WavData input = loadWav(inputPath);
        if (input.numChannels != 1) {
            std::fprintf(stderr, "Input must be mono, got %u channels\n", input.numChannels);
            return 1;
        }
        std::printf("  %zu samples, %u Hz\n", input.samples.size(), input.sampleRate);

        // Load HRTFs
        std::printf("Loading HRTF dataset: %s\n", hrtfDir);
        HRTFDataset dataset;
        dataset.load(hrtfDir);

        // Get HRTF for desired direction
        std::printf("Spatializing to elevation=%.1f°, azimuth=%.1f°\n", elevation, azimuth);
        const HRTFPair& pair = dataset.getNearest(elevation, azimuth);

        // Convolve mono input with each ear's IR
        std::printf("Convolving...\n");
        std::vector<float> leftOut  = convolve(input.samples, pair.left);
        std::vector<float> rightOut = convolve(input.samples, pair.right);

        // Find peak across both channels to normalize (prevent clipping)
        float peak = 0.0f;
        for (float s : leftOut)  peak = std::max(peak, std::abs(s));
        for (float s : rightOut) peak = std::max(peak, std::abs(s));
        std::printf("Peak amplitude after convolution: %.4f\n", peak);

        // Scale so peak hits 0.95 (a little headroom below clipping)
        float scale = (peak > 0.0f) ? (0.95f / peak) : 1.0f;
        std::printf("Applying normalization scale: %.4f\n", scale);

        // Interleave into stereo
        std::vector<float> stereo;
        stereo.reserve(leftOut.size() * 2);
        for (std::size_t i = 0; i < leftOut.size(); i++) {
            stereo.push_back(leftOut[i] * scale);
            stereo.push_back(rightOut[i] * scale);
        }

        // Write output
        std::printf("Writing output: %s\n", outputPath);
        writeWavStereo(outputPath, stereo, input.sampleRate);

        std::printf("Done.\n");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
        return 1;
    }

    return 0;
}
#include "wav_writer.h"
#include <fstream>
#include <stdexcept>
#include <algorithm>
#include <cmath>

static void writeUint32LE(std::ofstream& f, uint32_t v) {
    uint8_t bytes[4] = { static_cast<uint8_t>(v),
                          static_cast<uint8_t>(v >> 8),
                          static_cast<uint8_t>(v >> 16),
                          static_cast<uint8_t>(v >> 24) };
    f.write(reinterpret_cast<const char*>(bytes), 4);
}

static void writeUint16LE(std::ofstream& f, uint16_t v) {
    uint8_t bytes[2] = { static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8) };
    f.write(reinterpret_cast<const char*>(bytes), 2);
}

void writeWavStereo(const std::string& path,
                    const std::vector<float>& interleavedSamples,
                    uint32_t sampleRate) {
    std::ofstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("Cannot open output WAV: " + path);

    const uint16_t numChannels = 2;
    const uint16_t bitsPerSample = 16;
    const uint32_t byteRate = sampleRate * numChannels * (bitsPerSample / 8);
    const uint16_t blockAlign = numChannels * (bitsPerSample / 8);
    const uint32_t dataSize = static_cast<uint32_t>(interleavedSamples.size() * (bitsPerSample / 8));
    const uint32_t fileSize = 36 + dataSize;

    f.write("RIFF", 4);
    writeUint32LE(f, fileSize);
    f.write("WAVE", 4);

    f.write("fmt ", 4);
    writeUint32LE(f, 16);              // fmt chunk size
    writeUint16LE(f, 1);                // PCM
    writeUint16LE(f, numChannels);
    writeUint32LE(f, sampleRate);
    writeUint32LE(f, byteRate);
    writeUint16LE(f, blockAlign);
    writeUint16LE(f, bitsPerSample);

    f.write("data", 4);
    writeUint32LE(f, dataSize);

    // Convert floats to int16, clamping to avoid overflow
    for (float s : interleavedSamples) {
        float clamped = std::max(-1.0f, std::min(1.0f, s));
        int16_t v = static_cast<int16_t>(std::round(clamped * 32767.0f));
        writeUint16LE(f, static_cast<uint16_t>(v));
    }
}
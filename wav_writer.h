#pragma once
#include <vector>
#include <string>
#include <cstdint>

// Write a stereo float buffer (interleaved L,R,L,R,...) as a 16-bit PCM WAV.
void writeWavStereo(const std::string& path,
                    const std::vector<float>& interleavedSamples,
                    uint32_t sampleRate);
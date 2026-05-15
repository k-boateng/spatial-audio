#include "wav_loader.h"
#include <fstream>
#include <cstring>
#include <cstdio>
#include <stdexcept>

// Helper: read a fixed number of bytes into a destination, throw if EOF
static void readBytes(std::ifstream& file, void* dest, std::size_t count) {
    file.read(static_cast<char*>(dest), count);
    if (file.gcount() != static_cast<std::streamsize>(count)) {
        throw std::runtime_error("Unexpected end of file while reading WAV");
    }
}

// Helper: read a 4-byte chunk ID as a string (no null terminator in file)
static std::string readChunkID(std::ifstream& file) {
    char id[4];
    readBytes(file, id, 4);
    return std::string(id, 4);
}

// Helper: read a little-endian uint32 from the file
static uint32_t readUint32LE(std::ifstream& file) {
    uint8_t bytes[4];
    readBytes(file, bytes, 4);
    return  static_cast<uint32_t>(bytes[0])
         | (static_cast<uint32_t>(bytes[1]) << 8)
         | (static_cast<uint32_t>(bytes[2]) << 16)
         | (static_cast<uint32_t>(bytes[3]) << 24);
}

// Helper: read a little-endian uint16 from the file
static uint16_t readUint16LE(std::ifstream& file) {
    uint8_t bytes[2];
    readBytes(file, bytes, 2);
    return static_cast<uint16_t>(bytes[0]) | (static_cast<uint16_t>(bytes[1]) << 8);
}

WavData loadWav(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("Could not open WAV file: " + path);
    }

    // --- RIFF header ---
    if (readChunkID(file) != "RIFF") {
        throw std::runtime_error("Not a RIFF file");
    }
    readUint32LE(file);  // total file size minus 8; we don't actually need this
    if (readChunkID(file) != "WAVE") {
        throw std::runtime_error("Not a WAVE file");
    }

    // --- Walk through chunks until we find "fmt " and "data" ---
    WavData wav;
    bool foundFmt = false;
    bool foundData = false;

    while (file && (!foundFmt || !foundData)) {
        std::string chunkID = readChunkID(file);
        uint32_t chunkSize = readUint32LE(file);

        if (chunkID == "fmt ") {
            uint16_t audioFormat = readUint16LE(file);
            wav.numChannels      = readUint16LE(file);
            wav.sampleRate       = readUint32LE(file);
            readUint32LE(file);  // byte rate, derivable
            readUint16LE(file);  // block align, derivable
            wav.bitsPerSample    = readUint16LE(file);

            if (audioFormat != 1) {
                throw std::runtime_error("Only PCM WAV files are supported (format != 1)");
            }
            if (wav.bitsPerSample != 16) {
                throw std::runtime_error("Only 16-bit WAV files are supported");
            }

            // Skip any extra format bytes (some WAV files have them)
            uint32_t bytesRead = 16;
            if (chunkSize > bytesRead) {
                file.seekg(chunkSize - bytesRead, std::ios::cur);
            }
            foundFmt = true;
        }
        else if (chunkID == "data") {
            // Read all raw samples
            std::size_t numSamples = chunkSize / (wav.bitsPerSample / 8);
            wav.samples.reserve(numSamples);

            for (std::size_t i = 0; i < numSamples; i++) {
                int16_t raw;
                readBytes(file, &raw, 2);
                // Convert signed 16-bit int to float in range [-1.0, 1.0]
                wav.samples.push_back(static_cast<float>(raw) / 32768.0f);
            }
            foundData = true;
        }
        else {
            // Unknown chunk — skip it
            file.seekg(chunkSize, std::ios::cur);
        }

        // Chunks are word-aligned; if chunkSize is odd, skip a pad byte
        if (chunkSize % 2 == 1) {
            file.seekg(1, std::ios::cur);
        }
    }

    if (!foundFmt) throw std::runtime_error("WAV missing fmt chunk");
    if (!foundData) throw std::runtime_error("WAV missing data chunk");

    return wav;
}
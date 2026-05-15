#include "hrtf_loader.h"
#include "wav_loader.h"
#include "streaming_convolver.h"
#include <filesystem>
#include <stdexcept>
#include <algorithm>
#include <cstdio>
#include <cmath>

namespace fs = std::filesystem;

// Parse the elevation number out of a folder name like "elev-30" or "elev60".
// Returns the integer. Throws if the folder name doesn't match the pattern.
static int parseElevationFolder(const std::string& folderName) {
    if (folderName.substr(0, 4) != "elev") {
        throw std::runtime_error("Unexpected folder name: " + folderName);
    }
    return std::stoi(folderName.substr(4));
}

// Parse the azimuth from a filename like "H0e045a.wav" or "H-30e180a.wav".
// We find the 'e' marker, then the 'a' marker, and parse the integer between them.
static int parseAzimuthFromFilename(const std::string& filename) {
    std::size_t e = filename.find('e');
    std::size_t a = filename.find('a', e);
    if (e == std::string::npos || a == std::string::npos) {
        throw std::runtime_error("Cannot parse azimuth from filename: " + filename);
    }
    return std::stoi(filename.substr(e + 1, a - e - 1));
}

// De-interleave a stereo WAV (LRLRLR...) into two separate channels.
static HRTFPair deinterleave(const WavData& wav) {
    HRTFPair pair;
    std::size_t numFrames = wav.samples.size() / 2;
    pair.left.reserve(numFrames);
    pair.right.reserve(numFrames);
    for (std::size_t i = 0; i < numFrames; i++) {
        pair.left.push_back(wav.samples[i * 2]);
        pair.right.push_back(wav.samples[i * 2 + 1]);
    }
    return pair;
}

void HRTFDataset::load(const std::string& datasetPath) {
    pairs.clear();
    elevations.clear();
    elevationOffsets.clear();
    azimuthsPerElevation.clear();
    azimuthSpacing.clear();

    // Step 1: Find all elevXX directories and parse their elevation numbers
    std::vector<std::pair<int, std::string>> elevFolders;  // (elevation, path)
    for (const auto& entry : fs::directory_iterator(datasetPath)) {
        if (!entry.is_directory()) continue;
        std::string name = entry.path().filename().string();
        if (name.substr(0, 4) != "elev") continue;
        int elev = parseElevationFolder(name);
        elevFolders.emplace_back(elev, entry.path().string());
    }

    if (elevFolders.empty()) {
        throw std::runtime_error("No elev* folders found in " + datasetPath);
    }

    // Step 2: Sort by elevation ascending (-40 first, 90 last)
    std::sort(elevFolders.begin(), elevFolders.end(),
        [](const auto& a, const auto& b) { return a.first < b.first; });

    // Step 3: For each elevation folder, load all WAVs and record their azimuths
    for (const auto& [elev, folderPath] : elevFolders) {
        std::vector<std::pair<int, std::string>> files;  // (azimuth, full path)

        for (const auto& entry : fs::directory_iterator(folderPath)) {
            if (!entry.is_regular_file()) continue;
            std::string filename = entry.path().filename().string();
            if (filename.substr(0, 1) != "H" || filename.find(".wav") == std::string::npos) continue;
            int az = parseAzimuthFromFilename(filename);
            files.emplace_back(az, entry.path().string());
        }

        if (files.empty()) {
            std::fprintf(stderr, "Warning: no WAVs in folder for elevation %d\n", elev);
            continue;
        }

        // Sort by azimuth ascending
        std::sort(files.begin(), files.end(),
            [](const auto& a, const auto& b) { return a.first < b.first; });

        // Record where this elevation's data starts in the flat array
        elevations.push_back(elev);
        elevationOffsets.push_back(pairs.size());
        azimuthsPerElevation.push_back(static_cast<int>(files.size()));

        // Compute spacing: if there are N azimuths covering 360° on a right-side-only
        // dataset, but stored only 0..180, we infer spacing from min/max measured.
        // Actually: dataset stores 0° to ~355° in 5° steps at low elevations, so
        // spacing = 360 / count.
        float spacing = (files.size() > 1) ? 180.0f / static_cast<float>(files.size() - 1) : 360.0f;
        azimuthSpacing.push_back(spacing);

        // Load each file
        for (const auto& [az, path] : files) {
            WavData wav = loadWav(path);
            if (wav.numChannels != 2) {
                throw std::runtime_error("HRTF file is not stereo: " + path);
            }
            pairs.push_back(deinterleave(wav));
        }

        std::printf("  Elevation %3d: loaded %zu HRTFs (azimuth spacing %.2f°)\n",
                    elev, files.size(), spacing);
    }

    std::printf("Total HRTF pairs loaded: %zu\n", pairs.size());
}

const HRTFPair& HRTFDataset::getMeasured(std::size_t elevIdx, int azIdxModulo, std::size_t cacheSlot) const {
    int count = azimuthsPerElevation[elevIdx];

    // Normalize index to [0, count). The dataset stores azimuths in 0..(count-1)
    // each at spacing `azimuthSpacing[elevIdx]`. The full circle has 2*(count-1) slots
    // (count-1 stored + (count-1) mirror copies + 1 shared at az=180°, but in practice
    // we just compute everything via the symmetry math below).
    //
    // Approach: convert azIdxModulo to an angle, then apply mirror-and-swap.

    // How many "azimuth slots" exist on the full circle?
    // If we have N stored values spanning 0..180 inclusive, the full circle has
    // 2*(N-1) unique angles: 0, spacing, 2*spacing, ..., 180, 360-spacing, ..., spacing again wrapping.
    // For N=1 (the pole at elev=90), the answer is always slot 0.
    if (count == 1) {
        return pairs[elevationOffsets[elevIdx]];
    }

    int fullCircleSlots = 2 * (count - 1);  // e.g. 72 slots at 5° spacing for elev 0
    int slot = ((azIdxModulo % fullCircleSlots) + fullCircleSlots) % fullCircleSlots;

    int lookupSlot;
    bool needsSwap;
    if (slot < count) {
        // Direct lookup (right side of the head, az in [0, 180])
        lookupSlot = slot;
        needsSwap = false;
    } else {
        // Mirror lookup (left side of the head, az in (180, 360))
        lookupSlot = fullCircleSlots - slot;
        needsSwap = true;
    }

    const HRTFPair& stored = pairs[elevationOffsets[elevIdx] + lookupSlot];
    if (!needsSwap) {
        return stored;
    } else {
        swapCache[cacheSlot].left  = stored.right;
        swapCache[cacheSlot].right = stored.left;
        return swapCache[cacheSlot];
    }
}

const HRTFPair& HRTFDataset::getNearest(float elevation, float azimuth) const {
    if (pairs.empty()) {
        throw std::runtime_error("HRTFDataset is empty (did you call load()?)");
    }

    // Snap to nearest elevation
    std::size_t bestElevIdx = 0;
    float bestDist = std::abs(elevation - static_cast<float>(elevations[0]));
    for (std::size_t i = 1; i < elevations.size(); i++) {
        float d = std::abs(elevation - static_cast<float>(elevations[i]));
        if (d < bestDist) { bestDist = d; bestElevIdx = i; }
    }

    // Wrap azimuth to [0, 360)
    float wrappedAz = std::fmod(azimuth, 360.0f);
    if (wrappedAz < 0.0f) wrappedAz += 360.0f;

    // Convert to slot index on the full circle
    int count = azimuthsPerElevation[bestElevIdx];
    if (count == 1) return pairs[elevationOffsets[bestElevIdx]];

    int fullCircleSlots = 2 * (count - 1);
    float slotsPerDegree = static_cast<float>(fullCircleSlots) / 360.0f;
    int nearestSlot = static_cast<int>(std::round(wrappedAz * slotsPerDegree));
    return getMeasured(bestElevIdx, nearestSlot, 0);
}

void HRTFDataset::interpolate(float elevation, float azimuth, HRTFPair& outBuf) const {
    if (pairs.empty()) {
        throw std::runtime_error("HRTFDataset is empty (did you call load()?)");
    }

    const std::size_t irLen = impulseLength();
    if (outBuf.left.size() != irLen)  outBuf.left.assign(irLen, 0.0f);
    if (outBuf.right.size() != irLen) outBuf.right.assign(irLen, 0.0f);

    // ---- Find the bracketing elevations ----
    float clampedElev = std::max(static_cast<float>(elevations.front()),
                                 std::min(static_cast<float>(elevations.back()), elevation));

    std::size_t elevLowIdx = 0, elevHighIdx = 0;
    float beta = 0.0f;
    for (std::size_t i = 0; i + 1 < elevations.size(); i++) {
        if (clampedElev >= elevations[i] && clampedElev <= elevations[i + 1]) {
            elevLowIdx = i;
            elevHighIdx = i + 1;
            float span = static_cast<float>(elevations[i + 1] - elevations[i]);
            beta = (span > 0.0f) ? (clampedElev - elevations[i]) / span : 0.0f;
            break;
        }
    }

    // Wrap azimuth to [0, 360)
    float wrappedAz = std::fmod(azimuth, 360.0f);
    if (wrappedAz < 0.0f) wrappedAz += 360.0f;

    // ---- Azimuth brackets at elev_low ----
    auto getAzBrackets = [&](std::size_t elevIdx, int& slotLo, int& slotHi, float& alpha) {
        int count = azimuthsPerElevation[elevIdx];
        if (count == 1) {
            // Pole: only one HRTF, no azimuth dependence
            slotLo = 0; slotHi = 0; alpha = 0.0f;
            return;
        }
        int fullCircleSlots = 2 * (count - 1);
        float slotsPerDegree = static_cast<float>(fullCircleSlots) / 360.0f;
        float slotFloat = wrappedAz * slotsPerDegree;
        slotLo = static_cast<int>(std::floor(slotFloat));
        slotHi = slotLo + 1;
        alpha = slotFloat - static_cast<float>(slotLo);
    };

    int loElevAzLo, loElevAzHi;
    float alphaLow;
    getAzBrackets(elevLowIdx, loElevAzLo, loElevAzHi, alphaLow);

    int hiElevAzLo, hiElevAzHi;
    float alphaHigh;
    getAzBrackets(elevHighIdx, hiElevAzLo, hiElevAzHi, alphaHigh);

    // ---- Fetch 4 corner HRTFs (with mirror-and-swap as needed) ----
    const HRTFPair& A = getMeasured(elevLowIdx,  loElevAzLo, 0);  // (elev_lo, az_lo)
    const HRTFPair& B = getMeasured(elevLowIdx,  loElevAzHi, 1);  // (elev_lo, az_hi)
    const HRTFPair& C = getMeasured(elevHighIdx, hiElevAzLo, 2);  // (elev_hi, az_lo)
    const HRTFPair& D = getMeasured(elevHighIdx, hiElevAzHi, 3);  // (elev_hi, az_hi)

    // ---- Bilinear blend, sample by sample ----
    // outBuf = (1-β)((1-α_low)A + α_low B) + β((1-α_high)C + α_high D)
    const float wA = (1.0f - beta) * (1.0f - alphaLow);
    const float wB = (1.0f - beta) * alphaLow;
    const float wC = beta * (1.0f - alphaHigh);
    const float wD = beta * alphaHigh;

    for (std::size_t i = 0; i < irLen; i++) {
        outBuf.left[i]  = wA * A.left[i]  + wB * B.left[i]  + wC * C.left[i]  + wD * D.left[i];
        outBuf.right[i] = wA * A.right[i] + wB * B.right[i] + wC * C.right[i] + wD * D.right[i];
    }
}


void HRTFDataset::precomputeFrequencyDomain(StreamingConvolver& fftHelper) {
    freqComplexSize = fftHelper.getComplexSize();
    pairsFreq.resize(pairs.size());
    for (std::size_t i = 0; i < pairs.size(); i++) {
        pairsFreq[i].left.resize(2 * freqComplexSize);
        pairsFreq[i].right.resize(2 * freqComplexSize);
        fftHelper.fftImpulse(pairs[i].left,
            reinterpret_cast<fftwf_complex*>(pairsFreq[i].left.data()));
        fftHelper.fftImpulse(pairs[i].right,
            reinterpret_cast<fftwf_complex*>(pairsFreq[i].right.data()));
    }
    std::printf("Pre-computed frequency-domain HRTFs (complexSize=%zu)\n", freqComplexSize);
}

void HRTFDataset::getMeasuredFreq(std::size_t elevIdx, int azIdxModulo,
                                  const fftwf_complex*& outLeft,
                                  const fftwf_complex*& outRight,
                                  bool& swapNeeded) const {
    int count = azimuthsPerElevation[elevIdx];

    if (count == 1) {
        outLeft  = reinterpret_cast<const fftwf_complex*>(pairsFreq[elevationOffsets[elevIdx]].left.data());
        outRight = reinterpret_cast<const fftwf_complex*>(pairsFreq[elevationOffsets[elevIdx]].right.data());
        swapNeeded = false;
        return;
    }

    int fullCircleSlots = 2 * (count - 1);
    int slot = ((azIdxModulo % fullCircleSlots) + fullCircleSlots) % fullCircleSlots;

    int lookupSlot;
    if (slot < count) {
        lookupSlot = slot;
        swapNeeded = false;
    } else {
        lookupSlot = fullCircleSlots - slot;
        swapNeeded = true;
    }

    const HRTFPairFreq& f = pairsFreq[elevationOffsets[elevIdx] + lookupSlot];
    outLeft  = reinterpret_cast<const fftwf_complex*>(f.left.data());
    outRight = reinterpret_cast<const fftwf_complex*>(f.right.data());
}

void HRTFDataset::interpolateFreq(float elevation, float azimuth, HRTFPairFreq& out) const {
    if (pairsFreq.empty()) {
        throw std::runtime_error("Frequency-domain HRTFs not precomputed");
    }

    if (out.left.size()  != 2 * freqComplexSize)  out.left.resize(2 * freqComplexSize);
    if (out.right.size() != 2 * freqComplexSize) out.right.resize(2 * freqComplexSize);

    // ---- Find elevation brackets ----
    float clampedElev = std::max(static_cast<float>(elevations.front()),
                                 std::min(static_cast<float>(elevations.back()), elevation));
    std::size_t elevLowIdx = 0, elevHighIdx = 0;
    float beta = 0.0f;
    for (std::size_t i = 0; i + 1 < elevations.size(); i++) {
        if (clampedElev >= elevations[i] && clampedElev <= elevations[i + 1]) {
            elevLowIdx = i;
            elevHighIdx = i + 1;
            float span = static_cast<float>(elevations[i + 1] - elevations[i]);
            beta = (span > 0.0f) ? (clampedElev - elevations[i]) / span : 0.0f;
            break;
        }
    }

    float wrappedAz = std::fmod(azimuth, 360.0f);
    if (wrappedAz < 0.0f) wrappedAz += 360.0f;

    auto getAzBrackets = [&](std::size_t elevIdx, int& slotLo, int& slotHi, float& alpha) {
        int count = azimuthsPerElevation[elevIdx];
        if (count == 1) { slotLo = 0; slotHi = 0; alpha = 0.0f; return; }
        int fullCircleSlots = 2 * (count - 1);
        float slotsPerDegree = static_cast<float>(fullCircleSlots) / 360.0f;
        float slotFloat = wrappedAz * slotsPerDegree;
        slotLo = static_cast<int>(std::floor(slotFloat));
        slotHi = slotLo + 1;
        alpha = slotFloat - static_cast<float>(slotLo);
    };

    int loElevAzLo, loElevAzHi;
    float alphaLow;
    getAzBrackets(elevLowIdx, loElevAzLo, loElevAzHi, alphaLow);
    int hiElevAzLo, hiElevAzHi;
    float alphaHigh;
    getAzBrackets(elevHighIdx, hiElevAzLo, hiElevAzHi, alphaHigh);

    // ---- Fetch 4 corner HRTFs (frequency domain) with swap flags ----
    const fftwf_complex *A_L, *A_R, *B_L, *B_R, *C_L, *C_R, *D_L, *D_R;
    bool swapA, swapB, swapC, swapD;
    getMeasuredFreq(elevLowIdx,  loElevAzLo, A_L, A_R, swapA);
    getMeasuredFreq(elevLowIdx,  loElevAzHi, B_L, B_R, swapB);
    getMeasuredFreq(elevHighIdx, hiElevAzLo, C_L, C_R, swapC);
    getMeasuredFreq(elevHighIdx, hiElevAzHi, D_L, D_R, swapD);

    // ---- Bilinear blend with channel-swap-aware indexing ----
    const float wA = (1.0f - beta) * (1.0f - alphaLow);
    const float wB = (1.0f - beta) * alphaLow;
    const float wC = beta * (1.0f - alphaHigh);
    const float wD = beta * alphaHigh;

    // For each corner, the contribution to OUT.left is from:
    //   stored.left if !swap, stored.right if swap
    // And vice versa for OUT.right. We do this with helper pointer pairs.
    const fftwf_complex* AL = swapA ? A_R : A_L;
    const fftwf_complex* AR = swapA ? A_L : A_R;
    const fftwf_complex* BL = swapB ? B_R : B_L;
    const fftwf_complex* BR = swapB ? B_L : B_R;
    const fftwf_complex* CL = swapC ? C_R : C_L;
    const fftwf_complex* CR = swapC ? C_L : C_R;
    const fftwf_complex* DL = swapD ? D_R : D_L;
    const fftwf_complex* DR = swapD ? D_L : D_R;

    //blend loop
    // and we index 2k and 2k+1 instead of [k][0] and [k][1]:
    for (std::size_t k = 0; k < freqComplexSize; k++) {
        out.left[2*k]     = wA * AL[k][0] + wB * BL[k][0] + wC * CL[k][0] + wD * DL[k][0];
        out.left[2*k + 1] = wA * AL[k][1] + wB * BL[k][1] + wC * CL[k][1] + wD * DL[k][1];
        out.right[2*k]     = wA * AR[k][0] + wB * BR[k][0] + wC * CR[k][0] + wD * DR[k][0];
        out.right[2*k + 1] = wA * AR[k][1] + wB * BR[k][1] + wC * CR[k][1] + wD * DR[k][1];
    }
}
#pragma once
#include <vector>
#include <string>
#include <cstddef>
#include <fftw3.h>

struct HRTFPair {
    std::vector<float> left;
    std::vector<float> right;
};

// A frequency-domain HRTF pair. Stored as flat float arrays of length
// 2 * complexSize (interleaved real/imaginary). Reinterpreted as
// fftwf_complex* at the FFTW API boundary.
struct HRTFPairFreq {
    std::vector<float> left;   // size = 2 * complexSize
    std::vector<float> right;  // size = 2 * complexSize
};

class HRTFDataset {
public:
    void load(const std::string& datasetPath);

    // Time-domain lookups (unchanged from before)
    const HRTFPair& getNearest(float elevation, float azimuth) const;
    void interpolate(float elevation, float azimuth, HRTFPair& outBuf) const;

    // Prepare frequency-domain copies of all measured HRTFs. Must be called
    // once at startup, after load(), before any frequency-domain lookups.
    // fftHelper: a StreamingConvolver instance whose fftImpulse() method
    // we use to do the FFTs.
    void precomputeFrequencyDomain(class StreamingConvolver& fftHelper);

    // Bilinear interpolation in the frequency domain. Fills out.left and
    // out.right with complexSize values each. out must be pre-sized.
    void interpolateFreq(float elevation, float azimuth, HRTFPairFreq& out) const;

    std::size_t totalPairs()     const { return pairs.size(); }
    std::size_t impulseLength()  const { return pairs.empty() ? 0 : pairs[0].left.size(); }
    std::size_t complexSize()    const { return freqComplexSize; }

private:
    const HRTFPair& getMeasured(std::size_t elevIdx, int azIdxModulo, std::size_t cacheSlot) const;
    void getMeasuredFreq(std::size_t elevIdx, int azIdxModulo,
                         const fftwf_complex*& outLeft,
                         const fftwf_complex*& outRight,
                         bool& swapNeeded) const;

    std::vector<HRTFPair> pairs;
    std::vector<HRTFPairFreq> pairsFreq;   // parallel to pairs, frequency domain
    std::size_t freqComplexSize = 0;

    std::vector<int> elevations;
    std::vector<std::size_t> elevationOffsets;
    std::vector<int> azimuthsPerElevation;
    std::vector<float> azimuthSpacing;

    mutable HRTFPair swapCache[4];
};
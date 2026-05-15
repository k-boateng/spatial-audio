#pragma once
#include <vector>
#include <cstddef>
#include <cstdint>

// Schroeder reverberator (4 combs + 2 series allpasses).
// Designed for subtle "give me externalization" reverb, not cathedral.
class Reverb {
public:
    // sampleRate: input sample rate (44100)
    // wetMix:     0.0 = dry only, 1.0 = wet only. ~0.15 for subtle.
    // decay:      comb feedback gain, [0, 1). Larger = longer tail.
    //             0.84 gives roughly 500 ms RT60.
    Reverb(uint32_t sampleRate, float wetMix = 0.15f, float decay = 0.84f);

    // Process one mono sample. Returns the wet+dry mix.
    float process(float in);

    // Process a block (mono in, mono out). Output may alias input.
    void process(const float* in, float* out, std::size_t n);

    // Reset all internal delay lines to silence.
    void reset();

    // Live parameter updates (safe to call from any thread).
    void setWetMix(float w) { wetMix = w; }
    void setDecay(float d)  { for (auto& c : combs) c.feedback = d; }

private:
    struct CombFilter {
        std::vector<float> buffer;
        std::size_t writeIdx;
        float feedback;

        float process(float in) {
            float out = buffer[writeIdx];
            buffer[writeIdx] = in + out * feedback;
            writeIdx = (writeIdx + 1) % buffer.size();
            return out;
        }
    };

    struct AllPassFilter {
        std::vector<float> buffer;
        std::size_t writeIdx;
        float feedback;

        float process(float in) {
            float delayed = buffer[writeIdx];
            float out = -in + delayed;
            buffer[writeIdx] = in + delayed * feedback;
            writeIdx = (writeIdx + 1) % buffer.size();
            return out;
        }
    };

    std::vector<CombFilter> combs;
    std::vector<AllPassFilter> allPasses;
    float wetMix;
};
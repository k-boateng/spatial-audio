#include "wav_loader.h"
#include "hrtf_loader.h"
#include "streaming_convolver.h"
#include <portaudio.h>
#include <cstdio>
#include <atomic>
#include <memory>
#include <vector>
#include <algorithm>
#include <cmath>

constexpr unsigned long FRAMES_PER_BUFFER = 256;
constexpr float SWEEP_PERIOD_SECONDS = 8.0f;

struct AppState {
    const std::vector<float>* monoSamples;
    std::atomic<std::size_t> readPos;
    uint32_t sampleRate;

    const HRTFDataset* dataset;
    float elevation;
    std::atomic<float> azimuth;

    std::unique_ptr<StreamingConvolver> leftConv;
    std::unique_ptr<StreamingConvolver> rightConv;

    HRTFPairFreq interpFreq;          // scratch buffer for interpolated HRTF
    std::vector<float> inputBlock;
    std::vector<float> leftOut;
    std::vector<float> rightOut;

    float normalizationGain;
    std::size_t totalSamplesPlayed;
};

static int audioCallback(
    const void*, void* outputBuffer, unsigned long framesPerBuffer,
    const PaStreamCallbackTimeInfo*, PaStreamCallbackFlags, void* userData)
{
    AppState* state = static_cast<AppState*>(userData);
    float* out = static_cast<float*>(outputBuffer);

    // Compute azimuth based on elapsed time
    float secondsElapsed = static_cast<float>(state->totalSamplesPlayed) / state->sampleRate;
    float az = std::fmod(secondsElapsed * 360.0f / SWEEP_PERIOD_SECONDS, 360.0f);
    state->azimuth.store(az);

    // Interpolate HRTF in frequency domain (no FFT needed)
    state->dataset->interpolateFreq(state->elevation, az, state->interpFreq);

    // Upload to the convolvers
    state->leftConv->setImpulseFreq(
    reinterpret_cast<const fftwf_complex*>(state->interpFreq.left.data()));
state->rightConv->setImpulseFreq(
    reinterpret_cast<const fftwf_complex*>(state->interpFreq.right.data()));

    // Pull mono input, looping
    const std::size_t total = state->monoSamples->size();
    std::size_t pos = state->readPos.load();
    for (unsigned long i = 0; i < framesPerBuffer; i++) {
        if (pos >= total) pos = 0;
        state->inputBlock[i] = (*state->monoSamples)[pos];
        pos++;
    }
    state->readPos.store(pos);

    // Convolve
    state->leftConv->process(state->inputBlock.data(), state->leftOut.data());
    state->rightConv->process(state->inputBlock.data(), state->rightOut.data());

    // Output
    const float g = state->normalizationGain;
    for (unsigned long i = 0; i < framesPerBuffer; i++) {
        *out++ = state->leftOut[i] * g;
        *out++ = state->rightOut[i] * g;
    }

    state->totalSamplesPlayed += framesPerBuffer;
    return paContinue;
}

int main(int argc, char** argv) {
    if (argc != 4) {
        std::printf("Usage: %s <input_mono.wav> <hrtf_dir> <elevation>\n", argv[0]);
        std::printf("  (azimuth sweeps automatically; press Ctrl+C to stop)\n");
        return 1;
    }

    try {
        WavData input = loadWav(argv[1]);
        if (input.numChannels != 1) {
            std::fprintf(stderr, "Input must be mono\n");
            return 1;
        }

        HRTFDataset dataset;
        dataset.load(argv[2]);

        // Set up the convolvers and pre-compute frequency-domain HRTFs
        std::size_t impulseLen = dataset.impulseLength();
        auto leftConv  = std::make_unique<StreamingConvolver>(FRAMES_PER_BUFFER, impulseLen);
        auto rightConv = std::make_unique<StreamingConvolver>(FRAMES_PER_BUFFER, impulseLen);

        dataset.precomputeFrequencyDomain(*leftConv);

        // Set up app state
        AppState state;
        state.monoSamples = &input.samples;
        state.readPos.store(0);
        state.sampleRate = input.sampleRate;
        state.dataset = &dataset;
        state.elevation = std::stof(argv[3]);
        state.azimuth.store(0.0f);
        state.leftConv  = std::move(leftConv);
        state.rightConv = std::move(rightConv);
        state.interpFreq.left.resize(2 * dataset.complexSize());
        state.interpFreq.right.resize(2 * dataset.complexSize());
        state.inputBlock.assign(FRAMES_PER_BUFFER, 0.0f);
        state.leftOut.assign(FRAMES_PER_BUFFER, 0.0f);
        state.rightOut.assign(FRAMES_PER_BUFFER, 0.0f);
        state.normalizationGain = 0.8f;
        state.totalSamplesPlayed = 0;

        PaError err = Pa_Initialize();
        if (err != paNoError) {
            std::fprintf(stderr, "Pa_Initialize failed: %s\n", Pa_GetErrorText(err));
            return 1;
        }

        PaStream* stream;
        err = Pa_OpenDefaultStream(&stream, 0, 2, paFloat32,
                                   static_cast<double>(input.sampleRate),
                                   FRAMES_PER_BUFFER, audioCallback, &state);
        if (err != paNoError) {
            std::fprintf(stderr, "Pa_OpenDefaultStream failed: %s\n", Pa_GetErrorText(err));
            Pa_Terminate();
            return 1;
        }

        err = Pa_StartStream(stream);
        if (err != paNoError) {
            std::fprintf(stderr, "Pa_StartStream failed: %s\n", Pa_GetErrorText(err));
            Pa_CloseStream(stream);
            Pa_Terminate();
            return 1;
        }

        std::printf("Sweeping azimuth around your head every %.1f seconds.\n", SWEEP_PERIOD_SECONDS);
        std::printf("Press Ctrl+C to stop.\n");

        // Run forever (or until Ctrl+C)
        while (true) Pa_Sleep(100);

    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
        return 1;
    }

    return 0;
}
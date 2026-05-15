#include "wav_loader.h"
#include "hrtf_loader.h"
#include "streaming_convolver.h"
#include "serial_reader.h"
#include "reverb.h"
#include "distance.h"
#include <portaudio.h>
#include <fftw3.h>
#include <cstdio>
#include <atomic>
#include <thread>
#include <memory>
#include <vector>
#include <algorithm>
#include <cmath>
#include <string>
#include <cstdlib>

constexpr unsigned long FRAMES_PER_BUFFER = 256;

// Mapping from pot ranges to angle ranges
constexpr float AZIMUTH_MIN  =   0.0f;
constexpr float AZIMUTH_MAX  = 360.0f;
constexpr float ELEVATION_MIN = -40.0f;
constexpr float ELEVATION_MAX =  90.0f;
constexpr float DISTANCE_MIN = 0.5f;
constexpr float DISTANCE_MAX = 10.0f;

// One-pole low-pass smoothing coefficient (applied each audio block)
constexpr float SMOOTHING_ALPHA = 0.02f;

struct AppState {
    // Audio source
    const std::vector<float>* monoSamples;
    std::atomic<std::size_t> readPos;
    uint32_t sampleRate;

    // HRTF
    const HRTFDataset* dataset;

    // Target angles from serial thread (raw, possibly jittery)
    std::atomic<float> targetAzimuth;
    std::atomic<float> targetElevation;

    //Target Distances
    std::atomic<float> targetDistance;
    std::unique_ptr<DistanceProcessor> distanceProc;
    std::vector<float> distanceProcessedBlock;

    //Reverb Input and instance
    std::unique_ptr<Reverb> reverb;
    std::vector<float> reverbedBlock;

    // Smoothed angles (used internally by audio thread, no atomic needed)
    float smoothedAzimuth = 0.0f;
    float smoothedElevation = 0.0f;

    // Convolvers (one per ear)
    std::unique_ptr<StreamingConvolver> leftConv;
    std::unique_ptr<StreamingConvolver> rightConv;

    // Scratch buffers
    HRTFPairFreq interpFreq;
    std::vector<float> inputBlock;
    std::vector<float> leftOut;
    std::vector<float> rightOut;

    float normalizationGain;

    // Signal to threads when to stop
    std::atomic<bool> shouldStop;
};

static int audioCallback(
    const void*, void* outputBuffer, unsigned long framesPerBuffer,
    const PaStreamCallbackTimeInfo*, PaStreamCallbackFlags, void* userData)
{
    AppState* state = static_cast<AppState*>(userData);
    float* out = static_cast<float*>(outputBuffer);

    // Smooth the target angles toward the latest serial readings
    float targetAz  = state->targetAzimuth.load();
    float targetEl  = state->targetElevation.load();
    state->smoothedAzimuth   = state->smoothedAzimuth   * (1.0f - SMOOTHING_ALPHA) + targetAz  * SMOOTHING_ALPHA;
    state->smoothedElevation = state->smoothedElevation * (1.0f - SMOOTHING_ALPHA) + targetEl * SMOOTHING_ALPHA;

    // Interpolate HRTF in frequency domain
    state->dataset->interpolateFreq(state->smoothedElevation, state->smoothedAzimuth, state->interpFreq);

    // Upload to convolvers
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

        // Update distance from latest target (no smoothing needed - LPF/gain are gentle)
    state->distanceProc->setDistance(state->targetDistance.load());

    // Apply distance attenuation + air absorption
    state->distanceProc->process(state->inputBlock.data(),
                                state->distanceProcessedBlock.data(),
                                framesPerBuffer);

    // Apply reverb to the distance-processed signal
    state->reverb->process(state->distanceProcessedBlock.data(),
                        state->reverbedBlock.data(),
                        framesPerBuffer);

    // Convolve the reverbed signal
    state->leftConv->process(state->reverbedBlock.data(), state->leftOut.data());
    state->rightConv->process(state->reverbedBlock.data(), state->rightOut.data());

    // Output
    const float g = state->normalizationGain;
    for (unsigned long i = 0; i < framesPerBuffer; i++) {
        *out++ = state->leftOut[i] * g;
        *out++ = state->rightOut[i] * g;
    }

    return paContinue;
}

// Serial thread function: opens the port, reads lines, updates atomic angles.
static void serialThreadFunc(AppState* state, const std::string& portName) {
    SerialReader serial;
    if (!serial.open(portName, 115200)) {
        std::fprintf(stderr, "Serial thread: could not open %s\n", portName.c_str());
        return;
    }
    std::printf("Serial thread: connected to %s\n", portName.c_str());

    std::string line;
    while (!state->shouldStop.load()) {
        if (!serial.readLine(line)) continue;

        std::size_t comma1 = line.find(',');
        if (comma1 == std::string::npos) continue;
        std::size_t comma2 = line.find(',', comma1 + 1);
        if (comma2 == std::string::npos) continue;

        int rawPot0 = std::atoi(line.substr(0, comma1).c_str());
        int rawPot1 = std::atoi(line.substr(comma1 + 1, comma2 - comma1 - 1).c_str());
        int rawPot2 = std::atoi(line.substr(comma2 + 1).c_str());

        int pot0 = 1023 - rawPot0;
        int pot1 = 1023 - rawPot1;
        int pot2 = 1023 - rawPot2;

        pot0 = std::max(0, std::min(1023, pot0));
        pot1 = std::max(0, std::min(1023, pot1));
        pot2 = std::max(0, std::min(1023, pot2));

        float az   = AZIMUTH_MIN   + (AZIMUTH_MAX   - AZIMUTH_MIN)   * pot0 / 1023.0f;
        float el   = ELEVATION_MIN + (ELEVATION_MAX - ELEVATION_MIN) * pot1 / 1023.0f;
        float dist = DISTANCE_MIN  + (DISTANCE_MAX  - DISTANCE_MIN)  * pot2 / 1023.0f;

        state->targetAzimuth.store(az);
        state->targetElevation.store(el);
        state->targetDistance.store(dist);
    }

    serial.close();
    std::printf("Serial thread: stopped\n");
}

int main(int argc, char** argv) {
    if (argc != 4) {
        std::printf("Usage: %s <input_mono.wav> <hrtf_dir> <com_port>\n", argv[0]);
        std::printf("Example: %s test_mono.wav hrtf COM18\n", argv[0]);
        return 1;
    }

    try {
        // Load audio
        WavData input = loadWav(argv[1]);
        if (input.numChannels != 1) {
            std::fprintf(stderr, "Input must be mono\n");
            return 1;
        }

        // Load HRTFs
        HRTFDataset dataset;
        dataset.load(argv[2]);

        // Set up convolvers and pre-compute frequency-domain HRTFs
        std::size_t impulseLen = dataset.impulseLength();
        auto leftConv  = std::make_unique<StreamingConvolver>(FRAMES_PER_BUFFER, impulseLen);
        auto rightConv = std::make_unique<StreamingConvolver>(FRAMES_PER_BUFFER, impulseLen);
        dataset.precomputeFrequencyDomain(*leftConv);

        // App state
        AppState state;
        state.monoSamples = &input.samples;
        state.readPos.store(0);
        state.sampleRate = input.sampleRate;
        state.dataset = &dataset;
        state.targetAzimuth.store(0.0f);
        state.targetElevation.store(0.0f);
        state.smoothedAzimuth = 0.0f;
        state.smoothedElevation = 0.0f;
        state.leftConv  = std::move(leftConv);
        state.rightConv = std::move(rightConv);
        state.interpFreq.left.resize(2 * dataset.complexSize());
        state.interpFreq.right.resize(2 * dataset.complexSize());
        state.inputBlock.assign(FRAMES_PER_BUFFER, 0.0f);
        state.leftOut.assign(FRAMES_PER_BUFFER, 0.0f);
        state.rightOut.assign(FRAMES_PER_BUFFER, 0.0f);
        state.reverb = std::make_unique<Reverb>(input.sampleRate, 0.15f, 0.84f);
        state.reverbedBlock.assign(FRAMES_PER_BUFFER, 0.0f);
        state.normalizationGain = 0.8f;
        state.shouldStop.store(false);
        state.targetDistance.store(1.0f);
        state.distanceProc = std::make_unique<DistanceProcessor>(input.sampleRate);
        state.distanceProcessedBlock.assign(FRAMES_PER_BUFFER, 0.0f);

        // Start serial thread
        std::thread serialThread(serialThreadFunc, &state, std::string(argv[3]));

        // Initialize PortAudio
        PaError err = Pa_Initialize();
        if (err != paNoError) {
            std::fprintf(stderr, "Pa_Initialize failed: %s\n", Pa_GetErrorText(err));
            state.shouldStop.store(true);
            serialThread.join();
            return 1;
        }

        PaStream* stream;
        err = Pa_OpenDefaultStream(&stream, 0, 2, paFloat32,
                                   static_cast<double>(input.sampleRate),
                                   FRAMES_PER_BUFFER, audioCallback, &state);
        if (err != paNoError) {
            std::fprintf(stderr, "Pa_OpenDefaultStream failed: %s\n", Pa_GetErrorText(err));
            Pa_Terminate();
            state.shouldStop.store(true);
            serialThread.join();
            return 1;
        }

        Pa_StartStream(stream);

        std::printf("\nRunning. Turn the knobs to move the sound.\n");
        std::printf("  Pot 0 → azimuth   (0°=front, 90°=right, 180°=back, 270°=left)\n");
        std::printf("  Pot 1 → elevation (-40°=down, 0°=horizon, 90°=up)\n");
        std::printf("Press Ctrl+C to stop.\n\n");

        // Print live status every ~250 ms
        while (!state.shouldStop.load()) {
            Pa_Sleep(250);
            std::printf("\razimuth=%6.1f°  elevation=%6.1f°  distance=%4.1f m    ",
            state.smoothedAzimuth, state.smoothedElevation,
            state.targetDistance.load());
            std::fflush(stdout);
        }

        Pa_StopStream(stream);
        Pa_CloseStream(stream);
        Pa_Terminate();

        state.shouldStop.store(true);
        serialThread.join();

    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error: %s\n", e.what());
        return 1;
    }

    return 0;
}
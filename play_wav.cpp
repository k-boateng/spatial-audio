#include "wav_loader.h"
#include <portaudio.h>
#include <cstdio>
#include <atomic>

constexpr unsigned long FRAMES_PER_BUFFER = 256;

// State the audio callback needs access to
struct PlaybackState {
    const std::vector<float>* samples;  // Pointer to the loaded audio data
    std::atomic<std::size_t> position;  // Current read position (next sample to play)
};

static int audioCallback(
    const void* inputBuffer,
    void* outputBuffer,
    unsigned long framesPerBuffer,
    const PaStreamCallbackTimeInfo* timeInfo,
    PaStreamCallbackFlags statusFlags,
    void* userData)
{
    PlaybackState* state = static_cast<PlaybackState*>(userData);
    float* out = static_cast<float*>(outputBuffer);

    std::size_t pos = state->position.load();
    const std::size_t total = state->samples->size();

    for (unsigned long i = 0; i < framesPerBuffer; i++) {
        float sample = 0.0f;
        if (pos < total) {
            sample = (*state->samples)[pos];
            pos++;
        }
        // After the file ends, we just output silence (sample stays 0.0f)

        *out++ = sample;  // Left channel
        *out++ = sample;  // Right channel (mono played to both ears for now)
    }

    state->position.store(pos);

    // Tell PortAudio whether to keep calling us
    return (pos >= total) ? paComplete : paContinue;
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::printf("Usage: %s <path_to_mono_wav>\n", argv[0]);
        return 1;
    }

    // Load the WAV file
    WavData wav;
    try {
        wav = loadWav(argv[1]);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Error loading WAV: %s\n", e.what());
        return 1;
    }

    if (wav.numChannels != 1) {
        std::fprintf(stderr, "Error: expected mono WAV, got %u channels\n", wav.numChannels);
        return 1;
    }

    std::printf("Loaded %.2f seconds of audio at %u Hz\n",
        static_cast<double>(wav.samples.size()) / wav.sampleRate,
        wav.sampleRate);

    // Initialize PortAudio
    PaError err = Pa_Initialize();
    if (err != paNoError) {
        std::fprintf(stderr, "Pa_Initialize failed: %s\n", Pa_GetErrorText(err));
        return 1;
    }

    // Set up playback state
    PlaybackState state;
    state.samples = &wav.samples;
    state.position.store(0);

    // Open stream — use the WAV's sample rate, not a hardcoded one
    PaStream* stream;
    err = Pa_OpenDefaultStream(
        &stream,
        0,                      // No input
        2,                      // Stereo output (we duplicate mono into both channels)
        paFloat32,
        static_cast<double>(wav.sampleRate),
        FRAMES_PER_BUFFER,
        audioCallback,
        &state
    );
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

    std::printf("Playing... press Ctrl+C to stop.\n");

    // Wait until the stream finishes naturally (callback returned paComplete)
    while (Pa_IsStreamActive(stream) == 1) {
        Pa_Sleep(100);
    }

    Pa_StopStream(stream);
    Pa_CloseStream(stream);
    Pa_Terminate();

    std::printf("Done.\n");
    return 0;
}
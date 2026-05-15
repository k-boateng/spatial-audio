#include <portaudio.h>
#include <cmath>
#include <cstdio>

// Audio parameters
constexpr double SAMPLE_RATE = 44100.0;
constexpr unsigned long FRAMES_PER_BUFFER = 256;
constexpr double FREQUENCY = 440.0;  // A4, the tuning fork note

// State passed into the audio callback
struct SineState {
    double phase;          // Current position in the sine wave (radians)
    double phase_increment; // How much to advance phase per sample
};

// PortAudio calls this function whenever it needs more audio samples.
// Runs on a separate high-priority audio thread. Must be fast and never block.
static int audioCallback(
    const void* inputBuffer,
    void* outputBuffer,
    unsigned long framesPerBuffer,
    const PaStreamCallbackTimeInfo* timeInfo,
    PaStreamCallbackFlags statusFlags,
    void* userData)
{
    // Cast the void* userData back to our state struct
    SineState* state = static_cast<SineState*>(userData);

    // Cast the output buffer to float* (we'll write 32-bit float samples)
    float* out = static_cast<float*>(outputBuffer);

    // Generate one buffer's worth of samples
    for (unsigned long i = 0; i < framesPerBuffer; i++) {
        float sample = static_cast<float>(std::sin(state->phase));

        *out++ = sample;  // Left channel
        *out++ = sample;  // Right channel (same value = mono played through both ears)

        // Advance the phase, wrap around at 2*pi to prevent floating-point drift
        state->phase += state->phase_increment;
        if (state->phase >= 2.0 * M_PI) {
            state->phase -= 2.0 * M_PI;
        }
    }

    return paContinue;  // Tell PortAudio to keep calling us
}

int main() {
    // Initialize PortAudio
    PaError err = Pa_Initialize();
    if (err != paNoError) {
        std::fprintf(stderr, "Pa_Initialize failed: %s\n", Pa_GetErrorText(err));
        return 1;
    }

    // Set up our state
    SineState state;
    state.phase = 0.0;
    state.phase_increment = 2.0 * M_PI * FREQUENCY / SAMPLE_RATE;

    // Open a stereo output stream
    PaStream* stream;
    err = Pa_OpenDefaultStream(
        &stream,
        0,              // No input channels
        2,              // 2 output channels (stereo)
        paFloat32,      // 32-bit float samples
        SAMPLE_RATE,
        FRAMES_PER_BUFFER,
        audioCallback,
        &state
    );
    if (err != paNoError) {
        std::fprintf(stderr, "Pa_OpenDefaultStream failed: %s\n", Pa_GetErrorText(err));
        Pa_Terminate();
        return 1;
    }

    // Start the stream
    err = Pa_StartStream(stream);
    if (err != paNoError) {
        std::fprintf(stderr, "Pa_StartStream failed: %s\n", Pa_GetErrorText(err));
        Pa_CloseStream(stream);
        Pa_Terminate();
        return 1;
    }

    // Play for 3 seconds
    std::printf("Playing 440 Hz sine wave for 3 seconds...\n");
    Pa_Sleep(3000);

    // Clean up
    Pa_StopStream(stream);
    Pa_CloseStream(stream);
    Pa_Terminate();

    std::printf("Done.\n");
    return 0;
}
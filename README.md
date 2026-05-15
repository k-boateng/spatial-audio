# Spatial Audio Engine

A real-time spatial audio engine written in C++ that turns a mono audio source into stereo audio whose perceived 3D position is controlled live by physical knobs. Built from scratch as a final project for Harvard's GenEd 1080: How Music Works.

Listen through headphones. Turn a knob. The sound moves around your head.

## What it does

Given any mono audio file and three potentiometer inputs (azimuth, elevation, distance), the engine produces stereo audio whose source appears to come from a specific point in 3D space around the listener. The illusion works because the program manufactures the same inter-ear differences your brain uses to localize real-world sounds: timing offsets between ears, level differences, and direction-specific spectral filtering by the outer ear.

The system uses the [MIT KEMAR HRTF dataset](https://sound.media.mit.edu/resources/KEMAR.html) (368 pairs of impulse responses measured from a mannequin's ear canals) and applies them to the input through FFT-based convolution with bilinear interpolation between measured directions. Reverb and distance modeling are added on top to improve externalization (the perception that the sound is outside the head rather than inside it).

The full processing chain runs in real time on a laptop CPU, with three threads sharing data through lock-free atomic variables.

## How it works

### Approach

The brain locates sounds by comparing what each ear hears. A sound from your right reaches your right ear a fraction of a millisecond before your left, slightly louder, and filtered differently by the folds of each outer ear. Reproduce those three differences artificially in the left and right channels of headphones, and the brain perceives a direction that isn't really there.

To do that, the engine uses HRTFs (short audio recordings of what each ear hears when a click plays from a specific direction). The MIT KEMAR dataset provides 368 such measurements, taken from an anatomically average mannequin in an anechoic chamber. The program loads all of them at startup.

When the knobs pick a direction, it finds the four nearest measured points and bilinearly interpolates between them so motion feels continuous rather than jumping between measurement boundaries. The blended HRTF is then applied to the mono input through convolution, once per ear, producing the stereo output that fools the brain.

Direct convolution is too slow for real-time, so the engine uses the convolution theorem: convolution in the time domain equals point-wise multiplication in the frequency domain. The FFT turns this O(N*M) operation into O(N log N), fast enough to run live.

Two stages run before convolution. A distance processor scales amplitude with 1/r and rolls off high frequencies for distant sources, modeling how air absorbs sound over distance. A Schroeder reverberator adds a subtle wash of room reflections, because reverb tells the brain "this is in a space"; without it, the sound feels stuck inside the head.

An Arduino with three knobs streams readings over USB, continuously updating the source's position.

### Implementation

The system runs three threads sharing data through atomic variables rather than locks, because the audio thread can never afford to wait. One thread reads the Arduino over USB. One is driven by the OS audio driver, called roughly 172 times per second to fill a 256-sample buffer. A third stays alive and prints status.

The audio thread does the real work. Every 6 milliseconds it pulls 256 fresh samples from the input file, runs them through the processing chain, and writes the result to the OS. Every buffer it touches was pre-allocated at startup; no memory is allocated in the hot path, because allocation can block, and blocking means the buffer arrives late and the user hears a click.

Convolution happens block by block, which introduces a wrinkle. Each FFT-multiply-inverse-FFT cycle produces samples that extend past the block's end (the natural tail of the impulse response). The engine saves those leftover samples in a small carry-over buffer and adds them into the start of the next block's output. This is the standard overlap-add technique for streaming convolution.

The interpolation step exploits a property of the FFT: linear combinations in the time domain stay linear combinations in the frequency domain. So instead of interpolating four HRTFs in time and then transforming, the engine pre-transforms each HRTF once at startup and interpolates directly between their frequency-domain versions. The audio thread therefore never has to FFT an impulse response; it just does a weighted sum of complex numbers and feeds the result to the convolver as a memory copy.

The distance stage applies a single multiplication for the 1/r law and a one-pole low-pass filter for air absorption. The reverberator is four delay lines in parallel feeding two more in series, each scaled by a small feedback coefficient. Cheap, classical, and effective.

## Hardware

- Arduino Uno
- Three 10kΩ linear (B10K) potentiometers
- Breadboard, jumper wires, USB cable
- Closed-back over-ear headphones (open-back leaks audio and breaks the illusion)

### Wiring

All three pots use the same pattern: outer pins to the Arduino's 5V and GND rails (via the breadboard), wiper to an analog input.

| Pot | Wiper pin | Controls |
|-----|-----------|----------|
| 1   | A0        | Azimuth (horizontal angle) |
| 2   | A1        | Elevation (vertical angle) |
| 3   | A2        | Distance |

### Arduino sketch

```cpp
void setup() {
  Serial.begin(115200);
}

void loop() {
  Serial.print(analogRead(A0));
  Serial.print(",");
  Serial.print(analogRead(A1));
  Serial.print(",");
  Serial.println(analogRead(A2));
  delay(10);
}
```

## Software dependencies

- C++17 compiler (tested with GCC 15 on MSYS2 MinGW64)
- [PortAudio](http://www.portaudio.com/) for cross-platform audio output
- [FFTW3](https://www.fftw.org/) (single-precision) for fast Fourier transforms
- [MIT KEMAR HRTF dataset](https://sound.media.mit.edu/resources/KEMAR.html) - download `compact.zip` separately (not bundled due to licensing)

### Install on MSYS2 (Windows)

```bash
pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-portaudio mingw-w64-x86_64-fftw
```

### Install on macOS

```bash
brew install portaudio fftw
```

### Install on Linux (Debian/Ubuntu)

```bash
sudo apt install build-essential portaudio19-dev libfftw3-dev
```

## Building and running

Download the KEMAR dataset into a `hrtf/` directory at the project root:

```bash
mkdir hrtf && cd hrtf
curl -O https://sound.media.mit.edu/resources/KEMAR/compact.zip
unzip compact.zip
cd ..
```

Compile the main real-time spatializer:

```bash
g++ -std=c++17 -O2 -o build/realtime_arduino \
  realtime_arduino.cpp wav_loader.cpp hrtf_loader.cpp \
  streaming_convolver.cpp serial_reader.cpp reverb.cpp distance.cpp \
  -lportaudio -lfftw3f
```

Run with a mono WAV file and the Arduino's COM port:

```bash
./build/realtime_arduino test_mono.wav hrtf COM18
```

Turn the knobs. Sound moves.

## Other binaries

The project includes several smaller test programs built during development:

- `sine` — sine wave through PortAudio (smoke test)
- `load` — load and print metadata for a WAV file
- `play_wav` — play a mono WAV through PortAudio
- `spatialize` — offline spatialization (renders to a stereo WAV at a fixed direction)
- `fft_compare` — verify FFT-based convolution matches direct convolution
- `streaming_test` — verify streaming overlap-add matches batch convolution
- `hrtf_test` — load and probe the HRTF dataset
- `interp_test` — verify HRTF interpolation correctness
- `serial_test` — read and print values from the Arduino

Each can be compiled by replacing the source filenames in the build command above.

## Architecture

```
                  Arduino ──► Serial Thread ──► atomic floats
                                                      │
                                                      ▼
mono WAV ──► distance ──► reverb ──► HRTF convolution (L) ──► left ear
                                  └► HRTF convolution (R) ──► right ear
                                       ▲
                              bilinear interpolation
                              across 4 nearest HRTFs
                              from 368-direction dataset
```

| Layer | File | Responsibility |
|-------|------|---------------|
| WAV I/O | `wav_loader.cpp`, `wav_writer.cpp` | Parse and write 16-bit PCM WAV files |
| HRTF dataset | `hrtf_loader.cpp` | Load 368 KEMAR HRTFs, time-domain and frequency-domain lookup, bilinear interpolation |
| Direct convolution | `convolve.cpp` | Reference implementation, used for correctness testing |
| FFT convolution | `fft_convolve.cpp` | Batch FFT-based convolution using FFTW |
| Streaming convolution | `streaming_convolver.cpp` | Overlap-add FFT convolution for real-time block processing |
| Distance modeling | `distance.cpp` | 1/r amplitude + one-pole air-absorption LPF |
| Reverb | `reverb.cpp` | Schroeder reverberator (4 combs + 2 all-passes) |
| Serial input | `serial_reader.cpp` | Windows Win32 COM port reader |
| Real-time main | `realtime_arduino.cpp` | Integrates everything: three threads, audio callback, atomic state |

## Known limitations

- **Front/back externalization is weak.** Generic HRTFs measured from a single mannequin produce strong interaural cues (timing and level differences) and therefore robust azimuth localization, but the spectral cues for elevation and front/back disambiguation are highly individual to each listener's outer ear geometry. Personalized HRTFs (requiring ear scanning, as in Apple's Spatial Audio) or head tracking via an IMU would address this. Both are out of scope for this implementation.
- **Reverb is single-channel before HRTF.** The reverberator runs on the mono signal before spatialization, meaning both ears receive the same reverb signal spatialized through the same HRTF. Real rooms have reverb that arrives from many directions; a more accurate system would convolve the reverb tail through an ambient or diffuse HRTF.
- **No early reflections.** The system models direct sound (HRTF) and late reverb (Schroeder) but lacks the discrete reflections that arrive between them, which contribute to the perception of room size.
- **Windows-only serial port code.** The serial reader uses the Win32 Communications API. Porting to POSIX termios for macOS/Linux is straightforward but not currently done.

## What I learned

This was my first real-time DSP project and my first substantial C++ codebase. The biggest lessons:

- **Real-time discipline.** The audio thread cannot allocate, cannot block, cannot wait for anything. Every buffer is pre-allocated; every cross-thread communication is lock-free. This constraint shaped almost every architectural decision.
- **The convolution theorem in practice.** Knowing that "FFT makes convolution fast" is different from implementing overlap-add correctly with a streaming carry-over buffer. The math and the engineering are separate skills.
- **Frequency-domain architecture.** Realizing that linear interpolation commutes with the FFT, and that you can therefore pre-transform every HRTF at startup and skip the FFT entirely in the audio thread, was the cleanest architectural insight in the project.
- **Generic HRTFs have a perceptual ceiling.** Front/back externalization is the known limitation of one-mannequin datasets. Naming that limitation honestly is more useful than trying to engineer around it.

## License

MIT (see LICENSE).

## Acknowledgments

- Bill Gardner and Keith Martin at the MIT Media Lab for measuring and releasing the KEMAR HRTF dataset in 1994.
- Manfred Schroeder for the 1962 reverberator design still used here essentially unchanged.
- The FFTW and PortAudio maintainers for libraries that make this kind of project possible on a student's timeline.

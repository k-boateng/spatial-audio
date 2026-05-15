#pragma once
#include <vector>

// FFT-based convolution. Functionally equivalent to convolve(), but
// uses FFTW under the hood. Significantly faster for medium-to-large inputs.
std::vector<float> fftConvolve(const std::vector<float>& input,
                               const std::vector<float>& impulse);
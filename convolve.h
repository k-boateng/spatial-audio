#pragma once
#include <vector>

// Time-domain convolution: y[n] = sum over k of h[k] * x[n-k]
// Produces an output of length input.size() + impulse.size() - 1.
std::vector<float> convolve(const std::vector<float>& input,
                            const std::vector<float>& impulse);
#include "convolve.h"

std::vector<float> convolve(const std::vector<float>& input,
                            const std::vector<float>& impulse) {
    const std::size_t N = input.size();
    const std::size_t M = impulse.size();
    const std::size_t outLen = N + M - 1;

    std::vector<float> output(outLen, 0.0f);

    // For each output sample
    for (std::size_t n = 0; n < outLen; n++) {
        float sum = 0.0f;

        // Find the valid range of k: we need 0 <= k < M and 0 <= n-k < N
        std::size_t kStart = (n >= N) ? (n - N + 1) : 0;
        std::size_t kEnd = (n + 1 < M) ? (n + 1) : M;

        for (std::size_t k = kStart; k < kEnd; k++) {
            sum += impulse[k] * input[n - k];
        }
        output[n] = sum;
    }

    return output;
}
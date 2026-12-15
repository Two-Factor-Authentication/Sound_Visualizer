#include "fft.hpp"
#include <cmath>

static constexpr float PI = 3.14159265358979f;

static bool is_power_of_two(int n)
{
    return n > 0 && (n & (n - 1)) == 0;
}

static inline std::complex<float> complex_multiply(
    const std::complex<float> &a, const std::complex<float> &b)
{
    const float c_real = a.real() * b.real() - a.imag() * b.imag();
    const float c_imag = a.real() * b.imag() + a.imag() * b.real();

    std::complex<float> c(c_real, c_imag);
    return c;
}

static inline std::complex<float> complex_multiply(
    const std::complex<float> &a, const float &b)
{
    const float c_real = a.real() * b;
    const float c_imag = a.imag() * b;

    std::complex<float> c(c_real, c_imag);
    return c;
}

// Precomputes rotations for the FFT
void Fft::build_twiddles()
{
    twiddles.resize(size / 2);
    for (size_t k = 0; k < twiddles.size(); k++)
    {
        float angle = (-2 * PI * (float)k) / (float)size;
        std::complex<float> twiddle = std::polar(1.f, angle);
        twiddles[k] = twiddle;
    }
    // Stores each stage's rotations together
    ordered_twiddles.clear();
    for (size_t len = 4; len <= size / 2; len *= 2)
    {
        size_t half = len / 2;
        size_t stride = size / len;
        for (size_t k = 0; k < half; k++)
        {
            ordered_twiddles.push_back(twiddles[k * stride]);
        }
    }
}

// Precomputes where each sample pair goes
void Fft::build_bit_reverse()
{
    const size_t half = size / 2;
    bit_reverse.resize(half);

    size_t j = 0;

    for (size_t i = 0; i < half; i++)
    {
        bit_reverse[i] = j;

        // Counts up starting at the highest bit
        size_t bit = half >> 1;
        while ((j & bit) != 0)
        {
            j ^= bit;   // Flips 1 to 0
            bit >>= 1;  // Moves one bit right
        }
        j |= bit;       // Flips 0 to 1
    }
}

void Fft::resize(int new_size)
{
    if (new_size == size || !is_power_of_two(new_size))
    { return; }
    size = new_size;
    build_twiddles();
    build_bit_reverse();
    packed_buf.resize(size / 2);
    spectrum.resize(size / 2 + 1);
}

void Fft::transform()
{
    if (size < 2)
    { return; }
    const size_t batch_size = packed_buf.size();

    // Four input samples need only one butterfly
    if (batch_size == 2)
    {
        for (size_t i = 0; i + 1 < batch_size; i += 2)
        {
            std::complex<float> u = packed_buf[i];
            std::complex<float> v = packed_buf[i + 1];
            packed_buf[i] = u + v;
            packed_buf[i + 1] = u - v;
        }
    }

    // Runs the first two stages without storing the intermediate results
    for (size_t i = 0; i + 3 < batch_size; i += 4)
    {
        std::complex<float> a = packed_buf[i];
        std::complex<float> b = packed_buf[i + 1];
        std::complex<float> c = packed_buf[i + 2];
        std::complex<float> d = packed_buf[i + 3];
        std::complex<float> ab_sum = a + b;
        std::complex<float> ab_diff = a - b;
        std::complex<float> cd_sum = c + d;
        std::complex<float> cd_diff = c - d;
        packed_buf[i] = ab_sum + cd_sum;
        packed_buf[i + 2] = ab_sum - cd_sum;
        std::complex<float> rotated_cd_diff = complex_multiply(cd_diff, ordered_twiddles[1]);
        packed_buf[i + 1] = ab_diff + rotated_cd_diff;
        packed_buf[i + 3] = ab_diff - rotated_cd_diff;
    }

    // Merges groups into bigger groups from length 8 onward
    size_t offset = 2;  // Skips the two rotations for length 4
    for (size_t len = 8; len <= batch_size; len *= 2)
    {
        size_t half = len / 2;
        const auto* stage_twiddles = ordered_twiddles.data() + offset;

        for (size_t i = 0; i < batch_size; i += len)
        {
            // Pairs each value with the one in the same spot in the other half
            for (size_t k = 0; k < half; k++)
            {
                std::complex<float> twiddle = stage_twiddles[k];

                std::complex<float> u = packed_buf[i + k];
                std::complex<float> v = complex_multiply(packed_buf[i + k + half], twiddle);

                // Stores the sum in the first half and the difference in the second
                packed_buf[i + k] = u + v;
                packed_buf[i + k + half] = u - v;

            }
        }
        offset += half;
    }

    // DC adds the even and odd sample sums
    spectrum[0].real(packed_buf[0].real() + packed_buf[0].imag());
    spectrum[0].imag(0);
    // Nyquist subtracts the odd sum from the even sum
    spectrum[batch_size].real(packed_buf[0].real() - packed_buf[0].imag());
    spectrum[batch_size].imag(0);

    // Reconstructs the middle bins from mirrored pairs
    for (size_t l = 1; l < batch_size; l++)
    {
        std::complex<float> a = packed_buf[l];
        std::complex<float> b = std::conj(packed_buf[batch_size - l]);
        std::complex<float> even = complex_multiply((a + b), 0.5f);
        std::complex<float> odd = complex_multiply((a - b), std::complex(0.0f, -0.5f));
        even += complex_multiply(odd, twiddles[l]);
        spectrum[l] = even;
    }
}

const std::vector<std::complex<float>> &Fft::get_buffer() const
{
    return spectrum;
}

#pragma once
#include <vector>
#include <complex>
#include <cstdint>

class Fft {
private:
    int size = 0;

    std::vector<std::complex<float>> twiddles;
    std::vector<std::complex<float>> ordered_twiddles;
    std::vector<uint32_t> bit_reverse;
    std::vector<std::complex<float>> packed_buf;
    std::vector<std::complex<float>> spectrum;

    void build_twiddles();
    void build_bit_reverse();

public:
    void resize(int new_size);
    
    void set_sample(int index, float sample)
    {
        int pair_index = index / 2;
        int packed_index = bit_reverse[pair_index];
        if (index % 2 == 0)
        {
            packed_buf[packed_index].real(sample);
        } else {
            packed_buf[packed_index].imag(sample);
        }
    }

    void set_pair(int pair_index, float even_sample, float odd_sample)
    {
        int packed_index = bit_reverse[pair_index];
        packed_buf[packed_index].real(even_sample);
        packed_buf[packed_index].imag(odd_sample);
    }

    void transform();

    const std::vector<std::complex<float>> &get_buffer() const;
};
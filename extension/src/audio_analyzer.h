#pragma once
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/audio_effect_capture.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include "fft.hpp"
#include <array>
#include <vector>
#include <complex>
#include <cstdint>

using namespace godot;

// Features measured during one analysis hop
struct AudioFeatures
{
    double timestamp = 0.0; // Seconds of processed audio

    bool silent = true;
    float rms = 0.f;
    float loudness = 0.f;
    float envelope = 0.f;
    float envelope_slope = 0.f;
    float centroid = 0.f;
    float spread = 0.f;
    float flux = 0.f;
    float normalized_flux = 0.f;

    float bass = 0.f;
    float mid = 0.f;
    float treble = 0.f;
};

// Benchmarking tools
struct TimingStats
{
    int sample_count = 0;
    float smoothed_time = 0;  // us
    float max_time = 0;       // us
};

class AudioAnalyzer : public Node {
    GDCLASS(AudioAnalyzer, Node)

private:
    // Window holds this many hops
    static constexpr int HOP_DIVISOR = 4;

    // Capture
    String bus_name = "Music";
    Ref<AudioEffectCapture> capture;
    float sample_rate = 0.f;    // Hz

    // Settings
    float db_floor = -60.f; // Level in dB that counts as silence
    int window_size = 2048; // Samples per FFT, always a power of two

    // Input samples
    std::vector<float> pending;             // Mono samples waiting for the next hop
    std::vector<float> window;              // Newest window_size mono samples, oldest first
    std::vector<float> hann_coefficients;   // Weights that fade the window edges to 0
    uint64_t processed_samples = 0;         // Total samples advanced through hops

    // Window energy
    std::array<double, HOP_DIVISOR> hop_energies = {}; // Sum of squared samples per hop
    size_t next_energy_slot = 0;

    // Spectrum history
    Fft fft;
    std::vector<float> magnitudes;          // Strength of each frequency bin (first half)
    std::vector<float> previous_magnitudes;
    float previous_magnitude_sum = 0.f;
    bool has_previous_spectrum = false;
    float spectrum_scale = 1.f;             // Counteracts window_size and hann smoothing for accurate magnitude

    // Levels
    float peak = 0.f;
    float rms = 0.f;
    float loudness = 0.f;
    float bass = 0.f;
    float mid = 0.f;
    float treble = 0.f;
    float envelope = 0.f;
    float envelope_slope = 0.f;

    // Spectral features
    float centroid = 0.f;   // Hz
    float spread = 0.f;     // Hz
    float flux = 0.f;
    float normalized_flux = 0.f;

    // Feature queue
    class FeatureQueue
    {
    public:
        FeatureQueue();
        void push(const AudioFeatures &frame);
        void clear();
        size_t size() const { return count; }
        const AudioFeatures &operator[](size_t index) const;

    private:
        std::vector<AudioFeatures> frames;  // Features waiting to be consumed
        size_t head = 0;                    // Oldest unread frame
        size_t count = 0;                   // Unread frames
    };

    FeatureQueue feature_frames;

    // Timing
    struct HopReport
    {
        int updates = 0;
        int total_hops = 0;
        int max_hops = 0;
    };

    HopReport hop_report;
    TimingStats update_timing;
    TimingStats hop_timing;

    TimingStats windowing_timing;
    TimingStats fft_timing;
    TimingStats magnitude_timing;
    TimingStats centroid_timing;
    TimingStats spread_timing;
    TimingStats flux_timing;

    // Audio capture
    void find_capture();
    void queue_samples(const PackedVector2Array &frames);

    // Sample processing
    void advance_window(size_t offset);
    int process_hops();
    void process_hop(size_t offset, size_t hop);

    // Spectrum and features
    void compute_spectrum();
    void update_centroid_spread_and_bands(float magnitude_sum);
    int hz_to_bin(float freq) const;
    float band_level(float low_freq, float high_freq) const;
    void store_features();
    void update_envelope();

    // Buffer management and precomputation
    void resize_buffers();
    void reset_state();
    void build_hann();

protected:
    static void _bind_methods();
    void _validate_property(PropertyInfo &p_property) const;

public:
    // Lifecycle
    AudioAnalyzer();
    void _ready() override;
    void _process(double delta) override;

    // Settings
    void set_bus_name(const String &n);
    String get_bus_name() const { return bus_name; }

    void set_db_floor(float value);
    float get_db_floor() const { return db_floor; }

    void set_window_size(int size);
    int get_window_size() const { return window_size; }
    int hop_size() const;

    // Levels
    bool is_silent() const { return loudness <= 0.f; }
    float get_peak() const { return peak; }
    float get_rms() const { return rms; }
    float get_loudness() const { return loudness; }
    float get_envelope() const { return envelope; }
    float get_envelope_slope() const { return envelope_slope; }
    float get_bass() const { return bass; }
    float get_mid() const { return mid; }
    float get_treble() const { return treble; }

    // Spectrum
    float get_centroid() const { return centroid; }
    PackedFloat32Array get_magnitudes() const;
    float get_spread() const { return spread; }
    float get_flux() const { return flux; }
    float get_normalized_flux() const { return normalized_flux; }

    // Width of one frequency bin in Hz 
    float get_bin_hz() const { return sample_rate / window_size; }

    // Feature frames
    Array consume_feature_frames();

    // Timing
    Dictionary get_profiling_stats() const;
    void reset_report_peaks();
};

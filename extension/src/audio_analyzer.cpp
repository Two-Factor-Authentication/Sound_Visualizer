#include "audio_analyzer.h"
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/audio_server.hpp>
#include <godot_cpp/core/property_info.hpp>
#include <godot_cpp/variant/dictionary.hpp>

#include <cmath>
#include <algorithm>
#include <complex>
#include <cstring>
#include <vector>
#include <utility>
#include <chrono>
#include <type_traits>

// Maximum number of unconsumed feature frames
static constexpr size_t MAX_FEATURE_FRAMES = 512;

// Envelope follower time constants in seconds
static constexpr float ENVELOPE_ATTACK = 0.015f;
static constexpr float ENVELOPE_RELEASE = 0.100f;

// Smallest audio level used before log10 to avoid -inf
static constexpr float MIN_LEVEL = 1e-6f;
static constexpr float MIN_POWER = MIN_LEVEL * MIN_LEVEL;
static constexpr float PI = 3.14159265358979f;

// Band edges in Hz
static constexpr float BASS_LOW_HZ = 20.f;
static constexpr float BASS_HIGH_HZ = 250.f;
static constexpr float MID_LOW_HZ = BASS_HIGH_HZ;
static constexpr float MID_HIGH_HZ = 4000.f;
static constexpr float TREBLE_LOW_HZ = MID_HIGH_HZ;
static constexpr float TREBLE_HIGH_HZ = 16000.f;

// How fast the running average follows new measurements
static constexpr float TIMING_SMOOTHING = 0.05f;

// ============================================================
// Benchmarking
// ============================================================

// Keeps a smoothed time and the slowest sample
static void record_timing(TimingStats &stats, std::chrono::steady_clock::duration elapsed)
{
    const float elapsed_us = std::chrono::duration<float, std::micro>(elapsed).count();

    // Starts the average at the first sample
    if (stats.sample_count == 0)
    {
        stats.smoothed_time = elapsed_us;
    }
    else
    {
        stats.smoothed_time += (elapsed_us - stats.smoothed_time) * TIMING_SMOOTHING;
    }
    stats.max_time = std::max(stats.max_time, elapsed_us);
    ++stats.sample_count;
}

// Times one calculation and returns its result when it has one
template <typename T>
static auto measure_time(TimingStats &stats, T calculate)
{
    const auto start = std::chrono::steady_clock::now();
    if constexpr (std::is_void_v<decltype(calculate())>)
    {
        calculate();
        record_timing(stats, std::chrono::steady_clock::now() - start);
    }
    else
    {
        const auto result = calculate();
        record_timing(stats, std::chrono::steady_clock::now() - start);
        return result;
    }
}

// ============================================================
// DSP helpers
// ============================================================

// Averages left and right
static float stereo_to_mono(Vector2 s)
{
    return (s.x + s.y) / 2;
}

// dB -> 0...1
static float normalize_db(float db, float db_floor)
{
    return std::clamp((db - db_floor) / -db_floor, 0.f, 1.f);
}

// Loudest mono sample in the batch
static float calculate_peak(const std::vector<float> &samples, const size_t &first_sample)
{
    float frame_max = 0.f;

    for (size_t i = first_sample; i < samples.size(); i++)
    {
        frame_max = std::max(frame_max, std::abs(samples[i]));
    }

    return frame_max;
}

// Overall level of the window 0...1
static float calculate_loudness(float level_rms, float db_floor)
{
    float level_dB = 20 * std::log10(std::max(level_rms, MIN_LEVEL));
    float level_normalized = normalize_db(level_dB, db_floor);

    return level_normalized;
}

// Sums power over bins [first_bin, last_bin)
static float sum_of_bins(const std::vector<float> &magnitudes, int first_bin, int last_bin)
{
    float sum = 0;
    int end = std::min(last_bin, (int)magnitudes.size());
    for (int k = first_bin; k < end; k++)
    {
        sum += magnitudes[k] * magnitudes[k];
    }
    return sum;
}

// Average frequency weighted by each bin's strength
static float spectral_centroid(const std::vector<float> &magnitudes, float bin_hz, float total_magnitude)
{
    float weighted_freq_sum = 0.f;
    for (size_t k = 1; k < magnitudes.size(); k++)
    {
        float bin_freq = k * bin_hz;
        weighted_freq_sum += bin_freq * magnitudes[k];
    }
    if ( total_magnitude <= MIN_LEVEL ) { return 0;}
    return weighted_freq_sum / total_magnitude;
}

static float spectral_spread(const std::vector<float> &magnitudes, float bin_hz, float centroid, float total_magnitude)
{
    float weighted_squared_diff_sum = 0.f;
    for (size_t k = 1; k < magnitudes.size(); k++)
    {
        float bin_freq = k * bin_hz;
        float diff = bin_freq - centroid;
        weighted_squared_diff_sum += diff * diff * magnitudes[k];
    }
    if (total_magnitude <= MIN_LEVEL) { return 0.f; }
    float spread = std::sqrt(weighted_squared_diff_sum / total_magnitude);
    return spread;
}

static float spectral_flux(const std::vector<float> &magnitudes, const std::vector<float> &previous_magnitudes)
{
    float flux = 0.f;

    for (size_t k = 1; k < magnitudes.size(); k++)
    {
        float diff = magnitudes[k] - previous_magnitudes[k];
        flux += std::max(diff, 0.f);
    }

    return flux;
}

struct FluxResults
{
    float raw_flux = 0.f;
    float normalized_flux = 0.f;
};

static FluxResults spectral_fluxes(const std::vector<float> &magnitudes, const std::vector<float> &previous_magnitudes, float total_magnitude, float previous_total_magnitude)
{
    FluxResults FR;
    if (total_magnitude <= MIN_LEVEL || previous_total_magnitude <= MIN_LEVEL)
    {
        FR.raw_flux = spectral_flux(magnitudes, previous_magnitudes);
    } else {
        for (size_t k = 1; k < magnitudes.size(); k++)
        {
            float current = magnitudes[k];
            float previous = previous_magnitudes[k];
            float norm_current = current / total_magnitude;
            float norm_previous = previous / previous_total_magnitude;
            float diff = current - previous;
            float norm_diff = norm_current - norm_previous;
            FR.raw_flux += std::max(diff, 0.f);
            FR.normalized_flux += std::max(norm_diff, 0.f);
        }
    }
    return FR;
}

// ============================================================
// Godot integration
// ============================================================

void AudioAnalyzer::_bind_methods()
{
    // Diagnostics
    ClassDB::bind_method(D_METHOD("get_profiling_stats"), &AudioAnalyzer::get_profiling_stats);
    ClassDB::bind_method(D_METHOD("reset_report_peaks"), &AudioAnalyzer::reset_report_peaks);

    // Properties
    ClassDB::bind_method(D_METHOD("set_bus_name", "name"), &AudioAnalyzer::set_bus_name);
    ClassDB::bind_method(D_METHOD("get_bus_name"), &AudioAnalyzer::get_bus_name);
    ADD_PROPERTY(
        PropertyInfo(Variant::STRING, "bus_name"),
        "set_bus_name", "get_bus_name");

    ClassDB::bind_method(D_METHOD("set_window_size", "size"), &AudioAnalyzer::set_window_size);
    ClassDB::bind_method(D_METHOD("get_window_size"), &AudioAnalyzer::get_window_size);
    ADD_PROPERTY(
        PropertyInfo(Variant::INT, "window_size", PROPERTY_HINT_ENUM, "512:512,1024:1024,2048:2048,4096:4096,8192:8192"),
        "set_window_size", "get_window_size");

    ClassDB::bind_method(D_METHOD("set_db_floor", "db"), &AudioAnalyzer::set_db_floor);
    ClassDB::bind_method(D_METHOD("get_db_floor"), &AudioAnalyzer::get_db_floor);
    ADD_PROPERTY(
        PropertyInfo(Variant::FLOAT, "db_floor", PROPERTY_HINT_RANGE, "-100,-10,1,suffix:dB"),
        "set_db_floor", "get_db_floor");
    
    // Levels
    ClassDB::bind_method(D_METHOD("get_loudness"), &AudioAnalyzer::get_loudness);
    ClassDB::bind_method(D_METHOD("get_envelope"), &AudioAnalyzer::get_envelope);
    ClassDB::bind_method(D_METHOD("get_envelope_slope"), &AudioAnalyzer::get_envelope_slope);
    ClassDB::bind_method(D_METHOD("get_rms"), &AudioAnalyzer::get_rms);
    ClassDB::bind_method(D_METHOD("get_peak"), &AudioAnalyzer::get_peak);
    ClassDB::bind_method(D_METHOD("is_silent"), &AudioAnalyzer::is_silent);

    // Spectrum
    ClassDB::bind_method(D_METHOD("get_magnitudes"), &AudioAnalyzer::get_magnitudes);
    ClassDB::bind_method(D_METHOD("get_bin_hz"), &AudioAnalyzer::get_bin_hz);
    ClassDB::bind_method(D_METHOD("get_centroid"), &AudioAnalyzer::get_centroid);
    ClassDB::bind_method(D_METHOD("get_spread"), &AudioAnalyzer::get_spread);
    ClassDB::bind_method(D_METHOD("get_flux"), &AudioAnalyzer::get_flux);
    ClassDB::bind_method(D_METHOD("get_normalized_flux"), &AudioAnalyzer::get_normalized_flux);
    
    // Bands
    ClassDB::bind_method(D_METHOD("get_bass"), &AudioAnalyzer::get_bass);
    ClassDB::bind_method(D_METHOD("get_mid"), &AudioAnalyzer::get_mid);
    ClassDB::bind_method(D_METHOD("get_treble"), &AudioAnalyzer::get_treble);

    // Feature frames
    ClassDB::bind_method(D_METHOD("consume_feature_frames"), &AudioAnalyzer::consume_feature_frames);
}

void AudioAnalyzer::_validate_property(PropertyInfo &p_property) const
{
    if (p_property.name == StringName("bus_name"))
    {
        // Checks AudioServer instance
        AudioServer *as = AudioServer::get_singleton();
        if (as == nullptr)
        {
            return;
        }

        // Creates bus list
        String options;
        int bus_count = as->get_bus_count();
        for (int i = 0; i < bus_count; i++)
        {
            if (i > 0)
            {
                options += ",";
            }
            options += as->get_bus_name(i);
        }

        // Applies bus list as enum hint
        p_property.hint = PROPERTY_HINT_ENUM;
        p_property.hint_string = options;
    }
}

// ============================================================
// Lifecycle
// ============================================================

AudioAnalyzer::AudioAnalyzer()
{
    resize_buffers();
    feature_frames.resize(MAX_FEATURE_FRAMES);
}

void AudioAnalyzer::_ready()
{
    // Stops if the audio server isn't available
    AudioServer *as = AudioServer::get_singleton();
    if (as == nullptr)
    { return; }

    // Refreshes Inspector bus dropdown when buses change in editor
    if (Engine::get_singleton()->is_editor_hint())
    {
            // Avoids duplicate connections if _ready runs again
            Callable cb(this, "notify_property_list_changed");
            if (!as->is_connected("bus_layout_changed", cb))
            {
                as->connect("bus_layout_changed", cb);
            }
    }
    sample_rate = as->get_mix_rate();
}

void AudioAnalyzer::_process(double delta)
{
    // Skip in the editor
    if (Engine::get_singleton()->is_editor_hint())
    {
        return;
    }

    // Finds audio capture
    if (capture.is_null())
    {
        find_capture();
        if (capture.is_null())
        {
            return;
        }
    }

    // Gets frames
    int waiting = capture->get_frames_available();
    if (waiting == 0)
    {
        return;
    }
    PackedVector2Array frames = capture->get_buffer(waiting);

    // Times the analysis after fetching the audio
    const int hops = measure_time(update_timing, [this, &frames] {
        // Queues the new samples, the window advances in hops
        const size_t first_new_sample = pending.size();
        queue_samples(frames);

        // Peak
        peak = calculate_peak(pending, first_new_sample);

        // Processes all full hops of queued samples
        return process_hops();
    });

    ++hop_report.updates;
    hop_report.total_hops += hops;
    hop_report.max_hops = std::max(hop_report.max_hops, hops);
}

// ============================================================
// Public API
// ============================================================

// Builds and sends the timing stats
Dictionary AudioAnalyzer::get_profiling_stats() const
{
    Dictionary report;
    const auto add_stage = [&report](const char *name, const TimingStats &stats) {
        Dictionary stage;
        stage["sample_count"] = stats.sample_count;
        stage["smoothed_us"] = stats.smoothed_time;
        stage["max_us"] = stats.max_time;
        report[name] = stage;
    };

    add_stage("update", update_timing);
    add_stage("hop", hop_timing);
    add_stage("windowing", windowing_timing);
    add_stage("fft", fft_timing);
    add_stage("magnitudes", magnitude_timing);
    add_stage("centroid", centroid_timing);
    add_stage("spread", spread_timing);
    add_stage("flux", flux_timing);
    report["avg_hops"] = hop_report.updates > 0
        ? static_cast<double>(hop_report.total_hops) / hop_report.updates
        : 0.0;
    report["max_hops"] = hop_report.max_hops;
    return report;
}

// Clears the peaks and hop counts after each report
void AudioAnalyzer::reset_report_peaks()
{
    update_timing.max_time = 0.f;
    hop_timing.max_time = 0.f;
    hop_report = {};
}

void AudioAnalyzer::set_bus_name(const String &n)
{
    // Ignores redundant bus changes
    if (bus_name == n)
    {
        return;
    }

    // Clears cached capture and stale audio values
    bus_name = n;
    capture.unref();
    reset_state();
}

void AudioAnalyzer::set_db_floor(float value)
{
    ERR_FAIL_COND_MSG(!(value >= -100.f && value <= -10.f),
                      "db_floor must be between -100 and -10 dB.");
    db_floor = value;
}

void AudioAnalyzer::set_window_size(int size)
{
    if (size == window_size) { return; }
    bool in_range = size >= 512 && size <= 8192;
    bool power_of_two = size > 0 && (size & (size - 1)) == 0;

    ERR_FAIL_COND_MSG(!in_range || !power_of_two,
                      "window_size must be a power of two between 512 and 8192.");

    window_size = size;
    resize_buffers();
}

// Copies into Godot array (Godot doesnt support c++ type vectors)
PackedFloat32Array AudioAnalyzer::get_magnitudes() const
{
    PackedFloat32Array PF32A_magnitudes;
    PF32A_magnitudes.resize(magnitudes.size());
    for (size_t i = 0; i < magnitudes.size(); i++)
    {
        PF32A_magnitudes[i] = magnitudes[i];
    }
    return PF32A_magnitudes;
}

// Samples the window advances per spectrum
int AudioAnalyzer::hop_size() const
{
    return window_size / HOP_DIVISOR;
}

// Returns all queued feature frames and clears the buffer
Array AudioAnalyzer::consume_feature_frames()
{
    Array frames;
    frames.resize(feature_count);
    size_t feature_size = feature_frames.size();

    for (size_t i = 0; i < feature_count; i++)
    {
        size_t read_slot = (feature_head + i) % feature_size;
        const AudioFeatures &frame = feature_frames[read_slot];

        Dictionary data;
        data["timestamp"] = frame.timestamp;
        data["silent"] = frame.silent;
        data["rms"] = frame.rms;
        data["loudness"] = frame.loudness;
        data["envelope"] = frame.envelope;
        data["envelope_slope"] = frame.envelope_slope;
        data["centroid"] = frame.centroid;
        data["spread"] = frame.spread;
        data["flux"] = frame.flux;
        data["normalized_flux"] = frame.normalized_flux;
        data["bass"] = frame.bass;
        data["mid"] = frame.mid;
        data["treble"] = frame.treble;

        frames[i] = data;
    }

    feature_head = 0;
    feature_count = 0;
    return frames;
}

// ============================================================
// Audio capture
// ============================================================

// Looks for AudioEffectCapture on the bus
void AudioAnalyzer::find_capture()
{
    AudioServer *as = AudioServer::get_singleton();
    int bus = as->get_bus_index(bus_name);
    if (bus < 0)
    {
        return;
    }
    int effect_count = as->get_bus_effect_count(bus);
    for (int i = 0; i < effect_count; i++)
    {
        Ref<AudioEffectCapture> c = as->get_bus_effect(bus, i);
        if (c.is_valid())
        {
            capture = c;
            break;
        }
    }
}

// Adds the new mono samples to the end of the queue
void AudioAnalyzer::queue_samples(const PackedVector2Array &frames)
{
    int frame_count = frames.size();
    if (frame_count == 0) { return; }
    const Vector2* samples = frames.ptr();
    pending.reserve(pending.size() + frame_count);
    for (int i = 0; i < frame_count; i++)
    {
        pending.push_back(stereo_to_mono(samples[i]));
    }
}

// ============================================================
// Sample processing
// ============================================================

// Slides the window forward by one hop, taking new samples from pending starting at offset
void AudioAnalyzer::advance_window(size_t offset)
{
    int hop = hop_size();
    int kept = window_size - hop;
    float* window_samples = window.data();
    const float* incoming = pending.data() + offset;

    // Shifts old samples back
    std::memmove(window_samples, window_samples + hop, kept * sizeof(float));

    // Appends the next hop of queued samples
    std::memcpy(window_samples + kept, incoming, hop * sizeof(float));

    double sum_of_squares = 0.f;
    for (int i = 0; i < hop; i++)
    {
        double sample = incoming[i];
        sum_of_squares += sample * sample;
    }
    hop_energies[next_energy_slot] = sum_of_squares;
    next_energy_slot++;
    next_energy_slot = next_energy_slot % hop_energies.size();
}

// Runs one spectrum per full hop and returns how many ran
int AudioAnalyzer::process_hops()
{
    size_t offset = 0;
    size_t hop = hop_size();
    int hops_processed = 0;

    while ( offset + hop <= pending.size())
    {
        measure_time(hop_timing, [this, offset, hop] {
            advance_window(offset);
            magnitudes.swap(previous_magnitudes);
            compute_spectrum();

            float magnitude_sum = 0;
            for (size_t k = 1; k < magnitudes.size(); k++)
            {
                magnitude_sum += magnitudes[k];
            }

            // Quiet hops still save their spectrum for the next hop
            double hop_energy_sum = 0;
            for (double hop_energy : hop_energies) { hop_energy_sum += hop_energy; }
            rms = static_cast<float>(std::sqrt(hop_energy_sum / window_size));
            loudness = calculate_loudness(rms, db_floor);
            if (has_previous_spectrum && loudness > 0.f)
            {
                const auto flux_results = measure_time(flux_timing, [this, magnitude_sum] {
                    return spectral_fluxes(magnitudes, previous_magnitudes, magnitude_sum, previous_magnitude_sum);
                });
                flux = flux_results.raw_flux;
                normalized_flux = flux_results.normalized_flux;
            }
            else
            {
                flux = 0.f;
                normalized_flux = 0.f;
            }

            // Updates and stores features for every spectrum
            update_features(magnitude_sum);
            update_envelope();
            processed_samples += hop;
            store_features();

            previous_magnitude_sum = magnitude_sum;
            has_previous_spectrum = true;
        });
        offset += hop;
        ++hops_processed;
    }
    pending.erase(pending.begin(), pending.begin() + offset);
    return hops_processed;
}

// ============================================================
// Spectrum and features
// ============================================================

// Window, FFT and magnitudes for the current window
void AudioAnalyzer::compute_spectrum()
{
    // Applies Hann window and packs samples in pairs
    measure_time(windowing_timing, [this] {
        for (int pair_index = 0; pair_index < window_size / 2; pair_index++)
        {
            int i = pair_index * 2;
            const float even_sample = window[i] * hann_coefficients[i];
            const float odd_sample = window[i + 1] * hann_coefficients[i + 1];
            fft.set_pair(pair_index, even_sample, odd_sample);
        }
    });

    // Turns samples into frequency bins
    measure_time(fft_timing, [this] {
        fft.transform();
    });

    // Keeps first half only (mirror of second half)
    measure_time(magnitude_timing, [this] {
        const auto &spectrum = fft.get_buffer();
        for (int k = 0; k < window_size / 2; k++)
        {
            const float real = spectrum[k].real();
            const float imag = spectrum[k].imag();
            const float magnitude = std::sqrt(real * real + imag * imag);
            // Bin k is at k * sample_rate / window_size Hz
            magnitudes[k] = magnitude * spectrum_scale;
        }
    });
}

// Updates centroid, spread and band levels
void AudioAnalyzer::update_features(float magnitude_sum)
{
    // Spectral calculations
    if (loudness > 0.f)
    {
        float bin_hz = get_bin_hz();
        centroid = measure_time(centroid_timing, [this, bin_hz, magnitude_sum] {
            return spectral_centroid(magnitudes, bin_hz, magnitude_sum);
        });
        spread = measure_time(spread_timing, [this, bin_hz, magnitude_sum] {
            return spectral_spread(magnitudes, bin_hz, centroid, magnitude_sum);
        });
    }
    else
    {
        centroid = 0.f;
        spread = 0.f;
    }

    // Band levels
    bass = band_level(BASS_LOW_HZ, BASS_HIGH_HZ);
    mid = band_level(MID_LOW_HZ, MID_HIGH_HZ);
    treble = band_level(TREBLE_LOW_HZ, TREBLE_HIGH_HZ);
}

// Tracks changes in amplitude over time
void AudioAnalyzer::update_envelope()
{
    float dt = (float)hop_size() / sample_rate;
    float previous_envelope = envelope;

    // Reacts faster to attacks than to decaying sounds
    float time_constant = rms > envelope ? ENVELOPE_ATTACK : ENVELOPE_RELEASE;

    // Accounts for the time between hops so smoothing doesn't depend on hop size
    float weight = 1.f - std::exp(-dt / time_constant);
    envelope += (rms - envelope) * weight;

    // Positive when sound gets louder, negative when it gets quieter
    envelope_slope = (envelope - previous_envelope) / dt;
}

// Stores the features of the current analysis hop
void AudioAnalyzer::store_features()
{
    AudioFeatures frame;

    frame.timestamp = (double)processed_samples / sample_rate;
    frame.silent = is_silent();
    frame.rms = rms;
    frame.loudness = loudness;
    frame.envelope = envelope;
    frame.envelope_slope = envelope_slope;
    frame.centroid = centroid;
    frame.spread = spread;
    frame.flux = flux;
    frame.normalized_flux = normalized_flux;

    frame.bass = bass;
    frame.mid = mid;
    frame.treble = treble;

    size_t write_slot = (feature_head + feature_count) % feature_frames.size();

    feature_frames[write_slot] = frame;
    if (feature_count < feature_frames.size())
    {
        feature_count++;
    } else {
        feature_head = (feature_head + 1) % feature_frames.size();
    }
}

// Converts a frequency to its nearest bin
int AudioAnalyzer::hz_to_bin(float freq) const
{
    if (sample_rate <= 0) { return 1;}
    float bin_width = get_bin_hz();
    int max_bin = window_size / 2 - 1;
    int bin = std::lround(freq / bin_width);
    return std::clamp(bin, 1, max_bin);
}

// Level of one frequency band 0...1
float AudioAnalyzer::band_level(float low_freq, float high_freq) const
{
    int low_bin = hz_to_bin(low_freq);
    int high_bin = hz_to_bin(high_freq);
    float sum = sum_of_bins(magnitudes, low_bin, high_bin);
    float level_db = 10 * std::log10(std::max(sum, MIN_POWER));
    float normalized_db = normalize_db(level_db, db_floor);
    return normalized_db;
}

// ============================================================
// Buffer management and precomputation
// ============================================================

// Resizes everything that depends on window_size
void AudioAnalyzer::resize_buffers()
{
    build_hann();
    fft.resize(window_size);
    magnitudes.resize(window_size / 2);
    previous_magnitudes.resize(window_size / 2);
    window.assign(window_size, 0.f); // Window restarts as silence

    reset_state();
}

// Clears cache and results
void AudioAnalyzer::reset_state()
{
    peak = 0.f;
    rms = 0.f;
    loudness = 0.f;
    envelope = 0.f;
    envelope_slope = 0.f;
    bass = 0.f;
    mid = 0.f;
    treble = 0.f;

    centroid = 0.f;
    spread = 0.f;
    flux = 0.f;
    normalized_flux = 0.f;
    has_previous_spectrum = false;

    pending.clear();
    feature_head = 0;
    feature_count = 0;
    processed_samples = 0;

    previous_magnitude_sum = 0.f;
    hop_energies = {};
    next_energy_slot = 0;
    std::fill(previous_magnitudes.begin(), previous_magnitudes.end(), 0.f);
    std::fill(magnitudes.begin(), magnitudes.end(), 0.f);
    std::fill(window.begin(), window.end(), 0.f);

    // Restarts the timing measurement
    hop_report = {};
    update_timing = {};
    hop_timing = {};
    windowing_timing = {};
    fft_timing = {};
    magnitude_timing = {};
    centroid_timing = {};
    spread_timing = {};
    flux_timing = {};
}

// Hann window, smooths samples to 0 at both edges
void AudioAnalyzer::build_hann()
{
    hann_coefficients.resize(window_size);
    float sum = 0.f;

    for (int i = 0; i < window_size; i++)
    {
        hann_coefficients[i] = 0.5f * (1 - std::cos(2 * PI * (float)i / (window_size - 1)));
        sum += hann_coefficients[i];
    }

    // Hann shrinks the signal, this brings magnitudes back
    if (sum > 0) 
    {
        spectrum_scale = 2 / sum;
    }
}

#include "audio_analyzer.h"
#include <godot_cpp/classes/audio_server.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/property_info.hpp>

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

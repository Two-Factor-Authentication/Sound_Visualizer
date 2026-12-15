extends Node

@onready var analyzer = $AudioAnalyzer

func round_to_dec(num, digit):
	return round(num * pow(10.0, digit)) / pow(10.0, digit)

func _ready():
	print("Starting...")

var frames_passed := 0

func print_benchmark():
	frames_passed += 1
	if frames_passed >= 60:
		frames_passed = 0
		var stats: Dictionary = analyzer.get_profiling_stats()
		print("Update (us/update): smoothed %.0f | max %.0f | avg hops %.1f | max hops %d" % [
			stats["update"]["smoothed_us"],
			stats["update"]["max_us"],
			stats["avg_hops"],
			stats["max_hops"]
		])
		print("Hop (us/hop): smoothed %.0f | max %.0f" % [
			stats["hop"]["smoothed_us"],
			stats["hop"]["max_us"]
		])
		print("Spectrum (us/hop): windowing %.2f | FFT %.2f | magnitudes %.2f" % [
			stats["windowing"]["smoothed_us"],
			stats["fft"]["smoothed_us"],
			stats["magnitudes"]["smoothed_us"]
		])
		print("Spectral (us/call): centroid %.2f | spread %.2f | flux %.2f\n" % [
			stats["centroid"]["smoothed_us"],
			stats["spread"]["smoothed_us"],
			stats["flux"]["smoothed_us"]
		])
		analyzer.reset_report_peaks()

func print_levels():
	print("\nPeak: ", round_to_dec(analyzer.get_peak(), 3), "	Loudness: ", round_to_dec(analyzer.get_loudness(), 3))
	print("Bass: ", round_to_dec(analyzer.get_bass(), 3), "	Mid: ", round_to_dec(analyzer.get_mid(), 3), "	Treble: ", round_to_dec(analyzer.get_treble(), 3))
	print("Centroid: %5d Hz    Spread: %5d Hz    Flux: %7.4f" % [
	int(analyzer.get_centroid()),
	int(analyzer.get_spread()),
	analyzer.get_flux()
])

func _process(_dt):
	print_benchmark()
	#print_levels()
	AudioValueManager.update_audio_values(round_to_dec(analyzer.get_loudness(), 3),
	round_to_dec(analyzer.get_peak(), 3), round_to_dec(analyzer.get_treble(), 3), round_to_dec(analyzer.get_mid(), 3),
	round_to_dec(analyzer.get_bass(), 3), int(analyzer.get_centroid()), int(analyzer.get_spread()),
	round_to_dec(analyzer.get_flux(), 3), round_to_dec(analyzer.get_normalized_flux(), 3),
	round_to_dec(analyzer.get_rms(), 3),
	round_to_dec(analyzer.get_envelope(), 3), round_to_dec(analyzer.get_envelope_slope(), 3),
	analyzer.is_silent())
	
	

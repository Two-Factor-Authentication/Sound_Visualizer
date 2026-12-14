extends Node

var loudness: float = 0.0
var peak: float = 0.0
var rms: float = 0.0
var envelope: float = 0.0
var envelope_slope: float = 0.0
var	is_silent: bool = true


var bass: float = 0.0
var mid: float = 0.0
var treble: float = 0.0

var centroid: int = 0
var spread: int = 0
var flux: float = 0.0
var norm_flux: float = 0.0


func update_audio_values(new_loudness: float, new_peak: float, new_bass: float,
new_mid: float, new_treble: float, new_centroid: int
, new_spread: int, new_flux: float, new_norm_flux:float,
new_rms:float, new_envelope: float, new_envelope_slope:float, new_is_silent: bool) -> void:
	
	loudness = new_loudness
	peak = new_peak
	bass = new_bass
	mid = new_mid
	treble = new_treble
	centroid = new_centroid
	spread = new_spread
	flux = new_flux
	norm_flux = new_norm_flux
	rms = new_rms
	envelope = new_envelope
	envelope_slope = new_envelope_slope
	is_silent = new_is_silent

	update_shader_parameters()


func update_shader_parameters() -> void:
	RenderingServer.global_shader_parameter_set("current_loudness", loudness)
	RenderingServer.global_shader_parameter_set("current_peak", peak)
	RenderingServer.global_shader_parameter_set("current_bass", bass)
	RenderingServer.global_shader_parameter_set("current_mid", mid)
	RenderingServer.global_shader_parameter_set("current_treble", treble)
	RenderingServer.global_shader_parameter_set("current_centroid", centroid)
	RenderingServer.global_shader_parameter_set("current_spread", spread)
	RenderingServer.global_shader_parameter_set("current_flux", flux)
	RenderingServer.global_shader_parameter_set("current_norm_flux", norm_flux)
	RenderingServer.global_shader_parameter_set("current_rms", rms)
	RenderingServer.global_shader_parameter_set("current_envelope", envelope)
	RenderingServer.global_shader_parameter_set("current_envelope_slope", envelope_slope)
	RenderingServer.global_shader_parameter_set("current_is_silent", is_silent)

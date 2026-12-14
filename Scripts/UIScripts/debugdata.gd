extends Control

@onready var fps_label: Label = $DebugPanel/VBoxContainer/FPSLabel
@onready var loud_label: Label = $DebugPanel/VBoxContainer/LoudLabel
@onready var peak_label: Label = $DebugPanel/VBoxContainer/PeakLabel
@onready var treble_label: Label = $DebugPanel/VBoxContainer/TrebleLabel
@onready var mid_label: Label = $DebugPanel/VBoxContainer/MidLabel
@onready var bass_label: Label = $DebugPanel/VBoxContainer/BassLabel
@onready var centroid_label: Label = $DebugPanel/VBoxContainer/CentroidLabel
@onready var spread_label: Label = $DebugPanel/VBoxContainer/SpreadLabel
@onready var flux_label: Label = $DebugPanel/VBoxContainer/FluxLabel
@onready var n_flux_label: Label = $DebugPanel/VBoxContainer/NFluxLabel
@onready var rms_label: Label = $DebugPanel/VBoxContainer/RMSLabel
@onready var envelope_label: Label = $DebugPanel/VBoxContainer/EnvelopeLabel
@onready var e_slope_label: Label = $DebugPanel/VBoxContainer/ESlopeLabel

@onready var debug_panel: Panel = $DebugPanel

@export var update_interval: float = 0.1
var update_timer: float = 0.0


func _input(event: InputEvent) -> void:
	if event.is_action_pressed("debug_menu"):
		debug_panel.visible = !debug_panel.visible
	
func  _process(delta: float) -> void:
	update_timer += delta;
	if update_timer > update_interval:
		update_timer = 0;
		update_menu()

func update_menu() -> void:
	fps_label.text = "FPS: %.2f" % Engine.get_frames_per_second()
	loud_label.text = "Loudness: %.2f" % AudioValueManager.loudness
	peak_label.text = "Peak: %.2f" % AudioValueManager.peak
	treble_label.text = "Treble: %.2f" % AudioValueManager.treble
	mid_label.text = "Mid: %.2f" % AudioValueManager.mid
	bass_label.text = "Bass: %.2f" % AudioValueManager.bass
	centroid_label.text = "Centroid: " + str(AudioValueManager.centroid) + "Hz"
	
	spread_label.text = "Spread: " + str(AudioValueManager.spread) + "Hz"
	flux_label.text = "Flux: %.2f" % AudioValueManager.flux
	n_flux_label.text = "N_Flux: %.2f" % AudioValueManager.norm_flux
	rms_label.text = "RMS: %.2f" % AudioValueManager.rms
	envelope_label.text = "Envelope: %.2f" % AudioValueManager.envelope
	e_slope_label.text = "E_Slope: %.2f" % AudioValueManager.envelope_slope
	

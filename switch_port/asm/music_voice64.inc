@ 64-bit (LP64) version of asm/macros/music_voice.inc, used in its place by
@ switch_port/scripts/data64.py. Every voice is a struct MP2KInstrument /
@ ToneData of 24 bytes: type, key, length, pan_sweep, 4 bytes padding, an
@ 8-byte slot (wave pointer, voice group pointer, or the square/noise config
@ as a little-endian integer), and an 8-byte slot (attack, decay, sustain,
@ release and 4 bytes padding, or the key split table pointer).

	.macro _voice_head type:req, key:req, length:req, pan_sweep:req
	.balign 8
	.byte \type, \key, \length, \pan_sweep
	.space 4
	.endm

	.macro _voice_adsr attack:req, decay:req, sustain:req, release:req
	.byte \attack, \decay, \sustain, \release
	.space 4
	.endm

	.macro _voice_pan pan:req
	.if \pan != 0
	.byte (0x80 | \pan)
	.else
	.byte 0
	.endif
	.endm

	.macro voice_directsound base_midi_key:req, pan:req, sample_data_pointer:req, attack:req, decay:req, sustain:req, release:req
	_voice_directsound 0, \base_midi_key, \pan, \sample_data_pointer, \attack, \decay, \sustain, \release
	.endm

	.macro voice_directsound_no_resample base_midi_key:req, pan:req, sample_data_pointer:req, attack:req, decay:req, sustain:req, release:req
	_voice_directsound 8, \base_midi_key, \pan, \sample_data_pointer, \attack, \decay, \sustain, \release
	.endm

	.macro voice_directsound_alt base_midi_key:req, pan:req, sample_data_pointer:req, attack:req, decay:req, sustain:req, release:req
	_voice_directsound 16, \base_midi_key, \pan, \sample_data_pointer, \attack, \decay, \sustain, \release
	.endm

	.macro _voice_directsound type:req, base_midi_key:req, pan:req, sample_data_pointer:req, attack:req, decay:req, sustain:req, release:req
	.balign 8
	.byte \type, \base_midi_key, 0
	_voice_pan \pan
	.space 4
	.8byte \sample_data_pointer
	_voice_adsr \attack, \decay, \sustain, \release
	.endm

	.macro voice_square_1 base_midi_key:req, pan:req, sweep:req, duty_cycle:req, attack:req, decay:req, sustain:req, release:req
	_voice_square_1 1, \base_midi_key, \pan, \sweep, \duty_cycle, \attack, \decay, \sustain, \release
	.endm

	.macro voice_square_1_alt base_midi_key:req, pan:req, sweep:req, duty_cycle:req, attack:req, decay:req, sustain:req, release:req
	_voice_square_1 9, \base_midi_key, \pan, \sweep, \duty_cycle, \attack, \decay, \sustain, \release
	.endm

	.macro _voice_square_1 type:req, base_midi_key:req, pan:req, sweep:req, duty_cycle:req, attack:req, decay:req, sustain:req, release:req
	.balign 8
	.byte \type, \base_midi_key
	_voice_pan \pan
	.byte \sweep
	.space 4
	.8byte (\duty_cycle & 0x3)
	_voice_adsr (\attack & 0x7), (\decay & 0x7), (\sustain & 0xF), (\release & 0x7)
	.endm

	.macro voice_square_2 base_midi_key:req, pan:req, duty_cycle:req, attack:req, decay:req, sustain:req, release:req
	_voice_square_2 2, \base_midi_key, \pan, \duty_cycle, \attack, \decay, \sustain, \release
	.endm

	.macro voice_square_2_alt base_midi_key:req, pan:req, duty_cycle:req, attack:req, decay:req, sustain:req, release:req
	_voice_square_2 10, \base_midi_key, \pan, \duty_cycle, \attack, \decay, \sustain, \release
	.endm

	.macro _voice_square_2 type:req, base_midi_key:req, pan:req, duty_cycle:req, attack:req, decay:req, sustain:req, release:req
	.balign 8
	.byte \type, \base_midi_key
	_voice_pan \pan
	.byte 0
	.space 4
	.8byte (\duty_cycle & 0x3)
	_voice_adsr (\attack & 0x7), (\decay & 0x7), (\sustain & 0xF), (\release & 0x7)
	.endm

	.macro voice_programmable_wave base_midi_key:req, pan:req, wave_samples_pointer:req, attack:req, decay:req, sustain:req, release:req
	_voice_programmable_wave 3, \base_midi_key, \pan, \wave_samples_pointer, \attack, \decay, \sustain, \release
	.endm

	.macro voice_programmable_wave_alt base_midi_key:req, pan:req, wave_samples_pointer:req, attack:req, decay:req, sustain:req, release:req
	_voice_programmable_wave 11, \base_midi_key, \pan, \wave_samples_pointer, \attack, \decay, \sustain, \release
	.endm

	.macro _voice_programmable_wave type:req, base_midi_key:req, pan:req, wave_samples_pointer:req, attack:req, decay:req, sustain:req, release:req
	.balign 8
	.byte \type, \base_midi_key
	_voice_pan \pan
	.byte 0
	.space 4
	.8byte \wave_samples_pointer
	_voice_adsr (\attack & 0x7), (\decay & 0x7), (\sustain & 0xF), (\release & 0x7)
	.endm

	.macro voice_noise base_midi_key:req, pan:req, period:req, attack:req, decay:req, sustain:req, release:req
	_voice_noise 4, \base_midi_key, \pan, \period, \attack, \decay, \sustain, \release
	.endm

	.macro voice_noise_alt base_midi_key:req, pan:req, period:req, attack:req, decay:req, sustain:req, release:req
	_voice_noise 12, \base_midi_key, \pan, \period, \attack, \decay, \sustain, \release
	.endm

	.macro _voice_noise type:req, base_midi_key:req, pan:req, period:req, attack:req, decay:req, sustain:req, release:req
	.balign 8
	.byte \type, \base_midi_key
	_voice_pan \pan
	.byte 0
	.space 4
	.8byte (\period & 0x1)
	_voice_adsr (\attack & 0x7), (\decay & 0x7), (\sustain & 0xF), (\release & 0x7)
	.endm

	.macro voice_keysplit voice_group_pointer:req, keysplit_table_pointer:req
	_voice_head 0x40, 0, 0, 0
	.8byte \voice_group_pointer
	.8byte \keysplit_table_pointer
	.endm

	.macro voice_keysplit_all voice_group_pointer:req
	_voice_head 0x80, 0, 0, 0
	.8byte \voice_group_pointer
	.8byte 0
	.endm

	.macro voice_directsound_compressed sample:req
	_voice_head 0x20, 60, 0, 0
	.8byte \sample
	_voice_adsr 0xff, 0, 0xff, 0
	.endm

	.macro voice_directsound_compressed_reverse sample:req
	_voice_head 0x30, 60, 0, 0
	.8byte \sample
	_voice_adsr 0xff, 0, 0xff, 0
	.endm

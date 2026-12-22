// openTIT - Audio tuning variables (see AudioTuning.h). Defaults from the
// console's static initialiser.
#include "sly/game/AudioTuning.h"

namespace sly {
namespace audio {

// @func 0x00450748 StaticInit_AudioTuning
// @func 0x0044F848 StaticDestroy_AudioTuning
// Compiler-generated initialiser/finaliser of the audio system's globals.
// NOTE: on the console one translation unit holds them all; in the port the
// group time scale / priority tunings live in AudioBanks.cpp, the music
// state tunings in AudioMusic.cpp, and the voice and bank tables are built
// by their modules.

ape::TuningFloat g_audioMasterVolume("Audio.MasterVolume", 0.5f);
ape::TuningFloat g_audioMovieVolume("Audio.MovieVolume", 0.5f);
ape::TuningFloat g_audioMusicVolume("Audio.MusicVolume", 1.0f);
ape::TuningFloat g_audioSfxVolume("Audio.SFXVolume", 1.0f);
ape::TuningFloat g_audioVoiceVolume("Audio.VoiceVolume", 1.0f);
ape::TuningBool g_audioEnableCodeDrivenVitaSne("Audio.EnableCodeDrivenVitaSNE", false);
ape::TuningFloat g_audioGlobalHpfCutoff("Audio.GlobalHPFCutoffFrequncy", 16.0f);
ape::TuningFloat g_audioGlobalHpfResonance("Audio.GlobalHPFResonance", 0.1f);
ape::TuningFloat g_audioGlobalLpfMaxFrequency("Audio.GlobalLPFMaxFrequency", 23999.0f);
ape::TuningFloat g_audioGlobalLpfResonance("Audio.GlobalLPFResonance", 0.1f);
ape::TuningFloat g_audioDeltaOcclusionGain("Audio.DeltaOcclusionGain", 0.5f);
ape::TuningFloat g_audioDeltaOcclusionFrequency("Audio.DeltaOcclusionFrequency", 12000.0f);
ape::TuningFloat g_audioSpeakerHpfCutoff("Audio.SpeakerEffect.HPFCutoffFrequency", 750.0f);
ape::TuningFloat g_audioSpeakerHpfResonance("Audio.SpeakerEffect.HPFResonance", 1.5f);
ape::TuningFloat g_audioSpeakerLpfCutoff("Audio.SpeakerEffect.LPFCutoffFrequency", 4000.0f);
ape::TuningFloat g_audioSpeakerLpfResonance("Audio.SpeakerEffect.LPFResonance", 1.5f);
ape::TuningFloat g_audioFrsCompressorThresholdDb("Audio.SpeakerEffect.FRSCompressorThresholdDB", -4.0f);
ape::TuningFloat g_audioFrsCompressorRatio("Audio.SpeakerEffect.FRSCompressorRatio", 4.0f);
ape::TuningFloat g_audioFrsCompressorAttackTimeMs("Audio.SpeakerEffect.FRSCompressorAttackTimeMS", 5.0f);
ape::TuningFloat g_audioFrsCompressorReleaseTimeMs("Audio.SpeakerEffect.FRSCompressorReleaseTimeMS", 250.0f);
ape::TuningFloat g_audioFrsCompressorMakeUpGainDb("Audio.SpeakerEffect.FRSCompressorMakeUpGainDB", 2.0f);
ape::TuningFloat g_audioFrsCompressorPassThruGainDb("Audio.SpeakerEffect.FRSCompressorPassThruGainDB", 0.0f);
ape::TuningFloat g_audioDopplerSpeedExaggeration("Audio.DopplerSpeedExaggeration", 3.0f);
ape::TuningBool g_audioTimeScaleEnableOverride("Audio.TimeScale.EnableOverride", false);
ape::TuningFloat g_audioTimeScaleOverrideValue("Audio.TimeScale.OverrideValue", 0.5f);
ape::TuningBool g_audioDisablePlayingAllSounds("Audio.Optimization.DisablePlayingAllSounds", false);
ape::TuningBool g_audioDisablePlayingStreamedSounds("Audio.Optimization.DisablePlayingStreamedSounds", false);
ape::TuningBool g_audioDisableMusic("Audio.Optimization.DisableMusic", false);
ape::TuningBool g_audioDisableAllSoundTriggerLogic("Audio.Optimization.DisableAllSoundTriggerLogic", false);
ape::TuningBool g_audioDisableReverb("Audio.Optimization.DisableReverb", false);
ape::TuningFloat g_audioMinDryVolumeToPlayOneShot("Audio.Optimization.MinDryVolumeToPlayOneShot", 0.1f);
ape::TuningFloat g_audioMinWetVolumeToPlayOneShot("Audio.Optimization.MinWetVolumeToPlayOneShot", 0.2f);
ape::TuningInt g_audioGroupVolumeLoadBalanceFactor("Audio.Optimization.GroupVolumeLoadBalanceFactor", 2);
ape::TuningInt g_audioSoundParamsLoadBalanceFactor("Audio.Optimization.SoundParamsLoadBalanceFactor", 2);
ape::TuningBool g_audioLoadBalanceReverbGains("Audio.Optimization.LoadBalanceReverbGains", true);
ape::TuningBool g_audioEnabledTuning("Audio.Enabled", true);
ape::TuningString g_audioPersistMusicBank("Audio.PersistMusicBank", "Audio\\Global\\MUS_Global.sbnk");
ape::TuningFloat g_audioCullDistScalar("Audio.Optimization.CullDistScalar", 1.0f);

} // namespace audio
} // namespace sly

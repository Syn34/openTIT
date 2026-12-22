// openTIT - Tuning variables of the audio front end ("Audio.*"), created by
// the audio module's static initialiser (0x00450748).
#pragma once

#include "ape/tuning/ApeTuning.h"

namespace sly {
namespace audio {

// Volumes on top of the player's own (0x010AECB0..0x010AEDE0).
extern ape::TuningFloat g_audioMasterVolume;
extern ape::TuningFloat g_audioMovieVolume;
extern ape::TuningFloat g_audioMusicVolume;
extern ape::TuningFloat g_audioSfxVolume;
extern ape::TuningFloat g_audioVoiceVolume;
extern ape::TuningBool g_audioEnableCodeDrivenVitaSne;   // 0x010B0860 (no reader in the PS3 build)
extern ape::TuningFloat g_audioGlobalHpfCutoff;          // 0x010B0270 "Audio.GlobalHPFCutoffFrequncy"
extern ape::TuningFloat g_audioGlobalHpfResonance;       // 0x010B02C0
extern ape::TuningFloat g_audioGlobalLpfMaxFrequency;    // 0x010B0310
extern ape::TuningFloat g_audioGlobalLpfResonance;       // 0x010B0360
extern ape::TuningFloat g_audioDeltaOcclusionGain;       // 0x010B03B0
extern ape::TuningFloat g_audioDeltaOcclusionFrequency;  // 0x010B0400
extern ape::TuningFloat g_audioSpeakerHpfCutoff;         // 0x010B0450
extern ape::TuningFloat g_audioSpeakerHpfResonance;      // 0x010B04A0
extern ape::TuningFloat g_audioSpeakerLpfCutoff;         // 0x010B04F0
extern ape::TuningFloat g_audioSpeakerLpfResonance;      // 0x010B0540
// The compressor behind dialogue played through a loudspeaker (0x010B0590..0x010B0720).
extern ape::TuningFloat g_audioFrsCompressorThresholdDb;
extern ape::TuningFloat g_audioFrsCompressorRatio;
extern ape::TuningFloat g_audioFrsCompressorAttackTimeMs;
extern ape::TuningFloat g_audioFrsCompressorReleaseTimeMs;
extern ape::TuningFloat g_audioFrsCompressorMakeUpGainDb;
extern ape::TuningFloat g_audioFrsCompressorPassThruGainDb;
extern ape::TuningFloat g_audioDopplerSpeedExaggeration; // 0x010B0770
extern ape::TuningBool g_audioTimeScaleEnableOverride;   // 0x010B07C0
extern ape::TuningFloat g_audioTimeScaleOverrideValue;   // 0x010B0810
extern ape::TuningBool g_audioDisablePlayingAllSounds;   // 0x010B08B0
extern ape::TuningBool g_audioDisablePlayingStreamedSounds; // 0x010B0900
extern ape::TuningBool g_audioDisableMusic;              // 0x010B0950
extern ape::TuningBool g_audioDisableAllSoundTriggerLogic; // 0x010B099C
extern ape::TuningBool g_audioDisableReverb;             // 0x010B09E8
extern ape::TuningFloat g_audioMinDryVolumeToPlayOneShot; // 0x010B0A38
extern ape::TuningFloat g_audioMinWetVolumeToPlayOneShot; // 0x010B0A88
extern ape::TuningInt g_audioGroupVolumeLoadBalanceFactor; // 0x010B0AD8
extern ape::TuningInt g_audioSoundParamsLoadBalanceFactor; // 0x010B0B28
extern ape::TuningBool g_audioLoadBalanceReverbGains;    // 0x010B0B78
extern ape::TuningBool g_audioEnabledTuning;                   // 0x010AEC64
extern ape::TuningFloat g_audioCullDistScalar;
extern ape::TuningString g_audioPersistMusicBank;        // 0x010B0010 (value 0x010B0058)           // 0x010AC8E8

} // namespace audio
} // namespace sly

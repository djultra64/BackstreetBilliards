// Backstreet Billiards PC port by djultra64
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void bb_spu_push_xa(const int16_t *stereo, int frames, int lba);
extern int bb_local_music_audible;  // updated only on the guest thread

// SLUS-00659, consecutive BGM_ATH.MXA, BGM_SDM.MXA and BGM_STG.MXA.
// The movie streams and sound-effect banks lie outside this interval.
static inline int bb_bgm_sector(int lba) {
    return lba >= 68219 && lba < 193963;
}

// 512 samples at 44100 Hz. Fade just the music contribution to the mix
// when the local stream starts or stops. Keep the CD capture path untouched.
enum { BB_BGM_UNITY = 512 };
static inline void bb_bgm_gain(int *gain, int32_t *left, int32_t *right) {
    const int target = bb_local_music_audible ? 0 : BB_BGM_UNITY;
    *gain += (*gain < target) - (*gain > target);
    *left = *left * *gain / BB_BGM_UNITY;
    *right = *right * *gain / BB_BGM_UNITY;
}

#ifdef __cplusplus
}
#endif

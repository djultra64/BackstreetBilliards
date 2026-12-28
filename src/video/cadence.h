// Native scene presentation rate. The game clock always stays at its own frequency.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef enum BBCadence {
    BB_CADENCE_ORIGINAL,
    BB_CADENCE_AUTO,
    BB_CADENCE_120,
    BB_CADENCE_UNCAPPED,
    BB_CADENCE_COUNT
} BBCadence;

BBCadence bb_cadence_get(void);

#ifdef __cplusplus
}
#endif

/* A 6-8-1 multilayer perceptron with a hand-written forward pass: fixed
 * loops, no heap, no library. Weights come from tools/train_mlp.py via
 * the generated weights.h. */
#ifndef MLP_H
#define MLP_H

#include "odo_features.h"

/* Probability that the window shows an odometry sensor fault, in [0, 1].
 * Non-finite input returns 1 (treated as a fault). */
float mlp_forward(const float in[NFEAT]);

/* FNV-1a hash of all weights as 8 hex digits, shown at start-up so a run
 * can be tied to the exact model that produced it. */
const char *mlp_weights_hash(void);

#endif

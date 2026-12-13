#include "mlp.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "weights.h"

float mlp_forward(const float in[NFEAT])
{
    float x[NFEAT];
    for (int i = 0; i < NFEAT; i++) {
        if (!isfinite(in[i])) {
            return 1.0f;
        }
        x[i] = (in[i] - MLP_FEAT_MEAN[i]) / MLP_FEAT_STD[i];
    }

    float z = MLP_B2;
    for (int h = 0; h < MLP_HIDDEN; h++) {
        float acc = MLP_B1[h];
        for (int i = 0; i < NFEAT; i++) {
            acc += MLP_W1[h][i] * x[i];
        }
        if (acc > 0.0f) {
            z += MLP_W2[h] * acc;
        }
    }
    float p = 1.0f / (1.0f + expf(-z));
    return isfinite(p) ? p : 1.0f;
}

static uint32_t fnv1a(uint32_t h, const void *data, size_t len)
{
    const unsigned char *p = data;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

const char *mlp_weights_hash(void)
{
    static char text[9];
    if (text[0] == '\0') {
        uint32_t h = 2166136261u;
        float b2 = MLP_B2;
        h = fnv1a(h, MLP_W1, sizeof(MLP_W1));
        h = fnv1a(h, MLP_B1, sizeof(MLP_B1));
        h = fnv1a(h, MLP_W2, sizeof(MLP_W2));
        h = fnv1a(h, &b2, sizeof(b2));
        snprintf(text, sizeof(text), "%08x", (unsigned)h);
    }
    return text;
}

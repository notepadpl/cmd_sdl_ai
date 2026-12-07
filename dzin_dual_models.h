#ifndef DZIN_DUAL_MODELS_H
#define DZIN_DUAL_MODELS_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

typedef struct {
    BinAttr *attrs;
    size_t attr_count;
    uint8_t *bytes;
    size_t byte_count;
} DzinLoadedBin;

static DzinLoadedBin g_dzin_model_a = {0}; /* np. chars_compact.bin (np. serwer / strona A) */
static DzinLoadedBin g_dzin_model_b = {0}; /* drugi model .bin (np. klient / strona B) */

static uint8_t *dzin_pack_attrs_to_bytes(const BinAttr *attrs, size_t count, size_t *out_sz) {
    *out_sz = 0;
    if (!attrs || count == 0) return NULL;

    size_t total = 0;
    for (size_t i = 0; i < count; ++i) {
        total += attrs[i].float_count * sizeof(float);
        total += attrs[i].int_count * sizeof(int64_t);
    }
    if (total == 0) return NULL;

    uint8_t *buf = (uint8_t *)malloc(total);
    if (!buf) return NULL;

    size_t pos = 0;
    for (size_t i = 0; i < count; ++i) {
        size_t f_sz = attrs[i].float_count * sizeof(float);
        if (f_sz > 0 && attrs[i].floats) {
            memcpy(buf + pos, attrs[i].floats, f_sz);
            pos += f_sz;
        }
        size_t i_sz = attrs[i].int_count * sizeof(int64_t);
        if (i_sz > 0 && attrs[i].ints) {
            memcpy(buf + pos, attrs[i].ints, i_sz);
            pos += i_sz;
        }
    }

    *out_sz = pos;
    return buf;
}

static int dzin_load_single_bin(const char *path, DzinLoadedBin *dst) {
    if (!path || !dst) return 0;
    memset(dst, 0, sizeof(*dst));

    if (!ml_load_bin(path, &dst->attrs, &dst->attr_count)) {
        fprintf(stderr, "[DUAL_BIN] Nie udalo sie wczytac: %s\n", path);
        return 0;
    }

    dst->bytes = dzin_pack_attrs_to_bytes(dst->attrs, dst->attr_count, &dst->byte_count);
    printf("[DUAL_BIN] Wczytano %s (atrybuty: %zu, bajty: %zu)\n",
           path, dst->attr_count, dst->byte_count);
    return 1;
}

static void dzin_free_single_bin(DzinLoadedBin *m) {
    if (!m) return;
    free(m->bytes);
    m->bytes = NULL;
    m->byte_count = 0;
    ml_free_attrs(m->attrs, m->attr_count);
    m->attrs = NULL;
    m->attr_count = 0;
}

/* Jedna funkcja wywolywana w main() do zaladowania dwoch modeli .bin */
static inline int dzin_models_load_pair(const char *path_a, const char *path_b) {
    int ok_a = dzin_load_single_bin(path_a, &g_dzin_model_a);
    int ok_b = dzin_load_single_bin(path_b, &g_dzin_model_b);

    /* Ustawiamy domyslny bufor globalny dla kompatybilnosci z istniejacym kodem */
    pthread_mutex_lock(&ocean_mutex);
    if (g_dzin_model_a.bytes && g_dzin_model_a.byte_count > 0) {
        onnx_model_buffer = g_dzin_model_a.bytes;
        onnx_model_size = (long)g_dzin_model_a.byte_count;
    } else if (g_dzin_model_b.bytes && g_dzin_model_b.byte_count > 0) {
        onnx_model_buffer = g_dzin_model_b.bytes;
        onnx_model_size = (long)g_dzin_model_b.byte_count;
    }
    pthread_mutex_unlock(&ocean_mutex);

    return (ok_a || ok_b) ? 1 : 0;
}

/* Jedna funkcja wywolywana na koncu main() do posprzatania obu modeli */
static inline void dzin_models_free_pair(void) {
    pthread_mutex_lock(&ocean_mutex);
    onnx_model_buffer = NULL;
    onnx_model_size = 0;
    pthread_mutex_unlock(&ocean_mutex);

    dzin_free_single_bin(&g_dzin_model_a);
    dzin_free_single_bin(&g_dzin_model_b);
}

#endif /* DZIN_DUAL_MODELS_H */
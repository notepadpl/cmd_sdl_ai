#ifndef MODEL_LOADER_H
#define MODEL_LOADER_H

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

#ifdef __ANDROID__
#if defined(__has_include)
#  if __has_include(<SDL.h>)
#    include <SDL.h>
#    define ML_HAS_SDL_RW 1
#  elif __has_include(<SDL2/SDL.h>)
#    include <SDL2/SDL.h>
#    define ML_HAS_SDL_RW 1
#  endif
#endif
#endif

typedef struct {
    char node_op[96];
    char attr_name[128];
    float *floats;
    size_t float_count;
    int64_t *ints;
    size_t int_count;
} BinAttr;

typedef struct {
    const int64_t *nodes_treeids;
    const int64_t *nodes_nodeids;
    const int64_t *nodes_featureids;
    const float   *nodes_values;
    const int64_t *nodes_truenodeids;
    const int64_t *nodes_falsenodeids;
    const int64_t *nodes_missing_tracks_true;
    size_t node_count;

    const int64_t *class_treeids;
    const int64_t *class_nodeids;
    const int64_t *class_ids;
    const float   *class_weights;
    size_t class_weight_count;

    int num_classes;
} TreeEnsembleView;

typedef struct {
    const uint8_t *data;
    size_t size;
    size_t pos;
} MlMemReader;

static bool ml_mem_read(MlMemReader *r, void *dst, size_t n) {
    if (!r || !r->data) return false;
    if (n == 0) return true;
    if (n > r->size - r->pos) return false;
    if (dst) {
        memcpy(dst, r->data + r->pos, n);
    }
    r->pos += n;
    return true;
}

static bool ml_mem_skip(MlMemReader *r, size_t n) {
    if (!r || !r->data) return false;
    if (n > r->size - r->pos) return false;
    r->pos += n;
    return true;
}

static bool ml_mem_read_str_skip_rest(MlMemReader *r, uint32_t len, char *dst, size_t dst_sz) {
    if (!dst || dst_sz == 0) return false;
    if (len > 0) {
        size_t cpy = (len < dst_sz - 1) ? (size_t)len : (dst_sz - 1);
        if (!ml_mem_read(r, dst, cpy)) return false;
        dst[cpy] = '\0';
        if ((size_t)len > cpy && !ml_mem_skip(r, (size_t)len - cpy)) return false;
    } else {
        dst[0] = '\0';
    }
    return true;
}

static void ml_free_attrs(BinAttr *attrs, size_t count) {
    if (!attrs) return;
    for (size_t i = 0; i < count; ++i) {
        free(attrs[i].floats);
        attrs[i].floats = NULL;
        attrs[i].float_count = 0;

        free(attrs[i].ints);
        attrs[i].ints = NULL;
        attrs[i].int_count = 0;
    }
    free(attrs);
}

static uint8_t *ml_read_bytes_stdio(const char *path, size_t *out_size) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    long sz = ftell(fp);
    if (sz <= 0) {
        fclose(fp);
        return NULL;
    }
    rewind(fp);

    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) {
        fclose(fp);
        return NULL;
    }

    size_t got = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    if (got != (size_t)sz) {
        free(buf);
        return NULL;
    }

    *out_size = (size_t)sz;
    return buf;
}

static uint8_t *ml_read_bytes_sdl_rw(const char *path, size_t *out_size) {
#ifdef ML_HAS_SDL_RW
    if (!path || !*path) return NULL;

    /* Próbujemy nazwę bezpośrednio oraz z prefiksem assets/ */
    const char *candidates[2] = { path, NULL };
    char assets_path[512];
    if (strncmp(path, "assets/", 7) != 0) {
        snprintf(assets_path, sizeof(assets_path), "assets/%s", path);
        candidates[1] = assets_path;
    }

    for (int idx = 0; idx < 2; ++idx) {
        const char *cand = candidates[idx];
        if (!cand) continue;

        SDL_RWops *rw = SDL_RWFromFile(cand, "rb");
        if (!rw) continue;

        Sint64 rw_sz = SDL_RWsize(rw);
        if (rw_sz <= 0) {
            SDL_RWclose(rw);
            continue;
        }

        uint8_t *buf = (uint8_t *)malloc((size_t)rw_sz);
        if (!buf) {
            SDL_RWclose(rw);
            return NULL;
        }

        size_t total = 0;
        while (total < (size_t)rw_sz) {
            size_t got = SDL_RWread(rw, buf + total, 1, (size_t)rw_sz - total);
            if (got == 0) break;
            total += got;
        }
        SDL_RWclose(rw);

        if (total == (size_t)rw_sz) {
            *out_size = total;
            return buf;
        }
        free(buf);
    }
    return NULL;
#else
    (void)path;
    (void)out_size;
    return NULL;
#endif
}

static uint8_t *ml_read_bin_blob(const char *path, size_t *out_size) {
    *out_size = 0;
    if (!path || !*path) return NULL;

    uint8_t *buf = ml_read_bytes_stdio(path, out_size);
    if (buf) return buf;

    buf = ml_read_bytes_sdl_rw(path, out_size);
    if (buf) return buf;

    fprintf(stderr, "Nie mozna otworzyc pliku .bin (stdio ani SDL_RWops): %s\n", path);
    return NULL;
}

static bool ml_load_bin(const char *path, BinAttr **out_attrs, size_t *out_count) {
    if (!out_attrs || !out_count) return false;
    *out_attrs = NULL;
    *out_count = 0;

    size_t blob_size = 0;
    uint8_t *blob = ml_read_bin_blob(path, &blob_size);
    if (!blob) return false;

    MlMemReader r = { .data = blob, .size = blob_size, .pos = 0 };

    uint32_t magic = 0, version = 0, t_cnt = 0, a_cnt = 0;
    if (!ml_mem_read(&r, &magic, sizeof(magic)) ||
        !ml_mem_read(&r, &version, sizeof(version)) ||
        !ml_mem_read(&r, &t_cnt, sizeof(t_cnt)) ||
        !ml_mem_read(&r, &a_cnt, sizeof(a_cnt))) {
        fprintf(stderr, "Blad odczytu naglowka .bin\n");
        free(blob);
        return false;
    }

    if (magic != 0x4F4E5841u || version != 2u) {
        fprintf(stderr, "Zly naglowek .bin: magic=0x%08x ver=%u\n", magic, version);
        free(blob);
        return false;
    }

    for (uint32_t i = 0; i < t_cnt; ++i) {
        uint32_t name_len = 0, f_cnt = 0;
        if (!ml_mem_read(&r, &name_len, sizeof(name_len)) ||
            !ml_mem_skip(&r, (size_t)name_len) ||
            !ml_mem_read(&r, &f_cnt, sizeof(f_cnt)) ||
            !ml_mem_skip(&r, (size_t)f_cnt * sizeof(float))) {
            free(blob);
            return false;
        }
    }

    BinAttr *attrs = NULL;
    if (a_cnt > 0) {
        attrs = (BinAttr *)calloc((size_t)a_cnt, sizeof(BinAttr));
        if (!attrs) {
            perror("calloc attrs");
            free(blob);
            return false;
        }
    }

    for (uint32_t i = 0; i < a_cnt; ++i) {
        BinAttr *a = &attrs[i];
        uint32_t op_len = 0, name_len = 0, f_cnt = 0, i_cnt = 0;

        if (!ml_mem_read(&r, &op_len, sizeof(op_len)) ||
            !ml_mem_read_str_skip_rest(&r, op_len, a->node_op, sizeof(a->node_op)) ||
            !ml_mem_read(&r, &name_len, sizeof(name_len)) ||
            !ml_mem_read_str_skip_rest(&r, name_len, a->attr_name, sizeof(a->attr_name)) ||
            !ml_mem_read(&r, &f_cnt, sizeof(f_cnt)) ||
            !ml_mem_read(&r, &i_cnt, sizeof(i_cnt))) {
            fprintf(stderr, "Blad odczytu atrybutu %u z .bin\n", i);
            ml_free_attrs(attrs, (size_t)a_cnt);
            free(blob);
            return false;
        }

        a->float_count = (size_t)f_cnt;
        a->int_count = (size_t)i_cnt;

        if (f_cnt > 0) {
            a->floats = (float *)malloc((size_t)f_cnt * sizeof(float));
            if (!a->floats || !ml_mem_read(&r, a->floats, (size_t)f_cnt * sizeof(float))) {
                fprintf(stderr, "Blad odczytu floatow w atrybucie %u\n", i);
                ml_free_attrs(attrs, (size_t)a_cnt);
                free(blob);
                return false;
            }
        }

        if (i_cnt > 0) {
            a->ints = (int64_t *)malloc((size_t)i_cnt * sizeof(int64_t));
            if (!a->ints || !ml_mem_read(&r, a->ints, (size_t)i_cnt * sizeof(int64_t))) {
                fprintf(stderr, "Blad odczytu intow w atrybucie %u\n", i);
                ml_free_attrs(attrs, (size_t)a_cnt);
                free(blob);
                return false;
            }
        }
    }

    free(blob);
    *out_attrs = attrs;
    *out_count = (size_t)a_cnt;
    return true;
}

static const BinAttr *ml_find_attr(const BinAttr *attrs, size_t count, const char *op, const char *name) {
    if (!attrs || !op || !name) return NULL;
    for (size_t i = 0; i < count; ++i) {
        if (strcmp(attrs[i].node_op, op) == 0 && strcmp(attrs[i].attr_name, name) == 0) {
            return &attrs[i];
        }
    }
    return NULL;
}

static bool ml_build_view(const BinAttr *attrs, size_t count, TreeEnsembleView *tv) {
    if (!tv) return false;
    memset(tv, 0, sizeof(*tv));
    if (!attrs || count == 0) return false;

    const char *op = "TreeEnsembleClassifier";

    const BinAttr *a_tid  = ml_find_attr(attrs, count, op, "nodes_treeids");
    const BinAttr *a_nid  = ml_find_attr(attrs, count, op, "nodes_nodeids");
    const BinAttr *a_fid  = ml_find_attr(attrs, count, op, "nodes_featureids");
    const BinAttr *a_val  = ml_find_attr(attrs, count, op, "nodes_values");
    const BinAttr *a_true = ml_find_attr(attrs, count, op, "nodes_truenodeids");
    const BinAttr *a_fals = ml_find_attr(attrs, count, op, "nodes_falsenodeids");
    const BinAttr *a_miss = ml_find_attr(attrs, count, op, "nodes_missing_value_tracks_true");

    const BinAttr *a_ctid = ml_find_attr(attrs, count, op, "class_treeids");
    const BinAttr *a_cnid = ml_find_attr(attrs, count, op, "class_nodeids");
    const BinAttr *a_cid  = ml_find_attr(attrs, count, op, "class_ids");
    const BinAttr *a_cw   = ml_find_attr(attrs, count, op, "class_weights");
    const BinAttr *a_lbl  = ml_find_attr(attrs, count, op, "classlabels_int64s");

    if (!a_tid || !a_nid || !a_fid || !a_val || !a_true || !a_fals ||
        !a_ctid || !a_cnid || !a_cid || !a_cw) {
        return false;
    }

    size_t n = a_tid->int_count;
    if (a_nid->int_count != n || a_fid->int_count != n || a_val->float_count != n ||
        a_true->int_count != n || a_fals->int_count != n) {
        return false;
    }

    size_t w = a_cw->float_count;
    if (a_ctid->int_count != w || a_cnid->int_count != w || a_cid->int_count != w) {
        return false;
    }

    tv->nodes_treeids = a_tid->ints;
    tv->nodes_nodeids = a_nid->ints;
    tv->nodes_featureids = a_fid->ints;
    tv->nodes_values = a_val->floats;
    tv->nodes_truenodeids = a_true->ints;
    tv->nodes_falsenodeids = a_fals->ints;
    tv->nodes_missing_tracks_true = a_miss ? a_miss->ints : NULL;
    tv->node_count = n;

    tv->class_treeids = a_ctid->ints;
    tv->class_nodeids = a_cnid->ints;
    tv->class_ids = a_cid->ints;
    tv->class_weights = a_cw->floats;
    tv->class_weight_count = w;

    int max_cls = 1;
    for (size_t i = 0; i < w; ++i) {
        if ((int)a_cid->ints[i] + 1 > max_cls) max_cls = (int)a_cid->ints[i] + 1;
    }
    if (a_lbl && (int)a_lbl->int_count > max_cls) max_cls = (int)a_lbl->int_count;
    tv->num_classes = max_cls;
    return true;
}

static int ml_find_node_idx(const TreeEnsembleView *tv, int64_t tree_id, int64_t node_id) {
    for (size_t i = 0; i < tv->node_count; ++i) {
        if (tv->nodes_treeids[i] == tree_id && tv->nodes_nodeids[i] == node_id) {
            return (int)i;
        }
    }
    return -1;
}

static int ml_infer(
    const TreeEnsembleView *tv,
    const float *x,
    size_t x_len,
    float *scores,
    size_t scores_len
) {
    if (!tv || !x || !scores || tv->num_classes <= 0 || scores_len == 0) return -1;

    size_t n_cls = (size_t)tv->num_classes;
    if (n_cls > scores_len) n_cls = scores_len;
    for (size_t c = 0; c < n_cls; ++c) scores[c] = 0.0f;

    int64_t max_tree = 0;
    for (size_t i = 0; i < tv->node_count; ++i) {
        if (tv->nodes_treeids[i] > max_tree) max_tree = tv->nodes_treeids[i];
    }

    for (int64_t tid = 0; tid <= max_tree; ++tid) {
        int idx = ml_find_node_idx(tv, tid, 0);
        if (idx < 0) continue;

        while (idx >= 0 && (size_t)idx < tv->node_count) {
            int64_t t_nid = tv->nodes_truenodeids[idx];
            int64_t f_nid = tv->nodes_falsenodeids[idx];
            if (t_nid == 0 && f_nid == 0) break;

            size_t feat = (size_t)tv->nodes_featureids[idx];
            float thresh = tv->nodes_values[idx];
            float val = (feat < x_len) ? x[feat] : 0.0f;

            bool go_true = isnan(val)
                ? (tv->nodes_missing_tracks_true && tv->nodes_missing_tracks_true[idx] != 0)
                : (val <= thresh);

            int next_idx = ml_find_node_idx(tv, tid, go_true ? t_nid : f_nid);
            if (next_idx < 0) break;
            idx = next_idx;
        }

        if (idx >= 0 && (size_t)idx < tv->node_count) {
            int64_t leaf_nid = tv->nodes_nodeids[idx];
            for (size_t w = 0; w < tv->class_weight_count; ++w) {
                if (tv->class_treeids[w] == tid && tv->class_nodeids[w] == leaf_nid) {
                    size_t cls = (size_t)tv->class_ids[w];
                    if (cls < n_cls) scores[cls] += tv->class_weights[w];
                }
            }
        }
    }

    int best_cls = 0;
    float best_val = scores[0];
    for (size_t c = 1; c < n_cls; ++c) {
        if (scores[c] > best_val) {
            best_val = scores[c];
            best_cls = (int)c;
        }
    }
    return best_cls;
}

#endif /* MODEL_LOADER_H */

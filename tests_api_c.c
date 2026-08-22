/*
   TZIP — Turbo ZIP. Plain-C test harness for the tzip_c.h binding.

   Compiled with a C11 compiler and linked against tzip_c.o (the compiled
   C++26 core). Covers the buffer, file, dictionary, and streaming APIs,
   plus the typed-error paths a consumer is most likely to hit.
*/

/* mkdtemp is POSIX.1-2008; require it explicitly for strict -std=c11. */
#define _POSIX_C_SOURCE 200809L

#include "tzip_c.h"

#include <assert.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ---------------------------------------------------------------------------
 * Deterministic byte payload so results are reproducible across runs.
 * --------------------------------------------------------------------------- */
static void make_payload(unsigned char *out, size_t size) {
    unsigned long state = 0xC0FFEEu;
    for (size_t i = 0; i < size; ++i) {
        state = state * 1103515245u + 12345u;
        /* Mixed character: mostly low bytes with occasional high values. */
        unsigned char b = (unsigned char)(state >> 16);
        if (i % 97 == 0) {
            b = (unsigned char)(200 + (i % 55));
        }
        if (i % 251 == 0) {
            b = 0u;
        }
        out[i] = b;
    }
}

/* ---------------------------------------------------------------------------
 * Buffer roundtrip for every preset.
 * --------------------------------------------------------------------------- */
static int test_buffer_presets(void) {
    enum { N = 256 * 1024 + 3 };
    unsigned char *src = malloc(N);
    assert(src != NULL);
    make_payload(src, N);

    const tzip_c_preset presets[] = {TZIP_C_PRESET_FASTEST,
                                     TZIP_C_PRESET_FAST,
                                     TZIP_C_PRESET_NORMAL,
                                     TZIP_C_PRESET_MAX,
                                     TZIP_C_PRESET_RAW};
    const size_t preset_count = sizeof(presets) / sizeof(presets[0]);

    int failures = 0;
    for (size_t p = 0; p < preset_count; ++p) {
        tzip_c_output c = tzip_c_compress(src, N, presets[p]);
        if (c.error != TZIP_C_OK || c.data == NULL) {
            printf("FAIL compress preset %zu: %s\n", p,
                   tzip_c_error_message(c.error));
            ++failures;
            continue;
        }
        tzip_c_output d = tzip_c_decompress(c.data, c.size);
        tzip_c_free(c.data);
        if (d.error != TZIP_C_OK) {
            printf("FAIL decompress preset %zu: %s\n", p,
                   tzip_c_error_message(d.error));
            ++failures;
            continue;
        }
        if (d.size != N || memcmp(d.data, src, N) != 0) {
            printf("FAIL roundtrip preset %zu: size %zu vs %d\n", p, d.size,
                   N);
            ++failures;
        }
        tzip_c_free(d.data);
    }
    free(src);
    printf("%s: buffer roundtrip across all 5 presets\n",
           failures == 0 ? "PASS" : "FAIL");
    return failures;
}

/* ---------------------------------------------------------------------------
 * Small and empty-corner inputs.
 * --------------------------------------------------------------------------- */
static int test_buffer_small(void) {
    int failures = 0;

    /* Empty input compresses to a magic-only stream, exactly like the
     * C++ core; decompressing that magic-only stream yields an empty
     * output. */
    tzip_c_output e = tzip_c_compress(NULL, 0, TZIP_C_PRESET_NORMAL);
    if (e.error != TZIP_C_OK || e.data == NULL) {
        printf("FAIL empty compress: error %s\n",
               tzip_c_error_message(e.error));
        ++failures;
    }
    if (failures == 0) {
        tzip_c_output d = tzip_c_decompress(e.data, e.size);
        if (d.error != TZIP_C_OK || d.size != 0) {
            printf("FAIL empty magic stream roundtrip: %s size %zu\n",
                   tzip_c_error_message(d.error), d.size);
            ++failures;
        }
        tzip_c_free(d.data);
    }
    tzip_c_free(e.data);

    /* Truly empty input to the decompressor is still a typed failure. */
    {
        tzip_c_output d = tzip_c_decompress(NULL, 0);
        if (d.error == TZIP_C_OK) {
            printf("FAIL empty decompress accepted empty input\n");
            ++failures;
        }
        tzip_c_free(d.data);
    }

    /* Single byte. */
    const unsigned char one = 0xABu;
    tzip_c_output c = tzip_c_compress(&one, 1, TZIP_C_PRESET_FAST);
    if (c.error != TZIP_C_OK) {
        printf("FAIL single-byte compress: %s\n",
               tzip_c_error_message(c.error));
        ++failures;
    } else {
        tzip_c_output d = tzip_c_decompress(c.data, c.size);
        if (d.error != TZIP_C_OK || d.size != 1 ||
            *(const unsigned char *)d.data != one) {
            printf("FAIL single-byte roundtrip\n");
            ++failures;
        }
        tzip_c_free(d.data);
        tzip_c_free(c.data);
    }
    printf("%s: buffer corner cases (empty, single byte)\n",
           failures == 0 ? "PASS" : "FAIL");
    return failures;
}

/* cast helper to avoid C++ casting syntax in the C file */

/* ---------------------------------------------------------------------------
 * Advanced settings override preset fields.
 * --------------------------------------------------------------------------- */
static int test_settings(void) {
    enum { N = 128 * 1024 };
    unsigned char *src = malloc(N);
    assert(src != NULL);
    make_payload(src, N);

    int failures = 0;
    tzip_c_settings s;
    memset(&s, 0, sizeof(s));
    s.preset = TZIP_C_PRESET_FASTEST;
    s.hash_bits = 12; /* non-default override */

    tzip_c_output c = tzip_c_compress_settings(src, N, &s);
    if (c.error != TZIP_C_OK) {
        printf("FAIL settings compress: %s\n",
               tzip_c_error_message(c.error));
        ++failures;
    } else {
        tzip_c_output d = tzip_c_decompress_settings(c.data, c.size, &s);
        if (d.error != TZIP_C_OK || d.size != N ||
            memcmp(d.data, src, N) != 0) {
            printf("FAIL settings roundtrip\n");
            ++failures;
        }
        tzip_c_free(d.data);
        tzip_c_free(c.data);
    }

    /* NULL settings falls back to the normal preset. */
    c = tzip_c_compress_settings(src, N, NULL);
    if (c.error != TZIP_C_OK) {
        printf("FAIL NULL-settings compress: %s\n",
               tzip_c_error_message(c.error));
        ++failures;
    } else {
        tzip_c_free(c.data);
    }
    free(src);
    printf("%s: advanced settings and NULL-settings fallback\n",
           failures == 0 ? "PASS" : "FAIL");
    return failures;
}

/* ---------------------------------------------------------------------------
 * Version string and error messages.
 * --------------------------------------------------------------------------- */
static int test_info(void) {
    int failures = 0;
    const char *v = tzip_c_version();
    if (v == NULL || strlen(v) == 0) {
        printf("FAIL empty version string\n");
        ++failures;
    }
    if (strcmp(v, "1.11.2") != 0) {
        printf("FAIL version is '%s', expected '1.11.2'\n", v);
        failures++;
    }
    if (strcmp(tzip_c_error_message(TZIP_C_CHECKSUM_MISMATCH),
               "checksum mismatch") != 0) {
        printf("FAIL error message translation\n");
        ++failures;
    }
    printf("%s: version and error messages\n",
           failures == 0 ? "PASS" : "FAIL");
    return failures;
}

/* ---------------------------------------------------------------------------
 * File API — requires a writable temp directory.
 * --------------------------------------------------------------------------- */
static int test_file_api(void) {
    int failures = 0;
    char tmp_template[] = "/tmp/tzip_c_test_XXXXXX";
    const char *tmp_dir = mkdtemp(tmp_template);
    if (tmp_dir == NULL) {
        printf("FAIL could not create temp directory\n");
        return 1;
    }

    char in_path[256], out_path[256], back_path[256], arc_path[256],
        extract_dir[256];
    snprintf(in_path, sizeof(in_path), "%s/in.bin", tmp_dir);
    snprintf(out_path, sizeof(out_path), "%s/out.tzc", tmp_dir);
    snprintf(back_path, sizeof(back_path), "%s/back.bin", tmp_dir);
    snprintf(arc_path, sizeof(arc_path), "%s/a.tzip", tmp_dir);
    snprintf(extract_dir, sizeof(extract_dir), "%s/x", tmp_dir);

    enum { N = 512 * 1024 + 7 };
    unsigned char *src = malloc(N);
    assert(src != NULL);
    make_payload(src, N);

    int fd = open(in_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        printf("FAIL cannot create input file\n");
        free(src);
        return 1;
    }
    if (write(fd, src, N) != N) {
        printf("FAIL cannot write input file\n");
        ++failures;
    }
    close(fd);

    /* Compress/decompress file. */
    tzip_c_result r = tzip_c_compress_file(in_path, out_path,
                                           TZIP_C_PRESET_FAST);
    if (r.error != TZIP_C_OK) {
        printf("FAIL compress_file: %s\n", tzip_c_error_message(r.error));
        ++failures;
    } else {
        r = tzip_c_decompress_file(out_path, back_path);
        if (r.error != TZIP_C_OK) {
            printf("FAIL decompress_file: %s\n",
                   tzip_c_error_message(r.error));
            ++failures;
        } else {
            fd = open(back_path, O_RDONLY);
            if (fd < 0) {
                printf("FAIL cannot open decompressed file\n");
                ++failures;
            } else {
            unsigned char *back = malloc(N);
            if (back == NULL) {
                printf("FAIL cannot allocate decompress buffer\n");
                ++failures;
            } else {
            ssize_t got = read(fd, back, N);
            close(fd);
            if (got != N || memcmp(back, src, N) != 0) {
                printf("FAIL file roundtrip content mismatch\n");
                ++failures;
            }
            free(back);
            }
            }
        }
    }

    /* Corrupt stream must produce a typed error, not a crash. */
    fd = open(out_path, O_WRONLY);
    if (fd >= 0) {
    const unsigned char poison = 0xFFu;
    if (lseek(fd, 32, SEEK_SET) != 32) {
        printf("FAIL cannot seek in output stream\n");
        ++failures;
    }
    if (write(fd, &poison, 1) != 1) {
        printf("FAIL cannot write poison byte\n");
        ++failures;
    }
    close(fd);
    }
    r = tzip_c_decompress_file(out_path, back_path);
    if (r.error == TZIP_C_OK) {
        printf("FAIL corrupt stream reported success\n");
        ++failures;
    }

    /* Missing input file. */
    r = tzip_c_decompress_file("/no/such/file.tzc", back_path);
    if (r.error != TZIP_C_FILE_NOT_FOUND) {
        printf("FAIL missing file error: got %s, expected file not found\n",
               tzip_c_error_message(r.error));
        ++failures;
    }

    /* NULL arguments. */
    r = tzip_c_compress_file(NULL, out_path, TZIP_C_PRESET_FAST);
    if (r.error != TZIP_C_INVALID_ARGUMENT) {
        printf("FAIL NULL input path not rejected\n");
        ++failures;
    }

    /* Pack a directory and unpack it. */
    r = tzip_c_pack(arc_path, tmp_dir);
    if (r.error != TZIP_C_OK) {
        printf("FAIL pack: %s\n", tzip_c_error_message(r.error));
        ++failures;
    } else {
        size_t entries = 0;
        r = tzip_c_unpack(arc_path, extract_dir, &entries);
        if (r.error != TZIP_C_OK) {
            printf("FAIL unpack: %s\n", tzip_c_error_message(r.error));
            ++failures;
        } else if (entries == 0) {
            printf("FAIL unpack extracted zero entries\n");
            ++failures;
        }
    }

    free(src);
    printf("%s: file API (roundtrip, corruption, missing file, NULL args, "
           "pack/unpack)\n",
           failures == 0 ? "PASS" : "FAIL");
    return failures;
}

/* ---------------------------------------------------------------------------
 * Dictionary API.
 * --------------------------------------------------------------------------- */
static int test_dict_api(void) {
    int failures = 0;
    char tmp_template[] = "/tmp/tzip_c_dict_XXXXXX";
    const char *tmp_dir = mkdtemp(tmp_template);
    if (tmp_dir == NULL) {
        printf("FAIL could not create temp directory for dict test\n");
        return 1;
    }

    char corp1[256], corp2[256], dict_path[256];
    snprintf(corp1, sizeof(corp1), "%s/corpus1.txt", tmp_dir);
    snprintf(corp2, sizeof(corp2), "%s/corpus2.txt", tmp_dir);
    snprintf(dict_path, sizeof(dict_path), "%s/dict.tzcd", tmp_dir);

    FILE *f = fopen(corp1, "wb");
    if (f == NULL) {
        printf("FAIL cannot create corpus file 1\n");
        return 1;
    }
    const char *line =
        "ERROR 2026-08-19 worker timeout on connection pool retry buffer "
        "overflow handler module logger pipeline stream context record\n";
    for (int i = 0; i < 4000; ++i) {
        fputs(line, f);
    }
    fclose(f);

    /* Second corpus must differ (identical corpora are rejected by the
     * trainer's provenance rules). */
    f = fopen(corp2, "wb");
    if (f == NULL) {
        printf("FAIL cannot create corpus file 2\n");
        return 1;
    }
    for (int i = 0; i < 4000; ++i) {
        fprintf(f, "WARN %06d worker timeout on connection pool retry buffer "
                   "overflow handler module logger pipeline stream context "
                   "record\n",
                i);
    }
    fclose(f);

    const char *corpora[2] = {corp1, corp2};
    tzip_c_result r = tzip_c_train(dict_path, corpora, 2);
    if (r.error != TZIP_C_OK) {
        printf("FAIL train: %s\n", tzip_c_error_message(r.error));
        ++failures;
    }
    {
        /* Empty corpus list must be rejected. */
        r = tzip_c_train(dict_path, NULL, 0);
        if (r.error != TZIP_C_INVALID_ARGUMENT) {
            printf("FAIL empty corpus list not rejected\n");
            ++failures;
        }

        /* Dict compress/decompress roundtrip. */
        enum { N = 96 * 1024 };
        unsigned char *src = malloc(N);
        assert(src != NULL);
        {
            size_t off = 0;
            const size_t llen = strlen(line);
            while (off + llen <= N) {
                memcpy(src + off, line, llen);
                off += llen;
            }
            memset(src + off, 0xAA, N - off);
        }
        tzip_c_output c = tzip_c_compress_dict(
            src, N, dict_path, TZIP_C_PRESET_NORMAL);
        if (c.error != TZIP_C_OK) {
            printf("FAIL dict compress: %s\n",
                   tzip_c_error_message(c.error));
            ++failures;
        } else {
            tzip_c_output d = tzip_c_decompress_dict(c.data, c.size,
                                                     dict_path);
            if (d.error != TZIP_C_OK || d.size != N ||
                memcmp(d.data, src, N) != 0) {
                printf("FAIL dict roundtrip: error %s size %zu vs %d\n",
                       tzip_c_error_message(d.error), d.size, N);
                ++failures;
            }
            tzip_c_free(d.data);
            tzip_c_free(c.data);
        }

        /* Corrupt dictionary file must surface a typed error. */
        unsigned char one = 0x02u;
        tzip_c_output d = tzip_c_decompress_dict(&one, 1, "/dev/null");
        if (d.error == TZIP_C_OK) {
            printf("FAIL invalid dict path reported success\n");
            ++failures;
        }
        tzip_c_free(d.data);
        free(src);
    }
    printf("%s: dictionary API (train, dict roundtrip, typed errors)\n",
           failures == 0 ? "PASS" : "FAIL");
    return failures;
}

/* ---------------------------------------------------------------------------
 * Streaming API — collector buffers the decoded chunks.
 * --------------------------------------------------------------------------- */
struct collector {
    unsigned char *data;
    size_t size;
    size_t cap;
};

static void collect(void *ctx, const void *bytes, size_t n) {
    struct collector *c = (struct collector *)ctx;
    if (c->size + n > c->cap) {
        c->cap = (c->size + n) * 2;
        c->data = realloc(c->data, c->cap);
        if (c->data == NULL) return;
    }
    memcpy(c->data + c->size, bytes, n);
    c->size += n;
}

static int test_streaming(void) {
    int failures = 0;

    enum { N = 300 * 1024 };
    unsigned char *src = malloc(N);
    assert(src != NULL);
    make_payload(src, N);

    /* Streaming compression. */
    struct collector comp_out;
    memset(&comp_out, 0, sizeof(comp_out));
    tzip_c_stream *comp = tzip_c_stream_compress_open(
        TZIP_C_PRESET_FAST, collect, &comp_out);
    if (comp == NULL) {
        printf("FAIL stream open (alloc failure)\n");
        free(src);
        return 1;
    }
    int w = tzip_c_stream_write(comp, src, N);
    if (w != 0) {
        printf("FAIL stream write: %s\n", tzip_c_error_message(w));
        ++failures;
    }
    tzip_c_result fr = tzip_c_stream_flush(comp);
    if (fr.error != TZIP_C_OK) {
        printf("FAIL stream flush: %s\n",
               tzip_c_error_message(fr.error));
        ++failures;
    }
    tzip_c_stream_close(comp);

    if (failures == 0) {
        /* Streaming decompression in tiny chunks. */
        struct collector dec_out;
        memset(&dec_out, 0, sizeof(dec_out));
        tzip_c_stream *dec =
            tzip_c_stream_decompress_open(collect, &dec_out);
        if (dec == NULL) { printf("FAIL stream decompress open\n"); ++failures; }
        else {
        size_t pos = 0;
        int ok = 1;
        while (pos < comp_out.size && ok) {
            size_t chunk = comp_out.size - pos;
            if (chunk > 13) {
                chunk = 13;
            }
            int r = tzip_c_stream_read(dec, comp_out.data + pos, chunk);
            if (r != 0) {
                printf("FAIL stream read: %s\n",
                       tzip_c_error_message(r));
                ok = 0;
                ++failures;
            }
            pos += chunk;
        }
        if (ok) {
            fr = tzip_c_stream_finish(dec);
            if (fr.error != TZIP_C_OK) {
                printf("FAIL stream finish: %s\n",
                       tzip_c_error_message(fr.error));
                ++failures;
            }
            if (dec_out.size != N ||
                memcmp(dec_out.data, src, N) != 0) {
                printf("FAIL streaming roundtrip: size %zu vs %d\n",
                       dec_out.size, N);
                ++failures;
            }
        }
        tzip_c_stream_close(dec);
        free(dec_out.data);
    }
        }
    free(comp_out.data);
    free(src);

    /* NULL sink on open returns NULL. */
    comp = tzip_c_stream_compress_open(TZIP_C_PRESET_FAST, NULL, NULL);
    if (comp != NULL) {
        printf("FAIL NULL-sink open did not return NULL\n");
        ++failures;
        tzip_c_stream_close(comp);
    }

    printf("%s: streaming API (compress, chunked decompress, typed "
           "errors)\n",
           failures == 0 ? "PASS" : "FAIL");
    return failures;
}
/* ---------------------------------------------------------------------------
}
 * Truncated/corrupt stream negative paths at the buffer level.
 * --------------------------------------------------------------------------- */
static int test_negative(void) {
    int failures = 0;

    /* Compress a payload, truncate by half, decompress must fail typed. */
    enum { N = 64 * 1024 };
    unsigned char *src = malloc(N);
    assert(src != NULL);
    make_payload(src, N);
    tzip_c_output c = tzip_c_compress(src, N, TZIP_C_PRESET_FAST);
    if (c.error == TZIP_C_OK && c.size > 8) {
        tzip_c_output d = tzip_c_decompress(c.data, c.size / 2);
        if (d.error == TZIP_C_OK) {
            printf("FAIL truncated stream decoded as success\n");
            ++failures;
        }
        tzip_c_free(d.data);
    } else {
        ++failures;
        printf("FAIL baseline compress failed\n");
    }

    /* Single flipped bit. */
    if (c.error == TZIP_C_OK) {
        unsigned char *mut = malloc(c.size);
        if (mut == NULL) { printf("FAIL alloc\n"); ++failures; }
        else {
        memcpy(mut, c.data, c.size);
        mut[c.size / 3] ^= 0x80u;
        tzip_c_output d = tzip_c_decompress(mut, c.size);
        if (d.error == TZIP_C_OK) {
            printf("FAIL bit-flip stream decoded as success\n");
            ++failures;
        }
        tzip_c_free(d.data);
        free(mut);
        tzip_c_free(c.data);
    }
    }
    free(src);
    printf("%s: negative paths (truncation, bit flip)\n",
           failures == 0 ? "PASS" : "FAIL");
    return failures;
}

int main(void) {
    int total = 0;
    total += test_info();
    total += test_buffer_presets();
    total += test_buffer_small();
    total += test_settings();
    total += test_negative();
    total += test_file_api();
    total += test_dict_api();
    total += test_streaming();

    printf("\n%d failure(s) in the plain-C API suite\n", total);
    return total == 0 ? 0 : 1;
}

/* Inventory the owned installation using the same decoders as the standalone
 * mixer. Optional PCM export is for local processing. The CD tracks stay in
 * place and use the hash of their encoded bytes, independent of decoder. */
#include "audio/ow_audio.h"
#include "audio/ow_gry_bank.h"
#include "renderer/ow_movie.h"
#include "renderer/ow_sha256.h"
#include "vfs/ow_vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#define make_directory(path) _mkdir(path)
#else
#include <sys/stat.h>
#define make_directory(path) mkdir(path, 0755)
#endif

typedef struct catalog {
    ow_vfs *vfs;
    ow_audio_ctx *audio;
    const char *output;
    unsigned entries;
    unsigned errors;
} catalog;

static int emit_pcm(catalog *c, const char *name, int wave, int loop, const ow_pcm16 *pcm)
{
    char hash[OW_SHA256_HEX_SIZE], path[1024];
    ow_pcm16_sha256_hex(pcm, hash);
    if (c->output) {
        int n = snprintf(path, sizeof path, "%s/%s.wav", c->output, hash);
        if (n < 0 || (size_t)n >= sizeof path ||
            ow_wav_write_pcm16_file(path, pcm->sample_rate, pcm->channels, pcm->samples, pcm->frame_count))
            return -1;
    }
    printf("%s\t%s\t%d\t%d\t%u\t%u\t%u\n", hash, name, wave, loop,
           (unsigned)pcm->sample_rate, (unsigned)pcm->channels, (unsigned)pcm->frame_count);
    ++c->entries;
    return 0;
}

static int export_bank(catalog *c, const ow_vfs_entry_view *e)
{
    ow_gry_bank bank;
    uint8_t *loops;
    uint32_t i, j;
    int rc = 0;
    if (ow_gry_bank_load_file(e->os_path, &bank)) return -1;
    loops = (uint8_t *)calloc(bank.num_waves ? bank.num_waves : 1u, 1u);
    if (!loops) {
        ow_gry_bank_free(&bank);
        return -1;
    }
    for (i = 0; i < bank.num_sfx; ++i) {
        const ow_gry_sfx *effect = &bank.sfx[i];
        for (j = 0; j < effect->num_subs; ++j) {
            const ow_gry_sub_layer *sub = &effect->subs[j];
            if (sub->loop_flag && sub->wave_idx >= 0 && (uint32_t)sub->wave_idx < bank.num_waves) {
                loops[sub->wave_idx] = 1u;
            }
        }
    }
    for (i = 0; i < bank.num_waves; ++i) {
        if (emit_pcm(c, e->rel_orig, (int)i, loops[i], &bank.waves[i].pcm)) rc = -1;
    }
    free(loops);
    ow_gry_bank_free(&bank);
    return rc;
}

static int visit(const ow_vfs_entry_view *e, void *user)
{
    catalog *c = (catalog *)user;
    const char *key = e->key_lower;
    const char *ext = strrchr(key, '.');
    int rc = 0;
    unsigned before = c->entries;
    ow_sound_pack_stats start, end;
    ow_pcm16 pcm = {0};
    if (!ext || strpbrk(e->rel_orig, "\r\n\t")) return 0;
    if (c->audio) ow_audio_get_pack_stats(c->audio, &start);
    if (strcmp(ext, ".gry") == 0 && strncmp(key, "gry/", 4) == 0) {
        rc = export_bank(c, e);
        if (c->audio && !rc) {
            rc = ow_audio_load_gry_bank(c->audio, 0u, e->rel_orig);
            ow_audio_unload_gry_bank(c->audio, 0u);
        }
    } else if (strcmp(ext, ".wav") == 0 &&
               (strncmp(key, "voices/", 7) == 0 || strncmp(key, "music/", 6) == 0)) {
        const int loop = strncmp(key, "music/", 6) == 0;
        rc = ow_wav_decode_file_pcm16(e->os_path, &pcm);
        if (!rc) rc = emit_pcm(c, e->rel_orig, -1, loop, &pcm);
        if (c->audio && !rc) {
            if (loop) {
                rc = ow_audio_file_play(c->audio, OW_AUDIO_FILE_MUSIC, e->rel_orig, 1);
                ow_audio_file_stop(c->audio, OW_AUDIO_FILE_MUSIC);
            } else {
                int32_t slot = ow_audio_voice_load(c->audio, e->rel_orig, 1);
                if (slot < 0) rc = -1;
                else ow_audio_voice_free(c->audio, slot);
            }
        }
        ow_pcm16_free(&pcm);
    } else if (strcmp(ext, ".avi") == 0 && strncmp(key, "movies/", 7) == 0) {
#if defined(OW_HAVE_FFMPEG) && OW_HAVE_FFMPEG
        ow_movie *movie = NULL;
        rc = ow_movie_open_vfs(c->vfs, e->rel_orig, &movie);
        if (!rc) rc = ow_movie_read_pcm16(movie, &pcm);
        if (!rc) rc = emit_pcm(c, e->rel_orig, -1, 0, &pcm);
        if (c->audio && !rc) {
            int32_t slot = ow_audio_voice_load_pcm16(c->audio, &pcm, e->rel_orig, 1);
            if (slot < 0) rc = -1;
            else ow_audio_voice_free(c->audio, slot);
        }
        ow_pcm16_free(&pcm);
        if (movie) ow_movie_close(movie);
#else
        rc = -1;
#endif
    } else if (strcmp(ext, ".ogg") == 0 && strncmp(key, "music/", 6) == 0) {
        char hash[OW_SHA256_HEX_SIZE];
        uint8_t *bytes = NULL;
        size_t size;
        rc = ow_vfs_read_all(c->vfs, e->rel_orig, &bytes, &size);
        if (rc == OW_VFS_OK) {
            ow_sha256_hex(bytes, size, hash);
            printf("%s\t%s\t-1\t0\t0\t0\t0\n", hash, e->rel_orig);
            ow_vfs_free(bytes);
            ++c->entries;
            if (c->audio) {
                int track = 0;
                if (sscanf(key, "music/track%2d.ogg", &track) != 1 ||
                    ow_audio_disc_play(c->audio, track, 0u, 0u) != 0) rc = -1;
                else (void)ow_audio_cd_command(c->audio, OW_CD_CMD_STOP, 0);
            }
        }
    }
    if (!rc && c->audio && c->entries > before) {
        ow_audio_get_pack_stats(c->audio, &end);
        if (end.replaced_count - start.replaced_count != c->entries - before ||
            start.fallback_count != end.fallback_count) {
            fprintf(stderr, "Incomplete pack for %s (%u/%u)\n", e->rel_orig,
                    (unsigned)(end.replaced_count - start.replaced_count), c->entries - before);
            ++c->errors;
        }
    }
    if (rc != 0) {
        fprintf(stderr, "Cannot read %s\n", e->rel_orig);
        ++c->errors;
    }
    return 0;
}

int main(int argc, char **argv)
{
    catalog c = {0};
    int rc;
    if (argc != 2 && (argc != 4 || (strcmp(argv[2], "--export") && strcmp(argv[2], "--check")))) {
        fprintf(stderr, "Usage: ow_sound_catalog GAME [--export NEW_DIR | --check PACK_DIR] > originals.tsv\n");
        return 2;
    }
    if (ow_vfs_mount(&c.vfs, argv[1], NULL) != OW_VFS_OK) {
        fprintf(stderr, "Cannot mount game directory\n");
        return 1;
    }
    if (argc == 4 && !strcmp(argv[2], "--export")) {
        c.output = argv[3];
        if (make_directory(c.output) != 0) {
            fprintf(stderr, "Choose a new, writable directory outside the game and source trees\n");
            ow_vfs_unmount(c.vfs);
            return 1;
        }
    } else if (argc == 4) {
        ow_audio_config cfg;
        ow_audio_config_defaults(&cfg);
        cfg.vfs = c.vfs;
        cfg.open_device = 0;
        cfg.sfx_pack_dir = argv[3];
        if (ow_audio_create(&c.audio, &cfg) != 0) {
            ow_vfs_unmount(c.vfs);
            return 1;
        }
    }
    puts("key\tname\twave\tloop\trate\tchannels\tframes");
    rc = ow_vfs_foreach_base(c.vfs, visit, &c);
    if (c.audio) {
        ow_sound_pack_stats stats;
        ow_audio_get_pack_stats(c.audio, &stats);
        fprintf(stderr, "Mixer resolved %u replacements, %u fallbacks\n",
                (unsigned)stats.replaced_count, (unsigned)stats.fallback_count);
        ow_audio_destroy(c.audio);
    }
    ow_vfs_unmount(c.vfs);
    fprintf(stderr, "Catalogued %u entries, %u errors\n", c.entries, c.errors);
    return rc != OW_VFS_OK || c.errors || !c.entries || fflush(stdout) || ferror(stdout);
}

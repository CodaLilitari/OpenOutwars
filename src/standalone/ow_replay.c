#if !defined(_WIN32)
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "standalone/ow_replay.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

void ow_replay_free(ow_replay_script *script)
{
    if (script == NULL) return;
    free(script->frames);
    memset(script, 0, sizeof(*script));
}

static int replay_push_kf(ow_replay_script *s, const ow_replay_keyframe *kf)
{
    if (s->count >= s->cap) {
        uint32_t ncap = (s->cap == 0u) ? 64u : (s->cap * 2u);
        ow_replay_keyframe *nf = (ow_replay_keyframe *)realloc(
            s->frames, (size_t)ncap * sizeof(ow_replay_keyframe));
        if (nf == NULL) return -1;
        s->frames = nf;
        s->cap = ncap;
    }
    s->frames[s->count++] = *kf;
    if (kf->frame + 1u > s->total_frames) {
        s->total_frames = kf->frame + 1u;
    }
    return 0;
}

/* A script may have fractions of a count */
static int32_t replay_counts(float moved)
{
    return moved >= -1.0e6f && moved <= 1.0e6f ? (int32_t)lroundf(moved) : 0;
}

int ow_replay_parse_csv(const char *csv_text, ow_replay_script *out)
{
    const char *p;

    if (csv_text == NULL || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    p = csv_text;

    while (*p != '\0') {
        char line[256];
        size_t len = 0u;
        const char *q;

        while (*p != '\0' && *p != '\n' && *p != '\r') {
            if (len + 1u < sizeof(line)) {
                line[len++] = *p;
            }
            p++;
        }
        line[len] = '\0';
        while (*p == '\r' || *p == '\n') {
            p++;
        }

        q = line;
        while (*q == ' ' || *q == '\t') q++;
        if (*q == '\0' || *q == '#') continue;
        /* Skip header row if first token is non-numeric */
        if (!isdigit((unsigned char)*q)) continue;

        {
            ow_replay_keyframe kf;
            char *end1 = NULL, *end2 = NULL, *end3 = NULL, *end4 = NULL;
            memset(&kf, 0, sizeof(kf));

            errno = 0;
            kf.frame = (uint64_t)strtoull(q, &end1, 10);
            if (errno == ERANGE || end1 == q || *end1 != ',' || kf.frame >= UINT64_MAX - 1u) {
                continue;
            }
            q = end1 + 1;
            while (*q == ' ' || *q == '\t') q++;
            kf.actions = strtoull(q, &end2, 0);
            if (end2 != q && *end2 == ',') {
                q = end2 + 1;
                kf.mouse_dx = replay_counts(strtof(q, &end3));
                if (end3 != q && *end3 == ',') {
                    q = end3 + 1;
                    kf.mouse_dy = replay_counts(strtof(q, &end4));
                    if (end4 != q && *end4 == ',') {
                        q = end4 + 1;
                        kf.dt_ms = (uint32_t)strtoul(q, NULL, 10);
                    }
                }
            }
            if (replay_push_kf(out, &kf) != 0) {
                ow_replay_free(out);
                return -1;
            }
        }
    }

    if (out->count == 0u) {
        return -1;
    }

    /* Stable insertion sort by frame ascending so out-of-order CSV rows work deterministically */
    {
        uint32_t si;
        for (si = 1u; si < out->count; si++) {
            ow_replay_keyframe key = out->frames[si];
            uint32_t sj = si;
            while (sj > 0u && out->frames[sj - 1u].frame > key.frame) {
                out->frames[sj] = out->frames[sj - 1u];
                sj--;
            }
            out->frames[sj] = key;
        }
        out->total_frames = out->frames[out->count - 1u].frame + 1u;
    }
    return 0;
}

int ow_replay_load_csv_file(const char *path, ow_replay_script *out)
{
    char *buf = NULL;
    size_t flen = 0u;
    int rc;

    if (path == NULL || path[0] == '\0' || out == NULL) return -1;

#if defined(_WIN32)
    {
        HANDLE h = CreateFileA(path, GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        LARGE_INTEGER fsz;
        DWORD total = 0u;
        if (h == INVALID_HANDLE_VALUE) return -1;
        if (GetFileType(h) != FILE_TYPE_DISK || !GetFileSizeEx(h, &fsz) ||
            fsz.QuadPart <= 0 || fsz.QuadPart > (4LL * 1024LL * 1024LL)) {
            CloseHandle(h);
            return -1;
        }
        flen = (size_t)fsz.QuadPart;
        buf = (char *)malloc(flen + 1u);
        if (buf == NULL) {
            CloseHandle(h);
            return -1;
        }
        while ((size_t)total < flen) {
            DWORD chunk = (DWORD)(flen - (size_t)total);
            DWORD got = 0u;
            if (!ReadFile(h, buf + total, chunk, &got, NULL) || got == 0u) {
                free(buf);
                CloseHandle(h);
                return -1;
            }
            total += got;
        }
        CloseHandle(h);
        buf[flen] = '\0';
    }
#else
    {
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        struct stat st;
        size_t off = 0u;
        if (fd < 0) return -1;
        if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
            st.st_size <= 0 || st.st_size > (off_t)(4 * 1024 * 1024)) {
            close(fd);
            return -1;
        }
        flen = (size_t)st.st_size;
        buf = (char *)malloc(flen + 1u);
        if (buf == NULL) {
            close(fd);
            return -1;
        }
        while (off < flen) {
            ssize_t nr = read(fd, buf + off, flen - off);
            if (nr < 0) {
                if (errno == EINTR) continue;
                free(buf);
                close(fd);
                return -1;
            }
            if (nr == 0) {
                free(buf);
                close(fd);
                return -1;
            }
            off += (size_t)nr;
        }
        close(fd);
        buf[flen] = '\0';
    }
#endif

    rc = ow_replay_parse_csv(buf, out);
    free(buf);
    return rc;
}

int ow_replay_run(ow_sim *sim, const ow_replay_script *script,
                  uint32_t default_dt_ms, int stop_on_end,
                  ow_replay_result *out_res)
{
    uint64_t f;
    uint32_t kf_idx = 0u;
    uint64_t held_actions = 0u;
    uint32_t held_dt = (default_dt_ms > 0u) ? default_dt_ms : OW_SIM_DEFAULT_DT_MS;
    uint64_t sample_stride;

    if (sim == NULL || !sim->loaded || script == NULL || script->count == 0u || out_res == NULL) {
        return -1;
    }
    memset(out_res, 0, sizeof(*out_res));
    sample_stride = (script->total_frames > OW_REPLAY_TRAJ_CAP)
                  ? (script->total_frames / (OW_REPLAY_TRAJ_CAP - 1u))
                  : 1u;
    if (sample_stride == 0u) sample_stride = 1u;

    for (f = 0u; f < script->total_frames; f++) {
        ow_sim_input in;
        memset(&in, 0, sizeof(in));

        while (kf_idx < script->count && script->frames[kf_idx].frame == f) {
            held_actions = script->frames[kf_idx].actions;
            in.mouse_dx += script->frames[kf_idx].mouse_dx;
            in.mouse_dy += script->frames[kf_idx].mouse_dy;
            if (script->frames[kf_idx].dt_ms > 0u) {
                held_dt = script->frames[kf_idx].dt_ms;
            }
            kf_idx++;
        }
        in.actions = held_actions;
        ow_sim_set_input(sim, &in);
        ow_sim_step(sim, held_dt);
        out_res->frames_executed++;

        if ((f % sample_stride == 0u || sim->mission_result != OW_MISSION_RUNNING) &&
            out_res->trajectory_count < OW_REPLAY_TRAJ_CAP) {
            ow_replay_sample *smp = &out_res->trajectory[out_res->trajectory_count++];
            smp->tick           = sim->tick;
            smp->pos[0]         = sim->player.pos[0];
            smp->pos[1]         = sim->player.pos[1];
            smp->pos[2]         = sim->player.pos[2];
            smp->yaw_deg        = sim->player.yaw_deg;
            smp->mission_result = sim->mission_result;
        }

        if (stop_on_end && sim->mission_result != OW_MISSION_RUNNING) {
            break;
        }
    }

    out_res->mission_result      = sim->mission_result;
    out_res->victory             = (sim->mission_result == OW_MISSION_VICTORY) ? 1 : 0;
    out_res->fired_trigger_count = sim->total_triggers_fired;
    out_res->final_pos[0]        = sim->player.pos[0];
    out_res->final_pos[1]        = sim->player.pos[1];
    out_res->final_pos[2]        = sim->player.pos[2];
    ow_sim_compute_state_hash(sim, out_res->state_hash);
    return 0;
}

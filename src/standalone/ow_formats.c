#include "standalone/ow_formats.h"

#include "renderer/ow_visual_mode.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * Portable Little-Endian & Fixed-Point Helpers (strict C11, 64-bit clean)
 * --------------------------------------------------------------------------- */

static uint16_t rd_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static int16_t rd_le16s(const uint8_t *p)
{
    return (int16_t)rd_le16(p);
}

static uint32_t rd_le32(const uint8_t *p)
{
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) |
           ((uint32_t)p[3] << 24u);
}

static int32_t rd_le32s(const uint8_t *p)
{
    return (int32_t)rd_le32(p);
}

static float rd_f32(const uint8_t *p)
{
    uint32_t bits = rd_le32(p);
    float f = 0.0f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

/* Well-defined arithmetic right shift for signed 32-bit values in C11. */
static int32_t ashr32(int32_t v, uint32_t shift)
{
    uint32_t s = shift & 31u;
    if (s == 0u) {
        return v;
    }
    if (v >= 0) {
        return (int32_t)((uint32_t)v >> s);
    }
    return (int32_t)(~((~(uint32_t)v) >> s));
}

static int64_t ashr64(int64_t v, uint32_t shift)
{
    uint32_t s = shift & 63u;
    if (s == 0u) {
        return v;
    }
    if (v >= 0) {
        return (int64_t)((uint64_t)v >> s);
    }
    return (int64_t)(~((~(uint64_t)v) >> s));
}

static int32_t lsh32(int32_t v, uint32_t shift)
{
    uint32_t s = shift & 31u;
    return (int32_t)((uint32_t)v << s);
}

static void copy_str(char *dst, size_t cap, const char *src)
{
    size_t len;
    if (dst == NULL || cap == 0u) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= cap) {
        len = cap - 1u;
    }
    if (len > 0u) {
        memcpy(dst, src, len);
    }
    dst[len] = '\0';
}

static void strip_extension(const char *in_name, char *out_stem, size_t out_cap)
{
    const char *base = in_name;
    const char *dot;
    size_t len;

    if (in_name == NULL || out_stem == NULL || out_cap == 0u) {
        return;
    }
    {
        const char *p = in_name;
        while (*p != '\0') {
            if (*p == '/' || *p == '\\') {
                base = p + 1;
            }
            p++;
        }
    }
    dot = strrchr(base, '.');
    len = (dot != NULL) ? (size_t)(dot - base) : strlen(base);
    if (len >= out_cap) {
        len = out_cap - 1u;
    }
    if (len > 0u) {
        memcpy(out_stem, base, len);
    }
    out_stem[len] = '\0';
}

/* ---------------------------------------------------------------------------
 * 1. .MML Mission List Loader
 * --------------------------------------------------------------------------- */

int ow_mml_parse(const uint8_t *data, size_t size, ow_mml_list *out)
{
    size_t count;
    size_t i;

    if (data == NULL || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    count = size / OW_MML_RECORD_BYTES;
    out->tail_bytes = (uint32_t)(size % OW_MML_RECORD_BYTES);

    for (i = 0u; i < count && out->count < OW_MML_MAX_ENTRIES; i++) {
        const uint8_t *rec = data + i * OW_MML_RECORD_BYTES;
        size_t len = 0u;
        while (len < OW_MML_RECORD_BYTES - 1u && rec[len] != 0u) {
            len++;
        }
        if (len > 0u) {
            memcpy(out->names[out->count], rec, len);
            out->names[out->count][len] = '\0';
            out->count++;
        }
    }
    return 0;
}

int ow_mml_load_vfs(const ow_vfs *vfs, const char *rel_path, ow_mml_list *out)
{
    uint8_t *buf = NULL;
    size_t size = 0u;
    int rc;

    if (vfs == NULL || rel_path == NULL || out == NULL) {
        return -1;
    }
    if (ow_vfs_read_all(vfs, rel_path, &buf, &size) != OW_VFS_OK) {
        return -1;
    }
    rc = ow_mml_parse(buf, size, out);
    ow_vfs_free(buf);
    return rc;
}

/* ---------------------------------------------------------------------------
 * 2. .MIS Mission Loader (v1.8 & v1.9)
 * --------------------------------------------------------------------------- */

typedef struct mis_reader {
    const uint8_t *data;
    size_t         size;
    size_t         pos;
} mis_reader;

static int mr_take(mis_reader *r, size_t n, const uint8_t **out_ptr)
{
    if (r->pos + n > r->size) {
        return -1;
    }
    if (out_ptr != NULL) {
        *out_ptr = r->data + r->pos;
    }
    r->pos += n;
    return 0;
}

static int mr_u8(mis_reader *r, uint8_t *out)
{
    const uint8_t *p = NULL;
    if (mr_take(r, 1u, &p) != 0) return -1;
    *out = p[0];
    return 0;
}

static int mr_u16(mis_reader *r, uint16_t *out)
{
    const uint8_t *p = NULL;
    if (mr_take(r, 2u, &p) != 0) return -1;
    *out = rd_le16(p);
    return 0;
}

static int mr_i16(mis_reader *r, int16_t *out)
{
    const uint8_t *p = NULL;
    if (mr_take(r, 2u, &p) != 0) return -1;
    *out = rd_le16s(p);
    return 0;
}

static int mr_i32(mis_reader *r, int32_t *out)
{
    const uint8_t *p = NULL;
    if (mr_take(r, 4u, &p) != 0) return -1;
    *out = rd_le32s(p);
    return 0;
}

static int mr_pstr(mis_reader *r, char *out, size_t cap)
{
    uint8_t n = 0u;
    const uint8_t *p = NULL;
    if (mr_u8(r, &n) != 0) return -1;
    if (mr_take(r, (size_t)n, &p) != 0) return -1;
    if (out != NULL && cap > 0u) {
        size_t copy_n = ((size_t)n < cap - 1u) ? (size_t)n : (cap - 1u);
        if (copy_n > 0u) {
            memcpy(out, p, copy_n);
        }
        out[copy_n] = '\0';
    }
    return 0;
}

int ow_mis_parse(const uint8_t *data, size_t size, ow_mis_mission *out)
{
    mis_reader r;
    int32_t count = 0;
    int32_t i;
    int32_t j;
    const uint8_t *atm = NULL;

    if (data == NULL || size == 0u || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    r.data = data;
    r.size = size;
    r.pos  = 0u;

    /* Header */
    if (mr_pstr(&r, out->version, sizeof(out->version)) != 0) return -1;
    if (strcmp(out->version, "Mission Builder v1.9") == 0) {
        out->is_v19 = 1;
    } else if (strcmp(out->version, "Mission Builder v1.8") == 0) {
        out->is_v19 = 0;
    } else {
        return -1;
    }

    if (mr_pstr(&r, out->title, sizeof(out->title)) != 0) return -1;
    if (mr_i32(&r, &out->multiplayer) != 0) return -1;
    if (mr_pstr(&r, out->default_codename, sizeof(out->default_codename)) != 0) return -1;
    if (mr_i32(&r, &out->max_players) != 0) return -1;
    if (mr_i32(&r, &out->game_type) != 0) return -1;
    if (mr_u8(&r, &out->game_options) != 0) return -1;
    if (mr_i32(&r, &out->tech_level) != 0) return -1;
    for (i = 0; i < 3; i++) {
        if (mr_i32(&r, &out->squadmates[i]) != 0) return -1;
    }
    if (mr_i32(&r, &out->suit) != 0) return -1;
    for (i = 0; i < 5; i++) {
        if (mr_i32(&r, &out->weapons[i]) != 0) return -1;
    }
    if (mr_pstr(&r, out->environment_file, sizeof(out->environment_file)) != 0) return -1;
    strip_extension(out->environment_file, out->environment_stem, sizeof(out->environment_stem));
    if (mr_u16(&r, &out->environment_id) != 0) return -1;
    if (mr_i32(&r, &out->climate) != 0) return -1;
    if (mr_take(&r, 12u, NULL) != 0) return -1; /* reserved_12 */

    /* Include lists: model_files & unit_files */
    if (mr_i32(&r, &count) != 0 || count < 0 || count > 10000) return -1;
    for (i = 0; i < count; i++) {
        char tmp_name[OW_MIS_STR_CAP];
        uint16_t sid = 0u;
        if (mr_pstr(&r, tmp_name, sizeof(tmp_name)) != 0) return -1;
        if (mr_u16(&r, &sid) != 0) return -1;
        if (out->model_file_count < OW_MIS_MAX_MODELS) {
            copy_str(out->model_files[out->model_file_count].name,
                     sizeof(out->model_files[0].name), tmp_name);
            out->model_files[out->model_file_count].special_id = sid;
            out->model_file_count++;
        }
    }

    if (mr_i32(&r, &count) != 0 || count < 0 || count > 10000) return -1;
    for (i = 0; i < count; i++) {
        char tmp_name[OW_MIS_STR_CAP];
        uint16_t sid = 0u;
        if (mr_pstr(&r, tmp_name, sizeof(tmp_name)) != 0) return -1;
        if (mr_u16(&r, &sid) != 0) return -1;
        if (out->unit_file_count < OW_MIS_MAX_UNIT_FILES) {
            copy_str(out->unit_files[out->unit_file_count].name,
                     sizeof(out->unit_files[0].name), tmp_name);
            out->unit_files[out->unit_file_count].special_id = sid;
            out->unit_file_count++;
        }
    }

    if (mr_i32(&r, &out->time_limit) != 0) return -1;

    /* Environment block */
    if (mr_i32(&r, &out->map_size[0]) != 0) return -1;
    if (mr_i32(&r, &out->map_size[1]) != 0) return -1;
    if (mr_i32(&r, &out->mission_start) != 0) return -1;
    for (i = 0; i < 6; i++) {
        int32_t bval = 0;
        int32_t btype = 0;
        if (mr_i32(&r, &bval) != 0) return -1;
        if (mr_i32(&r, &btype) != 0) return -1;
        out->bounds[i].value = bval;
        out->bounds[i].type  = (uint8_t)(btype & 0xFF);
    }

    /* Packed 48-byte atmosphere block */
    if (mr_take(&r, 48u, &atm) != 0) return -1;
    out->atmo_raw.fog_on               = rd_le16(atm + 0x00u);
    out->atmo_raw.fog_range            = rd_le32(atm + 0x02u);
    memcpy(out->atmo_raw.fog_rgb, atm + 0x06u, 3u);
    out->atmo_raw.fog_power[0]         = rd_f32(atm + 0x09u);
    out->atmo_raw.fog_power[1]         = rd_f32(atm + 0x0Du);
    out->atmo_raw.fog_power[2]         = rd_f32(atm + 0x11u);
    memcpy(out->atmo_raw.background_rgb, atm + 0x15u, 3u);
    out->atmo_raw.clip_range           = rd_le32(atm + 0x18u);
    out->atmo_raw.sensor_degradation   = rd_le32(atm + 0x1Cu);
    out->atmo_raw.lantern_range        = rd_le32(atm + 0x20u);
    out->atmo_raw.lantern_intensity    = rd_le32(atm + 0x24u);
    out->atmo_raw.sound_use_special_id = (int16_t)(rd_le32s(atm + 0x28u) & 0xFFFF);
    out->atmo_raw.cd_track             = (int16_t)(rd_le32s(atm + 0x2Cu) & 0xFFFF);

    ow_atmosphere_build_mis(&out->atmosphere,
                            out->atmo_raw.fog_on,
                            1u,
                            (uint32_t)OW_DETAIL_HIGH,
                            out->atmo_raw.fog_rgb,
                            out->atmo_raw.background_rgb,
                            out->atmo_raw.fog_range,
                            out->atmo_raw.clip_range,
                            out->atmo_raw.fog_power,
                            5u);

    /* Map files */
    if (mr_pstr(&r, out->map_files[0], sizeof(out->map_files[0])) != 0) return -1;
    if (out->is_v19) {
        for (i = 1; i < 4; i++) {
            if (mr_pstr(&r, out->map_files[i], sizeof(out->map_files[i])) != 0) return -1;
        }
        for (i = 0; i < 4; i++) {
            if (mr_i32(&r, &out->map_z[i][0]) != 0) return -1;
            if (mr_i32(&r, &out->map_z[i][1]) != 0) return -1;
        }
    }
    if (mr_i32(&r, &out->map_dimensions[0]) != 0) return -1;
    if (mr_i32(&r, &out->map_dimensions[1]) != 0) return -1;
    if (mr_i32(&r, &out->map_offset[0]) != 0) return -1;
    if (mr_i32(&r, &out->map_offset[1]) != 0) return -1;
    if (mr_pstr(&r, out->panorama_file, sizeof(out->panorama_file)) != 0) return -1;

    /* Body */
    if (mr_take(&r, 12u, NULL) != 0) return -1; /* body reserved_12 */
    for (i = 0; i < (int32_t)OW_MIS_TEXT_LINE_COUNT; i++) {
        if (mr_pstr(&r, out->text_lines[i], sizeof(out->text_lines[i])) != 0) return -1;
    }

    /* Flags */
    if (mr_i32(&r, &count) != 0 || count < 0 || count > 256) return -1;
    for (i = 0; i < count; i++) {
        char lbl[OW_MIS_LABEL_CAP];
        int32_t val = 0;
        if (mr_pstr(&r, lbl, sizeof(lbl)) != 0) return -1;
        if (mr_i32(&r, &val) != 0) return -1;
        if (out->flag_count < OW_MIS_MAX_FLAGS) {
            copy_str(out->flags[out->flag_count].label, sizeof(out->flags[0].label), lbl);
            out->flags[out->flag_count].initial_value = (uint8_t)(val & 0xFF);
            out->flag_count++;
        }
    }

    /* Counters */
    if (mr_i32(&r, &count) != 0 || count < 0 || count > 256) return -1;
    for (i = 0; i < count; i++) {
        char lbl[OW_MIS_LABEL_CAP];
        int32_t val = 0;
        if (mr_pstr(&r, lbl, sizeof(lbl)) != 0) return -1;
        if (mr_i32(&r, &val) != 0) return -1;
        if (out->counter_count < OW_MIS_MAX_COUNTERS) {
            copy_str(out->counters[out->counter_count].label, sizeof(out->counters[0].label), lbl);
            out->counters[out->counter_count].initial_value = val;
            out->counter_count++;
        }
    }

    /* Triggers */
    if (mr_i32(&r, &count) != 0 || count < 0 || count > 256) return -1;
    for (i = 0; i < count; i++) {
        char lbl[OW_MIS_LABEL_CAP];
        int32_t v[5];
        if (mr_pstr(&r, lbl, sizeof(lbl)) != 0) return -1;
        for (j = 0; j < 5; j++) {
            if (mr_i32(&r, &v[j]) != 0) return -1;
        }
        if (out->trigger_count < OW_MIS_MAX_TRIGGERS) {
            ow_mis_trigger *t = &out->triggers[out->trigger_count++];
            copy_str(t->label, sizeof(t->label), lbl);
            t->kind      = (uint8_t)(v[0] & 0xFF);
            t->params[0] = v[1];
            t->params[1] = v[2];
            t->params[2] = v[3];
            t->params[3] = v[4];
        }
    }

    /* Actions */
    if (mr_i32(&r, &count) != 0 || count < 0 || count > 1000) return -1;
    for (i = 0; i < count; i++) {
        char lbl[OW_MIS_LABEL_CAP];
        int32_t v[6];
        if (mr_pstr(&r, lbl, sizeof(lbl)) != 0) return -1;
        for (j = 0; j < 6; j++) {
            if (mr_i32(&r, &v[j]) != 0) return -1;
        }
        if (out->action_count < OW_MIS_MAX_ACTIONS) {
            ow_mis_action *a = &out->actions[out->action_count++];
            copy_str(a->label, sizeof(a->label), lbl);
            a->trigger_index = v[0];
            a->kind          = (uint8_t)(v[1] & 0xFF);
            a->params[0]     = v[2];
            a->params[1]     = v[3];
            a->params[2]     = v[4];
            a->params[3]     = v[5];
        }
    }

    /* Nav points */
    if (mr_i32(&r, &count) != 0 || count < 0 || count > 1000) return -1;
    for (i = 0; i < count; i++) {
        char lbl[OW_MIS_LABEL_CAP];
        int32_t v[5];
        uint8_t fl = 0u;
        if (mr_pstr(&r, lbl, sizeof(lbl)) != 0) return -1;
        for (j = 0; j < 5; j++) {
            if (mr_i32(&r, &v[j]) != 0) return -1;
        }
        if (mr_u8(&r, &fl) != 0) return -1;
        if (out->nav_count < OW_MIS_MAX_NAV_POINTS) {
            ow_mis_nav_point *np = &out->nav_points[out->nav_count++];
            copy_str(np->label, sizeof(np->label), lbl);
            np->file_pos[0]       = v[0];
            np->file_pos[1]       = v[1];
            np->file_pos[2]       = v[2];
            np->world_pos[0]      = v[0] * 32;
            np->world_pos[1]      = v[1] * 32;
            np->world_pos[2]      = v[2] * 32;
            np->acceptance_radius = v[3];
            np->deviation_radius  = v[4];
            np->flags             = fl;
        }
    }

    /* Objects (models) */
    if (mr_i32(&r, &count) != 0 || count < 0 || count > 1000) return -1;
    for (i = 0; i < count; i++) {
        char lbl[OW_MIS_LABEL_CAP];
        char mdl[OW_MIS_STR_CAP];
        int16_t tid = 0;
        int32_t pos[3];
        int32_t ang[3];
        if (mr_pstr(&r, lbl, sizeof(lbl)) != 0) return -1;
        if (mr_pstr(&r, mdl, sizeof(mdl)) != 0) return -1;
        if (mr_i16(&r, &tid) != 0) return -1;
        for (j = 0; j < 3; j++) if (mr_i32(&r, &pos[j]) != 0) return -1;
        for (j = 0; j < 3; j++) if (mr_i32(&r, &ang[j]) != 0) return -1;
        if (mr_take(&r, 8u, NULL) != 0) return -1;
        if (out->object_count < OW_MIS_MAX_OBJECTS) {
            ow_mis_object *obj = &out->objects[out->object_count++];
            copy_str(obj->label, sizeof(obj->label), lbl);
            copy_str(obj->model, sizeof(obj->model), mdl);
            obj->type_id = tid;
            for (j = 0; j < 3; j++) {
                obj->file_pos[j]  = pos[j];
                obj->world_pos[j] = pos[j] * 32;
                obj->angles[j]    = ang[j];
            }
        }
    }

    /* Units & their orders */
    if (mr_i32(&r, &count) != 0 || count < 0 || count > 1000) return -1;
    for (i = 0; i < count; i++) {
        char uname[OW_MIS_LABEL_CAP];
        char ufile[OW_MIS_STR_CAP];
        int32_t usize = 0, uform = 0, uside = 0, uammo = 0, norders = 0;
        int16_t utype = 0;
        int32_t upos[3], uang[3];
        uint8_t uflags = 0u;
        ow_mis_unit *dst = NULL;

        if (mr_pstr(&r, uname, sizeof(uname)) != 0) return -1;
        if (mr_i32(&r, &usize) != 0) return -1;
        if (mr_i32(&r, &uform) != 0) return -1;
        if (mr_pstr(&r, ufile, sizeof(ufile)) != 0) return -1;
        if (mr_i16(&r, &utype) != 0) return -1;
        if (mr_i32(&r, &uside) != 0) return -1;
        for (j = 0; j < 3; j++) if (mr_i32(&r, &upos[j]) != 0) return -1;
        for (j = 0; j < 3; j++) if (mr_i32(&r, &uang[j]) != 0) return -1;
        if (mr_i32(&r, &uammo) != 0) return -1;
        if (mr_u8(&r, &uflags) != 0) return -1;
        if (mr_take(&r, 8u, NULL) != 0) return -1;
        if (mr_i32(&r, &norders) != 0 || norders < 0 || norders > 64) return -1;

        if (out->unit_count < OW_MIS_MAX_UNITS) {
            dst = &out->units[out->unit_count++];
            copy_str(dst->name, sizeof(dst->name), uname);
            copy_str(dst->unit_file, sizeof(dst->unit_file), ufile);
            dst->squad_size      = (uint8_t)(usize & 0xFF);
            dst->formation       = (uint8_t)(uform & 0xFF);
            dst->type_id         = utype;
            dst->side            = uside;
            dst->ammunition_type = uammo;
            dst->flags           = uflags;
            for (j = 0; j < 3; j++) {
                dst->file_pos[j]  = upos[j];
                dst->world_pos[j] = upos[j] * 32;
                dst->angles[j]    = uang[j];
            }
        }

        /* Always consume every order even if unit table was full (fixes original loader quirk). */
        for (j = 0; j < norders; j++) {
            int32_t ov[12];
            int k;
            for (k = 0; k < 12; k++) {
                if (mr_i32(&r, &ov[k]) != 0) return -1;
            }
            if (dst != NULL && dst->order_count < OW_MIS_MAX_UNIT_ORDERS) {
                ow_mis_unit_order *ord = &dst->orders[dst->order_count++];
                ord->trigger_index = ov[0];
                ord->command       = (uint8_t)(ov[1] & 0xFF);
                ord->target        = (uint8_t)(ov[2] & 0xFF);
                for (k = 0; k < 9; k++) {
                    ord->params[k] = ov[3 + k];
                }
            }
        }
    }

    /* Pickups */
    if (mr_i32(&r, &count) != 0 || count < 0 || count > 256) return -1;
    for (i = 0; i < count; i++) {
        int32_t v[6];
        for (j = 0; j < 6; j++) {
            if (mr_i32(&r, &v[j]) != 0) return -1;
        }
        if (out->pickup_count < OW_MIS_MAX_PICKUPS) {
            ow_mis_pickup *pk = &out->pickups[out->pickup_count++];
            pk->item_id         = v[0];
            pk->visible_range   = v[1];
            pk->collision_range = v[2];
            pk->file_pos[0]     = v[3];
            pk->file_pos[1]     = v[4];
            pk->file_pos[2]     = v[5];
            pk->world_pos[0]    = v[3] * 32;
            pk->world_pos[1]    = v[4] * 32;
            pk->world_pos[2]    = v[5] * 32;
        }
    }

    out->decoded_bytes  = r.pos;
    out->trailing_bytes = size - r.pos;
    return 0;
}

int ow_mis_load_vfs(const ow_vfs *vfs, const char *rel_path, ow_mis_mission *out)
{
    uint8_t *buf = NULL;
    size_t size = 0u;
    int rc;

    if (vfs == NULL || rel_path == NULL || out == NULL) {
        return -1;
    }
    if (ow_vfs_read_all(vfs, rel_path, &buf, &size) != OW_VFS_OK) {
        return -1;
    }
    rc = ow_mis_parse(buf, size, out);
    ow_vfs_free(buf);
    return rc;
}

int ow_mis_load_file(const char *os_path, ow_mis_mission *out)
{
    FILE *fp;
    long flen;
    uint8_t *buf;
    int rc;

    if (os_path == NULL || out == NULL) {
        return -1;
    }
    fp = fopen(os_path, "rb");
    if (fp == NULL) {
        return -1;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    flen = ftell(fp);
    if (flen <= 0 || flen > (4 * 1024 * 1024)) {
        fclose(fp);
        return -1;
    }
    rewind(fp);
    buf = (uint8_t *)malloc((size_t)flen);
    if (buf == NULL) {
        fclose(fp);
        return -1;
    }
    if (fread(buf, 1u, (size_t)flen, fp) != (size_t)flen) {
        free(buf);
        fclose(fp);
        return -1;
    }
    fclose(fp);
    rc = ow_mis_parse(buf, (size_t)flen, out);
    free(buf);
    return rc;
}

/* ---------------------------------------------------------------------------
 * 3. .TPC Texture Bank Loader
 * --------------------------------------------------------------------------- */

int ow_tpc_parse_copy(const uint8_t *data, size_t size, ow_tpc_bank *out)
{
    uint32_t ver, count, i;
    size_t o = 0x10u;

    if (data == NULL || size < 0x10u || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    if (memcmp(data, "TCPM", 4u) != 0) {
        return -1;
    }
    ver = rd_le32(data + 4u);
    out->timestamp = rd_le32(data + 8u);
    count = rd_le32(data + 12u);
    if (ver != 0x43u || count == 0u || count > OW_RENDERER_MAX_TEXTURES) {
        return -1;
    }

    out->raw_buf = (uint8_t *)malloc(size);
    if (out->raw_buf == NULL) {
        return -1;
    }
    memcpy(out->raw_buf, data, size);
    out->raw_size = size;
    out->count = count;

    for (i = 0u; i < count; i++) {
        uint32_t rec_sz, tim_id, flags;
        size_t q;
        uint32_t img_len;
        uint16_t w_words, h;
        uint32_t aligned;
        uint64_t expected_img;

        if (o > size || size - o < 12u) {
            ow_tpc_free(out);
            return -1;
        }
        rec_sz = rd_le32(out->raw_buf + o);
        tim_id = rd_le32(out->raw_buf + o + 4u);
        flags  = rd_le32(out->raw_buf + o + 8u);
        if (tim_id != 0x10u || (flags & 3u) != 1u) {
            ow_tpc_free(out);
            return -1;
        }

        q = o + 12u;
        if ((flags & 8u) != 0u) {
            uint32_t pal_len;
            if (size - q < 12u) {
                ow_tpc_free(out);
                return -1;
            }
            pal_len = rd_le32(out->raw_buf + q);
            if (pal_len < 12u + 512u || (size_t)pal_len > size - q) {
                ow_tpc_free(out);
                return -1;
            }
            out->tex[i].palette = (const uint16_t *)(const void *)(out->raw_buf + q + 12u);
            out->palette_owner[i] = i;
            q += (size_t)pal_len;
        } else {
            if (size - q < 4u) {
                ow_tpc_free(out);
                return -1;
            }
            out->palette_owner[i] = rd_le32(out->raw_buf + q);
            out->tex[i].palette = NULL;
            q += 4u;
        }

        if (size - q < 12u) {
            ow_tpc_free(out);
            return -1;
        }
        img_len = rd_le32(out->raw_buf + q);
        w_words = rd_le16(out->raw_buf + q + 8u);
        h       = rd_le16(out->raw_buf + q + 10u);
        expected_img = 12ull + (uint64_t)w_words * 2ull * (uint64_t)h;
        if ((size_t)img_len > size - q || (uint64_t)img_len != expected_img) {
            ow_tpc_free(out);
            return -1;
        }

        out->tex[i].pixels      = out->raw_buf + q + 12u;
        out->tex[i].width       = (uint32_t)w_words * 2u;
        out->tex[i].height      = (uint32_t)h;
        out->tex[i].see_through = (flags & 0x10u) ? 1u : 0u;
        out->tex[i].flag_40     = (flags & 0x40u) ? 1u : 0u;
        out->tex[i].flag_80     = (flags & 0x80u) ? 1u : 0u;
        out->tex[i].is_565      = 0u;

        aligned = rec_sz & ~3u;
        if (aligned < 12u || aligned > 0xFFFFFFFBu || (size_t)aligned + 4u > size - o) {
            ow_tpc_free(out);
            return -1;
        }
        o += 4u + (size_t)aligned;
    }

    for (i = 0u; i < count; i++) {
        if (out->tex[i].palette == NULL) {
            uint32_t own = out->palette_owner[i];
            if (own >= count || out->tex[own].palette == NULL) {
                ow_tpc_free(out);
                return -1;
            }
            out->tex[i].palette = out->tex[own].palette;
        }
    }
    return 0;
}

int ow_tpc_load_vfs(const ow_vfs *vfs, const char *rel_path, ow_tpc_bank *out)
{
    uint8_t *buf = NULL;
    size_t size = 0u;
    int rc;

    if (vfs == NULL || rel_path == NULL || out == NULL) {
        return -1;
    }
    if (ow_vfs_read_all(vfs, rel_path, &buf, &size) != OW_VFS_OK) {
        return -1;
    }
    rc = ow_tpc_parse_copy(buf, size, out);
    ow_vfs_free(buf);
    return rc;
}

void ow_tpc_free(ow_tpc_bank *bank)
{
    if (bank == NULL) {
        return;
    }
    free(bank->raw_buf);
    memset(bank, 0, sizeof(*bank));
}

/* ---------------------------------------------------------------------------
 * 4. .DPC Loader (Preserved Scene Graph: LOD, Zones, Switches, Volumes, HFs)
 * --------------------------------------------------------------------------- */

static int32_t wadd32(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a + (uint32_t)b);
}

static int32_t wmul32(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a * (uint32_t)b);
}

/* Exact 0x4C6610 (ow_mat3_mul_vec) matching src/hook/mat3.c:17-31. */
static void dpc_mat3_mul_vec_exact(const int32_t m[9], const int32_t v[3], int32_t out[3])
{
    int i;
    for (i = 0; i < 3; i++) {
        int32_t acc = wadd32(wmul32(m[3 * i + 1], v[1]), wmul32(v[0], m[3 * i + 0]));
        acc = wadd32(wmul32(v[2], m[3 * i + 2]), acc);
        out[i] = ashr32(acc, 12u);
    }
}

static uint8_t dpc_clamp_u8(float v)
{
    if (v <= 0.0f) return 0u;
    if (v >= 255.0f) return 255u;
    return (uint8_t)v;
}

static void dpc_batch_free(ow_dpc_batch *b)
{
    free(b->verts);
    free(b->indices);
    memset(b, 0, sizeof(*b));
}

static void dpc_mesh_geom_free(ow_dpc_mesh_geom *mg)
{
    uint32_t i;
    if (mg == NULL) return;
    for (i = 0u; i < mg->part_count; i++) {
        free(mg->parts[i].verts);
        free(mg->parts[i].normals);
        free(mg->parts[i].indices);
    }
    free(mg->parts);
    free(mg->sprites);
    memset(mg, 0, sizeof(*mg));
}

void ow_dpc_free(ow_dpc_scene *scene)
{
    uint32_t i;
    if (scene == NULL) {
        return;
    }
    for (i = 0u; i < scene->heightfield_count; i++) {
        free(scene->heightfields[i].cells);
    }
    for (i = 0u; i < scene->sg_mesh_count; i++) {
        dpc_mesh_geom_free(&scene->sg_meshes[i]);
    }
    free(scene->sg_meshes);
    free(scene->sg_zone_vols);
    free(scene->sg_lod_bands);
    free(scene->sg_children);
    free(scene->sg_nodes);
    free(scene->sg_roots);

    dpc_batch_free(&scene->untextured);
    for (i = 0u; i < OW_RENDERER_MAX_TEXTURES; i++) {
        dpc_batch_free(&scene->textured[i]);
    }
    memset(scene, 0, sizeof(*scene));
}

static int dpc_at(uint32_t ptr, uint32_t base, size_t size, uint32_t *out_off)
{
    uint32_t off;
    if (ptr < base) {
        return -1;
    }
    off = (ptr - base) & ~3u;
    if ((size_t)off >= size) {
        return -1;
    }
    *out_off = off;
    return 0;
}

static void mat3_mul(float a[3][3], float b[3][3], float out[3][3])
{
    int r, c, k;
    float tmp[3][3];
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            float sum = 0.0f;
            for (k = 0; k < 3; k++) {
                sum += a[r][k] * b[k][c];
            }
            tmp[r][c] = sum;
        }
    }
    memcpy(out, tmp, sizeof(tmp));
}

static void scene_expand_bounds(ow_dpc_scene *s, float x, float y, float z)
{
    if (!s->has_bounds) {
        s->bounds_min[0] = s->bounds_max[0] = x;
        s->bounds_min[1] = s->bounds_max[1] = y;
        s->bounds_min[2] = s->bounds_max[2] = z;
        s->has_bounds = 1;
    } else {
        if (x < s->bounds_min[0]) s->bounds_min[0] = x;
        if (y < s->bounds_min[1]) s->bounds_min[1] = y;
        if (z < s->bounds_min[2]) s->bounds_min[2] = z;
        if (x > s->bounds_max[0]) s->bounds_max[0] = x;
        if (y > s->bounds_max[1]) s->bounds_max[1] = y;
        if (z > s->bounds_max[2]) s->bounds_max[2] = z;
    }
}

static ow_dpc_mesh_part *dpc_mesh_get_part(ow_dpc_mesh_geom *mg,
                                           int32_t tex_slot,
                                           uint32_t blend_mode,
                                           uint32_t wrap_uv,
                                           uint32_t fog_disable)
{
    uint32_t i;
    for (i = 0u; i < mg->part_count; i++) {
        ow_dpc_mesh_part *p = &mg->parts[i];
        if (p->tex_slot == tex_slot &&
            p->blend_mode == blend_mode &&
            p->wrap_uv == wrap_uv &&
            p->fog_disable == fog_disable) {
            return p;
        }
    }
    if (mg->part_count >= mg->part_cap) {
        uint32_t ncap = (mg->part_cap == 0u) ? 4u : (mg->part_cap * 2u);
        ow_dpc_mesh_part *np = (ow_dpc_mesh_part *)realloc(
            mg->parts, (size_t)ncap * sizeof(ow_dpc_mesh_part));
        if (np == NULL) return NULL;
        mg->parts = np;
        mg->part_cap = ncap;
    }
    memset(&mg->parts[mg->part_count], 0, sizeof(ow_dpc_mesh_part));
    mg->parts[mg->part_count].tex_slot    = tex_slot;
    mg->parts[mg->part_count].blend_mode  = blend_mode;
    mg->parts[mg->part_count].wrap_uv     = wrap_uv;
    mg->parts[mg->part_count].fog_disable = fog_disable;
    return &mg->parts[mg->part_count++];
}

static int dpc_part_push_tri(ow_dpc_mesh_part *p,
                             const ow_gpu_vertex tri[3],
                             const float *nrm9)
{
    uint32_t base = p->vcount;
    if (p->vcount > 0x3FFFFFFCu || p->icount > 0x3FFFFFFCu) {
        return -1;
    }
    if (p->vcount + 3u > p->vcap) {
        uint32_t ncap = (p->vcap == 0u) ? 24u : (p->vcap * 2u);
        ow_gpu_vertex *nv = (ow_gpu_vertex *)realloc(p->verts, (size_t)ncap * sizeof(ow_gpu_vertex));
        float *nn;
        if (nv == NULL) return -1;
        p->verts = nv;
        nn = (float *)realloc(p->normals, (size_t)ncap * 3u * sizeof(float));
        if (nn == NULL) return -1;
        p->normals = nn;
        p->vcap = ncap;
    }
    if (p->icount + 3u > p->icap) {
        uint32_t ncap = (p->icap == 0u) ? 24u : (p->icap * 2u);
        uint32_t *ni = (uint32_t *)realloc(p->indices, (size_t)ncap * sizeof(uint32_t));
        if (ni == NULL) return -1;
        p->indices = ni;
        p->icap = ncap;
    }
    memcpy(p->verts + base, tri, 3u * sizeof(ow_gpu_vertex));
    memcpy(p->normals + (size_t)base * 3u, nrm9, 9u * sizeof(float));
    p->indices[p->icount++] = base + 0u;
    p->indices[p->icount++] = base + 1u;
    p->indices[p->icount++] = base + 2u;
    p->vcount += 3u;
    return 0;
}

static int32_t dpc_parse_mesh_local(const uint8_t *data, size_t size, uint32_t base,
                                    uint32_t mesh_off, const ow_tpc_bank *tpc,
                                    ow_dpc_scene *scene)
{
    uint32_t vbase = 0u, p = 0u, n_polys, pi;
    ow_dpc_mesh_geom *mg;
    int32_t mesh_idx;

    if ((size_t)mesh_off + 0x14u > size) return -1;
    if (scene->sg_mesh_count >= scene->sg_mesh_cap) {
        uint32_t ncap = (scene->sg_mesh_cap == 0u) ? 64u : (scene->sg_mesh_cap * 2u);
        ow_dpc_mesh_geom *nm = (ow_dpc_mesh_geom *)realloc(
            scene->sg_meshes, (size_t)ncap * sizeof(ow_dpc_mesh_geom));
        if (nm == NULL) return -1;
        scene->sg_meshes = nm;
        scene->sg_mesh_cap = ncap;
    }
    mesh_idx = (int32_t)scene->sg_mesh_count++;
    mg = &scene->sg_meshes[mesh_idx];
    memset(mg, 0, sizeof(*mg));
    mg->node_offset = mesh_off;
    mg->special_id  = rd_le16(data + mesh_off + 2u);
    if ((size_t)mesh_off + 0x2Cu <= size) {
        mg->sphere_center[0] = rd_le32s(data + mesh_off + 0x1Cu);
        mg->sphere_center[1] = rd_le32s(data + mesh_off + 0x20u);
        mg->sphere_center[2] = rd_le32s(data + mesh_off + 0x24u);
        mg->sphere_radius    = rd_le32s(data + mesh_off + 0x28u);
    }

    if (dpc_at(rd_le32(data + mesh_off + 4u), base, size, &vbase) != 0) return mesh_idx;
    if (dpc_at(rd_le32(data + mesh_off + 0x0Cu), base, size, &p) != 0) return mesh_idx;
    n_polys = rd_le32(data + mesh_off + 0x10u);

    for (pi = 0u; pi < n_polys; pi++) {
        uint8_t length_words, kind, uv_count, repeat_uv;
        uint32_t colour, fog_disable;
        uint16_t slots[4];
        int32_t tex_slot = -1;
        uint16_t uvs[4][2];
        ow_gpu_vertex corners[4];
        float fnrm[3];
        int n_corners = 0;
        int ci;
        uint8_t base_r, base_g, base_b;

        if ((size_t)p + 0x1Cu > size) break;
        length_words = data[p + 2u];
        if (length_words == 0u) break;

        slots[0]    = rd_le16(data + p + 4u);
        slots[1]    = rd_le16(data + p + 6u);
        slots[2]    = rd_le16(data + p + 8u);
        slots[3]    = rd_le16(data + p + 10u);
        kind        = data[p + 0x12u] & 7u;
        fog_disable = ((rd_le32(data + p + 0x14u) & 0x7Eu) == 0x7Eu) ? 1u : 0u;
        colour      = rd_le32(data + p + 0x18u) & 0xFFFFFFu;
        uv_count    = data[p] & 0x7Fu;
        repeat_uv   = (data[p] & 0x80u) ? 1u : 0u;

        fnrm[0] = (float)rd_le16s(data + p + 12u) / 4096.0f;
        fnrm[1] = (float)rd_le16s(data + p + 14u) / 4096.0f;
        fnrm[2] = (float)rd_le16s(data + p + 16u) / 4096.0f;

        base_r = (uint8_t)((colour >> 16) & 0xFFu);
        base_g = (uint8_t)((colour >> 8) & 0xFFu);
        base_b = (uint8_t)(colour & 0xFFu);
        if (base_r == 0u && base_g == 0u && base_b == 0u) {
            base_r = base_g = base_b = 196u;
        }

        memset(uvs, 0, sizeof(uvs));
        if (tpc != NULL && uv_count >= 3u && uv_count <= 4u) {
            uint64_t uv_at64 = (uint64_t)p + 0x18u + 4u * (uint64_t)((data[p + 0x13u] >> 4) & 7u);
            if (uv_at64 + (uint64_t)uv_count * 4u + 2u <= (uint64_t)size) {
                uint32_t uv_at = (uint32_t)uv_at64;
                uint32_t ui;
                uint16_t tword;
                for (ui = 0u; ui < uv_count; ui++) {
                    uvs[ui][0] = rd_le16(data + uv_at + ui * 4u);
                    uvs[ui][1] = rd_le16(data + uv_at + ui * 4u + 2u);
                }
                tword = rd_le16(data + uv_at + uv_count * 4u);
                tex_slot = (int32_t)(tword & 0x1FFu);
                if (tex_slot < 0 || (uint32_t)tex_slot >= tpc->count) {
                    tex_slot = -1;
                }
            }
        }

        if (kind == 3u || kind == 4u) {
            static const int ord_tri[3]  = { 0, 2, 1 };
            static const int ord_quad[4] = { 0, 3, 2, 1 };
            const int *ord = (kind == 4u) ? ord_quad : ord_tri;
            float tw = (tex_slot >= 0 && tpc != NULL && tpc->tex[tex_slot].width > 0u)
                     ? (float)tpc->tex[tex_slot].width : 1.0f;
            float th = (tex_slot >= 0 && tpc != NULL && tpc->tex[tex_slot].height > 0u)
                     ? (float)tpc->tex[tex_slot].height : 1.0f;
            n_corners = (kind == 4u) ? 4 : 3;

            for (ci = 0; ci < n_corners; ci++) {
                int sidx = ord[ci];
                uint64_t voff64 = (uint64_t)vbase + (uint64_t)slots[sidx] * 8u;
                uint32_t voff;
                if (voff64 + 6u > (uint64_t)size) {
                    n_corners = 0;
                    break;
                }
                voff = (uint32_t)voff64;
                corners[ci].x = (float)rd_le16s(data + voff + 0u);
                corners[ci].y = (float)rd_le16s(data + voff + 2u);
                corners[ci].z = (float)rd_le16s(data + voff + 4u);
                corners[ci].w = 1.0f;
                corners[ci].u = (tex_slot >= 0 && (uint32_t)sidx < uv_count)
                              ? ((float)uvs[sidx][0] / tw) : 0.0f;
                corners[ci].v = (tex_slot >= 0 && (uint32_t)sidx < uv_count)
                              ? ((float)uvs[sidx][1] / th) : 0.0f;
                corners[ci].rgba[0] = (tex_slot >= 0) ? 255u : base_r;
                corners[ci].rgba[1] = (tex_slot >= 0) ? 255u : base_g;
                corners[ci].rgba[2] = (tex_slot >= 0) ? 255u : base_b;
                corners[ci].rgba[3] = 255u;
                corners[ci].view_dist = 0.0f;
            }

            if (n_corners >= 3) {
                uint32_t bmode = (tex_slot >= 0 && tpc != NULL && tpc->tex[tex_slot].see_through)
                               ? (uint32_t)OW_BLEND_ALPHA_KEY
                               : (uint32_t)OW_BLEND_OPAQUE;
                ow_dpc_mesh_part *part = dpc_mesh_get_part(mg, tex_slot, bmode, repeat_uv, fog_disable);
                if (part != NULL) {
                    ow_gpu_vertex t0[3];
                    float n3[3][3];
                    n3[0][0] = n3[1][0] = n3[2][0] = fnrm[0];
                    n3[0][1] = n3[1][1] = n3[2][1] = fnrm[1];
                    n3[0][2] = n3[1][2] = n3[2][2] = fnrm[2];
                    t0[0] = corners[0]; t0[1] = corners[1]; t0[2] = corners[2];
                    if (dpc_part_push_tri(part, t0, &n3[0][0]) == 0) {
                        mg->tri_count++;
                    }
                    if (n_corners == 4) {
                        ow_gpu_vertex t1[3];
                        t1[0] = corners[0]; t1[1] = corners[2]; t1[2] = corners[3];
                        if (dpc_part_push_tri(part, t1, &n3[0][0]) == 0) {
                            mg->tri_count++;
                        }
                    }
                }
            }
        } else if (kind == 0u || kind == 1u) {
            /* Sprite (kind 0, 0x4D6E10) or Z-axis vertical sprite (kind 1, 0x4D6F40),
             * heavily used by Outwars LOD bands 1..2 for pillars, lamps, and foliage. */
            uint64_t voff64 = (uint64_t)vbase + (uint64_t)slots[0] * 8u;
            if (voff64 + 6u <= (uint64_t)size) {
                uint32_t voff = (uint32_t)voff64;
                float tw = (tex_slot >= 0 && tpc != NULL && tpc->tex[tex_slot].width > 0u)
                         ? (float)tpc->tex[tex_slot].width : 1.0f;
                float th = (tex_slot >= 0 && tpc != NULL && tpc->tex[tex_slot].height > 0u)
                         ? (float)tpc->tex[tex_slot].height : 1.0f;
                uint32_t bmode = (tex_slot >= 0 && tpc != NULL && tpc->tex[tex_slot].see_through)
                               ? (uint32_t)OW_BLEND_ALPHA_KEY
                               : (uint32_t)OW_BLEND_OPAQUE;
                if (mg->sprite_count >= mg->sprite_cap) {
                    uint32_t ncap = (mg->sprite_cap == 0u) ? 4u : (mg->sprite_cap * 2u);
                    ow_dpc_sprite *ns = (ow_dpc_sprite *)realloc(
                        mg->sprites, (size_t)ncap * sizeof(ow_dpc_sprite));
                    if (ns != NULL) {
                        mg->sprites = ns;
                        mg->sprite_cap = ncap;
                    }
                }
                if (mg->sprite_count < mg->sprite_cap) {
                    ow_dpc_sprite *sp = &mg->sprites[mg->sprite_count++];
                    uint32_t si;
                    memset(sp, 0, sizeof(*sp));
                    sp->tex_slot    = tex_slot;
                    sp->blend_mode  = bmode;
                    sp->wrap_uv     = repeat_uv;
                    sp->fog_disable = fog_disable;
                    sp->is_vertical = (uint8_t)kind;
                    sp->rgba[0]     = (tex_slot >= 0) ? 255u : base_r;
                    sp->rgba[1]     = (tex_slot >= 0) ? 255u : base_g;
                    sp->rgba[2]     = (tex_slot >= 0) ? 255u : base_b;
                    sp->rgba[3]     = 255u;
                    sp->center[0]   = (float)rd_le16s(data + voff + 0u);
                    sp->center[1]   = (float)rd_le16s(data + voff + 2u);
                    sp->center[2]   = (float)rd_le16s(data + voff + 4u);
                    sp->half_w      = (float)(int16_t)slots[1];
                    sp->half_h      = (float)(int16_t)slots[2];
                    for (si = 0u; si < 4u; si++) {
                        sp->u[si] = (tex_slot >= 0 && si < uv_count) ? ((float)uvs[si][0] / tw) : ((si == 1u || si == 2u) ? 1.0f : 0.0f);
                        sp->v[si] = (tex_slot >= 0 && si < uv_count) ? ((float)uvs[si][1] / th) : ((si == 2u || si == 3u) ? 1.0f : 0.0f);
                    }
                    mg->tri_count += 2u;
                }
            }
        }
        if ((size_t)p + (size_t)length_words * 4u > size) {
            break;
        }
        p += (uint32_t)length_words * 4u;
    }

    scene->total_meshes++;
    scene->total_tris += mg->tri_count;
    return mesh_idx;
}

typedef struct dpc_map_entry {
    uint32_t offset;
    int32_t  node_idx;
    uint8_t  color; /* 0 = empty, 1 = visiting (on stack), 2 = done */
} dpc_map_entry;

typedef struct dpc_build_ctx {
    const uint8_t     *data;
    size_t             size;
    uint32_t           base;
    const ow_tpc_bank *tpc;
    ow_dpc_scene      *scene;
    dpc_map_entry     *map;
    uint32_t           map_cap;
    uint32_t           map_used;
    int                fatal_error;
} dpc_build_ctx;

static int dpc_map_grow(dpc_build_ctx *ctx)
{
    uint32_t ncap = (ctx->map_cap == 0u) ? 512u : (ctx->map_cap * 2u);
    dpc_map_entry *nm = (dpc_map_entry *)calloc(ncap, sizeof(dpc_map_entry));
    uint32_t i;
    if (nm == NULL) {
        ctx->fatal_error = 1;
        return -1;
    }
    for (i = 0u; i < ctx->map_cap; i++) {
        if (ctx->map[i].color != 0u) {
            uint32_t slot = (ctx->map[i].offset * 2654435761u) & (ncap - 1u);
            while (nm[slot].color != 0u) {
                slot = (slot + 1u) & (ncap - 1u);
            }
            nm[slot] = ctx->map[i];
        }
    }
    free(ctx->map);
    ctx->map = nm;
    ctx->map_cap = ncap;
    return 0;
}

static dpc_map_entry *dpc_map_find(dpc_build_ctx *ctx, uint32_t off)
{
    uint32_t slot;
    if (ctx->map_cap == 0u) return NULL;
    slot = (off * 2654435761u) & (ctx->map_cap - 1u);
    while (ctx->map[slot].color != 0u) {
        if (ctx->map[slot].offset == off) {
            return &ctx->map[slot];
        }
        slot = (slot + 1u) & (ctx->map_cap - 1u);
    }
    return NULL;
}

static dpc_map_entry *dpc_map_insert(dpc_build_ctx *ctx, uint32_t off, int32_t node_idx)
{
    uint32_t slot;
    if (ctx->map_used * 2u >= ctx->map_cap) {
        if (dpc_map_grow(ctx) != 0) return NULL;
    }
    slot = (off * 2654435761u) & (ctx->map_cap - 1u);
    while (ctx->map[slot].color != 0u) {
        if (ctx->map[slot].offset == off) {
            return &ctx->map[slot];
        }
        slot = (slot + 1u) & (ctx->map_cap - 1u);
    }
    ctx->map[slot].offset   = off;
    ctx->map[slot].node_idx = node_idx;
    ctx->map[slot].color    = 1u;
    ctx->map_used++;
    return &ctx->map[slot];
}

static int32_t dpc_sg_alloc_node(ow_dpc_scene *s)
{
    int32_t idx;
    if (s->sg_node_count >= 131072u) return -1;
    if (s->sg_node_count >= s->sg_node_cap) {
        uint32_t ncap = (s->sg_node_cap == 0u) ? 256u : (s->sg_node_cap * 2u);
        ow_dpc_sg_node *nn = (ow_dpc_sg_node *)realloc(
            s->sg_nodes, (size_t)ncap * sizeof(ow_dpc_sg_node));
        if (nn == NULL) return -1;
        s->sg_nodes = nn;
        s->sg_node_cap = ncap;
    }
    idx = (int32_t)s->sg_node_count++;
    memset(&s->sg_nodes[idx], 0, sizeof(ow_dpc_sg_node));
    s->sg_nodes[idx].mesh_index   = -1;
    s->sg_nodes[idx].switch_index = -1;
    s->sg_nodes[idx].zone_outside = -1;
    s->sg_nodes[idx].zone_inside  = -1;
    return idx;
}

static int dpc_sg_append_children(ow_dpc_scene *s, const int32_t *kids, uint32_t nkids,
                                  uint32_t *out_first)
{
    if (nkids == 0u) {
        *out_first = s->sg_child_count;
        return 0;
    }
    if (s->sg_child_count + nkids > s->sg_child_cap) {
        uint32_t ncap = (s->sg_child_cap == 0u) ? 512u : s->sg_child_cap;
        int32_t *nc;
        while (ncap < s->sg_child_count + nkids) ncap *= 2u;
        nc = (int32_t *)realloc(s->sg_children, (size_t)ncap * sizeof(int32_t));
        if (nc == NULL) return -1;
        s->sg_children = nc;
        s->sg_child_cap = ncap;
    }
    *out_first = s->sg_child_count;
    memcpy(s->sg_children + s->sg_child_count, kids, (size_t)nkids * sizeof(int32_t));
    s->sg_child_count += nkids;
    return 0;
}

static int dpc_sg_append_lod_bands(ow_dpc_scene *s, const ow_dpc_lod_band *bands, uint32_t nbands,
                                   uint32_t *out_first)
{
    if (nbands == 0u) {
        *out_first = s->sg_lod_band_count;
        return 0;
    }
    if (s->sg_lod_band_count + nbands > s->sg_lod_band_cap) {
        uint32_t ncap = (s->sg_lod_band_cap == 0u) ? 128u : s->sg_lod_band_cap;
        ow_dpc_lod_band *nb;
        while (ncap < s->sg_lod_band_count + nbands) ncap *= 2u;
        nb = (ow_dpc_lod_band *)realloc(s->sg_lod_bands, (size_t)ncap * sizeof(ow_dpc_lod_band));
        if (nb == NULL) return -1;
        s->sg_lod_bands = nb;
        s->sg_lod_band_cap = ncap;
    }
    *out_first = s->sg_lod_band_count;
    memcpy(s->sg_lod_bands + s->sg_lod_band_count, bands, (size_t)nbands * sizeof(ow_dpc_lod_band));
    s->sg_lod_band_count += nbands;
    return 0;
}

static int dpc_sg_append_zone_vols(ow_dpc_scene *s, const ow_dpc_zone_volume *vols, uint32_t nvols,
                                   uint32_t *out_first)
{
    if (nvols == 0u) {
        *out_first = s->sg_zone_vol_count;
        return 0;
    }
    if (s->sg_zone_vol_count + nvols > s->sg_zone_vol_cap) {
        uint32_t ncap = (s->sg_zone_vol_cap == 0u) ? 64u : s->sg_zone_vol_cap;
        ow_dpc_zone_volume *nv;
        while (ncap < s->sg_zone_vol_count + nvols) ncap *= 2u;
        nv = (ow_dpc_zone_volume *)realloc(s->sg_zone_vols, (size_t)ncap * sizeof(ow_dpc_zone_volume));
        if (nv == NULL) return -1;
        s->sg_zone_vols = nv;
        s->sg_zone_vol_cap = ncap;
    }
    *out_first = s->sg_zone_vol_count;
    memcpy(s->sg_zone_vols + s->sg_zone_vol_count, vols, (size_t)nvols * sizeof(ow_dpc_zone_volume));
    s->sg_zone_vol_count += nvols;
    return 0;
}

static int32_t dpc_build_node(dpc_build_ctx *ctx, uint32_t o, uint32_t depth)
{
    const uint8_t *data = ctx->data;
    size_t size = ctx->size;
    uint32_t base = ctx->base;
    ow_dpc_scene *scene = ctx->scene;
    dpc_map_entry *ent;
    int32_t node_idx;
    uint8_t op;
    uint32_t i;

    if (ctx->fatal_error || (size_t)o >= size) {
        return -1;
    }
    ent = dpc_map_find(ctx, o);
    if (ent != NULL) {
        if (ent->color == 1u) {
            /* Back-edge cycle in malformed .DPC file */
            ctx->fatal_error = 1;
            return -2;
        }
        return ent->node_idx;
    }
    if (depth >= 128u) {
        ctx->fatal_error = 1;
        return -2;
    }

    node_idx = dpc_sg_alloc_node(scene);
    if (node_idx < 0) {
        ctx->fatal_error = 1;
        return -2;
    }
    if (dpc_map_insert(ctx, o, node_idx) == NULL) {
        ctx->fatal_error = 1;
        return -2;
    }

    op = data[o];
    scene->total_nodes++;
    scene->sg_nodes[node_idx].opcode      = op;
    scene->sg_nodes[node_idx].node_offset = o;
    if ((size_t)o + 4u <= size) {
        scene->sg_nodes[node_idx].special_id = rd_le16(data + o + 2u);
    }

    if (op == 0u) {
        int32_t midx = dpc_parse_mesh_local(data, size, base, o, ctx->tpc, scene);
        scene->sg_nodes[node_idx].mesh_index = midx;
    } else if (op == 1u) {
        if ((size_t)o + 0x18u <= size) {
            uint32_t cnt = data[o + 0x14u];
            int32_t kids[256];
            uint32_t nkids = 0u, first_c = 0u;
            scene->sg_nodes[node_idx].vec3[0] = rd_le32s(data + o + 0x04u);
            scene->sg_nodes[node_idx].vec3[1] = rd_le32s(data + o + 0x08u);
            scene->sg_nodes[node_idx].vec3[2] = rd_le32s(data + o + 0x0Cu);
            scene->sg_nodes[node_idx].radius  = rd_le32s(data + o + 0x10u);
            scene->sg_nodes[node_idx].flags   = data[o + 0x15u];
            for (i = 0u; i < cnt && nkids < 256u; i++) {
                uint32_t coff = 0u;
                if ((size_t)o + 0x18u + (size_t)i * 4u + 4u <= size &&
                    dpc_at(rd_le32(data + o + 0x18u + i * 4u), base, size, &coff) == 0) {
                    int32_t ci = dpc_build_node(ctx, coff, depth + 1u);
                    if (ctx->fatal_error) return -2;
                    if (ci >= 0) kids[nkids++] = ci;
                }
            }
            if (dpc_sg_append_children(scene, kids, nkids, &first_c) != 0) {
                ctx->fatal_error = 1;
                return -2;
            }
            scene->sg_nodes[node_idx].first_child = first_c;
            scene->sg_nodes[node_idx].child_count = nkids;
        }
    } else if (op == 2u) {
        if ((size_t)o + 0x14u <= size) {
            uint32_t cnt = rd_le32(data + o + 0x10u);
            uint32_t max_cnt = (uint32_t)(((uint64_t)size - (uint64_t)o - 0x14u) / 4u);
            ow_dpc_lod_band bands[64];
            uint32_t nbands = 0u, first_b = 0u;
            if (cnt > max_cnt) cnt = max_cnt;
            if (cnt > 64u) cnt = 64u;
            scene->sg_nodes[node_idx].vec3[0] = rd_le32s(data + o + 0x04u);
            scene->sg_nodes[node_idx].vec3[1] = rd_le32s(data + o + 0x08u);
            scene->sg_nodes[node_idx].vec3[2] = rd_le32s(data + o + 0x0Cu);
            for (i = 0u; i < cnt; i++) {
                uint32_t rec = 0u, coff = 0u;
                if (dpc_at(rd_le32(data + o + 0x14u + i * 4u), base, size, &rec) == 0 &&
                    (size_t)rec + 12u <= size) {
                    ow_dpc_lod_band bnd;
                    bnd.far_dist   = rd_le32(data + rec + 0u);
                    bnd.near_dist  = rd_le32(data + rec + 4u);
                    bnd.child_node = -1;
                    if (dpc_at(rd_le32(data + rec + 8u), base, size, &coff) == 0) {
                        int32_t ci = dpc_build_node(ctx, coff, depth + 1u);
                        if (ctx->fatal_error) return -2;
                        bnd.child_node = ci;
                    }
                    bands[nbands++] = bnd;
                }
            }
            if (dpc_sg_append_lod_bands(scene, bands, nbands, &first_b) != 0) {
                ctx->fatal_error = 1;
                return -2;
            }
            scene->sg_nodes[node_idx].first_band = first_b;
            scene->sg_nodes[node_idx].band_count = nbands;
            scene->total_lod_nodes++;
        }
    } else if (op == 3u) {
        if ((size_t)o + 0x20u <= size) {
            uint32_t cnt = data[o + 0x0Bu];
            int32_t kids[256];
            uint32_t nkids = 0u, first_c = 0u;
            scene->sg_nodes[node_idx].anim_type     = data[o + 0x0Au];
            scene->sg_nodes[node_idx].default_state = data[o + 0x0Cu];
            for (i = 0u; i < cnt && nkids < 256u; i++) {
                uint32_t coff = 0u;
                int32_t ci = -1;
                if ((size_t)o + 0x20u + (size_t)i * 4u + 4u <= size &&
                    dpc_at(rd_le32(data + o + 0x20u + i * 4u), base, size, &coff) == 0) {
                    ci = dpc_build_node(ctx, coff, depth + 1u);
                    if (ctx->fatal_error) return -2;
                }
                kids[nkids++] = ci;
            }
            if (dpc_sg_append_children(scene, kids, nkids, &first_c) != 0) {
                ctx->fatal_error = 1;
                return -2;
            }
            scene->sg_nodes[node_idx].first_child = first_c;
            scene->sg_nodes[node_idx].child_count = nkids;
        }
    } else if (op == 4u) {
        if ((size_t)o + 0x14u <= size) {
            uint32_t cnt = data[o + 0x12u];
            int32_t kids[256];
            uint32_t nkids = 0u, first_c = 0u;
            scene->sg_nodes[node_idx].vec3[0] = rd_le32s(data + o + 0x04u);
            scene->sg_nodes[node_idx].vec3[1] = rd_le32s(data + o + 0x08u);
            scene->sg_nodes[node_idx].vec3[2] = rd_le32s(data + o + 0x0Cu);
            scene->sg_nodes[node_idx].flags   = data[o + 0x13u];
            for (i = 0u; i < cnt && nkids < 256u; i++) {
                uint32_t coff = 0u;
                if ((size_t)o + 0x14u + (size_t)i * 4u + 4u <= size &&
                    dpc_at(rd_le32(data + o + 0x14u + i * 4u), base, size, &coff) == 0) {
                    int32_t ci = dpc_build_node(ctx, coff, depth + 1u);
                    if (ctx->fatal_error) return -2;
                    if (ci >= 0) kids[nkids++] = ci;
                }
            }
            if (dpc_sg_append_children(scene, kids, nkids, &first_c) != 0) {
                ctx->fatal_error = 1;
                return -2;
            }
            scene->sg_nodes[node_idx].first_child = first_c;
            scene->sg_nodes[node_idx].child_count = nkids;
        }
    } else if (op == 5u) {
        if ((size_t)o + 0x38u <= size) {
            uint32_t cnt = data[o + 0x36u];
            int32_t kids[256];
            uint32_t nkids = 0u, first_c = 0u;
            for (i = 0u; i < 9u; i++) {
                scene->sg_nodes[node_idx].mat_fixed[i] = rd_le32s(data + o + 0x04u + i * 4u);
            }
            scene->sg_nodes[node_idx].vec3[0]  = rd_le32s(data + o + 0x28u);
            scene->sg_nodes[node_idx].vec3[1]  = rd_le32s(data + o + 0x2Cu);
            scene->sg_nodes[node_idx].vec3[2]  = rd_le32s(data + o + 0x30u);
            scene->sg_nodes[node_idx].bone_id  = rd_le16(data + o + 0x34u);
            scene->sg_nodes[node_idx].flags    = data[o + 0x37u];
            for (i = 0u; i < cnt && nkids < 256u; i++) {
                uint32_t coff = 0u;
                if ((size_t)o + 0x38u + (size_t)i * 4u + 4u <= size &&
                    dpc_at(rd_le32(data + o + 0x38u + i * 4u), base, size, &coff) == 0) {
                    int32_t ci = dpc_build_node(ctx, coff, depth + 1u);
                    if (ctx->fatal_error) return -2;
                    if (ci >= 0) kids[nkids++] = ci;
                }
            }
            if (dpc_sg_append_children(scene, kids, nkids, &first_c) != 0) {
                ctx->fatal_error = 1;
                return -2;
            }
            scene->sg_nodes[node_idx].first_child = first_c;
            scene->sg_nodes[node_idx].child_count = nkids;
        }
    } else if (op == 9u) {
        if ((size_t)o + 0x10u <= size) {
            uint16_t sid  = rd_le16(data + o + 2u);
            uint16_t inst = rd_le16(data + o + 4u);
            uint8_t  cnt  = data[o + 6u];
            uint8_t  sel  = data[o + 7u];
            int32_t  sw_idx = -1;
            int32_t  kids[256];
            uint32_t nkids = 0u, first_c = 0u;

            for (i = 0u; i < scene->switch_count; i++) {
                if (scene->switches[i].node_offset == o) {
                    sw_idx = (int32_t)i;
                    break;
                }
            }
            if (sw_idx < 0 && scene->switch_count < OW_DPC_MAX_SWITCHES) {
                ow_dpc_switch *sw = &scene->switches[scene->switch_count];
                sw_idx            = (int32_t)scene->switch_count++;
                sw->node_offset   = o;
                sw->special_id    = sid;
                sw->instance      = inst;
                sw->child_count   = cnt;
                sw->initial_state = sel;
                sw->state         = sel;
                sw->destroyed     = 0;
            }
            scene->sg_nodes[node_idx].instance      = inst;
            scene->sg_nodes[node_idx].default_state = sel;
            scene->sg_nodes[node_idx].switch_index  = sw_idx;

            for (i = 0u; i < (uint32_t)cnt && nkids < 256u; i++) {
                uint32_t coff = 0u;
                int32_t ci = -1;
                if ((size_t)o + 0x10u + (size_t)i * 4u + 4u <= size &&
                    dpc_at(rd_le32(data + o + 0x10u + i * 4u), base, size, &coff) == 0) {
                    ci = dpc_build_node(ctx, coff, depth + 1u);
                    if (ctx->fatal_error) return -2;
                }
                kids[nkids++] = ci;
            }
            if (dpc_sg_append_children(scene, kids, nkids, &first_c) != 0) {
                ctx->fatal_error = 1;
                return -2;
            }
            scene->sg_nodes[node_idx].first_child = first_c;
            scene->sg_nodes[node_idx].child_count = nkids;
        }
    } else if (op == 11u) {
        if ((size_t)o + 0x10u <= size) {
            uint8_t flags   = data[o + 4u];
            uint32_t vc     = data[o + 6u];
            uint32_t out_off = 0u, in_off = 0u;
            int32_t out_node = -1, in_node = -1;
            ow_dpc_zone_volume vols[64];
            uint32_t nvols = 0u, first_v = 0u;

            if (vc > 64u) vc = 64u;
            for (i = 0u; i < vc; i++) {
                uint32_t voff = 0u;
                if ((size_t)o + 0x10u + (size_t)i * 4u + 4u <= size &&
                    dpc_at(rd_le32(data + o + 0x10u + i * 4u), base, size, &voff) == 0 &&
                    (size_t)voff + 0x34u <= size) {
                    ow_dpc_zone_volume zv;
                    uint8_t pc = data[voff];
                    int k;
                    memset(&zv, 0, sizeof(zv));
                    if (pc > 6u) pc = 6u;
                    zv.plane_count = pc;
                    for (k = 0; k < 9; k++) {
                        zv.m0[k] = rd_le32s(data + voff + 0x04u + (uint32_t)k * 4u);
                    }
                    for (k = 0; k < 3; k++) {
                        zv.d0[k] = rd_le32s(data + voff + 0x28u + (uint32_t)k * 4u);
                    }
                    if (pc > 3u && (size_t)voff + 0x64u <= size) {
                        for (k = 0; k < 9; k++) {
                            zv.m1[k] = rd_le32s(data + voff + 0x34u + (uint32_t)k * 4u);
                        }
                        for (k = 0; k < 3; k++) {
                            zv.d1[k] = rd_le32s(data + voff + 0x58u + (uint32_t)k * 4u);
                        }
                    }
                    vols[nvols++] = zv;
                }
            }
            if (dpc_sg_append_zone_vols(scene, vols, nvols, &first_v) != 0) {
                ctx->fatal_error = 1;
                return -2;
            }
            if (dpc_at(rd_le32(data + o + 0x08u), base, size, &out_off) == 0) {
                out_node = dpc_build_node(ctx, out_off, depth + 1u);
                if (ctx->fatal_error) return -2;
            }
            if (dpc_at(rd_le32(data + o + 0x0Cu), base, size, &in_off) == 0) {
                in_node = dpc_build_node(ctx, in_off, depth + 1u);
                if (ctx->fatal_error) return -2;
            }
            scene->sg_nodes[node_idx].flags          = flags;
            scene->sg_nodes[node_idx].zone_outside   = out_node;
            scene->sg_nodes[node_idx].zone_inside    = in_node;
            scene->sg_nodes[node_idx].first_zone_vol = first_v;
            scene->sg_nodes[node_idx].zone_vol_count = nvols;
            scene->total_zone_nodes++;
        }
    } else if (op == 12u) {
        if ((size_t)o + 0x08u <= size) {
            int32_t child_shift = (int32_t)rd_le16(data + o + 4u);
            uint32_t cnt        = rd_le16(data + o + 6u);
            int32_t kids[256];
            uint32_t nkids = 0u, first_c = 0u;
            scene->sg_nodes[node_idx].scale_shift = child_shift;
            for (i = 0u; i < cnt && nkids < 256u; i++) {
                uint32_t coff = 0u;
                if ((size_t)o + 0x08u + (size_t)i * 4u + 4u <= size &&
                    dpc_at(rd_le32(data + o + 0x08u + i * 4u), base, size, &coff) == 0) {
                    int32_t ci = dpc_build_node(ctx, coff, depth + 1u);
                    if (ctx->fatal_error) return -2;
                    if (ci >= 0) kids[nkids++] = ci;
                }
            }
            if (dpc_sg_append_children(scene, kids, nkids, &first_c) != 0) {
                ctx->fatal_error = 1;
                return -2;
            }
            scene->sg_nodes[node_idx].first_child = first_c;
            scene->sg_nodes[node_idx].child_count = nkids;
        }
    } else if (op == 15u) {
        if ((size_t)o + 0x0Cu <= size) {
            uint32_t cnt = data[o + 0x0Au];
            int32_t kids[256];
            uint32_t nkids = 0u, first_c = 0u;
            for (i = 0u; i < cnt && nkids < 256u; i++) {
                uint32_t coff = 0u;
                if ((size_t)o + 0x0Cu + (size_t)i * 4u + 4u <= size &&
                    dpc_at(rd_le32(data + o + 0x0Cu + i * 4u), base, size, &coff) == 0) {
                    int32_t ci = dpc_build_node(ctx, coff, depth + 1u);
                    if (ctx->fatal_error) return -2;
                    if (ci >= 0) kids[nkids++] = ci;
                }
            }
            if (dpc_sg_append_children(scene, kids, nkids, &first_c) != 0) {
                ctx->fatal_error = 1;
                return -2;
            }
            scene->sg_nodes[node_idx].first_child = first_c;
            scene->sg_nodes[node_idx].child_count = nkids;
        }
    }

    ent = dpc_map_find(ctx, o);
    if (ent != NULL) {
        ent->color = 2u;
    }
    return node_idx;
}

typedef struct dpc_meta_frame {
    int32_t node_idx;
    float   rot[3][3];
    float   move[3];
    float   scale;
    int32_t shift;
    int32_t parent_tx[3];
} dpc_meta_frame;

/* Pass 2: Extract heightfields (op 15), trigger volumes (op 13), and scene bounds
 * from the preserved DAG without flattening any mesh triangles. */
static void dpc_extract_metadata(const uint8_t *data, size_t size, uint32_t base,
                                 ow_dpc_scene *scene)
{
    dpc_meta_frame *stack;
    size_t sp = 0u, scap = 512u;
    uint32_t i, visited = 0u;

    stack = (dpc_meta_frame *)calloc(scap, sizeof(dpc_meta_frame));
    if (stack == NULL) return;

    for (i = 0u; i < scene->sg_root_count; i++) {
        uint32_t ridx = scene->sg_root_count - 1u - i;
        if (scene->sg_roots[ridx] >= 0) {
            dpc_meta_frame fr;
            memset(&fr, 0, sizeof(fr));
            fr.node_idx  = scene->sg_roots[ridx];
            fr.rot[0][0] = fr.rot[1][1] = fr.rot[2][2] = 1.0f;
            fr.scale     = 1.0f;
            fr.shift     = (int32_t)scene->root_shift;
            if (sp < scap) {
                stack[sp++] = fr;
            }
        }
    }

    while (sp > 0u && visited++ < 262144u) {
        dpc_meta_frame cur = stack[--sp];
        const ow_dpc_sg_node *n;
        int32_t kids[256];
        uint32_t nkids = 0u;

        if (cur.node_idx < 0 || (uint32_t)cur.node_idx >= scene->sg_node_count) {
            continue;
        }
        n = &scene->sg_nodes[cur.node_idx];

        if (n->opcode == 0u) {
            if (n->mesh_index >= 0 && (uint32_t)n->mesh_index < scene->sg_mesh_count) {
                const ow_dpc_mesh_geom *mg = &scene->sg_meshes[n->mesh_index];
                float cx = (float)mg->sphere_center[0];
                float cy = (float)mg->sphere_center[1];
                float cz = (float)mg->sphere_center[2];
                float wx = (cur.rot[0][0] * cx + cur.rot[0][1] * cy + cur.rot[0][2] * cz) * cur.scale + cur.move[0];
                float wy = (cur.rot[1][0] * cx + cur.rot[1][1] * cy + cur.rot[1][2] * cz) * cur.scale + cur.move[1];
                float wz = (cur.rot[2][0] * cx + cur.rot[2][1] * cy + cur.rot[2][2] * cz) * cur.scale + cur.move[2];
                float wr = (mg->sphere_radius > 0) ? ((float)mg->sphere_radius * cur.scale) : 0.0f;
                scene_expand_bounds(scene, wx - wr, wy - wr, wz - wr);
                scene_expand_bounds(scene, wx + wr, wy + wr, wz + wr);
            }
            continue;
        } else if (n->opcode == 1u) {
            if ((n->flags & 2u) != 0u) continue;
            for (i = 0u; i < n->child_count && nkids < 256u; i++) {
                kids[nkids++] = scene->sg_children[n->first_child + i];
            }
        } else if (n->opcode == 2u) {
            for (i = 0u; i < n->band_count && nkids < 256u; i++) {
                int32_t ch = scene->sg_lod_bands[n->first_band + i].child_node;
                if (ch >= 0) kids[nkids++] = ch;
            }
        } else if (n->opcode == 3u) {
            for (i = 0u; i < n->child_count && nkids < 256u; i++) {
                int32_t ch = scene->sg_children[n->first_child + i];
                if (ch >= 0) kids[nkids++] = ch;
            }
        } else if (n->opcode == 4u) {
            if ((n->flags & 2u) != 0u) continue;
            {
                float tf[3] = { (float)n->vec3[0], (float)n->vec3[1], (float)n->vec3[2] };
                for (i = 0u; i < 3u; i++) {
                    cur.move[i] += cur.scale * (cur.rot[i][0] * tf[0] +
                                                cur.rot[i][1] * tf[1] +
                                                cur.rot[i][2] * tf[2]);
                    cur.parent_tx[i] -= n->vec3[i];
                }
            }
            for (i = 0u; i < n->child_count && nkids < 256u; i++) {
                kids[nkids++] = scene->sg_children[n->first_child + i];
            }
        } else if (n->opcode == 5u) {
            if ((n->flags & 2u) != 0u) continue;
            {
                float local[3][3], nrot[3][3];
                float tf[3] = { (float)n->vec3[0], (float)n->vec3[1], (float)n->vec3[2] };
                int r, c;
                for (c = 0; c < 3; c++) {
                    for (r = 0; r < 3; r++) {
                        local[r][c] = (float)n->mat_fixed[c * 3 + r] / 4096.0f;
                    }
                }
                for (r = 0; r < 3; r++) {
                    cur.move[r] += cur.scale * (cur.rot[r][0] * tf[0] +
                                                cur.rot[r][1] * tf[1] +
                                                cur.rot[r][2] * tf[2]);
                }
                mat3_mul(cur.rot, local, nrot);
                memcpy(cur.rot, nrot, sizeof(nrot));
            }
            for (i = 0u; i < n->child_count && nkids < 256u; i++) {
                kids[nkids++] = scene->sg_children[n->first_child + i];
            }
        } else if (n->opcode == 9u) {
            for (i = 0u; i < n->child_count && nkids < 256u; i++) {
                int32_t ch = scene->sg_children[n->first_child + i];
                if (ch >= 0) kids[nkids++] = ch;
            }
        } else if (n->opcode == 11u) {
            if ((n->flags & 2u) != 0u) continue;
            if (n->zone_outside >= 0) kids[nkids++] = n->zone_outside;
            if (n->zone_inside >= 0)  kids[nkids++] = n->zone_inside;
        } else if (n->opcode == 12u) {
            int32_t diff = cur.shift - n->scale_shift;
            int32_t cdiff = diff;
            if (cdiff > 24) cdiff = 24;
            if (cdiff < -24) cdiff = -24;
            cur.scale *= powf(2.0f, (float)cdiff);
            if (diff > 0) {
                cur.parent_tx[0] = ashr32(cur.parent_tx[0], (uint32_t)diff);
                cur.parent_tx[1] = ashr32(cur.parent_tx[1], (uint32_t)diff);
                cur.parent_tx[2] = ashr32(cur.parent_tx[2], (uint32_t)diff);
            } else if (diff < 0) {
                uint32_t sh = (uint32_t)(-diff);
                cur.parent_tx[0] = lsh32(cur.parent_tx[0], sh);
                cur.parent_tx[1] = lsh32(cur.parent_tx[1], sh);
                cur.parent_tx[2] = lsh32(cur.parent_tx[2], sh);
            }
            cur.shift = n->scale_shift;
            for (i = 0u; i < n->child_count && nkids < 256u; i++) {
                kids[nkids++] = scene->sg_children[n->first_child + i];
            }
        } else if (n->opcode == 13u) {
            uint32_t o = n->node_offset;
            int dup = 0;
            for (i = 0u; i < scene->volume_count; i++) {
                if (scene->volumes[i].node_offset == o) { dup = 1; break; }
            }
            if (!dup && (size_t)o + 0x0Cu <= size && scene->volume_count < OW_DPC_MAX_VOLUMES) {
                uint32_t voff = 0u;
                if (dpc_at(rd_le32(data + o + 8u), base, size, &voff) == 0 &&
                    (size_t)voff + 0x34u <= size) {
                    ow_dpc_volume *vol = &scene->volumes[scene->volume_count++];
                    uint8_t pc = data[voff];
                    int pi_idx;
                    if (pc > 6u) pc = 6u;
                    vol->node_offset = o;
                    vol->special_id  = rd_le16(data + o + 2u);
                    vol->instance    = rd_le16(data + o + 4u);
                    vol->plane_count = pc;
                    vol->origin[0]   = (int32_t)cur.move[0];
                    vol->origin[1]   = (int32_t)cur.move[1];
                    vol->origin[2]   = (int32_t)cur.move[2];
                    for (pi_idx = 0; pi_idx < 3 && pi_idx < (int)pc; pi_idx++) {
                        vol->planes[pi_idx][0] = rd_le32s(data + voff + 0x04u + (uint32_t)pi_idx * 12u + 0u);
                        vol->planes[pi_idx][1] = rd_le32s(data + voff + 0x04u + (uint32_t)pi_idx * 12u + 4u);
                        vol->planes[pi_idx][2] = rd_le32s(data + voff + 0x04u + (uint32_t)pi_idx * 12u + 8u);
                        vol->planes[pi_idx][3] = rd_le32s(data + voff + 0x28u + (uint32_t)pi_idx * 4u);
                    }
                    if (pc > 3u && (size_t)voff + 0x64u <= size) {
                        for (pi_idx = 3; pi_idx < (int)pc; pi_idx++) {
                            uint32_t k = (uint32_t)(pi_idx - 3);
                            vol->planes[pi_idx][0] = rd_le32s(data + voff + 0x34u + k * 12u + 0u);
                            vol->planes[pi_idx][1] = rd_le32s(data + voff + 0x34u + k * 12u + 4u);
                            vol->planes[pi_idx][2] = rd_le32s(data + voff + 0x34u + k * 12u + 8u);
                            vol->planes[pi_idx][3] = rd_le32s(data + voff + 0x58u + k * 4u);
                        }
                    }
                }
            }
        } else if (n->opcode == 15u) {
            uint32_t o = n->node_offset;
            int dup = 0;
            for (i = 0u; i < scene->heightfield_count; i++) {
                if (scene->heightfields[i].node_offset == o) { dup = 1; break; }
            }
            if (!dup && (size_t)o + 0x0Cu <= size &&
                scene->heightfield_count < OW_DPC_MAX_HEIGHTFIELDS) {
                uint32_t hfoff = 0u;
                if (dpc_at(rd_le32(data + o + 4u), base, size, &hfoff) == 0 &&
                    (size_t)hfoff + 0x20u <= size) {
                    int32_t ext_x = rd_le32s(data + hfoff + 4u);
                    int32_t ext_y = rd_le32s(data + hfoff + 8u);
                    uint8_t csx   = data[hfoff + 0x18u];
                    uint8_t ssx   = data[hfoff + 0x19u];
                    uint8_t csy   = data[hfoff + 0x1Au];
                    uint8_t ssy   = data[hfoff + 0x1Bu];
                    uint8_t hfl   = data[hfoff + 0x1Cu];
                    uint32_t tot_x = ((uint32_t)csx + (uint32_t)cur.shift) & 31u;
                    uint32_t tot_y = ((uint32_t)csy + (uint32_t)cur.shift) & 31u;
                    uint32_t cols  = (ext_x > 0) ? ((uint32_t)ext_x >> tot_x) : 0u;
                    uint32_t rows  = (ext_y > 0) ? ((uint32_t)ext_y >> tot_y) : 0u;
                    uint32_t stride = (hfl & 1u) ? 40u : 20u;
                    uint64_t cell_bytes64 = (uint64_t)cols * (uint64_t)rows * (uint64_t)stride;
                    size_t avail = size - ((size_t)hfoff + 0x20u);

                    if (cols > 0u && rows > 0u && cols <= 4096u && rows <= 4096u &&
                        cell_bytes64 <= (uint64_t)avail) {
                        size_t cell_bytes = (size_t)cell_bytes64;
                        uint8_t *copy = (uint8_t *)malloc(cell_bytes);
                        if (copy != NULL) {
                            ow_dpc_heightfield *hf = &scene->heightfields[scene->heightfield_count++];
                            memcpy(copy, data + hfoff + 0x20u, cell_bytes);
                            hf->node_offset     = o;
                            hf->special_id      = rd_le16(data + o + 2u);
                            hf->node_shift      = cur.shift;
                            hf->root_shift      = (int32_t)scene->root_shift;
                            hf->origin[0]       = rd_le32s(data + hfoff + 0x0Cu);
                            hf->origin[1]       = rd_le32s(data + hfoff + 0x10u);
                            hf->origin[2]       = rd_le32s(data + hfoff + 0x14u);
                            hf->extent[0]       = ext_x;
                            hf->extent[1]       = ext_y;
                            hf->world_offset[0] = cur.parent_tx[0];
                            hf->world_offset[1] = cur.parent_tx[1];
                            hf->world_offset[2] = cur.parent_tx[2];
                            hf->cell_shift_x    = csx;
                            hf->sub_shift_x     = ssx;
                            hf->cell_shift_y    = csy;
                            hf->sub_shift_y     = ssy;
                            hf->flags           = hfl;
                            hf->cols            = cols;
                            hf->rows            = rows;
                            hf->stride          = stride;
                            hf->cells           = copy;
                            hf->cells_bytes     = cell_bytes;
                        }
                    }
                }
            }
            for (i = 0u; i < n->child_count && nkids < 256u; i++) {
                kids[nkids++] = scene->sg_children[n->first_child + i];
            }
        }

        for (i = 0u; i < nkids; i++) {
            uint32_t kidx = nkids - 1u - i;
            dpc_meta_frame nxt = cur;
            nxt.node_idx = kids[kidx];
            if (sp >= scap) {
                size_t ncap = scap * 2u;
                dpc_meta_frame *ns;
                if (ncap > 65536u) break;
                ns = (dpc_meta_frame *)realloc(stack, ncap * sizeof(dpc_meta_frame));
                if (ns == NULL) break;
                stack = ns;
                scap  = ncap;
            }
            stack[sp++] = nxt;
        }
    }

    free(stack);
}

int ow_dpc_parse(const uint8_t *data, size_t size,
                 const ow_tpc_bank *tpc, ow_dpc_scene *out)
{
    uint32_t base, ver, root_shift, roots_off = 0u, root_cnt, i;
    dpc_build_ctx ctx;

    if (data == NULL || size < 0x18u || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    if (memcmp(data, "DCPM", 4u) != 0) {
        return -1;
    }
    ver = rd_le32(data + 4u);
    if (ver != 0x43u) {
        return -1;
    }
    out->timestamp  = rd_le32(data + 8u);
    base            = rd_le32(data + 0x0Cu);
    root_shift      = rd_le32(data + 0x10u);
    out->root_shift = root_shift;
    if (dpc_at(rd_le32(data + 0x14u), base, size, &roots_off) != 0) {
        return -1;
    }
    if ((size_t)roots_off + 4u > size) {
        return -1;
    }
    root_cnt = rd_le32(data + roots_off);
    if ((uint64_t)root_cnt > ((uint64_t)size - (uint64_t)roots_off - 4u) / 4u ||
        root_cnt > 4096u) {
        return -1;
    }

    if (root_cnt > 0u) {
        out->sg_roots = (int32_t *)malloc((size_t)root_cnt * sizeof(int32_t));
        if (out->sg_roots == NULL) {
            ow_dpc_free(out);
            return -1;
        }
    }

    memset(&ctx, 0, sizeof(ctx));
    ctx.data  = data;
    ctx.size  = size;
    ctx.base  = base;
    ctx.tpc   = tpc;
    ctx.scene = out;

    for (i = 0u; i < root_cnt; i++) {
        uint32_t roff = 0u;
        if (dpc_at(rd_le32(data + roots_off + 4u + i * 4u), base, size, &roff) == 0) {
            int32_t rnode;
            if (i == 0u && (size_t)roff + 4u <= size) {
                out->root_special_id = rd_le16(data + roff + 2u);
            }
            rnode = dpc_build_node(&ctx, roff, 0u);
            if (ctx.fatal_error) {
                free(ctx.map);
                ow_dpc_free(out);
                return -1;
            }
            if (rnode >= 0) {
                out->sg_roots[out->sg_root_count++] = rnode;
            }
        }
    }

    free(ctx.map);
    dpc_extract_metadata(data, size, base, out);
    return 0;
}

/* ---------------------------------------------------------------------------
 * Per-Frame Scene Graph Evaluation (Exact 0x4DDB1C / 0x4DDE3F..0x4DDF80)
 * --------------------------------------------------------------------------- */

int32_t ow_dpc_lod_divisor_for_detail(uint32_t detail_level)
{
    return ow_detail_lod_divisor(detail_level);
}

uint32_t ow_dpc_eval_lod_metric(const int32_t work[3],
                                const int32_t center[3],
                                int32_t shift,
                                int32_t lod_divisor,
                                int32_t lod_shift)
{
    uint32_t sh = (uint32_t)shift & 0x1Fu;
    int32_t t0 = ashr32(wadd32(work[0], center[0]), sh);
    int32_t t1 = ashr32(wadd32(work[1], center[1]), sh);
    int32_t t2 = ashr32(wadd32(work[2], center[2]), sh);
    int32_t dist = wadd32(wadd32(wmul32(t0, t0), wmul32(t1, t1)), wmul32(t2, t2));
    int32_t div = (lod_divisor > 0) ? lod_divisor : 4095;
    int32_t q;

    /* Exact outwars.exe order (0x4DDF42 idiv FIRST, THEN 0x4DDF48 shl 12): */
    q = (int32_t)(((uint32_t)(dist / div)) << 12u);
    if (lod_shift > 0) {
        q = (int32_t)((uint32_t)q << ((uint32_t)lod_shift & 0x1Fu));
    } else if (lod_shift < 0) {
        q = ashr32(q, (uint32_t)(-lod_shift) & 0x1Fu);
    }
    return (uint32_t)q;
}

int32_t ow_dpc_select_lod_band(const ow_dpc_lod_band *bands,
                               uint32_t band_count,
                               uint32_t q,
                               int force_first_band)
{
    uint32_t i;
    if (bands == NULL || band_count == 0u) {
        return -1;
    }
    if (force_first_band != 0) {
        return 0;
    }
    for (i = 0u; i < band_count; i++) {
        if (q >= bands[i].near_dist && q < bands[i].far_dist) {
            return (int32_t)i;
        }
    }
    return -1;
}

int ow_dpc_zone_volume_contains(const ow_dpc_zone_volume *zv,
                                const int32_t work[3])
{
    int32_t p[3], r0[3], r1[3];

    if (zv == NULL || work == NULL || zv->plane_count == 0u) {
        return 0;
    }
    p[0] = (int32_t)(0u - (uint32_t)work[0]);
    p[1] = (int32_t)(0u - (uint32_t)work[1]);
    p[2] = (int32_t)(0u - (uint32_t)work[2]);

    dpc_mat3_mul_vec_exact(zv->m0, p, r0);
    if (wadd32(zv->d0[0], r0[0]) <= 0 ||
        wadd32(zv->d0[1], r0[1]) <= 0 ||
        wadd32(zv->d0[2], r0[2]) <= 0) {
        return 0;
    }
    if (zv->plane_count <= 3u) {
        return 1;
    }
    dpc_mat3_mul_vec_exact(zv->m1, p, r1);
    if (wadd32(zv->d1[0], r1[0]) <= 0) {
        return 0;
    }
    if (zv->plane_count <= 4u) {
        return 1;
    }
    if (wadd32(zv->d1[1], r1[1]) <= 0) {
        return 0;
    }
    if (zv->plane_count <= 5u) {
        return 1;
    }
    return (wadd32(zv->d1[2], r1[2]) > 0) ? 1 : 0;
}

typedef struct dpc_eval_frame {
    int32_t node_idx;
    int32_t work[3];
    int32_t shift;
    float   rot[3][3];
    float   move[3];
    float   scale;
} dpc_eval_frame;

int32_t ow_dpc_eval_frame(const ow_dpc_scene *scene,
                          const ow_dpc_eval_options *opts,
                          ow_dpc_draw_instance *out_instances,
                          uint32_t max_instances,
                          ow_dpc_eval_stats *out_stats)
{
    ow_dpc_eval_options def_opts;
    ow_dpc_eval_stats stats;
    dpc_eval_frame stack_buf[512];
    dpc_eval_frame *stack = stack_buf;
    size_t sp = 0u, scap = 512u;
    int heap_stack = 0;
    int32_t lod_div;
    int32_t emitted = 0;
    uint32_t i;
    float cam_f[3];

    memset(&stats, 0, sizeof(stats));
    if (scene == NULL) {
        if (out_stats != NULL) *out_stats = stats;
        return -1;
    }
    if (opts == NULL) {
        memset(&def_opts, 0, sizeof(def_opts));
        def_opts.detail_level = (uint32_t)OW_DETAIL_HIGH;
        def_opts.use_switches = 1;
        opts = &def_opts;
    }

    lod_div = ow_dpc_lod_divisor_for_detail(opts->detail_level);
    stats.lod_divisor = lod_div;
    cam_f[0] = (float)opts->cam_pos[0];
    cam_f[1] = (float)opts->cam_pos[1];
    cam_f[2] = (float)opts->cam_pos[2];

    if (scene->sg_root_count == 0u || scene->sg_nodes == NULL) {
        if (out_stats != NULL) *out_stats = stats;
        return 0;
    }

    for (i = 0u; i < scene->sg_root_count; i++) {
        uint32_t ridx = scene->sg_root_count - 1u - i;
        int32_t rnode = scene->sg_roots[ridx];
        if (rnode >= 0) {
            dpc_eval_frame fr;
            memset(&fr, 0, sizeof(fr));
            fr.node_idx  = rnode;
            fr.work[0]   = (int32_t)(0u - (uint32_t)opts->cam_pos[0]);
            fr.work[1]   = (int32_t)(0u - (uint32_t)opts->cam_pos[1]);
            fr.work[2]   = (int32_t)(0u - (uint32_t)opts->cam_pos[2]);
            fr.shift     = (int32_t)scene->root_shift;
            fr.rot[0][0] = fr.rot[1][1] = fr.rot[2][2] = 1.0f;
            fr.scale     = 1.0f;
            if (sp >= scap) {
                size_t ncap = scap * 2u;
                dpc_eval_frame *ns = heap_stack
                    ? (dpc_eval_frame *)realloc(stack, ncap * sizeof(dpc_eval_frame))
                    : (dpc_eval_frame *)malloc(ncap * sizeof(dpc_eval_frame));
                if (ns == NULL) break;
                if (!heap_stack) memcpy(ns, stack_buf, sp * sizeof(dpc_eval_frame));
                stack = ns;
                scap = ncap;
                heap_stack = 1;
            }
            stack[sp++] = fr;
        }
    }

    while (sp > 0u) {
        dpc_eval_frame cur = stack[--sp];
        const ow_dpc_sg_node *n;
        int32_t kids[256];
        uint32_t nkids = 0u;

        if (cur.node_idx < 0 || (uint32_t)cur.node_idx >= scene->sg_node_count) {
            continue;
        }
        if (stats.nodes_visited >= 262144u) {
            break;
        }
        n = &scene->sg_nodes[cur.node_idx];
        stats.nodes_visited++;

        switch (n->opcode) {
        case 0u: {
            if (n->mesh_index >= 0 && (uint32_t)n->mesh_index < scene->sg_mesh_count) {
                const ow_dpc_mesh_geom *mg = &scene->sg_meshes[n->mesh_index];
                if (opts->clip_range > 0.0f && mg->sphere_radius > 0) {
                    float cx = (float)mg->sphere_center[0];
                    float cy = (float)mg->sphere_center[1];
                    float cz = (float)mg->sphere_center[2];
                    float wx = (cur.rot[0][0] * cx + cur.rot[0][1] * cy + cur.rot[0][2] * cz) * cur.scale + cur.move[0];
                    float wy = (cur.rot[1][0] * cx + cur.rot[1][1] * cy + cur.rot[1][2] * cz) * cur.scale + cur.move[1];
                    float wz = (cur.rot[2][0] * cx + cur.rot[2][1] * cy + cur.rot[2][2] * cz) * cur.scale + cur.move[2];
                    float dx = wx - cam_f[0];
                    float dy = wy - cam_f[1];
                    float dz = wz - cam_f[2];
                    float wrad = (float)mg->sphere_radius * cur.scale;
                    float metric = opts->use_cam_fwd
                                 ? (dx * opts->cam_fwd[0] + dy * opts->cam_fwd[1] + dz * opts->cam_fwd[2])
                                 : sqrtf(dx * dx + dy * dy + dz * dz);
                    if (metric - wrad > opts->clip_range) {
                        stats.meshes_sphere_culled++;
                        break;
                    }
                }
                if (out_instances != NULL && (uint32_t)emitted < max_instances) {
                    ow_dpc_draw_instance *di = &out_instances[emitted];
                    di->mesh_index = n->mesh_index;
                    memcpy(di->rot, cur.rot, sizeof(di->rot));
                    memcpy(di->move, cur.move, sizeof(di->move));
                    di->scale = cur.scale;
                    di->shift = cur.shift;
                }
                emitted++;
                stats.meshes_emitted++;
                stats.tris_emitted += mg->tri_count;
            }
            break;
        }
        case 1u:
            if ((n->flags & 2u) != 0u) break;
            for (i = 0u; i < n->child_count && nkids < 256u; i++) {
                kids[nkids++] = scene->sg_children[n->first_child + i];
            }
            break;

        case 2u: {
            uint32_t q;
            int32_t bi;
            stats.lod_nodes_evaluated++;
            q = ow_dpc_eval_lod_metric(cur.work, n->vec3, cur.shift, lod_div, opts->lod_shift);
            bi = ow_dpc_select_lod_band(scene->sg_lod_bands + n->first_band,
                                        n->band_count, q, opts->force_lod_band0);
            if (bi >= 0) {
                int32_t ch = scene->sg_lod_bands[n->first_band + (uint32_t)bi].child_node;
                if (bi < 8) {
                    stats.lod_band_hits[bi]++;
                }
                if (ch >= 0) {
                    kids[nkids++] = ch;
                }
            } else {
                stats.lod_culled++;
            }
            break;
        }

        case 3u: {
            uint32_t sel = n->default_state;
            if (sel < n->child_count) {
                int32_t ch = scene->sg_children[n->first_child + sel];
                if (ch >= 0) kids[nkids++] = ch;
            }
            break;
        }

        case 4u: {
            float tf[3];
            if ((n->flags & 2u) != 0u) break;
            cur.work[0] = wadd32(cur.work[0], n->vec3[0]);
            cur.work[1] = wadd32(cur.work[1], n->vec3[1]);
            cur.work[2] = wadd32(cur.work[2], n->vec3[2]);
            tf[0] = (float)n->vec3[0];
            tf[1] = (float)n->vec3[1];
            tf[2] = (float)n->vec3[2];
            for (i = 0u; i < 3u; i++) {
                cur.move[i] += cur.scale * (cur.rot[i][0] * tf[0] +
                                            cur.rot[i][1] * tf[1] +
                                            cur.rot[i][2] * tf[2]);
            }
            for (i = 0u; i < n->child_count && nkids < 256u; i++) {
                kids[nkids++] = scene->sg_children[n->first_child + i];
            }
            break;
        }

        case 5u: {
            int32_t tmp[3];
            float local[3][3], nrot[3][3], tf[3];
            int r, c;
            if ((n->flags & 2u) != 0u) break;
            tmp[0] = wadd32(cur.work[0], n->vec3[0]);
            tmp[1] = wadd32(cur.work[1], n->vec3[1]);
            tmp[2] = wadd32(cur.work[2], n->vec3[2]);
            dpc_mat3_mul_vec_exact(n->mat_fixed, tmp, cur.work);

            for (c = 0; c < 3; c++) {
                for (r = 0; r < 3; r++) {
                    local[r][c] = (float)n->mat_fixed[c * 3 + r] / 4096.0f;
                }
            }
            tf[0] = (float)n->vec3[0];
            tf[1] = (float)n->vec3[1];
            tf[2] = (float)n->vec3[2];
            for (r = 0; r < 3; r++) {
                cur.move[r] += cur.scale * (cur.rot[r][0] * tf[0] +
                                            cur.rot[r][1] * tf[1] +
                                            cur.rot[r][2] * tf[2]);
            }
            mat3_mul(cur.rot, local, nrot);
            memcpy(cur.rot, nrot, sizeof(nrot));

            for (i = 0u; i < n->child_count && nkids < 256u; i++) {
                kids[nkids++] = scene->sg_children[n->first_child + i];
            }
            break;
        }

        case 9u: {
            uint32_t sel = n->default_state;
            int destroyed = 0;
            stats.switches_evaluated++;
            if (opts->use_switches && n->switch_index >= 0 &&
                (uint32_t)n->switch_index < scene->switch_count) {
                sel       = scene->switches[n->switch_index].state;
                destroyed = scene->switches[n->switch_index].destroyed;
            }
            if (destroyed && n->child_count <= 1u) {
                break;
            }
            if (destroyed && sel == 0u && n->child_count > 1u) {
                sel = 1u;
            }
            if (sel < n->child_count) {
                int32_t ch = scene->sg_children[n->first_child + sel];
                if (ch >= 0) kids[nkids++] = ch;
            }
            break;
        }

        case 11u: {
            int is_inside = 0;
            int32_t ch;
            if ((n->flags & 2u) != 0u) break;
            stats.zones_evaluated++;
            for (i = 0u; i < n->zone_vol_count; i++) {
                if (ow_dpc_zone_volume_contains(&scene->sg_zone_vols[n->first_zone_vol + i],
                                                cur.work)) {
                    is_inside = 1;
                    break;
                }
            }
            if (is_inside) {
                stats.zones_inside++;
                ch = n->zone_inside;
            } else {
                stats.zones_outside++;
                ch = n->zone_outside;
            }
            if (ch >= 0) {
                kids[nkids++] = ch;
            }
            break;
        }

        case 12u: {
            int32_t diff = cur.shift - n->scale_shift;
            int32_t cdiff = diff;
            if (diff < 0) {
                uint32_t sh = (uint32_t)(-diff) & 0x1Fu;
                cur.work[0] = lsh32(cur.work[0], sh);
                cur.work[1] = lsh32(cur.work[1], sh);
                cur.work[2] = lsh32(cur.work[2], sh);
            } else if (diff > 0) {
                uint32_t sh = (uint32_t)diff & 0x1Fu;
                cur.work[0] = ashr32(cur.work[0], sh);
                cur.work[1] = ashr32(cur.work[1], sh);
                cur.work[2] = ashr32(cur.work[2], sh);
            }
            if (cdiff > 24) cdiff = 24;
            if (cdiff < -24) cdiff = -24;
            cur.scale *= powf(2.0f, (float)cdiff);
            cur.shift = n->scale_shift;
            for (i = 0u; i < n->child_count && nkids < 256u; i++) {
                kids[nkids++] = scene->sg_children[n->first_child + i];
            }
            break;
        }

        case 15u:
            for (i = 0u; i < n->child_count && nkids < 256u; i++) {
                kids[nkids++] = scene->sg_children[n->first_child + i];
            }
            break;

        default:
            break;
        }

        for (i = 0u; i < nkids; i++) {
            uint32_t kidx = nkids - 1u - i;
            dpc_eval_frame nxt = cur;
            nxt.node_idx = kids[kidx];
            if (sp >= scap) {
                size_t ncap = scap * 2u;
                dpc_eval_frame *ns;
                if (ncap > 65536u) break;
                ns = heap_stack
                    ? (dpc_eval_frame *)realloc(stack, ncap * sizeof(dpc_eval_frame))
                    : (dpc_eval_frame *)malloc(ncap * sizeof(dpc_eval_frame));
                if (ns == NULL) break;
                if (!heap_stack) memcpy(ns, stack_buf, sp * sizeof(dpc_eval_frame));
                stack = ns;
                scap  = ncap;
                heap_stack = 1;
            }
            stack[sp++] = nxt;
        }
    }

    if (heap_stack) {
        free(stack);
    }
    if (out_stats != NULL) {
        *out_stats = stats;
    }
    return emitted;
}

void ow_dpc_transform_mesh_part(const ow_dpc_mesh_part *part,
                                const float *rot9,
                                const float move[3],
                                float scale,
                                const float cam_eye[3],
                                const float cam_fwd[3],
                                int use_view_z_fog,
                                ow_gpu_vertex *out_verts)
{
    const float sun_x = 0.44f, sun_y = 0.34f, sun_z = 0.83f;
    uint32_t vi;

    if (part == NULL || rot9 == NULL || out_verts == NULL || part->vcount == 0u) {
        return;
    }

    for (vi = 0u; vi < part->vcount; vi++) {
        const ow_gpu_vertex *src = &part->verts[vi];
        ow_gpu_vertex *dst = &out_verts[vi];
        float vx = src->x, vy = src->y, vz = src->z;
        float wx = (rot9[0] * vx + rot9[1] * vy + rot9[2] * vz) * scale + move[0];
        float wy = (rot9[3] * vx + rot9[4] * vy + rot9[5] * vz) * scale + move[1];
        float wz = (rot9[6] * vx + rot9[7] * vy + rot9[8] * vz) * scale + move[2];
        float nx = part->normals[vi * 3u + 0u];
        float ny = part->normals[vi * 3u + 1u];
        float nz = part->normals[vi * 3u + 2u];
        float wnx = rot9[0] * nx + rot9[1] * ny + rot9[2] * nz;
        float wny = rot9[3] * nx + rot9[4] * ny + rot9[5] * nz;
        float wnz = rot9[6] * nx + rot9[7] * ny + rot9[8] * nz;
        float ndotl = fmaxf(0.0f, wnx * sun_x + wny * sun_y + wnz * sun_z);
        float hemi  = 0.5f + 0.5f * wnz;
        float shade_r = 0.42f + 0.16f * hemi + 0.46f * ndotl;
        float shade_g = 0.44f + 0.16f * hemi + 0.43f * ndotl;
        float shade_b = 0.48f + 0.18f * hemi + 0.36f * ndotl;
        float dx = wx - cam_eye[0];
        float dy = wy - cam_eye[1];
        float dz = wz - cam_eye[2];

        if (shade_r > 1.0f) shade_r = 1.0f;
        if (shade_g > 1.0f) shade_g = 1.0f;
        if (shade_b > 1.0f) shade_b = 1.0f;

        dst->x = wx;
        dst->y = wy;
        dst->z = wz;
        dst->w = 1.0f;
        dst->u = src->u;
        dst->v = src->v;
        dst->rgba[0] = dpc_clamp_u8((float)src->rgba[0] * shade_r);
        dst->rgba[1] = dpc_clamp_u8((float)src->rgba[1] * shade_g);
        dst->rgba[2] = dpc_clamp_u8((float)src->rgba[2] * shade_b);
        dst->rgba[3] = src->rgba[3];
        if (use_view_z_fog && cam_fwd != NULL) {
            float vz_cam = dx * cam_fwd[0] + dy * cam_fwd[1] + dz * cam_fwd[2];
            dst->view_dist = (vz_cam > 0.0f) ? vz_cam : 0.0f;
        } else {
            dst->view_dist = sqrtf(dx * dx + dy * dy + dz * dz);
        }
    }
}

int ow_dpc_transform_sprite(const ow_dpc_sprite *sp,
                            const float *rot9,
                            const float move[3],
                            float scale,
                            const float cam_eye[3],
                            const float cam_fwd[3],
                            int use_view_z_fog,
                            ow_gpu_vertex out_quad[4])
{
    float p[4][3];
    int i;

    if (sp == NULL || rot9 == NULL || move == NULL || cam_eye == NULL || out_quad == NULL) {
        return 0;
    }

    if (sp->is_vertical) {
        /* Exact 0x4D6F40 vertical sprite: A = center+(0,0,+hh), B = center+(0,0,-hh),
         * side = normalize((A - cam_eye) x (B - A)) * half_w * scale. */
        float ax = sp->center[0], ay = sp->center[1], az = sp->center[2] + sp->half_h;
        float bx = sp->center[0], by = sp->center[1], bz = sp->center[2] - sp->half_h;
        float aw[3], bw[3], delta[3], vc[3], side[3];
        float slen, hw;

        aw[0] = (rot9[0] * ax + rot9[1] * ay + rot9[2] * az) * scale + move[0];
        aw[1] = (rot9[3] * ax + rot9[4] * ay + rot9[5] * az) * scale + move[1];
        aw[2] = (rot9[6] * ax + rot9[7] * ay + rot9[8] * az) * scale + move[2];
        bw[0] = (rot9[0] * bx + rot9[1] * by + rot9[2] * bz) * scale + move[0];
        bw[1] = (rot9[3] * bx + rot9[4] * by + rot9[5] * bz) * scale + move[1];
        bw[2] = (rot9[6] * bx + rot9[7] * by + rot9[8] * bz) * scale + move[2];

        delta[0] = bw[0] - aw[0];
        delta[1] = bw[1] - aw[1];
        delta[2] = bw[2] - aw[2];
        vc[0] = aw[0] - cam_eye[0];
        vc[1] = aw[1] - cam_eye[1];
        vc[2] = aw[2] - cam_eye[2];

        side[0] = vc[1] * delta[2] - vc[2] * delta[1];
        side[1] = vc[2] * delta[0] - vc[0] * delta[2];
        side[2] = vc[0] * delta[1] - vc[1] * delta[0];
        slen = sqrtf(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
        if (slen < 1e-5f) {
            return 0;
        }
        hw = (sp->half_w * scale) / slen;
        side[0] *= hw; side[1] *= hw; side[2] *= hw;

        p[0][0] = aw[0] + side[0]; p[0][1] = aw[1] + side[1]; p[0][2] = aw[2] + side[2];
        p[1][0] = aw[0] - side[0]; p[1][1] = aw[1] - side[1]; p[1][2] = aw[2] - side[2];
        p[2][0] = bw[0] - side[0]; p[2][1] = bw[1] - side[1]; p[2][2] = bw[2] - side[2];
        p[3][0] = bw[0] + side[0]; p[3][1] = bw[1] + side[1]; p[3][2] = bw[2] + side[2];
    } else {
        /* Exact 0x4D6E10 camera-facing billboard sprite. */
        float cw[3], fwd[3], right[3], up[3];
        float flen, rlen, ulen, hw = sp->half_w * scale, hh = sp->half_h * scale;

        cw[0] = (rot9[0] * sp->center[0] + rot9[1] * sp->center[1] + rot9[2] * sp->center[2]) * scale + move[0];
        cw[1] = (rot9[3] * sp->center[0] + rot9[4] * sp->center[1] + rot9[5] * sp->center[2]) * scale + move[1];
        cw[2] = (rot9[6] * sp->center[0] + rot9[7] * sp->center[1] + rot9[8] * sp->center[2]) * scale + move[2];

        if (cam_fwd != NULL) {
            fwd[0] = cam_fwd[0]; fwd[1] = cam_fwd[1]; fwd[2] = cam_fwd[2];
        } else {
            fwd[0] = cw[0] - cam_eye[0]; fwd[1] = cw[1] - cam_eye[1]; fwd[2] = cw[2] - cam_eye[2];
        }
        flen = sqrtf(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
        if (flen < 1e-5f) {
            return 0;
        }
        fwd[0] /= flen; fwd[1] /= flen; fwd[2] /= flen;

        /* right = fwd x (0, 0, 1) */
        right[0] = fwd[1];
        right[1] = -fwd[0];
        right[2] = 0.0f;
        rlen = sqrtf(right[0] * right[0] + right[1] * right[1]);
        if (rlen < 1e-5f) {
            right[0] = 1.0f; right[1] = 0.0f; right[2] = 0.0f;
        } else {
            right[0] /= rlen; right[1] /= rlen;
        }
        /* up = right x fwd */
        up[0] = right[1] * fwd[2] - right[2] * fwd[1];
        up[1] = right[2] * fwd[0] - right[0] * fwd[2];
        up[2] = right[0] * fwd[1] - right[1] * fwd[0];
        ulen = sqrtf(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
        if (ulen < 1e-5f) {
            up[0] = 0.0f; up[1] = 0.0f; up[2] = 1.0f;
        } else {
            up[0] /= ulen; up[1] /= ulen; up[2] /= ulen;
        }

        p[0][0] = cw[0] - right[0] * hw + up[0] * hh;
        p[0][1] = cw[1] - right[1] * hw + up[1] * hh;
        p[0][2] = cw[2] - right[2] * hw + up[2] * hh;

        p[1][0] = cw[0] + right[0] * hw + up[0] * hh;
        p[1][1] = cw[1] + right[1] * hw + up[1] * hh;
        p[1][2] = cw[2] + right[2] * hw + up[2] * hh;

        p[2][0] = cw[0] + right[0] * hw - up[0] * hh;
        p[2][1] = cw[1] + right[1] * hw - up[1] * hh;
        p[2][2] = cw[2] + right[2] * hw - up[2] * hh;

        p[3][0] = cw[0] - right[0] * hw - up[0] * hh;
        p[3][1] = cw[1] - right[1] * hw - up[1] * hh;
        p[3][2] = cw[2] - right[2] * hw - up[2] * hh;
    }

    for (i = 0; i < 4; i++) {
        ow_gpu_vertex *v = &out_quad[i];
        float dx = p[i][0] - cam_eye[0];
        float dy = p[i][1] - cam_eye[1];
        float dz = p[i][2] - cam_eye[2];
        v->x = p[i][0];
        v->y = p[i][1];
        v->z = p[i][2];
        v->w = 1.0f;
        v->u = sp->u[i];
        v->v = sp->v[i];
        v->rgba[0] = dpc_clamp_u8((float)sp->rgba[0] * 0.85f);
        v->rgba[1] = dpc_clamp_u8((float)sp->rgba[1] * 0.85f);
        v->rgba[2] = dpc_clamp_u8((float)sp->rgba[2] * 0.85f);
        v->rgba[3] = sp->rgba[3];
        if (use_view_z_fog && cam_fwd != NULL) {
            float vz_cam = dx * cam_fwd[0] + dy * cam_fwd[1] + dz * cam_fwd[2];
            v->view_dist = (vz_cam > 0.0f) ? vz_cam : 0.0f;
        } else {
            v->view_dist = sqrtf(dx * dx + dy * dy + dz * dz);
        }
    }
    return 1;
}

int ow_dpc_load_vfs(const ow_vfs *vfs, const char *rel_path,
                    const ow_tpc_bank *tpc, ow_dpc_scene *out)
{
    uint8_t *buf = NULL;
    size_t size = 0u;
    int rc;

    if (vfs == NULL || rel_path == NULL || out == NULL) {
        return -1;
    }
    if (ow_vfs_read_all(vfs, rel_path, &buf, &size) != OW_VFS_OK) {
        return -1;
    }
    rc = ow_dpc_parse(buf, size, tpc, out);
    ow_vfs_free(buf);
    return rc;
}

/* ---------------------------------------------------------------------------
 * Exact Phase 2 Heightfield Contact Math (0x50EE30 + 0x4E82E4 + 0x42F8E0)
 * --------------------------------------------------------------------------- */

static int hf_test_layer(const uint8_t *cell, uint32_t sub_x, uint32_t sub_y,
                         uint32_t mask_x, uint32_t mask_y, int16_t out[4])
{
    uint32_t fx = sub_x;
    uint32_t fy;

    if ((cell[6] & 2u) != 0u) {
        fx = ~fx;
    }
    fx &= mask_x;
    fy = sub_y & mask_y;
    if (fx > fy) {
        if ((cell[6] & 1u) == 0u) {
            return 0;
        }
        out[0] = rd_le16s(cell + 0u);
        out[1] = rd_le16s(cell + 2u);
        out[2] = rd_le16s(cell + 4u);
        out[3] = rd_le16s(cell + 0x10u);
    } else {
        if ((cell[0x0Eu] & 1u) == 0u) {
            return 0;
        }
        out[0] = rd_le16s(cell + 8u);
        out[1] = rd_le16s(cell + 0x0Au);
        out[2] = rd_le16s(cell + 0x0Cu);
        out[3] = rd_le16s(cell + 0x12u);
    }
    return 1;
}

int ow_dpc_heightfield_point_test(const ow_dpc_heightfield *hf,
                                  const int32_t local_pt[3],
                                  int16_t out1[4], int16_t out2[4])
{
    int32_t local_x, local_y;
    uint32_t total_x, total_y, mask_x, mask_y;
    uint32_t cell_x, cell_y, sub_x, sub_y;
    size_t cell_off;
    const uint8_t *cell;
    int result = 1;

    if (hf == NULL || hf->cells == NULL || local_pt == NULL || out1 == NULL || out2 == NULL) {
        return 0;
    }
    if (local_pt[0] < hf->origin[0] || local_pt[0] > hf->origin[0] + hf->extent[0] ||
        local_pt[1] < hf->origin[1] || local_pt[1] > hf->origin[1] + hf->extent[1]) {
        return 0;
    }

    total_x = (uint32_t)(hf->cell_shift_x + (uint8_t)hf->node_shift);
    total_y = (uint32_t)(hf->cell_shift_y + (uint8_t)hf->node_shift);
    local_x = local_pt[0] - hf->origin[0];
    local_y = local_pt[1] - hf->origin[1];

    mask_x = (1u << ((total_x - hf->sub_shift_x) & 31u)) - 1u;
    mask_y = (1u << ((total_y - hf->sub_shift_y) & 31u)) - 1u;
    cell_x = (uint32_t)local_x >> (total_x & 31u);
    cell_y = (uint32_t)local_y >> (total_y & 31u);

    if (cell_x >= hf->cols) cell_x = hf->cols - 1u;
    if (cell_y >= hf->rows) cell_y = hf->rows - 1u;
    cell_off = (size_t)hf->stride * ((size_t)cell_y * (size_t)hf->cols + (size_t)cell_x);
    if (cell_off + hf->stride > hf->cells_bytes) {
        return 0;
    }
    cell = hf->cells + cell_off;

    sub_x = (uint32_t)local_x >> (hf->sub_shift_x & 31u);
    sub_y = (uint32_t)local_y >> (hf->sub_shift_y & 31u);

    if (!hf_test_layer(cell, sub_x, sub_y, mask_x, mask_y, out1)) {
        result = 0;
    }
    if ((hf->flags & 1u) != 0u) {
        if (!hf_test_layer(cell + 0x14u, sub_x, sub_y, mask_x, mask_y, out2)) {
            result = 0;
        }
    }
    return result;
}

static void world_to_hf_local(const ow_dpc_heightfield *hf,
                              const int32_t world_pt[3],
                              int32_t out_local[3])
{
    int32_t d = hf->node_shift - hf->root_shift;
    int i;
    for (i = 0; i < 3; i++) {
        int32_t v = world_pt[i];
        if (d < 0) {
            v = ashr32(v, (uint32_t)(-d));
        } else if (d > 0) {
            v = (int32_t)((uint32_t)v << ((uint32_t)d & 31u));
        }
        out_local[i] = v + hf->world_offset[i];
    }
}

static int32_t hf_plane_eval_depth(const int16_t pl[4], const int32_t pt[3])
{
    int64_t dot = (int64_t)pl[0] * (int64_t)pt[0] +
                  (int64_t)pl[1] * (int64_t)pt[1] +
                  (int64_t)pl[2] * (int64_t)pt[2];
    return (int32_t)ashr64(dot, 12u) + (int32_t)pl[3];
}

static int32_t hf_plane_surface_z_world(const ow_dpc_heightfield *hf,
                                        const int16_t pl[4],
                                        const int32_t local_pt[3])
{
    int32_t d = hf->node_shift - hf->root_shift;
    int32_t local_z;
    if (pl[2] == 0) {
        local_z = local_pt[2];
    } else {
        int64_t num = -((int64_t)pl[3] * 4096) -
                      (int64_t)pl[0] * (int64_t)local_pt[0] -
                      (int64_t)pl[1] * (int64_t)local_pt[1];
        local_z = (int32_t)(num / (int64_t)pl[2]);
    }
    local_z -= hf->world_offset[2];
    if (d < 0) {
        return (int32_t)((uint32_t)local_z << ((uint32_t)(-d) & 31u));
    } else if (d > 0) {
        return ashr32(local_z, (uint32_t)d);
    }
    return local_z;
}

int ow_dpc_query_heightfield_contact(const ow_dpc_scene *scene,
                                     const int32_t world_pos[3],
                                     const int32_t mover_offset[3],
                                     ow_hf_contact *out_contact)
{
    int32_t qworld[3];
    uint32_t i;

    if (out_contact != NULL) {
        memset(out_contact, 0, sizeof(*out_contact));
    }
    if (scene == NULL || world_pos == NULL || out_contact == NULL) {
        return 0;
    }

    qworld[0] = world_pos[0] + (mover_offset ? mover_offset[0] : 0);
    qworld[1] = world_pos[1] + (mover_offset ? mover_offset[1] : 0);
    qworld[2] = world_pos[2] + (mover_offset ? mover_offset[2] : 0);

    for (i = 0u; i < scene->heightfield_count; i++) {
        const ow_dpc_heightfield *hf = &scene->heightfields[i];
        int32_t lpt[3];
        int16_t p1[4] = { 0, 0, 0, 0 };
        int16_t p2[4] = { 0, 0, 0, 0 };
        const int16_t *chosen;
        int32_t depth;
        int32_t max_neg_depth;

        world_to_hf_local(hf, qworld, lpt);
        if (!ow_dpc_heightfield_point_test(hf, lpt, p1, p2)) {
            continue;
        }
        chosen = p1;
        depth = hf_plane_eval_depth(p1, lpt);
        if ((hf->flags & 1u) != 0u && depth >= 0) {
            chosen = p2;
            depth = hf_plane_eval_depth(p2, lpt);
        }

        /* Exact Phase 2 threshold from src/hook/heightfield.c:1953-1956 */
        max_neg_depth = -(0x32 << ((uint32_t)hf->node_shift & 31u));
        if (depth < 0 && depth > max_neg_depth) {
            int32_t shift_delta = hf->node_shift - hf->root_shift;
            int32_t wdepth = -depth;
            if (shift_delta < 0) {
                wdepth = (int32_t)((uint32_t)wdepth << ((uint32_t)(-shift_delta) & 31u));
            } else if (shift_delta > 0) {
                wdepth = ashr32(wdepth, (uint32_t)shift_delta);
            }

            out_contact->hit         = 1;
            out_contact->hf_index    = (int32_t)i;
            out_contact->node_shift  = hf->node_shift;
            out_contact->root_shift  = hf->root_shift;
            out_contact->shift_delta = shift_delta;
            memcpy(out_contact->local_pt, lpt, sizeof(lpt));
            memcpy(out_contact->plane, chosen, sizeof(out_contact->plane));
            out_contact->depth_hf    = depth;
            out_contact->world_depth = wdepth;
            out_contact->push[0]     = (int32_t)ashr64((int64_t)chosen[0] * (int64_t)wdepth, 12u);
            out_contact->push[1]     = (int32_t)ashr64((int64_t)chosen[1] * (int64_t)wdepth, 12u);
            out_contact->push[2]     = (int32_t)ashr64((int64_t)chosen[2] * (int64_t)wdepth, 12u);
            out_contact->surface_z_world = hf_plane_surface_z_world(hf, chosen, lpt);
            return 1;
        }
    }
    return 0;
}

int ow_dpc_query_heightfield_surface_z(const ow_dpc_scene *scene,
                                       int32_t wx, int32_t wy, int32_t ref_wz,
                                       int32_t *out_z, int16_t out_normal[3])
{
    int32_t wpt[3];
    uint32_t i;
    int found = 0;
    int32_t best_z = 0;
    int32_t best_dist = 0x7FFFFFFF;
    int16_t best_n[3] = { 0, 0, 4096 };

    if (scene == NULL || out_z == NULL) {
        return 0;
    }
    wpt[0] = wx;
    wpt[1] = wy;
    wpt[2] = ref_wz;

    for (i = 0u; i < scene->heightfield_count; i++) {
        const ow_dpc_heightfield *hf = &scene->heightfields[i];
        int32_t lpt[3];
        int16_t p1[4] = { 0, 0, 0, 0 };
        int16_t p2[4] = { 0, 0, 0, 0 };
        int layer_count;
        int li;

        world_to_hf_local(hf, wpt, lpt);
        if (!ow_dpc_heightfield_point_test(hf, lpt, p1, p2)) {
            continue;
        }
        layer_count = ((hf->flags & 1u) != 0u) ? 2 : 1;
        for (li = 0; li < layer_count; li++) {
            const int16_t *pl = (li == 0) ? p1 : p2;
            int32_t sz;
            int32_t dist;
            if (pl[2] <= 0) {
                continue;
            }
            sz = hf_plane_surface_z_world(hf, pl, lpt);
            dist = (sz > ref_wz) ? (sz - ref_wz) : (ref_wz - sz);
            if (!found || dist < best_dist) {
                found = 1;
                best_z = sz;
                best_dist = dist;
                best_n[0] = pl[0];
                best_n[1] = pl[1];
                best_n[2] = pl[2];
            }
        }
    }

    if (found) {
        *out_z = best_z;
        if (out_normal != NULL) {
            out_normal[0] = best_n[0];
            out_normal[1] = best_n[1];
            out_normal[2] = best_n[2];
        }
    }
    return found;
}

int ow_dpc_volume_contains(const ow_dpc_volume *vol, const int32_t world_pos[3])
{
    uint8_t i;
    int32_t rx, ry, rz;

    if (vol == NULL || world_pos == NULL || vol->plane_count == 0u) {
        return 0;
    }
    rx = world_pos[0] - vol->origin[0];
    ry = world_pos[1] - vol->origin[1];
    rz = world_pos[2] - vol->origin[2];

    for (i = 0u; i < vol->plane_count; i++) {
        int64_t dot = (int64_t)vol->planes[i][0] * (int64_t)rx +
                      (int64_t)vol->planes[i][1] * (int64_t)ry +
                      (int64_t)vol->planes[i][2] * (int64_t)rz;
        int64_t dist = ashr64(dot, 12u) + (int64_t)vol->planes[i][3];
        if (dist <= 0) {
            return 0;
        }
    }
    return 1;
}

/* ---------------------------------------------------------------------------
 * 5. .GPC / .RPC Ramp & Group Ground Queries (matching src/hook/world.c)
 * --------------------------------------------------------------------------- */

int ow_ramps_parse(const uint8_t *gpc_data, size_t gpc_size,
                   const uint8_t *rpc_data, size_t rpc_size,
                   ow_ramps_world *out)
{
    uint32_t gcnt, rcnt;
    size_t gbytes, rbytes;

    if (gpc_data == NULL || rpc_data == NULL || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    if (gpc_size < 20u || rpc_size < 20u) {
        return -1;
    }
    if (memcmp(gpc_data, "CPMG", 4u) != 0 || rd_le32(gpc_data + 4u) != 0x43u) {
        return -1;
    }
    if (memcmp(rpc_data, "CPMR", 4u) != 0 || rd_le32(rpc_data + 4u) != 0x43u) {
        return -1;
    }
    out->timestamp_gpc = rd_le32(gpc_data + 8u);
    out->timestamp_rpc = rd_le32(rpc_data + 8u);
    gcnt = rd_le32(gpc_data + 16u);
    rcnt = rd_le32(rpc_data + 16u);
    if (gcnt > OW_RAMPS_MAX_GROUPS || rcnt > OW_RAMPS_MAX_RAMPS) {
        return -1;
    }
    gbytes = (size_t)gcnt * 32u;
    rbytes = (size_t)rcnt * 40u;
    if (20u + gbytes > gpc_size || 20u + rbytes > rpc_size) {
        return -1;
    }
    memcpy(out->groups, gpc_data + 20u, gbytes);
    memcpy(out->ramps, rpc_data + 20u, rbytes);
    out->group_count = gcnt;
    out->ramp_count  = rcnt;
    out->loaded      = 1;
    return 0;
}

int ow_ramps_load_vfs(const ow_vfs *vfs, const char *env_stem, ow_ramps_world *out)
{
    char gpc_path[256];
    char rpc_path[256];
    uint8_t *gbuf = NULL;
    uint8_t *rbuf = NULL;
    size_t gsz = 0u, rsz = 0u;
    int rc;

    if (vfs == NULL || env_stem == NULL || env_stem[0] == '\0' || out == NULL) {
        return -1;
    }
    snprintf(gpc_path, sizeof(gpc_path), "structs/%s.gpc", env_stem);
    snprintf(rpc_path, sizeof(rpc_path), "structs/%s.rpc", env_stem);
    if (ow_vfs_read_all(vfs, gpc_path, &gbuf, &gsz) != OW_VFS_OK) {
        return -1;
    }
    if (ow_vfs_read_all(vfs, rpc_path, &rbuf, &rsz) != OW_VFS_OK) {
        ow_vfs_free(gbuf);
        return -1;
    }
    rc = ow_ramps_parse(gbuf, gsz, rbuf, rsz, out);
    ow_vfs_free(gbuf);
    ow_vfs_free(rbuf);
    return rc;
}

int ow_ramps_ground_at(const ow_ramps_world *rw, int32_t wx, int32_t wy, int32_t wz,
                       int32_t *out_ground_z)
{
    int32_t grp_idx = -1;
    uint32_t i;
    const uint8_t *g;
    int32_t ground;
    uint16_t r_first, r_last;
    uint32_t ri;

    if (rw == NULL || !rw->loaded || rw->group_count == 0u || out_ground_z == NULL) {
        return 0;
    }

    for (i = 0u; i < rw->group_count; i++) {
        const uint8_t *cg = rw->groups + (size_t)i * 32u;
        int32_t lx = wx - rd_le32s(cg + 0u);
        int32_t ly = wy - rd_le32s(cg + 4u);
        int32_t sx = rd_le32s(cg + 0x0Cu);
        int32_t sy = rd_le32s(cg + 0x10u);
        if (cg[0x1Cu] != 0u) {
            int32_t sinv = rd_le16s(cg + 0x14u);
            int32_t cosv = rd_le16s(cg + 0x16u);
            int32_t nx = ashr32(lx * cosv - ly * sinv, 12u);
            int32_t ny = ashr32(cosv * ly + sinv * lx, 12u);
            lx = nx;
            ly = ny;
        }
        if (lx >= 0 && ly >= 0 && lx <= sx && ly <= sy) {
            grp_idx = (int32_t)i;
            if (wz + 0xA0 > rd_le32s(cg + 8u)) {
                break;
            }
        }
    }
    if (grp_idx < 0) {
        return 0;
    }

    g = rw->groups + (size_t)grp_idx * 32u;
    ground = rd_le32s(g + 8u);
    if (g[0x1Du] == 0u) {
        ground -= 32000;
    }
    r_first = rd_le16(g + 0x18u);
    r_last  = rd_le16(g + 0x1Au);
    if (r_last >= rw->ramp_count) {
        r_last = (rw->ramp_count > 0u) ? (uint16_t)(rw->ramp_count - 1u) : 0u;
    }

    for (ri = (uint32_t)r_first; ri <= (uint32_t)r_last && ri < rw->ramp_count; ri++) {
        const uint8_t *rmp = rw->ramps + (size_t)ri * 40u;
        int32_t span0 = rd_le16s(rmp + 2u);
        int32_t span1 = rd_le16s(rmp + 4u);
        int32_t dir0  = rd_le16s(rmp + 6u);
        int32_t dir1  = rd_le16s(rmp + 8u);
        int32_t dx = wx - rd_le32s(rmp + 0x20u);
        int32_t dy = wy - rd_le32s(rmp + 0x24u);
        int32_t u = ashr32(dx * dir1 - dy * dir0, 12u);
        int32_t v = ashr32(dy * dir1 + dir0 * dx, 12u);
        int32_t h0, h1, h2, h3, h;

        if (rmp[0] > 1u || span0 <= 0 || span1 <= 0) {
            continue;
        }
        if (u < 0 || v < 0 || u > span0 || v > span1) {
            continue;
        }
        if (rmp[0] == 1u && ((int64_t)span1 * (int64_t)u) / (int64_t)span0 < (int64_t)v) {
            continue;
        }
        h0 = rd_le32s(rmp + 0x10u);
        h1 = rd_le32s(rmp + 0x14u);
        h2 = rd_le32s(rmp + 0x18u);
        h3 = rd_le32s(rmp + 0x1Cu);
        if (rmp[1] != 0u) {
            int32_t bot = h0 + (int32_t)(((int64_t)u * (int64_t)(h1 - h0)) / (int64_t)span0);
            int32_t top = h2 + (int32_t)(((int64_t)u * (int64_t)(h3 - h2)) / (int64_t)span0);
            h = bot + (int32_t)(((int64_t)v * (int64_t)(top - bot)) / (int64_t)span1);
        } else if (h2 == h0) {
            h = h0 + (int32_t)(((int64_t)u * (int64_t)(h1 - h0)) / (int64_t)span0);
        } else {
            h = h0 + (int32_t)(((int64_t)v * (int64_t)(h2 - h0)) / (int64_t)span1);
        }
        if (h > ground && wz + 0xA0 > h) {
            ground = h;
        }
    }

    *out_ground_z = ground;
    return 1;
}

/* ---------------------------------------------------------------------------
 * 6. .MC Skeleton Animations (motion.ff)
 * --------------------------------------------------------------------------- */

int ow_mc_parse(const uint8_t *data, size_t size, ow_mc_motion *out)
{
    uint32_t fcnt, f, v;
    size_t expected;

    if (data == NULL || size < 4u || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    fcnt = rd_le32(data);
    expected = 4u + (size_t)fcnt * OW_MC_VECTORS_PER_FRAME * 8u;
    if (fcnt == 0u || fcnt > 65536u || size < expected) {
        return -1;
    }
    out->frames = (ow_mc_frame *)calloc((size_t)fcnt, sizeof(ow_mc_frame));
    if (out->frames == NULL) {
        return -1;
    }
    out->frame_count = fcnt;

    for (f = 0u; f < fcnt; f++) {
        size_t base = 4u + (size_t)f * OW_MC_VECTORS_PER_FRAME * 8u;
        int16_t rx = rd_le16s(data + base + 0u);
        int16_t ry = rd_le16s(data + base + 2u);
        int16_t rz = rd_le16s(data + base + 4u);
        /* Match motion_read_named (0x415CD8): subtract 578.56 from root y, truncating toward zero */
        out->frames[f].root_pos[0] = rx;
        out->frames[f].root_pos[1] = (int16_t)((double)ry - 578.56);
        out->frames[f].root_pos[2] = rz;

        for (v = 1u; v < OW_MC_VECTORS_PER_FRAME; v++) {
            size_t off = base + (size_t)v * 8u;
            out->frames[f].bone_angles[v - 1u][0] = rd_le16s(data + off + 0u);
            out->frames[f].bone_angles[v - 1u][1] = rd_le16s(data + off + 2u);
            out->frames[f].bone_angles[v - 1u][2] = rd_le16s(data + off + 4u);
        }
    }
    return 0;
}

int ow_mc_load_ff(const ow_ff_vfs_archive *motion_ff, const char *mc_name, ow_mc_motion *out)
{
    const uint8_t *slice = NULL;
    uint32_t slen = 0u;

    if (motion_ff == NULL || mc_name == NULL || out == NULL) {
        return -1;
    }
    if (ow_ff_vfs_get_slice(motion_ff, mc_name, &slice, &slen) != 1) {
        return -1;
    }
    return ow_mc_parse(slice, (size_t)slen, out);
}

static int16_t wrap_angle_4096(int32_t a)
{
    a %= 4096;
    if (a >= 2048) a -= 4096;
    if (a < -2048) a += 4096;
    return (int16_t)a;
}

void ow_mc_sample(const ow_mc_motion *m, float frame_f, int loop, ow_mc_frame *out_pose)
{
    uint32_t f0, f1;
    float frac;
    int i, b;

    if (out_pose == NULL) return;
    memset(out_pose, 0, sizeof(*out_pose));
    if (m == NULL || m->frames == NULL || m->frame_count == 0u) return;

    if (frame_f < 0.0f) frame_f = 0.0f;
    f0 = (uint32_t)floorf(frame_f);
    frac = frame_f - (float)f0;
    if (loop) {
        f0 %= m->frame_count;
        f1 = (f0 + 1u) % m->frame_count;
    } else {
        if (f0 >= m->frame_count - 1u) {
            f0 = m->frame_count - 1u;
            f1 = f0;
            frac = 0.0f;
        } else {
            f1 = f0 + 1u;
        }
    }

    for (i = 0; i < 3; i++) {
        float a = (float)m->frames[f0].root_pos[i];
        float c = (float)m->frames[f1].root_pos[i];
        out_pose->root_pos[i] = (int16_t)lroundf(a + (c - a) * frac);
    }
    for (b = 0; b < 18; b++) {
        for (i = 0; i < 3; i++) {
            int32_t a = (int32_t)m->frames[f0].bone_angles[b][i];
            int32_t c = (int32_t)m->frames[f1].bone_angles[b][i];
            int32_t delta = (int32_t)wrap_angle_4096(c - a);
            out_pose->bone_angles[b][i] = wrap_angle_4096(a + (int32_t)lroundf((float)delta * frac));
        }
    }
}

void ow_mc_free(ow_mc_motion *m)
{
    if (m == NULL) return;
    free(m->frames);
    memset(m, 0, sizeof(*m));
}

/* ---------------------------------------------------------------------------
 * 7. .SPT Front-End Script & Briefing Loader (shelldb/, misn/)
 * --------------------------------------------------------------------------- */

static int spt_next_token(const char *text, size_t len, size_t *pos,
                          char *out_tok, size_t cap)
{
    size_t i = *pos;
    size_t o = 0u;

    while (i < len) {
        /* Skip whitespace and ';' line comments */
        while (i < len && (text[i] == ' ' || text[i] == '\t' ||
                           text[i] == '\r' || text[i] == '\n' || text[i] == ',')) {
            i++;
        }
        if (i < len && text[i] == ';') {
            while (i < len && text[i] != '\n') {
                i++;
            }
            continue;
        }
        break;
    }
    if (i >= len) {
        *pos = i;
        return 0;
    }

    if (text[i] == '"') {
        i++;
        while (i < len && text[i] != '"') {
            if (o + 1u < cap) {
                out_tok[o++] = text[i];
            }
            i++;
        }
        if (i < len && text[i] == '"') {
            i++;
        }
    } else {
        while (i < len && text[i] != ' ' && text[i] != '\t' &&
               text[i] != '\r' && text[i] != '\n' && text[i] != ',' && text[i] != ';') {
            if (o + 1u < cap) {
                out_tok[o++] = text[i];
            }
            i++;
        }
    }
    out_tok[o] = '\0';
    *pos = i;
    return 1;
}

int ow_spt_parse(const char *text, size_t len, ow_spt_screen *out)
{
    size_t pos = 0u;
    char tok[160];
    ow_spt_control *cur = NULL;

    if (text == NULL || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));

    while (spt_next_token(text, len, &pos, tok, sizeof(tok))) {
        if (strcmp(tok, "ENDSCRIPT") == 0) {
            break;
        }
        if (cur == NULL) {
            if (strcmp(tok, "DB") == 0) {
                (void)spt_next_token(text, len, &pos, out->db_path, sizeof(out->db_path));
            } else if (strcmp(tok, "BACKGROUND") == 0) {
                (void)spt_next_token(text, len, &pos, out->background, sizeof(out->background));
            } else if (strcmp(tok, "CONTROLS") == 0) {
                char ctok[64];
                if (spt_next_token(text, len, &pos, ctok, sizeof(ctok))) {
                    if (strstr(ctok, "keyboard") != NULL) out->controls_mask |= 1u;
                    if (strstr(ctok, "mouse") != NULL)    out->controls_mask |= 8u;
                    if (strstr(ctok, "joystick") != NULL) out->controls_mask |= 16u;
                }
            } else if (strcmp(tok, "BUTTON") == 0 || strcmp(tok, "LABEL") == 0 ||
                       strcmp(tok, "TOGGLE") == 0 || strcmp(tok, "LISTBOX") == 0 ||
                       strcmp(tok, "LISTVIEW") == 0 || strcmp(tok, "TEXTBOX") == 0 ||
                       strcmp(tok, "SCROLLBAR") == 0 || strcmp(tok, "SLIDER") == 0 ||
                       strcmp(tok, "ANIMATION") == 0 || strcmp(tok, "MOVIE") == 0) {
                char idtok[32];
                if (out->control_count < OW_SPT_MAX_CONTROLS) {
                    cur = &out->controls[out->control_count++];
                    memset(cur, 0, sizeof(*cur));
                    copy_str(cur->kind, sizeof(cur->kind), tok);
                    cur->id = -1;
                    if (spt_next_token(text, len, &pos, idtok, sizeof(idtok))) {
                        cur->id = (int32_t)strtol(idtok, NULL, 10);
                    }
                }
            }
        } else {
            if (strcmp(tok, "END") == 0) {
                cur = NULL;
            } else if (strcmp(tok, "LOCATION") == 0) {
                char tx[32], ty[32];
                if (spt_next_token(text, len, &pos, tx, sizeof(tx)) &&
                    spt_next_token(text, len, &pos, ty, sizeof(ty))) {
                    cur->x = (int32_t)strtol(tx, NULL, 10);
                    cur->y = (int32_t)strtol(ty, NULL, 10);
                }
            } else if (strcmp(tok, "DIMENSIONS") == 0) {
                char tw[32], th[32];
                if (spt_next_token(text, len, &pos, tw, sizeof(tw)) &&
                    spt_next_token(text, len, &pos, th, sizeof(th))) {
                    cur->w = (int32_t)strtol(tw, NULL, 10);
                    cur->h = (int32_t)strtol(th, NULL, 10);
                }
            } else if (strcmp(tok, "STRING") == 0) {
                (void)spt_next_token(text, len, &pos, cur->text, sizeof(cur->text));
            } else if (strcmp(tok, "DISABLED") == 0) {
                cur->disabled = 1;
            } else if (strcmp(tok, "INVISIBLE") == 0) {
                cur->invisible = 1;
            }
        }
    }
    return 0;
}

int ow_spt_load_vfs(const ow_vfs *vfs, const char *rel_path, ow_spt_screen *out)
{
    uint8_t *buf = NULL;
    size_t size = 0u;
    int rc;

    if (vfs == NULL || rel_path == NULL || out == NULL) {
        return -1;
    }
    if (ow_vfs_read_all(vfs, rel_path, &buf, &size) != OW_VFS_OK) {
        return -1;
    }
    rc = ow_spt_parse((const char *)buf, size, out);
    ow_vfs_free(buf);
    return rc;
}

int ow_briefing_load_vfs(const ow_vfs *vfs, const char *mission_name,
                         char *out_buf, size_t out_cap)
{
    char rel[256];
    uint8_t *buf = NULL;
    size_t size = 0u;
    size_t copy_n;

    if (vfs == NULL || mission_name == NULL || out_buf == NULL || out_cap == 0u) {
        return -1;
    }
    out_buf[0] = '\0';
    snprintf(rel, sizeof(rel), "misn/%sa.txt", mission_name);
    if (ow_vfs_read_all(vfs, rel, &buf, &size) != OW_VFS_OK) {
        if (ow_vfs_read_all(vfs, "misn/undefa.txt", &buf, &size) != OW_VFS_OK) {
            return -1;
        }
    }
    copy_n = (size < out_cap - 1u) ? size : (out_cap - 1u);
    if (copy_n > 0u) {
        memcpy(out_buf, buf, copy_n);
    }
    out_buf[copy_n] = '\0';
    ow_vfs_free(buf);
    return 0;
}

/* ---------------------------------------------------------------------------
 * 8. Asset Archives (units.ff + motion.ff)
 * --------------------------------------------------------------------------- */

int ow_asset_archives_open(const ow_vfs *vfs, ow_asset_archives *out)
{
    if (vfs == NULL || out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    (void)ow_ff_vfs_open(vfs, "units.ff", &out->units_ff);
    (void)ow_ff_vfs_open(vfs, "motion.ff", &out->motion_ff);
    return (out->units_ff != NULL || out->motion_ff != NULL) ? 0 : -1;
}

void ow_asset_archives_close(ow_asset_archives *arc)
{
    if (arc == NULL) {
        return;
    }
    if (arc->units_ff != NULL) {
        ow_ff_vfs_close(arc->units_ff);
        arc->units_ff = NULL;
    }
    if (arc->motion_ff != NULL) {
        ow_ff_vfs_close(arc->motion_ff);
        arc->motion_ff = NULL;
    }
}

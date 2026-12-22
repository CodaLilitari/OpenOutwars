/* The mission file plumbing, transcribed from the GOG exe:

 * mission_alloc_buffer (0x48288C: 0x5DC0 bytes into g_missionFile),

 * mission_free_buffer (0x48289C: tail-jmp to free, slot left

 * dangling), mission_read_file (0x482810: MISN\ or NETMISN\ +

 * name + ".mis" into a stack 0x12C buffer, whole file read with

 * flags 1/1/1, size to g_missionFileSize, returns the size with

 * its low byte replaced by (size >= 1) - the setge al result),

 * the six path builders after mission_load_world (writes into

 * the fixed buffers at 0xA040A0..., MISN-vs-NETMISN chosen by

 * net_game_active), and mission_load_world itself (0x48B378:

 * despite the name it only manages the MPGDI world handle at

 * 0xF8472C - create on arg 0, tear down and rebuild on arg 1).

 * Path building is strcpy/strcat rather than the CRT sprintf the

 * original calls; the bytes produced are the same. */

#include "owhook.h"

#include <string.h>



void ow_mission_alloc_buffer(uint8_t **file_slot,

                             const ow_mission_ops *ops)

{

    *file_slot = ops->alloc(0x5DC0);

}



void ow_mission_free_buffer(uint8_t **file_slot,

                            const ow_mission_ops *ops)

{

    ops->free_mem(*file_slot);

}



int32_t ow_mission_read_file(const char *name, int32_t is_net,

                             uint8_t **file_slot, int32_t *size_slot,

                             const ow_mission_ops *ops)

{

    char path[0x12C];

    int32_t size;



    strcpy(path, is_net ? "NETMISN\\" : "MISN\\");

    strcat(path, name);

    strcat(path, ".mis");

    size = ops->read_into(*file_slot, path);

    *size_slot = size;

    return (size & ~0xFF) | (size >= 1 ? 1 : 0);

}



static char *build(char *dst, const char *dir, const char *name,

                   const char *middle, const char *ext)

{

    strcpy(dst, dir);

    strcat(dst, name);

    strcat(dst, middle);

    strcat(dst, ".");

    strcat(dst, ext);

    return dst;

}



char *ow_mission_path_gpc(char *dst, const char *name)

{

    return build(dst, "STRUCTS\\", name, "", "GPC");

}



char *ow_mission_path_rpc(char *dst, const char *name)

{

    return build(dst, "STRUCTS\\", name, "", "RPC");

}



char *ow_mission_path_wf(char *dst, const char *name,

                         const ow_mission_ops *ops)

{

    return build(dst, ops->net_active() ? "NETMISN\\" : "MISN\\",

                 name, "", "WF");

}



char *ow_mission_path_bfg(char *dst, const char *name,

                          const ow_mission_ops *ops)

{

    return build(dst, ops->net_active() ? "NETMISN\\" : "MISN\\",

                 name, "", "BFG");

}



char *ow_mission_path_dbfg(char *dst, const char *name,

                           const ow_mission_ops *ops)

{

    return build(dst, ops->net_active() ? "NETMISN\\" : "MISN\\",

                 name, "d", "BFG");

}



char *ow_mission_path_fbfg(char *dst, const char *name,

                           const ow_mission_ops *ops)

{

    return build(dst, ops->net_active() ? "NETMISN\\" : "MISN\\",

                 name, "f", "BFG");

}



/* mission_load helpers: Pascal strings through a stack buffer,

 * as the original's strncpy + explicit terminator leaves them. */

static const uint8_t *read_pstr(const uint8_t *p, char *out)

{

    uint32_t n = p[0];

    ow_strncpy(out, (const char *)p + 1, n);

    out[n] = '\0';

    return p + 1 + n;

}



static const uint8_t *read_pstr_stripped(const uint8_t *p, char *out,

                                         char *dst)

{

    p = read_pstr(p, out);

    {

        char *dot = (char *)ow_strrchr(out, '.');

        if (dot != NULL)

            *dot = '\0';

    }

    strcpy(dst, out);

    return p;

}



static int32_t rd_i32(const uint8_t **pp)

{

    int32_t v;

    memcpy(&v, *pp, 4);

    *pp += 4;

    return v;

}



int32_t ow_mission_load(const uint8_t *data, int32_t *squadmates3,

                        int32_t *suit_out, int32_t *weapons5,

                        int32_t *climate_out,

                        const ow_mission_load_globals *g,

                        const ow_mission_load_ops *ops)

{

    char buf[0x100];

    const uint8_t *p = data;

    int32_t version;

    int32_t i;



    ops->reset_state();



    p = read_pstr(p, buf);

    if (ow_strcmp(buf, "Mission Builder v1.8") == 0) {

        version = 8;

    } else if (ow_strcmp(buf, "Mission Builder v1.9") == 0) {

        version = 9;

    } else {

        char msg[0x80];

        ops->load_string(0x6E8C, msg, 0x7F);

        ops->message_box(msg);

        return 0;

    }



    p = read_pstr(p, buf);

    strcpy(g->title, buf);

    *g->multiplayer = rd_i32(&p);

    p = read_pstr(p, buf);

    strcpy(g->default_codename, buf);

    *g->max_players = rd_i32(&p);

    *g->game_type = rd_i32(&p);

    *g->game_options = *p;

    p += 1;

    *g->tech_level = rd_i32(&p);

    for (i = 0; i < 3; i++)

        squadmates3[i] = rd_i32(&p);

    *suit_out = rd_i32(&p);

    for (i = 0; i < 5; i++)

        weapons5[i] = rd_i32(&p);



    p = read_pstr_stripped(p, buf, g->environment_file);

    p += 2; /* environment id, skipped */

    *climate_out = rd_i32(&p);

    p += 12; /* reserved */



    {

        int32_t n = rd_i32(&p);

        *g->model_file_count = n;

        for (i = 0; i < n; i++) {

            p = read_pstr_stripped(p, buf,

                                   g->model_names + (size_t)i * 0x12C);

            p += 2;

        }

    }

    {

        int32_t n = rd_i32(&p);

        *g->unit_file_count = n;

        for (i = 0; i < n; i++) {

            p = read_pstr_stripped(p, buf,

                                   g->unit_names + (size_t)i * 0x12C);

            p += 2;

        }

    }



    {

        int32_t t = rd_i32(&p);

        *g->time_limit = t;

        if (t != 0) {

            *g->time_zero = 0;

            *g->time_flag = 1;

            *g->time_limit = t * 1000000;

        } else {

            *g->time_flag = 0;

        }

    }



    p += 8; /* map size, skipped by the loader */

    {

        uint8_t start_byte = *p;

        p += 4;

        *g->mission_start = (uint8_t)(start_byte == 2);

    }

    for (i = 0; i < 6; i++) {

        g->bound_values[i] = rd_i32(&p);

        g->bound_types[i] = (uint8_t)rd_i32(&p);

    }



    {

        const uint8_t *rec = p;

        uint8_t *atm = g->atmosphere;

        uint16_t w;

        int32_t v;

        p += 0x30;

        memcpy(&w, rec, 2);

        atm[6] = (uint8_t)w;

        memcpy(&v, rec + 2, 4);

        memcpy(atm + 0xC, &v, 4);

        atm[7] = rec[6];

        atm[8] = rec[7];

        atm[9] = rec[8];

        memcpy(atm + 0x10, rec + 9, 12);      /* fog powers */

        atm[0x1C] = rec[0x15];

        atm[0x1D] = rec[0x16];

        atm[0x1E] = rec[0x17];

        memcpy(atm + 0x20, rec + 0x18, 4);    /* clip */

        memcpy(atm + 0x24, rec + 0x1C, 4);    /* sensor */

        memcpy(atm + 0x28, rec + 0x20, 4);    /* lantern range */

        memcpy(atm + 0x2C, rec + 0x24, 4);    /* lantern intensity */

        memcpy(&w, rec + 0x28, 2);

        memcpy(atm + 0x30, &w, 2);

        memcpy(&w, rec + 0x2C, 2);

        memcpy(atm + 0x32, &w, 2);

    }



    p = read_pstr(p, buf);

    strcpy(g->map_files[0], buf);

    if (version == 9) {

        int32_t k;

        for (k = 1; k < 4; k++) {

            p = read_pstr(p, buf);

            strcpy(g->map_files[k], buf);

        }

        for (k = 0; k < 8; k++)

            g->map_z[k] = rd_i32(&p);

    }

    g->map_dimensions[0] = rd_i32(&p);

    g->map_dimensions[1] = rd_i32(&p);

    g->map_offset[0] = rd_i32(&p);

    g->map_offset[1] = rd_i32(&p);

    p = read_pstr(p, buf);

    strcpy(g->panorama_file, buf);

    return 1;

}



/* ---- mission_load_entities ---------------------------------------- */



static void wr32(uint8_t *p, size_t at, uint32_t v)

{

    memcpy(p + at, &v, 4);

}



static uint32_t rd32(const uint8_t *p)

{

    uint32_t v;

    memcpy(&v, p, 4);

    return v;

}



int32_t ow_unit_orders_parse(int32_t unit_index, const uint8_t *data,

                             uint8_t *unit, uint8_t *scratch_orders)

{

    const uint8_t *start = data;

    const uint8_t *p = data + 4;

    int32_t count = data[0];

    uint8_t *orders;

    int32_t i;



    if (unit_index >= 0) {

        orders = unit + 0xA8;

        unit[0xA6] = (uint8_t)count;

    } else {

        orders = scratch_orders;

        wr32(scratch_orders, 0x90, (uint32_t)count);

    }



    if (count > 0) {

        for (i = 0; i < count; i++) {

            uint8_t *out = orders + (size_t)i * 0x10;

            int32_t params[9];

            int32_t k, r;

            wr32(out, 0, (uint32_t)rd_i32(&p));

            out[4] = (uint8_t)rd_i32(&p);

            out[5] = (uint8_t)rd_i32(&p);

            for (k = 0; k < 9; k++)

                params[k] = rd_i32(&p);

            /* the original re-decides per param; final state: */

            switch (out[5]) {

            case 0:

            case 1:

                out[6] = 1;

                out[7] = (uint8_t)params[0];

                break;

            case 2:

                out[6] = 1;

                out[7] = (uint8_t)params[1];

                break;

            case 3:

                out[6] = (uint8_t)params[0];

                for (r = 0; r < params[0]; r++)

                    out[7 + r] = (uint8_t)params[1 + r];

                break;

            default:

                break;

            }

        }

    }



    if (count < 1) {

        if (unit_index >= 0)

            unit[0xA6] = 1;

        else

            wr32(scratch_orders, 0x90, 1);

        orders[5] = 5;

        orders[6] = 1;

        orders[7] = 0;

        orders[4] = 5;

    }

    return (int32_t)(p - start);

}



static const uint8_t *ent_parse_head(const uint8_t *data,

                                     const ow_mission_load_globals *g,

                                     int32_t *climate_global,

                                     const ow_entities_ops *ops)

{

    char buf[0x100];

    const uint8_t *p = data;

    int32_t version;

    int32_t i;



    ops->reset_state();

    p = read_pstr(p, buf);

    if (ow_strcmp(buf, "Mission Builder v1.8") == 0) {

        version = 8;

    } else if (ow_strcmp(buf, "Mission Builder v1.9") == 0) {

        version = 9;

    } else {

        char msg[0x80];

        ops->load_string(0x6E8C, msg, 0x7F);

        ops->message_box(msg);

        return NULL;

    }

    (void)version;



    p = read_pstr(p, buf);

    strcpy(g->title, buf);

    *g->multiplayer = rd_i32(&p);

    p = read_pstr(p, buf);

    strcpy(g->default_codename, buf);

    *g->max_players = rd_i32(&p);

    *g->game_type = rd_i32(&p);

    *g->game_options = *p;

    p += 1;

    *g->tech_level = rd_i32(&p);

    p += 36; /* squadmates, suit, weapons: skipped here */

    p = read_pstr_stripped(p, buf, g->environment_file);

    p += 2;

    *climate_global = rd_i32(&p);

    p += 12;

    {

        int32_t n = rd_i32(&p);

        *g->model_file_count = n;

        for (i = 0; i < n; i++) {

            p = read_pstr_stripped(p, buf,

                                   g->model_names + (size_t)i * 0x12C);

            p += 2;

        }

    }

    {

        int32_t n = rd_i32(&p);

        *g->unit_file_count = n;

        for (i = 0; i < n; i++) {

            p = read_pstr_stripped(p, buf,

                                   g->unit_names + (size_t)i * 0x12C);

            p += 2;

        }

    }

    {

        int32_t t = rd_i32(&p);

        *g->time_limit = t;

        if (t != 0) {

            *g->time_zero = 0;

            *g->time_flag = 1;

            *g->time_limit = t * 1000000;

        } else {

            *g->time_flag = 0;

        }

    }

    p += 8;

    {

        uint8_t b = *p;

        p += 4;

        *g->mission_start = (uint8_t)(b == 2);

    }

    return p;

}



int32_t ow_mission_load_entities(const uint8_t *data,

                                 const ow_mission_load_globals *hg,

                                 const ow_entities_globals *g,

                                 const ow_entities_ops *ops)

{

    char buf[0x100];

    const uint8_t *p;

    int32_t i;



    p = ent_parse_head(data, hg, g->climate, ops);

    if (p == NULL)

        return 0;



    /* bounds, atmosphere, maps: the same stores as mission_load */

    for (i = 0; i < 6; i++) {

        hg->bound_values[i] = rd_i32(&p);

        hg->bound_types[i] = (uint8_t)rd_i32(&p);

    }

    {

        const uint8_t *rec = p;

        uint8_t *atm = hg->atmosphere;

        uint16_t w;

        int32_t v;

        p += 0x30;

        memcpy(&w, rec, 2);

        atm[6] = (uint8_t)w;

        memcpy(&v, rec + 2, 4);

        memcpy(atm + 0xC, &v, 4);

        atm[7] = rec[6];

        atm[8] = rec[7];

        atm[9] = rec[8];

        memcpy(atm + 0x10, rec + 9, 12);

        atm[0x1C] = rec[0x15];

        atm[0x1D] = rec[0x16];

        atm[0x1E] = rec[0x17];

        memcpy(atm + 0x20, rec + 0x18, 4);

        memcpy(atm + 0x24, rec + 0x1C, 4);

        memcpy(atm + 0x28, rec + 0x20, 4);

        memcpy(atm + 0x2C, rec + 0x24, 4);

        memcpy(&w, rec + 0x28, 2);

        memcpy(atm + 0x30, &w, 2);

        memcpy(&w, rec + 0x2C, 2);

        memcpy(atm + 0x32, &w, 2);

    }

    p = read_pstr(p, buf);

    strcpy(hg->map_files[0], buf);

    {

        /* version was consumed in ent_parse_head; re-derive from

         * the stored title-independent marker: the game knows its

         * local; here the caller passes v9 files only through the

         * same gate, so probe the data start again. */

        const uint8_t *v = data;

        int is9;

        {

            char vs[0x100];

            read_pstr(v, vs);

            is9 = ow_strcmp(vs, "Mission Builder v1.9") == 0;

        }

        if (is9) {

            int32_t k;

            for (k = 1; k < 4; k++) {

                p = read_pstr(p, buf);

                strcpy(hg->map_files[k], buf);

            }

            for (k = 0; k < 8; k++)

                hg->map_z[k] = rd_i32(&p);

        }

    }

    hg->map_dimensions[0] = rd_i32(&p);

    hg->map_dimensions[1] = rd_i32(&p);

    hg->map_offset[0] = rd_i32(&p);

    hg->map_offset[1] = rd_i32(&p);

    p = read_pstr(p, buf);

    strcpy(hg->panorama_file, buf);



    /* ---- body ---- */

    p += 12;

    for (i = 0; i < 5; i++)

        p = read_pstr(p, g->text_lines + (size_t)i * 0x81);

    {

    int32_t n = rd_i32(&p);

        *g->flag_count = n;

        for (i = 0; i < n; i++) {

            p = read_pstr(p, buf);

            g->flag_values[i] = (uint8_t)rd_i32(&p);

        }

    }

    {

    int32_t n = rd_i32(&p);

        *g->counter_count = n;

        for (i = 0; i < n; i++) {

            p = read_pstr(p, buf);

            g->counter_values[i] = rd_i32(&p);

        }

    }

    {

    int32_t n = rd_i32(&p);

        *g->trigger_count = n;

        if (n > 0) {

            for (i = 0; i < n; i++) {

                uint8_t *rec = g->triggers + (size_t)i * 0x14;

                int32_t k;

                p = read_pstr(p, buf);

                rec[0] = (uint8_t)rd_i32(&p);

                for (k = 0; k < 4; k++)

                    wr32(rec, 4 + (size_t)k * 4, (uint32_t)rd_i32(&p));

            }

        }

    }

    {

        int32_t n = rd_i32(&p);

        *g->action_count = n;

        if (n > 0) {

            for (i = 0; i < n; i++) {

                uint8_t *rec = g->actions + (size_t)i * 0x18;

                int32_t k;

                p = read_pstr(p, buf);

                wr32(rec, 0, (uint32_t)rd_i32(&p));

                rec[4] = (uint8_t)rd_i32(&p);

                for (k = 0; k < 4; k++)

                    wr32(rec, 8 + (size_t)k * 4, (uint32_t)rd_i32(&p));

                if (rec[4] == 6)

                    *g->kind6_count = (uint8_t)(*g->kind6_count + 1);

            }

        }

    }

    {

    int32_t n = rd_i32(&p);

        *g->nav_count = n;

        if (n > 0) {

            for (i = 0; i < n; i++) {

                uint8_t *rec = g->nav_points + (size_t)i * 0x18;

                p = read_pstr(p, buf);

                wr32(rec, 0, (uint32_t)(rd_i32(&p) << 5));

                wr32(rec, 4, (uint32_t)(rd_i32(&p) << 5));

                wr32(rec, 8, (uint32_t)(rd_i32(&p) << 5));

                wr32(rec, 0xC, (uint32_t)(rd_i32(&p) << 5));

                wr32(rec, 0x10, (uint32_t)(rd_i32(&p) << 5));

                wr32(rec, 0x14, *p);

                p += 1;

            }

        }

    }

    {

        int32_t n = rd_i32(&p);

        *hg->model_file_count = n;

        if (n > 0) {

            for (i = 0; i < n; i++) {

                int32_t raw[3], type;

                int32_t scaled[3];

                int32_t k;

                p = read_pstr(p, buf); /* label, dropped */

                p = read_pstr_stripped(p, buf,

                        hg->model_names + (size_t)i * 0x12C);

                {

                    uint16_t tw;

                    memcpy(&tw, p, 2);

                    type = (int16_t)tw;

                }

                /* pos dwords follow the type word in place */

                raw[0] = (int32_t)rd32(p + 2);

                raw[1] = (int32_t)rd32(p + 6);

                raw[2] = (int32_t)rd32(p + 10);

                for (k = 0; k < 3; k++) {

                    g->object_pos[i * 3 + k] = raw[k] << 5;

                    scaled[k] = raw[k] << 5;

                }

                /* The game converts the three angle dwords at
                 * p+0xE.. to 12-bit words on the stack, then never
                 * uses them for objects: every spawn below receives
                 * a zero word triple. No state to reproduce. */

                if (type == 0xAF1) {

                    /* player_start: no spawn; the scaled position is
                     * recorded and the flag byte set */

                    for (k = 0; k < 3; k++)

                        g->player_start_pos[k] = scaled[k];

                    *g->player_start_flag = 1;

                } else {

                    static const uint16_t zeros[3] = {0, 0, 0};

                    if (type == 0xAFA || type == 0xAFB)

                        /* ctf_flag_create: EAX index 0/1, EDX pos,
                         * EBX zero angle words */

                        ops->object_special(
                            0x422754, type - 0xAFA,
                            g->object_pos + (size_t)i * 3, zeros);

                    else if (type == 0xAF2)

                        /* cyball_create: EAX pos, EDX zero angle
                         * words (EBX unused by the callee) */

                        ops->object_special(
                            0x422CFC,
                            (int32_t)(uintptr_t)(
                                g->object_pos + (size_t)i * 3),
                            zeros, NULL);

                    else

                        /* ordinary model spawn: EAX type, EDX pos,
                         * EBX zero angle words */

                        ops->object_special(
                            0x42244C, type,
                            g->object_pos + (size_t)i * 3, zeros);

                }


                p += 34;

            }

        }

    }

    {

        int32_t unit_total = rd_i32(&p);

        int32_t ui;

        for (ui = 0; ui < unit_total; ui++) {

            char name[0x100];

            int32_t size_d, formation_d, type, side, ammo;

            int32_t pos_scaled[3];

            int16_t araw[3];

            uint16_t words[3];

            uint16_t words_pass[3]; /* angle words in the game's
                                       stack order {a1, a2, a0} */

            uint8_t flags;

            int32_t k;

            int32_t unit_id;



            p = read_pstr(p, name);

            size_d = rd_i32(&p); /* squad size: low byte is
                                    unit_create EBX on the solo path */

            formation_d = rd_i32(&p);

            p = read_pstr(p, buf); /* unit file, dropped */

            {

                uint16_t tw;

                memcpy(&tw, p, 2);

                type = (int16_t)tw;

            }

            side = (int32_t)rd32(p + 2);

            for (k = 0; k < 3; k++)

                pos_scaled[k] = (int32_t)rd32(p + 6 + (size_t)k * 4) << 5;

            /* angles: three i32s; the game uses each low word
             * (read via overlapping dword>>16 loads) */
            for (k = 0; k < 3; k++)
                araw[k] = (int16_t)rd32(p + 0x12 + (size_t)k * 4);

            ammo = (int32_t)rd32(p + 0x1E);

            flags = p[0x22];

            p += 0x22 + 1 + 8;

            for (k = 0; k < 3; k++) {

                int32_t v = araw[k];

                if (v < 0)

                    v += 0x168;

                words[k] = (uint16_t)((v << 12) / 0x168);

            }

            words_pass[0] = words[1];

            words_pass[1] = words[2];

            words_pass[2] = words[0];



            if (flags & 0x20) {

                /* multiplayer path */

                int32_t net_dword;

                {

                    uint16_t wv = (uint16_t)(ui & 0xFF);

                    memcpy(g->unit_count_word, &wv, 2);

                }

                memcpy(&net_dword, g->net_bytes + 3, 4);

                if (net_dword > 0) {

                    ow_cb_args a;

                    memset(&a, 0, sizeof a);

                    a.eax = ui;

                    a.edx = 100;

                    a.ebx = (int32_t)(*(const uint32_t *)(g->net_bytes) >> 24);

                    a.ecx = 1;

                    a.stack[0] = 0;

                    a.stack[1] = (int32_t)(int8_t)formation_d;

                    a.stack[2] = (int32_t)(uintptr_t)pos_scaled;

                    a.stack[3] = (int32_t)(uintptr_t)words_pass;

                    a.stack[4] = ammo;

                    unit_id = (int8_t)ops->unit_create(&a);

                    if (unit_id >= 0) {
                        uint8_t *unit = ops->unit_get(unit_id);
                        unit[0xA5] = 1;
                        (void)ow_unit_orders_parse(-1, p, unit,
                                                   g->scratch_orders);
                        p += ow_unit_orders_parse(unit_id, p, unit,
                                                  g->scratch_orders);
                        unit[0xA6] = 1;
                        unit[0xAC] = 9;
                        unit[0xAD] = 0;
                        unit[0xAE] = 1;
                        unit[0xAF] = g->unit_count_word[0];
                    } else {
                        /* Keep the cursor aligned without looking up unit -1. */
                        p += ow_unit_orders_parse(-1, p, NULL,
                                                  g->scratch_orders);
                    }

                } else {

                    p += ow_unit_orders_parse(-1, p, NULL,

                        g->scratch_orders);

                }

                if (*g->player_count < 0x1E) {

                    int32_t idx = *g->player_count;

                    g->player_pos[idx * 3 + 0] = pos_scaled[0];

                    g->player_pos[idx * 3 + 1] = pos_scaled[1];

                    g->player_pos[idx * 3 + 2] = pos_scaled[2];

                    g->player_angles[idx * 4 + 0] = words[1];

                    g->player_angles[idx * 4 + 1] = words[2];

                    g->player_angles[idx * 4 + 2] = words[0];

                    {

                        int which = side == 0 ? 0 : (side == 1 ? 1 : 2);

                        if (*g->side_counts[which] < 10) {

                            g->side_lists[which][*g->side_counts[which]] =

                                *g->player_count;

                            *g->side_counts[which] =

                                (uint8_t)(*g->side_counts[which] + 1);

                        }

                    }

                    *g->player_count = (uint8_t)(*g->player_count + 1);

                    ops->per_unit_finalize();

                }

            } else {

                ow_cb_args a;

                if (ops->net_active() &&

                    ops->net_mode() != 3 && ops->net_mode() != 4)

                    side = 2;

                memset(&a, 0, sizeof a);

                a.eax = ui;

                a.edx = type;

                a.ebx = (int32_t)(int8_t)size_d;

                a.ecx = 0;

                a.stack[0] = (int32_t)(int8_t)side;

                a.stack[1] = (int32_t)(int8_t)formation_d;

                a.stack[2] = (int32_t)(uintptr_t)pos_scaled;

                a.stack[3] = (int32_t)(uintptr_t)words_pass;

                a.stack[4] = ammo;

                unit_id = (int8_t)ops->unit_create(&a);

                /* On create failure the game skips the rest of
                 * this unit, orders included (its cursor then
                 * desyncs). Per docs/handoff.md the replacement
                 * always consumes the orders block instead; they
                 * land in the scratch block, as for handle -1. */

                if (unit_id >= 0) {

                    uint8_t *unit = ops->unit_get(unit_id);

                    unit[0x3A] = flags;

                    name[31] = 0; /* the game's copy is capped */

                    strcpy((char *)unit, name);

                    if (!(flags & 1))

                        unit[0x40] = 0;

                    if (flags & 0x10)

                        *g->side_byte_a03804 = (uint8_t)ui; /* index */

                    if (flags & 2)

                        ops->unit_side_op(0x414620, ui);

                    if (flags & 4)

                        ops->unit_side_op(0x4146F4, ui);

                    if (flags & 8)

                        ops->unit_side_op(0x414774, ui);

                    p += ow_unit_orders_parse(unit_id, p, unit,

                                              g->scratch_orders);

                } else {

                    p += ow_unit_orders_parse(unit_id, p, NULL,

                                              g->scratch_orders);

                }

            }

        }

    }

    {

        int32_t n = rd_i32(&p);

        int32_t k;

        for (k = 0; k < n; k++) {

            int32_t item = rd_i32(&p);

            int32_t vis = rd_i32(&p);

            int32_t col = rd_i32(&p);

            int32_t scaled[3];

            scaled[0] = rd_i32(&p) << 5;

            scaled[1] = rd_i32(&p) << 5;

            scaled[2] = rd_i32(&p) << 5;

            ops->pickup_create(item, scaled, vis, col);

        }

    }

    {

        uint8_t *ob = g->objective;

        wr32(ob, 4, 0);

        wr32(ob, 0, 0);

        wr32(ob, 0xC, 0);

        ob[8] = 1;

        g->side_flags[2] = 1;

        g->side_flags[0] = 9;

        g->side_flags[3] = g->unit_count_word[0];

        g->side_flags[1] = 0;

    }

    return 1;

}



/* mission_start (0x48B728): the launch sequence, in the game's
 * exact call order. Register values that the original merely
 * carries across calls are forwarded explicitly. */

/* Each setter is a four-byte store and return in the game. Keep
 * the writes local to these callers so adjacent getters stay intact. */
static void display_set_field6c(int32_t display, uint32_t value)
{
    wr32((uint8_t *)(uintptr_t)display, 0x6C, value); /* 0x4EFABC */
}

static void net_set_field5c(int32_t session, uint32_t value)
{
    wr32((uint8_t *)(uintptr_t)session, 0x5C, value); /* 0x4F70D8 */
}

static void ms_regs(const ow_mission_start_ops *ops, uint32_t va,
                    int32_t eax, int32_t edx, int32_t ebx, int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    (void)ops->call_regs(va, &a);
}

static float ms_float_at(const uint8_t *base, size_t off)
{
    float f;
    memcpy(&f, base + off, 4);
    return f;
}

static void ms_clamp_float(uint8_t *base, size_t off)
{
    /* the game compares the bits as a signed int against 1.0f */
    int32_t bits;
    memcpy(&bits, base + off, 4);
    if (bits > 0x3F800000) {
        bits = 0x3F800000;
        memcpy(base + off, &bits, 4);
    }
}

void ow_mission_start(uint8_t *setup, const ow_mission_start_globals *g,
                      const ow_mission_start_ops *ops)
{
    uint8_t *world = g->world;
    char name[0x50];
    int32_t sound_word_lo, sound_word_hi;
    int32_t detail;
    float fa, fb, fc;

    ops->call0(0x4359DC);
    ops->call0(0x42F098);
    ops->call0(0x4117D4);
    ops->call0(0x4521B4);
    ops->call0(0x4265E8);
    ops->call0(0x448BA0);
    ops->call0(0x41D6E0);
    ms_regs(ops, 0x4CCAF8, (int32_t)(uintptr_t)g->startup_ptr, 0, 0, 0);
    ops->mission_alloc_buffer();
    ops->mission_read_file((const char *)(setup + 0x40),
                           ops->net_game_active() ? 1 : 0);
    ops->mission_load_entities();
    ops->mission_free_buffer();

    ms_clamp_float(world, 0x3BB4);
    ms_clamp_float(world, 0x3BBC);
    ms_clamp_float(world, 0x3BB8);
    ops->fog_set_enabled(world[0x3BAA]);
    ops->fog_set_colour(world[0x3BAB], world[0x3BAC], world[0x3BAD]);
    {
        int32_t range_i;
        memcpy(&range_i, world + 0x3BB0, 4);
        ops->fog_set_range((float)range_i);
    }
    fa = ms_float_at(world, 0x3BBC);
    fb = ms_float_at(world, 0x3BB8);
    fc = ms_float_at(world, 0x3BB4);
    /* x87: ((2*fb)/fa)/fc with fb and fa passed through */
    ops->fog_set_factors((float)((2.0 * (double)fb / (double)fa)
                                 / (double)fc),
                         fb, fa);

    memcpy(&detail, setup + 0x60, 4);
    if (detail == 0)
        ops->call0(0x46D7A8);
    else if (detail == 1)
        ops->call0(0x46D844);
    else if (detail == 2)
        ops->call0(0x46D8D8);

    ms_regs(ops, 0x4EE4AC, g->display, 1, 0, 0); /* ddraw_init */
    display_set_field6c(g->display, 1);
    ops->call0(0x46D580);                        /* settings_load */
    ops->load_assets(world);
    ops->units_load();
    *g->g_world = g->world_struct;
    ms_regs(ops, 0x4EC950, (int32_t)(uintptr_t)g->world_struct, 0, 0, 0);

    strcpy(g->rpc_path, "STRUCTS\\");
    strcat(g->rpc_path, (const char *)world);
    strcat(g->rpc_path, ".RPC");
    strcpy(g->gpc_path, "STRUCTS\\");
    strcat(g->gpc_path, (const char *)world);
    strcat(g->gpc_path, ".GPC");
    ops->world_load_ramps(*g->g_world, g->gpc_path, g->rpc_path);
    ops->call0(0x435668);
    net_set_field5c(*g->net_state, 3);
    ms_regs(ops, 0x4DA91C, g->net_struct, 0, 0, 0);

    strcpy(name, (const char *)world);
    if (ow_ff_stricmp(name, "oasis05") == 0)
        strcpy(name, "oasis04");
    else if (ow_ff_stricmp(name, "oasis04") == 0)
        strcpy(name, "oasis07");

    ms_regs(ops, 0x4B3544, *g->sound_state, 0,
            (int32_t)(uintptr_t)g->rpc_path, 0);
    *g->byte_f8c2d0 = world[0x30B4];
    {
        int16_t w;
        memcpy(&w, world + 0x3BD4, 2);
        sound_word_lo = w;
        memcpy(&w, world + 0x3BD6, 2);
        sound_word_hi = w;
    }
    ms_regs(ops, 0x4B34E4, *g->sound_state, sound_word_lo,
            sound_word_hi, 0);
    ms_regs(ops, 0x4B63B4, *g->sound_state,
            (int32_t)(uintptr_t)name, 0, 0);
    setup[0x5D] = (uint8_t)ops->mission_run();
    ops->call0(0x4D3F64); /* textures_clear */
    ops->call0(0x46D6B8);
    ms_regs(ops, 0x4EE4AC, g->display, 0, sound_word_hi, 0x10);
    display_set_field6c(g->display, 0);
    ms_regs(ops, 0x4EED54, g->display, 0x280, 0x1E0, 0x10);
    ms_regs(ops, 0x4B3544, *g->sound_state, 0, 0x1A, 0);
    ms_regs(ops, 0x4B679C, *g->sound_state, 1, 0x1A, 0);
    ms_regs(ops, 0x4B34E4, *g->sound_state, 1, 0x1A, 0);
    net_set_field5c(*g->net_state, 1);
    ms_regs(ops, 0x4DA91C, g->net_struct, 0, 0, 0);
}

/* The trigger/action engine (0x485B98, 0x485B20, 0x484F30). */

static int32_t ev_test_ranged(int32_t trig_v, int32_t event_v)
{
    /* event codes 1..3 compare ranged, others compare equal */
    if (event_v >= 1 && event_v <= 3) {
        if (trig_v < event_v)
            return 2;
        return trig_v == event_v ? 1 : 0;
    }
    return trig_v == event_v ? 1 : 0;
}

int32_t ow_trigger_match(const uint8_t *trig, const uint8_t *event)
{
    int32_t ta, tb, tc, td, ea, eb, ec, ed;
    if (trig[0] != event[0])
        return 0;
    if (trig[0] > 6)
        return 1;
    ta = (int32_t)rd32(trig + 4);
    tb = (int32_t)rd32(trig + 8);
    tc = (int32_t)rd32(trig + 0xC);
    td = (int32_t)rd32(trig + 0x10);
    ea = (int32_t)rd32(event + 4);
    eb = (int32_t)rd32(event + 8);
    ec = (int32_t)rd32(event + 0xC);
    ed = (int32_t)rd32(event + 0x10);
    switch (trig[0]) {
    case 0:
        if (ea != ta)
            return 0;
        return ev_test_ranged(tb, eb);
    case 1:
        if (ea != ta || ec != tc || ed != td)
            return 0;
        return ev_test_ranged(tb, eb);
    case 2:
        if (ea != ta)
            return 0;
        return ev_test_ranged(tc, ec);
    case 3:
        return ea == ta && eb == tb ? 1 : 0;
    case 4:
        if (ea != ta)
            return 0;
        if (tc > ec && tb == 9)
            return 1;
        if (tc < ec && tb == 10)
            return 1;
        return ec == tc && tb == 8 ? 1 : 0;
    case 5:
        if (td == 1)
            return 0;
        if (tc == 1)
            return ec == tc ? 1 : 0;
        if (tb + 60 * ta > eb + 60 * ea)
            return 0;
        return ea <= ta ? 1 : 0;
    default: /* 6: percentage roll */
        return ea <= ta ? 1 : 0;
    }
}

static void act_regs(const ow_action_ops *ops, uint32_t va, int32_t eax,
                     int32_t edx, int32_t ebx, int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    (void)ops->call_regs(va, &a);
}

void ow_trigger_fire(int32_t trigger_index, const ow_action_globals *g,
                     const ow_action_ops *ops)
{
    int32_t i;
    uint8_t *trig;
    for (i = 0; i < *g->action_count; i++) {
        if ((int32_t)rd32(g->actions + (size_t)i * 0x18) == trigger_index)
            ow_action_run(i, g, ops);
    }
    act_regs(ops, 0x41427C, trigger_index, 0, 0, 0);
    trig = g->triggers + (size_t)trigger_index * 0x14;
    if (trig[0] == 5)
        wr32(trig, 0x10, 1);
}

/* flag/counter changes rescan every trigger with an event packet */
static void act_broadcast(const ow_action_globals *g,
                          const ow_action_ops *ops, const uint8_t *event)
{
    int32_t t;
    for (t = 0; t < *g->trigger_count; t++) {
        if (ow_trigger_match(g->triggers + (size_t)t * 0x14, event))
            ow_trigger_fire(t, g, ops);
    }
}

static void act_sound_event(const ow_action_globals *g,
                            const ow_action_ops *ops, int32_t mode)
{
    act_regs(ops, 0x4AEC04, *g->sound_state, mode, 0, 0);
}

static void act_effect(int32_t id, int32_t p1, const ow_action_globals *g,
                       const ow_action_ops *ops)
{
    uint8_t *st = g->state;
    uint8_t *pr = g->player_records; /* player 0 (player_record) */
    switch (id) {
    case 0: /* set nuke flag */
        if ((int32_t)rd32(st + 0x110) < 1)
            wr32(st, 0x110, 1);
        break;
    case 1:
        ops->call0(0x427FF8); /* destroy_all_structures */
        break;
    case 2: act_sound_event(g, ops, 4); break;
    case 3: act_sound_event(g, ops, 6); break;
    case 4: act_sound_event(g, ops, 1); break;
    case 5:
        ops->call0(0x427B88); /* blow_tower */
        break;
    case 6: /* set bombs flag */
        if ((int32_t)rd32(st + 0x1AC) < 1)
            wr32(st, 0x1AC, 1);
        break;
    case 7: /* lightning on */
    case 8: /* force fields on */
        wr32(st, 0x1B0, id == 7 ? 1u : 0u);
        wr32(st, 0x3BC, 0);
        wr32(st, 0x1B4, id == 7 ? 0u : 1u);
        {
            size_t off;
            for (off = 0xEC;; off += 0xEC) {
                st[0x3F4 + off] = 0;
                if (off == 0x3B0)
                    break;
            }
        }
        wr32(st, 0x890, 0);
        break;
    case 9: act_sound_event(g, ops, p1); break; /* p1 == 2 here */
    case 10: /* take mines */
        act_regs(ops, 0x4750EC, (int32_t)(uintptr_t)(pr + 0x4EC), 6, 4, 0);
        act_regs(ops, 0x4750EC, (int32_t)(uintptr_t)(pr + 0x524), -1, 5, 0);
        wr32(pr, 0x4FA, rd32(pr + 0x4FA) & 0xFFFF0000u);
        wr32(pr, 0x532, rd32(pr + 0x532) & 0xFFFF0000u);
        break;
    case 11: /* comets on */
        wr32(st, 0x10C, 0xE10);
        break;
    case 12: /* turn off jets */
        wr32(pr, 0x9A, rd32(pr + 0x9A) & 0xFFFF0000u);
        wr32(pr, 0x9C, rd32(pr + 0x9C) & 0xFFFF0000u);
        break;
    case 13: act_sound_event(g, ops, 7); break;
    case 14: /* positional sound 0x9E */
        memcpy(g->snd_pos, g->snd_pos_a, 12);
        *g->snd_id = 0x9E;
        *g->snd_pos_slot = g->snd_pos;
        act_regs(ops, 0x4AE6B4, 0, 0, 0, 0); /* sound_play */
        *g->snd_flag_ca = 1;
        break;
    case 15: act_sound_event(g, ops, 3); break;
    case 16: act_sound_event(g, ops, 5); break;
    case 17: /* IDU pickup sounds */
        *g->snd_id = 0x68;
        act_regs(ops, 0x4AE6B4, 0, 0, 0, 0);
        *g->snd_id = 0x5C;
        *g->snd_id2 = 0x14D;
        act_regs(ops, 0x4AE940, *g->sound_state, 0, 0, 0);
        *g->snd_flag_cb = 1;
        break;
    case 18: /* positional sound 0x8C */
        memcpy(g->snd_pos, g->snd_pos_b, 12);
        *g->snd_id = 0x8C;
        *g->snd_pos_slot = g->snd_pos;
        act_regs(ops, 0x4AE6B4, 0, 0, 0, 0);
        break;
    default:
        break;
    }
}

/* "%s%ld%s" with the value at format_values[text[pct+1]] */
static void act_show_text(const char *text, const ow_action_globals *g,
                          const ow_action_ops *ops)
{
    const char *pct = ow_strrchr(text, '%');
    if (pct == NULL) {
        ops->hud_broadcast_text(text, 0x25);
        return;
    }
    {
        char out[0x200];
        char digits[16];
        int32_t value = g->format_values[(uint8_t)pct[1]];
        uint32_t mag;
        int i = 0, j;
        size_t n = 0;
        const char *s;
        for (s = text; s < pct && n < sizeof out - 1; s++)
            out[n++] = *s;
        if (value < 0) {
            if (n < sizeof out - 1)
                out[n++] = '-';
            mag = (uint32_t)(-(value + 1)) + 1;
        } else {
            mag = (uint32_t)value;
        }
        do {
            digits[i++] = (char)('0' + (int)(mag % 10));
            mag /= 10;
        } while (mag != 0);
        for (j = i - 1; j >= 0 && n < sizeof out - 1; j--)
            out[n++] = digits[j];
        for (s = pct + 2; *s && n < sizeof out - 1; s++)
            out[n++] = *s;
        out[n] = 0;
        ops->hud_broadcast_text(out, 0x25);
    }
}

static void act_end_sound(const ow_action_globals *g,
                          const ow_action_ops *ops, const char *wav,
                          int32_t ebx)
{
    act_regs(ops, 0x4B631C, *g->sound_state, (int32_t)(uintptr_t)wav,
             ebx, 0);
}

static void act_end_mission(uint8_t *rec, int32_t p0,
                            const ow_action_globals *g,
                            const ow_action_ops *ops)
{
    uint8_t *st = g->state;
    char *endbuf = (char *)(st + 0x1B8); /* 0xA039B8 */
    if (p0 == 0) {                       /* mission completed */
        st[0x78] = (uint8_t)(st[0x78] + 1);
        if ((int32_t)rd32(st + 0x2B8) != 0)
            return;
        wr32(st, 0x2B8, 1);
        if (ops->net_game_active()) {
            if (ops->net_mode() != 3)
                return;
            if (ops->net_local_player() == 1) {
                act_end_sound(g, ops, g->end_wavs[0], 0x32);
                act_end_sound(g, ops, g->end_wavs[1], 0x38);
                ops->load_string(0x6E8D, endbuf, 0x80);
                ops->hud_broadcast_text(endbuf, 0x32);
                act_regs(ops, 0x4555F0, 0, 0x32, 0, 0);
                ops->call0(0x436764);
                act_regs(ops, 0x4555F0, 0, 0x32, 0, 0);
                ops->call0(0x455C84);
            } else {
                act_end_sound(g, ops, g->end_wavs[2], 0x32);
                act_end_sound(g, ops, g->end_wavs[3], 0x36);
                ops->load_string(0x6E90, endbuf, 0x80);
                ops->hud_broadcast_text(endbuf, 0);
            }
        } else {
            ops->load_string(0x6E91, endbuf, 0x80);
            ops->hud_broadcast_text(endbuf, 0x2D0);
            act_regs(ops, 0x47AC6C, 4, 0x2D0, 0, 0);
            if ((int32_t)rd32(st + 0x2B8) != 0)
                return;
            wr32(st, 0x2B8, 1);
            return;
        }
        act_regs(ops, 0x47AC6C, 4, 0x2D0, 0, 0);
        return;
    }
    if (p0 == 1) { /* mission failed; disables itself below */
        if (ops->net_game_active()) {
            if ((int32_t)rd32(st + 0x2B8) != 0)
                return;
            wr32(st, 0x2B8, 1);
            if (ops->net_mode() != 3) {
                rec[4] = 8;
                return;
            }
            if (ops->net_local_player() == 2) {
                act_end_sound(g, ops, g->end_wavs[4], 0x32);
                act_end_sound(g, ops, g->end_wavs[5], 0x38);
                ops->load_string(0x6E8F, endbuf, 0x80);
                ops->hud_broadcast_text(endbuf, 0x32);
                act_regs(ops, 0x4555F0, 0, 0x32, 0, 0);
                ops->call0(0x436764);
                act_regs(ops, 0x4555F0, 0, 0x32, 0, 0);
                ops->call0(0x455C84);
            } else {
                act_end_sound(g, ops, g->end_wavs[6], 0x32);
                act_end_sound(g, ops, g->end_wavs[7], 0x36);
                ops->load_string(0x6E8E, endbuf, 0x80);
                ops->hud_broadcast_text(endbuf, 0);
            }
        } else {
            if ((int32_t)rd32(st + 0x2B8) != 0)
                return;
            ops->load_string(0x6E92, endbuf, 0x80);
            ops->hud_broadcast_text(endbuf, 0x2D0);
            act_regs(ops, 0x47AC6C, 5, 0x2D0, 0, 0);
            if ((int32_t)rd32(st + 0x2B8) != 0)
                return;
            wr32(st, 0x2B8, 1);
            rec[4] = 8;
            return;
        }
        act_regs(ops, 0x47AC6C, 5, 0x2D0, 0, 0);
        rec[4] = 8;
        return;
    }
    if (p0 == 2) { /* bonus reached */
        st[0x7A] = (uint8_t)(st[0x7A] + 1);
        ops->load_string(0x6E93, endbuf, 0x80);
        ops->hud_broadcast_text(endbuf, 0);
        rec[4] = 8;
    }
}

void ow_action_run(int32_t action_index, const ow_action_globals *g,
                   const ow_action_ops *ops)
{
    uint8_t *rec = g->actions + (size_t)action_index * 0x18;
    uint8_t *st = g->state;
    int32_t p0 = (int32_t)rd32(rec + 8);
    int32_t p1 = (int32_t)rd32(rec + 0xC);
    int32_t p2 = (int32_t)rd32(rec + 0x10);
    switch (rec[4]) {
    case 0: /* multi-media */
        if (p1 == 2) {
            if (p0 >= 0 && p0 <= 0x12)
                act_effect(p0, p1, g, ops);
        } else if (p1 == 1) {
            act_regs(ops, 0x487A10, p0, -1, 0, 0); /* voice_play */
        } else if (p0 < 10) {
            act_show_text(g->text_lines + (size_t)p0 * 0x81, g, ops);
        } else {
            char *buf = (char *)(st + 0x2BC); /* 0xA03ABC */
            ops->load_string((uint32_t)(29990 + p0), buf, 0xFF);
            act_show_text(buf, g, ops);
        }
        break;
    case 1: /* model: the game ignores these */
        break;
    case 2: /* unit */
        switch (p1) {
        case 0:
            if ((int32_t)(int8_t)st[4] != p0)
                act_regs(ops, 0x4143E0, p0, 0, 0, 0); /* unit_activate */
            else
                st[5] = 1;
            break;
        case 1:
            act_regs(ops, 0x414364, p0, 0, 0, 0); /* unit_kill */
            break;
        case 2:
            if (p2 == 0)
                act_regs(ops, 0x414364, p0, 0, 0, 0);
            else if (p2 == 1)
                act_regs(ops, 0x414620, p0, 0, 0, 0);
            else if (p2 == 2)
                act_regs(ops, 0x4146F4, p0, 0, 0, 0);
            break;
        case 3:
            if (p2 == 1)
                act_regs(ops, 0x414620, p0, 1, 0, 0);
            else if (p2 == 2)
                act_regs(ops, 0x4146F4, p0, 1, 0, 0);
            break;
        case 5:
            act_regs(ops, 0x474830, p2, p0, 0, 0); /* unit_give_item */
            break;
        case 6:
            act_regs(ops, 0x4146A0, p0, 0, 0, 0); /* unit_join_player */
            break;
        default:
            break;
        }
        break;
    case 3: /* flag */
    case 4: { /* counter */
        uint8_t event[0x14];
        memset(event, 0, sizeof event);
        event[0] = rec[4];
        wr32(event, 4, (uint32_t)p0);
        if (rec[4] == 3) {
            if (p1 == 2) {
                g->flag_values[p0] = 0;
                wr32(event, 8, 7);
            } else if (p1 == 3) {
                g->flag_values[p0] = 1;
                wr32(event, 8, 6);
            }
        } else {
            if (p1 == 3)
                g->counter_values[p0] = p2;
            else if (p1 == 4)
                g->counter_values[p0] += p2;
            wr32(event, 8, 8);
            wr32(event, 0xC, (uint32_t)g->counter_values[p0]);
        }
        act_broadcast(g, ops, event);
        break;
    }
    case 5: { /* switch */
        int32_t i, count = st[0xFC];
        for (i = 0; i < count; i++) {
            uint8_t *entry =
                (uint8_t *)(uintptr_t)rd32(st + 0x7C + (size_t)i * 4);
            uint16_t w;
            memcpy(&w, entry + 2, 2);
            if ((int32_t)w != p0)
                continue;
            memcpy(&w, entry + 4, 2);
            if ((int32_t)w != p1)
                continue;
            if ((int32_t)entry[6] > p2)
                entry[7] = (uint8_t)p2;
        }
        break;
    }
    case 6:
        act_end_mission(rec, p0, g, ops);
        break;
    case 7: /* start countdown: minutes:seconds to microseconds */
        wr32(st, 0x104, (uint32_t)((p0 * 60 + p1) * 1000000));
        wr32(st, 0x100, 0);
        st[0x108] = 1;
        break;
    default:
        break;
    }
}

static void tu_regs(const ow_trigupd_ops *ops, uint32_t va, int32_t eax,
                    int32_t edx, int32_t ebx, int32_t ecx, int32_t stack0)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    a.stack[0] = stack0;
    (void)ops->call_regs(va, &a);
}

static int32_t tu_call(const ow_trigupd_ops *ops, uint32_t va, int32_t eax,
                       int32_t edx, int32_t ebx, int32_t ecx,
                       int32_t stack0)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    a.stack[0] = stack0;
    return ops->call_regs(va, &a);
}

void ow_triggers_update(const ow_action_globals *g,
                        const ow_action_ops *aops,
                        const ow_trigupd_ops *ops)
{
    uint8_t *st = g->state;
    uint8_t *ob = g->objective;
    int32_t now = ops->time_now();
    int32_t dt, prev_seconds;
    uint8_t event[0x14];

    if (ob[8] != 0) {
        wr32(ob, 0, (uint32_t)now);
        return;
    }
    dt = now - (int32_t)rd32(ob + 0);
    wr32(ob, 0, (uint32_t)now);
    if (dt < 0)
        dt = 0;
    prev_seconds = (int32_t)rd32(ob + 0xC);
    {
        int32_t accum = (int32_t)rd32(ob + 4) + dt;
        wr32(ob, 4, (uint32_t)accum);
        wr32(ob, 0xC, (uint32_t)(accum / 1000000));
    }

    /* nuke (effect 0) */
    if ((int32_t)rd32(st + 0x110) > 0) {
        uint8_t *pr = g->player_records
                      + (size_t)*g->current_player * 0x48E4;
        int32_t pos32[3];
        int32_t t = (int32_t)rd32(st + 0x110);
        int i;
        for (i = 0; i < 3; i++)
            pos32[i] = (int32_t)rd32(pr + 0x24 + (size_t)i * 4) / 32;
        if ((int32_t)rd32(st + 0x114) == 0) {
            wr32(st, 0x114,
                 (uint32_t)tu_call(ops, 0x4E7020,
                                   (int32_t)(uintptr_t)pos32, 1, 0x2710,
                                   1, 0xFF));
        } else {
            int32_t level;
            if (t > 0x12C) {
                level = (0x12D - t) / 2 + 0x1C;
                if (level < -2)
                    level = -2;
            } else {
                level = t / 4 + 1;
                if (level >= 0x1C)
                    level = 0x1C;
            }
            tu_regs(ops, 0x4E723C, (int32_t)rd32(st + 0x114), level, 0,
                    0, 0);
            tu_regs(ops, 0x4E71DC, (int32_t)rd32(st + 0x114),
                    (int32_t)(uintptr_t)pos32, 0, 0, 0);
        }
        if (t > 0x78) {
            ops->player_vcall8(pr, 4);
            if (t > 0xF0)
                ops->player_vcall8(pr, 0x14);
            else
                tu_regs(ops, 0x47AC6C, 5, 0x120, 0, 0, 0);
        }
        {
            int32_t p[3];
            p[0] = (int32_t)rd32(pr + 0x24)
                   + (int32_t)((ops->rand15() & 0x3FF) << 3) - 0x1000;
            p[1] = (int32_t)rd32(pr + 0x28)
                   + (int32_t)((ops->rand15() & 0x3FF) << 3) - 0x1000;
            p[2] = (int32_t)rd32(pr + 0x2C)
                   + (int32_t)((ops->rand15() & 0xFF) << 3) - 0x200;
            if ((ops->rand15() & 3) != 0) {
                tu_regs(ops, 0x431EC8, (int32_t)(uintptr_t)p,
                        (int32_t)((ops->rand15() & 0x3F) << 5) + 0x100,
                        2, 0, 0);
                if ((ops->rand15() & 3) <= 1) {
                    if ((ops->rand15() & 7) <= 1) {
                        *g->snd_id = 0x4E;
                    } else {
                        *g->snd_id = 0x4F;
                        if ((ops->rand15() & 1) == 1) {
                            memcpy(g->snd_pos, p, 12);
                            *g->snd_pos_slot = g->snd_pos;
                        }
                    }
                    tu_regs(ops, 0x4AE6B4, 0, 0, 0, 0, 0);
                }
            } else {
                tu_regs(ops, 0x431EC8, (int32_t)(uintptr_t)p,
                        (int32_t)((ops->rand15() & 0xF) << 5) + 0x40,
                        7, 0, 0);
            }
        }
        if (t == 1 || (ops->rand15() & 7) == 1) {
            *g->snd_id = 0x54;
            tu_regs(ops, 0x4AE6B4, 0, 0, 0, 0, 0);
        }
        wr32(st, 0x110,
             (uint32_t)((int32_t)rd32(st + 0x110) + ops->frame_dt()));
    }

    /* bombs (effect 6) */
    if ((int32_t)rd32(st + 0x1AC) > 0) {
        int32_t count = ops->rand15() & 3;
        if (count >= 1) {
            int32_t i;
            wr32(st, 0x1AC,
                 (uint32_t)((int32_t)rd32(st + 0x1AC)
                            + ops->frame_dt()));
            for (i = 0; i < count; i++) {
                int32_t p[3];
                int32_t b;
                p[0] = (ops->rand15() % 0x15F) << 5;
                b = (int32_t)rd32(st + 0x1AC);
                p[1] = ((b >> 1) - 0x3C - ops->rand15() % 0x96) << 5;
                b = (int32_t)rd32(st + 0x1AC);
                p[2] = (ops->rand15() % 0x3F + ((b >> 2) + 0x8C)) << 5;
                tu_regs(ops, 0x431EC8, (int32_t)(uintptr_t)p,
                        (int32_t)((ops->rand15() & 0x1F) << 5) + 0x180,
                        2, 0, 0);
                if ((ops->rand15() & 3) == 1) {
                    *g->snd_id = 0x4E + ((ops->rand15() & 7) > 2 ? 1 : 0);
                    tu_regs(ops, 0x4AE6B4, 0, 0, 0, 0, 0);
                } else if ((ops->rand15() & 3) == 1) {
                    *g->snd_id = 0x54;
                    tu_regs(ops, 0x4AE6B4, 0, 0, 0, 0, 0);
                }
            }
            if ((int32_t)rd32(st + 0x1AC) > 0xB4)
                wr32(st, 0x1AC, 0);
        }
    }

    /* lightning (effect 7) */
    if ((int32_t)rd32(st + 0x1B0) > 0) {
        int32_t i;
        for (i = 0; i < 4; i++) {
            int32_t t = (int32_t)rd32(st + 0x3C0 + (size_t)i * 4)
                        - ops->frame_dt();
            wr32(st, 0x3C0 + (size_t)i * 4, (uint32_t)t);
            if (t < 1) {
                wr32(st, 0x3C0 + (size_t)i * 4, 0);
                st[0x4E0 + (size_t)i * 0xEC] = 0;
            } else {
                int32_t k;
                for (k = 0; k < 17; k++)
                    tu_regs(ops, 0x4AEE20, *g->sound_state,
                            (int32_t)(uintptr_t)(st + 0x4E0
                                + (size_t)i * 0xEC + 4 + (size_t)k * 0xC),
                            0, 0, 0);
            }
        }
        tu_regs(ops, 0x4385C4, (int32_t)(uintptr_t)(st + 0x4E0), 4, 0,
                0, 0);
        wr32(st, 0x3BC,
             (uint32_t)((int32_t)rd32(st + 0x3BC) - ops->frame_dt()));
        if ((int32_t)rd32(st + 0x3BC) <= 0) {
            int32_t slot = (int32_t)rd32(st + 0x890);
            uint8_t *slotdata = st + 0x3D0 + (size_t)slot * 0x44;
            int32_t c, r5, r3, second, flip, j;
            int32_t srcp[3];
            wr32(st, 0x3BC,
                 (uint32_t)(g->counter_values[0] * 8
                            + (ops->rand15() & 0xF)));
            wr32(st, 0x3C0 + (size_t)slot * 4, 0x78);
            c = ops->rand15() & 1;
            r5 = ops->rand15() % 5;
            r3 = ops->rand15() & 3;
            if (r3 == 0) {
                second = r5 + 1;
                if (second > 4)
                    second = 0;
                flip = c;
            } else if (r3 == 1) {
                second = r5 - 1;
                if (second < 0)
                    second = 4;
                flip = c;
            } else {
                second = r5;
                flip = c == 0 ? 1 : 0;
            }
            for (j = 0; j < 3; j++) {
                srcp[j] = g->points_a[6 * r5 + 3 * c + j] << 5;
                wr32(slotdata, (size_t)j * 4,
                     (uint32_t)(g->points_a[6 * second + 3 * flip + j]
                                << 5));
            }
            tu_regs(ops, 0x43852C, (int32_t)(uintptr_t)slotdata,
                    (int32_t)(uintptr_t)srcp,
                    (int32_t)(uintptr_t)(st + 0x4E0
                                         + (size_t)slot * 0xEC),
                    0x200, 1);
            slot++;
            wr32(st, 0x890, (uint32_t)(slot >= 4 ? 0 : slot));
        }
    }

    /* force fields (effect 8) */
    if ((int32_t)rd32(st + 0x1B4) > 0) {
        int32_t i, any = 0, picked = -1, picked_h = 0, pz;
        uint8_t *pr;
        for (i = 0; i < 4; i++) {
            int32_t t = (int32_t)rd32(st + 0x3C0 + (size_t)i * 4)
                        - ops->frame_dt();
            wr32(st, 0x3C0 + (size_t)i * 4, (uint32_t)t);
            if (t < 1) {
                wr32(st, 0x3C0 + (size_t)i * 4, 0);
                st[0x4E0 + (size_t)i * 0xEC] = 0;
            }
            if (st[0x4E0 + (size_t)i * 0xEC] != 0)
                any = 1;
        }
        tu_regs(ops, 0x4385C4, (int32_t)(uintptr_t)(st + 0x4E0), 4, 0,
                0, 0);
        pr = g->player_records + (size_t)*g->current_player * 0x48E4;
        pz = (int32_t)rd32(pr + 0x2C) / 32;
        for (i = 0; i < 6 && picked < 0; i++) {
            if (g->heights[i] - pz < 0x64 && g->counter_values[i] < 2) {
                picked = i;
                picked_h = g->heights[i];
            }
        }
        *g->snd_id = 0x99;
        if (any) {
            int32_t pos3[3];
            *g->snd_id2 = 1;
            pos3[0] = g->snd_pos_xy[0];
            pos3[1] = g->snd_pos_xy[1];
            pos3[2] = picked_h << 5;
            memcpy(g->snd_pos, pos3, 12);
            *g->snd_pos_slot = g->snd_pos;
            tu_regs(ops, 0x4AE6B4, 0, 0, 0, 0, 0);
        } else {
            tu_regs(ops, 0x4AE940, *g->sound_state, 0, 0, 0, 0);
        }
        wr32(st, 0x3BC,
             (uint32_t)((int32_t)rd32(st + 0x3BC) - ops->frame_dt()));
        if ((int32_t)rd32(st + 0x3BC) <= 0) {
            if (picked < 0) {
                wr32(st, 0x3BC, 0xC8);
            } else {
                int32_t slot = (int32_t)rd32(st + 0x890);
                uint8_t *slotdata = st + 0x3D0 + (size_t)slot * 0x44;
                int32_t q, a2, local3[3];
                wr32(st, 0x3BC,
                     (uint32_t)((ops->rand15() & 0xF) + 8));
                wr32(st, 0x3C0 + (size_t)slot * 4, 0x78);
                q = ops->rand15() % 5;
                a2 = q + ((ops->rand15() & 1) ? 2 : 3);
                if (a2 > 4)
                    a2 -= 5;
                local3[0] = g->points_b[q * 2] << 5;
                local3[1] = g->points_b[q * 2 + 1] << 5;
                local3[2] = picked_h << 5;
                wr32(slotdata, 0, (uint32_t)(g->points_b[a2 * 2] << 5));
                wr32(slotdata, 4,
                     (uint32_t)(g->points_b[a2 * 2 + 1] << 5));
                wr32(slotdata, 8, (uint32_t)(picked_h << 5));
                tu_regs(ops, 0x43852C, (int32_t)(uintptr_t)slotdata,
                        (int32_t)(uintptr_t)local3,
                        (int32_t)(uintptr_t)(st + 0x4E0
                                             + (size_t)slot * 0xEC),
                        0x40, 1);
                slot++;
                wr32(st, 0x890, (uint32_t)(slot >= 4 ? 0 : slot));
            }
        }
    }

    /* comets (effect 11) */
    if ((int32_t)rd32(st + 0x10C) > 0) {
        int32_t v = (int32_t)rd32(st + 0x10C) - ops->frame_dt();
        if (v < 1)
            v = 1;
        wr32(st, 0x10C, (uint32_t)v);
        if ((ops->rand15() & 0xF) == 0)
            ops->call0(0x486F60);
    }

    /* mission countdown */
    if (st[0x108] != 0) {
        int32_t elapsed = (int32_t)rd32(st + 0x100) + dt;
        int32_t limit = (int32_t)rd32(st + 0x104);
        wr32(st, 0x100, (uint32_t)elapsed);
        if ((uint32_t)elapsed > (uint32_t)limit) {
            tu_regs(ops, 0x437420, 0, 0, 0, 0, 0);
            st[0x108] = 0;
            memset(event, 0, sizeof event);
            event[0] = 5;
            wr32(event, 0xC, 1);
            act_broadcast(g, aops, event);
        } else {
            int32_t rem = (int32_t)((uint32_t)(limit - elapsed)
                                    / 1000000u);
            tu_regs(ops, 0x437420, rem / 60, rem % 60, 0, 0, 0);
        }
    }

    /* per-second time triggers */
    if (prev_seconds < (int32_t)rd32(ob + 0xC)) {
        int32_t secs = (int32_t)rd32(ob + 0xC);
        memset(event, 0, sizeof event);
        event[0] = 5;
        wr32(event, 4, (uint32_t)(secs / 60));
        wr32(event, 8, (uint32_t)(secs % 60));
        act_broadcast(g, aops, event);
    }
}

/* Unit order/flag helpers over the live unit array. */

uint8_t *ow_unit_get(int32_t index, const ow_action_globals *g)
{
    return g->live_units + (size_t)index * 0xE8;
}

uint8_t *ow_live_unit_at(int32_t index, const ow_action_globals *g)
{
    if (index >= *g->live_table_count)
        return NULL;
    return g->live_table[index];
}

/* player_record (0x47271C): imul eax,0x48E4 then add
 * the base, both wrapping at 32 bits like the game. */
uint8_t *ow_player_record(int32_t index, uint8_t *records)
{
    return records + (size_t)(uint32_t)(index * 0x48E4);
}

/* set_startup_callback (0x4CCAF8): one store, EAX
 * back out unchanged. */
void *ow_set_startup_callback(void *cb, void **slot)
{
    *slot = cb;
    return cb;
}

/* local_player (0x435AF0): the current-player
 * dword at 0x527C44. */
int32_t ow_local_player(const int32_t *current)
{
    return *current;
}

/* The stat adders at 0x436764..0x4367AC. */
void ow_stat_add_436764(int32_t index, int32_t value,
                        int32_t *table)
{
    if (index >= 0 && index < 8)
        table[index] += value;
}

void ow_stat_add_436778(int32_t index, int32_t value,
                        int32_t *table)
{
    if (index >= 0 && index < 8)
        table[index] += value;
}

void ow_stat_add_43678c(int32_t a, int32_t b, int32_t value,
                        int32_t *table)
{
    if (a >= 0 && a < 8 && b >= 0 && b < 8)
        table[a * 8 + b] += value;
}

void ow_stat_add_4367ac(int32_t a, int32_t b, int32_t value,
                        int32_t *table)
{
    if (a >= 0 && a < 8 && b >= 0 && b < 8)
        table[a * 8 + b] += value;
}

/* last live unit whose .mis index byte matches, or NULL */
static uint8_t *find_mis_unit(int32_t mis_index,
                              const ow_action_globals *g)
{
    uint8_t *found = NULL;
    int32_t i;
    for (i = 0; i < *g->live_unit_count; i++) {
        uint8_t *unit = g->live_units + (size_t)i * 0xE8;
        if ((int32_t)(int8_t)unit[0x20] == mis_index)
            found = unit;
    }
    return found;
}

static int32_t squad_first(const uint8_t *unit)
{
    int16_t w;
    memcpy(&w, unit + 0x3C, 2);
    return w;
}

static int32_t squad_end(const uint8_t *unit)
{
    return squad_first(unit) + (int32_t)(int8_t)unit[0x39];
}

void ow_orders_on_trigger(int32_t trigger_index,
                          const ow_action_globals *g)
{
    int32_t ui;
    for (ui = 0; ui < *g->live_unit_count; ui++) {
        uint8_t *unit = g->live_units + (size_t)ui * 0xE8;
        int32_t count = (int32_t)(int8_t)unit[0xA6];
        int32_t oi;
        if (count < 2)
            continue;
        for (oi = count - 1; oi >= 0; oi--) {
            int32_t cur;
            if ((int32_t)rd32(unit + 0xA8 + (size_t)oi * 0x10)
                != trigger_index)
                continue;
            cur = (int32_t)(int8_t)unit[0xA7];
            if (cur != oi) {
                int32_t m;
                wr32(unit, 0x98, 0);
                wr32(unit, 0xA0, 0);
                unit[0xA7] = (uint8_t)oi;
                for (m = squad_first(unit); m < squad_end(unit); m++) {
                    uint8_t *live = ow_live_unit_at(m, g);
                    live[0x46] = 0;
                    live = ow_live_unit_at(m, g);
                    live[0x169] = 1;
                }
            }
            break; /* first match from the end ends this unit */
        }
    }
}

static void unit_set_squad_byte(int32_t mis_index, int32_t value,
                                size_t field, const ow_action_globals *g)
{
    uint8_t *unit = find_mis_unit(mis_index, g);
    int32_t m;
    if (unit == NULL)
        return;
    for (m = squad_first(unit); m < squad_end(unit); m++) {
        uint8_t *live = ow_live_unit_at(m, g);
        live[field] = (uint8_t)value;
    }
}

void ow_unit_set_invulnerable(int32_t mis_index, int32_t value,
                              const ow_action_globals *g)
{
    unit_set_squad_byte(mis_index, value, 0x44, g);
}

void ow_unit_set_unarmed(int32_t mis_index, int32_t value,
                         const ow_action_globals *g)
{
    unit_set_squad_byte(mis_index, value, 0x45, g);
}

void ow_unit_set_wounded(int32_t mis_index, const ow_action_globals *g)
{
    uint8_t *unit = find_mis_unit(mis_index, g);
    int32_t m;
    if (unit == NULL)
        return;
    for (m = squad_first(unit); m < squad_end(unit); m++) {
        uint8_t *live = ow_live_unit_at(m, g);
        int16_t w;
        int32_t third;
        memcpy(&w, live + 0x20, 2);
        third = w / 3;
        live = ow_live_unit_at(m, g);
        w = (int16_t)third;
        memcpy(live + 0x20, &w, 2);
        memcpy(live + 0x22, &w, 2);
    }
}

void ow_unit_join_player(int32_t mis_index, const ow_action_globals *g)
{
    int32_t i;
    *g->join_flag = 4;
    for (i = 0; i < *g->live_unit_count; i++) {
        uint8_t *unit = g->live_units + (size_t)i * 0xE8;
        if ((int32_t)(int8_t)unit[0x20] == mis_index)
            unit[0xA5] = 1;
    }
}

static void un_regs(const ow_unit_ops *ops, uint32_t va, int32_t eax,
                    int32_t edx, int32_t ebx, int32_t ecx, int32_t stack0)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    a.stack[0] = stack0;
    (void)ops->call_regs(va, &a);
}

void ow_unit_release_link(int32_t index, const ow_action_globals *g)
{
    uint8_t *live = g->live_table[index];
    uint32_t link;
    memcpy(&link, live + 4, 4);
    if (link != 0)
        wr32((uint8_t *)(uintptr_t)link, 0xC, 0);
    wr32(live, 4, 0);
    live[8] = 0;
    live[0x10] = 0;
}

void ow_unit_spawn_pos(int32_t parent_index, int32_t member_off,
                       int32_t out[3], const uint8_t *live_units,
                       const ow_create_ops *ops)
{
    const uint8_t *parent = live_units
                            + (size_t)parent_index * 0xE8;
    int32_t model = (int32_t)rd32(parent + 0x34);
    int32_t dist = 0x3C0;
    if (model == 0x424 || model == 0x410)
        dist = 0x640;
    if (model == 0x1394 || model == 0x13A4 || model == 0x4B0
        || model == 0x514)
        dist = 0x1900;
    {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(int8_t)parent[0x3E];
        a.edx = member_off;
        a.ebx = dist;
        a.ecx = (int32_t)(uintptr_t)out;
        a.stack[0] = (int32_t)(uintptr_t)(parent + 0x68);
        (void)ops->call_regs(0x4335E4, &a);
    }
    out[0] += (int32_t)rd32(parent + 0x48);
    out[1] += (int32_t)rd32(parent + 0x4C);
    out[2] += (int32_t)rd32(parent + 0x50);
}

void ow_unit_activate(int32_t mis_index, const ow_action_globals *g,
                      const ow_unit_ops *ops)
{
    uint8_t *unit = find_mis_unit(mis_index, g);
    int32_t first, end, m;
    if (unit == NULL)
        return;
    unit[0x40] = 1;
    unit[0x3B] = unit[0x39];
    if (unit[0x3F] != 0) {
        uint8_t *parent = g->live_units
                          + (size_t)(int32_t)(int8_t)unit[0x30] * 0xE8;
        int32_t c;
        for (c = 0; c < (int32_t)(int8_t)parent[0x39]; c++) {
            int32_t member = squad_first(parent) + c;
            int32_t s;
            ow_unit_release_link(member, g);
            for (s = 0; s < 0x30; s++) {
                if ((int32_t)(int8_t)g->slot_owners[s] == member)
                    g->slot_owners[s] = 0xFF;
            }
        }
        parent[0x3F] = 0;
        {
            uint16_t w = 0x5A;
            memcpy(parent + 0x42, &w, 2);
        }
    }
    wr32(unit, 0xA0, 0);
    unit[0xA7] = 0;
    first = squad_first(unit);
    end = squad_end(unit);
    for (m = first; m < end; m++) {
        uint8_t *live = ow_live_unit_at(m, g);
        live[0x46] = 0;
        live = ow_live_unit_at(m, g);
        live[0x169] = 1;
    }
    wr32(unit, 0x98, 0);
    unit[0xDA] = 0;
    {
        uint16_t w = 0;
        memcpy(unit + 0xE0, &w, 2);
    }
    wr32(unit, 0xE4, 0);
    unit[0x3B] = unit[0x39];
    wr32(unit, 0x48, rd32(unit + 0x24));
    wr32(unit, 0x4C, rd32(unit + 0x28));
    wr32(unit, 0x50, rd32(unit + 0x2C));
    for (m = first; m < end; m++) {
        uint8_t *live = ow_live_unit_at(m, g);
        int32_t out3[3];
        uint32_t link;
        out3[0] = out3[1] = out3[2] = 0;
        un_regs(ops, 0x452244, m, (int32_t)rd32(unit + 0x34), 0, 0, 0);
        ops->vcall_activate(live);
        {
            struct ow_create_ops cops;
            cops.call_regs = ops->call_regs;
            cops.rand15 = NULL;
            cops.vcall14 = NULL;
            ow_unit_spawn_pos((int32_t)(int8_t)unit[0x30],
                              m - first, out3, g->live_units, &cops);
        }
        wr32(live, 0x24, (uint32_t)out3[0]);
        wr32(live, 0x28, (uint32_t)out3[1]);
        wr32(live, 0x2C, (uint32_t)out3[2]);
        memcpy(&link, live + 4, 4);
        if (link != 0) {
            wr32((uint8_t *)(uintptr_t)link, 0x10, 1);
            wr32((uint8_t *)(uintptr_t)link, 0xC, 1);
        }
        un_regs(ops, 0x431EC8, (int32_t)(uintptr_t)out3, 0x420, 0x15,
                0, 0);
        *g->snd_id = 0x61;
        memcpy(g->snd_pos, out3, 12);
        *g->snd_pos_slot = g->snd_pos;
        un_regs(ops, 0x4AE6B4, 0, 0, 0, 0, 0);
    }
}

void ow_unit_kill(int32_t mis_index, const ow_action_globals *g,
                  const ow_unit_ops *ops)
{
    uint8_t *unit = find_mis_unit(mis_index, g);
    int32_t m;
    if (unit == NULL)
        return;
    for (m = squad_first(unit); m < squad_end(unit); m++) {
        uint8_t *live = ow_live_unit_at(m, g);
        int16_t w;
        memcpy(&w, live + 0x20, 2);
        if (w > 0)
            ops->vcall_kill(live, m, unit);
    }
}

void ow_unit_give_item(int32_t item, const ow_action_globals *g,
                       const ow_unit_ops *ops)
{
    int32_t i;
    for (i = 0; i < 8; i++) {
        uint8_t *rec = g->player_records + (size_t)i * 0x48E4;
        if (rec[0x10] != 0)
            (void)ow_player_give_item(rec, item, g, ops);
    }
}

static int16_t rec_word(const uint8_t *rec, size_t off)
{
    int16_t w;
    memcpy(&w, rec + off, 2);
    return w;
}

static void rec_set_word(uint8_t *rec, size_t off, int16_t w)
{
    memcpy(rec + off, &w, 2);
}

/* the positional pickup sound at rec+0x298 */
static void give_play_at(const uint8_t *rec, int32_t snd,
                         const ow_action_globals *g,
                         const ow_unit_ops *ops)
{
    *g->snd_id = snd;
    memcpy(g->snd_pos, rec + 0x298, 12);
    *g->snd_pos_slot = g->snd_pos;
    un_regs(ops, 0x4AE6B4, 0, 0, 0, 0, 0);
}

int32_t ow_player_give_item(uint8_t *rec, int32_t item,
                            const ow_action_globals *g,
                            const ow_unit_ops *ops)
{
    int32_t local = rd32(rec) == 0;
    uint32_t ax = (uint16_t)item;
    int32_t which;

    if (ax < 0xA28) {
        if (ax == 0x9C4)
            which = 2;
        else if (ax == 0x9CE)
            which = 3;
        else if (ax == 0x9D8)
            which = 4;
        else if (ax == 0x9E2 || ax == 0x9EC || ax == 0x9F6)
            which = 5;
        else
            return 0;
        {
            ow_cb_args a;
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)rec;
            a.edx = (int32_t)(int16_t)item;
            if ((ops->call_regs(0x4739F8, &a) & 0xFF) == 0)
                return 0;
        }
        un_regs(ops, 0x4740E4, (int32_t)(uintptr_t)rec,
                (int32_t)(uintptr_t)g->item_bufs[which], 0,
                (int32_t)(uintptr_t)rec, 0);
        if (local)
            give_play_at(rec, 0x63, g, ops);
        return 1;
    }
    if (ax == 0xA28) { /* health */
        int32_t mx = rec_word(rec, 0x22);
        int32_t cur = rec_word(rec, 0x20);
        int32_t nv;
        if (mx <= cur)
            return 0;
        nv = cur + mx / 2;
        if (mx < nv)
            nv = mx;
        rec_set_word(rec, 0x20, (int16_t)nv);
        un_regs(ops, 0x441754, (int32_t)(uintptr_t)(rec + 0x56C), 1,
                rec_word(rec, 0x20), -1, 0);
        un_regs(ops, 0x441754, (int32_t)(uintptr_t)(rec + 0x56C), 9,
                rec_word(rec, 0x4604), -1, 0);
        un_regs(ops, 0x4740E4, (int32_t)(uintptr_t)rec,
                (int32_t)(uintptr_t)g->item_bufs[0], 0,
                (int32_t)(0xFFFF00FFu | ((uint32_t)local << 8)), 0);
        if (local) {
            *g->snd_id2 = (int32_t)(int8_t)rec[0x44];
            give_play_at(rec,
                         (int32_t)(int8_t)rec[0x46] == 0 ? 0x65 : 0x5E,
                         g, ops);
            *g->snd_id2 = (int32_t)(int8_t)rec[0x44];
            give_play_at(rec, 0x63, g, ops);
        }
        return 1;
    }
    if (ax == 0xA32) { /* armor */
        int32_t mx = rec_word(rec, 0x4606);
        int32_t cur = rec_word(rec, 0x4604);
        int32_t nv;
        if (mx <= cur)
            return 0;
        if (cur < 0) {
            rec_set_word(rec, 0x4604, 0);
            cur = 0;
        }
        nv = cur + mx / 2;
        if (mx < nv)
            nv = mx;
        rec_set_word(rec, 0x4604, (int16_t)nv);
        un_regs(ops, 0x441754, (int32_t)(uintptr_t)(rec + 0x56C), 1,
                rec_word(rec, 0x20), -1, 0);
        un_regs(ops, 0x441754, (int32_t)(uintptr_t)(rec + 0x56C), 9,
                rec_word(rec, 0x4604), -1, 0);
        un_regs(ops, 0x4740E4, (int32_t)(uintptr_t)rec,
                (int32_t)(uintptr_t)g->item_bufs[1], 0,
                (int32_t)(0xFFFFFF00u | (uint32_t)local), 0);
        if (local)
            give_play_at(rec, 0x60, g, ops);
        return 1;
    }
    if (ax == 0xA46) {
        wr32(rec, 0x4620, 0x1C20);
        un_regs(ops, 0x4740E4, (int32_t)(uintptr_t)rec,
                (int32_t)(uintptr_t)g->item_bufs[6], 0,
                (int32_t)(uintptr_t)rec, 0);
        if (local)
            give_play_at(rec, 0x68, g, ops);
        return 1;
    }
    if (ax == 0xA50) {
        wr32(rec, 0x4624, 0x2A30);
        un_regs(ops, 0x4740E4, (int32_t)(uintptr_t)rec,
                (int32_t)(uintptr_t)g->item_bufs[7], 0,
                (int32_t)(uintptr_t)rec, 0);
        if (local)
            give_play_at(rec, 0x68, g, ops);
        return 1;
    }
    return 0;
}

/* units_load (0x48C6A8). */

static int32_t ul_regs(const ow_units_load_ops *ops, uint32_t va,
                       int32_t eax, int32_t edx, int32_t ebx, int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return ops->call_regs(va, &a);
}

/* replace the extension (or append at the NUL) with .tpc/.dpc */
static void ul_set_ext(char *name, const char *src, int tpc)
{
    char *dot;
    strcpy(name, src);
    dot = (char *)ow_strrchr(name, '.');
    if (dot == NULL)
        dot = name + strlen(name);
    dot[0] = '.';
    dot[1] = tpc ? 't' : 'd';
    dot[2] = 'p';
    dot[3] = 'c';
    dot[4] = 0;
}

static void ul_prefix(char *out, const char *prefix, const char *name)
{
    strcpy(out, prefix);
    strcat(out, name);
}

void ow_units_load(int32_t flag, const char *name_arg,
                   const ow_units_load_globals *g,
                   const ow_units_load_ops *ops)
{
    uint8_t *world = g->world;
    uint8_t *cur_a = g->arch_a;
    uint8_t *cur_b = g->arch_b;
    const char *src_name = flag ? name_arg : (const char *)world;
    char name_tpc[0x120], name_dpc[0x120];
    char path_tpc[0x160], path_dpc[0x160];
    int32_t counter = 1;
    int32_t i, count;
    int32_t tpc_ret, size;
    const char *prefix = flag ? "" : "STRUCTS\\";

    *g->current_data = g->arch_a; /* 0x4DD420 */

    /* environment model */
    ul_set_ext(name_tpc, src_name, 1);
    ul_set_ext(name_dpc, src_name, 0);
    ul_prefix(path_dpc, prefix, name_dpc);
    ul_prefix(path_tpc, prefix, name_tpc);
    ops->file_probe(path_tpc);
    size = ops->file_read_into(cur_b, path_tpc);
    tpc_ret = ops->tpc_load(cur_b, 0);
    ops->file_probe(path_dpc);
    {
        static const int32_t setup[6] = {
            0, 0, 0x3F800000, 0x3F800000, 0x46, 0x23
        };
        int32_t dpc_size = ops->file_read_into(cur_a, path_dpc);
        int32_t table = ul_regs(ops, 0x47ADC0, dpc_size, 0x1000, 0, 0);
        /* 0x48C864..0x48C889: EDX survives the table lookup.
         * The next setup call pops six words (ret 0x18 at 0x4E1494). */
        ul_regs(ops, 0x4F31E8, table, 0x1000, 0, 0);
        (void)ops->call_eax_stack6(0x4E1444, 0, setup);
        ul_regs(ops, 0x4E13A0, 0, 0, 0, 0);
        ul_regs(ops, 0x4209A0, tpc_ret, 0, 0, 0);
        cur_a += dpc_size;
    }
    cur_b += size;
    *g->current_data = cur_a;

    /* model files */
    count = (int32_t)rd32(world + 0x13C);
    for (i = 0; i < count; i++) {
        const char *entry = (const char *)(world + 0x144
                                           + (size_t)i * 0x12C);
        int32_t append = counter++;
        int32_t dpc_size;
        ul_set_ext(name_tpc, entry, 1);
        ul_set_ext(name_dpc, entry, 0);
        ul_prefix(path_dpc, "STRUCTS\\", name_dpc);
        ul_prefix(path_tpc, "STRUCTS\\", name_tpc);
        ops->file_probe(path_tpc);
        size = ops->file_read_into(cur_b, path_tpc);
        tpc_ret = ops->tpc_load(cur_b, append);
        ops->file_probe(path_dpc);
        dpc_size = ops->file_read_into(cur_a, path_dpc);
        ul_regs(ops, 0x422170, (int32_t)(uintptr_t)cur_a, tpc_ret, 0,
                dpc_size);
        cur_a += dpc_size;
        cur_b += size;
        *g->current_data = cur_a;
    }

    /* units.ff on the scratch archive */
    ul_regs(ops, 0x4CD2DC, (int32_t)(uintptr_t)g->ff_scratch,
            (int32_t)(uintptr_t)"units.ff", 1, 0);
    ul_regs(ops, 0x4CD344, (int32_t)(uintptr_t)g->ff_scratch,
            (int32_t)(uintptr_t)"units.ff", 1, 0);
    ul_regs(ops, 0x4CE044, (int32_t)(uintptr_t)g->ff_scratch, 0, 0, 0);

    /* unit files */
    count = (int32_t)rd32(world + 0x140);
    for (i = 0; i < count; i++) {
        const char *entry = (const char *)(world + 0xAA4
                                           + (size_t)i * 0x12C);
        int32_t append = counter++;
        int32_t dpc_size;
        ul_set_ext(name_tpc, entry, 1);
        ul_set_ext(name_dpc, entry, 0);
        ul_prefix(path_dpc, "UNITS\\", name_dpc);
        ul_prefix(path_tpc, "UNITS\\", name_tpc);
        ops->file_probe(path_tpc);
        size = ops->file_read_into(cur_b, path_tpc);
        tpc_ret = ops->tpc_load(cur_b, append);
        ops->file_probe(path_dpc);
        dpc_size = ops->file_read_into(cur_a, path_dpc);
        ul_regs(ops, 0x422170, (int32_t)(uintptr_t)cur_a, tpc_ret, 0,
                dpc_size);
        cur_a += dpc_size;
        cur_b += size;
        *g->current_data = cur_a;
    }

    /* register the four name fields, then close */
    ul_regs(ops, 0x4CE044, 0, (int32_t)(uintptr_t)g->empty_str, 0, 0);
    ul_regs(ops, 0x4CD534, (int32_t)(uintptr_t)g->ff_scratch, 0, 0, 0);
    for (i = 0; i < 4; i++) {
        const char *field = (const char *)(world + 0x3BD8
                                           + (size_t)i * 0x12C);
        if (ow_strcmp(field, g->empty_str) != 0) {
            char local[0x160];
            static const size_t ecx_off[4] = {0x4088, 0x4090, 0x4098,
                                              0x40A0};
            static const size_t stk_off[4] = {0x408C, 0x4094, 0x409C,
                                              0x40A4};
            ow_cb_args a;
            ul_prefix(local, "MISN\\", field);
            memset(&a, 0, sizeof a);
            a.eax = g->tail_obj;
            a.edx = (int32_t)(uintptr_t)local;
            a.ebx = i + 1;
            a.ecx = (int32_t)rd32(world + ecx_off[i]);
            a.stack[0] = (int32_t)rd32(world + stk_off[i]);
            (void)ops->call_regs(0x450E78, &a);
            memset(&a, 0, sizeof a);
            a.eax = g->tail_obj;
            a.edx = (int32_t)rd32(world + 0x40A8);
            a.ebx = (int32_t)rd32(world + 0x40AC);
            a.ecx = (int32_t)rd32(world + 0x40B0);
            a.stack[0] = (int32_t)rd32(world + 0x40B4);
            (void)ops->call_regs(0x450DB8, &a);
        } else {
            ul_regs(ops, 0x450E28, g->tail_obj, i + 1, 0, 0);
        }
    }
    ops->call0(0x4D4024); /* textures_fit_memory */
    ul_regs(ops, 0x4CD338, (int32_t)(uintptr_t)g->ff_scratch, 0, 0, 0);
}

/* pickup_create (0x46DDA8), countdown_display (0x437420),
 * mission_reset_state (0x482B54). */

void ow_pickup_create(int32_t item, const int32_t *pos_scaled,
                      int32_t visible_range, int32_t collision_range,
                      const ow_pickup_globals *g)
{
    int32_t count = (int32_t)(int16_t)*g->count_word;
    uint8_t *rec;
    uint32_t ax;
    int32_t cat;
    if (count >= 0x40)
        return;
    rec = g->records + (size_t)count * 148;
    wr32(rec, 0, (uint32_t)pos_scaled[0]);
    wr32(rec, 4, (uint32_t)pos_scaled[1]);
    wr32(rec, 8, (uint32_t)pos_scaled[2]);
    wr32(rec, 0x14, (uint32_t)item);
    if (visible_range < 0) {
        wr32(rec, 0xC, (uint32_t)(-visible_range) << 5);
        rec[0x91] = 1;
    } else {
        wr32(rec, 0xC, (uint32_t)visible_range << 5);
        rec[0x91] = 0;
    }
    wr32(rec, 0x10,
         (uint32_t)(collision_range < 0 ? -collision_range
                                        : collision_range)
             << 5);
    ax = (uint16_t)item;
    if (ax == 0x9C4)
        cat = 0;
    else if (ax == 0x9CE)
        cat = 1;
    else if (ax == 0x9D8)
        cat = 2;
    else if (ax == 0x9E2)
        cat = 3;
    else if (ax == 0xA28)
        cat = 4;
    else if (ax == 0xA32)
        cat = 5;
    else
        cat = 6;
    rec[0x92] = (uint8_t)*g->count_word;
    wr32(rec, 0x8C,
         (uint32_t)(uintptr_t)(g->cat_table + (size_t)cat * 8));
    rec[0x90] = 1;
    *g->count_word = (int32_t)(uint16_t)(*g->count_word + 1);
}

void ow_countdown_display(int32_t minutes, int32_t seconds,
                          int32_t *values)
{
    values[0] = minutes;
    values[1] = seconds;
    values[2] = 1;
}

void ow_mission_reset_state(const ow_entities_globals *g,
                            uint8_t *state, uint8_t *misc_a026,
                            const ow_reset_ops *ops)
{
    uint8_t *st = state;
    int32_t i;
    misc_a026[0x11] = 0; /* 0xA026A1 */
    *g->player_count = 0;
    {
        uint16_t w = 0xFFFF;
        memcpy(g->unit_count_word, &w, 2);
    }
    for (i = 1; i < 0x18; i++)
        misc_a026[0x29 + i] = 0; /* 0xA026BA.. */
    st[0x79] = 0;
    st[0xFC] = 0;
    st[5] = 0;
    *g->player_start_flag = 0;
    *g->side_counts[0] = 0;
    *g->side_counts[1] = 0;
    *g->side_counts[2] = 0;
    st[0x78] = 0;
    misc_a026[0x58] = 0; /* 0xA026E8 */
    *g->kind6_count = 0;
    *g->side_byte_a03804 = 0xFF;
    if ((int32_t)rd32(st + 0x114) != 0) {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)rd32(st + 0x114);
        (void)ops->call_regs(0x4E71CC, &a);
        wr32(st, 0x114, 0);
    }
    wr32(st, 0x1AC, 0);
    wr32(st, 0x1B0, 0);
    wr32(st, 0x1B4, 0);
    wr32(st, 0x10C, 0);
    wr32(st, 0x2B8, 0);
    wr32(st, 0x110, 0);
    for (i = 0; i < 50; i++) {
        uint8_t *trig = g->triggers + (size_t)i * 0x14;
        wr32(trig, 4, 0);
        wr32(trig, 8, 0);
        wr32(trig, 0xC, 0);
        wr32(trig, 0x10, 0);
    }
}

/* unit_create (0x412CC0). The class table and weapon pairs
 * were extracted by emulating the two compare chains. */

static int32_t uc_call(const ow_create_ops *ops, uint32_t va,
                       int32_t eax, int32_t edx, int32_t ebx,
                       int32_t ecx, int32_t s0)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    a.stack[0] = s0;
    return ops->call_regs(va, &a);
}

static int32_t uc_class_of(int32_t type)
{
    switch (type) {
    case 0x3E8: return 0;
    case 0x3FC: return 1;
    case 0x406: return 2;
    case 0x42E: return 3;
    case 0x488: return 4;
    case 0x424: return 5;
    case 0x492: return 6;
    case 0x438: return 7;
    case 0x4A6: return 8;
    case 0x4CE: return 9;
    case 0x44C: return 10;
    case 0x4BA: return 11;
    case 0x410: return 12;
    case 0x47E: return 13;
    case 0x442: return 14;
    case 0x456: return 15;
    case 0x1394: return 16;
    case 0x13A4: return 17;
    case 0x4B0: return 18;
    case 0x4D8: return 19;
    case 0x64: return 20;
    case 0x96: return 21;
    case 0xC8: return 22;
    case 0xFA: return 23;
    case 0x12C: return 24;
    case 0x15E: return 25;
    case 0x190: return 26;
    case 0x1C2: return 27;
    case 0x4EC: return 28;
    case 0x13C4: return 29;
    case 0x13B0: return 30;
    case 0x13BA: return 31;
    case 0x4E2: return 32;
    case 0x474: return 33;
    case 0x4F6: return 34;
    case 0x514: return 35;
    default: return -1;
    }
}

static void uc_s608(const ow_create_ops *ops, int32_t who,
                    const uint8_t *esi_live, const uint8_t *ecx_live,
                    int32_t ebx, int32_t edx)
{
    (void)uc_call(ops, 0x453608,
                  (int32_t)(uintptr_t)(who ? ecx_live : esi_live),
                  edx, ebx, 0, 0);
}

static void uc_f2e0(const ow_create_ops *ops,
                    const uint8_t *ecx_live, int32_t ebx, int32_t edx)
{
    (void)uc_call(ops, 0x49F2E0,
                  (int32_t)(uintptr_t)ecx_live, edx, ebx, 0, 0);
}

static void uc_weapons(int32_t key, const uint8_t *esi_live,
                       const uint8_t *ecx_live, int32_t ammo,
                       const ow_create_ops *ops)
{
    /* who: 0 = member (esi), 1 = ecx unit */
    static const struct {
        uint16_t type;
        int8_t b1, d1, w1, b2, d2, w2;
    } pairs[] = {
        {0x3E8, -1, 0, 0, -1, 1, 0}, {0x474, -1, 0, 0, -1, 1, 0},
        {0x4A6, -1, 0, 0, -1, 1, 0}, {0x13B0, -1, 0, 0, -1, 1, 0},
        {0x3FC, -1, 1, 0, 20, 0, 0}, {0x406, 27, 0, 0, -1, 1, 0},
        {0x424, 21, 0, 0, -1, 1, 0}, {0x438, 21, 0, 0, -1, 1, 0},
        {0x42E, 21, 1, 0, 31, 0, 0}, {0x456, 22, 0, 0, -1, 1, 0},
        {0x4D8, 22, 0, 0, -1, 1, 0}, {0x4E2, 22, 0, 0, -1, 1, 0},
        {0x488, 24, 0, 0, 20, 1, 0}, {0x492, 36, 0, 0, 22, 1, 0},
        {0x4B0, 24, 0, 0, -1, 1, 0}, {0x4BA, 22, 0, 0, 20, 1, 0},
        {0x4CE, 30, 0, 0, -1, 1, 0}, {0x4F6, 36, 0, 0, 34, 1, 0},
        {0x514, 39, 0, 0, 39, 1, 0}, {0x1394, 0, 0, 0, -1, 1, 0}, /* EBX is 0 at 0x41377A */
        {0x13A4, 28, 0, 0, 0, 1, 0}, {0x13BA, 33, 0, 0, -1, 1, 0},
        {0x13C4, 32, 0, 0, 1, 1, 0},
    };
    size_t i;
    int32_t abx;
    switch (key) {
    case 0x64:
    case 0x96:
        uc_f2e0(ops, ecx_live, 0, 0);
        uc_f2e0(ops, ecx_live, 1, 1);
        return;
    case 0xC8:
    case 0xFA:
        uc_f2e0(ops, ecx_live, 0, 0);
        if (ops->rand15() & 1)
            uc_f2e0(ops, ecx_live, 4, 1);
        else
            uc_f2e0(ops, ecx_live, 1, 1);
        if (ops->rand15() & 1)
            uc_f2e0(ops, ecx_live, 3, 2);
        else
            uc_f2e0(ops, ecx_live, 2, 3);
        uc_f2e0(ops, ecx_live, 7, 4);
        uc_f2e0(ops, ecx_live, -1, 5);
        return;
    case 0x12C:
    case 0x15E:
        uc_f2e0(ops, ecx_live, 0, 0);
        if (ops->rand15() & 1)
            uc_f2e0(ops, ecx_live, 1, 1);
        else if (ops->rand15() & 1)
            uc_f2e0(ops, ecx_live, 4, 1);
        else
            uc_f2e0(ops, ecx_live, 0x10, 1);
        if (ops->rand15() & 1)
            uc_f2e0(ops, ecx_live, 3, 2);
        else
            uc_f2e0(ops, ecx_live, 0xD, 3);
        if (ops->rand15() & 1)
            uc_f2e0(ops, ecx_live, 2, 3);
        else
            uc_f2e0(ops, ecx_live, 0xB, 3);
        uc_f2e0(ops, ecx_live, 7, 4);
        uc_f2e0(ops, ecx_live, 7, 5);
        return;
    case 0x190:
    case 0x1C2:
        uc_f2e0(ops, ecx_live, 0, 0);
        if (ops->rand15() & 1)
            uc_f2e0(ops, ecx_live, 4, 1);
        else if (ops->rand15() & 1)
            uc_f2e0(ops, ecx_live, 0x10, 1);
        else
            uc_f2e0(ops, ecx_live, 0x11, 1);
        if (ops->rand15() & 1)
            uc_f2e0(ops, ecx_live, 3, 2);
        else
            uc_f2e0(ops, ecx_live, 0xD, 3);
        if (ops->rand15() & 1)
            uc_f2e0(ops, ecx_live, 2, 3);
        else
            uc_f2e0(ops, ecx_live, 0xB, 3);
        uc_f2e0(ops, ecx_live, 7, 4);
        uc_f2e0(ops, ecx_live, 7, 5);
        return;
    case 0x442:
    case 0x410:
    case 0x47E:
    case 0x4EC:
        abx = ammo == 1 ? 0x17 : ammo == 2 ? 0x19 : 0x1A;
        if (key == 0x442) {
            uc_s608(ops, 1, esi_live, ecx_live, abx, 0);
            uc_s608(ops, 1, esi_live, ecx_live, -1, 1);
        } else if (key == 0x410) {
            uc_s608(ops, 0, esi_live, ecx_live, abx, 0);
            uc_s608(ops, 1, esi_live, ecx_live, -1, 1);
        } else if (key == 0x47E) {
            uc_s608(ops, 0, esi_live, ecx_live, abx, 0);
            uc_s608(ops, 1, esi_live, ecx_live, 0x1E, 1);
        } else {
            uc_s608(ops, 0, esi_live, ecx_live, abx, 0);
            uc_s608(ops, 1, esi_live, ecx_live, 0x18, 1);
        }
        return;
    default:
        break;
    }
    for (i = 0; i < sizeof pairs / sizeof pairs[0]; i++) {
        if (pairs[i].type == (uint16_t)key) {
            uc_s608(ops, pairs[i].w1, esi_live, ecx_live,
                    pairs[i].b1, pairs[i].d1);
            uc_s608(ops, pairs[i].w2, esi_live, ecx_live,
                    pairs[i].b2, pairs[i].d2);
            return;
        }
    }
    uc_s608(ops, 1, esi_live, ecx_live, 24, 0);
    uc_s608(ops, 1, esi_live, ecx_live, -1, 1);
}

static uint8_t *uc_live_at(int32_t index,
                           const ow_create_globals *g)
{
    if (index < 0 || index >= *g->live_table_count)
        return NULL;
    return g->live_table[index];
}

int32_t ow_unit_create(int32_t mis_index, int32_t squad_size,
                       int32_t player_flag, int32_t type,
                       int32_t side, int32_t formation,
                       const int32_t *pos, const uint16_t *angles,
                       int32_t ammo, const ow_create_globals *g,
                       const ow_create_ops *ops)
{
    int32_t count = *g->live_unit_count;
    uint8_t *unit;
    int32_t sq, cls, member;
    int i;
    if (count >= 0x40)
        return -1;
    unit = g->live_units + (size_t)count * 0xE8;
    wr32(unit, 0x34, (uint32_t)type);
    unit[0x20] = (uint8_t)mis_index;
    unit[0x30] = (uint8_t)count;
    cls = uc_class_of(type);
    if (cls >= 0)
        unit[0x38] = (uint8_t)cls;
    sq = (int32_t)(int8_t)squad_size;
    if (sq >= 5)
        sq = 5;
    if (sq < 1)
        sq = 1;
    unit[0x3A] = 0;
    unit[0x40] = 1;
    unit[0x3F] = 0;
    unit[0x39] = (uint8_t)sq;
    unit[0x3B] = (uint8_t)sq;
    unit[0x44] = (uint8_t)side;
    {
        uint16_t w = 0;
        memcpy(unit + 0x42, &w, 2);
    }
    unit[0x3E] = (uint8_t)formation;
    wr32(unit, 0xE4, 0);
    wr32(unit, 0x98, 0);
    unit[0xA7] = 0;
    unit[0xD8] = 0;
    unit[0xDA] = 0;
    unit[0xA5] = (uint8_t)player_flag;
    {
        uint16_t w = (uint16_t)(ops->rand15() & 0x1F);
        memcpy(unit + 0xE0, &w, 2);
    }
    for (i = 0; i < 3; i++) {
        wr32(unit, 0x24 + (size_t)i * 4, (uint32_t)pos[i]);
        wr32(unit, 0x48 + (size_t)i * 4, (uint32_t)pos[i]);
        memcpy(unit + 0x60 + (size_t)i * 2, &angles[i], 2);
    }
    (void)uc_call(ops, 0x4C5DB0, (int32_t)(uintptr_t)(unit + 0x60),
                  (int32_t)(uintptr_t)(unit + 0x68), 0, 0, 0);
    if (type <= 0)
        goto epilogue;
    for (member = 0; member < sq; member++) {
        int32_t out3[3] = {0, 0, 0};
        uint16_t facing[3];
        int32_t parent = (int32_t)(int8_t)unit[0x30];
        int32_t live_idx;
        const uint8_t *live;
        if (player_flag != 0) {
            const uint8_t *te = g->type_table + (size_t)(member + 1) * 0x1C;
            int32_t sub = (te[1] & 1) + 2 * (int32_t)(int8_t)te[2];
            static const int32_t player_types[10] = {
                0x64, 0x96, 0x64, 0x96, 0xC8,
                0xFA, 0x12C, 0x15E, 0x190, 0x190
            };
            type = (uint32_t)sub < 10 ? player_types[sub] : 0x64;
        }
        ow_unit_spawn_pos(parent, member + (player_flag != 0), out3,
                          g->live_units, ops);
        /* 0x41356A..0x41359F: ECX points to the position, the
         * sole stack word points to a copy of the parent's angles. */
        memcpy(facing, unit + 0x60, sizeof facing);
        live_idx = uc_call(ops, 0x452CAC, type, (int32_t)(int8_t)side,
                           parent, (int32_t)(uintptr_t)out3,
                           (int32_t)(uintptr_t)facing);
        if (member == 0) {
            uint16_t w = (uint16_t)live_idx;
            memcpy(unit + 0x3C, &w, 2);
        }
        live = uc_live_at(live_idx, g);
        if (live == NULL) {
            unit[0x40] = 0;
            return -1;
        }
        ops->vcall14(live, parent, member);
        if (player_flag != 0)
            (void)uc_call(ops, 0x412B84, (int32_t)(uintptr_t)live,
                          member, 0, 0, 0);
        else
            uc_weapons(type, live, live, ammo, ops);
    }
epilogue:
    if (type <= 0) {
        unit[0x40] = 0;
        return -1;
    }
    {
        int16_t w3c;
        memcpy(&w3c, unit + 0x3C, 2);
        if (w3c < 0) {
            unit[0x40] = 0;
            return -1;
        }
    }
    *g->live_unit_count = *g->live_unit_count + 1;
    wr32(unit, 0xA0, 0);
    {
        int32_t m;
        int32_t first, last;
        int16_t fw;
        memcpy(&fw, unit + 0x3C, 2);
        first = fw;
        last = first + (int32_t)(int8_t)unit[0x39];
        for (m = first; m < last; m++) {
            uint8_t *live = uc_live_at(m, g);
            if (live != NULL) {
                live[0x46] = 0;
                live = uc_live_at(m, g);
                live[0x169] = 1;
            }
        }
        (void)last;
    }
    return (int32_t)(int8_t)unit[0x30];
}

/* blow_tower (0x427B88) + destroy_all_structures (0x427FF8). */

void ow_blow_tower(const ow_fx_globals *g, const ow_fx_ops *ops)
{
    ow_cb_args a;
    int32_t obj;
    wr32(g->fx, 0, 0);
    wr32(g->fx, 4, 0);
    wr32(g->fx, 8, 0x60);
    *g->fx_word = 1;
    memset(&a, 0, sizeof a);
    a.eax = g->tower_pos;
    a.edx = (int32_t)(uintptr_t)g->fx;
    a.ebx = 0x500;
    a.ecx = 0xD;
    (void)ops->call_regs(0x431E0C, &a);
    memset(&a, 0, sizeof a);
    a.eax = g->tower_pos;
    a.edx = 0xF00;
    a.ebx = (ops->rand15() & 1) ? 2 : 3;
    (void)ops->call_regs(0x431EC8, &a);
    if (ops->net_game_active()) {
        memset(&a, 0, sizeof a);
        obj = ops->call_regs(0x4555F0, &a);
    } else {
        obj = 0;
    }
    memset(&a, 0, sizeof a);
    a.eax = obj;
    obj = ops->call_regs(0x46E4C0, &a);
    wr32((uint8_t *)(uintptr_t)obj, 0x394, (uint32_t)-30);
    *g->snd_id = 0x69;
    memset(&a, 0, sizeof a);
    (void)ops->call_regs(0x4AE6B4, &a);
}

void ow_destroy_all_structures(const ow_fx_globals *g,
                               const ow_fx_ops *ops)
{
    int32_t saved = *g->ptr_count;
    int32_t i;
    for (i = 0; i < *g->record_count; i++) {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)(g->records + (size_t)i * 0x2C);
        (void)ops->call_regs(0x4260E4, &a);
    }
    for (i = 0; i < saved; i++)
        g->ptrs[i][7] = 1;
    *g->ptr_count = saved;
}

void ow_mission_load_world(int32_t arg, uint32_t *world_handle,

                           const ow_mission_world_ops *ops)

{

    uint32_t ctx = ops->get_context();



    if (arg == 0) {

        *world_handle = ops->mpgdi_a(ctx, 0);

    } else if (arg == 1) {

        uint32_t current = *world_handle;

        uint32_t esi;

        if (current != 0) {

            ops->mpgdi_a(ctx, current);

            *world_handle = 0;

        }

        esi = ops->mpgdi_b(ctx);

        if (esi != 0) {

            ops->mpgdi_c(esi, 1);

            ops->mpgdi_d(ctx, esi);

        }

    }

}


/* player_set_field (0x4750EC), mission_end_queue
 * (0x47AC6C) and mission_end_queue_clear (0x47AC94). */

static uint16_t psf_rd16(const uint8_t *p, size_t at)
{
    uint16_t v;
    memcpy(&v, p + at, 2);
    return v;
}

static void psf_wr16(uint8_t *p, size_t at, uint16_t v)
{
    memcpy(p + at, &v, 2);
}

static const int32_t psf_triples[19][3] = {
    {0x10, 0x80, 0x10},   {0xA, 0x80, 0xC},
    {-0x20, 0x10, 0x50},  {0x20, 0x10, 0x50},
    {-0x20, -0x10, 0},    {0x20, -0x10, 0},
    {0, 0, 0x60},         {0, 0x400, 0x140},
    {0, 0, 0},            {0, 0, -0x6A0},
    {0, 0x280, 0x140},    {-0x40, 0xA0, 0x1E0},
    {-0x40, 0xA0, 0x1A0}, {0, 0x320, 0xDC0},
    {-0x3A0, 0x780, 0x5E0}, {0x3A0, 0x780, 0x5E0},
    {-0x160, -0x180, 0x700}, {0x160, -0x180, 0x700},
    {0, 0x720, 0xE00}
};

void ow_player_set_field(uint8_t *record, int32_t value,
                         int32_t field, const uint8_t *table)
{
    const uint8_t *entry;
    const int32_t *triple;
    int32_t quotient;
    wr32(record, 0, (uint32_t)value);
    if (value < 0) {
        psf_wr16(record, 0xE, 0);
        psf_wr16(record, 0xC, 0);
        return;
    }
    entry = table + (size_t)value * 40;
    psf_wr16(record, 0x4, psf_rd16(entry, 0));
    psf_wr16(record, 0x6, psf_rd16(entry, 4));
    psf_wr16(record, 0x1C,
             (uint16_t)((uint32_t)psf_rd16(entry, 8) << 5));
    psf_wr16(record, 0x1E,
             (uint16_t)((uint32_t)psf_rd16(entry, 0xC) << 5));
    psf_wr16(record, 0x8, psf_rd16(entry, 0x14));
    record[0xA] = entry[0x18];
    psf_wr16(record, 0xC, psf_rd16(entry, 0x1C));
    wr32(record, 0x14, rd32(entry + 0x20) << 5);
    wr32(record, 0x20,
         (uint32_t)(int32_t)(int16_t)(
             (uint16_t)((uint32_t)psf_rd16(entry, 0x24) << 5)));
    quotient = (int32_t)(rd32(entry + 0x20) * 60u)
               / (int32_t)rd32(entry + 0x24);
    psf_wr16(record, 0x10, 0);
    psf_wr16(record, 0x18, 0);
    record[0x34] = 0;
    psf_wr16(record, 0x1A, (uint16_t)(quotient + 1));
    psf_wr16(record, 0xE, psf_rd16(record, 0xC));
    triple = (uint32_t)field <= 0x12u ? psf_triples[field]
                                      : psf_triples[8];
    wr32(record, 0x24, (uint32_t)triple[0]);
    wr32(record, 0x28, (uint32_t)triple[1]);
    wr32(record, 0x2C, (uint32_t)triple[2]);
}

void ow_mission_end_queue(int32_t kind, int32_t value,
                          const ow_end_queue_globals *g)
{
    int32_t count = *g->count;
    if (count < 4) {
        count++;
        g->entries[(size_t)count * 8 + 4] = (uint8_t)kind;
        wr32(g->entries, (size_t)count * 8, (uint32_t)value);
    }
    *g->count = count;
}

void ow_mission_end_queue_clear(const ow_end_queue_globals *g)
{
    size_t at = (size_t)*g->count * 8;
    int32_t i;
    for (i = 0; i < 4; i++) {
        g->entries[at + 0xC] = 0;
        wr32(g->entries, at + 8, 0xFFFFFFFFu);
    }
    *g->flag = 0;
    *g->count = 0;
}

/* lightning_bolt_spawn (0x43852C) - see the header
 * comment for the shape. The threshold read is the
 * game's unaligned stride-8 dword at table+1 taken
 * signed from its top byte. */
void ow_lightning_bolt_spawn(uint8_t *slot_data,
                             const int32_t *start,
                             uint8_t *bolt, int32_t len_word,
                             int32_t kind_arg,
                             const ow_lightning_globals *g)
{
    int32_t kind = (int8_t)kind_arg;
    uint8_t *dst;
    bolt[0] = 0;
    if (kind > 2)
        kind = 0;
    if ((int8_t)g->bolt_table[(size_t)kind * 8] < 1)
        return;
    bolt[0xD4] = 0;
    wr32(bolt, 0xD0, 0);
    bolt[0] = 1;
    {
        uint16_t w = (uint16_t)len_word;
        memcpy(bolt + 0xD6, &w, 2);
    }
    bolt[0xD8] = (uint8_t)kind;
    wr32(bolt, 0xDC, (uint32_t)(uintptr_t)slot_data);
    wr32(bolt, 0xE0, (uint32_t)start[0]);
    wr32(bolt, 0xE4, (uint32_t)start[1]);
    wr32(bolt, 0xE8, (uint32_t)start[2]);
    dst = bolt;
    do {
        wr32(dst, 4, rd32(slot_data));
        wr32(dst, 8, rd32(slot_data + 4));
        dst += 12;
        wr32(dst, 0, rd32(slot_data + 8));
    } while (dst != bolt + 0xCC);
    wr32(slot_data, 0x24, (uint32_t)(uintptr_t)bolt);
    bolt[0xD9] = 0;
}

/* sound_play_named (0x4B631C) over the three sound
 * helpers by VA: 0x4D2EE4 (exists, AL), 0x4D2F20
 * (load), 0x4D32E0 (play). */
static int32_t snd_call(const ow_sound_ops *ops, uint32_t va,
                        int32_t eax, int32_t edx, int32_t ebx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    return ops->call_regs(va, &a);
}

int32_t ow_sound_play_named(const char *path, int32_t slot,
                            int32_t flag_ecx,
                            const ow_sound_globals *g,
                            const ow_sound_ops *ops)
{
    int32_t loaded = 0;
    int32_t result = 0;
    if ((uint8_t)snd_call(ops, 0x4D2EE4,
                          (int32_t)*g->snd_obj, slot, 0) == 0)
        loaded = snd_call(ops, 0x4D2F20,
                          (int32_t)*g->snd_obj,
                          (int32_t)(uintptr_t)path, slot);
    result = loaded;
    if (loaded == 0) {
        if ((uint8_t)flag_ecx != 0) {
            int32_t fb = 0;
            if ((uint8_t)snd_call(ops, 0x4D2EE4,
                                  (int32_t)*g->snd_obj,
                                  0x3039, 0) == 0)
                fb = snd_call(ops, 0x4D2F20,
                              (int32_t)*g->snd_obj,
                              (int32_t)(uintptr_t)g->fallback_wav,
                              0x3039);
            if (fb == 0)
                (void)snd_call(ops, 0x4D32E0,
                               (int32_t)*g->snd_obj, 0x3039, 0);
        }
        result = snd_call(ops, 0x4D32E0,
                          (int32_t)*g->snd_obj, slot, 0);
    }
    if (slot == 0x29E)
        *g->flag_f8c1c8 = 1;
    return result;
}

/* voice_play (0x487A10): name-table pick, bounded
 * "voices\%s" formatting (the game sprintf's into a
 * 0x100 frame), then sound_play_named at slot
 * id+0x258 with ECX 0. */
static const char *voice_name(const uint8_t *table, int32_t id)
{
    return (const char *)(uintptr_t)rd32(table
                                         + (size_t)id * 4);
}

void ow_voice_play(int32_t voice_id, int32_t selector,
                   const ow_voice_globals *g,
                   const ow_voice_ops *ops,
                   const ow_sound_globals *sg,
                   const ow_sound_ops *sops)
{
    char buf[0x100];
    const char *name;
    const char *fmt;
    size_t n = 0;
    size_t i;
    if (voice_id < 0)
        voice_id = 0;
    if (voice_id >= 0x32) {
        name = voice_name(g->names_hi, voice_id);
        fmt = g->fmt_hi;
    } else if (selector == -1) {
        const uint8_t *rec = ow_player_record(
            ops->local_player(), g->player_records);
        if (rec[0x46] != 0) {
            name = voice_name(g->names_b, voice_id);
            fmt = g->fmt_local_b;
        } else {
            name = voice_name(g->names_a, voice_id);
            fmt = g->fmt_local_a;
        }
    } else if (selector == 0) {
        name = voice_name(g->names_a, voice_id);
        fmt = g->fmt_sel0;
    } else {
        name = voice_name(g->names_b, voice_id);
        fmt = g->fmt_sel_other;
    }
    for (i = 0; fmt[i] != '\0' && n + 1 < sizeof buf; i++) {
        if (fmt[i] == '%' && fmt[i + 1] == 's') {
            size_t k;
            for (k = 0; name[k] != '\0' && n + 1 < sizeof buf;
                 k++)
                buf[n++] = name[k];
            i++;
        } else {
            buf[n++] = fmt[i];
        }
    }
    buf[n] = '\0';
    (void)ow_sound_play_named(buf, voice_id + 0x258, 0, sg,
                              sops);
}

/* string_load (0x4D9BB4) - see header comment. The
 * local args slot and its post-call zeroing mirror
 * the game's stack construction byte for byte. */
int32_t ow_string_load(void *handle, int32_t id, char *buf,
                       int32_t bufsize, const void *insert_args,
                       const ow_string_load_ops *ops)
{
    char fmt[0x400];
    const void *args_slot;
    int32_t result;
    if (handle == NULL)
        return 0;
    if (ops->load_string(handle, id, fmt, 0x400) == 0)
        return 0;
    args_slot = insert_args;
    result = ops->format_message(fmt, buf, bufsize, &args_slot);
    args_slot = NULL;
    (void)args_slot;
    return result;
}

/* string_load_args (0x4D9C3C): the same two-step
 * with the arguments pointer supplied by the
 * caller instead of a synthesized local slot. */
int32_t ow_string_load_args(void *handle, int32_t id, char *buf,
                            int32_t bufsize, const void *args,
                            const ow_string_load_ops *ops)
{
    char fmt[0x400];
    if (handle == NULL)
        return 0;
    if (ops->load_string(handle, id, fmt, 0x400) == 0)
        return 0;
    return ops->format_message(fmt, buf, bufsize, args);
}

/* 0x4CD1D4. Keep the middle three dwords and the final three
 * bytes of the 52-byte sound request intact. */
int32_t ow_sound_request_reset(uint8_t *request)
{
    memset(request, 0xFF, 24);
    memset(request + 0x24, 0xFF, 4);
    memset(request + 0x28, 0, 9);
    return 0;
}

/* 0x4CD1B8. All queue callers supply nonnegative indices. Keep
 * malformed negative input from addressing storage before the table. */
int32_t ow_sound_clear_slot(const ow_sound_queue *q, int32_t index)
{
    if ((uint32_t)index < 20)
        q->slots[index][0] = q->slots[index][1] = -1;
    return index;
}

static void sound_clear_all(const ow_sound_queue *q)
{
    int32_t i;
    for (i = 0; i < 20; ++i)
        ow_sound_clear_slot(q, i);
}

/* 0x4CCC00 and 0x4CD280 differ in both request and mixer effects. */
int32_t ow_sound_queue_init(const ow_sound_queue *q)
{
    ow_sound_request_reset(q->request);
    sound_clear_all(q);
    return 20;
}

int32_t ow_sound_flush_slots(const ow_sound_queue *q, int32_t channel)
{
    (void)snd_call(q->ops, 0x4D1AA8, *q->device, channel, 0);
    sound_clear_all(q);
    return 160;
}

int32_t ow_sound_first_empty(const ow_sound_queue *q)
{
    int32_t i;
    for (i = 0; i < 20; ++i)
        if (q->slots[i][0] == -1)
            return i;
    return -1;
}

int32_t ow_sound_count_id(const ow_sound_queue *q, int32_t id)
{
    int32_t i, count = 0;
    for (i = 0; i < 20; ++i)
        if (q->slots[i][0] == id)
            ++count;
    return count;
}

static int32_t sound_exact(const ow_sound_queue *q)
{
    int32_t i, id = (int32_t)rd32(q->request);
    int32_t key = (int32_t)rd32(q->request + 4);
    for (i = 0; i < 20; ++i)
        if (q->slots[i][0] == id && q->slots[i][1] == key)
            return i;
    return -1;
}

static int32_t sound_update_slot(const ow_sound_queue *q, int32_t i)
{
    int32_t result;
    wr32(q->request, 0x14, i);
    result = q->send_packet(0x4D1448, *q->device, q->request);
    ow_sound_request_reset(q->request);
    return result;
}

/* 0x4CCCD8 compares key -1 literally. The miss leaves the byte
 * offset past the last pair in EAX. */
int32_t ow_sound_update(const ow_sound_queue *q)
{
    int32_t i = sound_exact(q);
    if (i >= 0)
        return sound_update_slot(q, i);
    ow_sound_request_reset(q->request);
    return 160;
}

/* 0x4CD044 does not stamp the slot index into the stop packet. */
int32_t ow_sound_stop_request(const ow_sound_queue *q, int32_t incoming)
{
    int32_t i, result = incoming;
    int exact = rd32(q->request + 4) != 0xFFFFFFFFu;
    for (i = 0; i < 20; ++i) {
        if (q->slots[i][0] != (int32_t)rd32(q->request))
            continue;
        if (exact && q->slots[i][1] != (int32_t)rd32(q->request + 4))
            continue;
        result = q->send_packet(0x4D1870, *q->device, q->request);
        ow_sound_clear_slot(q, i);
        if (exact) {
            result = (int32_t)0xFFFF00FFu; /* 0x4CD109, then xor ah,ah */
            break;
        }
    }
    ow_sound_request_reset(q->request);
    return result;
}

/* 0x4CD22C and the inline sweep at 0x4CCDF4. */
int32_t ow_sound_sweep(const ow_sound_queue *q)
{
    int32_t i, result = snd_call(q->ops, 0x4D1DD4, *q->device, 0, 0);
    for (i = 0; i < 20; ++i) {
        if (q->slots[i][0] == -1)
            continue;
        result = snd_call(q->ops, 0x4D1BD0, *q->device, i, 0);
        if (!(uint8_t)result)
            ow_sound_clear_slot(q, i);
    }
    return result;
}

/* 0x4CCDE0. Re-read the request after any stop or mixer call.
 * Even a successful allocation returns -1 at 0x4CCFEF. */
int32_t ow_sound_submit(const ow_sound_queue *q, int32_t incoming)
{
    int32_t i, result;
    uint8_t *r = q->request;
    if (r[0x30] & 8) {
        ow_sound_stop_request(q, incoming);
        ow_sound_sweep(q);
    }
    if (rd32(r + 4) != 0xFFFFFFFFu) {
        i = sound_exact(q);
        if (i >= 0)
            return sound_update_slot(q, i);
    }
    if (ow_sound_count_id(q, (int32_t)rd32(r)) < (int32_t)rd32(r + 0x10)) {
        i = ow_sound_first_empty(q);
        if (i >= 0) {
            wr32(r, 0x14, i);
            result = q->send_packet(0x4D0BAC, *q->device, r);
            if ((uint8_t)result) {
                q->slots[i][0] = (int32_t)rd32(r);
                q->slots[i][1] = (int32_t)rd32(r + 4);
            }
        }
    }
    ow_sound_request_reset(r);
    return -1;
}

/* 0x4D1DD4. Multiple physical records can name one logical slot.
 * The query itself may change the session or disable playback. */
int32_t ow_sound_refresh(uint8_t *device, const ow_sound_channels *m)
{
    int32_t i, logical, result = (int32_t)(uintptr_t)device;
    if (*m->disabled || !*m->session)
        return result;
    memset(m->active, 0, 20);
    *m->available = 0;
    for (i = 0; i < 20; ++i) {
        result = m->done(*m->session, i);
        if (result && !*m->disabled && *m->session) {
            memset(m->records[i], 0xFF, sizeof m->records[i]);
            ++*m->available;
        }
        logical = m->records[i][2];
        if (logical != -1) {
            result = logical;
            if ((uint32_t)logical < 20)
                m->active[logical] = 1;
        }
    }
    wr32(device, 0x68, 0);
    return result;
}

/* 0x4D1BD0 returns a raw channel byte in AL. */
int32_t ow_sound_channel_state(int32_t eax, int32_t index, uint8_t muted,
                               int32_t session, const uint8_t *channels)
{
    uint8_t value = muted || !session ? 0 : channels[index];
    return (int32_t)(((uint32_t)eax & ~255u) | value);
}

/* sound_event (0x4AEC04): the mode store lands
 * before the switch, as in the game. */
void ow_sound_event(int32_t mode,
                    const ow_sound_event_globals *g,
                    const ow_sound_ops *ops)
{
    ow_cb_args a;
    *g->mode_store = mode;
    switch (mode) {
    case 1:
        *g->flag_9c6f = 1;
        break;
    case 2:
        *g->snd_id = 0x92;
        memset(&a, 0, sizeof a);
        (void)ops->call_regs(0x4AE6B4, &a);
        *g->flag_9c71 = 1;
        break;
    case 3:
        *g->flag_c108 = 0x7F;
        *g->flag_c238 = 1;
        *g->flag_9c70 = 1;
        break;
    case 4:
        *g->flag_c1c8 = 1;
        break;
    case 5:
        *g->snd_id = 0x54;
        memset(&a, 0, sizeof a);
        (void)ops->call_regs(0x4AE6B4, &a);
        *g->snd_id = 0x4E;
        memset(&a, 0, sizeof a);
        (void)ops->call_regs(0x4AE6B4, &a);
        break;
    case 6:
        *g->field_9c50 = 0;
        *g->flag_c1c9 = 1;
        break;
    case 7:
        *g->flag_9c87 = 1;
        break;
    default:
        break;
    }
}

/* The one-slot nearest tracker shared by
 * force_field_tick (0x4AEE20) and the 0x4AEDCC
 * sibling. */
static void nearest1_run(const int32_t *pos,
                         const ow_nearest1_globals *g)
{
    if (*g->flag == 0) {
        *g->flag = 1;
        memcpy(g->slot, pos, 12);
        return;
    }
    if (ow_vec3_distance(pos, g->target)
        < ow_vec3_distance(g->slot, g->target)) {
        *g->flag = 1;
        memcpy(g->slot, pos, 12);
    }
}

void ow_nearest_track1(const int32_t *pos,
                       const ow_nearest1_globals *g)
{
    nearest1_run(pos, g);
}

void ow_force_field_tick(const int32_t *pos,
                         const ow_nearest1_globals *g)
{
    nearest1_run(pos, g);
}

/* The two-slot nearest tracker (0x4AECC4). */
void ow_nearest_track2(const int32_t *pos,
                       const ow_nearest2_globals *g)
{
    int32_t da, db, dp;
    if (*g->flag_a == 0) {
        *g->flag_a = 1;
        memcpy(g->slot_a, pos, 12);
        return;
    }
    if (*g->flag_b == 0) {
        da = ow_vec3_distance(g->slot_a, g->target);
        dp = ow_vec3_distance(pos, g->target);
        if (dp < da) {
            memcpy(g->slot_b, g->slot_a, 12);
            *g->flag_a = 1;
            *g->flag_b = 1;
            memcpy(g->slot_a, pos, 12);
            return;
        }
        *g->flag_b = 1;
        memcpy(g->slot_b, pos, 12);
        return;
    }
    da = ow_vec3_distance(g->slot_a, g->target);
    db = ow_vec3_distance(g->slot_b, g->target);
    dp = ow_vec3_distance(pos, g->target);
    if (dp < da) {
        memcpy(g->slot_b, g->slot_a, 12);
        *g->flag_a = 1;
        *g->flag_b = 1;
        memcpy(g->slot_a, pos, 12);
        return;
    }
    if (dp < db) {
        *g->flag_b = 1;
        memcpy(g->slot_b, pos, 12);
    }
}

/* player_spawn_finalize (0x482940) - see header. The
 * inner walk re-reads the entry sub-count and the
 * out count per byte, as the game does. */
void ow_player_spawn_finalize(const ow_spawn_finalize_globals *g)
{
    int32_t count = *g->count;
    int32_t off;
    if (count <= 0)
        return;
    for (off = 0; off < count * 16; off += 16) {
        uint8_t type = g->entries[off];
        int32_t i;
        if (type != 2 && type != 3)
            continue;
        for (i = 0; i < g->entries[off + 1]; i++) {
            uint8_t n = *g->out_count;
            if (n >= 0x18)
                continue;
            g->out[n] = g->entries[off + 2 + i];
            *g->out_count = (uint8_t)(n + 1);
        }
    }
}

/* sound_set_fields (0x4B34E4) and the stop-all
 * event at 0x4B679C - see the header comments. */
void ow_sound_set_fields(int32_t state, int32_t edx_val,
                         int32_t ebx_val,
                         const ow_sound_set_fields_globals *g,
                         const ow_sound_ops *ops)
{
    ow_cb_args a;
    *g->field_c096 = (uint16_t)ebx_val;
    *g->flag_c098 = (uint8_t)((uint16_t)edx_val != 0);
    memset(&a, 0, sizeof a);
    a.eax = state;
    (void)ops->call_regs(0x4B0480, &a);
    memset(&a, 0, sizeof a);
    a.eax = state;
    if ((int8_t)ops->call_regs(0x4B2B78, &a) != 0) {
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)*g->snd_obj;
        a.edx = 1;
        (void)ops->call_regs(0x4D288C, &a);
        *g->field_c1d4 = -1;
        *g->field_c1d8 = -1;
        *g->flag_c23a = 0;
    } else {
        memset(&a, 0, sizeof a);
        a.eax = state;
        (void)ops->call_regs(0x4B35FC, &a);
    }
}

void ow_sound_event_4b679c(int32_t state,
                           const ow_sound_stop_globals *g,
                           const ow_sound_ops *ops)
{
    ow_cb_args a;
    int32_t i;
    for (i = 0; i < 0x32; i++) {
        memset(&a, 0, sizeof a);
        a.eax = state;
        a.edx = i;
        (void)ops->call_regs(0x4B6C1C, &a);
    }
    *g->flag_c004 = 0;
    memset(&a, 0, sizeof a);
    a.eax = state;
    (void)ops->call_regs(0x4B6838, &a);
    for (i = 0; i < 0x32; i++) {
        int32_t loaded;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)*g->snd_obj;
        a.edx = i;
        loaded = ops->call_regs(0x4D2EE4, &a);
        if ((uint8_t)loaded == 0)
            continue;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)*g->snd_obj;
        a.edx = i;
        (void)ops->call_regs(0x4D31D4, &a);
    }
    if (*g->flag_9dfc != 0xFF) {
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)*g->snd_obj;
        a.edx = *g->field_9df9 >> 0x18;
        (void)ops->call_regs(0x4D2200, &a);
        *g->flag_9dfc = 0xFF;
    }
}

/* sound_event_4b3544 (0x4B3544) - see header. */
void ow_sound_event_4b3544(int32_t state,
                           const ow_sound_event3544_globals *g,
                           const ow_sound_ops *ops)
{
    ow_cb_args a;
    int32_t i;
    int32_t result = 0;
    uint16_t neg1 = 0xFFFF;
    memset(&a, 0, sizeof a);
    a.eax = state;
    (void)ops->call_regs(0x4B343C, &a);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)*g->snd_obj;
    a.edx = 1;
    (void)ops->call_regs(0x4D288C, &a);
    *g->flag_c23a = 0;
    *g->field_c1d4 = -1;
    *g->field_c1d8 = -1;
    if ((*g->field_c094 >> 0x10) != 0x1A) {
        for (i = 0; i < 0x32; i++) {
            memset(&a, 0, sizeof a);
            a.eax = state;
            a.edx = i;
            (void)ops->call_regs(0x4B6C1C, &a);
        }
    }
    memcpy((uint8_t *)g->field_c094, &neg1, 2);
    memcpy((uint8_t *)g->field_c094 + 2, &neg1, 2);
    *g->flag_c098 = 0;
    *g->field_9c44 = 0;
    *g->flag_c004 = 0;
    memset(&a, 0, sizeof a);
    a.eax = state;
    (void)ops->call_regs(0x4B6838, &a);
    for (i = 0; i < 0x32; i++) {
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)*g->snd_obj;
        a.edx = i;
        result = ops->call_regs(0x4D2EE4, &a);
        if ((uint8_t)result == 0)
            continue;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)*g->snd_obj;
        a.edx = i;
        result = ops->call_regs(0x4D31D4, &a);
    }
    memset(&a, 0, sizeof a);
    a.eax = result;
    (void)ops->call_regs(0x4F9630, &a);
}

/* sound_play (0x4AE6B4) - see header comment. */
void ow_sound_play(int32_t flag_al,
                   const ow_sound_play_globals *g,
                   const ow_sound_ops *ops)
{
    ow_cb_args a;
    char frame[0x12C];
    int32_t id;
    int32_t result;
    const uint8_t *entry;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)*g->snd_obj;
    if (ops->call_regs(0x4D03CC, &a) == 0)
        return;
    id = *g->snd_id;
    if (id == -1) {
        /* 0x4AE6DE branches to the reset at 0x4AE92C. */
        memset(&a, 0, sizeof a);
        a.eax = id;
        (void)ops->call_regs(0x4CD1D4, &a);
        return;
    }
    if ((uint8_t)flag_al == 0
        && (id == 0xA0 || id == 0xA1 || id == 0xA2 || id == 0xA3
            || id == 0x93 || id == 0x94))
        *g->flag_c23b = 1;
    entry = g->table + (size_t)id * 24;
    {
        uint16_t w;
        memcpy(&w, entry, 2);
        *g->out_w0 = w;
        memcpy(&w, entry + 2, 2);
        *g->out_w1 = w;
    }
    *g->out_266c = (int32_t)rd32(entry + 4);
    if (id == 0x77) {
        if (*g->field_52bc18 == 5) {
            *g->out_2678 = 0x258;
            *g->out_2674 = 1;
        } else {
            *g->out_2678 = 0x44C;
            *g->out_2674 = 1;
        }
    } else if ((id == 0x22 || id == 0x28 || id == 0x2B)
               && *g->flag_c23b != 0
               && (*g->field_c092 >> 0x10) == 0x19) {
        *g->out_2678 = -1;
        *g->out_267c = (int32_t)0x3E800000;
        *g->out_2674 = 0x25F;
    } else if (id == 0x52 && *g->field_2660 != 1) {
        *g->out_2678 = -1;
        *g->out_267c = (int32_t)0x3F000000;
        *g->out_2674 = 0x1F;
    } else {
        *g->out_267c = (int32_t)rd32(entry + 0x10);
        *g->out_2674 = (int32_t)rd32(entry + 8);
        *g->out_2678 = (int32_t)rd32(entry + 0xC);
    }
    if (id == 0x88) {
        *g->flag_9c69 = 1;
        goto tail;
    }
    if (id == 0x38) {
        *g->flag_c018 = 1;
        goto tail;
    }
    if (id == 0x99) {
        int32_t s = *g->field_9c50;
        int32_t vol;
        if (s <= 0x7F) {
            vol = 94 * s / 0x7F + 0x21;
        } else {
            vol = 94 * (0x7F - s) / 0x7F + 0x7F;
            if (s >= 0xFF)
                *g->field_9c50 = 0;
        }
        vol = (int8_t)vol;
        if (vol > 0x63)
            vol = 0x63;
        if (vol <= 0)
            vol = 0;
        *g->out_2668 = vol;
    }
tail:
    result = 0;
    if (id == 0x49) {
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)frame;
        a.edx = 1;
        (void)ops->call_regs(0x4828A8, &a);
        result = ow_strcmp(frame, g->str_523b1a);
        if (result == 0
            && *g->field_c2cc <= -0x514) {
            memset(&a, 0, sizeof a);
            a.eax = result;
            (void)ops->call_regs(0x4CD1D4, &a);
            return;
        }
    }
    memset(&a, 0, sizeof a);
    a.eax = result;
    if ((uint8_t)flag_al != 0)
        result = ops->call_regs(0x4CCCD8, &a);
    else
        result = ops->call_regs(0x4CCDE0, &a);
    memset(&a, 0, sizeof a);
    a.eax = result;
    (void)ops->call_regs(0x4CD1D4, &a);
}

static int32_t pl_va(const ow_sound_ops *vops, uint32_t va,
                     int32_t eax, int32_t edx, int32_t ebx, int32_t ecx);

static uint64_t selector_pair(uint32_t eax, uint32_t edx)
{
    return ((uint64_t)edx << 32) | eax;
}

int32_t ow_selector_reset(uint8_t *rows)
{
    int i;
    for (i = 0; i < 40; ++i) {
        uint8_t *r = rows + 60 * i;
        r[0] = 0;
        memset(r + 0x30, 0, 10);
    }
    return 39 * 60 + 10;
}

int32_t ow_selector_parent(const uint8_t *rows, int32_t row)
{
    return (int32_t)rd32(rows + 60 * row + 4);
}

uint64_t ow_selector_bind(uint8_t *rows, int32_t row, int32_t parent)
{
    uint8_t *r = rows + 60 * row;
    wr32(r, 4, parent);
    r[0] = 1;
    return selector_pair(15u * row, ((uint32_t)row & ~255u) | 1u);
}

int32_t ow_selector_attach(uint8_t *rows, int32_t row, int32_t slot,
                           int32_t child)
{
    uint8_t *r = rows + 60 * row;
    wr32(r, 8 + 4 * slot, child);
    r[0x30 + slot] = 1;
    return 15 * row;
}

uint64_t ow_selector_child(const uint8_t *rows, int32_t row, int32_t slot)
{
    return selector_pair(rd32(rows + 60 * row + 8 + 4 * slot), 60u * row);
}

/* 0x4CCBC4. The index comparison is signed on both sides after
 * zero-extending the count. A negative selection writes its low byte. */
uint64_t ow_selector_set(const uint8_t *rows, int32_t row, int32_t slot,
                         int32_t value)
{
    const uint8_t *r;
    uint8_t *child;
    uint32_t count;
    if ((uint32_t)row >= 40 || (uint32_t)slot >= 10)
        return selector_pair(60u * row, slot);
    r = rows + 60 * row;
    if (!r[0] || !r[0x30 + slot])
        return selector_pair(60u * row, slot);
    child = (uint8_t *)(uintptr_t)rd32(r + 8 + 4 * slot);
    count = child[6];
    if (value < (int32_t)count)
        child[7] = (uint8_t)value;
    return selector_pair((uint32_t)(uintptr_t)child, count);
}

/* 0x4CCB00. Only read the node code when a callback is present. */
int32_t ow_dispatch_node(const uint8_t *node, int32_t edx, int32_t ebx,
                         int32_t ecx, uint32_t callback,
                         const ow_sound_ops *indirect)
{
    if (!callback)
        return (int32_t)(uintptr_t)node;
    return pl_va(indirect, callback, (int32_t)rd32(node + 0x15C),
                 edx, ebx, ecx);
}

/* 0x452100. Table 0x452070 is indexed by an unsigned word. The
 * default action sign-extends the same word for the selector. */
int32_t ow_dispatch_object(const uint8_t *obj, int32_t index, int32_t edx,
                           int32_t ecx, const ow_sound_ops *ops,
                           const ow_sound_ops *indirect)
{
    uint16_t type = psf_rd16(obj, 0x148);
    uint32_t table;
    if (type == 10 || type == 16)
        return index;
    if (type >= 20 && type <= 27)
        return pl_va(ops, 0x49E128, (int32_t)(uintptr_t)obj, edx, type, ecx);
    if (type == 11 || type > 35)
        return pl_va(ops, 0x4CCBC4, (int16_t)type, 0,
                     (int32_t)rd32(obj + 0x40), ecx);
    table = rd32(obj + 0x3C);
    return pl_va(indirect, rd32((const uint8_t *)(uintptr_t)table + 0x1C),
                 (int32_t)(uintptr_t)obj, edx, (int32_t)table, ecx);
}

static int32_t dispatch_select(const ow_sound_ops *ops, const uint8_t *id,
                               int32_t slot, int32_t value)
{
    return snd_call(ops, 0x4CCBC4, (int16_t)psf_rd16(id, 0), slot, value);
}

static uint16_t dispatch_clamp(int32_t sum)
{
    int32_t v = (int16_t)(uint16_t)sum;
    return (uint16_t)(v > 768 ? 768 : v < -768 ? -768 : v);
}

/* 0x474640. The additions wrap as words before the signed clamps.
 * Undo the offsets using the live fields after motion_apply. */
int32_t ow_dispatch_player(uint8_t *p, const ow_sound_ops *ops)
{
    const uint8_t *id = p + 0x4602;
    int32_t low = (int16_t)psf_rd16(p, 0x20);
    int32_t limit = (int16_t)psf_rd16(p, 0x22);
    int32_t v, result;
    uint16_t dx, dy, x, y;
    dispatch_select(ops, id, 4, low < limit / 2);
    dispatch_select(ops, id, 0, (int8_t)p[0x5C]);
    v = (int8_t)p[0x49];
    dispatch_select(ops, id, 1, v ? v : psf_rd16(p, 0xA2) != 0);
    dispatch_select(ops, id, 3, (int16_t)psf_rd16(p, 0xA2));
    dispatch_select(ops, id, 2, (int8_t)p[0x4609]);

    psf_wr16(p, 0x166, dispatch_clamp(psf_rd16(p, 0x166) + psf_rd16(p, 0x568)));
    psf_wr16(p, 0x164, dispatch_clamp(psf_rd16(p, 0x164) - psf_rd16(p, 0x560)));
    result = snd_call(ops, 0x4159AC, (int32_t)(uintptr_t)(p + 0x150), 0, 0);
    dy = psf_rd16(p, 0x568);
    y = psf_rd16(p, 0x166);
    x = psf_rd16(p, 0x164);
    dx = psf_rd16(p, 0x560);
    psf_wr16(p, 0x166, (uint16_t)(y - dy));
    psf_wr16(p, 0x164, (uint16_t)(x + dx));
    return (int32_t)(((uint32_t)result & 0xFFFF0000u) | dx);
}

/* 0x49E128. Types 20..27 share five selectors. The special state
 * skips motion. Transition 19 tests the previous slot, not the current
 * one. The two 0x441754 cases reached here only clear a single word. */
int32_t ow_dispatch_actor(uint8_t *obj, const ow_sound_ops *ops)
{
    const uint8_t *id = obj + 0x148;
    int32_t actor = (int32_t)(uintptr_t)(obj + 0x364);
    int32_t mode, dt;
    dispatch_select(ops, id, 0, rd32(obj + 0x24C) != 0);
    dispatch_select(ops, id, 2, (int32_t)rd32(obj + 0x254));
    dispatch_select(ops, id, 4, (int16_t)psf_rd16(obj, 0x20) < 25);
    if (rd32(obj + 0x244)) {
        dispatch_select(ops, id, 1, 1);
        return dispatch_select(ops, id, 3, 8);
    }
    dispatch_select(ops, id, 1, 0);
    dispatch_select(ops, id, 3, 7);
    if ((int16_t)psf_rd16(obj, 0x20) < 1) {
        if (obj[0x4A5] == 19) {
            dt = (int16_t)snd_call(ops, 0x4CC53C, 0, 0, 0);
            (void)pl_va(ops, 0x41580C, actor, dt, 7, actor);
        } else {
            const uint8_t *unit = (const uint8_t *)(uintptr_t)
                snd_call(ops, 0x4117F0, (int32_t)rd32(obj + 0x14C), 0, 0);
            uint8_t old = obj[0x4A4];
            obj[0x4A4] = 19;
            obj[0x4A5] = old;
            (void)pl_va(ops, 0x414E88, actor, 19, (int8_t)obj[0x360], actor);
            wr32(obj, 0x248, 1);
            wr32(obj, 0x240, 0);
            wr32(obj, 0x244, 0);
            wr32(obj, 0x24C, 0);
            if (unit[0xA5]) {
                uint8_t *records;
                mode = (int8_t)obj[0x361];
                records = (uint8_t *)(uintptr_t)snd_call(ops, 0x472714, mode, 0, 0);
                /* 0x441E20 (11) and 0x441E34 (12), relative to +0x56C. */
                psf_wr16(records + 0x56C, mode ? 0x16E0 : 0x16B0, 0);
            }
        }
    }
    return snd_call(ops, 0x4159AC, actor, 0, 0);
}

int32_t ow_view_offset(int32_t index, uint32_t base)
{
    return (int32_t)(base + 12u * (index < 2 ? (uint32_t)index : 0));
}

int32_t ow_view_basis(int32_t index, uint32_t base)
{
    return (int32_t)(base + 48u * (index < 2 ? (uint32_t)index : 0));
}

/* 0x4CCAA8. The three later calls to 0x4C57D8 are bare returns.
 * EAX still holds the first dword of the node payload after the last. */
int32_t ow_view_transform(int32_t index, const uint8_t *node,
                          const ow_sound_ops *ops)
{
    int32_t offset = snd_call(ops, 0x4E1D00, index, 0, 0);
    int32_t basis = snd_call(ops, 0x4E1D20, index, 0, 0);
    (void)snd_call(ops, 0x4C5554, basis, 0, 0);
    (void)snd_call(ops, 0x4C5624, offset, 0, 0);
    return (int32_t)rd32((const uint8_t *)(uintptr_t)rd32(node + 8));
}

/* 0x4F3858 only loads AL. 0x46E010 uses XOR AH, AH before
 * storing the byte, while 0x46E008 leaves all of EAX intact. */
int32_t ow_input_pause_key(int32_t eax, const uint8_t *key)
{
    return (int32_t)(((uint32_t)eax & 0xFFFFFF00u) | *key);
}

int32_t ow_player_setup_flag(int32_t eax, uint8_t *flag, int enabled)
{
    *flag = (uint8_t)enabled;
    return enabled ? eax : (int32_t)((uint32_t)eax & 0xFFFF00FFu);
}

/* 0x46E4C0 uses 32-bit address arithmetic and no index clamp. */
int32_t ow_player_body(int32_t index, uint32_t base)
{
    return (int32_t)(base + 0x48E4u * (uint32_t)index + 0x44u);
}

/* 0x484E94. Clear the pause byte before sampling time. The
 * accumulated objective time is independent of this baseline. */
int32_t ow_triggers_resume(uint8_t *paused, int32_t *baseline,
                           const ow_sound_ops *ops)
{
    *paused = 0;
    *baseline = snd_call(ops, 0x4CC318, 0, 0, 0);
    return *baseline;
}

/* 0x4DB2D8 returns the previous field in both EAX and EDX. */
uint64_t ow_session_exchange(uint8_t *session, int32_t value)
{
    uint32_t old = rd32(session + 0x2978);
    wr32(session, 0x2978, value);
    return selector_pair(old, old);
}

/* 0x4DF30C. Save the previous buffer index before selecting the
 * current one. The tick getter defines AX, then CWDE sign extends. */
int32_t ow_render_latch_frame(int32_t *previous, int32_t *current,
                              int32_t *ticks, const uint32_t *frame,
                              const int16_t *dt)
{
    *previous = *current;
    *current = (int32_t)(*frame & 1);
    *ticks = ow_frame_dt_ms(dt);
    return *ticks;
}

/* 0x442024. The HUD object begins at player + 0x56C. */
int32_t ow_hud_clear_field(uint8_t *hud)
{
    wr32(hud, 0x14, 0);
    return (int32_t)(uintptr_t)(hud + 8);
}

/* 0x4415A0. The final mov ax,[eax+4] keeps the high word of
 * the first destination address. EDX points at the second owner. */
uint64_t ow_hud_set_triple(uint8_t *hud, int32_t x, int32_t y, int32_t z)
{
    uint8_t *first = hud + 0x24BC;
    uint8_t *owner = hud + 0x33AC;
    psf_wr16(first, 0, (uint16_t)x);
    psf_wr16(first, 2, (uint16_t)y);
    psf_wr16(first, 4, (uint16_t)z);
    memcpy(owner + 0x96C, first, 6);
    return selector_pair(((uint32_t)(uintptr_t)first & 0xFFFF0000u) |
                         (uint16_t)z, (uint32_t)(uintptr_t)owner);
}

/* 0x472594, 0x4725CC, 0x472600 and 0x4726A0 share the same
 * eight-record scan. Inactive slots replace only AL. The longer
 * 0x471B9C path reads each local player's words after 0x474354. */
int32_t ow_local_hud_pass(int32_t incoming, uint8_t *players, uint32_t target,
                          const ow_sound_ops *ops)
{
    int32_t result = incoming;
    int i;
    for (i = 0; i < 8; ++i) {
        uint8_t *p = players + i * 0x48E4;
        uint8_t *hud = p + 0x56C;
        if (!p[0x10]) {
            result = (int32_t)((uint32_t)result & ~255u);
            continue;
        }
        result = (int32_t)rd32(p);
        if (result)
            continue;
        if (target == 0x471B9C) {
            int16_t dt = (int16_t)snd_call(ops, 0x4CC53C, 0, 0, 0);
            (void)pl_va(ops, 0x474354, (int32_t)(uintptr_t)p, dt,
                        i * 0x48E4, 0x32);
            result = (int32_t)(uint32_t)ow_hud_set_triple(hud,
                         (int16_t)psf_rd16(p, 0x2A4),
                         (int16_t)psf_rd16(p, 0x2A6),
                         (int16_t)psf_rd16(p, 0x2A8));
        } else if (target == 0x442024) {
            result = ow_hud_clear_field(hud);
        } else {
            result = snd_call(ops, target, (int32_t)(uintptr_t)hud,
                              (int32_t)(uintptr_t)p,
                              (int32_t)(uintptr_t)(players + 8 * 0x48E4));
        }
    }
    return result;
}

/* 0x4ADFEC is a direct jump to 0x471B9C. */
int32_t ow_local_hud_refresh(int32_t incoming, uint8_t *players,
                             const ow_sound_ops *ops)
{
    return ow_local_hud_pass(incoming, players, 0x471B9C, ops);
}

/* 0x4ADDCC. Both endpoints must lie inside the horizontal bounds.
 * The first and last scanlines are excluded vertically. */
int32_t ow_hud_view_packets(int32_t index, uint8_t *packets, uint8_t *view,
                            const ow_sound_ops *ops)
{
    const uint8_t *r = (const uint8_t *)(uintptr_t)(uint32_t)
                       snd_call(ops, 0x4E0704, index, 0, 0);
    int32_t x = (int16_t)psf_rd16(r, 0);
    int32_t y = (int16_t)psf_rd16(r, 2);
    int32_t w = (int16_t)psf_rd16(r, 4);
    int32_t h = (int16_t)psf_rd16(r, 6);
    int32_t result = (int16_t)(y + h / 2);
    int i;

    psf_wr16(view, 0, (uint16_t)w);
    psf_wr16(view, 2, (uint16_t)h);
    wr32(view, 4, (int16_t)(x + w / 2));
    wr32(view, 8, result);
    psf_wr16(view, 12, (uint16_t)x);
    psf_wr16(view, 14, (uint16_t)(x + w - 1));
    psf_wr16(view, 16, (uint16_t)y);
    psf_wr16(view, 18, (uint16_t)(y + h - 1));

    /* The single 64-byte packet bank ends at the view block.
     * Both callers set EAX=0. Reject a negative index as well. */
    if (index != 0)
        return result;
    for (i = 0; i < 4; ++i) {
        uint8_t *p = packets + i * 16;
        int left = (int16_t)psf_rd16(view, 12);
        int right = (int16_t)psf_rd16(view, 14);
        int top = (int16_t)psf_rd16(view, 16);
        int bottom = (int16_t)psf_rd16(view, 18);
        int x0 = (int16_t)psf_rd16(p, 8);
        int x1 = (int16_t)psf_rd16(p, 12);
        int y0 = (int16_t)psf_rd16(p, 10);
        int y1 = (int16_t)psf_rd16(p, 14);
        result = (int32_t)(uintptr_t)p;
        if (x0 >= left && x1 >= left && x0 <= right && x1 <= right &&
            y0 > top && y1 > top && y0 < bottom && y1 < bottom)
            result = snd_call(ops, 0x4F32C4, result,
                              i == 3 ? y0 : (int32_t)(uintptr_t)packets, 0);
    }
    return result;
}

/* 0x4AE960 and 0x4AEB88 use fields relative to 0xF89C48.
 * The five position records at 0xF8C240..0xF8C290 and the pair
 * at 0xF8C2A0 share the position buffer at 0xFA2730. */
static int32_t sound_position_event(uint8_t *request, uint8_t *pos,
                                    const uint8_t *xyz, uint8_t active,
                                    const int32_t *device,
                                    const ow_sound_ops *ops)
{
    int32_t id;
    if (active) {
        wr32(request, 0x28, (uint32_t)(uintptr_t)pos);
        memcpy(pos, xyz, 12);
        (void)snd_call(ops, 0x4AE6B4, 0, 0, 0);
        /* 0x4AE6CE and 0x4AE92C both leave zero in EAX. */
        return 0;
    }
    if (!snd_call(ops, 0x4D03CC, *device, 0, 0))
        return 0;
    id = (int32_t)rd32(request);
    if (id == -1)
        return id;
    return snd_call(ops, 0x4CD044, id, 0, 0);
}

/* 0x4AEB88. A stop for sound 0x38 keeps the previously staged key. */
int32_t ow_sound_frame_38(uint8_t *fields, uint8_t *request, uint8_t *pos,
                          const int32_t *device, const ow_sound_ops *ops)
{
    uint8_t active = fields[0x23D0];
    int32_t result;
    wr32(request, 0, 0x38);
    if (active)
        wr32(request, 4, 1);
    result = sound_position_event(request, pos, fields + 0x23C4, active,
                                  device, ops);
    fields[0x23D0] = 0;
    wr32(fields, 0x23C0, 0xFFFFFFFFu);
    return result;
}

/* 0x4AF038. Slot 1 at 0xF8C250 is deliberately skipped. */
int32_t ow_sound_frame_positions(uint8_t *fields, uint8_t *request, uint8_t *pos,
                                 const int32_t *device, const ow_sound_ops *ops)
{
    static const uint8_t ids[] = { 0x56, 0x51, 0x75, 0x55, 0x57 };
    int32_t result = 0;
    int i;
    for (i = 0; i < 5; ++i) {
        const uint8_t *xyz = fields + 0x25F8 + (i ? i + 1 : 0) * 16;
        wr32(request, 4, 1);
        wr32(request, 0, ids[i]);
        result = sound_position_event(request, pos, xyz, xyz[12], device, ops);
    }
    return result;
}

int32_t ow_sound_frame(int32_t state, uint8_t *fields, uint8_t *request,
                       uint8_t *pos, const int32_t *device, const ow_sound_ops *ops)
{
    const uint8_t *offset;
    int32_t result;
    int i;
    if (!snd_call(ops, 0x4D03CC, *device, 0, 0))
        return 0;
    offset = (const uint8_t *)(uintptr_t)(uint32_t)
             snd_call(ops, 0x4E1D00, 0, 0, 0);
    for (i = 0; i < 3; ++i)
        wr32(fields, 0x2670 + 4 * i, 0u - rd32(offset + 4 * i));
    ow_sound_frame_38(fields, request, pos, device, ops);
    (void)snd_call(ops, 0x4AF288, state, 0, 0);
    ow_sound_frame_positions(fields, request, pos, device, ops);
    for (i = 0; i < 2; ++i) {
        wr32(request, 0, 0x6F);
        wr32(request, 4, i);
        (void)sound_position_event(request, pos, fields + 0x2658 + 12 * i,
                                   fields[0x25F4 + i], device, ops);
    }
    result = snd_call(ops, 0x4B3BA0, state, 0, 0);
    if (fields[0x25F2])
        result = snd_call(ops, 0x4B5008, state, 0, 0);

    /* 0x4AEAB0, 0x4AEACB, 0x4AEAE3 each sample AX independently. */
    for (i = 0; i < 3; ++i) {
        result = (int16_t)snd_call(ops, 0x4CC53C, result, 0, 0);
        wr32(fields, 4 * i, rd32(fields + 4 * i) + (uint32_t)result);
    }
    for (i = 0; i < 6; ++i)
        fields[0x2604 + 16 * i] = 0;
    fields[0x25F4] = fields[0x25F5] = 0;
    wr32(fields, 0x38, 0);
    memset(fields + 0x2689, 0, 6);
    fields[0x25F0] = fields[0x25F1] = 0;
    memset(fields + 0x24, 0, 3);
    fields[0x2A] = 0;
    wr32(fields, 0x257C, 0xFFFFFFFFu);
    return snd_call(ops, 0x4CD22C, result, 0, 0);
}

/* 0x433B18..0x433D9B. The twenty impact particles at 0x64A950
 * use signed lifetime at +0x1C as their only allocation marker. */
enum { IMPACT_COUNT = 20, IMPACT_STRIDE = 0x24 };

int32_t ow_impact_reset(uint8_t *pool)
{
    int i;
    for (i = 0; i < IMPACT_COUNT; ++i)
        wr32(pool + i * IMPACT_STRIDE, 0x1C, 0);
    return IMPACT_COUNT * IMPACT_STRIDE;
}

/* 0x433B30. The spawn loop repeats this scan inline at 0x433BCC. */
int32_t ow_impact_first_free(const uint8_t *pool)
{
    int i;
    for (i = 0; i < IMPACT_COUNT; ++i)
        if ((int32_t)rd32(pool + i * IMPACT_STRIDE + 0x1C) <= 0)
            return i;
    return -1;
}

uint64_t ow_impact_spawn(int32_t count, int32_t type, const uint8_t *xyz,
                         uint8_t *pool, const ow_sound_ops *ops)
{
    int32_t n, slot, axis;
    uint32_t eax = (uint32_t)count, edx = (uint32_t)type;
    uint8_t *p;
    for (n = 0; n < count; ++n) {
        slot = ow_impact_first_free(pool);
        if (slot < 0)
            return selector_pair(IMPACT_COUNT * IMPACT_STRIDE, 0xFFFFFFFFu);
        p = pool + slot * IMPACT_STRIDE;
        edx = (uint32_t)(uintptr_t)p;
        p[0x18] = 0;
        wr32(p, 0x1C, 60);
        for (axis = 0; axis < 3; ++axis)
            wr32(p, axis * 4, rd32(xyz + axis * 4));
        for (axis = 0; axis < 3; ++axis) {
            eax = (uint32_t)snd_call(ops, 0x4C65D9, 0, 0, 0) & 63u;
            eax = axis == 2 ? eax + 32u : eax - 32u;
            wr32(p, 0x0C + axis * 4, eax);
        }
        wr32(p, 0x20, (uint32_t)type);
    }
    return selector_pair(eax, edx);
}

/* 0x433BE8. Advance position once per update. Only gravity and
 * lifetime use the clamped tick count. The frame advances even
 * when this step expires the particle. */
int32_t ow_impact_step(int32_t incoming, uint8_t *pool, const uint8_t *types,
                       const ow_sound_ops *ops)
{
    uint16_t raw = (uint16_t)snd_call(ops, 0x4CC53C, incoming, 0, 0);
    int32_t dt = (int16_t)raw;
    int32_t result = (int32_t)(((uint32_t)incoming & 0xFFFF0000u) | raw);
    int i, axis;
    if (dt < 2)
        dt = 2;
    for (i = 0; i < IMPACT_COUNT; ++i) {
        uint8_t *p = pool + i * IMPACT_STRIDE;
        int32_t life = (int32_t)rd32(p + 0x1C);
        uint32_t vz;
        if (life <= 0)
            continue;
        for (axis = 0; axis < 3; ++axis)
            wr32(p, axis * 4, rd32(p + axis * 4)
                 + rd32(p + 0x0C + axis * 4));
        vz = rd32(p + 0x14) - 2u * dt;
        if ((int32_t)rd32(p + 8) <= 0 && (int32_t)vz < 0)
            vz = (uint32_t)((int32_t)(0u - vz) / 2);
        wr32(p, 0x14, vz);
        wr32(p, 0x1C, (uint32_t)(life - dt));
        ++p[0x18];
        result = (int8_t)types[8u * rd32(p + 0x20) + 4];
        if (p[0x18] >= result)
            p[0x18] = 0;
    }
    return result;
}

/* 0x433CA0. Build the type-5 packet once (0x4D49F3), zeroing
 * unspecified stack bytes. Size is vector 1, position vector 0.
 * Keep UVs across submissions when the next frame table is null. */
uint64_t ow_impact_draw(int32_t renderer, const uint8_t *pool,
                        const uint8_t *types, const ow_sound_ops *ops)
{
    uint8_t packet[0x74] = { 4, 1, 0x1D, 0x0B };
    uint32_t result = 0;
    int i;
    wr32(packet, 0x10, 16);
    wr32(packet, 0x14, 16);
    wr32(packet, 0x34, 0x17800000u);
    packet[0x3A] = 0x3F;
    packet[0x3F] = 0x2C;
    for (i = 0; i < IMPACT_COUNT; ++i) {
        const uint8_t *p = pool + i * IMPACT_STRIDE;
        const uint8_t *frame;
        uint32_t base;
        int32_t ecx;
        result = (uint32_t)(uintptr_t)p;
        if ((int32_t)rd32(p + 0x1C) <= 0)
            continue;
        base = rd32(types + 8u * rd32(p + 0x20));
        memcpy(packet + 4, p, 12);
        ecx = (int32_t)rd32(p + 4);
        if (base) {
            uint16_t u, v, right, bottom;
            frame = (const uint8_t *)(uintptr_t)base + 8 * p[0x18];
            u = frame[0];
            v = frame[1];
            right = (uint16_t)(u + frame[2]);
            bottom = (uint16_t)(v + frame[3]);
            psf_wr16(packet, 0x40, u);
            psf_wr16(packet, 0x42, v);
            psf_wr16(packet, 0x44, right);
            psf_wr16(packet, 0x46, v);
            psf_wr16(packet, 0x48, right);
            psf_wr16(packet, 0x4A, bottom);
            psf_wr16(packet, 0x4C, u);
            psf_wr16(packet, 0x4E, bottom);
            psf_wr16(packet, 0x50, psf_rd16(frame, 4));
            ecx = frame[3];
        } else {
            psf_wr16(packet, 0x50, 0);
        }
        result = (uint32_t)pl_va(ops, 0x4D4E18, renderer,
                                 (int32_t)(uintptr_t)packet, 5, ecx);
    }
    return selector_pair(result, (uint32_t)(uintptr_t)
                         (pool + IMPACT_COUNT * IMPACT_STRIDE));
}

/* 0x4169B8. Publish the old frame first. The descriptor may alias
 * the track, so read the mode, count and cursor after the selector.
 * The four table cases retain its EDX, the default replaces it. */
uint64_t ow_track_step(uint8_t *frame, int32_t delta, uint8_t *rows)
{
    uint64_t selected = ow_selector_set(rows, (int32_t)rd32(frame + 0x18),
                                        (int32_t)rd32(frame + 4),
                                        (int32_t)rd32(frame + 0x10));
    uint32_t edx = (uint32_t)(selected >> 32);
    uint32_t mode = rd32(frame);
    uint32_t cursor = rd32(frame + 0x10);
    int32_t last = (int32_t)(rd32(frame + 0x0C) - 1u);
    int32_t next;

    if (mode == 1 || mode == 3) {
        next = (int32_t)(cursor - (uint32_t)delta);
        if (next < 0)
            next = mode == 1 ? last : 0;
        wr32(frame, 0x10, (uint32_t)next);
        return selector_pair(mode, edx);
    }
    next = (int32_t)(cursor + (uint32_t)delta);
    if (mode == 2) {
        wr32(frame, 0x10, (uint32_t)(next > last ? last : next));
        return selector_pair((uint32_t)next, edx);
    }
    if (mode != 0)
        edx = (uint32_t)next;
    wr32(frame, 0x10, next > last ? 0u : (uint32_t)next);
    return selector_pair((uint32_t)last, edx);
}

/* 0x416BBC. The constructor at 0x416A60 allocates ten tracks.
 * Only the first eight have entries in the table at 0x416B9C.
 * The read of the frame counter at 0x416BD0 has no consumers. */
int32_t ow_track_update(uint8_t *state, uint8_t *rows)
{
    uint32_t pending, active, row;
    uint8_t *frame;
    const uint8_t *owner;
    int32_t delta = 1;
    if (rd32(state + 0x14C) == 0xFFFFFFFFu)
        return (int32_t)(uintptr_t)state;
    pending = rd32(state + 0x150);
    if (pending != 0xFFFFFFFFu) {
        wr32(state, 0x14C, pending);
        if (pending < 10)
            wr32(state, 0x18 + 0x1C * pending, 0);
        wr32(state, 0x150, 0xFFFFFFFFu);
    }
    (void)ow_selector_set(rows, (int32_t)rd32(state),
                         (int32_t)rd32(state + 4), (int32_t)rd32(state + 0x14C));
    active = rd32(state + 0x14C);
    if (active > 7)
        return (int32_t)active;
    frame = state + 8 + 0x1C * active;
    row = rd32(frame + 0x18);
    switch (active) {
    case 0:
    case 5:
        wr32(frame, 0, active == 5 && row == 33 ? 2 : 0);
        break;
    case 1:
    case 2: {
        int32_t speed, magnitude, threshold;
        owner = (const uint8_t *)(uintptr_t)rd32(state + 0x154);
        if (row == 33)
            wr32(frame, 0, active == 1 ? 2 : 0);
        else
            wr32(frame, 0, (int32_t)rd32(owner + 4) < 0);
        speed = (int32_t)rd32(owner + 4);
        threshold = (int32_t)rd32(state + 0x120 + 4 * active);
        /* The signed comparison at 0x416D0D sees wrapped abs(INT_MIN).
         * It also skips INT_MIN / -1. Keep step one for a zero divisor. */
        magnitude = speed < 0 ? (int32_t)(0u - (uint32_t)speed) : speed;
        if (threshold != 0 && magnitude >= threshold) {
            delta = speed / threshold;
            if (delta < 0)
                delta = (int32_t)(0u - (uint32_t)delta);
        }
        break;
    }
    case 3:
        owner = (const uint8_t *)(uintptr_t)rd32(state + 0x154);
        wr32(frame, 0, (int16_t)psf_rd16(owner, 0x40) < 0);
        break;
    default:
        wr32(frame, 0, row == 2 || row == 8 || row == 13 || row == 4 ? 0 : 2);
        break;
    }
    return (int32_t)(uint32_t)ow_track_step(frame, delta, rows);
}

/* 0x448730. Slot 7 tail-calls the embedded track update. */
int32_t ow_dispatch_object_track(uint8_t *obj, uint8_t *rows)
{
    uint8_t *component = (uint8_t *)(uintptr_t)rd32(obj + 0x188);
    return ow_track_update(component + 0x174, rows);
}

/* 0x453540. The return value is 1 even when clearing the flag. */
int32_t ow_object_frame_flag(uint8_t *obj, int32_t value)
{
    wr32(obj, 0x40, (uint32_t)value);
    return 1;
}

/* 0x432704, slot 7 of the table at 0x525D60. */
int32_t ow_dispatch_object_frame(uint8_t *obj, uint8_t *rows,
                                 uint8_t *request, uint8_t *pos,
                                 const ow_sound_ops *ops)
{
    int16_t angles[3];
    int32_t row, selection;
    uint32_t result;
    const uint8_t *child, *frame;
    uint8_t current;
    size_t i;

    psf_wr16(obj, 0x160, 200);
    if ((int16_t)psf_rd16(obj, 0x20) < 1) {
        obj[0x3A] = 1;
        return ow_object_frame_flag(obj, 1);
    }
    ow_object_frame_flag(obj, 0);
    memcpy(angles, (const void *)(uintptr_t)rd32(obj + 0xDC), sizeof angles);
    ow_angles_wrap_i16(angles);
    selection = angles[0] >= 0x71 && angles[0] <= 0x400 ? 2 : 1;
    row = (int16_t)psf_rd16(obj, 0x148);
    result = (uint32_t)ow_selector_set(rows, row, 1, selection);
    if (!rd32(obj + 4))
        return (int32_t)result;

    /* 0x4327BA always reads (5,1), even if the preceding selection
     * targeted another row or the child rejected the new value. */
    child = (const uint8_t *)(uintptr_t)(uint32_t)ow_selector_child(rows, 5, 1);
    frame = (const uint8_t *)(uintptr_t)rd32(child + 0x14);
    current = frame[0x0C];
    if (child[7] == 1 &&
        ((current == 1 && rd32(obj + 0x200) != 1) ||
         (rd32(obj + 0x204) == 2 && current >= 1 && current <= 5))) {
        request[0x30] |= 0x20;
        wr32(request, 0, 0x6B);
        wr32(request, 0x28, (uint32_t)(uintptr_t)pos);
        for (i = 0; i < 12; i += 4)
            wr32(pos, i, rd32(obj + 0x24 + i));
        (void)pl_va(ops, 0x4AE6B4, 0, (int32_t)(uintptr_t)frame,
                    (int32_t)(uintptr_t)child, (int32_t)(uintptr_t)obj);
    }
    /* 0x432845 reloads both bytes through the saved pointers. */
    wr32(obj, 0x200, frame[0x0C]);
    result = child[7];
    wr32(obj, 0x204, result);
    return (int32_t)result;
}

/* startup_callback (0x44425C) - see header. */
int32_t ow_startup_callback(int32_t code, int32_t ebx, int32_t ecx,
                             const ow_sound_ops *ops)
{
    ow_cb_args a;
    int32_t d = (int32_t)((uint32_t)code - 1u);
    memset(&a, 0, sizeof a);
    a.edx = d;
    a.ebx = ebx;
    a.ecx = ecx;
    if (d < 0x1F4) {
        a.eax = code;
        return ops->call_regs(0x452100, &a);
    } else if (d < 0x3E8) {
        a.eax = code - 0x1F5;
        return ops->call_regs(0x474640, &a);
    }
    return code;
}

/* Source selectors 1, 2, and 4 read consecutive bytes. An unknown
 * selector receives AL=2 without losing the upper bits (0x4CD8B1). */
int32_t ow_input_device_status(int32_t source, const uint8_t flags[3])
{
    switch (source) {
    case 1: return flags[0];
    case 2: return flags[1];
    case 4: return flags[2];
    default: return (int32_t)(((uint32_t)source & ~255u) | 2u);
    }
}

/* 0x4DD09C marks a merged key independently of the raw banks. */
int32_t ow_input_key_set(int32_t key, uint8_t *merged)
{
    key = (uint8_t)key;
    merged[key] = 1;
    return key;
}

/* The block begins at 0x12B242C. Two 256-byte raw banks precede
 * the merged keys. 0x4DD3F4 clears only one byte at +0x300 and
 * the four dwords at +0x400. It also returns EAX with AH cleared. */
int32_t ow_input_reset_events(int32_t eax, uint8_t *block)
{
    block[0x300] = 0;
    memset(block + 0x400, 0, 16);
    return (int32_t)((uint32_t)eax & ~0xFF00u);
}

/* Like 0x4F7D70, each fill leaves its destination in EAX. */
int32_t ow_input_reset_merged(uint8_t *block)
{
    memset(block + 0x200, 0, 0x100);
    return ow_input_reset_events((int32_t)(uintptr_t)(block + 0x200), block);
}

int32_t ow_input_reset_banks(int32_t eax, uint8_t *block, int32_t mode,
                             const ow_sound_ops *ops)
{
    /* 0x4DD008 selects the mode once before any callbacks. */
    if (mode == 3)
        (void)snd_call(ops, 0x4DCBEC, eax, mode, 0);
    else if (mode == 2)
        (void)snd_call(ops, 0x4D98D4, eax, mode, 0);
    if (mode == 1 || mode == 2 || mode == 3) {
        memset(block + 0x100, 0, 0x100);
        eax = (int32_t)(uintptr_t)(block + 0x100);
    }
    if (mode == 0 || mode == 3) {
        memset(block, 0, 0x100);
        eax = (int32_t)(uintptr_t)block;
    }
    return ow_input_reset_events(eax, block);
}

/* 0x4DD090 reads one byte of the merged table at 0x12B262C. */
int32_t ow_input_key_read(int32_t key, const uint8_t *merged)
{
    return merged[(uint8_t)key];
}

/* 0x4DD108 clears the selected raw banks at 0x12B242C and
 * 0x12B252C. Only recognized modes mask the returned EAX. */
int32_t ow_input_key_clear(int32_t key, int32_t *mode,
                           uint8_t *raw0, uint8_t *raw1)
{
    int32_t selected = *mode; /* 0x52D204 */
    if ((uint32_t)selected <= 3u) {
        key = (uint8_t)key;
        if (selected != 0)
            raw1[key] = 0;
        if (selected == 0 || selected == 3)
            raw0[key] = 0;
    }
    *mode = selected;
    return key;
}

/* 0x4D9270 builds nodes as a signed action followed by 128
 * links. 0x4D939C uses all eight bits of AL for the offset, so
 * a lookup can reach the next node in the contiguous pool.
 * Treat out-of-pool reads and invalid links as missing edges. */
static const uint8_t *seq_node(const ow_input_sequence_globals *g,
                               uint32_t addr)
{
    uint32_t off = addr - g->base;
    if (!addr || off >= g->size || off % 0x204u != 0)
        return NULL;
    return g->nodes + off;
}

static uint32_t seq_edge(const ow_input_sequence_globals *g,
                         uint32_t addr, uint32_t offset)
{
    const uint8_t *p = seq_node(g, addr);
    uint32_t child;
    if (!p || offset + 4 > g->size - (addr - g->base))
        return 0;
    child = rd32(p + offset);
    return seq_node(g, child) ? child : 0;
}

/* At 0x12B2094: callback, start, end, elapsed, average, depth,
 * current node and root. Terminal paths reload the root after
 * dispatch. A restart on the same input skips the timing test. */
int32_t ow_input_sequence(int32_t eax, const ow_input_sequence_globals *g)
{
    uint8_t *s = g->state;
    uint32_t current = rd32(s + 0x18);
    uint32_t offset = 4u + 4u * (uint8_t)eax;
    uint32_t child, now, elapsed, fn;
    int32_t action, depth, average;
    const uint8_t *p;

    if (!current)
        return eax;
    if (current == rd32(s + 0x1C)) {
        now = (uint32_t)g->tick();
        wr32(s, 4, now);
        wr32(s, 0x14, 0);
    }
    child = seq_edge(g, rd32(s + 0x18), offset);
    if (child) {
        wr32(s, 0x18, child);
        wr32(s, 0x14, rd32(s + 0x14) + 1u);
        if ((int32_t)rd32(seq_node(g, child)) < 0)
            return (int32_t)child;
        now = (uint32_t)g->tick();
        elapsed = now - rd32(s + 4);
        wr32(s, 8, now);
        wr32(s, 0x0C, elapsed);
        depth = (int32_t)rd32(s + 0x14);
        /* The game divides the wrapped difference as signed.
         * A valid traversal always has positive depth. */
        average = depth > 0 ? (int32_t)elapsed / depth : 500;
        wr32(s, 0x10, (uint32_t)average);
        fn = rd32(s);
        if (fn && average < 500) {
            p = seq_node(g, rd32(s + 0x18));
            if (p)
                g->notify(fn, (int32_t)rd32(p));
        }
    } else {
        current = rd32(s + 0x1C);
        child = seq_edge(g, current, offset);
        wr32(s, 0x18, current);
        if (!child)
            return (int32_t)current;
        now = (uint32_t)g->tick();
        wr32(s, 4, now);
        wr32(s, 0x18, child);
        action = (int32_t)rd32(seq_node(g, child));
        wr32(s, 0x14, 1);
        if (action < 0)
            return (int32_t)now; /* 0x4D947E retains timeGetTime */
        fn = rd32(s);
        if (fn)
            g->notify(fn, action);
    }
    current = rd32(s + 0x1C);
    wr32(s, 0x18, current);
    return (int32_t)current;
}

/* Both readers sample the left/right Shift, Alt and Control pairs.
 * The immediate reader leaves 256 in EAX when Alt is down and zero
 * otherwise. The buffered reader leaves 256. On a new Caps Lock
 * press the immediate reader returns the complemented dword and
 * the buffered reader returns one. */
static int32_t key_modifiers(uint8_t *state, const uint8_t *keys, int buffered)
{
    int alt = keys[0x38] || keys[0xB8];
    wr32(state, 0x08, keys[0x2A] || keys[0x36]);
    wr32(state, 0x0C, alt);
    wr32(state, 0x10, keys[0x1D] || keys[0x9D]);
    if (!keys[0x3A]) {
        wr32(state, 0x18, 0);
    } else if (rd32(state + 0x18) != 1) {
        uint32_t caps = ~rd32(state + 0x14);
        wr32(state, 0x18, 1);
        wr32(state, 0x14, caps);
        return buffered ? 1 : (int32_t)caps;
    }
    return buffered || alt ? 256 : 0;
}

static int32_t key_reacquire(int32_t hr, uint8_t *state, void *device,
                              const ow_key_ops *ops)
{
    if ((uint32_t)hr == 0x8007001Eu || (uint32_t)hr == 0x8007000Cu) {
        wr32(state, 0, 0);
        if (device) {
            hr = ops->acquire(device);
            wr32(state, 0, hr == 0);
        }
    }
    return hr;
}

int32_t ow_input_read_keys(uint8_t *state, void *const *slot,
                           const ow_key_ops *ops)
{
    uint8_t *keys = state + 0x20;
    int32_t hr = ops->state(*slot, 256, keys);
    unsigned i;
    if (hr)
        return key_reacquire(hr, state, *slot, ops);
    for (i = 0; i < 256; ++i)
        if (keys[i] & 0x80)
            keys[i] = 1;
    return key_modifiers(state, keys, 0);
}

/* 0x4DCBEC appends all presses but only the two Shift releases.
 * The count at 0x12B282C keeps advancing when the ring wraps.
 * Both indices are committed before the sequence callback, which
 * can change them for the next event. */
static void key_enqueue(uint8_t *state, uint8_t scan)
{
    uint32_t head = rd32(state + 0x424);
    uint32_t tail = rd32(state + 0x42C);
    state[0x320 + (uint8_t)tail] = scan;
    wr32(state, 0x420, rd32(state + 0x420) + 1u);
    tail = (tail + 1) & 255u;
    if (tail == head)
        head = (head + 1) & 255u;
    wr32(state, 0x42C, tail);
    wr32(state, 0x424, head);
}

int32_t ow_input_read_events(uint8_t *state, void *const *slot,
                             const uint32_t *limit, const ow_key_ops *ops)
{
    uint32_t events[10 * 4]; /* 0xA0 bytes, 0x10 per record */
    uint8_t *keys = state + 0x120;
    uint32_t i;
    if (rd32(state + 0x1C) == 1)
        wr32(state, 0x1C, 0);
    for (;;) {
        uint32_t count = *limit > 10 ? 10 : *limit;
        int32_t hr = ops->events(*slot, events, &count);
        if (hr != 0 && hr != 1) {
            (void)key_reacquire(hr, state, *slot, ops);
            break;
        }
        if (hr == 1)
            wr32(state, 0x1C, 1);
        if (!count)
            break;
        for (i = 0; i < count && i < 10; ++i) {
            uint32_t scan = events[i * 4];
            if (scan >= 256)
                continue;
            if (events[i * 4 + 1] & 0x80u) {
                keys[scan] = 0x80;
                key_enqueue(state, (uint8_t)scan);
                (void)ops->sequence((int32_t)scan);
            } else {
                if (scan == 0x2A || scan == 0x36)
                    key_enqueue(state, (uint8_t)scan);
                keys[scan] = keys[scan] == 0x80 ? 1 : 0;
            }
        }
    }
    for (i = 0; i < 256; ++i)
        if (keys[i] & 0x80)
            keys[i] = 0x80;
    return key_modifiers(state, keys, 1);
}

/* The pool ends at [0x12B2090], the allocation count. The
 * builder never resets this count or the interpreter's timers. */
static uint32_t tree_new_node(uint8_t *block, uint32_t base, uint32_t *used)
{
    uint32_t off = *used * 0x204u;
    uint32_t addr = base + off;
    ++*used;
    wr32(block, 0x201FC, *used);
    if (addr) {
        wr32(block, off, ~0u);
        memset(block + off + 4, 0, 0x200);
    }
    return addr;
}

/* 0x4D9270 through 0x4D939B. A zero byte consumes the next byte
 * as an unsigned action, even if this path was already assigned.
 * Guard exhausted pools, malformed lengths and out-of-node slots
 * instead of accessing storage beyond the table or the arena. */
int32_t ow_input_tree_build(const uint8_t *stream, int32_t length,
                            uint32_t callback, uint8_t *block, uint32_t base)
{
    uint8_t *s = block + 0x20200;
    uint32_t used = rd32(block + 0x201FC);
    uint32_t root, current, index, link, child;
    int32_t i = 0, actions = 0;

    wr32(s, 0, callback);
    if (used >= 255u)
        return 0;
    root = tree_new_node(block, base, &used);
    wr32(s, 0x1C, root);
    if (!root)
        return 0;
    current = root;
    while (stream && i < length) {
        index = stream[i++];
        if (!index) {
            if (i == length)
                break;
            wr32(block, current - base, stream[i++]);
            current = root;
            actions++;
            continue;
        }
        if (index >= 128u)
            break;
        link = current - base + 4u + index * 4u;
        child = rd32(block + link);
        if (!child) {
            if (used >= 255u)
                break;
            child = tree_new_node(block, base, &used);
            wr32(block, link, child);
            /* At 0x4D9352 the last node is linked, then parsing
             * stops before any following action can be consumed. */
            if (!child || used >= 255u)
                break;
        }
        current = child;
    }
    wr32(s, 0x18, root);
    return actions;
}

/* 0x42018C and 0x4201A4 duplicate the two loops at 0x41EF19.
 * Neither touches the intervening flags starting at 0x647488. */
int32_t ow_action_flags_reset(uint8_t *flags)
{
    memset(flags, 0, 0x70);
    return 0x70;
}

int32_t ow_action_flags_reset_extra(uint8_t *flags)
{
    memset(flags + 0xF4, 0, 0x14);
    return 0x84;
}

/* 0x4201C0 returns the unmodified index. 0x4201CC saves the
 * index before replacing EAX with (EDX != 0). */
int32_t ow_action_flag_enable(int32_t index, uint8_t *flags)
{
    wr32(flags, (uint32_t)index * 4u, 1);
    return index;
}

int32_t ow_action_flag_set(int32_t index, int32_t value, uint8_t *flags)
{
    int32_t enabled = value != 0;
    wr32(flags, (uint32_t)index * 4u, (uint32_t)enabled);
    return enabled;
}

/* 0x420254 reads a full dword for three unsigned ranges. */
int32_t ow_action_flag_get(int32_t index, const uint8_t *flags)
{
    uint32_t id = (uint32_t)index;
    if (id <= 12u || (id >= 20u && id <= 24u) ||
        (id >= 28u && id <= 32u))
        return (int32_t)rd32(flags + id * 4u);
    return 0;
}

/* 0x420280 stores and returns EAX verbatim. */
int32_t ow_action_gate_set(int32_t value, uint8_t *gate)
{
    wr32(gate, 0, (uint32_t)value);
    return value;
}

/* 0x41EF00 ignores the builder result. Its second loop continues
 * with EAX=0x70, so the five dwords begin at 0x64750C. */
int32_t ow_input_tree_init(uint8_t *flags, uint32_t stream,
                           uint32_t callback, const ow_sound_ops *ops)
{
    (void)snd_call(ops, 0x4D9270, (int32_t)stream, 0x140, (int32_t)callback);
    (void)ow_action_flags_reset(flags);
    (void)ow_action_flags_reset_extra(flags);
    wr32(flags, 0x70, 0);
    wr32(flags, 0, 1);
    return 0x84;
}

/* These three getters each have only four bytes before the next
 * entry. Use them directly in the pump. */
int32_t ow_window_handle(const uint8_t *window)       /* 0x50150C */
{
    return (int32_t)rd32(window);
}

int32_t ow_window_accelerator(const uint8_t *window)  /* 0x501514 */
{
    return (int32_t)rd32(window + 0x0C);
}

int32_t ow_window_active(const uint8_t *window)       /* 0x4F8B58 */
{
    return (int32_t)rd32(window + 0x38);
}

/* 0x4D9978 */
int32_t ow_pump_mode_set(int32_t mode, int32_t *slot)
{
    *slot = mode;
    return mode;
}

/* 0x50017C. Clear the open flag before the first MCI call. The
 * dword at 0x13FB018 is unrelated and must survive both closes. */
int32_t ow_movie_close(int32_t *state, void (*send)(const char *command))
{
    if (!state[3])
        return 0;
    state[3] = 0;
    if (state[1] == 1)
        send("close mov");
    state[0] = state[1] = 0;
    send("close avivideo");
    return 1;
}

/* 0x4D98D4. Snapshot HWND once. The accelerator table and the
 * inactive-window wait condition can change during dispatch. */
int32_t ow_message_pump(const uint8_t *window, const int32_t *mode,
                        int32_t quit_buf, const ow_pump_ops *win,
                        const ow_sound_ops *ops)
{
    int32_t hwnd = ow_window_handle(window);
    int32_t accel;
    /* Define a first empty peek as WM_NULL, wParam zero. The original
     * stack slot is uninitialized. Later empty peeks reuse the MSG. */
    ow_pump_msg msg = { 0 };
    for (;;) {
        if (!win->peek(&msg) && (!*mode || ow_window_active(window)))
            return msg.wparam;
        accel = ow_window_accelerator(window);
        if (msg.message == 0x12) { /* WM_QUIT, then Watcom longjmp */
            (void)snd_call(ops, 0x50017C, accel, 0, accel);
            return snd_call(ops, 0x50BCC3, quit_buf, 1, 0);
        }
        if (accel && win->accelerate(hwnd, accel, &msg))
            continue;
        win->translate(&msg);
        win->dispatch(&msg);
    }
}

/* 0x500522, 0x5005F2 and 0x500696 scale without clamping. */
int32_t ow_movie_volume(int32_t volume, const ow_mci_ops *mci)
{
    char command[0x190];
    mci->format(command, "setaudio mov volume to %i",
                (int32_t)((uint32_t)volume * 10u));
    return mci->cmd(command, NULL, 0, 0);
}

/* 0x50050C. Only forward play pumps messages before notification.
 * The playing flag changes after the command, even on MCI errors. */
int32_t ow_movie_start(int32_t mode, const ow_movie_control *g,
                       const ow_mci_ops *mci, const ow_sound_ops *ops)
{
    int32_t hwnd = ow_window_handle(g->window);
    int32_t r = ow_movie_volume(*g->volume, mci);
    if (mode == 0) {
        r = mci->cmd("pause mov", NULL, 0, 0);
        *g->playing = 0;
    } else if (mode == 1 || mode == 2) {
        if (mode == 1)
            (void)snd_call(ops, 0x4D98D4, r, 0, mode);
        r = mci->cmd(mode == 1 ? "play mov window notify"
                               : "play mov reverse window notify",
                     NULL, 0, hwnd);
        *g->playing = 1;
    }
    return r;
}

/* 0x5005D4 and 0x500678 inline the mode-zero sequence only when
 * playing. Both then select the operation using AX alone. */
int32_t ow_movie_seek(int32_t edge, const ow_movie_control *g,
                      const ow_mci_ops *mci)
{
    if (*g->playing)
        (void)ow_movie_start(0, g, mci, NULL);
    edge = (uint16_t)edge;
    if (edge > 1)
        return edge;
    return mci->cmd(edge ? "seek mov to end" : "seek mov to start",
                    NULL, 0, 0);
}

int32_t ow_movie_step(int32_t direction, const ow_movie_control *g,
                      const ow_mci_ops *mci)
{
    if (*g->playing)
        (void)ow_movie_start(0, g, mci, NULL);
    return mci->cmd((uint16_t)direction == 1 ? "step mov by 1"
                                            : "step mov reverse by 1",
                    NULL, 0, 0);
}

/* 0x50071C returns the raw error when the status query fails. */
int32_t ow_movie_stopped(const ow_mci_ops *mci)
{
    char reply[0x84] = { 0 };
    int32_t r = mci->cmd("status mov mode", reply, 0x80, 0);
    return r ? r : mci->compare(reply, "stopped") == 0;
}

/* 0x5009E8 through 0x500AE8. Drain pending key edges once.
 * Live samples move Escape to the end and give it priority. */
int32_t ow_movie_wait(int32_t allow_skip, int32_t *playing,
                      const uint8_t *window, int32_t (*wait_message)(void),
                      int16_t (*async_key)(int32_t key),
                      const ow_sound_ops *ops)
{
    static const uint8_t initial[] = { 0x20, 0x1B, 0x0D, 1, 4, 2 };
    int32_t result = 0;
    int32_t pressed, r;
    unsigned i;

    r = snd_call(ops, 0x4CDC24, allow_skip, 0, 0);
    (void)snd_call(ops, 0x4CDD80, r, 0, 0);
    for (i = 0; i < sizeof initial; ++i)
        r = async_key(initial[i]);

    while (*playing == 1) {
        r = wait_message();
        if (r != 1)
            continue;
        /* Only the outer loop checks the playback flag. */
        do {
            (void)snd_call(ops, 0x4D98D4, r, 0, 0);
            r = ow_window_active(window);
        } while (!r);
        if (allow_skip != 1)
            continue;

        pressed = async_key(0x20);
        pressed |= async_key(0x0D);
        pressed |= async_key(1);
        pressed |= async_key(4);
        pressed |= async_key(2);
        r = async_key(0x1B);
        if ((r | pressed) & 1) {
            *playing = 0;
            result = (r & 1) ? 2 : 1;
        }
    }
    (void)snd_call(ops, 0x4CDC24, r, 0, 0);
    return result;
}

/* 0x4CDC24. Only the first byte of each eight-byte record is
 * reset. The tail jump at 0x4F37E0 goes to input_reset_merged. */
int32_t ow_input_flush(uint8_t *records, const ow_sound_ops *ops)
{
    int32_t i, r;
    for (i = 0; i < 128; ++i)
        records[i * 8] = 0;
    r = snd_call(ops, 0x4DCFD0, 0x400, 0, 0);
    r = snd_call(ops, 0x4F3AFC, r, 0, 0);
    r = snd_call(ops, 0x4E5D08, r, 0, 0);
    return snd_call(ops, 0x4DD008, r, 0, 0);
}

int32_t ow_movie_scaling(int32_t scale, int32_t *state) /* 0x5001DC */
{
    state[2] = scale;
    return scale;
}

int32_t ow_movie_playing(const int32_t *state) /* 0x5009C4 */
{
    return state[0];
}

int32_t ow_movie_finished(int32_t eax, int32_t *state) /* 0x5009DC */
{
    state[0] = 0;
    return eax;
}

static int32_t movie_call(const ow_sound_ops *ops, uint32_t va,
                          int32_t eax, int32_t edx, int32_t ebx,
                          int32_t ecx, int32_t stack0)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    a.stack[0] = stack0;
    return ops->call_regs(va, &a);
}

static int32_t movie_dimension(const char **p)
{
    uint32_t n = 0;
    while (**p == ' ')
        ++*p;
    while (**p >= '0' && **p <= '9') {
        n = n * 10 + (**p - '0');
        ++*p;
    }
    return (int32_t)n;
}

/* 0x5001E4. Skip the source origin. The original assumes that
 * MCI supplied four fields. Stop at NUL on a missing reply. */
int32_t ow_movie_place(int32_t x, int32_t y, int32_t w, int32_t h,
                       const int32_t *state, const ow_movie_format *fmt,
                       const ow_mci_ops *mci, const ow_sound_ops *ops)
{
    char reply[257] = { 0 }, command[128];
    const char *p = reply;
    int32_t i, sw, sh;
    (void)snd_call(ops, 0x4E72C8, x, y, w);
    (void)snd_call(ops, 0x4E72D4, 0, y, w);
    (void)mci->cmd("where mov source", reply, 256, 0);
    for (i = 0; i < 2; ++i) {
        while (*p == ' ')
            ++p;
        while (*p && *p != ' ')
            ++p;
    }
    sw = movie_dimension(&p);
    sh = movie_dimension(&p);
    if (w == -1)
        w = sw;
    if (h == -1)
        h = sh;
    if (state[2] == 1) {
        w = (int32_t)((uint32_t)w * 2);
        h = (int32_t)((uint32_t)h * 2);
    }
    fmt->place(command, x, y, w, h);
    return mci->cmd(command, NULL, 0, 0);
}

static void movie_drop_alias(int32_t *state, const ow_mci_ops *mci)
{
    if (state[1] == 1)
        (void)mci->cmd("close mov", NULL, 0, 0);
    state[1] = state[0] = 0;
}

/* 0x500340. Try the original name before the search directories.
 * The GOG paths use 300-byte buffers. Skip a failed path join
 * instead of submitting stale stack data to MCI. */
int32_t ow_movie_open(const char *path, int32_t x, int32_t y, int32_t w,
                      int32_t h, const ow_movie_globals *g,
                      const ow_movie_format *fmt, const ow_mci_ops *mci,
                      const ow_sound_ops *ops)
{
    int32_t parent, r, i;
    char full[300], command[400];
    if (g->state[1])
        movie_drop_alias(g->state, mci);
    if (!path)
        return 1;
    for (i = 0; i < (int32_t)sizeof full && path[i]; ++i)
        ;
    if (i == (int32_t)sizeof full)
        return 1;
    parent = ow_window_handle(g->window);
    fmt->open(command, path, parent);
    r = mci->cmd(command, NULL, 0, 0);
    for (i = 0; r && i < g->search->count; ++i) {
        if (movie_call(ops, 0x4CEC10, (int32_t)(uintptr_t)full, sizeof full,
                       (int32_t)(uintptr_t)g->search->dirs[i],
                       (int32_t)(uintptr_t)path, 0))
            continue;
        fmt->open(command, full, parent);
        r = mci->cmd(command, NULL, 0, 0);
    }
    if (r) {
        g->state[1] = 0;
        return 1;
    }
    g->state[1] = 1;
    (void)movie_call(ops, 0x5001E4, x, y, w, h, 0);
    (void)mci->cmd("window mov state show", NULL, 0, 0);
    command[0] = command[256] = 0;
    r = mci->cmd("status mov window handle", command, 256, 0);
    if (!r)
        *g->child = snd_call(ops, 0x4F396B, (int32_t)(uintptr_t)command, 0, 0);
    else {
        fmt->error(r, command, 1);
        (void)movie_call(ops, 0x5023B0, 0, 0, (int32_t)(uintptr_t)command, 0, 2);
        g->state[1] = 0;
    }
    return g->state[1] == 0;
}

/* 0x500764. Bit 0 opens the AVI device, bit 1 runs a movie,
 * bit 2 closes the device, and bit 4 suppresses skipping.
 * A failed play leaves the alias active until a close request. */
int32_t ow_movie_play(const char *path, int32_t x, int32_t y, int32_t w,
                      int32_t h, int32_t flags, const ow_movie_globals *g,
                      const ow_mci_ops *mci, const ow_sound_ops *ops)
{
    int32_t result = 0, err;
    int32_t *s = g->state;
    ow_movie_control control;
    if ((uint8_t)snd_call(ops, 0x4E729C, (int32_t)(uintptr_t)path, 0, w))
        return 0;
    if (flags & 1) {
        (void)snd_call(ops, 0x4E7B10, 0, 0, 0);
        s[3] = mci->cmd("open avivideo", NULL, 0, 0) == 0;
    }
    if ((flags & 2) && s[3]) {
        (void)snd_call(ops, 0x4CDC24, 0, 0, 0);
        err = movie_call(ops, 0x500340, (int32_t)(uintptr_t)path,
                         x, y, w, h);
        if (!err) {
            control.window = g->window;
            control.volume = g->volume;
            control.playing = s;
            if (!ow_movie_start(1, &control, mci, ops)) {
                result = snd_call(ops, 0x5009E8, (flags & 16) == 0, 0, 0);
                if (!result)
                    (void)ow_movie_seek(1, &control, mci);
                movie_drop_alias(s, mci);
            }
        }
    }
    if ((flags & 4) && s[3]) {
        s[3] = 0;
        movie_drop_alias(s, mci);
        (void)mci->cmd("close avivideo", NULL, 0, 0);
    }
    return result;
}

/* 0x4CDC04 takes only AL but returns the whole input register. */
int32_t ow_input_set_keyboard_flag(int32_t eax, uint8_t *flag)
{
    if ((uint8_t)eax <= 1)
        *flag = (uint8_t)eax;
    return eax;
}

/* 0x4828A8 copies forward through the first NUL. */
int32_t ow_environment_name(char *out, const char *name)
{
    while ((*out++ = *name++) != 0) {
    }
    return 1;
}

/* 0x48D85C returns the slot address even when the handle is null. */
int32_t *ow_font_slot(int32_t eax, int32_t *fonts)
{
    uint8_t slot = (uint8_t)eax;
    return slot < 3 ? fonts + slot : NULL;
}

/* 0x490DB0. X and Y additions wrap at 32 bits. */
void ow_control_rect(uint8_t *record, int32_t x, int32_t y,
                     int32_t width, int32_t height)
{
    uint32_t left = (uint32_t)x, top = (uint32_t)y;
    uint32_t right = left + (uint32_t)width, bottom = top + (uint32_t)height;
    uint32_t corners[8], value;
    corners[0] = corners[2] = left;
    corners[1] = corners[7] = top;
    corners[3] = corners[5] = bottom;
    corners[4] = corners[6] = right;
    memcpy(record + 0x38, corners, sizeof corners);
    value = 1;
    memcpy(record + 0x88, &value, 4);
    value = 4;
    memcpy(record + 0x30, &value, 4);
}

/* 0x4CDC1C changes AL only. */
int32_t ow_input_keyboard_flag(int32_t eax, uint8_t flag)
{
    return (int32_t)(((uint32_t)eax & ~255u) | flag);
}

/* 0x4DCF1C samples the mode once. Mode 3 refreshes both banks,
 * but only the first bank reaches the merged table. */
int32_t ow_input_merge_keys(int32_t eax, uint8_t *block, int32_t mode,
                            const ow_sound_ops *ops)
{
    if ((uint32_t)mode > 3u)
        return eax;
    if (mode == 1 || mode == 3)
        eax = snd_call(ops, 0x4DCBEC, eax, mode, 0);
    if (mode == 0 || mode == 3)
        (void)snd_call(ops, 0x4DCAA0, eax, mode, 0);
    memcpy(block + 0x200, block + ((mode == 1 || mode == 2) ? 0x100 : 0), 0x100);
    return 0x100;
}

/* 0x4F3870 through 0x4F38FB. The four entries at 0x4F3860 and
 * the out-of-range path converge at the second status query. */
int32_t ow_input_keyboard(int32_t eax, uint8_t *pause_key,
                          int16_t (*async_key)(int32_t key),
                          const ow_sound_ops *ops)
{
    int32_t r;
    (void)snd_call(ops, 0x4D98D4, eax, 0, 0);
    r = snd_call(ops, 0x4CD890, 1, 0, 0);
    if ((uint8_t)r == 1)
        (void)snd_call(ops, 0x4DCFA4, r, 0, 0);
    r = snd_call(ops, 0x4CD890, 1, 0, 0);
    if ((uint8_t)r != 1)
        return r;
    (void)snd_call(ops, 0x4DCF1C, r, 0, 0);
    *pause_key = (uint8_t)(((uint16_t)async_key(0x13) & 0x8001u) != 0);
    if ((uint16_t)async_key(0x2C) & 0x8001u)
        (void)snd_call(ops, 0x4DD09C, 0x54, 0, 0);
    r = async_key(0x79);
    if ((uint16_t)r & 0x8001u)
        r = snd_call(ops, 0x4DD09C, 0x44, 0, 0);
    return snd_call(ops, 0x4CDC1C, r, 0, 0);
}

/* 0x50FF60. A lost device gets one Acquire and no retry. Until a
 * successful GetDeviceState the old sample stays in place. */
int32_t ow_pointer_refresh(uint8_t *device, const ow_pointer_ops *ops)
{
    uint8_t state[16];
    int32_t r;
    if (!rd32(device + 0x27C))
        return (int32_t)(uintptr_t)device;
    r = ops->get_state(rd32(device + 4), state);
    if (r != 0) {
        if ((uint32_t)r == 0x8007001Eu || (uint32_t)r == 0x8007000Cu) {
            uint32_t handle = rd32(device + 4);
            wr32(device, 0x278, 0);
            r = ops->acquire(handle);
            if (!r)
                wr32(device, 0x278, 1);
            /* Failure calls a bare ret at 0x4CDDF0. */
        }
        return r;
    }
    memcpy(device + 0x288, state, 12);
    memcpy(device + 0x284, state + 12, 4);
    wr32(device, 0x294, 0);
    /* EAX holds Z with AL replaced by button 3. */
    return (int32_t)((rd32(state + 8) & 0xFFFFFF00u) | state[15]);
}

/* 0x51001C/0x510058. Both constants at 0x525200/4 are binary32
 * 0x3E4CCCCD. 0x4CDF84 truncates before the signed dword store. */
int32_t ow_pointer_axis(const uint8_t *device, unsigned axis)
{
    long double value;
    if (axis > 1 || !rd32(device + 0x27C))
        return 0;
    value = (long double)(int32_t)rd32(device + 0x298 + 4 * axis)
          * 0.20000000298023223876953125L
          * (int32_t)rd32(device + 0x288 + 4 * axis);
    if (value >= 2147483648.0L || value <= -2147483648.0L)
        return (int32_t)0x80000000u;
    return (int32_t)value;
}

/* 0x5100F4/0x510134/0x510114. The middle getter alone skips
 * zeroing EDX on the inactive path. */
int32_t ow_pointer_button(const uint8_t *device, unsigned button, int32_t edx)
{
    if (button > 2 || !rd32(device + 0x27C))
        return button == 1 ? edx : 0;
    return device[0x284 + button] & 0x80;
}

/* 0x4F3CBC. The wait expires only on a strictly greater signed
 * difference. Sampling resumes on the following invocation. */
int32_t ow_input_pointer(int32_t edx, const ow_input_pointer_globals *g,
                         const ow_sound_ops *ops)
{
    int32_t *t = g->timing;
    int32_t r = snd_call(ops, 0x4CD890, 2, edx, 0);
    unsigned i;
    if ((uint8_t)r != 1)
        return r;
    if (snd_call(ops, 0x4D94F8, r, edx, 0)) {
        edx = 0;
        t[3] = 0;
    }
    if (t[3]) {
        r = g->tick();
        t[1] = r;
        r = (int32_t)((uint32_t)r - (uint32_t)t[0]);
        t[2] = r;
        if (r > *g->delay)
            t[3] = 0;
        return r;
    }
    (void)snd_call(ops, 0x50FF60, g->device, edx, 0);
    /* Test each sign independently, reading again for the magnitude.
     * Unmatched directions retain their bytes. CDQ leaves the sign in
     * EDX, observable by the inactive middle button getter. */
    for (i = 0; i < 4; ++i) {
        r = i < 2 ? snd_call(ops, 0x51001C, g->device, edx, 0)
                  : snd_call(ops, 0x510058, g->device, edx, 0);
        if ((i & 1) ? r < 0 : r > 0) {
            r = i < 2 ? snd_call(ops, 0x51001C, g->device, edx, 0)
                      : snd_call(ops, 0x510058, g->device, edx, 0);
            edx = r < 0 ? -1 : 0;
            g->values[i] = (uint8_t)(r < 0 ? 0u - (uint32_t)r : (uint32_t)r);
        }
    }
    g->values[4] = (uint8_t)snd_call(ops, 0x5100F4, g->device, edx, 0);
    g->values[5] = (uint8_t)snd_call(ops, 0x510134, g->device, edx, 0);
    r = snd_call(ops, 0x510114, g->device, edx, 0);
    g->values[6] = (uint8_t)r;
    r = snd_call(ops, 0x4D94F8, r, edx, 0);
    if (!r) {
        t[3] = 1;
        r = g->tick();
        t[0] = r;
    }
    return r;
}

/* DirectInput joystick state at device+0x274. Poll's result is
 * discarded. GetDeviceState reports whether to try Acquire once.
 * The common error target at 0x4CDDF0 is a single ret. */
int32_t ow_joystick_refresh(uint8_t *device, const ow_joystick_ops *ops)
{
    int32_t hr;
    if (!rd32(device + 0x2C8))
        return (int32_t)(uintptr_t)device;
    (void)ops->poll((void *)(uintptr_t)rd32(device));
    hr = ops->get_state((void *)(uintptr_t)rd32(device), 0x50,
                        device + 0x274);
    if ((uint32_t)hr == 0x8007001Eu || (uint32_t)hr == 0x8007000Cu) {
        wr32(device, 0x2C4, 0);
        hr = ops->acquire((void *)(uintptr_t)rd32(device));
        if (hr == 0)
            wr32(device, 0x2C4, 1);
    }
    return hr;
}

int32_t ow_joystick_button(const uint8_t *device, int32_t index)
{
    return (uint32_t)index < 32u && device[0x2A4 + index] != 0;
}

/* The directional accessors share the xor al,al at 0x502AF4.
 * Negative directions use MUL AH with AH=255, replacing all of
 * AX, even when the axis is zero. Other paths only replace AL. */
int32_t ow_joystick_axis(const uint8_t *device, unsigned direction)
{
    uint32_t reg = (uint32_t)(uintptr_t)device;
    int32_t value = (int32_t)rd32(device + 0x274 + (direction / 2) * 4);
    if (direction & 1) {
        if (value <= 0)
            return (int32_t)((reg & 0xFFFF0000u) | (uint8_t)value * 255u);
        return (int32_t)(reg & ~255u);
    }
    return (int32_t)((reg & ~255u) | (value < 0 ? 0u : (uint8_t)value));
}

int32_t ow_joystick_pov(const uint8_t *device, int32_t index, int32_t angle)
{
    int32_t pos;
    if ((uint32_t)index >= 4u)
        return 0;
    pos = (int32_t)rd32(device + 0x294 + index * 4);
    return angle == -1 ? pos : pos == angle;
}

const uint8_t *ow_joystick_caps(const uint8_t *device)
{
    return device + (0x314u + rd32(device + 0x2CC) * 0x5098u);
}

int32_t ow_joystick_button_count(const uint8_t *device)
{
    return (int32_t)rd32(ow_joystick_caps(device) + 0x214);
}

/* 0x4E6994. Output slots at 0x12D8348 are one-based. The original
 * unrolls button reads in groups ending at 4, 10, 18 and 32.
 * In menu mode the first call starts a timer. A call beyond the
 * interval only arms the *next* refresh. */
int32_t ow_input_joystick(uint8_t *out, uint8_t *device,
                          const int32_t *interval, int32_t (*tick)(void),
                          const ow_sound_ops *ops)
{
    static const int32_t angles[5] = { 0, 18000, 27000, 9000, 65535 };
    int i, limit;
    int32_t r = snd_call(ops, 0x4CD890, 4, 0, 0);
    if ((uint8_t)r != 1)
        return r;
    if (snd_call(ops, 0x4D94F8, r, 0, 0) || out[0x64])
        wr32(out, 0x60, 0);
    if (rd32(out + 0x60)) {
        uint32_t now = (uint32_t)tick();
        wr32(out, 0x58, now);
        r = (int32_t)(now - rd32(out + 0x54));
        wr32(out, 0x5C, (uint32_t)r);
        if (r > *interval)
            wr32(out, 0x60, 0);
        return r;
    }
    (void)snd_call(ops, 0x502A58, (int32_t)(uintptr_t)device, 0, 0);
    r = ow_joystick_button_count(device);
    limit = r > 18 ? 32 : r > 10 ? 18 : r > 4 ? 10 : 4;
    for (i = 0; i < limit; ++i)
        out[1 + i] = (uint8_t)ow_joystick_button(device, i);
    for (i = 0; i < 12; ++i)
        out[33 + i] = (uint8_t)ow_joystick_axis(device, i);
    if (rd32(ow_joystick_caps(device) + 0x23C)) {
        for (i = 0; i < 5; ++i)
            out[45 + i] = (uint8_t)ow_joystick_pov(device, 0, angles[i]);
    }
    r = snd_call(ops, 0x4D94F8, (int32_t)(uintptr_t)device, 0, 0);
    if (!r) {
        wr32(out, 0x60, 1);
        r = tick();
        wr32(out, 0x54, (uint32_t)r);
    }
    return r;
}

/* 0x4CDD80 through the ret at 0x4CDDE4. The poll stages run by
 * VA so that each can be exercised or replaced independently. */
int32_t ow_input_poll(int32_t *toggle, const ow_sound_ops *ops)
{
    int32_t old;
    int32_t r = snd_call(ops, 0x4D94F8, 0, 0, 0);
    if (r == 0)
        r = snd_call(ops, 0x4DD008, r, 0, 0); /* via 0x4F37E8 */
    /* The other branch calls a bare ret at 0x4F37DC. */
    r = snd_call(ops, 0x4DD3F4, r, 0, 0);
    r = snd_call(ops, 0x4DCFD0, r, 0, 0); /* via 0x4F37E0 */
    r = snd_call(ops, 0x4F3AFC, r, 0, 0);
    r = snd_call(ops, 0x4E5D08, r, 0, 0);
    r = snd_call(ops, 0x4F3870, r, 0, 0);
    r = snd_call(ops, 0x4F3CBC, r, 0, 0);
    (void)snd_call(ops, 0x4E6994, r, 0, 0);
    r = snd_call(ops, 0x4DD090, 0x29, 0, 0);
    if ((uint8_t)r == 0)
        return r;
    old = *toggle;
    *toggle = (int32_t)(1u - (uint32_t)old);
    return snd_call(ops, 0x4DD108, 0x29, old, 0);
}

/* Keyboard binding 0x4F380C. The status in BL accumulates across
 * both slots. Even an unpressed second key can be cleared when the
 * first matched. The game reloads the scan after the mode query. */
int32_t ow_binding_keyboard(int32_t binding, const uint8_t *table,
                            const ow_sound_ops *ops)
{
    unsigned i;
    uint8_t bits = 0;
    int32_t result = 0;
    table += 2 * (uint8_t)binding;
    for (i = 0; i < 2; ++i) {
        result = table[i];
        if (!result)
            continue;
        result = snd_call(ops, 0x4DD090, result, i, 0);
        bits |= (uint8_t)result;
        if (bits) {
            result = snd_call(ops, 0x4D94F8, result, i, 0);
            if (result)
                result = snd_call(ops, 0x4DD108, table[i], i, 0);
        }
    }
    return (result & ~255) | bits;
}

/* Pointer and joystick bindings share an identical selection rule
 * at 0x4F3C7C and 0x4E6960 with separate one-byte mapping tables. */
int32_t ow_binding_device(int32_t binding, const uint8_t *table,
                          uint8_t *values, const ow_sound_ops *ops)
{
    unsigned code = table[(uint8_t)binding];
    int32_t mode;
    uint8_t value;
    if (!code)
        return 0;
    value = values[code];
    mode = snd_call(ops, 0x4D94F8, code, 0, code);
    if (mode)
        values[code] = 0;
    return (mode & ~65535) | value;
}

/* 0x4DD250 sets EAX to 256 before inserting AL, including on
 * the empty path. Scan zero and no scan have identical results. */
int32_t ow_input_first_key(const uint8_t *merged)
{
    unsigned i;
    for (i = 0; i < 256; ++i)
        if (merged[i])
            return (int32_t)(256 + i);
    return 256;
}

int32_t ow_input_clear_merged_key(int32_t key, uint8_t *merged)
{
    key = (uint8_t)key;
    merged[key] = 0;
    return key;
}

/* Binding 7 asks for one active control per device. */
int32_t ow_binding_first_key(const ow_sound_ops *ops)
{
    int32_t r = snd_call(ops, 0x4CD890, 1, 0, 0);
    return (uint8_t)r == 1 ? snd_call(ops, 0x4DD250, r, 0, 0) : r & ~255;
}

int32_t ow_binding_first_pointer(const uint8_t *device, int32_t edx,
                                 const ow_sound_ops *ops)
{
    int32_t r = snd_call(ops, 0x4CD890, 2, 0, 0);
    unsigned i;
    if ((uint8_t)r != 1)
        return r & ~255;
    /* XOR DL,DL keeps the upper bits. The inactive middle
     * button getter returns that EDX rather than zero. */
    for (i = 0; i < 3; ++i) {
        r = ow_pointer_button(device, i, edx & ~255);
        if (r)
            return (r & ~255) | (5 + i);
    }
    return 0;
}

/* 0x4E6354 first tests the four cardinal angles. Each enabled
 * group can override the previous selection with its first match.
 * The group limits here differ from the polling limits. */
int32_t ow_binding_first_joystick(const uint8_t *device,
                                  const ow_sound_ops *ops)
{
    static const int32_t angles[4] = {0, 18000, 27000, 9000};
    static const int groups[5] = {0, 4, 8, 20, 32};
    int32_t r = snd_call(ops, 0x4CD890, 4, 0, 0);
    int i, j, selected = 0;
    int32_t buttons;
    if ((uint8_t)r != 1)
        return r & ~255;
    if (rd32(ow_joystick_caps(device) + 0x23C)) {
        for (i = 0; i < 4; ++i) {
            if (ow_joystick_pov(device, 0, angles[i])) {
                selected = 45 + i;
                break;
            }
        }
    }
    buttons = ow_joystick_button_count(device);
    for (j = 0; j < 4 && (j == 0 || buttons > groups[j]); ++j) {
        for (i = groups[j]; i < groups[j + 1]; ++i) {
            if (ow_joystick_button(device, i)) {
                selected = i + 1;
                break;
            }
        }
    }
    return selected;
}

/* input_state (0x4CDC84) - see header comment. */
int32_t ow_input_state(int32_t binding, int32_t source,
                       uint8_t *state_table,
                       const ow_sound_ops *ops)
{
    ow_cb_args a;
    int32_t result;
    uint8_t acc;
    if (source == 0) {
        if (binding == 7) {
            memset(&a, 0, sizeof a);
            a.eax = binding;
            result = ops->call_regs(0x4F3BB0, &a);
            acc = (uint8_t)result;
            memset(&a, 0, sizeof a);
            a.eax = result;
            result = ops->call_regs(0x4E6354, &a);
            acc = (uint8_t)(acc | (uint8_t)result);
            memset(&a, 0, sizeof a);
            a.eax = result;
            result = ops->call_regs(0x4F37F0, &a);
            acc = (uint8_t)(acc | (uint8_t)result);
            return (result & ~0xFF) | acc;
        }
        {
            int32_t idx = (uint8_t)binding;
            memset(&a, 0, sizeof a);
            a.eax = idx;
            result = ops->call_regs(0x4F380C, &a);
            acc = (uint8_t)result;
            memset(&a, 0, sizeof a);
            a.eax = idx;
            result = ops->call_regs(0x4F3C7C, &a);
            acc = (uint8_t)(acc | (uint8_t)result);
            memset(&a, 0, sizeof a);
            a.eax = idx;
            result = ops->call_regs(0x4E6960, &a);
            acc = (uint8_t)(acc | (uint8_t)result);
            state_table[binding * 8 + source] = acc;
            return (result & ~0xFF) | acc;
        }
    }
    if (source >= 8 || source <= 0)
        return binding & ~0xFF;
    return (binding & ~0xFF)
        | state_table[binding * 8 + source];
}

/* sound_load_named (0x4B63B4) - see header. The
 * S() offsets are VA-0x523ECF into the name/GRY
 * string cluster. */
#define SLN_S(off) (g->str_base + (off))

void ow_sound_load_named(const char *name,
                         const ow_sound_load_globals *g,
                         const ow_sound_ops *ops)
{
    char buf[16];
    int32_t matched = 1;
    strcpy(buf, SLN_S(0x000)); /* sentinel template */
    if (ow_ff_stricmp(name, SLN_S(0x010)) == 0
        || ow_ff_stricmp(name, SLN_S(0x017)) == 0) {
        *g->flag_9dfc = 0x0B;
        strcpy(buf, SLN_S(0x01E));
    } else if (ow_ff_stricmp(name, SLN_S(0x029)) == 0
               || ow_ff_stricmp(name, SLN_S(0x030)) == 0
               || ow_ff_stricmp(name, SLN_S(0x037)) == 0
               || ow_ff_stricmp(name, SLN_S(0x03D)) == 0) {
        if (ow_ff_stricmp(name, SLN_S(0x043)) == 0)
            *g->field_52bc18 = 5;
        else if (ow_ff_stricmp(name, SLN_S(0x04A)) == 0)
            *g->field_52bc18 = 4;
        *g->flag_9dfc = 0x1C;
        strcpy(buf, SLN_S(0x051));
    } else if (ow_ff_stricmp(name, SLN_S(0x05B)) == 0
               || ow_ff_stricmp(name, SLN_S(0x062)) == 0) {
        *g->flag_9c84 = (uint8_t)(
            ow_ff_stricmp(name, SLN_S(0x069)) == 0);
        *g->flag_9dfc = 0x18;
        strcpy(buf, SLN_S(0x070));
    } else if (ow_ff_stricmp(name, SLN_S(0x07B)) == 0) {
        *g->flag_9dfc = 0x19;
        strcpy(buf, SLN_S(0x081));
    } else if (ow_ff_stricmp(name, SLN_S(0x08C)) == 0
               || ow_ff_stricmp(name, SLN_S(0x094)) == 0
               || ow_ff_stricmp(name, SLN_S(0x09C)) == 0) {
        *g->flag_9dfc = 4;
        strcpy(buf, SLN_S(0x0A3));
    } else if (ow_ff_stricmp(name, SLN_S(0x0AE)) == 0
               || ow_ff_stricmp(name, SLN_S(0x0B6)) == 0) {
        *g->flag_9dfc = 7;
        strcpy(buf, SLN_S(0x0BE));
    } else if (ow_ff_stricmp(name, SLN_S(0x0C9)) == 0
               || ow_ff_stricmp(name, SLN_S(0x0D1)) == 0
               || ow_ff_stricmp(name, SLN_S(0x0D9)) == 0
               || ow_ff_stricmp(name, SLN_S(0x0E0)) == 0) {
        if (ow_ff_stricmp(name, SLN_S(0x0E7)) == 0)
            *g->field_52bc18 = 2;
        *g->flag_9dfc = 9;
        strcpy(buf, SLN_S(0x0EE));
    } else if (ow_ff_stricmp(name, SLN_S(0x0F9)) == 0) {
        *g->flag_9dfc = 0x0F;
        strcpy(buf, SLN_S(0x0FF));
    } else if (ow_ff_stricmp(name, SLN_S(0x10A)) == 0) {
        *g->flag_9c73 = 1;
        *g->flag_9dfc = 0x10;
        strcpy(buf, SLN_S(0x110));
    } else if (ow_ff_stricmp(name, SLN_S(0x11B)) == 0
               || ow_ff_stricmp(name, SLN_S(0x121)) == 0
               || ow_ff_stricmp(name, SLN_S(0x127)) == 0) {
        if (ow_ff_stricmp(name, SLN_S(0x12D)) == 0)
            *g->field_52bc14 = 2;
        else
            *g->field_52bc14 = 0;
        *g->flag_9dfc = 0x14;
        strcpy(buf, SLN_S(0x133));
    } else if (ow_ff_stricmp(name, SLN_S(0x13E)) == 0
               || ow_ff_stricmp(name, SLN_S(0x145)) == 0) {
        *g->field_52bc14 = 1;
    } else if (ow_ff_stricmp(name, SLN_S(0x14C)) == 0) {
        *g->flag_9c86 = 1;
    } else {
        *g->flag_9dfc = 0xFF;
        matched = 0;
    }
    if (matched && strcmp(buf, SLN_S(0x152)) != 0) {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)buf;
        a.edx = a.eax;
        (void)ops->call_regs(0x4D1EC8, &a);
    }
}

#undef SLN_S

/* net_leader_4367cc (0x4367CC) - see header. */
int32_t ow_net_leader_4367cc(int32_t player,
                             const ow_sound_ops *ops)
{
    ow_cb_args a;
    int32_t rank = 1;
    int32_t mine;
    int32_t i;
    memset(&a, 0, sizeof a);
    a.eax = player;
    if (ops->call_regs(0x455704, &a) == 0)
        return 0;
    memset(&a, 0, sizeof a);
    a.eax = player;
    mine = ops->call_regs(0x436BEC, &a);
    for (i = 0; i < 8; i++) {
        int32_t theirs;
        if (i == player)
            continue;
        memset(&a, 0, sizeof a);
        a.eax = i;
        if (ops->call_regs(0x455704, &a) == 0)
            continue;
        memset(&a, 0, sizeof a);
        a.eax = i;
        theirs = ops->call_regs(0x436BEC, &a);
        if (theirs > mine)
            return 0;
        if (theirs == mine)
            rank = 2;
    }
    return rank;
}

/* hud_broadcast_text (0x471C2C) - see header. */
void ow_hud_broadcast_text(int32_t param, uint8_t *records,
                           const ow_sound_ops *ops)
{
    int32_t i;
    for (i = 0; i < 8; i++) {
        uint8_t *rec = records + (size_t)i * 0x48E4;
        ow_cb_args a;
        if (rec[0x10] == 0)
            continue;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)rec;
        a.edx = param;
        (void)ops->call_regs(0x4740E4, &a);
    }
}

/* ui_message_box_res (0x5023B0) - see header. */
int32_t ow_ui_message_box_res(int32_t which,
                              const void *insert_args,
                              const ow_ui_msg_globals *g,
                              const ow_ui_msg_ops *ops,
                              const ow_string_load_ops *sops)
{
    char title[0x64];
    char body[0x320];
    int32_t idx = (int8_t)which;
    const void *slot = title;
    int32_t saved_mode;
    int32_t hwnd;
    int32_t brush;
    int32_t loaded;
    (void)ow_string_load((void *)(uintptr_t)*g->handle_slot,
                         (int32_t)g->table[idx * 3 + 1], title,
                         0x64, insert_args, sops);
    loaded = ow_string_load_args(
        (void *)(uintptr_t)*g->handle_slot,
        (int32_t)g->table[idx * 3 + 2], body, 0x320, &slot,
        sops);
    slot = NULL;
    saved_mode = ops->get_display_state(loaded);
    (void)ops->set_display_state(0);
    hwnd = ops->dialog_hwnd();
    brush = ops->set_class_long(hwnd, -10,
                                ops->get_stock_object(4));
    (void)ops->set_display_state(saved_mode);
    (void)ops->set_class_long(hwnd, -10, brush);
    return brush;
}

/* game_reset_all (0x4359DC) - see header. The
 * stat-table loop mirrors the game's register
 * walk (outer ecx 0..7, inner eax from ecx<<5). */
void ow_game_reset_all(const ow_reset_all_globals *g,
                       const ow_sound_ops *ops,
                       const ow_string_load_ops *sops,
                       const ow_end_queue_globals *queue,
                       const void *insert_args)
{
    ow_cb_args a;
    int32_t r;
    int32_t id;
    char *cursor = g->string_block;
    static const uint32_t cascade[14] = {
        0x4EDE18, 0x4DF75C, 0x4CCB20, 0x46E3C8, 0x4A8A30,
        0x46DD88, 0x4521B4, 0x414C00, 0x422160, 0x4265E8,
        0x411740, 0x438AE8, 0x433B18, 0x433AA0
    };
    int32_t i;
    *g->zero_b5e4 = 0;
    *g->zero_b5e8 = 0;
    *g->zero_af40 = 0;
    *g->zero_af3c = 0;
    memset(&a, 0, sizeof a);
    r = 0;
    for (i = 0; i < 14; i++) {
        a.eax = r;
        r = ops->call_regs(cascade[i], &a);
    }
    for (id = 0x75F8; ; id++) {
        (void)ow_string_load(
            (void *)(uintptr_t)*g->handle_slot, id, cursor,
            0x40, insert_args, sops);
        cursor += 0x80;
        if (id == 0x7606)
            break;
    }
    ow_mission_end_queue_clear(queue);
    memset(&a, 0, sizeof a);
    r = ops->call_regs(0x42018C, &a);
    a.eax = r;
    r = ops->call_regs(0x4201A4, &a);
    a.eax = r;
    r = ops->call_regs(0x4225F0, &a);
    *g->word_ac34 = 0;
    {
        int32_t off = 0;
        do {
            off += 4;
            g->block_b1d8[off / 4] = 0;
        } while (off != 0x408);
    }
    {
        int32_t esi = 0x20;
        int32_t ebx = 0;
        int32_t ecx = 0;
        for (;;) {
            int32_t eax = ecx;
            int32_t edx = esi;
            g->stat_a[ebx / 4] = 0;
            g->stat_b[ebx / 4] = 0;
            eax <<= 5;
            for (;;) {
                eax += 4;
                g->matrix_a[eax / 4] = 0;
                g->matrix_b[eax / 4] = 0;
                if (eax == edx)
                    break;
            }
            ebx += 4;
            ecx++;
            esi += 0x20;
            if (ecx >= 8)
                break;
        }
    }
    g->block_b1d8[0] = 0;
    memset(&a, 0, sizeof a);
    a.eax = 0x100; /* loop residue: eax == edx == final esi row end */
    (void)ops->call_regs(0x4A2CD8, &a);
}

/* batch 104: display_obj_47adc0 (0x47ADC0) returns
 * the constant object pointer; its neighbour at
 * 0x47ADC8 reads one global dword. */
void *ow_display_obj_47adc0(void *obj)
{
    return obj;
}

int32_t ow_global_47adc8(const int32_t *slot)
{
    return *slot;
}

/* batch 104: the 0x455578..0x455630 net forwarders.
 * The getters they tail-jump to are 4-byte field
 * readers, inlined here (offsets in owhook.h). */
int32_t ow_net_game_active(const ow_net_fwd_globals *g)
{
    return *(const int32_t *)(g->g_net + 0x14);
}

int32_t ow_net_field8_4555d0(const ow_net_fwd_globals *g)
{
    return *(const int32_t *)(g->g_net + 0x8);
}

int32_t ow_net_global_4555bc(const ow_net_fwd_globals *g)
{
    return *g->dword_71eaa0;
}

int32_t ow_net_field48_4555c4(const ow_net_fwd_globals *g)
{
    return *(const int32_t *)(g->net_obj + 0x48);
}

int32_t ow_net_cond_4555a4(const ow_net_fwd_globals *g)
{
    if (ow_net_game_active(g) == 0)
        return 0;
    return *(const int32_t *)(g->net_obj + 0x50);
}

int32_t ow_net_cond_455584(int32_t id, const ow_net_fwd_globals *g,
                           const ow_sound_ops *ops)
{
    ow_cb_args a;
    if (ow_net_game_active(g) == 0)
        return 0;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)g->net_obj;
    a.edx = id;
    return ops->call_regs(0x4F5C88, &a);
}

int32_t ow_net_find98_4555dc(int32_t id,
                             const ow_net_fwd_globals *g,
                             const ow_sound_ops *ops)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)g->net_obj;
    a.edx = id;
    return ops->call_regs(0x4F5BD4, &a);
}

int32_t ow_net_role_455630(int32_t id,
                           const ow_net_fwd_globals *g,
                           const ow_sound_ops *ops)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)g->net_obj;
    a.edx = id;
    return ops->call_regs(0x4F5E5C, &a);
}

int32_t ow_net_local_player(const ow_net_fwd_globals *g,
                            const ow_sound_ops *ops)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)g->net_obj;
    a.edx = *(const int32_t *)(g->net_obj + 0x5C);
    return ops->call_regs(0x4F5E5C, &a);
}

/* batch 104: 0x4F70E8 splits the stored dword into
 * the +0x60 low / +0x5C high words (the high word
 * is re-read from +0x6C and shifted down, as here). */
void ow_net_split_4f70e8(uint8_t *obj, int32_t value)
{
    *(int32_t *)(obj + 0x6C) = value;
    *(int32_t *)(obj + 0x60) =
        (int32_t)((uint32_t)value & 0xFFFFu);
    *(int32_t *)(obj + 0x5C) =
        (int32_t)((uint32_t)*(int32_t *)(obj + 0x6C) >> 16);
}

/* batch 104: 0x4F7100 recombines the pair through
 * the dumped word-zeroing stores and returns it. */
int32_t ow_net_combine_4f7100(uint8_t *obj)
{
    uint32_t lo = *(uint32_t *)(obj + 0x60) & 0xFFFFu;
    uint32_t hi;
    *(uint16_t *)(obj + 0x6C) = 0;
    *(uint32_t *)(obj + 0x6C) |= lo;
    hi = *(uint32_t *)(obj + 0x5C) & 0xFFFFu;
    *(uint16_t *)(obj + 0x6E) = 0;
    *(uint32_t *)(obj + 0x6C) |= hi << 16;
    return *(int32_t *)(obj + 0x6C);
}

/* batch 104: the +0x208 mutex wrappers. */
int32_t ow_net_lock_4f714c(const uint8_t *obj,
                           const ow_net_lock_ops *ops)
{
    void *handle =
        (void *)(uintptr_t)(uint32_t)*(const int32_t *)(obj + 0x208);
    return ops->wait_single(handle, -1);
}

int32_t ow_net_unlock_4f7164(const uint8_t *obj,
                             const ow_net_lock_ops *ops)
{
    void *handle =
        (void *)(uintptr_t)(uint32_t)*(const int32_t *)(obj + 0x208);
    return ops->release_mutex(handle);
}

/* batch 105: the shared slot scan. Slots are
 * dereferenced unchecked, exactly as in the game.
 * *residue is the loop counter on exit (the object
 * pointer when a checked id is out of range, since
 * EAX has not been touched on that path). */
static uint8_t *ow_net_slot_find(const uint8_t *obj, int32_t key,
                                 int32_t field, int checked,
                                 int32_t *residue)
{
    uint8_t *found = NULL;
    int32_t eax = 0;
    if (checked && (key < 0 || key >= 8)) {
        *residue = (int32_t)(uintptr_t)obj;
        return NULL;
    }
    for (;;) {
        uint8_t *slot = (uint8_t *)(uintptr_t)(uint32_t)
            *(const int32_t *)(obj + eax * 4 + 8);
        if (*(const int32_t *)(slot + field) == key) {
            eax = 8;
            found = slot;
        }
        eax++;
        if (eax >= 8)
            break;
    }
    *residue = eax;
    return found;
}

uint8_t *ow_net_find_slot_4f5b44(const uint8_t *obj, int32_t id)
{
    int32_t r;
    return ow_net_slot_find(obj, id, 0x0C, 1, &r);
}

uint8_t *ow_net_find_slot_4f5b78(const uint8_t *obj, int32_t key)
{
    int32_t r;
    return ow_net_slot_find(obj, key, 0, 0, &r);
}

uint8_t *ow_net_find98_4f5ba0(const uint8_t *obj, int32_t key)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, key, 0, 0, &r);
    return slot != NULL ? slot + 0x98 : NULL;
}

uint8_t *ow_net_find98_4f5bd4(const uint8_t *obj, int32_t id)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, id, 0x0C, 1, &r);
    return slot != NULL ? slot + 0x98 : NULL;
}

uint8_t *ow_net_find18_4f5c14(const uint8_t *obj, int32_t key)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, key, 0, 0, &r);
    return slot != NULL ? slot + 0x18 : NULL;
}

uint8_t *ow_net_find18_4f5c48(const uint8_t *obj, int32_t id)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, id, 0x0C, 1, &r);
    return slot != NULL ? slot + 0x18 : NULL;
}

int32_t ow_net_find0_4f5c88(const uint8_t *obj, int32_t id)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, id, 0x0C, 1, &r);
    return slot != NULL ? *(int32_t *)slot : -1;
}

int32_t ow_net_findc_4f5cc8(const uint8_t *obj, int32_t key)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, key, 0, 0, &r);
    return slot != NULL ? *(int32_t *)(slot + 0x0C) : -1;
}

int32_t ow_net_find10_4f5cfc(const uint8_t *obj, int32_t id)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, id, 0x0C, 1, &r);
    return slot != NULL ? *(int32_t *)(slot + 0x10) : 0;
}

int32_t ow_net_find10_4f5d3c(const uint8_t *obj, int32_t key)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, key, 0, 0, &r);
    return slot != NULL ? *(int32_t *)(slot + 0x10) : 0;
}

static int32_t ow_net_stride_read(const uint8_t *slot, int32_t sel)
{
    if (sel == 1)
        return *(const int32_t *)(slot + 0x118);
    if (sel == 2)
        return *(const int32_t *)(slot + 0x11C);
    if (sel == 3)
        return *(const int32_t *)(slot + 0x120);
    if (sel == 4)
        return *(const int32_t *)(slot + 0x124);
    return -1;
}

int32_t ow_net_stride_get_4f5d70(const uint8_t *obj, int32_t id,
                                 int32_t sel)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, id, 0x0C, 1, &r);
    return slot != NULL ? ow_net_stride_read(slot, sel) : -1;
}

int32_t ow_net_stride_get_4f5dec(const uint8_t *obj, int32_t key,
                                 int32_t sel)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, key, 0, 0, &r);
    return slot != NULL ? ow_net_stride_read(slot, sel) : -1;
}

int32_t ow_net_find8_4f5e5c(const uint8_t *obj, int32_t id)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, id, 0x0C, 1, &r);
    return slot != NULL ? *(int32_t *)(slot + 8) : -1;
}

int32_t ow_net_find8_4f5e9c(const uint8_t *obj, int32_t key)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, key, 0, 0, &r);
    return slot != NULL ? *(int32_t *)(slot + 8) : -1;
}

int32_t ow_net_set8_4f5ed0(uint8_t *obj, int32_t key,
                           int32_t value)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, key, 0, 0, &r);
    if (slot != NULL)
        *(int32_t *)(slot + 8) = value;
    return r;
}

int32_t ow_net_setc_4f5f00(uint8_t *obj, int32_t key,
                           int32_t value)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, key, 0, 0, &r);
    if (slot != NULL)
        *(int32_t *)(slot + 0x0C) = value;
    return r;
}

static void ow_net_merge10(uint8_t *slot, int32_t value)
{
    int32_t merged = *(int32_t *)(slot + 0x10) & 0xF000;
    *(int32_t *)(slot + 0x10) = merged;
    *(int32_t *)(slot + 0x10) = merged | value;
}

int32_t ow_net_set10_4f5f30(uint8_t *obj, int32_t id,
                            int32_t value, int32_t flag)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, id, 0x0C, 1, &r);
    if (slot != NULL) {
        if (flag != 0)
            *(int32_t *)(slot + 0x10) = value;
        else
            ow_net_merge10(slot, value);
    }
    return r;
}

int32_t ow_net_set10_4f5f8c(uint8_t *obj, int32_t key,
                            int32_t value, int32_t flag)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, key, 0, 0, &r);
    if (slot != NULL) {
        if (flag != 0)
            *(int32_t *)(slot + 0x10) = value;
        else
            ow_net_merge10(slot, value);
    }
    return r;
}

int32_t ow_net_mod10_4f5fdc(uint8_t *obj, int32_t id,
                            int32_t value, int32_t flag)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, id, 0x0C, 1, &r);
    if (slot != NULL) {
        if (flag != 0) {
            ow_net_merge10(slot, value);
        } else {
            int32_t v = *(int32_t *)(slot + 0x10) & ~value;
            *(int32_t *)(slot + 0x10) = v;
            return v;
        }
    }
    return r;
}

int32_t ow_net_mod10_4f6040(uint8_t *obj, int32_t key,
                            int32_t value, int32_t flag)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, key, 0, 0, &r);
    if (slot != NULL) {
        if (flag != 0)
            ow_net_merge10(slot, value);
        else
            *(int32_t *)(slot + 0x10) &= ~value;
    }
    return r;
}

static void ow_net_stride_write(uint8_t *slot, int32_t sel,
                                int32_t value)
{
    if (sel == 1)
        *(int32_t *)(slot + 0x118) = value;
    else if (sel == 2)
        *(int32_t *)(slot + 0x11C) = value;
    else if (sel == 3)
        *(int32_t *)(slot + 0x120) = value;
    else if (sel == 4)
        *(int32_t *)(slot + 0x124) = value;
}

int32_t ow_net_stride_set_4f6098(uint8_t *obj, int32_t id,
                                 int32_t sel, int32_t value)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, id, 0x0C, 1, &r);
    if (slot == NULL)
        return r;
    ow_net_stride_write(slot, sel, value);
    return sel;
}

int32_t ow_net_stride_set_4f610c(uint8_t *obj, int32_t key,
                                 int32_t sel, int32_t value)
{
    int32_t r;
    uint8_t *slot = ow_net_slot_find(obj, key, 0, 0, &r);
    if (slot == NULL)
        return r;
    ow_net_stride_write(slot, sel, value);
    return sel;
}

/* batch 106: the [0x5299C4] display selector. */
int32_t ow_display_select_set_47add0(int32_t which, int32_t *slot,
                                     int32_t obj_a, int32_t obj_b)
{
    int32_t value = which != 0 ? obj_a : obj_b;
    *slot = value;
    return value;
}

int32_t ow_display_select_test_47ade8(const int32_t *slot,
                                      int32_t obj_b)
{
    return *slot == obj_b ? 1 : 0;
}

int32_t ow_display_select_test_ne_47adfc(const int32_t *slot,
                                         int32_t obj_b)
{
    return *slot != obj_b ? 1 : 0;
}

/* batch 106: 0x482590 copies its literal two bytes
 * at a time, testing each byte for the terminator. */
char *ow_savegame_name_482590(char *dst, const char *src)
{
    char *out = dst;
    for (;;) {
        *out = *src;
        if (*src == '\0')
            break;
        out[1] = src[1];
        if (src[1] == '\0')
            break;
        src += 2;
        out += 2;
    }
    return dst;
}

/* batch 106: 0x4555F0 - local id when a net game
 * is active, -1 otherwise. */
int32_t ow_net_local_id_4555f0(const ow_net_fwd_globals *g)
{
    if (ow_net_game_active(g) == 0)
        return -1;
    return *(const int32_t *)(g->net_obj + 0x5C);
}

char *ow_net_set_e8_4f6184(uint8_t *obj, const char *src,
                           const ow_lstrcpy_ops *ops)
{
    return ops->strcpy_fn((char *)(obj + 0xE8), src);
}

uint8_t *ow_net_e8_4f6198(uint8_t *obj)
{
    return obj + 0xE8;
}

char *ow_net_set_68_4f61a0(uint8_t *obj, const char *src,
                           const ow_lstrcpy_ops *ops)
{
    return ops->strcpy_fn((char *)(obj + 0x68), src);
}

/* batch 106: net_start (0x455260). */
int32_t ow_net_start(const ow_net_start_globals *g,
                     const ow_sound_ops *ops)
{
    ow_cb_args a;
    int32_t r;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)g->init_arg;
    (void)ops->call_regs(0x4EDB2B, &a);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)g->g_net;
    a.edx = (int32_t)(uintptr_t)g->app_guid;
    r = ops->call_regs(0x4D9CB0, &a);
    *g->started = 1;
    return r;
}

/* batch 106: 0x455288 - forward a low byte to the
 * object in [0x71EC54] when one is installed. */
int32_t ow_net_notify_455288(int32_t eax_in, const int32_t *slot,
                             const ow_sound_ops *ops)
{
    ow_cb_args a;
    if (*slot == 0)
        return eax_in;
    memset(&a, 0, sizeof a);
    a.eax = *slot;
    a.edx = eax_in & 0xFF;
    return ops->call_regs(0x4A3840, &a);
}

int32_t ow_net_set_slot_4552a4(int32_t value, int32_t *slot)
{
    *slot = value;
    return value;
}

/* batch 106: 0x455C84 - resolve the role, then the
 * 0x4DC328 packet send (ret 8): stack[0] is the
 * incoming EBX, stack[1] is role-1. */
int32_t ow_net_close_455c84(int32_t in_eax, int32_t in_edx,
                            int32_t in_ebx,
                            const ow_net_fwd_globals *g,
                            const ow_sound_ops *ops)
{
    ow_cb_args a;
    int32_t role = ow_net_find8_4f5e5c(g->net_obj, in_eax);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)g->g_net;
    a.edx = 0xA;
    a.ebx = in_eax;
    a.ecx = in_edx;
    a.stack[0] = in_ebx;
    a.stack[1] = role - 1;
    return ops->call_regs(0x4DC328, &a);
}

/* batch 107: snd_exists_4d2ee4, register-faithful
 * (see the owhook.h note on the EAX residue). */
int32_t ow_snd_exists_4d2ee4(int32_t eax_in, int32_t id,
                             const ow_snd_exists_globals *g)
{
    int32_t eax = eax_in;
    if (*g->muted_flag != 0)
        return eax & ~0xFF;
    if (*g->sound_on == 0)
        return eax & ~0xFF;
    eax = 0;
    for (;;) {
        if (id == g->records[eax / 4]) {
            if (g->records[eax / 4 + 1] == 0)
                return eax & ~0xFF;
            return (eax & ~0xFF) | 1;
        }
        eax += 8;
        if (eax >= 0x190)
            return eax & ~0xFF;
    }
}

/* batch 108: the 0x4E7258 pool allocator, by VA. */
static uint8_t *ow_nuke_alloc(const ow_sound_ops *ops)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    return (uint8_t *)(uintptr_t)ops->call_regs(0x4E7258, &a);
}

uint8_t *ow_nuke_create_4e7020(const int32_t *pos, int32_t edx_in,
                               int32_t ebx_in, int32_t ecx_in,
                               int32_t stack0,
                               const ow_nuke_globals *g,
                               const ow_sound_ops *ops)
{
    uint8_t *obj = ow_nuke_alloc(ops);
    double x;
    int32_t half;
    if (obj == NULL)
        return NULL;
    x = (double)ebx_in;
    half = ecx_in >> 1;
    obj[0] = 0;
    *(int32_t *)(obj + 4) = 1;
    *(int32_t *)(obj + 8) = edx_in;
    *(int32_t *)(obj + 0x44) = ebx_in;
    *(int32_t *)(obj + 0x48) = half;
    *(int32_t *)(obj + 0x10) = stack0;
    *(int32_t *)(obj + 0x14) = pos[0];
    *(int32_t *)(obj + 0x18) = pos[1];
    *(int32_t *)(obj + 0x1C) = pos[2];
    *(int32_t *)(obj + 0x50) = 0;
    *(float *)(obj + 0x6C) = (float)x;
    *(float *)(obj + 0x70) = (float)((double)half * *g->scale_a);
    *(float *)(obj + 0x74) = (float)x;
    *(float *)(obj + 0x78) = (float)(x * x);
    return obj;
}

uint8_t *ow_nuke_create_4e70a0(const int32_t *pos, int32_t edx_in,
                               int32_t ebx_in, int32_t ecx_in,
                               int32_t stack0,
                               const ow_nuke_globals *g,
                               const ow_sound_ops *ops)
{
    uint8_t *obj = ow_nuke_alloc(ops);
    double x;
    int32_t half;
    if (obj == NULL)
        return NULL;
    x = (double)ebx_in;
    half = ecx_in >> 1;
    obj[0] = 1;
    *(int32_t *)(obj + 4) = 1;
    *(int32_t *)(obj + 8) = edx_in;
    *(int32_t *)(obj + 0x44) = ebx_in;
    *(int32_t *)(obj + 0x48) = half;
    *(int32_t *)(obj + 0x10) = stack0;
    *(int32_t *)(obj + 0x2C) = pos[0];
    *(int32_t *)(obj + 0x30) = pos[1];
    *(int32_t *)(obj + 0x34) = pos[2];
    *(float *)(obj + 0x60) =
        (float)((double)pos[0] * *g->pos_scale);
    *(float *)(obj + 0x64) =
        (float)((double)pos[1] * *g->pos_scale);
    *(float *)(obj + 0x68) =
        (float)((double)pos[2] * *g->pos_scale);
    *(float *)(obj + 0x6C) = (float)x;
    *(float *)(obj + 0x70) = (float)((double)half * *g->scale_b);
    *(float *)(obj + 0x74) = (float)x;
    *(float *)(obj + 0x78) = (float)(x * x);
    return obj;
}

uint8_t *ow_nuke_create_4e7138(const int32_t *pos_a,
                               const int32_t *pos_b,
                               int32_t ebx_in, int32_t ecx_in,
                               int32_t stack0, int32_t stack1,
                               int32_t stack2,
                               const ow_nuke_globals *g,
                               const ow_sound_ops *ops)
{
    uint8_t *obj = ow_nuke_alloc(ops);
    double x;
    int32_t half;
    if (obj == NULL)
        return NULL;
    x = (double)ecx_in;
    half = stack0 >> 1;
    obj[0] = 0;
    *(int32_t *)(obj + 4) = 1;
    *(int32_t *)(obj + 8) = ebx_in;
    *(int32_t *)(obj + 0x44) = ecx_in;
    *(int32_t *)(obj + 0x48) = half;
    *(int32_t *)(obj + 0x10) = stack1;
    *(int32_t *)(obj + 0x4C) = stack2;
    *(int32_t *)(obj + 0x14) = pos_a[0];
    *(int32_t *)(obj + 0x18) = pos_a[1];
    *(int32_t *)(obj + 0x1C) = pos_a[2];
    *(int32_t *)(obj + 0x2C) = pos_b[0];
    *(int32_t *)(obj + 0x30) = pos_b[1];
    *(int32_t *)(obj + 0x34) = pos_b[2];
    *(float *)(obj + 0x6C) = (float)x;
    *(float *)(obj + 0x70) = (float)((double)half * *g->scale_c);
    *(float *)(obj + 0x74) = (float)x;
    *(float *)(obj + 0x78) = (float)(x * x);
    return obj;
}

/* batch 115: net_session_update (0x4DA91C) + the
 * +0xF4/+0x174 string accessors. */
int32_t ow_net_session_update(uint8_t *obj,
                              const ow_d3d_ops *ops)
{
    ow_cb_args a;
    uint8_t *inner;
    /* 0x4DA91F..29 passes ESP after reserving 0x84 bytes. Even offline,
     * the initializer writes through EAX before the session gate. */
    uint8_t frame[0x84];
    int32_t init_result;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)frame;
    init_result = ops->call_regs(0x50C660, &a);
    if (*(int32_t *)(obj + 0x14) == 0)
        return init_result;
    inner = (uint8_t *)(uintptr_t)*(int32_t *)(obj + 0x2BD4);
    *(int32_t *)(obj + 0x2BD8) = 0x50;
    *(int32_t *)(obj + 0x2C00) = *(int32_t *)(inner + 0x64);
    *(int32_t *)(obj + 0x2BDC) = *(int32_t *)(inner + 0x58);
    *(int32_t *)(obj + 0x2C08) =
        (int32_t)(uintptr_t)(inner + 0x74);
    *(int32_t *)(obj + 0x2C0C) =
        (int32_t)(uintptr_t)(inner + 0xF4);
    *(int32_t *)(obj + 0x2C18) = *(int32_t *)(inner + 0x54);
    *(int32_t *)(obj + 0x2C1C) = ow_net_combine_4f7100(inner);
    *(int32_t *)(obj + 0x2C20) = *(int32_t *)(inner + 0x68);
    *(int32_t *)(obj + 0x2BD8 + 0x4C) =
        *(int32_t *)(inner + 0x70);
    return ops->set_session_desc(
        (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC4),
        obj + 0x2BD8);
}

char *ow_net_set_str_f4_4f7088(uint8_t *obj, const char *src,
                               const ow_lstrcpy_ops *ops)
{
    return ops->strcpy_fn((char *)(obj + 0xF4), src);
}

uint8_t *ow_net_str_f4_4f709c(uint8_t *obj)
{
    return obj + 0xF4;
}

char *ow_net_set_str_174_4f70a4(uint8_t *obj, const char *src,
                                const ow_lstrcpy_ops *ops)
{
    return ops->strcpy_fn((char *)(obj + 0x174), src);
}

uint8_t *ow_net_str_174_4f70b8(uint8_t *obj)
{
    return obj + 0x174;
}

/* batch 116: local-player helpers + host/join. */
int32_t ow_net_player_reset_4f581c(uint8_t *player)
{
    int32_t at;
    /* 0x4F5823 increments EAX before each [EAX+0x24] store. */
    for (at = 0x28; at <= 0x44; at += 4)
        *(int32_t *)(player + at) = 0;
    *(int32_t *)(player + 4) = 1;
    return (int32_t)(uintptr_t)(player + 0x20);
}

int32_t ow_net_player_claim_4f5844(uint8_t *player)
{
    int32_t i;
    int32_t found = -1;
    for (i = 0; i < 8; i++) {
        if (*(int32_t *)(player + 0x28 + i * 4) == 0) {
            found = i;
            *(int32_t *)(player + 0x28 + i * 4) = 1;
            break;
        }
    }
    return found;
}

int32_t ow_net_player_bump_4f587c(uint8_t *player)
{
    int32_t old = *(int32_t *)(player + 4);
    *(int32_t *)(player + 4) = (old == 1) + 1;
    return old;
}

char *ow_net_set_str_74_4f7074(uint8_t *obj, const char *src,
                               const ow_lstrcpy_ops *ops)
{
    return ops->strcpy_fn((char *)(obj + 0x74), src);
}

static void ow_net_player_register(uint8_t *obj,
                                   const ow_d3d_ops *ops,
                                   int full)
{
    ow_cb_args a;
    uint8_t *player =
        (uint8_t *)(uintptr_t)*(int32_t *)(obj + 0x2C28);
    int32_t v;
    int32_t ptr;
    (void)ow_net_player_reset_4f581c(player);
    if (full) {
        v = *(int32_t *)(player + 0x50);
        (void)ow_net_mod10_4f6040(player, v, 0x8000, 1);
    }
    v = *(int32_t *)(player + 0x50);
    (void)ow_net_mod10_4f6040(player, v, 1, 1);
    if (full) {
        int32_t claim = ow_net_player_claim_4f5844(player);
        v = *(int32_t *)(player + 0x50);
        (void)ow_net_setc_4f5f00(player, v, claim);
        claim = ow_net_player_bump_4f587c(player);
        v = *(int32_t *)(player + 0x50);
        (void)ow_net_set8_4f5ed0(player, v, claim);
    }
    memset(&a, 0, sizeof a);
    a.eax = 0x18;
    ptr = ops->call_regs(0x4D91AC, &a);
    if (ptr != 0) {
        memset(&a, 0, sizeof a);
        a.eax = ptr;
        ptr = ops->call_regs(0x4F502C, &a);
    }
    *(int32_t *)(obj + 0x0C) = 1;
    *(int32_t *)(obj + 0x2C2C) = ptr;
}

static int32_t ow_net_dp_fail(uint8_t *obj, int32_t hr,
                              int call_close,
                              const ow_d3d_ops *ops)
{
    void *dp = (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC4);
    if (call_close)
        (void)ops->dp_close(dp);
    (void)ops->release(dp);
    *(int32_t *)(obj + 0x2BC4) = 0;
    *(int32_t *)(obj + 0x0C) = 0;
    *(int32_t *)(obj + 0x14) = 0;
    return hr;
}

int32_t ow_net_host(uint8_t *obj, const char *desc_name,
                    const ow_lstrcpy_ops *sops,
                    const ow_d3d_ops *ops)
{
    ow_cb_args a;
    uint8_t *inner;
    int32_t hr;
    int32_t r;
    if (*(int32_t *)(obj + 0x14) == 0)
        return (int32_t)0x80004005;
    *(int32_t *)(obj + 8) = 1;
    memset(obj + 0x2BD8, 0, 0x50);
    *(int32_t *)(obj + 0x2BD8) = 0x50;
    memcpy(obj + 0x2BF0,
           (const void *)(uintptr_t)*(int32_t *)(obj + 0x2BC8),
           16);
    inner = (uint8_t *)(uintptr_t)*(int32_t *)(obj + 0x2BD4);
    *(int32_t *)(obj + 0x2C00) = 8;
    *(int32_t *)(obj + 0x2BDC) = *(int32_t *)(inner + 0x58);
    *(int32_t *)(obj + 0x2C08) =
        (int32_t)(uintptr_t)(inner + 0x74);
    *(int32_t *)(obj + 0x2C0C) =
        (int32_t)(uintptr_t)(inner + 0xF4);
    (void)ow_net_set_str_174_4f70a4(inner, desc_name, sops);
    *(int32_t *)(inner + 0x54) = 0;
    *(int32_t *)(inner + 0x64) = 8;
    *(int32_t *)(inner + 0x5C) = 0;
    *(int32_t *)(inner + 0x68) = 0;
    *(int32_t *)(inner + 0x70) = 0;
    *(int32_t *)(obj + 0x2C18) = *(int32_t *)(inner + 0x54);
    *(int32_t *)(obj + 0x2C1C) = ow_net_combine_4f7100(inner);
    *(int32_t *)(obj + 0x2C20) = *(int32_t *)(inner + 0x68);
    *(int32_t *)(obj + 0x2C24) = *(int32_t *)(inner + 0x70);
    hr = ops->dp_open(
        (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC4),
        obj + 0x2BD8, 2);
    if (hr != 0)
        return ow_net_dp_fail(obj, hr, 0, ops);
    (void)ops->dp_get_caps(
        (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC4),
        inner + 0x248, 0);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)obj;
    r = ops->call_regs(0x4DB188, &a);
    if (r != 0)
        return ow_net_dp_fail(obj, r, 1, ops);
    ow_net_player_register(obj, ops, 1);
    return 0;
}

int32_t ow_net_join(uint8_t *obj, const uint8_t *src_desc,
                    const ow_lstrcpy_ops *sops,
                    const ow_d3d_ops *ops)
{
    ow_cb_args a;
    uint8_t *inner;
    uint8_t *buf;
    int32_t hr;
    int32_t r;
    int32_t size = 0x50;
    if (*(int32_t *)(obj + 0x14) == 0)
        return (int32_t)0x80004005;
    *(int32_t *)(obj + 8) = 0;
    (void)ops->dp_close(
        (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC4));
    memset(obj + 0x2BD8, 0, 0x50);
    *(int32_t *)(obj + 0x2BD8) = 0x50;
    memcpy(obj + 0x2BF0,
           (const void *)(uintptr_t)*(int32_t *)(obj + 0x2BC8),
           16);
    memcpy(obj + 0x2BE0, src_desc + 4, 16);
    inner = (uint8_t *)(uintptr_t)*(int32_t *)(obj + 0x2BD4);
    *(int32_t *)(obj + 0x2C0C) =
        (int32_t)(uintptr_t)(inner + 0xF4);
    hr = ops->dp_open(
        (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC4),
        obj + 0x2BD8, 0x81);
    if (hr != 0)
        return ow_net_dp_fail(obj, hr, 1, ops);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)obj;
    r = ops->call_regs(0x4DB188, &a);
    if (r != 0)
        return ow_net_dp_fail(obj, r, 1, ops);
    (void)ops->get_session_desc(
        (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC4), NULL,
        &size);
    memset(&a, 0, sizeof a);
    a.eax = size;
    buf = (uint8_t *)(uintptr_t)ops->call_regs(0x4F4AC0, &a);
    r = ops->get_session_desc(
        (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC4), buf,
        &size);
    (void)ow_net_set_str_74_4f7074(
        inner,
        (const char *)(uintptr_t)*(int32_t *)(buf + 0x30),
        sops);

    *(int32_t *)(inner + 0x58) = *(int32_t *)(buf + 4);
    *(int32_t *)(inner + 0x54) = *(int32_t *)(buf + 0x40);
    (void)ow_net_split_4f70e8(inner, *(int32_t *)(buf + 0x44));
    *(int32_t *)(inner + 0x68) = *(int32_t *)(buf + 0x48);
    *(int32_t *)(inner + 0x70) = *(int32_t *)(buf + 0x4C);
    *(int32_t *)(inner + 0x64) = *(int32_t *)(buf + 0x28);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)buf;
    (void)ops->call_regs(0x4F4BAF, &a);
    ow_net_player_register(obj, ops, 0);
    return r;
}

int32_t ow_net_host_4dacec(uint8_t *obj, int32_t f18,
                           int32_t f1c, int32_t f20, int32_t f24,
                           const char *name_f4,
                           const char *name_174,
                           const ow_lstrcpy_ops *sops,
                           const ow_d3d_ops *ops)
{
    ow_cb_args a;
    uint8_t *inner;
    int32_t hr;
    int32_t r;
    if (*(int32_t *)(obj + 0x14) == 0)
        return (int32_t)0x80004005;
    *(int32_t *)(obj + 8) = 1;
    memset(obj + 0x2BD8, 0, 0x50);
    *(int32_t *)(obj + 0x2BD8) = 0x50;
    memcpy(obj + 0x2BF0,
           (const void *)(uintptr_t)*(int32_t *)(obj + 0x2BC8),
           16);
    inner = (uint8_t *)(uintptr_t)*(int32_t *)(obj + 0x2BD4);
    *(int32_t *)(obj + 0x2C00) = 8;
    *(int32_t *)(obj + 0x2BDC) = *(int32_t *)(inner + 0x58);
    *(int32_t *)(obj + 0x2C08) =
        (int32_t)(uintptr_t)(inner + 0x74);
    *(int32_t *)(obj + 0x2C0C) =
        (int32_t)(uintptr_t)(inner + 0xF4);
    (void)ow_net_set_str_f4_4f7088(inner, name_f4, sops);
    (void)ow_net_set_str_174_4f70a4(inner, name_174, sops);
    *(int32_t *)(inner + 0x54) = 0;
    *(int32_t *)(inner + 0x64) = 8;
    *(int32_t *)(inner + 0x5C) = 0;
    *(int32_t *)(inner + 0x68) = 0;
    *(int32_t *)(inner + 0x70) = 0;
    *(int32_t *)(obj + 0x2C18) = f18;
    *(int32_t *)(obj + 0x2C1C) = f1c;
    *(int32_t *)(obj + 0x2C20) = f20;
    *(int32_t *)(obj + 0x2C24) = f24;
    hr = ops->dp_open(
        (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC4),
        obj + 0x2BD8, 2);
    if (hr != 0)
        return ow_net_dp_fail(obj, hr, 0, ops);
    (void)ops->dp_get_caps(
        (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC4),
        inner + 0x248, 0);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)obj;
    r = ops->call_regs(0x4DB188, &a);
    if (r != 0)
        return ow_net_dp_fail(obj, r, 1, ops);
    ow_net_player_register(obj, ops, 1);
    return 0;
}

/* batch 108: time_now_us (0x4CC318). */
int32_t ow_time_now_us(const ow_time_globals *g,
                       const ow_time_ops *ops)
{
    if (*g->qpc_flag != 0) {
        int32_t lo = 0, hi = 0;
        int32_t ok = ops->query_counter(&lo, &hi);
        double v = (double)hi * 4294967296.0;
        *g->qpc_flag = ok;
        v = (v + (double)(uint32_t)lo) * *g->qpc_scale;
        return (int32_t)(int64_t)v;
    }
    return (int32_t)((uint32_t)ops->time_get_time() * 1000u);
}

/* The two callers ignore EAX. The opening loads of the old interval
 * and raw FPS at 0x4CC39A/0x4CC3A0 are overwritten before use. */
void ow_frame_clock_update(const ow_frame_clock_globals *g,
                           const ow_time_ops *ops)
{
    uint32_t now = (uint32_t)ow_time_now_us(&g->time, ops);
    uint32_t elapsed = now - *g->baseline_us;
    uint32_t cap = *g->cap;
    uint32_t fps, scale, ticks;

    *g->sample_us = now;
    *g->baseline_us = now;
    /* 0x4CC22E..0x4CC240 initializes a zero display rate to 70.
     * Guard invalid uninitialized input and an impossible >1 MHz
     * display rate here too, so the portable core never divides by 0. */
    if (cap == 0)
        cap = 70;
    if (elapsed == 0) {
        elapsed = 1000000u / cap;
        if (elapsed == 0)
            elapsed = 1;
    }
    fps = 1000000u / elapsed;
    *g->previous_scale = *g->scale;
    scale = fps > 12u ? fps : 12u;
    if (scale > cap)
        scale = cap;
    ticks = 70u / scale;
    *g->scale = scale;
    *g->ticks = ticks != 0 ? ticks : 1u;

    /* 0x5246F4 and 0x5246FC are doubles. Convert the unsigned
     * interval once per result, with no intermediate float rounding. */
    *g->frames_60hz = (float)((double)elapsed * 0.00006);
    if (*g->frames_60hz == 0.0f)
        *g->frames_60hz = 0.01f;
    *g->seconds = (float)((double)elapsed * 0.000001);
    if (*g->seconds == 0.0f)
        *g->seconds = 0.01f;
    if (*g->seconds > 0.5f)
        *g->seconds = 0.5f;
    ++*g->frame_count;
    *g->fps = fps;
    *g->elapsed_us = elapsed;
}

/* 0x4CC5DC divides one million by an unsigned microsecond
 * interval. A zero interval uses the cap before the signed floor. */
int32_t ow_frame_rate(uint32_t elapsed, int32_t cap)
{
    int32_t rate = elapsed ? (int32_t)(1000000u / elapsed) : cap;
    return rate > 0 ? rate : 1;
}

/* batch 119: net_init (0x4D9CB0) + shutdown + name. */
static int32_t ow_net_new_ctor(const ow_d3d_ops *ops,
                               int32_t size, uint32_t ctor_va,
                               int32_t ctor_edx)
{
    ow_cb_args a;
    int32_t p;
    memset(&a, 0, sizeof a);
    a.eax = size;
    p = ops->call_regs(0x4D91AC, &a);
    if (p != 0) {
        memset(&a, 0, sizeof a);
        a.eax = p;
        a.edx = ctor_edx;
        p = ops->call_regs(ctor_va, &a);
    }
    return p;
}

int32_t ow_net_init(uint8_t *obj, int32_t guid_ptr,
                    const ow_net_init_globals *g,
                    const ow_lstrcpy_ops *sops,
                    const ow_d3d_ops *ops)
{
    ow_cb_args a;
    int32_t p;
    int32_t at;
    *(int32_t *)(obj + 0x2BC0) = 0;
    *(int32_t *)(obj + 0x2BC4) = 0;
    *(int32_t *)(obj + 0) = 0;
    *(int32_t *)(obj + 0x2BC8) = guid_ptr;
    p = ow_net_new_ctor(ops, 0x28, 0x4F7AC8, 0);
    *(int32_t *)(obj + 0x2BD0) = p;
    p = ow_net_new_ctor(ops, 0x278, 0x4F68AC,
                        *(int32_t *)(obj + 0x2BC8));
    *(int32_t *)(obj + 0x2BD4) = p;
    p = ow_net_new_ctor(ops, 0x17C, 0x4F5898, 0);
    *(int32_t *)(obj + 0x2C2C) = 0;
    *(int32_t *)(obj + 0x2C30) = 0;
    *(int32_t *)(obj + 0x2C28) = p;
    *(int32_t *)(obj + 0x2BCC) = 0;
    memset(&a, 0, sizeof a);
    a.eax = *(int32_t *)(obj + 0x2BD0);
    *(int32_t *)(obj + 0x18) = ops->call_regs(0x4F7B40, &a);
    *(int32_t *)(obj + 8) = 0;
    *(int32_t *)(obj + 0x10) = 0;
    *(int32_t *)(obj + 0x14) = 0;
    (void)sops->strcpy_fn((char *)(obj + 0x2B40), g->name);
    *(int32_t *)(obj + 0x2978) = 0;
    *(int32_t *)(obj + 0x0C) = 0;
    *(int32_t *)(obj + 0x1C) = 0;
    *(int32_t *)(obj + 0x2B00) = 1;
    *(uint16_t *)(obj + 0x2B04) = 0;
    *(int32_t *)(obj + 0x2B0C) = 1;
    *(uint16_t *)(obj + 0x2B10) = 0;
    *(int32_t *)(obj + 0x2B18) = 1;
    *(uint16_t *)(obj + 0x2B1C) = 0;
    *(int32_t *)(obj + 0x2B24) = 1;
    *(uint16_t *)(obj + 0x2B28) = 0;
    for (at = 4; ; at += 4) {
        *(int32_t *)((uint8_t *)g->tables + 0x20 + at) = 0;
        *(int32_t *)((uint8_t *)g->tables + 0x40 + at) = 0;
        *(int32_t *)((uint8_t *)g->tables + 0x60 + at) = 0;
        *(int32_t *)((uint8_t *)g->tables + at) = 0;
        if (at == 0x20)
            break;
    }
    return (int32_t)(uintptr_t)obj;
}

static void ow_net_delete_sub(const ow_d3d_ops *ops, int32_t p,
                              uint32_t dtor_va)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = p;
    p = ops->call_regs(dtor_va, &a);
    memset(&a, 0, sizeof a);
    a.eax = p;
    (void)ops->call_regs(0x4D9220, &a);
}

int32_t ow_net_shutdown_4d9e08(uint8_t *obj,
                               const ow_d3d_ops *ops)
{
    int32_t p = *(int32_t *)(obj + 0x2C2C);
    if (p != 0)
        ow_net_delete_sub(ops, p, 0x4F5058);
    p = *(int32_t *)(obj + 0x2BD0);
    if (p != 0)
        ow_net_delete_sub(ops, p, 0x4F7B08);
    p = *(int32_t *)(obj + 0x2BD4);
    if (p != 0)
        ow_net_delete_sub(ops, p, 0x4F6A28);
    p = *(int32_t *)(obj + 0x2C28);
    if (p != 0)
        ow_net_delete_sub(ops, p, 0x4F5A0C);
    if (*(int32_t *)(obj + 0x2BC4) != 0) {
        (void)ops->dp_close(
            (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC4));
        (void)ops->release(
            (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC4));
        *(int32_t *)(obj + 0x2BC4) = 0;
    }
    if (*(int32_t *)(obj + 0x2BC0) != 0) {
        (void)ops->release(
            (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC0));
        *(int32_t *)(obj + 0x2BC0) = 0;
    }
    /* the game repeats both blocks against the now-
     * zeroed fields; both are no-ops here */
    return (int32_t)(uintptr_t)obj;
}

char *ow_net_set_name_4d9f08(uint8_t *obj, const char *src,
                             const ow_lstrcpy_ops *ops)
{
    return ops->strcpy_fn((char *)(obj + 0x2B40), src);
}

uint8_t *ow_net_name_4d9f1c(uint8_t *obj)
{
    return obj + 0x2B40;
}

/* batch 120: particle_spawn (0x431EC8). */
uint8_t *ow_particle_spawn(const int32_t *pos, int32_t size,
                           int32_t kind,
                           const ow_particle_globals *g)
{
    int32_t at = 0;
    int32_t index = 0;
    const uint8_t *kind_rec;
    uint8_t *rec;
    for (;;) {
        if (g->pool[at] == 0)
            break;
        at += 0x30;
        index++;
        if (at >= 0x12C0) {
            index = -1;
            break;
        }
    }
    if (index < 0)
        return NULL;
    kind_rec = g->kinds + (int32_t)(int8_t)kind * 0x18;
    if (kind_rec[0x16] == 0)
        return NULL;
    rec = g->pool + index * 0x30;
    rec[0] = 1;
    rec[1] = 0;
    *(uint16_t *)(rec + 6) = 0;
    rec[2] = (uint8_t)index;
    *(uint16_t *)(rec + 4) = (uint16_t)size;
    rec[0x0A] = 0;
    rec[9] = 0;
    rec[8] = kind_rec[4];
    *(int32_t *)(rec + 0x0C) = (int32_t)(uintptr_t)kind_rec;
    *(int32_t *)(rec + 0x10) = pos[0];
    *(int32_t *)(rec + 0x14) = pos[1];
    *(int32_t *)(rec + 0x1C) = 0;
    *(int32_t *)(rec + 0x20) = 0;
    *(int32_t *)(rec + 0x24) = 0;
    *(int32_t *)(rec + 0x18) = pos[2];
    return rec;
}

/* batch 120: comet_spawn (0x486F60). */
int32_t ow_comet_spawn(const int32_t *mission_global,
                       const ow_sound_ops *ops)
{
    ow_cb_args a;
    uint8_t def[0x44];
    int32_t r;
    memset(def, 0, sizeof def);
    def[1] = 3;
    *(int32_t *)(def + 0x0C) = 0x9880;
    *(uint16_t *)(def + 0x2C) = 0x28;
    memset(&a, 0, sizeof a);
    a.eax = *mission_global;
    a.edx = 0x28;
    r = ops->call_regs(0x4B6814, &a);
    *(uint16_t *)(def + 0x2E) = (uint16_t)r;
    memset(&a, 0, sizeof a);
    r = ops->call_regs(0x4C65D9, &a);
    *(int32_t *)(def + 0x10) = -(r & 0x1FF) - 0x80;
    memset(&a, 0, sizeof a);
    r = ops->call_regs(0x4C65D9, &a);
    *(int32_t *)(def + 0x18) = r & 0xFFF;
    *(uint16_t *)(def + 0x38) = 0xF0;
    *(uint16_t *)(def + 0x42) = 0x7D00;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)def;
    return ops->call_regs(0x4AA084, &a);
}

/* batch 121: player_take_hit (0x471C5C), transcribed
 * over its stack frame (the [esp+0x1A] dword and
 * [esp+0x1C] word alias, zero-initialised here where
 * the original leaves the high bytes as stack
 * residue). */
static uint32_t hud_rd32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}
static uint16_t hud_rd16(const uint8_t *p, size_t at)
{
    uint16_t v;
    memcpy(&v, p + at, 2);
    return v;
}
static void hud_wr32(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}
static void hud_wr16(uint8_t *p, size_t at, uint16_t v)
{
    memcpy(p + at, &v, 2);
}
static int32_t hud_va(const ow_sound_ops *ops, uint32_t va,
                      int32_t eax, int32_t edx, int32_t ebx,
                      int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return ops->call_regs(va, &a);
}

int32_t ow_player_take_hit(uint8_t *unit, int32_t edx_in,
                         int32_t ebx_in, int32_t ecx_in,
                         int32_t *view,
                         const ow_hit_globals *g,
                         const ow_sound_ops *ops)
{
    uint8_t fr[0x24];
    int32_t eax;
    int32_t mode;
    memset(fr, 0, sizeof fr);
    hud_wr32(fr, 0x14, (uint32_t)(uintptr_t)unit);
    hud_wr16(fr, 0x1C, (uint16_t)ebx_in);
    hud_wr32(fr, 0x20, (uint32_t)ecx_in);
    mode = (int32_t)hud_rd32(fr, 0x1A) >> 16;
    eax = mode;
    if (mode == -3) {
        return hud_va(ops, 0x456EA4,
                      (int32_t)(uintptr_t)(unit + 0x44), 0, 0, 0);
    }
    if (unit[0x462B] != 0)
        return eax;
    if ((int32_t)hud_rd32(unit, 0) == 1)
        return eax;
    if (((int32_t)hud_rd32(unit, 0x1E) >> 16) < 1)
        return eax;
    if (((int32_t)hud_rd32(unit, 0x460E) >> 16) > 0)
        return eax;
    if (mode < 0) {
        if (mode != -4)
            return eax;
        unit[0x461A] = 0x3C;
        return (int32_t)(uintptr_t)unit; /* 0x471CE7 */
    }
    if (view != NULL) {
        int32_t ang;
        int32_t d;
        /* 0x471D0B normalizes the packed X component in place. */
        if ((*view >> 16) == 0)
            *view |= 0x10000;
        ang = ow_atan2_fixed(g->atan2_table,
                             -(int32_t)(int16_t)*view,
                             -(*view >> 16));
        d = (int32_t)(int16_t)(uint16_t)(
            (uint16_t)ang - hud_rd16(unit, 0x2A8));
        {
            int32_t ad = d < 0 ? -d : d;
            if (ad <= 0x200) {
                hud_wr16(unit, 0x278, 0x200);
            } else if (ad >= 0x600) {
                hud_wr16(unit, 0x278, 0xFE00);
            } else if (d > 0x200) {
                hud_wr16(unit, 0x27C, 0x200);
                hud_wr16(unit, 0x27A, 0xFE00);
            } else {
                hud_wr16(unit, 0x27C, 0xFE00);
                hud_wr16(unit, 0x27A, 0x200);
            }
        }
        (void)d;
    }
    hud_wr16(unit, 0xAA, 0x258);
    hud_wr16(unit, 0xA8, 0);
    if (unit[0x4B] != 0) {
        double k = *g->scale;
        int32_t ibk = (int32_t)(
            (double)(int16_t)hud_rd16(fr, 0x1C) * k);
        int32_t iak = (int32_t)(
            (double)(int16_t)hud_rd16(fr, 0x20) * k + 1.0);
        hud_wr16(fr, 0x1C, (uint16_t)ibk);
        hud_wr32(fr, 0x20, (uint32_t)iak);
        if ((int16_t)iak > (int16_t)hud_rd32(fr, 0x1C))
            hud_wr32(fr, 0x20, hud_rd32(fr, 0x1C));
    }
    {
        int32_t v = ((int32_t)hud_rd32(fr, 0x1A) >> 16) + 3;
        int32_t q = v / 5;
        int32_t di = (int32_t)(uint16_t)(
            hud_rd16(fr, 0x1C) - hud_rd16(unit, 0x4604));
        int32_t t = ((int32_t)hud_rd32(unit, 0x4602) >> 16) -
            (int16_t)q;
        hud_wr16(fr, 0x1C, (uint16_t)di);
        if (t < 0)
            t = 0;
        hud_wr16(unit, 0x4604, (uint16_t)t);
        if ((int16_t)hud_rd32(fr, 0x1C) <
            (int16_t)hud_rd32(fr, 0x20))
            hud_wr16(fr, 0x1C, (uint16_t)hud_rd32(fr, 0x20));
    }
    mode = (int32_t)hud_rd32(fr, 0x1A) >> 16;
    if (mode < 1)
        return eax;
    if (mode > 5) {
        int32_t r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0);
        if ((r & 0xF) <= mode) {
            int32_t edx;
            r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0);
            edx = (r & 1) * 5;
            r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0);
            eax = (r & 1) + 1;
            (void)hud_va(ops, 0x433B54, eax, edx,
                         (int32_t)(uintptr_t)(unit + 0x24), 0);
        }
    } else {
        int32_t r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0);
        if ((r & 3) == 0) {
            int32_t edx;
            r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0);
            edx = (r & 1) * 5;
            (void)hud_va(ops, 0x433B54, 1, edx,
                         (int32_t)(uintptr_t)(unit + 0x24), 0);
        }
    }
    {
        int32_t subw = (int32_t)hud_rd32(fr, 0x1C);
        hud_wr16(unit, 0x20,
                 (uint16_t)(hud_rd16(unit, 0x20) -
                            (uint16_t)subw));
    }
    {
        int32_t r;
        r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0);
        hud_wr32(fr, 0, (uint32_t)((r & 0x3F) +
            (int32_t)hud_rd32(unit, 0x298) - 0x20));
        r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0);
        hud_wr32(fr, 4, (uint32_t)((r & 0x3F) +
            (int32_t)hud_rd32(unit, 0x29C) - 0x20));
        r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0);
        hud_wr32(fr, 8, (uint32_t)((r & 0x3F) +
            (int32_t)hud_rd32(unit, 0x2A0) - 0x20));
        if ((int16_t)edx_in != 0x64)
            (void)ow_particle_spawn((const int32_t *)fr, 0x40,
                                    0x0C, g->particles);
    }
    mode = (int32_t)hud_rd32(fr, 0x1A) >> 16;
    if (mode >= 0x19) {
        hud_wr32(unit, 0x3D8, (uint32_t)-0x32);
        hud_wr32(unit, 0xBC, 0x230);
        if (((int32_t)hud_rd32(unit, 0x1E) >> 16) > 0) {
            int32_t flag =
                (int32_t)((hud_rd32(unit, 0x43) >> 24) == 0);
            *g->g_fa265c = flag + 0x30;
            *g->g_fa2684 = (int32_t)(uintptr_t)g->g_fa2730;
            memcpy(g->g_fa2730, unit + 0x298, 12);
            (void)hud_va(ops, 0x4AE6B4, 0, 0, 0, 0);
        }
    }
    (void)hud_va(ops, 0x441754,
                 (int32_t)(uintptr_t)(unit + 0x56C), 1,
                 (int32_t)hud_rd32(unit, 0x1E) >> 16, -1);
    (void)hud_va(ops, 0x441754,
                 (int32_t)(uintptr_t)(unit + 0x56C), 9,
                 (int32_t)hud_rd32(unit, 0x4602) >> 16, -1);
    eax = (int16_t)hud_rd16(unit, 0x20); /* 0x471FED..F9 */
    if (eax > 0)
        return eax;
    if (unit[0x4B] == 0) {
        *g->g_fa265c = 0x4E;
        *g->g_fa2684 = (int32_t)(uintptr_t)g->g_fa2730;
        memcpy(g->g_fa2730, unit + 0x298, 12);
        (void)hud_va(ops, 0x4AE6B4, 0, 0x300, 2,
                     (int32_t)(uintptr_t)(unit + 0x298));
        (void)ow_particle_spawn(
            (const int32_t *)(unit + 0x298), 0x300, 2,
            g->particles);
    }
    if (((int32_t)hud_rd32(unit, 0x460E) >> 16) == 0) {
        int32_t active = hud_va(ops, 0x455578, 0, 0, 0, 0);
        if ((active & 0xFF) != 0) {
            hud_wr16(unit, 0x4610, 0xA);
            /* 0x472071 uses SAR, preserving the -1 sentinel. */
            *g->g_748510 = (int32_t)(int8_t)unit[0x47];
        } else {
            hud_wr16(unit, 0x4610, 0x1F4);
        }
    }
    unit[0x75] = 1;
    {
        int32_t dh = unit[0x49];
        unit[0x76] = 1;
        if (dh != 0) {
            (void)hud_va(ops, 0x42F494,
                         (int32_t)(uintptr_t)(unit + 0x44),
                         0, 0, 0);
            return eax;
        }
        if (unit[0x5D] != 0) {
            if (unit[0x77] == 0) {
                unit[0x292] = 0x0E;
                return eax;
            }
            (void)ow_particle_spawn((const int32_t *)fr, 0x140,
                                    0x0C, g->particles);
            hud_wr32(unit, 0xB4, 0);
            hud_wr32(unit, 0xB8, 0);
            hud_wr32(unit, 0xBC, 0);
            hud_wr32((uint8_t *)(uintptr_t)hud_rd32(unit, 0x13C),
                     0x0C, 0);
            unit[0x75] = 0;
            return eax;
        }
        if (unit[0x77] != 0) {
            hud_wr32(unit, 0xB8, 0);
            hud_wr32(unit, 0xBC, 0);
            hud_wr32(unit, 0xB4, 0);
            hud_wr32((uint8_t *)(uintptr_t)hud_rd32(unit, 0x13C),
                     0x0C, 0);
            unit[0x75] = (uint8_t)dh;
            return eax;
        }
    }
    {
        int32_t r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0);
        unit[0x292] = (uint8_t)((r % 6) + 0xF);
    }
    mode = (int32_t)hud_rd32(fr, 0x1A) >> 16;
    if (mode >= 0x19)
        unit[0x292] = 0x10;
    if (unit[0x4B] != 0)
        unit[0x292] = 0x14;
    if (unit[0x292] != 0x12)
        return eax;
    {
        uint8_t *tgt =
            (uint8_t *)(uintptr_t)hud_rd32(unit, 0x144);
        int32_t r;
        if (tgt == NULL)
            return eax;
        hud_wr32(tgt, 0xEC, hud_rd32(unit, 0x298));
        hud_wr32(tgt, 0xF0, hud_rd32(unit, 0x29C));
        hud_wr32(tgt, 0xF4, hud_rd32(unit, 0x2A0) + 0x60);
        r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0);
        if ((r & 1) != 0) {
            r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0) >> 0xB;
            hud_wr32(unit, 0xF4, 0x190);
            hud_wr32(unit, 0xE4, (uint32_t)r);
        } else {
            r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0) >> 0xB;
            hud_wr32(unit, 0xF4, 0xFFFFFE70u);
            hud_wr32(unit, 0xE4, (uint32_t)-r);
        }
        r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0);
        if ((r & 1) != 0) {
            r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0) >> 0xB;
            hud_wr32(unit, 0xF0, 0x190);
            hud_wr32(unit, 0xE8, (uint32_t)r);
        } else {
            r = hud_va(ops, 0x4C65D9, 0, 0, 0, 0) >> 0xB;
            hud_wr32(unit, 0xF0, 0xFFFFFE70u);
            hud_wr32(unit, 0xE8, (uint32_t)-r);
        }
        hud_wr32(unit, 0xEC, 0x4B);
        hud_wr16(tgt, 0xE4, hud_rd16(unit, 0x2A4));
        hud_wr16(tgt, 0xE6, hud_rd16(unit, 0x2A6));
        hud_wr16(tgt, 0xE8, hud_rd16(unit, 0x2A8));
    }
    return eax;
}

/* 0x4556F8 tail-calls 0x4F70C4. The packed match options
 * below use 0x4F7140 and 0x4F713C on the same object. */
int32_t ow_net_mode(const uint8_t *settings)
{
    int32_t mode;
    memcpy(&mode, settings + 0x54, sizeof mode);
    return mode;
}

static uint32_t net_rule_mask(ow_net_rule field)
{
    if (field == OW_NET_SCORE)
        return 0x7FFu;
    return field < OW_NET_SCORE ? 0xFFu : 1u;
}

uint32_t ow_net_rule_read(const uint8_t *settings, ow_net_rule field)
{
    uint32_t word, value;
    memcpy(&word, settings + 0x68, sizeof word);
    value = (word >> field) & net_rule_mask(field);
    return field == OW_NET_SCORE ? 10u * value : value;
}

uint8_t *ow_net_rule_write(uint8_t *settings, ow_net_rule field, int32_t value)
{
    uint32_t word, mask = net_rule_mask(field);
    /* The IDIV at 0x45587F precedes masking, including for negatives. */
    if (field == OW_NET_SCORE)
        value /= 10;
    memcpy(&word, settings + 0x68, sizeof word);
    word = (word & ~(mask << field)) | (((uint32_t)value & mask) << field);
    memcpy(settings + 0x68, &word, sizeof word);
    return settings; /* 0x4F713C leaves the object in EAX. */
}

/* 0x455730 distinguishes a present slot with a zero dword at +0x10
 * from a missing id. The slot order need not match the player ids. */
int32_t ow_net_slot_status(int32_t id, const uint8_t *session)
{
    const uint8_t *slot = ow_net_find_slot_4f5b44(session, id);
    uint32_t state;
    if (!slot)
        return 0;
    memcpy(&state, slot + 0x10, sizeof state);
    return state ? 1 : 2;
}

/* batch 122: net_player_present_455704 (0x455704). */
int32_t ow_net_player_present_455704(int32_t index,
                                     const ow_net_fwd_globals *g)
{
    if (index < 0 || index >= 8)
        return 0;
    return ow_net_find_slot_4f5b44(g->net_obj, index) != NULL
        ? 1 : 0;
}

static void load_assets_name(char *buf, const uint8_t *world,
                             const uint8_t *rec,
                             const ow_load_assets_globals *g)
{
    int32_t index = (int32_t)(int8_t)rec[5]
        + 2 * (int32_t)(int8_t)rec[6];
    uint32_t selector = *(const uint32_t *)(world + 0x138);
    const char *const *table = selector == 0 ? g->table_mj
        : selector == 1 ? g->table_md : g->table_ma;
    strcpy(buf, table[index]);
    strcat(buf, ".dpc");
}

static void load_assets_append(uint8_t *world, const char *buf)
{
    char *list = (char *)(world + 0xAA4);
    int32_t j = 0;
    if (*(const int32_t *)(world + 0x140) > 0) {
        for (;;) {
            const char *entry = list + (size_t)j * 0x12C;
            size_t len_buf = strlen(buf);
            size_t len_entry = strlen(entry);
            size_t n = len_buf >= len_entry ? len_entry : len_buf;
            if (ow_strnicmp(buf, entry, (int32_t)n) == 0)
                return;
            j++;
            if (j >= *(const int32_t *)(world + 0x140))
                break;
        }
    }
    strcpy(list + (size_t)*(const int32_t *)(world + 0x140) * 0x12C,
           buf);
    *(int32_t *)(world + 0x140) += 1;
}

/* batch 122: mission_load_assets (0x48CFB0). The
 * name buffer is one list entry wide; the original
 * sprintf writes into its 0x58-byte frame, which the
 * shipped names (at most 10 chars + ".dpc") never
 * reach the locals of. */
void ow_mission_load_assets(uint8_t *world,
                            const ow_load_assets_globals *g,
                            const ow_net_fwd_globals *net)
{
    char buf[0x12C];
    if ((ow_net_game_active(net) & 0xFF) == 0) {
        int32_t off = 0;
        int32_t index = 0;
        for (;;) {
            uint8_t *rec;
            if (!(index < *g->setup_count + 1))
                break;
            rec = g->setup_records + off;
            if (*g->clear_class != 0)
                rec[6] = 0;
            load_assets_name(buf, world, rec, g);
            load_assets_append(world, buf);
            index++;
            off += 0x1C;
        }
    } else {
        int32_t off = 0;
        int32_t index = 0;
        for (;;) {
            if (ow_net_player_present_455704(index, net) != 0) {
                load_assets_name(buf, world,
                                 g->setup_records + off, g);
                load_assets_append(world, buf);
            }
            index++;
            off += 0x1C;
            if (index >= 8)
                break;
        }
    }
}

/* batch 123: snd_load_4d2f20 (0x4D2F20). The 0x4D363C
 * loader stays by VA through the stack-neutral regs
 * caller; the register fields carry the dumped
 * residues at the call (EAX slot id, EDX channel,
 * EBX pair offset, ECX session). */
int32_t ow_snd_load_4d2f20(int32_t obj, const char *path,
                           int32_t id,
                           const ow_qmixer_globals *g,
                           const ow_qmixer_ops *ops,
                           const ow_sound_ops *vops)
{
    int32_t found = -1;
    int32_t i = 0;
    int32_t off;
    int32_t polar[3];
    ow_cb_args a;
    if (*g->disabled != 0 || *g->session == 0)
        return -1;
    for (;;) {
        if (g->slots[i * 2] == -1 && g->slots[i * 2 + 1] == 0) {
            found = i;
            g->slots[i * 2] = id;
            i = 0x3C;
        }
        i++;
        if (!(i < 0x32))
            break;
    }
    if (found == -1)
        return -1;
    off = found * 2;
    if (g->slots[off] == -1)
        return -1;
    (void)ops->enable_channel(*g->session, *g->channel, 0, 0);
    memset(&a, 0, sizeof a);
    a.eax = g->slots[off];
    a.edx = *g->channel;
    a.ebx = found * 8;
    a.ecx = *g->session;
    a.stack[0] = obj;
    a.stack[1] = *g->session;
    a.stack[2] = (int32_t)(uintptr_t)path;
    a.stack[3] = 0;
    a.stack[4] = 0x10;
    g->slots[off + 1] = vops->call_regs(0x4D363C, &a);
    polar[0] = g->polar_pos[0];
    polar[1] = g->polar_pos[1];
    polar[2] = g->polar_pos[2];
    (void)ops->set_polar_position(*g->session, *g->channel, 0,
                                  polar);
    return 0;
}

/* batch 123: snd_free_4d31d4 (0x4D31D4). Buffers are
 * the original's two 0x80 frame halves. */
void ow_snd_free_4d31d4(int32_t slot, const ow_qmixer_globals *g,
                        const ow_qmixer_ops *ops,
                        const ow_sound_ops *vops)
{
    char text_err[0x80];
    char text_12[0x80];
    int32_t err;
    if (*g->disabled != 0)
        return;
    if (*g->session == 0)
        return;
    if (g->slots[slot * 2 + 1] == 0)
        return;
    err = ops->free_wave(*g->session, g->slots[slot * 2 + 1]);
    if (err != 0 && *g->disabled == 0) {
        int32_t last = ops->get_last_error();
        (void)ops->get_error_text(last, text_err, 0x80);
        (void)ops->get_error_text(0x12, text_12, 0x80);
        if (err == 0xB && *g->error_shown == 0
            && ow_strcmp(text_err, text_12) == 0) {
            ow_cb_args a;
            *g->error_shown = 1;
            memset(&a, 0, sizeof a);
            a.stack[0] = 0x11;
            (void)vops->call_regs(0x5023B0, &a);
        }
    }
    g->slots[slot * 2 + 1] = 0;
    g->slots[slot * 2] = -1;
}

/* batch 123: snd_channel_done_4d32ac (0x4D32AC). */
int32_t ow_snd_channel_done_4d32ac(const ow_qmixer_globals *g,
                                   const ow_qmixer_ops *ops)
{
    if (*g->disabled != 0 || *g->session == 0)
        return 1;
    return ops->is_channel_done(*g->session, *g->channel);
}

/* batch 124: the family's shared error-0xB report.
 * Returns the EAX value the dumped block leaves
 * (err while disabled, the second GetErrorText
 * result, the shown byte, the strcmp result, or
 * the message result). */
static int32_t snd_error_report(int32_t err,
                                const ow_qmixer_globals *g,
                                const ow_qmixer_ops *ops,
                                const ow_sound_ops *vops)
{
    char text_err[0x80];
    char text_12[0x80];
    int32_t eax;
    if (*g->disabled != 0)
        return err;
    (void)ops->get_error_text(ops->get_last_error(), text_err,
                              0x80);
    eax = ops->get_error_text(0x12, text_12, 0x80);
    if (err != 0xB)
        return eax;
    eax = (int32_t)*g->error_shown;
    if (eax != 0)
        return eax;
    eax = ow_strcmp(text_err, text_12);
    if (eax != 0)
        return eax;
    {
        ow_cb_args a;
        *g->error_shown = 1;
        memset(&a, 0, sizeof a);
        a.stack[0] = 0x11;
        return vops->call_regs(0x5023B0, &a);
    }
}

/* batch 124: snd_free_callback_4d2ff8 (0x4D2FF8). */
void ow_snd_free_callback_4d2ff8(int32_t a1, int32_t a2,
                                 int32_t slot,
                                 const ow_qmixer_globals *g,
                                 const ow_qmixer_ops *ops,
                                 const ow_sound_ops *vops)
{
    int32_t err;
    if (*g->disabled != 0)
        return;
    if (*g->session == 0)
        return;
    if ((uint32_t)slot >= 0x32)
        return;
    if (g->slots[slot * 2 + 1] == 0)
        return;
    if (ops->is_channel_done(*g->session, *g->channel) == 0) {
        int32_t out_a = 0;
        int32_t out_b = 0;
        err = ops->get_play_position(*g->session, a1, &out_b,
                                     &out_a, 1);
        if (err != 0)
            (void)snd_error_report(err, g, ops, vops);
        if (a2 == out_b)
            return;
    }
    err = ops->free_wave(*g->session, g->slots[slot * 2 + 1]);
    if (err != 0)
        (void)snd_error_report(err, g, ops, vops);
    g->slots[slot * 2 + 1] = 0;
    g->slots[slot * 2] = -1;
}

/* batch 124: snd_play_4d32e0 (0x4D32E0). */
int32_t ow_snd_play_4d32e0(int32_t obj, int32_t id,
                           const ow_qmixer_globals *g,
                           const ow_qmixer_ops *ops,
                           const ow_sound_ops *vops)
{
    int32_t params[9];
    int32_t found = 0;
    int32_t i = 0;
    int32_t err;
    if (*g->disabled != 0)
        return obj;
    if (*g->session == 0)
        return obj;
    for (;;) {
        if (g->slots[i * 2] == id && g->slots[i * 2 + 1] != 0) {
            found = i;
            i = 0x32;
        } else if (g->slots[i * 2] == id
                   && g->slots[i * 2 + 1] == 0) {
            return i;
        }
        i++;
        if (!(i < 0x32))
            break;
    }
    if (g->slots[found * 2] == -1)
        return found * 8;
    if (g->slots[found * 2 + 1] == 0)
        return found * 8;
    memset(params, 0, sizeof params);
    params[3] = (int32_t)(uintptr_t)g->free_callback;
    params[0] = 0x24;
    params[4] = found;
    err = ops->set_volume(*g->session, *g->channel, 0,
                          *g->volume / 2);
    if (err != 0)
        (void)snd_error_report(err, g, ops, vops);
    err = ops->play_ex(*g->session, *g->channel, 0,
                       g->slots[found * 2 + 1], 0, params);
    if (err == 0)
        return 0;
    return snd_error_report(err, g, ops, vops);
}

/* batch 124: snd_stop_4d34f0 (0x4D34F0). */
void ow_snd_stop_4d34f0(const ow_qmixer_globals *g,
                        const ow_qmixer_ops *ops,
                        const ow_sound_ops *vops)
{
    int32_t err;
    if (*g->disabled != 0)
        return;
    if (*g->session == 0)
        return;
    err = ops->set_volume(*g->session, *g->channel, 0, 0);
    if (err != 0)
        (void)snd_error_report(err, g, ops, vops);
    err = ops->flush_channel(*g->session, *g->channel, 0);
    if (err != 0)
        (void)snd_error_report(err, g, ops, vops);
}

/* sound_activate (0x4D03D4) and sound_deactivate (0x4D0488).
 * Caller EAX is observable only when no activation is attempted. */
int32_t ow_sound_set_active(int32_t eax_in, int32_t active, int32_t *state,
                            ow_qmix_activate_fn activate,
                            const ow_qmixer_globals *g,
                            const ow_qmixer_ops *ops,
                            const ow_sound_ops *vops)
{
    int32_t session, result;
    if (*g->disabled != 0)
        return eax_in;
    session = *g->session;
    if (session == 0)
        return eax_in;
    result = activate(session, active);
    if (result != 0)
        result = snd_error_report(result, g, ops, vops);
    *state = active;
    return result;
}

/* batch 125: lightning_sweep (0x4385C4). 0.0625 is
 * a power of two, so the double product below is
 * exact where the x87 chain is, and the cast is
 * float_round's chop. */
static int32_t lightning_lerp(int32_t base, int32_t d, int32_t i)
{
    int32_t prod = (int32_t)((uint32_t)d * (uint32_t)i);
    return (int32_t)((double)prod * 0.0625 + (double)base);
}

static int32_t lightning_rand(const ow_sound_ops *vops)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    return vops->call_regs(0x4C65D9, &a);
}

void ow_lightning_sweep(uint8_t *recs, int32_t count,
                        const ow_lightning_sweep_globals *g,
                        const ow_sound_ops *vops)
{
    int32_t index = 0;
    uint8_t *rec = recs;
    if (count <= 0)
        return;
    for (;;) {
        if (rec[0] != 0) {
            const int32_t *target;
            int32_t d[3];
            int32_t phase = *(int32_t *)(rec + 0xD0) + 0x100;
            int32_t step = 0;
            int32_t i = 0;
            int32_t *out = (int32_t *)rec;
            *(int32_t *)(rec + 0xD0) = phase;
            if (phase > 0xFFF)
                *(int32_t *)(rec + 0xD0) = phase - 0x1000;
            target = (const int32_t *)(uintptr_t)(uint32_t)
                *(const int32_t *)(rec + 0xDC);
            d[0] = target[0] - *(const int32_t *)(rec + 0xE0);
            d[1] = target[1] - *(const int32_t *)(rec + 0xE4);
            d[2] = target[2] - *(const int32_t *)(rec + 0xE8);
            for (;;) {
                out[1] = lightning_lerp(
                    *(const int32_t *)(rec + 0xE0), d[0], i);
                out[2] = lightning_lerp(
                    *(const int32_t *)(rec + 0xE4), d[1], i);
                out[3] = lightning_lerp(
                    *(const int32_t *)(rec + 0xE8), d[2], i);
                if ((int32_t)(int8_t)rec[0xD8] == 1) {
                    if (i > 0 && i < 0x10) {
                        int32_t dist = ow_vec3_distance(
                            (const int32_t *)(uintptr_t)(uint32_t)
                                *(const int32_t *)(rec + 0xDC),
                            (const int32_t *)(rec + 0xE0));
                        int32_t half =
                            (int32_t)((double)dist * 0.0625) >> 1;
                        int32_t mid;
                        if (half < 4)
                            half = 4;
                        mid = half / 2;
                        out[1] += lightning_rand(vops) % half
                            - mid;
                        out[2] += lightning_rand(vops) % half
                            - mid;
                        out[3] += lightning_rand(vops) % half
                            - mid;
                    }
                } else {
                    int32_t amp = 0;
                    if (i > 0 && i < 0x10)
                        amp = ow_sin_4c51c4(
                            g->sin_table,
                            *(const int32_t *)(rec + 0xD0) + step)
                            >> 4;
                    if (i == 1 || i == 0xF)
                        amp >>= 2;
                    if (i == 2 || i == 0xE)
                        amp >>= 1;
                    if (rec[0xD4] != 0)
                        amp >>= 3;
                    if (*(const int32_t *)(rec + 0xD0) > 0x800)
                        amp >>= 1;
                    out[3] += amp;
                }
                out += 3;
                i++;
                step += 0x100;
                if (i >= 0x11)
                    break;
            }
        }
        rec += 0xEC;
        index++;
        if (index >= count)
            break;
    }
}

/* batch 126: player_records_base_472714 (0x472714). */
uint8_t *ow_player_records_base_472714(uint8_t *records)
{
    return records;
}

static int32_t pl_va(const ow_sound_ops *vops, uint32_t va,
                     int32_t eax, int32_t edx, int32_t ebx,
                     int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return vops->call_regs(va, &a);
}

/* batch 126: mission_post_ramps_setup (0x435668).
 * The four locals shadow EAX/EDX/EBX/ECX through
 * the body so every VA call sees the dumped
 * residues; replaced callees run as cores. */
void ow_mission_post_ramps_setup_435668(
    int32_t eax, int32_t edx, int32_t ebx, int32_t ecx,
    const ow_post_load_globals *g,
    const ow_net_fwd_globals *net,
    const ow_sound_ops *vops,
    const ow_string_load_ops *sops,
    const void *insert_args)
{
    uint8_t *fields = g->fields;
    uint8_t *world;
    int32_t fog;
    eax = pl_va(vops, 0x4E6FF0, eax, edx, ebx, ecx);
    ebx = 0;
    if ((ow_net_game_active(net) & 0xFF) != 0) {
        eax = pl_va(vops, 0x45577C, eax, edx, ebx, ecx);
        if (eax > 0) {
            edx = 1;
            eax = pl_va(vops, 0x45577C, eax, edx, ebx, ecx);
            eax = pl_va(vops, 0x486EFC, eax, edx, ebx, ecx);
            *g->net_flag = 1;
        } else {
            eax = pl_va(vops, 0x486F28, eax, edx, ebx, ecx);
            *g->net_flag = ebx;
        }
        eax = pl_va(vops, 0x4557C4, eax, edx, ebx, ecx);
        eax = pl_va(vops, eax != 0 ? 0x46E008u : 0x46E010u,
                    eax, edx, ebx, ecx);
        ecx = 0;
        edx = 0;
        for (;;) {
            int32_t stamp;
            uint8_t *rec;
            eax = (int32_t)(uintptr_t)
                ow_player_records_base_472714(g->player_records);
            if (*g->player_count >= 8) {
                stamp = -1;
            } else if (*g->slot_count >= 0x102) {
                stamp = -1;
            } else {
                int32_t cnt = *g->slot_count;
                g->slot_table[cnt] = eax + ecx;
                *g->slot_count = cnt + 1;
                stamp = cnt;
                *g->player_count += 1;
            }
            eax = edx;
            ecx += 0x48E4;
            rec = ow_player_record(eax, g->player_records);
            edx++;
            *(int16_t *)(rec + 0x38) = (int16_t)stamp;
            eax = (int32_t)(uintptr_t)rec;
            if (edx >= 8)
                break;
        }
        ecx = 0;
        for (;;) {
            const uint8_t *obj = net->net_obj;
            const int32_t *slot =
                (const int32_t *)(uintptr_t)(uint32_t)
                *(const int32_t *)(obj + ecx + 8);
            eax = (int32_t)(uintptr_t)obj;
            edx = (int32_t)(uintptr_t)slot;
            if (slot[0] != 0) {
                uint8_t *rec =
                    ow_player_record(slot[3], g->player_records);
                edx = *(const int32_t *)(rec + 0x36) >> 0x10;
                if (slot[0] != *(const int32_t *)(obj + 0x50)) {
                    eax = pl_va(vops, 0x435C38, slot[3], edx,
                                ebx, ecx);
                } else {
                    ebx = slot[3];
                    eax = pl_va(vops, 0x435AF8, ebx, edx, ebx,
                                ecx);
                }
            }
            ecx += 4;
            if (ecx == 0x20)
                break;
        }
    } else {
        eax = (int32_t)(uintptr_t)
            ow_player_records_base_472714(g->player_records);
        if (*g->player_count >= 8) {
            edx = -1;
        } else {
            ecx = *g->slot_count;
            if (ecx >= 0x102) {
                edx = -1;
            } else {
                g->slot_table[ecx] = eax;
                *g->slot_count = ecx + 1;
                edx = ecx;
                *g->player_count += 1;
            }
        }
        eax = pl_va(vops, 0x435AF8, ebx, edx, ebx, ecx);
        eax = pl_va(vops, 0x46E010, eax, edx, ebx, ecx);
    }
    eax = pl_va(vops, 0x422554, eax, edx, ebx, ecx);
    *(int32_t *)(fields + 0x38) = 0;
    *(int32_t *)(fields + 0x3C) = 0;
    *(int32_t *)(fields + 0x40) = 0;
    *(int16_t *)(fields + 0x34) = 0;
    *(int32_t *)(fields + 0xC4) = 0;
    *(int32_t *)(fields + 0xC0) = 0;
    *(int16_t *)(fields + 0x30) = 0;
    *(int16_t *)(fields + 0x32) = 0;
    (void)ow_angles_to_matrix(g->sin_table,
                              (const int16_t *)(fields + 0x30),
                              (int32_t *)fields);
    eax = pl_va(vops, 0x4E1A98, g->arg_64adc8, 0, ebx, 0);
    ecx = 0xFF;
    eax = pl_va(vops, 0x46E4C0, ebx, 0, ebx, ecx);
    eax = pl_va(vops, 0x4A881C, eax, 0, ebx, ecx);
    world = ow_world_get(g->world);
    eax = pl_va(vops, 0x4EDDE4, 0, ecx, ecx, ecx);
    ebx = world[0x3BC2];
    edx = world[0x3BC1];
    eax = pl_va(vops, 0x4E1C1C, world[0x3BC0], edx, ebx, ecx);
    fog = *(const int32_t *)(ow_world_get(g->world) + 0x3BC4);
    ow_render_set_clip_range(g->clip_range, fog);
    eax = pl_va(vops, 0x4DF840,
                *(const int32_t *)(ow_world_get(g->world)
                                    + 0x3BC4),
                edx, ebx, ecx);
    edx = 0x800;
    eax = pl_va(vops, 0x4D4DC4, 5, edx, ebx, ecx);
    eax = pl_va(vops, 0x4A8940, eax, edx, ebx, ecx);
    eax = pl_va(vops, 0x4A8A30, eax, edx, ebx, ecx);
    eax = pl_va(vops, 0x411764, eax, edx, ebx, ecx);
    {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.edx = edx;
        a.ebx = ebx;
        a.ecx = ecx;
        a.stack[4] = 0x800;
        eax = vops->call_regs(0x438244, &a);
    }
    eax = pl_va(vops, 0x4E3FD0, eax, edx, ebx, ecx);
    eax = pl_va(vops, 0x4E405C, eax, edx, ebx, ecx);
    eax = ow_net_game_active(net);
    if ((eax & 0xFF) != 0)
        eax = pl_va(vops, 0x4666F0, eax, edx, ebx, ecx);
    world = ow_world_get(g->world);
    eax = (int32_t)(uintptr_t)world;
    if (world[0x4255] != 0)
        eax = pl_va(vops, 0x48619C, eax, edx, ebx, ecx);
    eax = pl_va(vops, 0x46DF24, eax, edx, ebx, ecx);
    ecx = 0xFF;
    fields[0xC8] = 0;
    eax = pl_va(vops, 0x4ED8B4, g->arg_64b090, 0, 0, ecx);
    *g->byte_657130 = 0;
    eax = pl_va(vops, 0x485D94, eax, 0, 0, ecx);
    (void)eax;
    (void)ow_string_load((void *)(uintptr_t)*g->handle_slot,
                         0x772, g->string_buf, 0x40,
                         insert_args, sops);
}

/* net_build_address (0x4D9F24), batch 130 - see owhook.h. */
int32_t ow_net_build_address(uint8_t *obj, void **out_addr,
                             int32_t *out_size,
                             const uint8_t *record,
                             const ow_net_addr_globals *g,
                             const ow_net_addr_ops *ops)
{
    struct addr_elem {
        uint8_t guid[16];
        int32_t length;
        const void *data;
    } elements[3];
    char buf_a[0x100], buf_b[0x80], buf_c[0x80];
    void *lobby = NULL, *lobby2 = NULL, *buf = NULL;
    int32_t hr, count = 0, size = 0;
    ow_cb_args a;

    memset(&a, 0, sizeof a);
    a.stack[1] = (int32_t)(uintptr_t)&lobby;
    hr = ops->call_regs(0x51D882, &a);
    if (hr == 0) {
        hr = ops->query_interface(lobby, g->lobby2_iid, &lobby2);
        if (hr == 0) {
            int32_t kind = (int32_t)rd32(record + 0x94);
            (void)ops->release(lobby);
            lobby = NULL;
            memcpy(elements[0].guid, g->elem_guid, 16);
            elements[0].length = 0x10;
            if (kind == 1) {
                elements[0].data = g->sp_modem;
                ops->tb_assign(buf_a, g->empty_str);
                memcpy(elements[1].guid, g->modem_guid1, 16);
                elements[1].length = ops->tb_measure(buf_a) + 1;
                elements[1].data = buf_a;
                ops->tb_assign(buf_b, obj + 0x2B40);
                memcpy(elements[2].guid, g->modem_guid2, 16);
                elements[2].length = ops->tb_measure(buf_b) + 1;
                elements[2].data = buf_b;
                count = 3;
            } else if (kind == 4) {
                elements[0].data = g->sp_tcpip;
                ops->tb_assign(buf_c, obj + 0x2B40);
                memcpy(elements[1].guid, g->tcpip_guid, 16);
                elements[1].length = ops->tb_measure(buf_c) + 1;
                elements[1].data = buf_c;
                count = 2;
            } else if (kind == 2) {
                elements[0].data = g->sp_serial;
                count = 1;
            } else {
                elements[0].data =
                    (const void *)(uintptr_t)rd32(record);
                count = 1;
            }
            hr = ops->create_compound_address(lobby2, elements,
                                              count, NULL, &size);
            if (hr == (int32_t)0x8877001E) {
                buf = ops->global_lock(
                    ops->global_alloc(0x42, size));
                if (buf == NULL) {
                    hr = (int32_t)0x8007000E;
                } else {
                    hr = ops->create_compound_address(
                        lobby2, elements, count, buf, &size);
                    if (hr >= 0) {
                        *out_addr = buf;
                        *out_size = size;
                        return 0;
                    }
                }
            }
        }
    }
    if (buf != NULL) {
        (void)ops->global_unlock(ops->global_handle(buf));
        (void)ops->global_free(ops->global_handle(buf));
    }
    if (lobby != NULL)
        (void)ops->release(lobby);
    if (lobby2 != NULL)
        (void)ops->release(lobby2);
    return hr;
}

static void np_wrptr(uint8_t *p, size_t at, const void *v)
{
    uint32_t u = (uint32_t)(uintptr_t)v;
    memcpy(p + at, &u, 4);
}
static void *np_rdptr(const uint8_t *p, size_t at)
{
    uint32_t u;
    memcpy(&u, p + at, 4);
    return (void *)(uintptr_t)u;
}

/* net_probe_providers (0x4F7900), batch 133 - see owhook.h. */
void ow_net_probe_providers(uint8_t *obj,
                            const ow_net_probe_ops *ops)
{
    uint8_t frame[0x88];
    void *slot = NULL;
    int32_t i = 0;
    ow_cb_args a;

    memset(frame, 0, sizeof frame);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)frame;
    (void)ops->call_regs(0x50C660, &a);
    if (rd32(obj + 0x14) == 0 || (int32_t)rd32(obj + 0x10) <= 0)
        return;
    np_wrptr(obj, 8, np_rdptr(obj, 0));
    if ((int32_t)rd32(obj + 0x10) <= 0)
        return;
    for (;;) {
        uint8_t *cur = (uint8_t *)np_rdptr(obj, 8);
        if (cur != NULL) {
            int32_t hr;
            memset(&a, 0, sizeof a);
            a.stack[0] = (int32_t)rd32(cur);
            a.stack[1] = (int32_t)(uintptr_t)&slot;
            hr = ops->call_regs(0x51D87C, &a);
            if (hr == 0) {
                wr32(cur, 0x8C, 1);
            } else {
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)frame;
                a.edx = hr;
                (void)ops->call_regs(0x50C6CC, &a);
                wr32((uint8_t *)np_rdptr(obj, 8), 0x8C, 0);
            }
            if (slot != NULL) {
                (void)ops->close_10(slot);
                (void)ops->release(slot);
                slot = NULL;
            }
        }
        i++;
        np_wrptr(obj, 8,
                 np_rdptr((const uint8_t *)np_rdptr(obj, 8),
                          0x98));
        if (i >= (int32_t)rd32(obj + 0x10))
            break;
    }
}

/* mission_run (0x47916C), batch 139 - see owhook.h.
 * LB(off) is the 0x954B74 listbox block (object pointer
 * passed by value is lb+0x1C), Q(off) the 0x9549F0
 * queue block, S29/S76 the small state blocks; the
 * frame is replicated in loc[]. */
static int32_t lt_rd(const uint8_t *p, size_t at)
{
    return (int32_t)rd32(p + at);
}
static void lt_wr(uint8_t *p, size_t at, int32_t v)
{
    memcpy(p + at, &v, 4);
}
static void *lt_rdp(const uint8_t *p, size_t at)
{
    return (void *)(uintptr_t)rd32(p + at);
}
static void lt_wrp(uint8_t *p, size_t at, const void *v)
{
    int32_t x = (int32_t)(uintptr_t)v;
    memcpy(p + at, &x, 4);
}

static int32_t lt_call(const ow_mission_run_ops *ops, uint32_t va,
                       int32_t eax, int32_t edx, int32_t ebx,
                       int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return ops->call_regs(va, &a);
}

static int32_t lt_call_s(const ow_mission_run_ops *ops,
                         uint32_t va, int32_t eax, int32_t edx,
                         int32_t ebx, int32_t ecx,
                         const int32_t *stack, int n)
{
    ow_cb_args a;
    int i;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    for (i = 0; i < n && i < 5; i++)
        a.stack[i] = stack[i];
    return ops->call_regs(va, &a);
}

struct lt_ctx {
    const ow_mission_run_globals *g;
    const ow_mission_run_ops *ops;
    const ow_string_load_ops *sops;
    uint8_t *loc;
};

static void lt_str(struct lt_ctx *c, int32_t id, size_t bufoff,
                   int32_t size)
{
    (void)ow_string_load(*c->g->string_handle_slot, id,
                         (char *)(c->loc + bufoff), size, NULL,
                         c->sops);
}

static void lt_str_args(struct lt_ctx *c, int32_t id,
                        size_t bufoff, int32_t a1, int32_t a2,
                        int nargs)
{
    int32_t args[3];
    (void)nargs;
    args[0] = a1;
    args[1] = a2;
    args[2] = 0;
    (void)ow_string_load(*c->g->string_handle_slot, id,
                         (char *)(c->loc + bufoff), 0x80, args,
                         c->sops);
}

static void lt_show(struct lt_ctx *c, size_t bufoff,
                    size_t edoff)
{
    (void)lt_call(c->ops, 0x471C2C,
                  (int32_t)(uintptr_t)(c->loc + bufoff),
                  (int32_t)(uintptr_t)(c->loc + edoff), 0, 0);
    (void)lt_call(c->ops, 0x44AB94,
                  (int32_t)(uintptr_t)(c->g->lb + 0x1C),
                  (int32_t)(uintptr_t)(c->loc + edoff), 0,
                  0);
}

static void lt_show_blank(struct lt_ctx *c)
{
    (void)lt_call(c->ops, 0x44AB94,
                  (int32_t)(uintptr_t)(c->g->lb + 0x1C),
                  (int32_t)(uintptr_t)c->g->blank, 0, 0);
}

static void lt_line(struct lt_ctx *c, int32_t id)
{
    lt_str(c, id, 0x7A4, 0x80);
    lt_show(c, 0x7A4, 0x7A4);
}

static void lt_sound(struct lt_ctx *c, int32_t ebx, int idx)
{
    (void)lt_call(c->ops, 0x4B631C, *c->g->sound_state,
                  (int32_t)(uintptr_t)c->g->snd[idx], ebx,
                  0);
}

static void lt_leader_lines(struct lt_ctx *c, size_t bufoff)
{
    int32_t i;
    for (i = 0; i < 8; i++) {
        if (lt_call(c->ops, 0x455704, i, 0, 0, 0) != 0
            && lt_call(c->ops, 0x4367CC, i, 0, 0, 0) == 1) {
            int32_t args[3];
            int32_t n1 = lt_call(c->ops, 0x436BEC, i, 0, 0, 0);
            args[0] = i;
            args[1] = lt_call(c->ops, 0x4555DC, i, 0, 0, 0);
            args[2] = n1;
            (void)ow_string_load(*c->g->string_handle_slot, 0x71C,
                                 (char *)(c->loc + bufoff),
                                 0x80, args, c->sops);
            (void)lt_call(
                c->ops, 0x471C2C,
                (int32_t)(uintptr_t)(c->loc + bufoff),
                (int32_t)(uintptr_t)(c->loc + bufoff), 0, 0);
        }
    }
    lt_wr(c->loc, 0x8B0, lt_rd(c->loc, 0x8A8));
}

/* 0x47AA82 and 0x47AAED: both calls preserve the output pointer
 * in EDX. The player lookup supplies EAX for 0x474CC0. */
static void lt_player_view(const ow_mission_run_ops *ops, uint8_t *out)
{
    int32_t edx = (int32_t)(uintptr_t)out;
    int32_t player;
    (void)lt_call(ops, 0x4F9D30, 0, edx, 0, 0);
    player = lt_call(ops, 0x435AF0, 0, edx, 0, 0);
    (void)lt_call(ops, 0x474CC0, player, edx, 0, 0);
}

/* 0x47A5C5 and 0x47A615. While the key latch is disarmed
 * the second sample decides whether it can be rearmed. */
void ow_mission_pause_poll(const ow_mission_run_globals *g,
                           const ow_mission_run_ops *ops)
{
    int32_t act = lt_call(ops, 0x4F3858, 0, 0, 0, 0)
        & 0xFF;
    if (act != 0 && lt_rd(g->st29, 0x10) != 0) {
        if (lt_rd(g->lb, 0) != 0) {
            lt_wr(g->lb, 0, 0);
            (void)lt_call(ops, 0x484E94, 0, 0, 0, 0);
        } else if (lt_call(ops, 0x46CFEC, 0, 0, 0, 0)
                   == 0) {
            lt_wr(g->lb, 0, 1);
        }
        lt_wr(g->st29, 0x10, 0);
    } else if (lt_rd(g->st29, 0x10) == 0
               && (lt_call(ops, 0x4F3858, 0, 0, 0, 0) & 0xFF) == 0) {
        lt_wr(g->st29, 0x10, 1);
    }
}

int32_t ow_mission_run(const ow_mission_run_globals *g,
                             const ow_mission_run_ops *ops,
                             const ow_string_load_ops *sops)
{
    uint8_t loc[0x8B8];
    struct lt_ctx cx;
    int32_t mode = 0;
    cx.g = g;
    cx.ops = ops;
    cx.sops = sops;
    cx.loc = loc;
    memset(loc, 0, sizeof loc);

    lt_str(&cx, 0x7938, 0x818, 0x50);
    lt_str(&cx, 0x75C, 0x378, 0xC8);
    lt_str(&cx, 0x75D, 0x440, 0xC8);
    lt_str(&cx, 0x75E, 0x508, 0xC8);
    lt_str(&cx, 0x75F, 0x5D0, 0xC8);
    (void)lt_call(ops, 0x4A3064,
                  (int32_t)(uintptr_t)loc, 0, 0, 0);
    lt_wr(loc, 0x89C, 0);
    lt_wr(g->lb, 0x00, 0);
    lt_wr(g->lb, 0x04, 0);
    lt_wr(g->st29, 0x10, 1);
    lt_wr(g->lb, 0x08, 0);
    lt_wr(g->lb, 0x0C, 0);
    if ((lt_call(ops, 0x455578, 0, 0, 0, 0) & 0xFF) != 0)
        (void)lt_call(ops, 0x4D9978, 0, 0, 0, 0);
    (void)lt_call(ops, 0x42018C, 0, 0, 0, 0);
    lt_wr(g->lb, 0x24, 0x28);
    lt_wr(g->lb, 0x28, 0x34);
    lt_wr(g->lb, 0x2C, 0xC8);
    lt_wr(g->lb, 0x30, 0x8C);
    {
        int32_t st[1];
        st[0] = 0x8C;
        (void)lt_call_s(
            ops, 0x490DB0,
            (int32_t)(uintptr_t)(g->lb + 0x1C), 0x28, 0x34,
            0xC8, st, 1);
    }
    (void)lt_call(ops, 0x44AA08,
                  (int32_t)(uintptr_t)(g->lb + 0x1C), 1, 0,
                  0xFF);
    (void)lt_call(ops, 0x44AA18,
                  (int32_t)(uintptr_t)(g->lb + 0x1C), 0xFF,
                  0xFF, 0xFF);
    (void)lt_call(ops, 0x44AA3C,
                  (int32_t)(uintptr_t)(g->lb + 0x1C), 0xFF,
                  0xFF, 0xFF);
    (void)lt_call(ops, 0x44AA60,
                  (int32_t)(uintptr_t)(g->lb + 0x1C), 0xFF,
                  0xFF, 0);
    (void)lt_call(ops, 0x44AA84,
                  (int32_t)(uintptr_t)(g->lb + 0x1C), 0x3F,
                  0x3F, 0x3F);
    (void)lt_call(ops, 0x44A870,
                  (int32_t)(uintptr_t)(g->lb + 0x1C), 1, 0, 0);
    lt_wr(g->lb, 0x18, 1);
    (void)lt_call(ops, 0x44A880,
                  (int32_t)(uintptr_t)(g->lb + 0x1C), 0, 0, 0);
    (void)lt_call(ops, 0x44B654,
                  (int32_t)(uintptr_t)(g->lb + 0x1C), 0, 0, 0);
    if ((lt_call(ops, 0x455578, 0, 0, 0, 0) & 0xFF) == 0) {
        int32_t st[3];
        st[0] = (int32_t)(uintptr_t)(loc + 0x7A4);
        st[1] = (int32_t)(uintptr_t)g->fmt_misn;
        st[2] = (int32_t)(uintptr_t)g->mission_name;
        (void)lt_call_s(ops, 0x4EE38A, 0, 0, 0, 0, st, 3);
        if (lt_call(ops, 0x4CE674,
                    (int32_t)(uintptr_t)(loc + 0x7A4), 0, 0,
                    0)
            == 0) {
            st[1] = (int32_t)(uintptr_t)g->fmt_undef;
            (void)lt_call_s(ops, 0x4EE38A, 0, 0, 0, 0, st,
                            3);
        }
        (void)lt_call(ops, 0x44B9FC,
                      (int32_t)(uintptr_t)(g->lb + 0x1C),
                      (int32_t)(uintptr_t)(loc + 0x7A4), 0,
                      0);
    }
    if ((lt_call(ops, 0x455578, 0, 0, 0, 0) & 0xFF) == 0)
        goto brief_setup;
    (void)lt_call(ops, 0x4D99B4, 1, 0, 0, 1);
    (void)lt_call(ops, 0x4DB800, g->net_obj, 1, 0, 0);
    lt_wr(g->lb, 0x10, 1);
    (void)lt_call(ops, 0x457378, 0, 0, 0, 0);
    {
        int32_t t = ops->tick();
        lt_wr(loc, 0x8AC, t);
        lt_wr(loc, 0x8B0, t);
    }
    if (lt_call(ops, 0x4555D0, 0, 0, 0, 0) != 0) {
        net_set_field5c(*g->net_eaa8, 3);
        (void)lt_call(ops, 0x4DA91C, g->net_obj, 0, 0, 0);
    }
    (void)lt_call(ops, 0x4DB2D8, g->net_obj, 0, 0x15E,
                  0x12C);
    (void)lt_call(ops, 0x4201A4, 0, 0, 0, 0);
    (void)lt_call(ops, 0x4552A4, 0, 0xA, 0, 0);
    (void)lt_call(ops, 0x4E0704, 0, 0, 0, 0);
    /* EDX = 10 at 0x479408 survives 0x4552A4 and 0x4E0704. */
    lt_wr(loc, 8, 0xA);
    lt_wr(loc, 0xC, 0x15E);
    lt_wr(loc, 0x10, 0x12C);
    lt_wr(loc, 0x14, 0x14);
    {
        int32_t st[1];
        st[0] = 0x14;
        (void)lt_call_s(ops, 0x490DB0,
                        (int32_t)(uintptr_t)loc, 0xA, 0x15E,
                        0x12C, st, 1);
        (void)lt_call_s(ops, 0x4A4710,
                        (int32_t)(uintptr_t)loc, 0xA, 0x15E,
                        0x12C, st, 1);
    }
    (void)lt_call(ops, 0x4A4750, (int32_t)(uintptr_t)loc, 1,
                  0, 0xC3);
    (void)lt_call(ops, 0x4A4760, (int32_t)(uintptr_t)loc,
                  0xC3, 0xC3, 0xC3);
    (void)lt_call(ops, 0x4A4788, (int32_t)(uintptr_t)loc,
                  0xFF, 0xFF, 0xFF);
    (void)lt_call(ops, 0x4A47B0, (int32_t)(uintptr_t)loc,
                  0xFF, 0xFF, 0);
    (void)lt_call(ops, 0x4A47D8, (int32_t)(uintptr_t)loc,
                  0x3F, 0x3F, 0x3F);
    (void)lt_call(ops, 0x4A4800, (int32_t)(uintptr_t)loc, 0,
                  0xFF, 0);
    (void)lt_call(ops, 0x4A45E8, (int32_t)(uintptr_t)loc, 0,
                  0, 0);
    mode = lt_call(ops, 0x4556F8, 0, 0, 0, 0);
    if (mode == 0) {
        lt_sound(&cx, 0x39, 0);
        lt_sound(&cx, 0x3B, 1);
        lt_line(&cx, 0x14);
        lt_show_blank(&cx);
        lt_line(&cx, 0x726);
        lt_show_blank(&cx);
        lt_line(&cx, 0x712);
        lt_str(&cx,
               lt_call(ops, 0x4557B0, 0, 0, 0, 0) != 0
                   ? 0x716
                   : 0x715,
               0x7A4, 0x80);
        lt_show(&cx, 0x7A4, 0x7A4);
    } else if (mode == 1) {
        lt_sound(&cx, 0x3C, 2);
        lt_sound(&cx, 0x3F, 3);
        lt_line(&cx, 0x15);
        lt_show_blank(&cx);
        lt_line(&cx, 0x726);
        lt_show_blank(&cx);
        lt_line(&cx, 0x727);
        if (lt_call(ops, 0x4557B0, 0, 0, 0, 0) == 0)
            lt_line(&cx, 0x715);
        lt_line(&cx, 0x725);
        lt_line(&cx, 0x717);
    } else if (mode == 2) {
        lt_sound(&cx, 0x41, 4);
        lt_line(&cx, 0x16);
        lt_show_blank(&cx);
        lt_line(&cx, 0x726);
        lt_show_blank(&cx);
        lt_line(&cx, 0x730);
        lt_line(&cx, 0x731);
        lt_line(&cx, 0x72F);
    } else if (mode == 3) {
        lt_sound(&cx, 0x45, 5);
        lt_line(&cx, 0x17);
        lt_show_blank(&cx);
        lt_line(&cx, 0x726);
        lt_show_blank(&cx);
        lt_line(&cx, 0x73C);
        lt_line(&cx, 0x73D);
    } else if (mode == 4) {
        lt_sound(&cx, 0x48, 6);
        lt_sound(&cx, 0x49, 7);
        lt_line(&cx, 0x18);
        lt_show_blank(&cx);
        lt_line(&cx, 0x744);
        lt_line(&cx, 0x745);
        lt_line(&cx, 0x746);
        lt_line(&cx, 0x73E);
    } else if (mode == 5) {
        lt_sound(&cx, 0x54, 8);
        lt_sound(&cx, 0x57, 9);
        lt_line(&cx, 0x19);
        lt_line(&cx, 0x74E);
        lt_line(&cx, 0x74F);
        lt_line(&cx, 0x750);
    }
    if (mode != 4) {
        (void)lt_call(ops, 0x422CC8, 0, 0, 0, 0);
        (void)lt_call(ops, 0x422CC8, 1, 0, 0, 0);
        (void)lt_call(ops, 0x422C94, 0, 0, 0, 0);
        (void)lt_call(ops, 0x422C94, 1, 0, 0, 0);
    }
    if (mode != 2) {
        (void)lt_call(ops, 0x423118, 0, 0, 0, 0);
        (void)lt_call(ops, 0x423090, 0, 0, 0, 0);
    }
brief_setup:
    (void)lt_call(ops, 0x44B920,
                  (int32_t)(uintptr_t)(g->lb + 0x1C), 0, 0, 0);
    (void)lt_call(ops, 0x4D94B0, 1, 0, 0, 0);
    (void)lt_call(ops, 0x4DCFAC, 3, 0, 0, 0);
    (void)lt_call(ops, 0x4CDC04, 1, 0, 0, 0);
    lt_wr(g->st76, 8, 1);
    (void)lt_call(ops, 0x46BE14, 0, 0, 0, 0);
    {
        static const int32_t s6a[6] = { 0, 0, 0x3F800000,
                                        0x3F577778, 0x46,
                                        0x23 };
        static const int32_t s6b[6] = { 0, 0x3F3BBBBC,
                                        0x3F800000,
                                        0x3E888889, 0x46,
                                        0x23 };
        (void)ops->call_eax_stack6(0x4E1444, 0, s6a);
        (void)ops->call_eax_stack6(0x4E1444, 1, s6b);
    }
    lt_wrp(g->st29, 0, g->world_748534);
    lt_wr(g->st29, 0xC, 4);
    if (lt_rd(g->st76, 4) != 0)
        lt_wrp(g->st76, 0, g->world_758554);
    (void)lt_call(ops, 0x4DF9C0, 0, 0, 0, 0);
    (void)lt_call(ops, 0x4DF88C, 0, 0, 0, 0);
    (void)lt_call(ops, 0x4D48A8, 5, 0, 0, 0);
    (void)lt_call(ops, 0x484E94, 0, 0, 0, 0);

    for (;;) {
        int32_t fire = 0;
        if (lt_rd(g->lb, 0) == 0 && lt_rd(g->lb, 4) == 0
            && lt_rd(g->lb, 8) == 0) {
            int32_t n = lt_rd(g->queue, 0x30);
            if (n != 0) {
                int32_t found = -1, i;
                if (n > 0) {
                    for (i = 0; i < n; i++) {
                        int32_t dt = (int16_t)lt_call(
                            ops, 0x4CC53C, 0, 0, 0, 0);
                        int32_t v = lt_rd(
                            g->queue, 0x10 + (size_t)i * 8);
                        v -= dt;
                        lt_wr(g->queue,
                              0x10 + (size_t)i * 8, v);
                        if (v < 1)
                            found = i;
                        n = lt_rd(g->queue, 0x30);
                    }
                }
                if (found != -1) {
                    int32_t i;
                    g->queue[0x34] = g->queue[0x14
                        + (size_t)found * 8];
                    for (i = found + 1; i < n; i++) {
                        g->queue[0x14 + (size_t)(i - 1) * 8]
                            = g->queue[0x14
                                + (size_t)i * 8];
                        lt_wr(g->queue,
                              0x10 + (size_t)(i - 1) * 8,
                              lt_rd(g->queue,
                                    0x10 + (size_t)i * 8));
                    }
                    fire = 1;
                    lt_wr(g->queue, 0x30, n - 1);
                }
            }
        }
        if (fire) {
            (void)lt_call(ops, 0x4D9978, 1, 0, 0, 0);
            if ((lt_call(ops, 0x455578, 0, 0, 0, 0) & 0xFF)
                != 0) {
                int32_t r;
                (void)lt_call(ops, 0x4D99B4, 0, 0, 0, 0);
                r = lt_call(ops, 0x4555D0, 0, 0, 0, 0);
                if (r != 0) {
                    net_set_field5c(*g->net_eaa8, 1);
                    (void)lt_call(ops, 0x4DA91C, g->net_obj,
                                  0, 0, 0);
                }
                (void)lt_call(ops, 0x4552A4, 0, 0, 0, 0);
                {
                    int32_t i;
                    size_t off = (size_t)(lt_rd(g->queue,
                                                 0x30)
                                           + 1)
                        * 8;
                    for (i = 0; i < 4; i++) {
                        lt_wr(g->queue, 0x10 + off - 8, -1);
                        g->queue[0x14 + off - 8] = 0;
                        off += 8;
                    }
                }
                g->queue[0x34] = 0;
                lt_wr(g->queue, 0x30, 0);
            }
            (void)lt_call(ops, 0x4B59D0, *g->sound_state, 0,
                          0, 0);
            (void)lt_call(ops, 0x4CD280, *g->sound_state, 0,
                          0, 0);
            (void)lt_call(ops, 0x4CD22C, 0, 0, 0, 0);
            (void)lt_call(ops, 0x4D94B0, 0, 0, 0, 0);
            (void)lt_call(ops, 0x4DCFAC, 1, 1, 0, 0);
            (void)lt_call(ops, 0x4DB2D8, g->net_obj, 0, 0,
                          0);
            lt_wr(g->st76, 8, 0);
            (void)lt_call(ops, 0x4DF9B4, 0, 0, 0, 0);
            (void)lt_call(ops, 0x453408, 0, 0, 0, 0);
            (void)lt_call(ops, 0x4CDC04, 0, 0, 0, 0);
            (void)lt_call(ops, 0x4D03D4, *g->state_135638c,
                          0, 0, 0);
            (void)lt_call(ops, 0x4A31D8,
                          (int32_t)(uintptr_t)loc, 0, 0, 0);
            return g->queue[0x34];
        }
        {
            int32_t t0 = lt_call(ops, 0x4CC318, 0, 0, 0, 0);
            int32_t res, w;
            lt_wr(loc, 0x8A8, t0);
            {
                uint8_t *wp = (uint8_t *)lt_rdp(g->st29, 0);
                lt_wr(wp, 0x8008, lt_rd(wp, 0x8004));
                (void)lt_call(ops, 0x4F31A8, (int32_t)(uintptr_t)wp,
                              0x1000, 0, 0);
            }
            res = lt_call(ops, 0x4E72D4, 0, 0, 0, 0);
            if (res >= 0x180
                && (w = lt_call(ops, 0x4E72C8, 0, 0, 0, 0),
                    w >= 0x200)) {
                if (lt_rd(g->lb, 0x18) != 1) {
                    (void)lt_call(
                        ops, 0x44A870,
                        (int32_t)(uintptr_t)(g->lb + 0x1C), 1,
                        0, 0);
                    lt_wr(g->lb, 0x18, 1);
                    (void)lt_call(
                        ops, 0x44A880,
                        (int32_t)(uintptr_t)(g->lb + 0x1C), 0,
                        0, 0);
                }
            } else if (lt_rd(g->lb, 0x18) != 0) {
                (void)lt_call(
                    ops, 0x44A870,
                    (int32_t)(uintptr_t)(g->lb + 0x1C), 0, 0,
                    0);
                lt_wr(g->lb, 0x18, 0);
                (void)lt_call(
                    ops, 0x44A880,
                    (int32_t)(uintptr_t)(g->lb + 0x1C), 0, 0,
                    0);
            }
        }
        if ((lt_call(ops, 0x455578, 0, 0, 0, 0) & 0xFF)
            != 0) {
            int32_t bl, dl, elapsed;
            if (lt_rd(g->lb, 0x10) != 0
                && lt_call(ops, 0x4DB4B4, g->net_obj, 1, 0,
                           0)
                    != 0) {
                lt_wr(g->lb, 0x10, 0);
                (void)lt_call(ops, 0x484E94, 0, 0, 0, 0);
            }
            (void)lt_call(ops, 0x4E0704, 0, 0, 0, 0);
            (void)lt_call(ops, 0x4E06D4,
                          (int32_t)(uintptr_t)(loc + 0x894),
                          (int32_t)(uintptr_t)(loc + 0x898),
                          0, 0);
            {
                int32_t scaled = (lt_rd(loc, 0x898) * 0x15E)
                    / 0x1E0;
                lt_wr(loc, 0x10, 0x12C);
                lt_wr(loc, 0x14, 0x14);
                lt_wr(loc, 8, 0xA);
                lt_wr(loc, 0xC, scaled);
                {
                    int32_t st[1];
                    st[0] = 0x14;
                    (void)lt_call_s(
                        ops, 0x490DB0,
                        (int32_t)(uintptr_t)loc, 0xA, scaled,
                        0x12C, st, 1);
                    st[0] = 0x14;
                    (void)lt_call_s(
                        ops, 0x4A4710,
                        (int32_t)(uintptr_t)loc, 0xA, scaled,
                        0x12C, st, 1);
                }
            }
            (void)lt_call(ops, 0x4A45E8,
                          (int32_t)(uintptr_t)loc, 0, 0, 0);
            {
                int32_t t = ops->tick();
                if ((uint32_t)(t - lt_rd(loc, 0x8AC))
                    > 5000u) {
                    (void)lt_call(ops, 0x4573A8, 0, 0, 0, 0);
                    lt_wr(loc, 0x8AC, t);
                }
            }
            bl = lt_call(ops, 0x4CDC84, 0x5D, 0, 0, 0) & 0xFF;
            if (lt_call(ops, 0x4556F8, 0, 0, 0, 0) == 3
                || lt_call(ops, 0x4556F8, 0, 0, 0, 0) == 4)
                dl = lt_call(ops, 0x4CDC84, 0x5E, 0, 0, 0)
                    & 0xFF;
            else
                dl = 0;
            if (!(!bl && !dl) && lt_rd(g->st29, 0x14) != 0) {
                if (lt_rd(g->lb, 0x14) == 0) {
                    (void)lt_call(
                        ops, 0x4552A4,
                        (int32_t)(uintptr_t)loc, 0, 0, 0);
                    if (bl)
                        lt_wr(loc, 0x8A0, 1);
                    if (dl)
                        lt_wr(loc, 0x8A0, 2);
                    lt_wr(g->lb, 0x14, 1);
                    (void)lt_call(
                        ops, 0x4A48C8,
                        (int32_t)(uintptr_t)loc,
                        (int32_t)(uintptr_t)g->chat_prompt,
                        1, 0);
                    (void)lt_call(ops, 0x4375AC, 0, 0, 0, 0);
                } else {
                    (void)lt_call(ops, 0x4552A4, 0, 0, 0, 0);
                    lt_wr(g->lb, 0x14, 0);
                }
                lt_wr(g->st29, 0x14, 0);
            } else if (lt_rd(g->st29, 0x14) == 0 && !bl
                       && !dl) {
                lt_wr(g->st29, 0x14, 1);
            }
            elapsed = lt_rd(loc, 0x8A8) - lt_rd(loc, 0x8B0);
            lt_wr(loc, 0x8B4, elapsed);
            if (lt_call(ops, 0x4556F8, 0, 0, 0, 0) == 0
                && (uint32_t)elapsed > 120000u) {
                (void)lt_call(ops, 0x4555F0, 0, 0, 0, 0);
                if (lt_call(ops, 0x4367CC, 0, 0, 0, 0) == 1) {
                    (void)lt_call(ops, 0x4555F0, 0, 0, 0, 0);
                    {
                        uint8_t *nb = *g->net_eafc;
                        int32_t fld = lt_call(
                            ops, 0x4F5B44,
                            (int32_t)(uintptr_t)nb, 1, 0, 0);
                        int32_t al = lt_call(
                            ops, 0x45C7EC,
                            lt_rd((const uint8_t *)
                                      (uintptr_t)fld,
                                  0x118),
                            0, 0, 0)
                            & 0xFF;
                        lt_sound(&cx, 0x258, al == 1 ? 10 : 11);
                    }
                    lt_str(&cx, 0x734, 0x724, 0x80);
                    (void)lt_call(
                        ops, 0x471C2C,
                        (int32_t)(uintptr_t)(loc + 0x724),
                        (int32_t)(uintptr_t)(loc + 0x724), 0,
                        0);
                } else {
                    (void)lt_call(ops, 0x4555F0, 0, 0, 0, 0);
                    if (lt_call(ops, 0x4367CC, 0, 0, 0, 0)
                        == 0) {
                        lt_sound(&cx, 0x56, 12);
                        lt_sound(&cx, 0x3A, 13);
                        lt_str(&cx, 0x723, 0x724, 0x80);
                        (void)lt_call(
                            ops, 0x471C2C,
                            (int32_t)(uintptr_t)(loc + 0x724),
                            (int32_t)(uintptr_t)(loc + 0x724),
                            0, 0);
                    }
                }
                lt_leader_lines(&cx, 0x724);
            }
            if (lt_call(ops, 0x4556F8, 0, 0, 0, 0) == 1
                && (uint32_t)lt_rd(loc, 0x8B4) > 120000u) {
                lt_sound(&cx, 0x3C, 14);
                lt_str(&cx, 0x72C, 0x724, 0x80);
                (void)lt_call(
                    ops, 0x471C2C,
                    (int32_t)(uintptr_t)(loc + 0x724),
                    (int32_t)(uintptr_t)(loc + 0x724), 0, 0);
                (void)lt_call(ops, 0x4555F0, 0, 0, 0, 0);
                (void)lt_call(ops, 0x456FE8, 0, 0, 0, 0);
                {
                    int32_t a1 = lt_call(ops, 0x4555DC, 0, 0,
                                         0, 0);
                    lt_str_args(&cx, 0x728, 0x724, a1, 0, 1);
                }
                (void)lt_call(
                    ops, 0x471C2C,
                    (int32_t)(uintptr_t)(loc + 0x724),
                    (int32_t)(uintptr_t)(loc + 0x724), 0, 0);
                lt_str(&cx, 0x725, 0x724, 0x80);
                (void)lt_call(
                    ops, 0x471C2C,
                    (int32_t)(uintptr_t)(loc + 0x724),
                    (int32_t)(uintptr_t)(loc + 0x724), 0, 0);
                lt_str(&cx, 0x717, 0x724, 0x80);
                (void)lt_call(
                    ops, 0x471C2C,
                    (int32_t)(uintptr_t)(loc + 0x724),
                    (int32_t)(uintptr_t)(loc + 0x724), 0, 0);
                lt_leader_lines(&cx, 0x724);
            }
            if (lt_call(ops, 0x4556F8, 0, 0, 0, 0) == 2) {
                (void)lt_call(ops, 0x4230C0, 0, 0, 0, 0);
                (void)lt_call(ops, 0x4723F4, 0, 0x7D00, 0,
                              3);
                if ((uint32_t)lt_rd(loc, 0x8B4) > 120000u) {
                    lt_sound(&cx, 0x41, 15);
                    lt_leader_lines(&cx, 0x724);
                }
            }
            if ((lt_call(ops, 0x4556F8, 0, 0, 0, 0) == 3
                 || lt_call(ops, 0x4556F8, 0, 0, 0, 0) == 4)
                && (uint32_t)lt_rd(loc, 0x8B4) > 60000u) {
                int32_t v0 = lt_call(ops, 0x436E8C, 0, 0, 0,
                                     0);
                int32_t v1 = lt_call(ops, 0x436E8C, 1, 0, 0,
                                     0);
                lt_wr(loc, 0x8A4, v1);
                if (v0 > v1) {
                    lt_sound(&cx, 0x46, 16);
                    lt_str(&cx, 0x73A, 0x724, 0x80);
                    (void)lt_call(
                        ops, 0x471C2C,
                        (int32_t)(uintptr_t)(loc + 0x724),
                        (int32_t)(uintptr_t)(loc + 0x6A4), 0,
                        0);
                    (void)lt_call(ops, 0x455644, 1, 0, 0, 0);
                    {
                        int32_t args[2];
                        args[0] = v0;
                        args[1] = lt_rd(loc, 0x6AC);
                        (void)ow_string_load(
                            *g->string_handle_slot, 0x71D,
                            (char *)(loc + 0x724), 0x80, args,
                            sops);
                    }
                    (void)lt_call(
                        ops, 0x471C2C,
                        (int32_t)(uintptr_t)(loc + 0x724),
                        (int32_t)(uintptr_t)(loc + 0x724), 0,
                        0);
                    lt_wr(loc, 0x8B0, lt_rd(loc, 0x8A8));
                } else if (v0 < v1) {
                    lt_sound(&cx, 0x47, 17);
                    lt_str(&cx, 0x73B, 0x724, 0x80);
                    (void)lt_call(
                        ops, 0x471C2C,
                        (int32_t)(uintptr_t)(loc + 0x724),
                        (int32_t)(uintptr_t)(loc + 0x6A4), 0,
                        0);
                    (void)lt_call(ops, 0x455644, 2, 0, 0, 0);
                    {
                        int32_t args[2];
                        args[0] = v1;
                        args[1] = lt_rd(loc, 0x6AC);
                        (void)ow_string_load(
                            *g->string_handle_slot, 0x71D,
                            (char *)(loc + 0x724), 0x80, args,
                            sops);
                    }
                    (void)lt_call(
                        ops, 0x471C2C,
                        (int32_t)(uintptr_t)(loc + 0x724),
                        (int32_t)(uintptr_t)(loc + 0x724), 0,
                        0);
                    lt_wr(loc, 0x8B0, lt_rd(loc, 0x8A8));
                }
            }
            if (lt_call(ops, 0x4556F8, 0, 0, 0, 0) == 4
                && lt_call(ops, 0x4555D0, 0, 0, 0, 0) != 0)
                (void)lt_call(ops, 0x457090, 0, 0, 0, 0);
            if (lt_call(ops, 0x4556F8, 0, 0, 0, 0) == 2
                && lt_call(ops, 0x4555D0, 0, 0, 0, 0) != 0)
                (void)lt_call(ops, 0x4571A4, 0, 0, 0, 0);
            if (lt_rd(g->lb, 0x14) != 0) {
                (void)lt_call(ops, 0x4CDD80, 0, 0, 0, 0);
                (void)lt_call(ops, 0x4A3A98,
                              (int32_t)(uintptr_t)loc, 0, 0,
                              0);
                (void)lt_call(ops, 0x4A3B14,
                              (int32_t)(uintptr_t)loc, 0, 0,
                              0);
                if ((lt_call(ops, 0x4CDC84, 0x12, 0, 0, 0)
                     & 0xFF)
                    != 0) {
                    (void)lt_call(
                        ops, 0x4A48F8,
                        (int32_t)(uintptr_t)loc,
                        (int32_t)(uintptr_t)(loc + 0x724), 0,
                        0);
                    (void)lt_call(
                        ops, 0x4552AC,
                        (int32_t)(uintptr_t)(loc + 0x724),
                        lt_rd(loc, 0x8A0), 0, 0);
                    lt_wr(g->lb, 0x14, 0);
                    (void)lt_call(
                        ops, 0x4A48C8,
                        (int32_t)(uintptr_t)loc,
                        (int32_t)(uintptr_t)g->chat_clear,
                        0, 0);
                    (void)lt_call(ops, 0x4552A4, 0, 0, 0, 0);
                }
                (void)lt_call(ops, 0x4CDC24, 0, 0, 0, 0);
            }
        }
        if (lt_rd(g->lb, 0x14) == 0)
            (void)lt_call(ops, 0x4CDD80, 0, 0, 0, 0);
        (void)lt_call(ops, 0x46CFF4, 0, 0, 0, 0);
        (void)lt_call(ops, 0x46C698, 0, 0, 0, 0);
        (void)lt_call(ops, 0x46E714,
                      lt_call(ops, 0x435AF0, 0, 0, 0, 0), 0, 0, 0);
        (void)lt_call(ops, 0x472594, 0, 0, 0, 0);
        if ((lt_call(ops, 0x455578, 0, 0, 0, 0) & 0xFF)
            == 0) {
            ow_mission_pause_poll(g, ops);
            if (lt_call(ops, 0x46CFEC, 0, 0, 0, 0) != 0
                && lt_rd(g->lb, 4) == 0) {
                lt_wr(g->lb, 0, lt_rd(g->lb, 4));
                lt_wr(g->lb, 4, 1);
                (void)lt_call(ops, 0x484E8C, 0, 0, 0, 0);
            } else if (lt_call(ops, 0x46CFEC, 0, 0, 0, 0)
                           == 0
                       && lt_rd(g->lb, 4) != 0) {
                lt_wr(g->lb, 4, 0);
                lt_wr(g->lb, 0, 0);
                (void)lt_call(ops, 0x484E94, 0, 0, 0, 0);
            }
            if (lt_rd(g->lb, 0) != 0) {
                int32_t st[1];
                (void)lt_call(ops, 0x4E1C8C, 0,
                              (int32_t)(uintptr_t)(loc
                                                    + 0x88C),
                              (int32_t)(uintptr_t)(loc
                                                    + 0x890),
                              0);
                st[0] = 1;
                (void)lt_call_s(
                    ops, 0x4ECFC0,
                    (int32_t)(uintptr_t)(g->queue + 0x3C),
                    (int32_t)(uintptr_t)(loc + 0x824),
                    lt_rd(loc, 0x88C), lt_rd(loc, 0x890), st,
                    1);
                (void)lt_call(ops, 0x484E8C, 0, 0, 0, 0);
            }
            if (lt_rd(g->lb, 8) == 0
                && ow_window_active(g->window) == 0) {
                lt_wr(g->lb, 8, 1);
                lt_wr(g->lb, 0xC, 1);
                (void)lt_call(ops, 0x484E8C, 0, 0, 0, 0);
            } else if (lt_rd(g->lb, 8) == 1
                       && ow_window_active(g->window) != 0) {
                lt_wr(g->lb, 8, 0);
                lt_wr(g->lb, 0xC, 0);
                (void)lt_call(ops, 0x484E94, 0, 0, 0, 0);
            }
        } else {
            if (lt_rd(g->lb, 0x10) != 0) {
                int32_t st[1];
                if ((uint32_t)lt_rd(loc, 0x8B4) > 1000u) {
                    int32_t v = lt_rd(loc, 0x89C) + 1;
                    if (v > 3)
                        v = 0;
                    lt_wr(loc, 0x89C, v);
                    lt_wr(loc, 0x8B0, lt_rd(loc, 0x8A8));
                }
                (void)lt_call(ops, 0x4E1C8C, 0,
                              (int32_t)(uintptr_t)(loc
                                                    + 0x88C),
                              (int32_t)(uintptr_t)(loc
                                                    + 0x890),
                              lt_rd(loc, 0x89C));
                st[0] = 1;
                (void)lt_call_s(
                    ops, 0x4ECE34,
                    (int32_t)(uintptr_t)(g->queue + 0x3C),
                    (int32_t)(uintptr_t)(loc + 0x384)
                        + lt_rd(loc, 0x89C) * 0xC8,
                    lt_rd(loc, 0x88C) - 0x32,
                    lt_rd(loc, 0x890), st, 1);
                (void)lt_call(ops, 0x484E8C, 0, 0, 0, 0);
            }
            if (lt_rd(g->lb, 0xC) == 0
                && ow_window_active(g->window) == 0) {
                lt_wr(g->lb, 0xC, 1);
            } else if (lt_rd(g->lb, 0xC) == 1
                       && ow_window_active(g->window) != 0) {
                lt_wr(g->lb, 0xC, 0);
            }
        }
        if (lt_rd(g->lb, 0) == 0 && lt_rd(g->lb, 4) == 0
            && lt_rd(g->lb, 8) == 0
            && lt_rd(g->lb, 0x10) == 0)
            (void)lt_call(ops, 0x433F70, 0, 0, 0, 0);
        (void)lt_call(ops, 0x4E1750, 0, 0, 0, 0);
        (void)lt_call(ops, 0x4DF30C, 0, 0, 0, 0);
        (void)lt_call(ops, 0x4DF338,
                      (int32_t)lt_rd(g->st29, 0), 0, 0, 0);
        if (lt_rd(g->lb, 0) == 0 && lt_rd(g->lb, 4) == 0
            && lt_rd(g->lb, 8) == 0
            && lt_rd(g->lb, 0x10) == 0) {
            int32_t dt;
            (void)lt_call(ops, 0x4E409C, 0, 0, 0, 0);
            dt = (int16_t)lt_call(ops, 0x4CC53C, 0, 0, 0, 0);
            (void)lt_call(ops, 0x431F88, dt, 0, 0, 0);
            (void)lt_call(ops, 0x433BE8, 0, 0, 0, 0);
        }
        (void)lt_call(ops, 0x4CCAA8, 0, 0, 0, 0);
        (void)lt_call(ops, 0x4A9F34, lt_rd(g->st29, 0), 0,
                      0, 0);
        (void)lt_call(ops, 0x4320C0, lt_rd(g->st29, 0), 0,
                      0, 0);
        (void)lt_call(ops, 0x433CA0, lt_rd(g->st29, 0), 0,
                      0, 0);
        (void)lt_call(ops, 0x46E184, lt_rd(g->st29, 0), 0,
                      0, 0);
        (void)lt_call(ops, 0x4E6E88, 0, 0, 0, 0);
        (void)lt_call(ops, 0x4E427C, lt_rd(g->st29, 0), 0,
                      0, 0);
        if (lt_rd(g->lb, 0xC) == 0) {
            if (lt_rd(g->lb, 0) == 0 && lt_rd(g->lb, 4) == 0
                && lt_rd(g->lb, 8) == 0
                && lt_rd(g->lb, 0x10) == 0
                && lt_rd(g->st29, 8) != 0
                && lt_call(ops, 0x433F1C, 0, 0, 0, 0) != 0) {
                const uint8_t *rec;
                int32_t pv;
                int32_t player = lt_call(ops, 0x435AF0, 0, 0, 0, 0);
                rec = (const uint8_t *)(uintptr_t)
                    lt_call(ops, 0x47271C, player, 0, 0, 0);
                {
                    int32_t st[1];
                    st[0] = lt_rd(rec, 0x2C) / 32;
                    (void)lt_call_s(
                        ops, 0x451190, g->world_657714, 1,
                        lt_rd(rec, 0x24) / 32,
                        lt_rd(rec, 0x28) / 32, st, 1);
                }
                pv = lt_rd(rec, 0x32) >> 0x10;
                {
                    int32_t st[1];
                    st[0] = pv;
                    (void)lt_call_s(
                        ops, 0x451450, g->world_657714, 1,
                        lt_rd(rec, 0x24) / 32,
                        lt_rd(rec, 0x28) / 32, st, 1);
                }
            }
            if (lt_rd(g->st29, 8) != 0) {
                (void)lt_call(ops, 0x437238, 0, 0, 0, 0);
                (void)lt_call(ops, 0x4726A0, 0, 0, 0, 0);
            }
            (void)lt_call(ops, 0x46CC74, 0, 0, 0, 0);
            (void)lt_call(ops, 0x4E74C0, 0, 0, 0, 0);
            if ((lt_call(ops, 0x4E729C, 0, 0, 0, 0) & 0xFF)
                    == 0
                || *g->display_flag != 1)
                (void)lt_call(ops, 0x4E751C, 0, 0, 0, 0);
            (void)lt_call(ops, 0x4E7CCC, 0, 0, 0, 0);
            *g->frame_ctr += 1;
            if (*g->frame_ctr > 300) {
                *g->frame_ctr = 0;
                lt_wr(g->st29, 0xC, 4);
            }
            if (lt_rd(g->st29, 0xC) != 0) {
                int32_t base = lt_call(ops, 0x472714, 0, 0,
                                       0, 0);
                int32_t found = 0, i;
                for (i = 0; i < 8; i++) {
                    const uint8_t *rec = (const uint8_t *)
                        (uintptr_t)(base + i * 0x48E4);
                    if (rec[0x10] != 0
                        && lt_rd(rec, 0) == 0) {
                        found = i;
                        break;
                    }
                }
                (void)lt_call(ops, 0x4F9D30, 1, 0, 0, 0);
                (void)lt_call(
                    ops, 0x442644,
                    base + found * 0x48E4 + 0x56C, 0, 0, 0);
                lt_wr(g->st29, 0xC, lt_rd(g->st29, 0xC) - 1);
                if ((lt_call(ops, 0x4E729C, 0, 0, 0, 0)
                     & 0xFF)
                    == 0)
                    (void)lt_call(ops, 0x4F9F98, 0, 0, 0, 0);
            }
            if ((lt_call(ops, 0x4E729C, 0, 0, 0, 0) & 0xFF)
                == 0) {
                (void)lt_call(ops, 0x4F9D30, 2, 0, 0, 0);
                (void)lt_call(ops, 0x4ADFEC, 0, 0, 0, 0);
                (void)lt_call(ops, 0x4725CC, 0, 0, 0, 0);
                lt_player_view(ops, loc + 0x880);
                (void)lt_call(ops, 0x4ADDCC, 0, 0, 0, 0);
                (void)lt_call(ops, 0x438D54, 0, 0, 0, 0);
                (void)lt_call(ops, 0x4F32EC,
                              lt_rd((const uint8_t *)
                                        (uintptr_t)
                                            lt_rd(g->st29,
                                                  0),
                                    0),
                              0, 0, 0);
            } else {
                if (*g->display_flag == 1)
                    (void)lt_call(ops, 0x4EF81C,
                                  g->display_dev, 0, 0, 0);
                (void)lt_call(ops, 0x4F32EC,
                              lt_rd((const uint8_t *)
                                        (uintptr_t)
                                            lt_rd(g->st29,
                                                  0),
                                    0),
                              0, 0, 0);
                (void)lt_call(ops, 0x4F9D30, 2, 0, 0, 0);
                (void)lt_call(ops, 0x4ADFEC, 0, 0, 0, 0);
                (void)lt_call(ops, 0x4725CC, 0, 0, 0, 0);
                lt_player_view(ops, loc + 0x874);
                (void)lt_call(ops, 0x4ADDCC, 0, 0, 0, 0);
                (void)lt_call(ops, 0x438D54, 0, 0, 0, 0);
            }
            (void)lt_call(ops, 0x4E7CFC, 0, 0, 0, 0);
        }
        (void)lt_call(ops, 0x4AE960, *g->sound_state, 0, 0,
                      0);
        {
            uint32_t base_t = (uint32_t)lt_rd(loc, 0x8A8);
            int32_t v;
            do {
                uint32_t now = (uint32_t)lt_call(ops, 0x4CC318, 0, 0, 0, 0);
                v = lt_call(ops, 0x4CC5DC, (int32_t)(now - base_t), 0, 0, 0);
            } while (v > lt_rd(g->st29, 4));
        }
        {
            int32_t dt = (int16_t)lt_call(ops, 0x4CC53C, 0,
                                          0, 0, 0);
            lt_wr(g->queue, 0x38, lt_rd(g->queue, 0x38) + dt);
        }
        (void)lt_call(ops, 0x4CC38C, 0, 0, 0, 0);
    }
}

/* mission_loading_screen (0x48BAF0), batch 141: see owhook.h. */

static int32_t ld_regs(const ow_loading_ops *ops, uint32_t va,
                       int32_t eax, int32_t edx, int32_t ebx,
                       int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return ops->call_regs(va, &a);
}

static int32_t ld_ptr(const void *p)
{
    return (int32_t)(uintptr_t)p;
}

static int32_t ld_atoi(const char *s)
{
    int32_t sign = 1, v = 0;
    while (*s == ' ' || (*s >= '\t' && *s <= '\r'))
        s++;
    if (*s == '-' || *s == '+') {
        if (*s == '-')
            sign = -1;
        s++;
    }
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s - '0');
        s++;
    }
    return v * sign;
}

static void ld_delete_fonts(const ow_loading_globals *g,
                            const ow_loading_ops *ops)
{
    int32_t i;
    for (i = 0; i < 3; i++) {
        if (g->fonts[i] != 0) {
            ops->delete_object(g->fonts[i]);
            g->fonts[i] = 0;
        }
    }
}

int32_t ow_mission_loading_screen(int32_t argc, char **argv,
                                  const ow_loading_globals *g,
                                  const ow_loading_ops *ops,
                                  const ow_string_load_ops *sops)
{
    /* the 0x7D0 original frame, by buffer */
    uint8_t movie1[300], units_name[300], name2[300], name[300];
    uint8_t movie2[300], pcx[0xB8];
    char face[0x80], sb[20], sc[20], sd[20], se[20];
    char env_name[0x50];
    int32_t flag1 = 0, flag2 = 0; /* zeroed locals, never set */
    int32_t err, r, i;

    (void)ld_regs(ops, 0x41EC88, g->mml_obj, g->state_obj, 0, 0);
    (void)ld_regs(ops, 0x41E6EC, g->cmp_obj, 0, g->display_obj, 0);
    /* both callees preserve EDX: the slot takes the object address */
    *g->state_slot = g->state_obj;
    *g->display_slot = g->display_obj;
    err = ld_regs(ops, 0x4EE4AC, g->display_dev, 0, 0, 0);
    if (err == 0) {
        display_set_field6c(g->display_dev, 0);
        err = ld_regs(ops, 0x4EED54, g->display_dev, 0x280, 0x1E0,
                      0x10);
        if (err == 0) {
            ops->call0(0x4E7308);
            ops->call0(0x4E6FF0);
            ops->call0(0x4CC210);
            err = 0;
        }
    }
    if (err != 0)
        return err;

    ops->call0(0x4CDA34);
    /* GOG 0x4CDA49 stores the button count. Failed initialization at
     * 0x50FD38 releases constructed interfaces without clearing the
     * slots, so the destructor at 0x50FCE4 would release them again.
     * A zero button count alone does not establish failure. */
    if (*g->mouse_buttons == 0 && g->mouse[0x27C / 4] == 0 &&
        g->mouse[0x278 / 4] == 0) {
        g->mouse[0] = 0;
        g->mouse[1] = 0;
    }
    r = ld_regs(ops, 0x4D99A0, 0, 0, 0, 0);
    *g->imm_ctx = ops->imm_associate(r);
    /* 0x48BBAC..0x48BBB8: the second getter preserves the size
     * in EDX. file_set_buffer needs both results for world_load_ramps. */
    {
        int32_t size = ld_regs(ops, 0x47AE18, 0, 0, 0, 0);
        int32_t buffer = ld_regs(ops, 0x47AE10, size, size, 0, 0);
        (void)ld_regs(ops, 0x4CE038, buffer, size, 0, 0);
    }
    ops->call0(0x4FEEB0);
    (void)ld_regs(ops, 0x4FF990, g->state_aux, 0, 0, 0);
    if (ld_regs(ops, 0x4CF968, *g->display_slot, 0, 0, 0) != 0)
        *g->cd_flag = 1;
    (void)ld_regs(ops, 0x4AE040, *g->state_slot, ld_ptr(g->gry_name),
                  0, 0x7B);
    /* EDX/ECX survive 0x4AE040 in the original and the
     * tail-jumped 0x4D1E90 behind 0x4B63A8 opens the
     * EDX name, so carry both registers through */
    (void)ld_regs(ops, 0x4B63A8, *g->state_slot,
                  ld_ptr(g->gry_name), 0, 0x7B);
    ops->call0(0x4CD22C);
    *g->sound_word = 0x7B; /* ECX carried across the three calls */
    *g->sound_zero = 0;
    (void)ld_regs(ops, 0x4AE6B4, 0, 0, 0, 0);
    ops->call0(0x4CD22C);
    ld_delete_fonts(g, ops);

    /* the GDI font build */
    {
        int32_t charset, height, width, weight, hdc, found = 0;
        (void)ow_string_load(*g->string_handle_slot, 0x7942, se, 0x14,
                             NULL, sops);
        charset = ld_atoi(se);
        (void)ow_string_load(*g->string_handle_slot, 0xA3, face, 0x80,
                             NULL, sops);
        (void)ow_string_load(*g->string_handle_slot, 0xA4, sb, 0x14,
                             NULL, sops);
        (void)ow_string_load(*g->string_handle_slot, 0xA7, sc, 0x14,
                             NULL, sops);
        (void)ow_string_load(*g->string_handle_slot, 0xAC, sd, 0x14,
                             NULL, sops);
        height = ld_atoi(sb);
        width = ld_atoi(sc);
        weight = ld_atoi(sd);
        hdc = ops->get_dc();
        ops->enum_fonts(hdc, face, &found);
        if (!found) {
            (void)ow_string_load(*g->string_handle_slot, 0x7943, face,
                                 0x80, NULL, sops);
            ops->enum_fonts(hdc, face, &found);
            if (!found) {
                strcpy(face, "Verdana");
                ops->enum_fonts(hdc, face, &found);
                if (!found) {
                    strcpy(face, "Arial Bold");
                    ops->enum_fonts(hdc, face, &found);
                    if (!found) {
                        strcpy(face, "Arial");
                        ops->enum_fonts(hdc, face, &found);
                    }
                }
            }
        }
        ops->release_dc(hdc);
        g->fonts[0] = ops->create_font(height, width, weight,
                                       charset, face);
        (void)ow_string_load(*g->string_handle_slot, 0xA5, sb, 0x14,
                             NULL, sops);
        (void)ow_string_load(*g->string_handle_slot, 0xA8, sc, 0x14,
                             NULL, sops);
        (void)ow_string_load(*g->string_handle_slot, 0xAD, sd, 0x14,
                             NULL, sops);
        g->fonts[1] = ops->create_font(ld_atoi(sb), ld_atoi(sc),
                                       ld_atoi(sd), charset, face);
        (void)ow_string_load(*g->string_handle_slot, 0xA6, sb, 0x14,
                             NULL, sops);
        (void)ow_string_load(*g->string_handle_slot, 0xA9, sc, 0x14,
                             NULL, sops);
        (void)ow_string_load(*g->string_handle_slot, 0xAE, sd, 0x14,
                             NULL, sops);
        g->fonts[2] = ops->create_font(ld_atoi(sb), ld_atoi(sc),
                                       ld_atoi(sd), charset, face);
    }
    (void)ld_regs(ops, 0x4578A0, g->fonts[2], 1, 0, 0);
    ops->call0(0x41EF00);
    ops->call0(0x4EDE18);
    ops->call0(0x4CC9E0);
    ops->call0(0x4E08D4);
    ops->call0(0x4DF75C);
    r = ld_regs(ops, 0x4CC318, 0, 0, 0, 0);
    (void)ld_regs(ops, 0x4C65FD, r, 0, 0, 0);
    ops->call0(0x47AE20);
    (void)ld_regs(ops, 0x4B34E4, *g->state_slot, 0, 0, 0);

    ops->qmfx_room(*g->qmfx_slot);
    ops->call0(0x415B68);
    ops->call0(0x414F30);
    ops->call0(0x4359DC);
    strcpy((char *)name, g->name_src);
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (a[0] == '/' || a[0] == '-') {
            if (a[1] == 'G' || a[1] == 'g')
                *g->flag_g = 1;
            else if (a[1] == 'N' || a[1] == 'n')
                *g->flag_n = 1;
        }
    }
    (void)ld_regs(ops, 0x4E7B1C, 0, ld_ptr(g->name_cmp), 0, 0);

    if (strcmp((char *)name, g->name_cmp) == 0) {
        /* intro tail: movies, then the logo pcx */
        int32_t play = 0;
        uint8_t *obj;
        r = ld_regs(ops, 0x4F3EA0, ld_ptr(pcx), 0, 0, 0);
        obj = (uint8_t *)(uintptr_t)(uint32_t)r;
        memcpy(obj + 0x34, &g->pcx_vtbl, 4);
        *g->movie_avail = ld_regs(ops, 0x4DA52C, g->net_obj, 0, 0, 0);
        if (*g->movie_avail != 0 && *g->flag_n == 0 &&
            *g->flag_g == 0) {
            memcpy(movie1, g->movie1_tpl, 300);
            (void)ld_regs(ops, 0x4D0488, *g->display_slot, 0, 0, 0);
            (void)ld_regs(ops, 0x4E7640, 0, 0, 0, 0);
            (void)ld_regs(ops, 0x4E7B1C, 0, 0, 0, 0);
            (void)ld_regs(ops, 0x5001DC, 1, 0, 0, 0);
            play = ops->movie_play(movie1, 0);
            (void)ld_regs(ops, 0x5001DC, 0, 0, 0, 0);
            (void)ld_regs(ops, 0x4D03D4, *g->display_slot, 0, 0, 0);
            ops->call0(0x4CDD80);
            ops->call0(0x4CDC24);
            if (play < 2) {
                memcpy(movie2, g->movie2_tpl, 300);
                (void)ld_regs(ops, 0x4D0488, *g->display_slot, 0,
                              0, 0);
                (void)ld_regs(ops, 0x4E7640, 0, 0, 0, 0);
                (void)ld_regs(ops, 0x5001DC, 1, 0, 0, 0);
                (void)ops->movie_play(movie2, 0x2C);
                (void)ld_regs(ops, 0x5001DC, 0, 0, 0, 0);
                (void)ld_regs(ops, 0x4D03D4, *g->display_slot, 0,
                              0, 0);
                ops->call0(0x4CDD80);
                ops->call0(0x4CDC24);
            }
            (void)ld_regs(ops, 0x4E7B1C, 1, 0, 0, 0);
        }
        if (play < 2) {
            (void)ld_regs(ops, 0x4F3EE0, ld_ptr(pcx),
                          ld_ptr(g->logo_pcx), 0, 0);
            (void)ld_regs(ops, 0x4F401C, ld_ptr(pcx), 0, 0, 0);
            ops->call0(0x4E74C0);
            *g->logo_done = 1;
            (void)ld_regs(ops, 0x4AE960, *g->state_slot, 0, 0, 0);
            ops->wait_pair(0, 0x40000000);
            (void)ld_regs(ops, 0x4F4004, ld_ptr(pcx), 0, 0, 0);
        }
        (void)ld_regs(ops, 0x4E7B1C, 1, 0, 0, 0);
        (void)ld_regs(ops, 0x4D94B0, 0, 0, 0, 1);
        ops->call0(0x4C4ECC);
        /* EDX here is the ECX residue of 0x4C4ECC in the
         * original; its pre-call value 1 stands in. */
        (void)ld_regs(ops, 0x4F3ECC, ld_ptr(pcx), 1, 0, 0);
        return 0;
    }

    /* direct mission load */
    {
        uint8_t *world, *w2;
        float fa, fb, fc;
        int32_t range_i, lo, hi;
        int16_t wv;
        strcpy(g->mission_name, (char *)name);
        *g->rand_byte =
            (uint8_t)(ld_regs(ops, 0x4C65D9, 0, 0, 0, 0) & 1);
        ops->call0(0x4521B4);
        ops->call0(0x4265E8);
        ops->call0(0x448BA0);
        ops->call0(0x41D6E0);
        (void)ld_regs(ops, 0x4CCAF8, ld_ptr(g->startup_ptr), 0, 0, 0);
        (void)ld_regs(ops, 0x48B5DC, g->setup_obj, 0, 0, 0);
        ops->call0(0x48288C);
        (void)ld_regs(ops, 0x482810, ld_ptr(name), 0, 0, 0);
        ops->call0(0x483258);
        ops->call0(0x48289C);
        world = ops->world_get();
        ms_clamp_float(world, 0x3BB4);
        ms_clamp_float(world, 0x3BBC);
        ms_clamp_float(world, 0x3BB8);
        (void)ld_regs(ops, 0x4E7DB4, world[0x3BAA], 0, 0, 0);
        (void)ld_regs(ops, 0x4E7DF0, world[0x3BAB], world[0x3BAC],
                      world[0x3BAD], 0);
        memcpy(&range_i, world + 0x3BB0, 4);
        ops->fog_range((float)range_i);
        fa = ms_float_at(world, 0x3BBC);
        fb = ms_float_at(world, 0x3BB8);
        fc = ms_float_at(world, 0x3BB4);
        ops->fog_factors(
            (float)((2.0 * (double)fb / (double)fa) / (double)fc),
            fb, fa);
        (void)ld_regs(ops, 0x4EE4AC, g->display_dev, 1, 0, 0);
        display_set_field6c(g->display_dev, 1);
        ops->call0(0x46D580);
        (void)ld_regs(ops, 0x48CFB0, ld_ptr(world), 1, 0, 0);
        (void)ld_regs(ops, 0x48C6A8, flag1, ld_ptr(units_name), 0, 0);
        if (flag2 == 0)
            strcpy((char *)name2, (char *)name);
        *g->g_world = g->world_struct;
        (void)ld_regs(ops, 0x4EC950, ld_ptr(g->world_struct), 0, 0, 0);
        w2 = ops->world_get();
        strcpy(g->rpc_path, "STRUCTS\\");
        strcat(g->rpc_path, (const char *)w2);
        strcat(g->rpc_path, ".RPC");
        w2 = ops->world_get();
        strcpy(g->gpc_path, "STRUCTS\\");
        strcat(g->gpc_path, (const char *)w2);
        strcat(g->gpc_path, ".GPC");
        (void)ld_regs(ops, 0x4EC994, ld_ptr(*g->g_world),
                      ld_ptr(g->gpc_path), ld_ptr(g->rpc_path), 0);
        ops->call0(0x435668);
        strcpy(env_name, (const char *)world);
        if (ow_ff_stricmp(env_name, "oasis05") == 0)
            strcpy(env_name, "oasis04");
        else if (ow_ff_stricmp(env_name, "oasis04") == 0)
            strcpy(env_name, "oasis07");
        (void)ld_regs(ops, 0x4B3544, *g->state_slot, 0,
                      ld_ptr(g->rpc_path), 0);
        *g->byte_f8c2d0 = world[0x30B4];
        memcpy(&wv, world + 0x3BD4, 2);
        lo = wv;
        memcpy(&wv, world + 0x3BD6, 2);
        hi = wv;
        (void)ld_regs(ops, 0x4B34E4, *g->state_slot, lo, hi, 0);
        (void)ld_regs(ops, 0x4B63B4, *g->state_slot,
                      ld_ptr(env_name), 0, 0);
        ops->call0(0x47916C);
        ops->call0(0x4D3F64);
        ops->call0(0x46D6B8);
        if (*g->inited == 0) {
            ops->call0(0x4663A0);
            if ((ld_regs(ops, 0x455578, 0, 0, 0, 0) & 0xFF) != 0 &&
                *g->net_eaa8 != 0)
                (void)ld_regs(ops, 0x4F6D9C, *g->net_eaa8, 0, 0, 0);
            (void)ld_regs(ops, 0x49BBE0, g->screen_obj, 0, 0, 0);
            ld_delete_fonts(g, ops);
            ops->call0(0x4D3F64);
            (void)ld_regs(ops, 0x4FEF60, g->state_aux, 0, 0, 0);
            for (i = 0; i <= 28; i++)
                (void)ld_regs(ops, 0x4B678C, *g->state_slot, i, 0, 0);
            (void)ld_regs(ops, 0x4B3544, *g->state_slot, 0, 0, 0);
            (void)ld_regs(ops, 0x4CFF9C, *g->display_slot, 1, 0, 0);
            ops->call0(0x4E7484);
            (void)ld_regs(ops, 0x4EE968, g->display_dev, 0, 0, 1);
            *g->inited = 1;
        }
    }
    return 0;
}

/* Batch 171: live_object_release (0x453408), CD audio/music stop & query
 * (0x4B59D0, 0x4F96A0, 0x4F86C4, 0x4F84A8, 0x4B629C), and mission_menu_init
 * (0x46BE14). */

static uint32_t m171_rd32(const uint8_t *p, size_t off)
{
    uint32_t v;
    memcpy(&v, p + off, sizeof v);
    return v;
}

static void m171_wr32(uint8_t *p, size_t off, uint32_t v)
{
    memcpy(p + off, &v, sizeof v);
}

/* live_object_release (0x453408). Re-reads *count each iteration before
 * clearing the released slot, matching 0x453433..0x453447. */
int32_t ow_live_object_release(int32_t eax_in, uint32_t *slots,
                               const int32_t *count,
                               ow_live_dtor_fn call_dtor)
{
    int32_t i = 0;
    int32_t ret = eax_in;
    if (*count <= 0)
        return ret;
    for (;;) {
        uint32_t obj = slots[i];
        int32_t limit;
        if (obj != 0) {
            uint32_t vt = m171_rd32((const uint8_t *)(uintptr_t)obj, 0x3C);
            uint32_t fn = m171_rd32((const uint8_t *)(uintptr_t)vt, 0);
            ret = call_dtor(fn, obj, 2u);
        } else {
            ret = 0;
        }
        limit = *count;
        slots[i] = 0;
        i++;
        if (i >= limit)
            break;
    }
    return ret;
}

/* music_stop (0x4B59D0). Always returns 0xE0. */
int32_t ow_music_stop(int32_t *state_c028, int32_t *state_c1d4,
                      uint8_t *tracks_c080, uint32_t music_obj,
                      const ow_sound_ops *ops)
{
    size_t off;
    *state_c028 = -2;
    *state_c1d4 = -1;
    (void)snd_call(ops, 0x4F96A0u, (int32_t)music_obj, -2, -1);
    for (off = 0x20u; off <= 0xE0u; off += 0x20u)
        m171_wr32(tracks_c080, off, 0);
    return 0xE0;
}

/* cd_music_stop (0x4F96A0). */
int32_t ow_cd_music_stop(uint8_t *cd_obj, const ow_sound_ops *ops)
{
    return snd_call(ops, 0x4F86C4u, (int32_t)(uintptr_t)cd_obj, 5, 0);
}

/* cd_audio_command (0x4F86C4). */
int32_t ow_cd_audio_command(uint8_t *cd_obj, uint8_t cmd,
                            const ow_cd_audio_ops *ops,
                            const ow_sound_ops *vops)
{
    uint32_t err;
    int retry;
    do {
        retry = 0;
        err = 0;
        switch (cmd) {
        case 0: {
            int32_t drive = snd_call(vops, 0x4CE970u, 0, 0, 0);
            err = (uint32_t)snd_call(vops, 0x4F7DCCu,
                                     (int32_t)(uintptr_t)cd_obj, drive, 0);
            break;
        }
        case 1:
            err = (uint32_t)snd_call(vops, 0x4F7F80u,
                                     (int32_t)(uintptr_t)cd_obj, 0, 0);
            break;
        case 2:
            err = (uint32_t)snd_call(vops, 0x4F804Cu,
                                     (int32_t)(uintptr_t)cd_obj, 0, 0);
            break;
        case 3:
            err = (uint32_t)snd_call(vops, 0x4F811Cu,
                                     (int32_t)(uintptr_t)cd_obj, 0, 0);
            break;
        case 4:
            if (m171_rd32(cd_obj, 0x24) != 0) {
                uint32_t thread = m171_rd32(cd_obj, 0x1C);
                if (thread != 0) {
                    (void)ops->terminate_thread(thread, 0);
                    m171_wr32(cd_obj, 0x1C, 0);
                }
                if (m171_rd32(cd_obj, 0x24) != 0) {
                    uint32_t status[4];
                    memset(status, 0, sizeof status);
                    status[2] = 4u; /* MCI_STATUS_MODE */
                    err = ops->mci_send_command(m171_rd32(cd_obj, 0),
                                                0x814u, 0x100u, status);
                    if (err == 0 && status[1] != 0x20Du) {
                        uint32_t gen[2];
                        memset(gen, 0, sizeof gen);
                        err = ops->mci_send_command(m171_rd32(cd_obj, 0),
                                                    0x809u, 0u, gen);
                    }
                }
            }
            break;
        case 5:
            if (m171_rd32(cd_obj, 0x24) != 0) {
                uint32_t thread = m171_rd32(cd_obj, 0x1C);
                uint32_t gen[2];
                if (thread != 0) {
                    (void)ops->terminate_thread(thread, 0);
                    m171_wr32(cd_obj, 0x1C, 0);
                }
                memset(gen, 0, sizeof gen);
                err = ops->mci_send_command(m171_rd32(cd_obj, 0),
                                            0x808u, 0u, gen);
            }
            break;
        case 6:
            err = (uint32_t)snd_call(vops, 0x4F82DCu,
                                     (int32_t)(uintptr_t)cd_obj, 0, 0);
            break;
        case 7:
            if (m171_rd32(cd_obj, 0x24) != 0) {
                uint32_t setp[3];
                memset(setp, 0, sizeof setp);
                err = ops->mci_send_command(m171_rd32(cd_obj, 0),
                                            0x80Du, 0x100u, setp);
            }
            break;
        case 8:
            if (m171_rd32(cd_obj, 0x24) != 0) {
                uint32_t setp[3];
                memset(setp, 0, sizeof setp);
                err = ops->mci_send_command(m171_rd32(cd_obj, 0),
                                            0x80Du, 0x200u, setp);
            }
            break;
        case 9:
            err = (uint32_t)snd_call(vops, 0x4F83A0u,
                                     (int32_t)(uintptr_t)cd_obj, 0, 0);
            break;
        default:
            err = 0;
            break;
        }
        if (err != 0) {
            char errbuf[0x80];
            (void)ops->mci_get_error_string(err, errbuf, 0x80u);
            if (err == 0x123u) {
                ow_cb_args a;
                memset(&a, 0, sizeof a);
                a.stack[0] = 0;
                if (vops->call_regs(0x5023B0u, &a) == 4)
                    retry = 1;
            }
        }
    } while (retry);
    return (int32_t)err;
}

/* cd_has_audio_tracks (0x4F84A8). Returns EDX:EAX (EDX keeps out when
 * closed, or mirrors err when open). */
uint64_t ow_cd_has_audio_tracks(const uint8_t *cd_obj, int32_t *out,
                                const ow_cd_audio_ops *ops)
{
    uint32_t status[4];
    uint32_t err;
    if (m171_rd32(cd_obj, 0x24) == 0)
        return ((uint64_t)(uint32_t)(uintptr_t)out << 32);
    memset(status, 0, sizeof status);
    status[2] = 5u; /* MCI_STATUS_MEDIA_PRESENT */
    err = ops->mci_send_command(m171_rd32(cd_obj, 0), 0x814u, 0x100u, status);
    *out = err == 0 ? (int32_t)status[1] : 0;
    return ((uint64_t)err << 32) | err;
}

/* cd_music_available (0x4B629C). Preserves upper 24 bits of EAX from the
 * last intermediate read, matching mov al, 1 / xor al, al. */
int32_t ow_cd_music_available(uint8_t *cd_obj, const int32_t *cd_open_flag,
                              const int32_t *cd_track_word,
                              const ow_sound_ops *ops)
{
    int32_t out = 0;
    int32_t discs;
    uint32_t eax_hi;
    if (*cd_open_flag == 0)
        return 0;
    (void)snd_call(ops, 0x4F84A8u, (int32_t)(uintptr_t)cd_obj,
                   (int32_t)(uintptr_t)&out, 0);
    discs = snd_call(ops, 0x4CEC78u, 0, 0, 0);
    eax_hi = (uint32_t)discs;
    if (discs >= 1 && discs <= 3) {
        int32_t raw = *cd_track_word;
        int32_t tag = raw < 0
            ? (int32_t)(~((~(uint32_t)raw) >> 16))
            : (int32_t)((uint32_t)raw >> 16);
        eax_hi = (uint32_t)tag;
        if (tag != 0x1B)
            return (int32_t)(eax_hi & ~0xFFu);
    }
    if (out == 0)
        return (int32_t)(eax_hi & ~0xFFu);
    return (int32_t)((eax_hi & ~0xFFu) | 1u);
}

static void menu171_load_strings(uint8_t *menu,
                                 const ow_mission_menu_init_globals *g,
                                 const ow_sound_ops *ops,
                                 const ow_string_load_ops *sops)
{
    int32_t net = snd_call(ops, 0x455578u, 0, 0, 0);
    int32_t title_id = (int32_t)m171_rd32(menu, (net & 0xFF) != 0 ? 8u : 0xCu);
    int32_t i;
    (void)ow_string_load(*g->string_handle_slot, title_id,
                         (char *)(menu + 0x10), 0x28, NULL, sops);
    for (i = 0; i < (int32_t)m171_rd32(menu, 0); i++) {
        int32_t item_id = (int32_t)m171_rd32(menu, 0x38u + (size_t)i * 0x3Cu);
        (void)ow_string_load(*g->string_handle_slot, item_id,
                             (char *)(menu + 0x3Cu + (size_t)i * 0x3Cu),
                             0x28, NULL, sops);
    }
}

/* mission_menu_init (0x46BE14). */
int32_t ow_mission_menu_init(const ow_mission_menu_init_globals *g,
                             const ow_sound_ops *ops,
                             const ow_string_load_ops *sops)
{
    int32_t i, modes, height;
    for (i = 0; i < 17; i++) {
        char buf[0x50];
        buf[0] = '\0';
        (void)ow_string_load(*g->string_handle_slot, 0x7A2E + i,
                             buf, 0x50, NULL, sops);
        g->shortcut_keys[i] =
            (uint8_t)snd_call(ops, 0x4F396Bu, (int32_t)(uintptr_t)buf, 0, 0);
    }

    menu171_load_strings(g->menu_main, g, ops, sops);

    if ((snd_call(ops, 0x4B629Cu, (int32_t)*g->audio_obj_slot, 0, 0) & 0xFF) != 0) {
        memcpy(g->menu_audio, g->tpl_audio_cd, 0x290u);
        m171_wr32(g->menu_main, 0x70u, g->cb_audio_cd);
    } else {
        memcpy(g->menu_audio, g->tpl_audio_nocd, 0x290u);
        m171_wr32(g->menu_main, 0x70u, g->cb_audio_nocd);
    }
    menu171_load_strings(g->menu_audio, g, ops, sops);

    for (i = 0; i < 4; i++)
        menu171_load_strings(g->menu_other[i], g, ops, sops);

    m171_wr32(g->toggle_fog, 0, 2u);
    m171_wr32(g->toggle_fog, 4, (uint32_t)*g->fog_val);
    m171_wr32(g->toggle_fog, 0x198u, g->cb_fog);
    m171_wr32(g->toggle_fog, 0x19Cu, 0u);
    (void)ow_string_load(*g->string_handle_slot, 0x7935,
                         (char *)(g->toggle_fog + 8), 0x28, NULL, sops);
    (void)ow_string_load(*g->string_handle_slot, 0x7936,
                         (char *)(g->toggle_fog + 0x30), 0x28, NULL, sops);

    m171_wr32(g->toggle_music, 0, 2u);
    m171_wr32(g->toggle_music, 4, (uint32_t)*g->music_val);
    m171_wr32(g->toggle_music, 0x198u, g->cb_music);
    m171_wr32(g->toggle_music, 0x19Cu, 0u);
    (void)ow_string_load(*g->string_handle_slot, 0x7940,
                         (char *)(g->toggle_music + 8), 0x28, NULL, sops);
    (void)ow_string_load(*g->string_handle_slot, 0x793F,
                         (char *)(g->toggle_music + 0x30), 0x28, NULL, sops);

    modes = snd_call(ops, 0x4EED00u, (int32_t)g->display_dev, 0, 0);
    if (modes > 10)
        modes = 10;
    m171_wr32(g->menu_res, 0, (uint32_t)modes);
    for (i = 0; i < (int32_t)m171_rd32(g->menu_res, 0); i++) {
        int32_t inserts[2];
        inserts[0] = (int32_t)m171_rd32(g->display_modes, (size_t)i * 12u);
        inserts[1] = (int32_t)m171_rd32(g->display_modes, (size_t)i * 12u + 4u);
        (void)ow_string_load(*g->string_handle_slot, 0x7937,
                             (char *)(g->menu_res + 8 + (size_t)i * 0x28u),
                             0x28, inserts, sops);
    }

    m171_wr32(g->menu_res, 0x198u, 0u);
    m171_wr32(g->menu_res, 0x19Cu, g->cb_res);
    height = snd_call(ops, 0x4ED7C0u, (int32_t)g->font_obj,
                      (int32_t)(uintptr_t)(g->menu_main + 0x3C), 0);
    *g->menu_item_h = height;
    *g->menu_current = (uint32_t)(uintptr_t)g->menu_main;
    m171_wr32(g->menu_main, 4u, 0u);
    *g->menu_x = 20;
    *g->menu_active = 0;
    *g->menu_state_fc = 0;
    *g->menu_state_800 = 1;
    *g->menu_state_804 = 0;
    m171_wr32(g->menu_other[3], 4u, 0u);
    *g->menu_y = (int32_t)((double)height * 1.5 + 52.0);
    return 0;
}

/* ---- Batch 172: mission cleanup, HUD, reticle, particles, hotkeys ---- */
static uint16_t m172_rd16(const uint8_t *p, size_t off)
{
    uint16_t v;
    memcpy(&v, p + off, sizeof v);
    return v;
}

static void m172_wr16(uint8_t *p, size_t off, uint16_t v)
{
    memcpy(p + off, &v, sizeof v);
}

/* qmix_open_wave_search (0x4D363C). */
int32_t ow_qmix_open_wave_search(int32_t session, const char *rel_path,
                                 int32_t a3, int32_t flags,
                                 const ow_qmix_open_wave_globals *g,
                                 const ow_qmix_open_wave_ops *ops)
{
    char buf[0x12C];
    int32_t i;
    if (*g->disabled != 0 || session == 0)
        return 0;
    if (*g->search_count <= 0)
        return 0;
    for (i = 0; i < *g->search_count; i++) {
        if (g->types[i] != 5) {
            ow_cb_args a;
            int32_t wave;
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)buf;
            a.edx = 0x12C;
            a.ebx = (int32_t)(uintptr_t)g->dirs[i];
            a.ecx = (int32_t)(uintptr_t)rel_path;
            (void)ops->call_regs(0x4CEC10u, &a);
            wave = ops->open_wave(session, buf, a3, flags);
            if (wave != 0)
                return wave;
        }
    }
    return 0;
}

/* pickups_draw (0x46E184). */
int32_t ow_pickups_draw(uint8_t *display_obj, const ow_pickups_draw_globals *g,
                        const ow_sound_ops *ops)
{
    uint8_t *node = (uint8_t *)(uintptr_t)(uint32_t)snd_call(
        ops, 0x4CC834u, 0, 0, 0);
    const int32_t *voff = (const int32_t *)(uintptr_t)(uint32_t)snd_call(
        ops, 0x4E1D00u, 0, 0, 0);
    int32_t neg_off[3];
    uint8_t *mat_a = node + 0x54;
    uint8_t *mat_b = node + 0x84;
    int32_t i;

    neg_off[0] = -voff[0];
    neg_off[1] = -voff[1];
    neg_off[2] = -voff[2];

    for (i = 0; ; i++) {
        int32_t count = (int32_t)(*g->count_word);
        uint8_t *rec;
        int32_t delta[3], t1[3], t2[3];
        int32_t neg_r;
        if (i >= count)
            return count;
        rec = g->records + (size_t)i * 0x94u;
        if (rec[0x90] == 0 || rec[0x91] != 0)
            continue;
        if (snd_call(ops, 0x4C68B8u, (int32_t)(uintptr_t)neg_off,
                     (int32_t)(uintptr_t)rec, 0)
            > (int32_t)m171_rd32(rec, 0x0Cu))
            continue;
        delta[0] = voff[0] + (int32_t)m171_rd32(rec, 0u);
        delta[1] = voff[1] + (int32_t)m171_rd32(rec, 4u);
        delta[2] = voff[2] + (int32_t)m171_rd32(rec, 8u);
        (void)snd_call(ops, 0x4C6684u, (int32_t)(uintptr_t)mat_a,
                       (int32_t)(uintptr_t)delta, (int32_t)(uintptr_t)t1);
        neg_r = -(int32_t)m171_rd32(rec, 0x10u);
        if (neg_r > t1[0] || neg_r > t1[1] || neg_r > t1[2])
            continue;
        (void)snd_call(ops, 0x4C6684u, (int32_t)(uintptr_t)mat_b,
                       (int32_t)(uintptr_t)delta, (int32_t)(uintptr_t)t2);
        neg_r = -(int32_t)m171_rd32(rec, 0x10u);
        if (neg_r > t2[0] || neg_r > t2[1])
            continue;
        (void)snd_call(ops, 0x4D4E18u, (int32_t)(uintptr_t)display_obj,
                       (int32_t)(uintptr_t)(rec + 0x18), 0);
    }
}

/* nuke_clear (0x4E71CC). */
uint8_t *ow_nuke_clear(uint8_t *nuke)
{
    m171_wr32(nuke, 0x50u, 0u);
    m171_wr32(nuke, 4u, 0u);
    return nuke;
}

/* particles_step (0x431F88). */
void ow_particles_step(int32_t dt, uint8_t *slots, const ow_sound_ops *ops)
{
    int i;
    for (i = 0; i < 100; i++) {
        uint8_t *p = slots + (size_t)i * 0x30u;
        const uint8_t *kind;
        int32_t dx, dy, dz;
        if (p[0] == 0)
            continue;
        kind = (const uint8_t *)(uintptr_t)m171_rd32(p, 0x0Cu);
        p[9] = (uint8_t)(p[9] + (uint8_t)dt);
        if (p[9] > kind[0x0E]) {
            int32_t step = (int32_t)kind[0x0E];
            int32_t rem;
            uint8_t *nuke;
            p[0x0A] = (uint8_t)(p[0x0A] + 1u);
            m172_wr16(p, 4u, (uint16_t)(m172_rd16(p, 4u) + m172_rd16(p, 6u)));
            rem = (int32_t)p[9] - step;
            p[9] = (uint8_t)(rem >= step - 1 ? step - 1 : rem);
            nuke = (uint8_t *)(uintptr_t)m171_rd32(p, 0x2Cu);
            if (nuke != NULL) {
                if ((int8_t)p[0x0A] < 3) {
                    int32_t lvl = (int32_t)m171_rd32(nuke, 0x48u);
                    if (lvl < 0x1E)
                        (void)snd_call(ops, 0x4E723Cu,
                                       (int32_t)(uintptr_t)nuke, lvl + 2, 0);
                } else {
                    int32_t lvl = (int32_t)m171_rd32(nuke, 0x48u);
                    if (lvl > 0x0E) {
                        (void)snd_call(ops, 0x4E723Cu,
                                       (int32_t)(uintptr_t)nuke, lvl - 2, 0);
                    } else {
                        (void)snd_call(ops, 0x4E71CCu,
                                       (int32_t)(uintptr_t)nuke, 0, 0);
                        m171_wr32(p, 0x2Cu, 0u);
                    }
                }
            }
            if ((int32_t)(int8_t)p[0x0A] >= (int32_t)(uint8_t)kind[0x0D]) {
                if (p[8] > 0) {
                    p[0x0A] = 0;
                    p[8] = (uint8_t)(p[8] - 1u);
                } else {
                    nuke = (uint8_t *)(uintptr_t)m171_rd32(p, 0x2Cu);
                    if (nuke != NULL)
                        (void)snd_call(ops, 0x4E71CCu,
                                       (int32_t)(uintptr_t)nuke, 0, 0);
                    p[0] = 0;
                }
            }
        }
        dx = (int32_t)((uint32_t)m171_rd32(p, 0x1Cu) * (uint32_t)dt) / 2;
        dy = (int32_t)((uint32_t)m171_rd32(p, 0x20u) * (uint32_t)dt) / 2;
        dz = (int32_t)((uint32_t)m171_rd32(p, 0x24u) * (uint32_t)dt) / 2;
        m171_wr32(p, 0x10u, (uint32_t)((int32_t)m171_rd32(p, 0x10u) + dx));
        m171_wr32(p, 0x14u, (uint32_t)((int32_t)m171_rd32(p, 0x14u) + dy));
        m171_wr32(p, 0x18u, (uint32_t)((int32_t)m171_rd32(p, 0x18u) + dz));
    }
}

/* countdown_draw (0x437238). */
void ow_countdown_draw(const ow_countdown_draw_globals *g,
                       const ow_sound_ops *ops)
{
    ow_cb_args a;
    if (*g->visible != 0) {
        char buf[0x40];
        int32_t h, y;
        memset(&a, 0, sizeof a);
        a.stack[0] = (int32_t)(uintptr_t)buf;
        a.stack[1] = (int32_t)(uintptr_t)g->fmt_countdown;
        a.stack[2] = (int32_t)(uintptr_t)g->label;
        a.stack[3] = *g->mins;
        a.stack[4] = *g->secs;
        (void)ops->call_regs(0x4EE38Au, &a);
        (void)snd_call(ops, 0x4E72C8u, 0, 0, 0);
        h = snd_call(ops, 0x4E72D4u, 0, 0, 0);
        y = (int32_t)((double)h * 0.6875);
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)g->style;
        a.edx = (int32_t)(uintptr_t)buf;
        a.ebx = 11;
        a.ecx = y;
        a.stack[0] = 1;
        (void)ops->call_regs(0x4ECE34u, &a);
        *g->visible = 0;
    }
    if (*g->status_flag != 0) {
        int i;
        const char *last;
        for (i = 0; i < 5; i++) {
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)g->style;
            a.edx = (int32_t)(uintptr_t)(g->status_lines + (size_t)i * 0x80u);
            a.ebx = 0x28;
            a.ecx = 0x3C + i * 0x14;
            a.stack[0] = 1;
            (void)ops->call_regs(0x4ECE34u, &a);
        }
        last = ((int8_t)*g->status_flag == 1) ? g->status_line5_a
                                              : g->status_line5_b;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)g->style;
        a.edx = (int32_t)(uintptr_t)last;
        a.ebx = 0x28;
        a.ecx = 0xA0;
        a.stack[0] = 1;
        (void)ops->call_regs(0x4ECE34u, &a);
    }
}

/* hud_view_project_offset (0x4ADFF4). */
int32_t ow_hud_view_project_offset(const int32_t *a, const int32_t *mat,
                                   const int32_t *b, int32_t *out,
                                   int32_t *saved_xy, const ow_sound_ops *ops)
{
    int32_t sum[3];
    sum[0] = b[0] + a[0];
    sum[1] = b[1] + a[1];
    sum[2] = b[2] + a[2];
    (void)snd_call(ops, 0x4C6610u, (int32_t)(uintptr_t)mat,
                   (int32_t)(uintptr_t)sum, (int32_t)(uintptr_t)out);
    saved_xy[0] = out[0];
    saved_xy[1] = out[1];
    return out[1];
}

/* hud_reticle (0x4ADB58). */
void ow_hud_reticle(int32_t slot, int32_t *vec, int32_t mode,
                    const ow_hud_reticle_globals *g, const ow_sound_ops *ops)
{
    uint8_t *dst = g->packets + ((size_t)slot << 6);
    int16_t sx = (int16_t)snd_call(ops, 0x4E0610u, 0, 0, 0);
    int16_t sy = (int16_t)snd_call(ops, 0x4E0630u, 0, 0, 0);
    const uint8_t *vw = (const uint8_t *)(uintptr_t)(uint32_t)snd_call(
        ops, 0x4E0704u, 0, 0, 0);
    int16_t x0 = (int16_t)m172_rd16(vw, 0u);
    int16_t y0 = (int16_t)m172_rd16(vw, 2u);
    int16_t w_in = (int16_t)m172_rd16(vw, 4u);
    int16_t h_in = (int16_t)m172_rd16(vw, 6u);
    int16_t x_max = (int16_t)(x0 + w_in - 1);
    int16_t y_max = (int16_t)(y0 + h_in - 1);
    int16_t w = (int16_t)(x_max - x0 + 1);
    int16_t h = (int16_t)(y_max - y0 + 1);
    int32_t cx, cy, h_now, outer, inner, px, py;

    m172_wr16(g->state, 0x0Eu, (uint16_t)x_max);
    m172_wr16(g->state, 0x12u, (uint16_t)y_max);
    m172_wr16(g->state, 0x00u, (uint16_t)w);
    m172_wr16(g->state, 0x02u, (uint16_t)h);
    cx = (int32_t)(int16_t)((int32_t)w / 2 + (int32_t)x0);
    cy = (int32_t)(int16_t)((int32_t)h / 2 + (int32_t)y0);
    m171_wr32(g->state, 0x04u, (uint32_t)cx);
    m172_wr16(g->state, 0x0Cu, (uint16_t)x0);
    m171_wr32(g->state, 0x08u, (uint32_t)cy);
    m172_wr16(g->state, 0x10u, (uint16_t)y0);
    (void)snd_call(ops, 0x4E1C8Cu, 0, (int32_t)(uintptr_t)(g->state + 4),
                   (int32_t)(uintptr_t)(g->state + 8));

    if (vec[2] < 0)
        vec[2] = -vec[2];
    if (vec[2] == 0)
        vec[2] = 50;

    vec[0] = ((int32_t)sx * vec[0]) / vec[2]
             + (int32_t)m171_rd32(g->state, 4u);
    vec[1] = ((int32_t)sy * vec[1]) / vec[2]
             + (int32_t)m171_rd32(g->state, 8u);

    h_now = (int32_t)(int16_t)m172_rd16(g->state, 2u);
    outer = h_now / 60;
    inner = h_now / 120;
    px = (int32_t)(int16_t)vec[0];
    py = (int32_t)(int16_t)vec[1];

    m172_wr16(dst, 0x08u, (uint16_t)(px - outer));
    m172_wr16(dst, 0x0Au, (uint16_t)(py - outer));
    m172_wr16(dst, 0x0Cu, (uint16_t)(px - inner));
    m172_wr16(dst, 0x0Eu, (uint16_t)(py - inner));

    m172_wr16(dst, 0x18u, (uint16_t)(px + outer));
    m172_wr16(dst, 0x1Au, (uint16_t)(py - outer));
    m172_wr16(dst, 0x1Cu, (uint16_t)(px + inner));
    m172_wr16(dst, 0x1Eu, (uint16_t)(py - inner));

    m172_wr16(dst, 0x28u, (uint16_t)(px + outer));
    m172_wr16(dst, 0x2Au, (uint16_t)(py + outer));
    m172_wr16(dst, 0x2Cu, (uint16_t)(px + inner));
    m172_wr16(dst, 0x2Eu, (uint16_t)(py + inner));

    m172_wr16(dst, 0x38u, (uint16_t)(px - outer));
    m172_wr16(dst, 0x3Au, (uint16_t)(py + outer));
    m172_wr16(dst, 0x3Cu, (uint16_t)(px - inner));
    m172_wr16(dst, 0x3Eu, (uint16_t)(py + inner));

    if ((int8_t)(mode & 0xFF) != -1) {
        int k;
        if ((uint8_t)(mode & 0xFF) == 0) {
            for (k = 0; k < 4; k++) {
                dst[k * 0x10 + 4] = 0;
                dst[k * 0x10 + 5] = 0xF8u;
                dst[k * 0x10 + 6] = 0;
            }
        } else {
            for (k = 0; k < 4; k++) {
                dst[k * 0x10 + 4] = 0xF8u;
                dst[k * 0x10 + 5] = 0;
                dst[k * 0x10 + 6] = 0;
            }
        }
    }
}

/* player_camera_update (0x474CC0). Inlines 4-byte leaf 0x48257C (player+0x24). */
void ow_player_camera_update(int32_t player_idx, int32_t *out_vec,
                             uint8_t *players, const ow_sound_ops *ops)
{
    uint8_t *player = players + (size_t)player_idx * 0x48E4u;
    int32_t mat[12];
    int32_t fwd[3];
    int32_t target[3];
    int32_t basis, voff;
    ow_cb_args a;

    (void)snd_call(ops, 0x4C5DB0u, (int32_t)(uintptr_t)(player + 0x2AC),
                   (int32_t)(uintptr_t)mat, 0);
    fwd[0] = 0;
    fwd[1] = 0x7D00;
    fwd[2] = 0;
    (void)snd_call(ops, 0x4C6684u, (int32_t)(uintptr_t)mat,
                   (int32_t)(uintptr_t)fwd, (int32_t)(uintptr_t)target);
    target[0] += (int32_t)m171_rd32(player, 0x24u);
    target[1] += (int32_t)m171_rd32(player, 0x28u);
    target[2] += (int32_t)m171_rd32(player, 0x2Cu);

    basis = snd_call(ops, 0x4E1D20u, 0, 0, 0);
    voff = snd_call(ops, 0x4E1D00u, 0, 0, 0);

    memset(&a, 0, sizeof a);
    a.eax = voff;
    a.edx = basis;
    a.ebx = (int32_t)(uintptr_t)target;
    a.ecx = (int32_t)(uintptr_t)out_vec;
    (void)ops->call_regs(0x4ADFF4u, &a);

    (void)snd_call(ops, 0x4ADB58u, 0, (int32_t)(uintptr_t)out_vec, -1);
}

/* player_hud_message_push (0x4740E4). */
static void hud172_enqueue_str(uint8_t *player, const char *src)
{
    int32_t widx = (int32_t)m171_rd32(player, 0x48DCu);
    uint8_t *slot = player + 0x4654u + (size_t)widx * 0x50u;
    int32_t count;

    strcpy((char *)slot, src);
    widx = (int32_t)m171_rd32(player, 0x48DCu);
    slot = player + 0x4654u + (size_t)widx * 0x50u;
    count = (int32_t)m171_rd32(player, 0x48D8u);
    m171_wr32(player, 0x4634u + (size_t)count * 4u, (uint32_t)(uintptr_t)slot);
    if (count == 0)
        m171_wr32(player, 0x48D4u, 0u);
    widx++;
    count++;
    m171_wr32(player, 0x48DCu, (uint32_t)(widx >= 8 ? 0 : widx));
    m171_wr32(player, 0x48D8u, (uint32_t)count);
}

void ow_player_hud_message_push(uint8_t *player, const char *text,
                                const ow_sound_ops *ops)
{
    char buf[0xA0];
    int32_t count;
    size_t len;
    int need_wrap = 0;

    memset(buf, 0, sizeof buf);
    (void)snd_call(ops, 0x5000D6u, (int32_t)(uintptr_t)buf,
                   (int32_t)(uintptr_t)text, 0x9C);

    count = (int32_t)m171_rd32(player, 0x48D8u);
    if (count == 8)
        return;
    if (count > 0) {
        uint32_t tail = m171_rd32(player, 0x4634u + (size_t)(count - 1) * 4u);
        if (snd_call(ops, 0x4CEF20u, (int32_t)(uintptr_t)buf,
                     (int32_t)tail, 0) == 0)
            return;
    }

    len = strlen(buf);
    if (len > 0x4Eu) {
        need_wrap = 1;
    } else if (len > 0x28u) {
        const uint8_t *vw = (const uint8_t *)(uintptr_t)(uint32_t)snd_call(
            ops, 0x4E0704u, 0, 0, 0);
        if ((int16_t)m172_rd16(vw, 4u) < 0x200)
            need_wrap = 1;
    }

    if (need_wrap) {
        size_t half = (len + 1u) >> 1;
        const char *p;
        size_t first_len;
        int32_t widx;
        uint8_t *slot;
        if ((int32_t)half > 0x4E)
            return;
        p = strchr(buf + half, ' ');
        if (p == NULL || *p == '\0' || (int32_t)(p - buf) > 0x4E)
            p = buf + half;
        first_len = (size_t)(p - buf);
        widx = (int32_t)m171_rd32(player, 0x48DCu);
        slot = player + 0x4654u + (size_t)widx * 0x50u;
        (void)snd_call(ops, 0x5000D6u, (int32_t)(uintptr_t)slot,
                       (int32_t)(uintptr_t)buf, (int32_t)first_len);
        slot[first_len] = '\0';
        count = (int32_t)m171_rd32(player, 0x48D8u);
        m171_wr32(player, 0x4634u + (size_t)count * 4u,
                  (uint32_t)(uintptr_t)slot);
        if (count == 0)
            m171_wr32(player, 0x48D4u, 0u);
        widx++;
        count++;
        m171_wr32(player, 0x48DCu, (uint32_t)(widx >= 8 ? 0 : widx));
        m171_wr32(player, 0x48D8u, (uint32_t)count);
        if (count == 8)
            return;
        if (*p == ' ')
            p++;
        hud172_enqueue_str(player, p);
    } else {
        hud172_enqueue_str(player, buf);
    }
}

/* hud_msg_set (0x441614). */
int32_t ow_hud_msg_set(uint8_t *hud, const char *text, int32_t line,
                       ow_lstrcpy_a_fn lstrcpy_a)
{
    uint8_t *dst;
    if (line == 0)
        dst = hud + 0x1AC4u;
    else if (line == 1)
        dst = hud + 0x1CC8u;
    else if (line == 2)
        dst = hud + 0x1ECCu;
    else
        return (int32_t)(uintptr_t)text;
    if (text == NULL)
        return 0;
    return lstrcpy_a((char *)dst, text);
}

/* player_hud_message_tick (0x474354). */
int32_t ow_player_hud_message_tick(uint8_t *player, int32_t dt,
                                   const ow_hud_msg_tick_globals *g,
                                   const ow_sound_ops *ops)
{
    uint8_t *hud = player + 0x56Cu;
    int32_t count = (int32_t)m171_rd32(player, 0x48D8u);
    int32_t timer;

    if (count == 0)
        return snd_call(ops, 0x441614u, (int32_t)(uintptr_t)hud,
                        (int32_t)(uintptr_t)g->empty0, 0);

    timer = (int32_t)m171_rd32(player, 0x48D4u) + (int32_t)(int16_t)dt;
    m171_wr32(player, 0x48D4u, (uint32_t)timer);
    if (timer > 0xF0) {
        int i;
        for (i = 0; i < 7; i++)
            m171_wr32(player, 0x4634u + (size_t)i * 4u,
                      m171_rd32(player, 0x4638u + (size_t)i * 4u));
        m171_wr32(player, 0x48D4u, 0u);
        m171_wr32(player, 0x48D8u,
                  (uint32_t)((int32_t)m171_rd32(player, 0x48D8u) - 1));
    }

    (void)snd_call(ops, 0x441614u, (int32_t)(uintptr_t)hud,
                   (int32_t)m171_rd32(player, 0x4634u), 0);
    count = (int32_t)m171_rd32(player, 0x48D8u);
    (void)snd_call(ops, 0x441614u, (int32_t)(uintptr_t)hud,
                   count > 1 ? (int32_t)m171_rd32(player, 0x4638u)
                             : (int32_t)(uintptr_t)g->empty1, 1);
    count = (int32_t)m171_rd32(player, 0x48D8u);
    return snd_call(ops, 0x441614u, (int32_t)(uintptr_t)hud,
                    count > 2 ? (int32_t)m171_rd32(player, 0x463Cu)
                              : (int32_t)(uintptr_t)g->empty2, 2);
}

/* hud_panel_bg_draw (0x43DABC). */
void ow_hud_panel_bg_draw(uint8_t *panel, const ow_sound_ops *ops)
{
    int32_t vw = 0, vh = 0;
    int32_t p1e, p20, p24, p26;
    int32_t x0, y0, x1, y1, y2;
    uint8_t pkt_a[24], pkt_b[24];

    if (m171_rd32(panel, 0x1F8u) != 0u && m171_rd32(panel, 0x1FCu) == 0u)
        return;

    (void)snd_call(ops, 0x4E06D4u, (int32_t)(uintptr_t)&vw,
                   (int32_t)(uintptr_t)&vh, 0);

    p1e = (int32_t)(int16_t)m172_rd16(panel, 0x1Eu);
    p20 = (int32_t)(int16_t)m172_rd16(panel, 0x20u);
    p24 = (int32_t)(int16_t)m172_rd16(panel, 0x24u);
    p26 = (int32_t)(int16_t)m172_rd16(panel, 0x26u);

    x0 = (p1e * vw) / 640;
    y0 = (p20 * vh) / 480 - 1;
    x1 = (p24 * vw) / 640;
    y1 = (p26 * vh) / 480;
    y2 = ((p20 + 3) * vh) / 480;

    memset(pkt_a, 0, sizeof pkt_a);
    memset(pkt_b, 0, sizeof pkt_b);

    pkt_a[4] = 0;
    pkt_a[5] = 0x22u;
    pkt_a[6] = 0;
    pkt_a[7] = 0x28u;
    m172_wr16(pkt_a, 0x08u, (uint16_t)x0);
    m172_wr16(pkt_a, 0x0Au, (uint16_t)y0);
    m172_wr16(pkt_a, 0x0Cu, (uint16_t)x1);
    m172_wr16(pkt_a, 0x0Eu, (uint16_t)y0);
    m172_wr16(pkt_a, 0x10u, (uint16_t)x0);
    m172_wr16(pkt_a, 0x12u, (uint16_t)y1);
    m172_wr16(pkt_a, 0x14u, (uint16_t)x1);
    m172_wr16(pkt_a, 0x16u, (uint16_t)y2);

    pkt_b[4] = 0;
    pkt_b[5] = 0x29u;
    pkt_b[6] = 0;
    pkt_b[7] = 0x28u;
    m172_wr16(pkt_b, 0x08u, (uint16_t)x0);
    m172_wr16(pkt_b, 0x0Au, (uint16_t)y0);
    m172_wr16(pkt_b, 0x0Cu, (uint16_t)x1);
    m172_wr16(pkt_b, 0x0Eu, (uint16_t)y0);
    m172_wr16(pkt_b, 0x10u, (uint16_t)x0);
    m172_wr16(pkt_b, 0x12u, (uint16_t)y1);
    m172_wr16(pkt_b, 0x14u, (uint16_t)x1);
    m172_wr16(pkt_b, 0x16u, (uint16_t)y1);

    if ((snd_call(ops, 0x4E729Cu, 0, 0, 0) & 0xFF) == 0) {
        (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)pkt_a, 0, 0);
        (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)pkt_b, 0, 0);
    } else {
        (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)pkt_b, 0, 0);
        (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)pkt_a, 0, 0);
    }
}

/* hud_overlay_draw (0x442644). */
void ow_hud_overlay_draw(uint8_t *hud, ow_hud_sub_draw_fn call_sub,
                         const ow_sound_ops *ops)
{
    int i;
    if ((int8_t)hud[1] != 1)
        return;
    for (i = 0; i < 5; i++) {
        uint8_t *sub = hud + 0x16E4u + (size_t)i * 0x40u;
        uint32_t vt = m171_rd32(sub, 0x10u);
        uint32_t fn = m171_rd32((const uint8_t *)(uintptr_t)vt, 0x0Cu);
        call_sub(fn, (uint32_t)(uintptr_t)sub, vt);
    }
    for (i = 0; i < 6; i++) {
        m171_wr32(hud, 0x24C8u + (size_t)i * 0x5Cu + 0x58u, 4u);
        m171_wr32(hud, 0x26F0u + (size_t)(i + 1) * 0x204u - 8u, 4u);
    }
    (void)snd_call(ops, 0x43DABCu, (int32_t)(uintptr_t)(hud + 0x20A8u), 0, 0);
    m171_wr32(hud, 0x22A4u, 4u);
}

/* binding_key_code (0x4F36FC). */
uint32_t ow_binding_key_code(uint32_t action, int32_t slot,
                             const uint8_t *bindings)
{
    return (uint32_t)bindings[slot + (int32_t)(action & 0xFFu) * 2];
}

/* mission_hotkeys_poll (0x46E714). */
void ow_mission_hotkeys_poll(int32_t player_idx,
                             const ow_mission_hotkeys_globals *g,
                             const ow_sound_ops *ops)
{
    static const int32_t map[6][2] = {
        {0x67, 1}, {0x68, 2}, {0x6B, 3},
        {0x6A, 4}, {0x6C, 5}, {0x69, 6}
    };
    int i;
    *g->hotkey_slot = 0;
    for (i = 0; i < 6; i++) {
        int32_t bind = map[i][0];
        if ((snd_call(ops, 0x4CDC84u, bind, 0, 0) & 0xFF) != 0) {
            *g->hotkey_slot = map[i][1];
            if (g->player_flag[(size_t)player_idx * 0x48E4u] != 0
                || *g->clear_gate != 0) {
                int32_t k0 = snd_call(ops, 0x4F36FCu, bind, 0, 0) & 0xFF;
                int32_t k1;
                (void)snd_call(ops, 0x4DD0ACu, k0, 1, 0);
                k1 = snd_call(ops, 0x4F36FCu, bind, 1, 0) & 0xFF;
                (void)snd_call(ops, 0x4DD0ACu, k1, 0, 0);
            }
        }
    }
}

/* ---- Batch 173: input_consume_key, pause menu cluster, particles_draw ---- */

static int32_t m173_call4(int32_t (*fn)(uint32_t, ow_cb_args *), uint32_t va,
                          int32_t eax, int32_t edx, int32_t ebx, int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return fn(va, &a);
}

static int32_t m173_call5(int32_t (*fn)(uint32_t, ow_cb_args *), uint32_t va,
                          int32_t eax, int32_t edx, int32_t ebx, int32_t ecx,
                          int32_t s0)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    a.stack[0] = s0;
    return fn(va, &a);
}

/* input_consume_key (0x4DD0DC). */
uint32_t ow_input_consume_key(uint32_t key, const int32_t *kb_active,
                              uint8_t *key_state)
{
    uint32_t idx = key & 0xFFu;
    if (*kb_active == 0)
        return 0u;
    if (key_state[idx] == 0)
        return 0u;
    key_state[idx] = 0;
    return 1u;
}

/* mission_menu_draw (0x46CC74). */
void ow_mission_menu_draw(const ow_mission_menu_draw_globals *g,
                          const ow_mission_menu_draw_ops *ops)
{
    char dots[6];
    const uint8_t *menu;
    int32_t w[3], wtot, whalf;
    int32_t x, y, i, count;
    int32_t style_va = (int32_t)(uintptr_t)g->style;

    memcpy(dots, g->dots6, 6);
    if (*g->menu_active == 0)
        return;
    menu = *g->menu_current;
    if (menu == NULL)
        return;

    (void)m173_call4(ops->call_regs, 0x4ED8DCu, style_va, 1, 1, 0xFF);
    (void)m173_call4(ops->call_regs, 0x4ED8B4u, style_va, 0, 0xFF, 0xFF);
    (void)m173_call5(ops->call_regs, 0x4ECE34u, style_va,
                     (int32_t)(uintptr_t)(menu + 0x10), 0x14, 0x34, 2);

    x = *g->menu_x;
    y = *g->menu_y;
    w[0] = m173_call4(ops->call_regs, 0x4ED774u, style_va,
                      (int32_t)(uintptr_t)(dots + 0), 0, 0);
    w[1] = m173_call4(ops->call_regs, 0x4ED774u, style_va,
                      (int32_t)(uintptr_t)(dots + 2), 0, 0);
    w[2] = m173_call4(ops->call_regs, 0x4ED774u, style_va,
                      (int32_t)(uintptr_t)(dots + 4), 0, 0);
    wtot = w[0] + w[1] + w[2];
    whalf = wtot / 2;

    for (i = 0; ; i++) {
        int32_t sel, val_right = 0;
        const uint8_t *item;
        uint8_t kind;

        menu = *g->menu_current;
        count = (int32_t)m171_rd32(menu, 0u);
        if (i >= count)
            break;
        sel = (int32_t)m171_rd32(menu, 4u);
        if (i == sel) {
            y--;
            (void)m173_call4(ops->call_regs, 0x4ED8DCu, style_va, 1, 2, 0);
            (void)m173_call4(ops->call_regs, 0x4ED8B4u, style_va, 0xFF, 0xFF, 0);
            x--;
        } else {
            (void)m173_call4(ops->call_regs, 0x4ED8DCu, style_va, 1, 1, 0xFF);
            (void)m173_call4(ops->call_regs, 0x4ED8B4u, style_va, 0xFF, 0xFF, 0xFF);
        }

        menu = *g->menu_current;
        item = menu + (size_t)i * 0x3Cu;
        (void)m173_call5(ops->call_regs, 0x4ECE34u, style_va,
                         (int32_t)(uintptr_t)(item + 0x3C), x, y, 1);

        menu = *g->menu_current;
        item = menu + (size_t)i * 0x3Cu;
        kind = item[0x64];
        if (kind == 1u) {
            const uint8_t *opt = (const uint8_t *)(uintptr_t)m171_rd32(item, 0x68u);
            if (opt != NULL) {
                int32_t osel = (int32_t)m171_rd32(opt, 4u);
                const char *ostr = (const char *)(opt + 8u + (size_t)osel * 0x28u);
                int32_t dw;
                val_right = m173_call4(ops->call_regs, 0x4ED774u, style_va,
                                       (int32_t)(uintptr_t)ostr, 0, 0) + 0x14;
                dw = m173_call4(ops->call_regs, 0x4E72C8u, 0, 0, 0, 0);
                osel = (int32_t)m171_rd32(opt, 4u);
                ostr = (const char *)(opt + 8u + (size_t)osel * 0x28u);
                (void)m173_call5(ops->call_regs, 0x4ECE34u, style_va,
                                 (int32_t)(uintptr_t)ostr, dw - val_right, y, 1);
            }
        } else if (kind == 2u) {
            const uint8_t *sl = (const uint8_t *)(uintptr_t)m171_rd32(item, 0x68u);
            if (sl != NULL) {
                char num[40];
                int32_t dw;
                (void)ops->fmt_int(num, g->fmt_int, (int32_t)m171_rd32(sl, 0x0Cu));
                val_right = m173_call4(ops->call_regs, 0x4ED774u, style_va,
                                       (int32_t)(uintptr_t)num, 0, 0) + 0x14;
                dw = m173_call4(ops->call_regs, 0x4E72C8u, 0, 0, 0, 0);
                (void)m173_call5(ops->call_regs, 0x4ECE34u, style_va,
                                 (int32_t)(uintptr_t)num, dw - val_right, y, 1);
            }
        }

        menu = *g->menu_current;
        item = menu + (size_t)i * 0x3Cu;
        kind = item[0x64];
        if ((kind == 1u || kind == 2u) && wtot > 0) {
            int32_t lw = m173_call4(ops->call_regs, 0x4ED774u, style_va,
                                    (int32_t)(uintptr_t)(item + 0x3C), 0, 0);
            int32_t start = ((x + lw + wtot) / wtot) * wtot;
            int32_t r_al = ((val_right + whalf) / wtot) * wtot;
            int32_t is_sel = ((int32_t)m171_rd32(*g->menu_current, 4u) == i) ? 1 : 0;
            int32_t end = m173_call4(ops->call_regs, 0x4E72C8u, 0, 0, 0, 0) - r_al;
            int32_t prev = start;
            int32_t cur = start + w[0];
            int32_t phase = 0;

            while (cur < end) {
                if (phase == 1) {
                    (void)m173_call5(ops->call_regs, 0x4ECE34u, style_va,
                                     (int32_t)(uintptr_t)(dots + 2),
                                     prev - is_sel, y, 1);
                }
                phase++;
                if (phase > 2)
                    phase = 0;
                prev = cur;
                cur += w[phase];
            }
        }

        y += *g->menu_item_h;
        if ((int32_t)m171_rd32(*g->menu_current, 4u) == i) {
            x++;
            y++;
        }
    }
}

/* mission_menu_input (0x46CFF4). */
int32_t ow_mission_menu_input(const ow_mission_menu_input_globals *g,
                              const ow_sound_ops *ops)
{
    static const int32_t nav_acts[7] = { 0x14, 0, 1, 2, 3, 4, 0x12 };
    static const struct { int idx; uint32_t va; } shortcuts[5] = {
        { 1, 0x46D458u }, /* 0x7207C9 */
        { 2, 0x46D4A8u }, /* 0x7207CA */
        { 6, 0x46D7A8u }, /* 0x7207CE */
        { 5, 0x46D844u }, /* 0x7207CD */
        { 4, 0x46D8D8u }  /* 0x7207CC */
    };
    int i;

    for (i = 0; i < 7; i++)
        g->nav_flags[i] = (uint8_t)(snd_call(ops, 0x4CDC84u, nav_acts[i], 0, 0) & 0xFF);

    if ((snd_call(ops, 0x4CDC84u, 0x5F, 0, 0) & 0xFF) != 0)
        (void)snd_call(ops, 0x46D9CCu, 0, 0, 0);
    if ((snd_call(ops, 0x4CDC84u, 0x60, 0, 0) & 0xFF) != 0)
        (void)snd_call(ops, 0x46D9DCu, 0, 0, 0);

    for (i = 0; i < 5; i++) {
        if ((snd_call(ops, 0x4DD0DCu, (int32_t)g->keys[shortcuts[i].idx], 0, 0) & 0xFF) != 0)
            (void)snd_call(ops, shortcuts[i].va, 0, 0, 0);
    }

    /* Fog toggle key at 0x7207C8 (keys[0]). */
    if ((snd_call(ops, 0x4DD0DCu, (int32_t)g->keys[0], 0, 0) & 0xFF) != 0) {
        if (*g->fog_latch != 0) {
            uint8_t *world;
            uint8_t *opt;
            int32_t prev, next;
            *g->fog_latch = 0;
            world = (uint8_t *)(uintptr_t)(uint32_t)snd_call(ops, 0x4843D4u, 0, 0, 0);
            opt = *g->fog_opt;
            prev = (int32_t)m171_rd32(opt, 4u);
            *g->fog_state = prev;
            next = 1 - prev;
            m171_wr32(opt, 4u, (uint32_t)next);
            *g->fog_state = next;
            (void)snd_call(ops, 0x4E7DB4u, world[0x3BAA] != 0 ? next : 0, 0, 0);
        }
    } else {
        *g->fog_latch = 1;
    }

    /* Taunts (keys[7..16] = 0x7207CF..0x7207D8) when net game active. */
    if ((snd_call(ops, 0x455578u, 0, 0, 0) & 0xFF) != 0) {
        for (i = 0; i < 10; i++) {
            int32_t tid = (i < 9) ? (i + 1) : 0;
            if ((snd_call(ops, 0x4DD0DCu, (int32_t)g->keys[7 + i], 0, 0) & 0xFF) != 0) {
                if (g->taunt_latches[i] != 0) {
                    g->taunt_latches[i] = 0;
                    (void)snd_call(ops, 0x457488u, tid, 0, 0);
                }
            } else {
                g->taunt_latches[i] = 1;
            }
        }
    }

    /* Hotkey menu key at 0x7207CB (keys[3]). */
    if ((snd_call(ops, 0x4DD0DCu, (int32_t)g->keys[3], 0, 0) & 0xFF) != 0) {
        *g->menu_active = 1;
        (void)snd_call(ops, 0x4375ACu, 0, 0, 0);
        *g->menu_current = g->menu_hotkey;
        m171_wr32(g->menu_hotkey, 4u, 0u);
        *g->menu_state_800 = 1;
    }

    if (*g->menu_active != 0)
        (void)snd_call(ops, 0x4CDC24u, 0, 0, 0);
    return 0;
}

/* mission_menu_update (0x46C698). */
void ow_mission_menu_update(const ow_mission_menu_update_globals *g,
                            const ow_mission_menu_update_ops *ops)
{
    int32_t sel_snap = 0;
    uint8_t *menu, *item;

    /* ESC edge-latch toggle (nav_flags[0] = 0x7207DC). */
    if (g->nav_flags[0] != 0) {
        if (*g->esc_ready != 0) {
            if (*g->menu_active == 1) {
                if (*g->menu_state_800 == 1)
                    *g->menu_active = 0;
            } else {
                uint8_t *old;
                *g->menu_active = 1;
                (void)m173_call4(ops->call_regs, 0x4375ACu, 0, 0, 0, 0);
                old = *g->menu_current;
                *g->menu_state_800 = 1;
                *g->menu_current = g->menu_main;
                if (old != NULL)
                    m171_wr32(old, 4u, 0u);
            }
            *g->esc_ready = 0;
        }
    } else {
        if (*g->menu_active == 0)
            *g->esc_ready = 1;
        if (*g->esc_ready == 0 && g->nav_flags[0] == 0)
            *g->esc_ready = 1;
    }

    /* Closed menu path. */
    if (*g->menu_active == 0) {
        if ((m173_call4(ops->call_regs, 0x455578u, 0, 0, 0, 0) & 0xFF) != 0)
            return;
        if (*g->menu_was_open != 0) {
            if (*g->cd_was_playing != 0) {
                if (*g->cd_track_cur != *g->cd_track_saved) {
                    (void)m173_call4(ops->call_regs, 0x4B5A0Cu,
                                     *g->music_mgr, *g->cd_track_cur, 0, 0);
                } else {
                    *g->cd_was_playing = 0;
                    (void)m173_call4(ops->call_regs, 0x4F86C4u,
                                     (int32_t)(uintptr_t)g->cd_dev, 3, 0, 0);
                    (void)m173_call4(ops->call_regs, 0x4B4F08u, 0, 0, 0, 0);
                }
            }
            (void)m173_call4(ops->call_regs, 0x4D03D4u, *g->sound_mgr, 0, 0, 0);
            *g->menu_was_open = 0;
        }
        *g->menu_need_init = 1;
        return;
    }

    /* First-open initialization. */
    if (*g->menu_need_init != 0) {
        int has_cd = (m173_call4(ops->call_regs, 0x4B629Cu,
                                 *g->music_mgr, 0, 0, 0) & 0xFF) != 0;
        uint32_t title_id;
        int32_t cnt, i;

        if (has_cd) {
            memcpy(g->audio_menu, g->tpl_cd, 0x290u);
            *g->audio_cb_slot = 0x46DA2Cu;
        } else {
            memcpy(g->audio_menu, g->tpl_nocd, 0x290u);
            *g->audio_cb_slot = 0x46DAD4u;
        }

        if ((m173_call4(ops->call_regs, 0x455578u, 0, 0, 0, 0) & 0xFF) != 0)
            title_id = m171_rd32(g->audio_menu, 8u);
        else
            title_id = m171_rd32(g->audio_menu, 0x0Cu);
        ops->load_string(title_id, (char *)(g->audio_menu + 0x10), 0x28);

        cnt = (int32_t)m171_rd32(g->audio_menu, 0u);
        for (i = 0; i < cnt; i++) {
            uint32_t iid = m171_rd32(g->audio_menu, 0x38u + (size_t)i * 0x3Cu);
            ops->load_string(iid, (char *)(g->audio_menu + 0x3Cu + (size_t)i * 0x3Cu),
                             0x28);
            cnt = (int32_t)m171_rd32(g->audio_menu, 0u);
        }

        if ((m173_call4(ops->call_regs, 0x455578u, 0, 0, 0, 0) & 0xFF) == 0) {
            (void)m173_call4(ops->call_regs, 0x4F8654u,
                             (int32_t)(uintptr_t)g->cd_dev,
                             (int32_t)(uintptr_t)g->cd_mode_out, 0, 0);
            *g->cd_was_playing = (*g->cd_mode_out == 0x20E) ? 1 : 0;
            if (*g->cd_was_playing != 0) {
                uint32_t pos = 0;
                (void)m173_call4(ops->call_regs, 0x4F96B4u,
                                 (int32_t)(uintptr_t)g->cd_obj_b8,
                                 (int32_t)(uintptr_t)&pos, 0, 0);
                pos &= 0xFFu;
                *g->cd_track_saved = (int32_t)pos;
                *g->cd_track_cur = (int32_t)pos;
                (void)m173_call4(ops->call_regs, 0x4F86C4u,
                                 (int32_t)(uintptr_t)g->cd_dev, 4, 0, 0);
            }
            (void)m173_call4(ops->call_regs, 0x4D0488u, *g->sound_mgr, 0, 0, 0);
        } else {
            *g->cd_was_playing = 1;
        }
        *g->menu_need_init = 0;
    }

    *g->menu_was_open = 1;
    if (*g->nav_latch != 0) {
        if (g->nav_flags[1] || g->nav_flags[2] || g->nav_flags[3]
            || g->nav_flags[4] || g->nav_flags[5] || g->nav_flags[6])
            return;
        *g->nav_latch = 0;
        return;
    }

    /* Up (nav_flags[1] = 0x7207DD). */
    if (g->nav_flags[1] != 0) {
        menu = *g->menu_current;
        item = menu + (size_t)m171_rd32(menu, 4u) * 0x3Cu;
        *g->nav_latch = 1;
        if (item[0x64] == 1u) {
            uint8_t *opt = (uint8_t *)(uintptr_t)m171_rd32(item, 0x68u);
            uint32_t fn = m171_rd32(opt, 0x19Cu);
            if (fn != 0u)
                ops->call_cb(fn, opt);
        }
        menu = *g->menu_current;
        if ((int32_t)m171_rd32(menu, 0u) > 0) {
            int32_t s = (int32_t)m171_rd32(menu, 4u) - 1;
            if (s < 0)
                s = (int32_t)m171_rd32(menu, 0u) - 1;
            m171_wr32(menu, 4u, (uint32_t)s);
        }
    }

    /* Down (nav_flags[2] = 0x7207DE or nav_flags[5] = 0x7207E1). */
    if (g->nav_flags[2] != 0 || g->nav_flags[5] != 0) {
        menu = *g->menu_current;
        item = menu + (size_t)m171_rd32(menu, 4u) * 0x3Cu;
        *g->nav_latch = 1;
        if (item[0x64] == 1u) {
            uint8_t *opt = (uint8_t *)(uintptr_t)m171_rd32(item, 0x68u);
            uint32_t fn = m171_rd32(opt, 0x19Cu);
            if (fn != 0u)
                ops->call_cb(fn, opt);
        }
        menu = *g->menu_current;
        if ((int32_t)m171_rd32(menu, 0u) > 0) {
            int32_t s = (int32_t)m171_rd32(menu, 4u) + 1;
            if (s >= (int32_t)m171_rd32(menu, 0u))
                s = 0;
            m171_wr32(menu, 4u, (uint32_t)s);
        }
    }

    if (*g->menu_current != NULL)
        sel_snap = (int32_t)m171_rd32(*g->menu_current, 4u);

    /* Left (nav_flags[3] = 0x7207DF). */
    if (g->nav_flags[3] != 0) {
        *g->nav_latch = 1;
        item = *g->menu_current + (size_t)sel_snap * 0x3Cu;
        if (item[0x64] == 1u) {
            uint8_t *opt = (uint8_t *)(uintptr_t)m171_rd32(item, 0x68u);
            if (opt != NULL) {
                int32_t osel = (int32_t)m171_rd32(opt, 4u);
                uint32_t fn;
                if (osel > 0)
                    m171_wr32(opt, 4u, (uint32_t)(osel - 1));
                fn = m171_rd32(opt, 0x198u);
                if (fn != 0u)
                    ops->call_cb(fn, opt);
            }
        } else if (item[0x64] == 2u) {
            uint8_t *sl = (uint8_t *)(uintptr_t)m171_rd32(item, 0x68u);
            if (sl != NULL) {
                int32_t v = (int32_t)m171_rd32(sl, 0x0Cu) - (int32_t)m171_rd32(sl, 8u);
                int32_t mn = (int32_t)m171_rd32(sl, 0u);
                uint32_t fn;
                if (v < mn)
                    v = mn;
                m171_wr32(sl, 0x0Cu, (uint32_t)v);
                fn = m171_rd32(sl, 0x10u);
                if (fn != 0u)
                    ops->call_cb(fn, sl);
            }
        }
    }

    /* Right (nav_flags[4] = 0x7207E0). */
    if (g->nav_flags[4] != 0) {
        *g->nav_latch = 1;
        item = *g->menu_current + (size_t)sel_snap * 0x3Cu;
        if (item[0x64] == 1u) {
            uint8_t *opt = (uint8_t *)(uintptr_t)m171_rd32(item, 0x68u);
            if (opt != NULL) {
                int32_t ocnt = (int32_t)m171_rd32(opt, 0u);
                int32_t osel = (int32_t)m171_rd32(opt, 4u);
                uint32_t fn;
                if (osel < ocnt - 1)
                    m171_wr32(opt, 4u, (uint32_t)(osel + 1));
                fn = m171_rd32(opt, 0x198u);
                if (fn != 0u)
                    ops->call_cb(fn, opt);
            }
        } else if (item[0x64] == 2u) {
            uint8_t *sl = (uint8_t *)(uintptr_t)m171_rd32(item, 0x68u);
            if (sl != NULL) {
                int32_t v = (int32_t)m171_rd32(sl, 0x0Cu) + (int32_t)m171_rd32(sl, 8u);
                int32_t mx = (int32_t)m171_rd32(sl, 4u);
                uint32_t fn;
                if (v > mx)
                    v = mx;
                m171_wr32(sl, 0x0Cu, (uint32_t)v);
                fn = m171_rd32(sl, 0x10u);
                if (fn != 0u)
                    ops->call_cb(fn, sl);
            }
        }
    }

    /* Confirm (nav_flags[6] = 0x7207E2). */
    if (g->nav_flags[6] != 0) {
        uint32_t fn, sub;
        *g->nav_latch = 1;
        item = *g->menu_current + (size_t)sel_snap * 0x3Cu;
        fn = m171_rd32(item, 0x70u);
        sub = m171_rd32(item, 0x6Cu);
        if (sub != 0u)
            *g->menu_current = (uint8_t *)(uintptr_t)sub;
        if (fn != 0u)
            ops->call_cb(fn, item);
    }
}

/* Shared local sprite packet builders (0x4D48D8..0x4D4D14) for particles_draw
 * (0x4320C0) and future World-FX drawers. */
static void ow_sprite_pkt_init_kind5(uint8_t pkt[0x74])
{
    memset(pkt, 0, 0x74u);
    pkt[0x00] = 0x04u;
    pkt[0x01] = 0x01u;
    pkt[0x02] = 0x1Du;
    pkt[0x03] = 0x0Bu;
    m172_wr16(pkt, 0x36u, 0x1784u);
    pkt[0x3A] = 0x3Fu;
    pkt[0x3F] = 0x2Eu; /* 0x4D48D8 case 5 (0x2C) | 0x4D4B30(1) (0x02) */
}

static void ow_sprite_pkt_set_alpha(uint8_t pkt[0x74], int32_t alpha)
{
    uint32_t flag = (alpha >= 100) ? 1u : 0u;
    uint32_t val = (uint32_t)((alpha >= 100) ? (alpha - 100) : alpha);
    uint16_t w;
    pkt[0x38] = (uint8_t)((pkt[0x38] & 0xBFu) | ((flag & 1u) << 6));
    w = m172_rd16(pkt, 0x38u);
    w = (uint16_t)((w & 0xE07Fu) | ((val & 0x3Fu) << 7));
    m172_wr16(pkt, 0x38u, w);
}

static void ow_sprite_pkt_set_rgb0(uint8_t pkt[0x74], uint8_t r, uint8_t g, uint8_t b)
{
    pkt[0x3C] = r;
    pkt[0x3D] = g;
    pkt[0x3E] = b;
}

static void ow_sprite_pkt_set_uv(uint8_t pkt[0x74], int idx, uint16_t u, uint16_t v)
{
    size_t off = 0x40u + (size_t)idx * 4u;
    m172_wr16(pkt, off, u);
    m172_wr16(pkt, off + 2u, v);
}

static void ow_sprite_pkt_set_uv_rect(uint8_t pkt[0x74],
                                      uint16_t u, uint16_t v,
                                      uint16_t du, uint16_t dv)
{
    ow_sprite_pkt_set_uv(pkt, 0, u, v);
    ow_sprite_pkt_set_uv(pkt, 1, (uint16_t)(u + du), v);
    ow_sprite_pkt_set_uv(pkt, 2, (uint16_t)(u + du), (uint16_t)(v + dv));
    ow_sprite_pkt_set_uv(pkt, 3, u, (uint16_t)(v + dv));
}

static void ow_sprite_pkt_set_tex(uint8_t pkt[0x74], uint16_t tex_id)
{
    m172_wr16(pkt, 0x50u, tex_id);
}

static void ow_sprite_pkt_set_vec(uint8_t pkt[0x74], int idx,
                                  int32_t x, int32_t y, int32_t z)
{
    size_t off = 4u + (size_t)idx * 12u;
    m171_wr32(pkt, off, (uint32_t)x);
    m171_wr32(pkt, off + 4u, (uint32_t)y);
    m171_wr32(pkt, off + 8u, (uint32_t)z);
}

static void ow_sprite_pkt_set_mode(uint8_t pkt[0x74], uint8_t mode)
{
    if (mode == 0u) {
        pkt[0x36] &= 0xF8u;
        pkt[0x38] &= 0xFEu;
    } else if (mode == 2u) {
        pkt[0x36] = (uint8_t)((pkt[0x36] & 0xF8u) | 1u);
        pkt[0x38] |= 1u;
    } else {
        pkt[0x36] = (uint8_t)((pkt[0x36] & 0xF8u) | 1u);
        pkt[0x38] &= 0xFEu;
    }
}

static int32_t m173_sar3(int32_t v)
{
    return (v < 0) ? (int32_t)(~((uint32_t)(~v) >> 3)) : (int32_t)((uint32_t)v >> 3);
}

/* particles_draw (0x4320C0). */
void ow_particles_draw(int32_t render_ctx, const uint8_t *slots,
                       const ow_sound_ops *ops)
{
    uint8_t pkt[0x74];
    int i;

    ow_sprite_pkt_init_kind5(pkt);
    for (i = 0; i < 100; i++) {
        const uint8_t *p = slots + (size_t)i * 0x30u;
        const uint8_t *desc, *f;
        int32_t px, py, pz, v0x, v0y, v0z;
        int32_t sz;
        int is_beam;

        if (p[0] == 0)
            continue;
        desc = (const uint8_t *)(uintptr_t)m171_rd32(p, 0x0Cu);
        px = (int32_t)m171_rd32(p, 0x10u);
        py = (int32_t)m171_rd32(p, 0x14u);
        pz = (int32_t)m171_rd32(p, 0x18u);

        if (p[1] != 0) {
            /* Original quirk at 0x43232E..0x432353: adds p->x ([p+0x10]) to
             * all three parent coordinates. Preserve for exact parity. */
            const uint8_t *parent = (const uint8_t *)(uintptr_t)m171_rd32(p, 0x28u);
            v0x = (int32_t)m171_rd32(parent, 0u) + px;
            v0y = (int32_t)m171_rd32(parent, 4u) + px;
            v0z = (int32_t)m171_rd32(parent, 8u) + px;
        } else {
            v0x = px;
            v0y = py;
            v0z = pz;
        }

        ow_sprite_pkt_set_alpha(pkt, (int32_t)m171_rd32(desc, 8u));
        if (desc[0x12] != 0)
            ow_sprite_pkt_set_rgb0(pkt, desc[0x0F], desc[0x10], desc[0x11]);
        else
            ow_sprite_pkt_set_rgb0(pkt, 0xFFu, 0xFFu, 0xFFu);

        f = (const uint8_t *)(uintptr_t)m171_rd32(desc, 0u)
            + (ptrdiff_t)((int32_t)(int8_t)p[0x0A] * 8);
        is_beam = ((int8_t)desc[0x0C] == 1);
        if (!is_beam) {
            ow_sprite_pkt_set_uv_rect(pkt, f[0], f[1], f[2], f[3]);
        } else {
            uint16_t u0 = f[0], v0 = f[1];
            uint16_t u1 = (uint16_t)(f[0] + f[2]);
            uint16_t v1 = (uint16_t)(f[1] + f[3]);
            ow_sprite_pkt_set_uv(pkt, 2, u0, v0);
            ow_sprite_pkt_set_uv(pkt, 3, u1, v0);
            ow_sprite_pkt_set_uv(pkt, 0, u1, v1);
            ow_sprite_pkt_set_uv(pkt, 1, u0, v1);
        }
        ow_sprite_pkt_set_tex(pkt, m172_rd16(f, 4u));
        ow_sprite_pkt_set_vec(pkt, 0, v0x, v0y, v0z);

        sz = (int32_t)(uint16_t)m172_rd16(p, 4u);
        if (is_beam) {
            int32_t hscale = (int32_t)(int16_t)m172_rd16(desc, 0x14u);
            int32_t beam_h = m173_sar3(hscale * sz);
            ow_sprite_pkt_set_mode(pkt, 2u);
            ow_sprite_pkt_set_vec(pkt, 1, px, py, pz + beam_h);
            ow_sprite_pkt_set_vec(pkt, 2, sz, 0, 0);
        } else {
            ow_sprite_pkt_set_mode(pkt, 0u);
            ow_sprite_pkt_set_vec(pkt, 1, sz, sz, 0);
        }

        (void)snd_call(ops, 0x4D4E18u, render_ctx, (int32_t)(uintptr_t)pkt, 0);
    }
}

/* ---- Batch 174: World-FX dispatch/drawers & 3D health bars / beacon reticle ---- */
static void ow_sprite_pkt_init_kind5_raw(uint8_t pkt[0x74])
{
    memset(pkt, 0, 0x74u);
    pkt[0x00] = 0x04u;
    pkt[0x01] = 0x01u;
    pkt[0x02] = 0x1Du;
    pkt[0x03] = 0x0Bu;
    m172_wr16(pkt, 0x36u, 0x1784u);
    pkt[0x3A] = 0x3Fu;
    pkt[0x3F] = 0x2Cu;
}

static void ow_sprite_pkt_init_kind3(uint8_t pkt[0x74])
{
    memset(pkt, 0, 0x74u);
    pkt[0x00] = 0x00u;
    pkt[0x01] = 0x01u;
    pkt[0x02] = 0x18u;
    pkt[0x03] = 0x06u;
    m172_wr16(pkt, 0x36u, 0x0144u);
    pkt[0x3A] = 0x3Fu;
    pkt[0x3F] = 0x28u;
}

static void ow_sprite_pkt_set_flag2(uint8_t pkt[0x74], int on)
{
    if (on)
        pkt[0x3F] |= 0x02u;
    else
        pkt[0x3F] &= 0xFDu;
}

static int32_t m174_call4(const ow_sound_ops *ops, uint32_t va,
                          int32_t eax, int32_t edx, int32_t ebx, int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return ops->call_regs(va, &a);
}

/* fx_draw_dispatch (0x4A9F34). */
int32_t ow_fx_draw_dispatch(int32_t ctx, int32_t unused_edx,
                            const ow_fx_dispatch_globals *g,
                            const ow_sound_ops *ops)
{
    size_t off;

    (void)m174_call4(ops, 0x448C10u, ctx, unused_edx,
                     (int32_t)(uintptr_t)g->beams_pool, 0x28);
    (void)m174_call4(ops, 0x41D750u, ctx, unused_edx,
                     (int32_t)(uintptr_t)g->flares_pool, 0x0F);
    (void)m174_call4(ops, 0x490160u, (int32_t)(uintptr_t)g->streams_pool,
                     8, (int32_t)(uintptr_t)g->ribbons_pool, 0x18);
    (void)m174_call4(ops, 0x417028u, ctx, unused_edx,
                     (int32_t)(uintptr_t)g->ribbons_pool, 0x18);
    (void)m174_call4(ops, 0x438324u, ctx, unused_edx,
                     (int32_t)(uintptr_t)g->bolts_pool, 3);
    for (off = 0u; off < 0x17E8u; off += 0x44u) {
        if (g->debris_pool[off + 0x41u] == 2u) {
            (void)m174_call4(ops, 0x437C10u,
                             (int32_t)(uintptr_t)(g->debris_pool + off),
                             0, 0, 0);
        }
    }
    (void)m174_call4(ops, 0x4879E4u, ctx, 0, 0, 0);
    return 1;
}

/* fx_beams_draw (0x448C10). */
void ow_fx_beams_draw(int32_t ctx, int32_t unused_edx, uint8_t *pool,
                      int32_t count, const uint8_t *beam_tbl,
                      const ow_sound_ops *ops)
{
    uint8_t pkt3[0x74], pkt5[0x74];
    int32_t i;

    (void)unused_edx;
    ow_sprite_pkt_init_kind3(pkt3);
    ow_sprite_pkt_set_mode(pkt3, 2u);
    ow_sprite_pkt_set_alpha(pkt3, 0);

    ow_sprite_pkt_init_kind5_raw(pkt5);
    ow_sprite_pkt_set_mode(pkt5, 2u);
    ow_sprite_pkt_set_alpha(pkt5, 0);

    for (i = 0; i < count; i++) {
        uint8_t *rec = pool + (size_t)i * 0x2Cu;
        int32_t tid;
        uint8_t *pkt;
        const uint8_t *p0, *p1;

        if (rec[0] == 0u)
            continue;
        tid = (int32_t)(int8_t)rec[0x28];
        pkt = (tid < 0) ? pkt3 : pkt5;

        p0 = (const uint8_t *)(uintptr_t)m171_rd32(rec, 4u);
        p1 = (const uint8_t *)(uintptr_t)m171_rd32(rec, 8u);
        ow_sprite_pkt_set_vec(pkt, 0, (int32_t)m171_rd32(p0, 0u),
                              (int32_t)m171_rd32(p0, 4u),
                              (int32_t)m171_rd32(p0, 8u));
        ow_sprite_pkt_set_vec(pkt, 1, (int32_t)m171_rd32(p1, 0u),
                              (int32_t)m171_rd32(p1, 4u),
                              (int32_t)m171_rd32(p1, 8u));
        ow_sprite_pkt_set_vec(pkt, 2, (int32_t)(int8_t)rec[0x2A], 0, 0);

        if (tid >= 0) {
            const uint8_t *base = (const uint8_t *)(uintptr_t)m171_rd32(
                beam_tbl, (size_t)tid * 8u);
            const uint8_t *f = base + (ptrdiff_t)((int32_t)(int8_t)rec[0x29] * 8);
            int8_t nf = (int8_t)beam_tbl[(size_t)tid * 8u + 4u];
            uint8_t nxt = (uint8_t)(rec[0x29] + 1u);
            uint16_t u0 = f[0], v0 = f[1];
            uint16_t u1 = (uint16_t)(f[0] + f[2]);
            uint16_t v1 = (uint16_t)(f[1] + f[3]);

            rec[0x29] = ((int8_t)nxt >= nf) ? 0u : nxt;
            ow_sprite_pkt_set_tex(pkt, m172_rd16(f, 4u));
            ow_sprite_pkt_set_uv(pkt, 1, u0, v0);
            ow_sprite_pkt_set_uv(pkt, 2, u1, v0);
            ow_sprite_pkt_set_uv(pkt, 3, u1, v1);
            ow_sprite_pkt_set_uv(pkt, 0, u0, v1);
        } else {
            ow_sprite_pkt_set_rgb0(pkt, rec[0x0C], rec[0x0D], rec[0x0E]);
        }
        (void)snd_call(ops, 0x4D4E18u, ctx, (int32_t)(uintptr_t)pkt, 0);
    }
}

/* fx_flares_draw (0x41D750). */
void ow_fx_flares_draw(int32_t ctx, int32_t unused_edx, uint8_t *pool,
                       int32_t count, const uint8_t *flare_tbl,
                       const ow_sound_ops *ops)
{
    uint8_t pkt3[0x74], pkt5[0x74];
    int32_t i;

    (void)unused_edx;
    ow_sprite_pkt_init_kind3(pkt3);
    ow_sprite_pkt_set_mode(pkt3, 0u);
    ow_sprite_pkt_set_alpha(pkt3, 0);

    ow_sprite_pkt_init_kind5_raw(pkt5);
    ow_sprite_pkt_set_mode(pkt5, 0u);
    ow_sprite_pkt_set_alpha(pkt5, 0);

    for (i = 0; i < count; i++) {
        uint8_t *rec = pool + (size_t)i * 0x30u;
        int32_t tid, g;
        int16_t sx, sy;
        uint8_t *pkt;
        const uint8_t *p0;

        if (rec[0] == 0u)
            continue;
        tid = (int32_t)(int8_t)rec[0x28];
        pkt = (tid < 0) ? pkt3 : pkt5;

        p0 = (const uint8_t *)(uintptr_t)m171_rd32(rec, 8u);
        sx = (int16_t)m172_rd16(rec, 0x2Au);
        sy = (int16_t)m172_rd16(rec, 0x2Cu);
        ow_sprite_pkt_set_vec(pkt, 0, (int32_t)m171_rd32(p0, 0u),
                              (int32_t)m171_rd32(p0, 4u),
                              (int32_t)m171_rd32(p0, 8u));
        ow_sprite_pkt_set_vec(pkt, 1, (int32_t)sx, (int32_t)sy, 0);
        ow_sprite_pkt_set_flag2(pkt, 1);

        g = (int32_t)(int8_t)rec[0x2E];
        if (g > 0) {
            int16_t nx = (int16_t)m173_sar3((g + 8) * (int32_t)sx);
            int16_t ny = (int16_t)m173_sar3((g + 8) * (int32_t)sy);
            m172_wr16(rec, 0x2Au, (uint16_t)nx);
            m172_wr16(rec, 0x2Cu, (uint16_t)ny);
        }

        if (tid >= 0) {
            const uint8_t *base = (const uint8_t *)(uintptr_t)m171_rd32(
                flare_tbl, (size_t)tid * 8u);
            const uint8_t *f = base + (ptrdiff_t)((int32_t)(int8_t)rec[0x29] * 8);
            int32_t nf = (int32_t)(int8_t)flare_tbl[(size_t)tid * 8u + 4u];

            if (rec[0x2F] != 0u) {
                if (nf > 1)
                    rec[0x29] = (uint8_t)(snd_call(ops, 0x4C65D9u, 0, 0, 0) % nf);
                else
                    rec[0x29] = 0u;
            } else {
                uint8_t nxt = (uint8_t)(rec[0x29] + 1u);
                rec[0x29] = ((int32_t)(int8_t)nxt >= nf) ? 0u : nxt;
            }

            ow_sprite_pkt_set_tex(pkt, m172_rd16(f, 4u));
            ow_sprite_pkt_set_uv_rect(pkt, f[0], f[1], f[2], f[3]);
        } else {
            ow_sprite_pkt_set_rgb0(pkt, rec[0x0C], rec[0x0D], rec[0x0E]);
        }
        (void)snd_call(ops, 0x4D4E18u, ctx, (int32_t)(uintptr_t)pkt, 0);
    }
}

/* fx_stream_spawn (0x490160). */
void ow_fx_stream_spawn(uint8_t *pool, int32_t count,
                        const ow_sound_ops *ops)
{
    int32_t i;

    for (i = 0; i < count; i++) {
        uint8_t *rec = pool + (size_t)i * 0x18u;
        int32_t n, j;

        if (rec[0] == 0u)
            continue;
        n = (int32_t)m171_rd32(rec, 0x0Cu);
        for (j = 0; j < n; j++) {
            int32_t w1, w2, denom, pos[3];
            const uint8_t *pA, *pB;
            uint8_t *slot;
            int a;

            if (rec[1] != 0u) {
                w1 = snd_call(ops, 0x4C65D9u, 0, 0, 0) & 0x1F;
                w2 = 32 - w1;
                denom = 32;
            } else {
                denom = (int32_t)(int16_t)m172_rd16(rec, 0x0Cu);
                w1 = (int32_t)(int16_t)j;
                w2 = (int32_t)(int16_t)(denom - j);
            }
            pA = (const uint8_t *)(uintptr_t)m171_rd32(rec, 4u);
            pB = (const uint8_t *)(uintptr_t)m171_rd32(rec, 8u);
            for (a = 0; a < 3; a++) {
                int32_t va = (int32_t)m171_rd32(pA, (size_t)a * 4u);
                int32_t vb = (int32_t)m171_rd32(pB, (size_t)a * 4u);
                pos[a] = (va * w1 + vb * w2) / denom;
            }
            slot = (uint8_t *)(uintptr_t)(uint32_t)snd_call(
                ops, 0x431EC8u, (int32_t)(uintptr_t)pos, 0x20,
                (int32_t)(int8_t)rec[0x10]);
            if (slot != NULL) {
                m171_wr32(slot, 0x1Cu, 0u);
                m171_wr32(slot, 0x20u, 0u);
                m171_wr32(slot, 0x24u, (uint32_t)(int32_t)(int8_t)rec[0x14]);
            }
        }
    }
}

/* fx_ribbons_draw (0x417028). */
void ow_fx_ribbons_draw(int32_t ctx, int32_t unused_edx, uint8_t *pool,
                        int32_t count, const uint8_t *ribbon_tbl,
                        const ow_sound_ops *ops)
{
    uint8_t pkt[0x74];
    int32_t i;

    (void)unused_edx;
    ow_sprite_pkt_init_kind5_raw(pkt);
    ow_sprite_pkt_set_mode(pkt, 2u);
    ow_sprite_pkt_set_alpha(pkt, 0);

    for (i = 0; i < count; i++) {
        const uint8_t *rec = pool + (size_t)i * 0x7Cu;
        int32_t nseg, cur, k;

        if (rec[0] == 0u)
            continue;
        nseg = (int32_t)(int8_t)rec[1];
        cur = (int32_t)(int8_t)rec[3];
        for (k = 0; k < nseg; k++) {
            int32_t prev = (cur - 1 < 0) ? 8 : (cur - 1);
            size_t o_cur = 4u + (size_t)cur * 12u;
            size_t o_prev = 4u + (size_t)prev * 12u;
            int32_t tid = (int32_t)(int8_t)rec[0x77];
            const uint8_t *base = (const uint8_t *)(uintptr_t)m171_rd32(
                ribbon_tbl, (size_t)tid * 8u);
            int32_t nf = (int32_t)(int8_t)ribbon_tbl[(size_t)tid * 8u + 4u];
            int32_t r0 = (int32_t)(int8_t)rec[0];
            const uint8_t *f;
            uint16_t u0, v0, u1, v1;

            ow_sprite_pkt_set_vec(pkt, 0,
                                  (int32_t)m171_rd32(rec, o_cur),
                                  (int32_t)m171_rd32(rec, o_cur + 4u),
                                  (int32_t)m171_rd32(rec, o_cur + 8u));
            ow_sprite_pkt_set_vec(pkt, 1,
                                  (int32_t)m171_rd32(rec, o_prev),
                                  (int32_t)m171_rd32(rec, o_prev + 4u),
                                  (int32_t)m171_rd32(rec, o_prev + 8u));
            ow_sprite_pkt_set_vec(pkt, 2, (int32_t)(int8_t)rec[0x76], 0, 0);

            f = base + (size_t)k * 8u + ((r0 > 1) ? (size_t)(r0 - 2) * 8u : 0u);
            if (k >= nf)
                f = base;
            u0 = f[0]; v0 = f[1];
            u1 = (uint16_t)(f[0] + f[2]);
            v1 = (uint16_t)(f[1] + f[3]);

            ow_sprite_pkt_set_rgb0(pkt, 0xAAu, 0xAAu, 0xAAu);
            ow_sprite_pkt_set_tex(pkt, m172_rd16(f, 4u));
            ow_sprite_pkt_set_uv(pkt, 1, u0, v0);
            ow_sprite_pkt_set_uv(pkt, 2, u1, v0);
            ow_sprite_pkt_set_uv(pkt, 3, u1, v1);
            ow_sprite_pkt_set_uv(pkt, 0, u0, v1);
            ow_sprite_pkt_set_flag2(pkt, 1);

            (void)snd_call(ops, 0x4D4E18u, ctx, (int32_t)(uintptr_t)pkt, 0);
            cur = prev;
        }
    }
}

/* fx_lightning_draw (0x438324). */
void ow_fx_lightning_draw(int32_t ctx, int32_t unused_edx, uint8_t *pool,
                          int32_t count, const uint8_t *bolt_tbl,
                          const ow_sound_ops *ops)
{
    uint8_t pkt[0x74];
    int32_t i;

    (void)unused_edx;
    ow_sprite_pkt_init_kind5_raw(pkt);
    ow_sprite_pkt_set_mode(pkt, 2u);
    ow_sprite_pkt_set_alpha(pkt, 0);

    for (i = 0; i < count; i++) {
        const uint8_t *rec = pool + (size_t)i * 0xECu;
        int s;

        if (rec[0] == 0u)
            continue;
        for (s = 0; s < 16; s++) {
            size_t o0 = 4u + (size_t)(s + 1) * 12u;
            size_t o1 = 4u + (size_t)s * 12u;
            int32_t tid = (int32_t)(int8_t)rec[0xD8];
            const uint8_t *base = (const uint8_t *)(uintptr_t)m171_rd32(
                bolt_tbl, (size_t)tid * 8u);
            int32_t nf = (int32_t)(int8_t)bolt_tbl[(size_t)tid * 8u + 4u];
            const uint8_t *f = base;

            ow_sprite_pkt_set_vec(pkt, 0,
                                  (int32_t)m171_rd32(rec, o0),
                                  (int32_t)m171_rd32(rec, o0 + 4u),
                                  (int32_t)m171_rd32(rec, o0 + 8u));
            ow_sprite_pkt_set_vec(pkt, 1,
                                  (int32_t)m171_rd32(rec, o1),
                                  (int32_t)m171_rd32(rec, o1 + 4u),
                                  (int32_t)m171_rd32(rec, o1 + 8u));
            ow_sprite_pkt_set_vec(pkt, 2,
                                  (int32_t)(int16_t)m172_rd16(rec, 0xD6u),
                                  0, 0);
            if (nf > 1)
                f = base + (size_t)(snd_call(ops, 0x4C65D9u, 0, 0, 0) % nf) * 8u;

            ow_sprite_pkt_set_rgb0(pkt, 0xAAu, 0xAAu, 0xAAu);
            ow_sprite_pkt_set_tex(pkt, m172_rd16(f, 4u));
            ow_sprite_pkt_set_uv_rect(pkt, f[0], f[1], f[2], f[3]);
            (void)snd_call(ops, 0x4D4E18u, ctx, (int32_t)(uintptr_t)pkt, 0);
        }
    }
}

/* fx_trigger_lightning_draw (0x4879E4). */
void ow_fx_trigger_lightning_draw(int32_t ctx, const int32_t *flag0,
                                  const int32_t *flag1, uint8_t *pool,
                                  const ow_sound_ops *ops)
{
    if (*flag0 != 0 || *flag1 != 0) {
        (void)m174_call4(ops, 0x438324u, ctx, 0,
                         (int32_t)(uintptr_t)pool, 4);
    }
}

/* fx_debris_sync (0x437C10). */
void ow_fx_debris_sync(uint8_t *rec, const ow_sound_ops *ops)
{
    const uint8_t *sub;
    uint8_t *obj;

    if (rec[0x40] == 0u)
        return;
    sub = (const uint8_t *)(uintptr_t)m171_rd32(rec, 0x20u);
    if (sub[0] == 0u)
        return;
    obj = (uint8_t *)(uintptr_t)m171_rd32(sub, 4u);
    m171_wr32(obj, 0xECu, m171_rd32(rec, 0u));
    m171_wr32(obj, 0xF0u, m171_rd32(rec, 4u));
    m171_wr32(obj, 0xF4u, m171_rd32(rec, 8u));
    if (sub[1] == 0u) {
        m172_wr16(obj, 0xE4u,
                  (uint16_t)(m172_rd16(obj, 0xE4u) + m172_rd16(sub, 8u)));
        m172_wr16(obj, 0xE6u,
                  (uint16_t)(m172_rd16(obj, 0xE6u) + m172_rd16(sub, 0x0Cu)));
        m172_wr16(obj, 0xE8u,
                  (uint16_t)(m172_rd16(obj, 0xE8u) + m172_rd16(sub, 0x10u)));
        (void)snd_call(ops, 0x4C5DB0u,
                       (int32_t)(uintptr_t)(obj + 0xE4u),
                       (int32_t)(uintptr_t)(obj + 0xB4u), 0);
    }
}

static void m174_draw_bar_quad(uint8_t pkt[0x18], uint8_t r, uint8_t g,
                               uint8_t b, int32_t xl, int32_t xr, int32_t py,
                               int32_t cx, int32_t cy, int32_t hw, int32_t hh,
                               const ow_sound_ops *ops)
{
    int32_t left = cx - hw;
    int32_t right = cx + hw;
    int32_t top = cy - hh;
    int32_t bot = cy + hh;
    int32_t yt = py - 4;
    int32_t x0, x1, y0, y1;

    if (left >= xr || right <= xl)
        return;
    if (!((double)yt < (double)cy + (double)hh * 0.8))
        return;
    if (top >= py)
        return;

    pkt[4] = r;
    pkt[5] = g;
    pkt[6] = b;
    x0 = (left + 1 > xl) ? (left + 1) : xl;
    y0 = (top + 1 > yt) ? (top + 1) : yt;
    x1 = (right - 1 < xr) ? (right - 1) : xr;
    y1 = (bot + 1 < py) ? (bot + 1) : py;
    m172_wr16(pkt, 0x08u, (uint16_t)(int16_t)x0);
    m172_wr16(pkt, 0x0Au, (uint16_t)(int16_t)y0);
    m172_wr16(pkt, 0x0Cu, (uint16_t)(int16_t)x1);
    m172_wr16(pkt, 0x0Eu, (uint16_t)(int16_t)y0);
    m172_wr16(pkt, 0x10u, (uint16_t)(int16_t)x0);
    m172_wr16(pkt, 0x12u, (uint16_t)(int16_t)y1);
    m172_wr16(pkt, 0x14u, (uint16_t)(int16_t)x1);
    m172_wr16(pkt, 0x16u, (uint16_t)(int16_t)y1);
    (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)pkt, 0, 0);
}

/* health_bars_draw (0x438D54). */
void ow_health_bars_draw(int32_t view_idx, const ow_health_bars_globals *g,
                         const ow_sound_ops *ops)
{
    int16_t sx = (int16_t)snd_call(ops, 0x4E0610u, 0, 0, 0);
    int16_t sy = (int16_t)snd_call(ops, 0x4E0630u, 0, 0, 0);
    int32_t vw = 0, vh = 0, cx = 0, cy = 0, hw, hh;
    const int32_t *voff;
    int32_t vbasis;
    uint8_t pkt[0x18];
    size_t off;

    (void)snd_call(ops, 0x4392F8u, view_idx, 0, 0);
    if (*g->enabled == 0u)
        return;

    memset(pkt, 0, sizeof pkt);
    pkt[7] = 0x28u;
    (void)snd_call(ops, 0x4E06D4u, (int32_t)(uintptr_t)&vw,
                   (int32_t)(uintptr_t)&vh, 0);
    (void)snd_call(ops, 0x4E1C8Cu, view_idx, (int32_t)(uintptr_t)&cx,
                   (int32_t)(uintptr_t)&cy);
    voff = (const int32_t *)(uintptr_t)(uint32_t)snd_call(
        ops, 0x4E1D00u, view_idx, 0, 0);
    vbasis = snd_call(ops, 0x4E1D20u, view_idx, 0, 0);
    hw = vw / 2;
    hh = vh / 2;

    for (off = 0u; off < 0x120u; off += 0x24u) {
        const uint8_t *s = g->slots + off;
        int32_t rel[3], cam[3], px, py, total_w, cur_w, x0, xmid, x1;

        if ((int32_t)m171_rd32(s, 0x14u) < 1)
            continue;
        rel[0] = (int32_t)m171_rd32(s, 0u) + voff[0];
        rel[1] = (int32_t)m171_rd32(s, 4u) + voff[1];
        rel[2] = (int32_t)m171_rd32(s, 8u) + voff[2];
        (void)snd_call(ops, 0x4C6610u, vbasis, (int32_t)(uintptr_t)rel,
                       (int32_t)(uintptr_t)cam);
        if (cam[2] < 1 || cam[2] > 0x6400)
            continue;

        px = ((int32_t)sx * cam[0]) / cam[2] + cx;
        py = ((int32_t)sy * cam[1]) / cam[2] + cy
             - ((int32_t)sy * (int32_t)m171_rd32(s, 0x20u)) / cam[2];
        total_w = (int32_t)m171_rd32(s, 0x0Cu);
        cur_w = (int32_t)m171_rd32(s, 0x10u);
        x0 = px - total_w / 2;
        xmid = x0 + cur_w;
        x1 = xmid + (total_w - cur_w);

        if (cur_w > 0)
            m174_draw_bar_quad(pkt, 0u, 0xC8u, 0u, x0, xmid, py,
                               cx, cy, hw, hh, ops);
        if (total_w > cur_w)
            m174_draw_bar_quad(pkt, 0xC8u, 0u, 0u, xmid, x1, py,
                               cx, cy, hw, hh, ops);
    }
}

/* clip_point_to_rect (0x4391C4, ret 0xC). */
int32_t ow_clip_point_to_rect(int32_t *pt, int32_t xmin, int32_t ymin,
                              int32_t xmax, int32_t ymax, int32_t cx,
                              int32_t cy)
{
    int32_t dx, dy;

    if (pt[0] >= xmin && pt[0] <= xmax && pt[1] >= ymin && pt[1] <= ymax)
        return 0;

    dx = pt[0] - cx;
    dy = pt[1] - cy;
    if (pt[1] < ymin) {
        pt[0] = (int32_t)((double)(ymin - cy) * ((double)dx / (double)dy)
                          + (double)cx);
        pt[1] = ymin;
    } else if (pt[1] > ymax) {
        pt[0] = (int32_t)((double)(ymax - cy) * ((double)dx / (double)dy)
                          + (double)cx);
        pt[1] = ymax;
    }
    if (pt[0] < xmin) {
        pt[1] = (int32_t)((double)(xmin - cx) * ((double)dy / (double)dx)
                          + (double)cy);
        pt[0] = xmin;
    } else if (pt[0] > xmax) {
        pt[1] = (int32_t)((double)(xmax - cx) * ((double)dy / (double)dx)
                          + (double)cy);
        pt[0] = xmax;
    }
    return 1;
}

static void m174_draw_line_seg(uint8_t pkt[0x10], int32_t x0, int32_t y0,
                               int32_t x1, int32_t y1,
                               const ow_sound_ops *ops)
{
    m172_wr16(pkt, 0x08u, (uint16_t)(int16_t)x0);
    m172_wr16(pkt, 0x0Au, (uint16_t)(int16_t)y0);
    m172_wr16(pkt, 0x0Cu, (uint16_t)(int16_t)x1);
    m172_wr16(pkt, 0x0Eu, (uint16_t)(int16_t)y1);
    (void)snd_call(ops, 0x4AD9E0u, (int32_t)(uintptr_t)pkt, 0, 0);
}

/* beacon_reticle_draw (0x4392F8). */
void ow_beacon_reticle_draw(int32_t view_idx,
                            const ow_beacon_reticle_globals *g,
                            const ow_sound_ops *ops)
{
    int16_t sx = (int16_t)snd_call(ops, 0x4E0610u, 0, 0, 0);
    int16_t sy = (int16_t)snd_call(ops, 0x4E0630u, 0, 0, 0);
    const int16_t *vw;
    int32_t cx = 0, cy = 0, rel[3], cam[3], pt[2];
    const int32_t *voff;
    int32_t vbasis, clipped;
    ow_cb_args a;
    uint8_t pkt[0x10];

    if (*g->active == 0)
        return;

    memset(pkt, 0, sizeof pkt);
    pkt[7] = 0x40u;
    vw = (const int16_t *)(uintptr_t)(uint32_t)snd_call(ops, 0x4E0704u, 0, 0, 0);
    (void)snd_call(ops, 0x4E1C8Cu, view_idx, (int32_t)(uintptr_t)&cx,
                   (int32_t)(uintptr_t)&cy);
    voff = (const int32_t *)(uintptr_t)(uint32_t)snd_call(
        ops, 0x4E1D00u, view_idx, 0, 0);
    vbasis = snd_call(ops, 0x4E1D20u, view_idx, 0, 0);

    rel[0] = g->pos[0] + voff[0];
    rel[1] = g->pos[1] + voff[1];
    rel[2] = g->pos[2] + voff[2];
    (void)snd_call(ops, 0x4C6610u, vbasis, (int32_t)(uintptr_t)rel,
                   (int32_t)(uintptr_t)cam);
    if (cam[2] < 1)
        return;

    pt[0] = ((int32_t)sx * cam[0]) / cam[2] + cx;
    pt[1] = ((int32_t)sy * cam[1]) / cam[2] + cy;

    (void)m174_call4(ops, 0x4ADA44u,
                     (int32_t)vw[0], (int32_t)vw[1],
                     (int32_t)(int16_t)(vw[0] + vw[2] - 1),
                     (int32_t)(int16_t)(vw[1] + vw[3] - 1));

    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)pt;
    a.edx = (int32_t)vw[0] + 2;
    a.ebx = (int32_t)vw[1] + 2;
    a.ecx = (int32_t)vw[0] + (int32_t)vw[2] - 3;
    a.stack[0] = (int32_t)vw[1] + (int32_t)vw[3] - 3;
    a.stack[1] = cx;
    a.stack[2] = cy;
    clipped = ops->call_regs(0x4391C4u, &a) & 0xFF;

    if (clipped == 0) {
        pkt[4] = 0xC8u;
        pkt[5] = 0xC8u;
        pkt[6] = 0u;
    } else {
        pkt[4] = 0xDCu;
        pkt[5] = 0xDCu;
        pkt[6] = 0xDCu;
    }

    m174_draw_line_seg(pkt, pt[0] - 1, pt[1] - 3, pt[0] - 3, pt[1] - 1, ops);
    m174_draw_line_seg(pkt, pt[0] + 3, pt[1] - 1, pt[0] + 1, pt[1] - 3, ops);
    m174_draw_line_seg(pkt, pt[0] - 1, pt[1] + 3, pt[0] - 3, pt[1] + 1, ops);
    m174_draw_line_seg(pkt, pt[0] + 3, pt[1] + 1, pt[0] + 1, pt[1] + 3, ops);
}

/* clip_rect_set (0x4ADA44). */
void ow_clip_rect_set(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                      const ow_clip_rect_globals *g)
{
    int16_t w = (int16_t)((x1 - x0) + 1);
    int16_t h = (int16_t)((y1 - y0) + 1);

    *g->x0 = (int16_t)x0;
    *g->x1 = (int16_t)x1;
    *g->y0 = (int16_t)y0;
    *g->y1 = (int16_t)y1;
    *g->w = w;
    *g->h = h;
    *g->cx = (int32_t)(int16_t)((int32_t)w / 2 + (int16_t)x0);
    *g->cy = (int32_t)(int16_t)((int32_t)h / 2 + (int16_t)y0);
}

/* line_packet_draw_clipped (0x4AD9E0). */
void ow_line_packet_draw_clipped(uint8_t *pkt, const ow_clip_rect_globals *g,
                                 const ow_sound_ops *ops)
{
    int16_t x0 = (int16_t)m172_rd16(pkt, 0x08u);
    int16_t y0 = (int16_t)m172_rd16(pkt, 0x0Au);
    int16_t x1 = (int16_t)m172_rd16(pkt, 0x0Cu);
    int16_t y1 = (int16_t)m172_rd16(pkt, 0x0Eu);
    int32_t ymin = (int32_t)*g->y0 + 1;
    int32_t ymax = (int32_t)*g->y1 - 1;

    if (x0 < *g->x0 || x1 < *g->x0 || x0 > *g->x1 || x1 > *g->x1)
        return;
    if ((int32_t)y0 < ymin || (int32_t)y1 < ymin
        || (int32_t)y0 > ymax || (int32_t)y1 > ymax)
        return;
    (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)pkt, 0, 0);
}

/* ---- Batch 175: Full HUD inner + widgets + scoreboard closure ---- */

/* Pure-C base-10 signed integer formatter matching Watcom itoa(val, buf, 10)
 * (0x4F3695), safe for INT32_MIN. */
static char *ow_itoa10(int32_t val, char *buf)
{
    char tmp[16];
    uint32_t u;
    int n = 0;
    char *p = buf;

    if (val < 0) {
        *p++ = '-';
        u = 0u - (uint32_t)val;
    } else {
        u = (uint32_t)val;
    }
    do {
        tmp[n++] = (char)('0' + (u % 10u));
        u /= 10u;
    } while (u != 0u);
    while (n > 0)
        *p++ = tmp[--n];
    *p = '\0';
    return buf;
}

/* hud_help_close (0x4375AC). */
void ow_hud_help_close(uint8_t *help_flag_64af44, const ow_sound_ops *ops)
{
    uint8_t *player = (uint8_t *)(uintptr_t)snd_call(ops, 0x47271Cu, 0, 0, 0);
    player[0x462Fu] = 0u;
    *help_flag_64af44 = 0u;
    (void)snd_call(ops, 0x472600u, 0, 0, 0);
}

/* hud_set_redraw_5299d0 (0x47AC64). */
int32_t ow_hud_set_redraw_5299d0(int32_t val, int32_t *slot_5299d0)
{
    *slot_5299d0 = val;
    return val;
}

/* hud_icon_set_frames (0x43DF34). */
uint8_t *ow_hud_icon_set_frames(uint8_t *icon, const uint8_t *frame_a,
                                const uint8_t *frame_b)
{
    icon[0x34u] = frame_a[0];
    icon[0x35u] = frame_a[1];
    m172_wr16(icon, 0x30u, (uint16_t)frame_a[2]);
    m172_wr16(icon, 0x32u, (uint16_t)frame_a[3]);
    icon[0x36u] = (uint8_t)(frame_a[0] + frame_a[2]);
    icon[0x2Bu] = 0x7Cu;
    icon[0x28u] = 0xFFu;
    icon[0x29u] = 0xFFu;
    icon[0x2Au] = 0xFFu;
    icon[0x37u] = (uint8_t)(frame_a[1] + frame_a[3]);
    m171_wr32(icon, 0x38u, (uint32_t)m172_rd16(frame_a, 4u));

    icon[0x4Cu] = frame_b[0];
    icon[0x4Du] = frame_b[1];
    m172_wr16(icon, 0x48u, (uint16_t)frame_b[2]);
    m172_wr16(icon, 0x4Au, (uint16_t)frame_b[3]);
    icon[0x4Eu] = (uint8_t)(frame_b[0] + frame_b[2]);
    icon[0x43u] = 0x7Cu;
    icon[0x40u] = 0xFFu;
    icon[0x41u] = 0xFFu;
    icon[0x42u] = 0xFFu;
    icon[0x4Fu] = (uint8_t)(frame_b[1] + frame_b[3]);
    m171_wr32(icon, 0x50u, (uint32_t)m172_rd16(frame_b, 4u));
    return icon;
}

/* hud_damage_level_set (0x43E0EC). */
void ow_hud_damage_level_set(uint8_t *widget, int32_t value)
{
    int32_t lo = (int32_t)m171_rd32(widget, 0x9Cu);
    int32_t hi = (int32_t)m171_rd32(widget, 0xA0u);
    int32_t q = (hi - lo) / 4;
    int32_t q2 = q * 2;
    int32_t q3 = q * 3;
    int32_t v = (int32_t)(int16_t)value;

    if (v <= 0) {
        m172_wr16(widget, 0x14u, 4u);
    } else if (v < q) {
        m172_wr16(widget, 0x14u, 3u);
    } else if (v >= q && v < q2) {
        m172_wr16(widget, 0x14u, 2u);
    } else if (v >= q2 && v < q3) {
        m172_wr16(widget, 0x14u, 1u);
    } else if (v >= q3) {
        m172_wr16(widget, 0x14u, 0u);
    }
}

/* text_set_fg_rgb (0x4ED8B4). */
uint8_t *ow_text_set_fg_rgb(uint8_t *style, int32_t r, int32_t g, int32_t b)
{
    m171_wr32(style, 0x04u, (uint32_t)g);
    m171_wr32(style, 0x08u, (uint32_t)b);
    m171_wr32(style, 0x00u, (uint32_t)r);
    return style;
}

/* text_set_bg_rgb (0x4ED8C0). */
uint8_t *ow_text_set_bg_rgb(uint8_t *style, int32_t r, int32_t g, int32_t b)
{
    m171_wr32(style, 0x10u, (uint32_t)g);
    m171_wr32(style, 0x14u, (uint32_t)b);
    m171_wr32(style, 0x0Cu, (uint32_t)r);
    return style;
}

/* text_measure_4ed820 (0x4ED820): acquires/releases the backbuffer DC twice
 * (once for cx, once for cy) to match the original's exact DC call sequence. */
void ow_text_measure_4ed820(uint8_t *display, const char *text,
                            int32_t *out_w, int32_t *out_h,
                            const ow_font_height_ops *ops)
{
    ow_cb_args a;
    int32_t hdc = 0;
    int32_t sz[2];
    int32_t len;

    sz[0] = 0;
    sz[1] = 0;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)display;
    a.edx = (int32_t)(uintptr_t)&hdc;
    a.ebx = 0;
    (void)ops->call_regs(0x4EFA68u, &a);
    len = ops->strlen_a(text);
    (void)ops->text_extent(hdc, text, len, sz);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)display;
    a.edx = hdc;
    a.ebx = 0;
    (void)ops->call_regs(0x4EFA7Cu, &a);
    *out_w = sz[0];

    hdc = 0;
    sz[0] = 0;
    sz[1] = 0;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)display;
    a.edx = (int32_t)(uintptr_t)&hdc;
    a.ebx = 0;
    (void)ops->call_regs(0x4EFA68u, &a);
    len = ops->strlen_a(text);
    (void)ops->text_extent(hdc, text, len, sz);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)display;
    a.edx = hdc;
    a.ebx = 0;
    (void)ops->call_regs(0x4EFA7Cu, &a);
    *out_h = sz[1];
}

/* text_style_ctor (0x4ECB40). */
uint8_t *ow_text_style_ctor(uint8_t *style, const char *font_name,
                            ow_lstrcpy_a_fn lstrcpy_a)
{
    m171_wr32(style, 0x00u, 0xFFu);
    m171_wr32(style, 0x04u, 0xFFu);
    m171_wr32(style, 0x08u, 0xFFu);
    m171_wr32(style, 0x0Cu, 0u);
    m171_wr32(style, 0x10u, 0u);
    m171_wr32(style, 0x14u, 0u);
    m171_wr32(style, 0x18u, 0u);
    m171_wr32(style, 0x1Cu, 0u);
    m171_wr32(style, 0x20u, 0u);
    m171_wr32(style, 0x24u, 1u);
    m171_wr32(style, 0x28u, 0x0Eu);
    m171_wr32(style, 0x2Cu, 8u);
    m171_wr32(style, 0x30u, 0u);
    m171_wr32(style, 0x34u, 0u);
    m171_wr32(style, 0x38u, 0u);
    m171_wr32(style, 0x3Cu, 2u);
    m171_wr32(style, 0x40u, 0u);
    m171_wr32(style, 0x44u, 0u);
    (void)lstrcpy_a((char *)(style + 0x48u), font_name);
    return style;
}

/* text_style_dtor (0x4ECBD8). */
uint8_t *ow_text_style_dtor(uint8_t *style, ow_delete_object_fn del_obj)
{
    uint32_t obj = m171_rd32(style, 0x40u);
    if (obj != 0u)
        del_obj(obj);
    return style;
}

/* hud_line_draw_clipped (0x43E644). */
void ow_hud_line_draw_clipped(uint8_t *pkt, const ow_sound_ops *ops)
{
    int32_t vw = 0, vh = 0;
    int16_t x0, x1, y0, y1, max_x, max_y;

    (void)snd_call(ops, 0x4E06D4u,
                   (int32_t)(uintptr_t)&vw, (int32_t)(uintptr_t)&vh, 0);
    x0 = (int16_t)m172_rd16(pkt, 0x08u);
    if (x0 < 0)
        return;
    x1 = (int16_t)m172_rd16(pkt, 0x0Cu);
    if (x1 < 0)
        return;
    max_x = (int16_t)vw;
    if (x0 > max_x || x1 > max_x)
        return;
    y0 = (int16_t)m172_rd16(pkt, 0x0Au);
    if (y0 < 1)
        return;
    y1 = (int16_t)m172_rd16(pkt, 0x0Eu);
    if (y1 < 1)
        return;
    max_y = (int16_t)vh - 1;
    if (y0 > max_y || y1 > max_y)
        return;
    (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)pkt, 0, 0);
}

static void m175_set_line(uint8_t *pkt, int32_t x0, int32_t y0,
                          int32_t x1, int32_t y1)
{
    m172_wr16(pkt, 0x08u, (uint16_t)(int16_t)x0);
    m172_wr16(pkt, 0x0Au, (uint16_t)(int16_t)y0);
    m172_wr16(pkt, 0x0Cu, (uint16_t)(int16_t)x1);
    m172_wr16(pkt, 0x0Eu, (uint16_t)(int16_t)y1);
}

/* hud_blip_shape_draw (0x43E6D0). */
void ow_hud_blip_shape_draw(int32_t shape, int32_t x, int32_t y,
                            int32_t r, int32_t g, int32_t b,
                            int32_t size, int32_t jitter_mask,
                            const ow_sound_ops *ops)
{
    uint8_t pkts[4][16];
    int32_t s, cx, cy, q;
    uint16_t k;
    int i;

    memset(pkts, 0, sizeof pkts);
    s = size + (snd_call(ops, 0x4C65D9u, 0, 0, 0) & jitter_mask);
    cx = x + (snd_call(ops, 0x4C65D9u, 0, 0, 0) & jitter_mask);
    cy = y + (snd_call(ops, 0x4C65D9u, 0, 0, 0) & jitter_mask);

    for (i = 0; i < 4; i++) {
        pkts[i][4] = (uint8_t)r;
        pkts[i][5] = (uint8_t)g;
        pkts[i][6] = (uint8_t)b;
        pkts[i][7] = 0x40u;
    }

    k = (uint16_t)((uint32_t)shape - 1u);
    switch (k) {
    case 0: /* 1: X-reticle */
        q = (int32_t)(int16_t)s / 4;
        m175_set_line(pkts[0], cx - s, cy - s, (int16_t)cx - q, (int16_t)cy - q);
        m175_set_line(pkts[1], cx + s, cy - s, (int16_t)cx + q, (int16_t)cy - q);
        m175_set_line(pkts[2], cx + s, cy + s, (int16_t)cx + q, (int16_t)cy + q);
        m175_set_line(pkts[3], cx - s, cy + s, (int16_t)cx - q, (int16_t)cy + q);
        break;
    case 1: /* 2: square */
        m175_set_line(pkts[0], cx - s, cy - s, cx - s, cy + s);
        m175_set_line(pkts[1], cx - s, cy + s, cx + s, cy + s);
        m175_set_line(pkts[2], cx + s, cy + s, cx + s, cy - s);
        m175_set_line(pkts[3], cx + s, cy - s, cx - s, cy - s);
        break;
    case 2: /* 3: diamond */
        m175_set_line(pkts[0], cx, cy - s, cx - s, cy);
        m175_set_line(pkts[1], cx - s, cy, cx, cy + s);
        m175_set_line(pkts[2], cx, cy + s, cx + s, cy);
        m175_set_line(pkts[3], cx + s, cy, cx, cy - s);
        break;
    case 3: /* 4: cross (2x) */
        m175_set_line(pkts[0], cx - s, cy, cx + s, cy);
        m175_set_line(pkts[1], cx, cy - s, cx, cy + s);
        m175_set_line(pkts[2], cx - s, cy, cx + s, cy);
        m175_set_line(pkts[3], cx, cy - s, cx, cy + s);
        break;
    case 4: /* 5: v (2x) */
        m175_set_line(pkts[0], cx - s, cy - s, cx, cy);
        m175_set_line(pkts[1], cx + s, cy - s, cx, cy);
        m175_set_line(pkts[2], cx - s, cy - s, cx, cy);
        m175_set_line(pkts[3], cx + s, cy - s, cx, cy);
        break;
    case 5: /* 6: ^ (2x) */
        m175_set_line(pkts[0], cx - s, cy + s, cx, cy);
        m175_set_line(pkts[1], cx + s, cy + s, cx, cy);
        m175_set_line(pkts[2], cx - s, cy + s, cx, cy);
        m175_set_line(pkts[3], cx + s, cy + s, cx, cy);
        break;
    case 6: /* 7: < (2x) */
        m175_set_line(pkts[0], cx + s, cy - s, cx, cy);
        m175_set_line(pkts[1], cx + s, cy + s, cx, cy);
        m175_set_line(pkts[2], cx + s, cy - s, cx, cy);
        m175_set_line(pkts[3], cx + s, cy + s, cx, cy);
        break;
    case 7: /* 8: > (2x) */
        m175_set_line(pkts[0], cx - s, cy - s, cx, cy);
        m175_set_line(pkts[1], cx - s, cy + s, cx, cy);
        m175_set_line(pkts[2], cx - s, cy - s, cx, cy);
        m175_set_line(pkts[3], cx - s, cy + s, cx, cy);
        break;
    default:
        break;
    }

    for (i = 0; i < 4; i++)
        (void)snd_call(ops, 0x43E644u, (int32_t)(uintptr_t)pkts[i], 0, 0);
}

/* clip_line_2d (0x43B270). Preserves exact float dx/dy, double +0.5 bias
 * with trunc-toward-zero cast, independent X-then-Y overwrite, and Stage-2
 * reading post-Stage-1 (*x2, *y2). */
int32_t ow_clip_line_2d(int32_t *x1, int32_t *y1, int32_t *x2, int32_t *y2,
                        int32_t min_x, int32_t min_y,
                        int32_t max_x, int32_t max_y)
{
    int32_t in1 = 0, in2 = 0;
    int32_t clipped = 0;

    if (*x1 >= min_x && *x1 <= max_x && *y1 >= min_y && *y1 <= max_y)
        in1 = 1;
    if (*x2 >= min_x && *x2 <= max_x && *y2 >= min_y && *y2 <= max_y)
        in2 = 1;
    if (in1 == 1 && in2 == 1)
        return 1;
    if (in1 == 0 && in2 == 0) {
        if ((*x1 < min_x && *x2 < min_x) || (*x1 > max_x && *x2 > max_x)
            || (*y1 < min_y && *y2 < min_y) || (*y1 > max_y && *y2 > max_y))
            return 0;
    }

    /* Stage 1: clip endpoint 2 (*x2, *y2) */
    if (in1 == 1 || (in1 == 0 && in2 == 0)) {
        float fx = (float)(*x2 - *x1);
        float fy = (float)(*y2 - *y1);
        int32_t hit_xmax = 0, hit_xmin = 0, hit_ymax = 0, hit_ymin = 0;
        int32_t cy = 0, cx = 0;

        if (*x2 > max_x) {
            hit_xmax = 1;
            if (fx != 0.0f)
                cy = (int32_t)(((double)(max_x - *x1) * ((double)fy / (double)fx))
                               + 0.5 + (double)*y1);
            else
                cy = -1;
        } else if (*x2 < min_x) {
            hit_xmin = 1;
            if (fx != 0.0f)
                cy = (int32_t)(((double)(min_x - *x1) * ((double)fy / (double)fx))
                               + 0.5 + (double)*y1);
            else
                cy = -1;
        }

        if (*y2 > max_y) {
            hit_ymax = 1;
            if (fy != 0.0f)
                cx = (int32_t)(((double)(max_y - *y1) * ((double)fx / (double)fy))
                               + 0.5 + (double)*x1);
            else
                cx = -1;
        } else if (*y2 < min_y) {
            hit_ymin = 1;
            if (fy != 0.0f)
                cx = (int32_t)(((double)(min_y - *y1) * ((double)fx / (double)fy))
                               + 0.5 + (double)*x1);
            else
                cx = -1;
        }

        if (hit_xmax == 1 && cy >= min_y && cy <= max_y) {
            *x2 = max_x;
            *y2 = cy;
            clipped = 1;
        } else if (hit_xmin == 1 && cy >= min_y && cy <= max_y) {
            *x2 = min_x;
            *y2 = cy;
            clipped = 1;
        }

        if (hit_ymax == 1 && cx >= min_x && cx <= max_x) {
            *x2 = cx;
            *y2 = max_y;
            clipped = 1;
        } else if (hit_ymin == 1 && cx >= min_x && cx <= max_x) {
            *x2 = cx;
            *y2 = min_y;
            clipped = 1;
        }
    }

    /* Stage 2: clip endpoint 1 (*x1, *y1) using post-Stage-1 (*x2, *y2) */
    if (in2 == 1 || (in1 == 0 && in2 == 0)) {
        float fx = (float)(*x1 - *x2);
        float fy = (float)(*y1 - *y2);
        int32_t hit_xmax = 0, hit_xmin = 0, hit_ymax = 0, hit_ymin = 0;
        int32_t cy = 0, cx = 0;

        if (*x1 > max_x) {
            hit_xmax = 1;
            if (fx != 0.0f)
                cy = (int32_t)(((double)(max_x - *x2) * ((double)fy / (double)fx))
                               + 0.5 + (double)*y2);
            else
                cy = -1;
        } else if (*x1 < min_x) {
            hit_xmin = 1;
            if (fx != 0.0f)
                cy = (int32_t)(((double)(min_x - *x2) * ((double)fy / (double)fx))
                               + 0.5 + (double)*y2);
            else
                cy = -1;
        }

        if (*y1 > max_y) {
            hit_ymax = 1;
            if (fy != 0.0f)
                cx = (int32_t)(((double)(max_y - *y2) * ((double)fx / (double)fy))
                               + 0.5 + (double)*x2);
            else
                cx = -1;
        } else if (*y1 < min_y) {
            hit_ymin = 1;
            if (fy != 0.0f)
                cx = (int32_t)(((double)(min_y - *y2) * ((double)fx / (double)fy))
                               + 0.5 + (double)*x2);
            else
                cx = -1;
        }

        if (hit_xmax == 1 && cy >= min_y && cy <= max_y) {
            *x1 = max_x;
            *y1 = cy;
            clipped = 1;
        } else if (hit_xmin == 1 && cy >= min_y && cy <= max_y) {
            *x1 = min_x;
            *y1 = cy;
            clipped = 1;
        }

        if (hit_ymax == 1 && cx >= min_x && cx <= max_x) {
            *x1 = cx;
            *y1 = max_y;
            clipped = 1;
        } else if (hit_ymin == 1 && cx >= min_x && cx <= max_x) {
            *x1 = cx;
            *y1 = min_y;
            clipped = 1;
        }
    }

    return clipped;
}

/* hud_bitmap_draw (0x43D874). */
void ow_hud_bitmap_draw(uint8_t *w, const ow_sound_ops *ops)
{
    int32_t vw = 0, vh = 0;
    int32_t x0, y0, x1, y1;

    (void)snd_call(ops, 0x4E06D4u,
                   (int32_t)(uintptr_t)&vw, (int32_t)(uintptr_t)&vh, 0);
    x0 = ((int32_t)(int16_t)m172_rd16(w, 0x1Eu) * vw) / 640;
    y0 = ((int32_t)(int16_t)m172_rd16(w, 0x20u) * vh) / 480;
    x1 = ((int32_t)(int16_t)m172_rd16(w, 0x24u) * vw) / 640;
    y1 = ((int32_t)(int16_t)m172_rd16(w, 0x26u) * vh) / 480;
    m172_wr16(w, 0x30u, (uint16_t)(int16_t)x0);
    m172_wr16(w, 0x32u, (uint16_t)(int16_t)y0);
    m172_wr16(w, 0x34u, (uint16_t)(int16_t)((x1 - x0) + 1));
    m172_wr16(w, 0x36u, (uint16_t)(int16_t)((y1 - y0) + 1));
    (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)(w + 0x28u), 0, 0);
}

/* hud_weapon_icon_draw (0x43DFE8). */
void ow_hud_weapon_icon_draw(uint8_t *w, const ow_sound_ops *ops)
{
    int32_t vw = 0, vh = 0;
    int32_t x0, y0, x1, y1, pw, ph;
    uint8_t *pkt;

    if ((int32_t)m171_rd32(w, 0x50u) == -1
        && (int32_t)m171_rd32(w, 0x38u) == -1)
        return;
    if (m171_rd32(w, 0x54u) != 0u) {
        uint32_t rem = m171_rd32(w, 0x58u);
        if (rem == 0u)
            return;
        m171_wr32(w, 0x58u, rem - 1u);
    }
    (void)snd_call(ops, 0x4E06D4u,
                   (int32_t)(uintptr_t)&vw, (int32_t)(uintptr_t)&vh, 0);
    x0 = ((int32_t)(int16_t)m172_rd16(w, 0x1Au) * vw) / 640;
    y0 = ((int32_t)(int16_t)m172_rd16(w, 0x1Cu) * vh) / 480;
    x1 = ((int32_t)(int16_t)m172_rd16(w, 0x20u) * vw) / 640;
    y1 = ((int32_t)(int16_t)m172_rd16(w, 0x22u) * vh) / 480;
    pw = (x1 - x0) + 1;
    ph = (y1 - y0) + 1;
    m172_wr16(w, 0x2Cu, (uint16_t)(int16_t)x0);
    m172_wr16(w, 0x44u, (uint16_t)(int16_t)x0);
    m172_wr16(w, 0x2Eu, (uint16_t)(int16_t)y0);
    m172_wr16(w, 0x46u, (uint16_t)(int16_t)y0);
    m172_wr16(w, 0x30u, (uint16_t)(int16_t)pw);
    m172_wr16(w, 0x48u, (uint16_t)(int16_t)pw);
    m172_wr16(w, 0x32u, (uint16_t)(int16_t)ph);
    m172_wr16(w, 0x4Au, (uint16_t)(int16_t)ph);
    pkt = ((int16_t)m172_rd16(w, 0x14u) == 1) ? (w + 0x3Cu) : (w + 0x24u);
    (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)pkt, 0, 0);
}

/* hud_label_draw (0x43D9D8). */
void ow_hud_label_draw(uint8_t *w, const ow_sound_ops *ops)
{
    int32_t vw = 0, vh = 0;
    int32_t tx, ty;
    ow_cb_args a;

    if (m171_rd32(w, 0x1F8u) != 0u) {
        if (m171_rd32(w, 0x200u) != 0u) {
            uint32_t rem = m171_rd32(w, 0x1FCu);
            m171_wr32(w, 0x200u, 0u);
            m171_wr32(w, 0x1FCu, rem - 1u);
            return;
        }
        {
            uint32_t rem = m171_rd32(w, 0x1FCu);
            if (rem == 0u)
                return;
            m171_wr32(w, 0x1FCu, rem - 1u);
        }
    }
    (void)m174_call4(ops, 0x4ED8B4u, (int32_t)(uintptr_t)(w + 0xA8u),
                     0xF0, 0xF0, 0xF0);
    (void)snd_call(ops, 0x4E06D4u,
                   (int32_t)(uintptr_t)&vw, (int32_t)(uintptr_t)&vh, 0);
    if (m171_rd32(w, 0x1F0u) == 1u) {
        tx = (int32_t)(int16_t)(((int32_t)(int16_t)m172_rd16(w, 0x1Eu) * vw) / 640);
        ty = (int32_t)(int16_t)(((int32_t)(int16_t)m172_rd16(w, 0x20u) * vh) / 480);
    } else {
        tx = (int32_t)(int16_t)m172_rd16(w, 0x1Eu);
        ty = (int32_t)(int16_t)m172_rd16(w, 0x20u);
    }
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)(w + 0xA8u);
    a.edx = (int32_t)(uintptr_t)(w + 0x28u);
    a.ebx = tx;
    a.ecx = ty;
    a.stack[0] = 1;
    (void)ops->call_regs(0x4ECE34u, &a);
}

/* hud_centered_label_draw (0x43DC14). */
void ow_hud_centered_label_draw(uint8_t *w, const ow_sound_ops *ops)
{
    int32_t vw = 0, vh = 0;
    int32_t tw = 0, th = 0;
    int16_t x0, y0, x1, y1;
    int32_t tx, ty;
    ow_cb_args a;

    if (m171_rd32(w, 0x1F8u) != 0u) {
        if (m171_rd32(w, 0x200u) != 0u) {
            uint32_t rem = m171_rd32(w, 0x1FCu);
            m171_wr32(w, 0x200u, 0u);
            m171_wr32(w, 0x1FCu, rem - 1u);
            return;
        }
        {
            uint32_t rem = m171_rd32(w, 0x1FCu);
            if (rem == 0u)
                return;
            m171_wr32(w, 0x1FCu, rem - 1u);
        }
    }
    (void)snd_call(ops, 0x4E06D4u,
                   (int32_t)(uintptr_t)&vw, (int32_t)(uintptr_t)&vh, 0);
    x0 = (int16_t)(((int32_t)(int16_t)m172_rd16(w, 0x1Eu) * vw) / 640);
    y0 = (int16_t)(((int32_t)(int16_t)m172_rd16(w, 0x20u) * vh) / 480);
    x1 = (int16_t)(((int32_t)(int16_t)m172_rd16(w, 0x24u) * vw) / 640);
    y1 = (int16_t)(((int32_t)(int16_t)m172_rd16(w, 0x26u) * vh) / 480);

    (void)m174_call4(ops, 0x4ED8B4u, (int32_t)(uintptr_t)(w + 0xA8u),
                     (int32_t)w[0x15u], (int32_t)w[0x16u], (int32_t)w[0x17u]);
    (void)m174_call4(ops, 0x4ED8C0u, (int32_t)(uintptr_t)(w + 0xA8u),
                     (int32_t)w[0x19u], (int32_t)w[0x1Au], (int32_t)w[0x1Bu]);
    (void)m174_call4(ops, 0x4ED820u, (int32_t)(uintptr_t)(w + 0xA8u),
                     (int32_t)(uintptr_t)(w + 0x28u),
                     (int32_t)(uintptr_t)&tw, (int32_t)(uintptr_t)&th);

    tx = (int32_t)x0 + (((int32_t)x1 - (int32_t)x0) - tw) / 2;
    ty = (int32_t)y0 + (((int32_t)y1 - (int32_t)y0) - th) / 2 + 1;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)(w + 0xA8u);
    a.edx = (int32_t)(uintptr_t)(w + 0x28u);
    a.ebx = tx;
    a.ecx = ty;
    a.stack[0] = 1;
    (void)ops->call_regs(0x4ECE34u, &a);
}

/* hud_damage_icon_draw (0x43E1F4). */
void ow_hud_damage_icon_draw(uint8_t *w, const ow_sound_ops *ops)
{
    int32_t vw = 0, vh = 0;
    int32_t x0, y0, x1, y1, lvl;
    uint8_t *pkt;

    (void)snd_call(ops, 0x4E06D4u,
                   (int32_t)(uintptr_t)&vw, (int32_t)(uintptr_t)&vh, 0);
    x0 = ((int32_t)(int16_t)m172_rd16(w, 0x1Au) * vw) / 640;
    y0 = ((int32_t)(int16_t)m172_rd16(w, 0x1Cu) * vh) / 480;
    x1 = ((int32_t)(int16_t)m172_rd16(w, 0x20u) * vw) / 640;
    y1 = ((int32_t)(int16_t)m172_rd16(w, 0x22u) * vh) / 480;
    lvl = (int32_t)(int16_t)m172_rd16(w, 0x14u);
    pkt = w + 0x24u + (ptrdiff_t)lvl * 24;
    m172_wr16(pkt, 0x08u, (uint16_t)(int16_t)x0);
    m172_wr16(pkt, 0x0Au, (uint16_t)(int16_t)y0);
    m172_wr16(pkt, 0x0Cu, (uint16_t)(int16_t)((x1 - x0) + 1));
    m172_wr16(pkt, 0x0Eu, (uint16_t)(int16_t)((y1 - y0) + 1));
    (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)pkt, 0, 0);
}

/* hud_bar_draw (0x43E30C). */
void ow_hud_bar_draw(uint8_t *w, const ow_sound_ops *ops)
{
    int32_t vw = 0, vh = 0;
    int16_t x0, y0, x1, y1;
    int16_t vmin, vmax, val;
    uint8_t fg[24], bg[24];
    int32_t split;

    memset(fg, 0, sizeof fg);
    memset(bg, 0, sizeof bg);
    (void)snd_call(ops, 0x4E06D4u,
                   (int32_t)(uintptr_t)&vw, (int32_t)(uintptr_t)&vh, 0);
    x0 = (int16_t)(((int32_t)(int16_t)m172_rd16(w, 0x1Eu) * vw) / 640);
    y0 = (int16_t)(((int32_t)(int16_t)m172_rd16(w, 0x20u) * vh) / 480);
    x1 = (int16_t)(((int32_t)(int16_t)m172_rd16(w, 0x24u) * vw) / 640);
    y1 = (int16_t)(((int32_t)(int16_t)m172_rd16(w, 0x26u) * vh) / 480);

    vmax = (int16_t)m172_rd16(w, 0x2Au);
    val = (int16_t)m172_rd16(w, 0x2Cu);
    if (vmax < val) {
        val = vmax;
        m172_wr16(w, 0x2Cu, (uint16_t)val);
    }
    vmin = (int16_t)m172_rd16(w, 0x28u);
    if (vmin > val) {
        val = vmin;
        m172_wr16(w, 0x2Cu, (uint16_t)val);
    }

    fg[4] = w[0x15u]; fg[5] = w[0x16u]; fg[6] = w[0x17u]; fg[7] = 0x28u;
    bg[4] = w[0x19u]; bg[5] = w[0x1Au]; bg[6] = w[0x1Bu]; bg[7] = 0x28u;

    if ((int16_t)m172_rd16(w, 0x2Eu) == 1) {
        if (vmin == vmax) {
            split = (int32_t)y1;
        } else {
            int32_t jit = (int32_t)(int16_t)(
                snd_call(ops, 0x4C65D9u, 0, 0, 0) & (int32_t)m172_rd16(w, 2u));
            int32_t num = ((int32_t)y1 - (int32_t)y0)
                          * (((int32_t)val + jit) - (int32_t)vmin);
            split = (int32_t)y1 - (num / ((int32_t)vmax - (int32_t)vmin));
        }
        if ((int16_t)split == y1) {
            fg[4] = w[0x19u];
            fg[5] = w[0x1Au];
            fg[6] = w[0x1Bu];
            split--;
        }
    } else {
        if (vmin == vmax) {
            split = (int32_t)x0;
        } else {
            int32_t jit = (int32_t)(int16_t)(
                snd_call(ops, 0x4C65D9u, 0, 0, 0) & (int32_t)m172_rd16(w, 2u));
            int32_t num = ((int32_t)x1 - (int32_t)x0)
                          * (((int32_t)val + jit) - (int32_t)vmin);
            split = (int32_t)x0 + (num / ((int32_t)vmax - (int32_t)vmin));
        }
        if ((int16_t)split == x0) {
            fg[4] = w[0x19u];
            fg[5] = w[0x1Au];
            fg[6] = w[0x1Bu];
            split++;
        }
    }

    m172_wr16(bg, 0x08u, (uint16_t)x0);
    m172_wr16(bg, 0x0Au, (uint16_t)y0);
    m172_wr16(bg, 0x0Cu, (uint16_t)x1);
    m172_wr16(bg, 0x0Eu, (uint16_t)y0);
    m172_wr16(bg, 0x10u, (uint16_t)x0);
    m172_wr16(bg, 0x12u, (uint16_t)y1);
    m172_wr16(bg, 0x14u, (uint16_t)x1);
    m172_wr16(bg, 0x16u, (uint16_t)y1);

    if ((int16_t)m172_rd16(w, 0x2Eu) == 1) {
        m172_wr16(fg, 0x08u, (uint16_t)x0);
        m172_wr16(fg, 0x0Au, (uint16_t)(int16_t)split);
        m172_wr16(fg, 0x0Cu, (uint16_t)x1);
        m172_wr16(fg, 0x0Eu, (uint16_t)(int16_t)split);
        m172_wr16(fg, 0x10u, (uint16_t)x0);
        m172_wr16(fg, 0x12u, (uint16_t)y1);
        m172_wr16(fg, 0x14u, (uint16_t)x1);
        m172_wr16(fg, 0x16u, (uint16_t)y1);
    } else {
        m172_wr16(fg, 0x08u, (uint16_t)x0);
        m172_wr16(fg, 0x0Au, (uint16_t)y0);
        m172_wr16(fg, 0x0Cu, (uint16_t)(int16_t)split);
        m172_wr16(fg, 0x0Eu, (uint16_t)y0);
        m172_wr16(fg, 0x10u, (uint16_t)x0);
        m172_wr16(fg, 0x12u, (uint16_t)y1);
        m172_wr16(fg, 0x14u, (uint16_t)(int16_t)split);
        m172_wr16(fg, 0x16u, (uint16_t)y1);
    }

    if ((snd_call(ops, 0x4E729Cu, 0, 0, 0) & 0xFF) == 0) {
        (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)fg, 0, 0);
        (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)bg, 0, 0);
    } else {
        (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)bg, 0, 0);
        (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)fg, 0, 0);
    }
}

/* hud_target_brackets_draw (0x43EE14). */
void ow_hud_target_brackets_draw(uint8_t *obj,
                                 const ow_hud_target_brackets_ops *ops)
{
    uint8_t style[0x168];
    int32_t cx = 0, cy = 0;
    int32_t idx;
    uint8_t *e = obj;
    uint8_t *timer = obj + 0x938u;
    ow_cb_args a;

    memset(style, 0, sizeof style);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)style;
    (void)ops->call_regs(0x4ECB40u, &a);

    memset(&a, 0, sizeof a);
    a.eax = 0;
    a.edx = (int32_t)(uintptr_t)&cx;
    a.ebx = (int32_t)(uintptr_t)&cy;
    (void)ops->call_regs(0x4E1C8Cu, &a);

    for (idx = 0; idx < (int32_t)(int16_t)m172_rd16(obj, 0x926u);
         idx++, e += 0x74u) {
        int32_t dist = (int32_t)m171_rd32(e, 0x28u);
        int32_t kind = (int32_t)(int16_t)m172_rd16(e, 0x16u);
        uint8_t cr, cg, cb;
        int32_t vw = 0, vh = 0, sz;
        int16_t *vp;
        const int32_t *voff;
        int32_t basis, sx, sy;
        int32_t rel[3], out[3];

        if (dist > 1000 && kind != 2 && kind != 3)
            continue;
        if (e[0x24u] != 0u) {
            cr = 0u; cg = 0xF8u; cb = 0u;
        } else {
            cr = 0xF8u; cg = 0u; cb = 0u;
        }
        memset(&a, 0, sizeof a);
        (void)ops->call_regs(0x4CC53Cu, &a);

        if (kind == 3 && (int32_t)(int16_t)m172_rd16(obj, 0x936u) == idx) {
            int32_t thresh;
            int32_t now, accum;
            if (dist >= 0x7D00)
                thresh = 2000;
            else if (dist >= 0x3E80)
                thresh = 1500;
            else if (dist >= 0x2580)
                thresh = 1000;
            else if (dist >= 0x1900)
                thresh = 500;
            else if (dist >= 0x0C80)
                thresh = 300;
            else
                thresh = 0;
            m171_wr32(timer, 0x08u, (uint32_t)thresh);
            now = ops->time_get_time();
            accum = (int32_t)m171_rd32(timer, 0x04u)
                    + (now - (int32_t)m171_rd32(timer, 0x10u));
            m171_wr32(timer, 0x10u, (uint32_t)now);
            m171_wr32(timer, 0x04u, (uint32_t)accum);
            if (thresh <= accum) {
                m171_wr32(timer, 0x04u, 0u);
                m171_wr32(timer, 0x0Cu, 1u);
            } else {
                m171_wr32(timer, 0x0Cu, 0u);
            }
        }

        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)&vw;
        a.edx = (int32_t)(uintptr_t)&vh;
        (void)ops->call_regs(0x4E06D4u, &a);

        memset(&a, 0, sizeof a);
        vp = (int16_t *)(uintptr_t)ops->call_regs(0x4E0704u, &a);

        sz = (int32_t)(int16_t)(((int32_t)(int16_t)m172_rd16(obj, 4u) * vh) / 480);
        if (sz < 1)
            sz = 1;

        memset(&a, 0, sizeof a);
        basis = ops->call_regs(0x4E1D20u, &a);
        memset(&a, 0, sizeof a);
        voff = (const int32_t *)(uintptr_t)ops->call_regs(0x4E1D00u, &a);

        rel[0] = (int32_t)m171_rd32(e, 0x18u) + voff[0];
        rel[1] = (int32_t)m171_rd32(e, 0x1Cu) + voff[1];
        rel[2] = (int32_t)m171_rd32(e, 0x20u) + voff[2];
        memset(&a, 0, sizeof a);
        a.eax = basis;
        a.edx = (int32_t)(uintptr_t)rel;
        a.ebx = (int32_t)(uintptr_t)out;
        (void)ops->call_regs(0x4C6610u, &a);

        memset(&a, 0, sizeof a);
        sx = (int32_t)(int16_t)ops->call_regs(0x4E0610u, &a);
        memset(&a, 0, sizeof a);
        sy = (int32_t)(int16_t)ops->call_regs(0x4E0630u, &a);

        if (out[2] > 0) {
            int32_t px = (sx * out[0]) / out[2] + cx;
            int32_t py = (sy * out[1]) / out[2] + cy;
            int16_t px16 = (int16_t)px;
            int16_t py16 = (int16_t)py;

            vp[3] = (int16_t)(vp[3] - 10);
            if (vp[0] < px16 && (int32_t)px16 < (int32_t)vp[0] + (int32_t)vp[2] - 1
                && py16 > vp[1]
                && (int32_t)py16 < (int32_t)vp[1] + (int32_t)vp[3] - 1) {
                uint16_t ek = m172_rd16(e, 0x16u);
                int32_t bsz = (int32_t)(int16_t)(sz * 2);
                int32_t mask = (int32_t)(int16_t)m172_rd16(obj, 2u);

                if (ek == 2u) {
                    memset(&a, 0, sizeof a);
                    a.eax = 3;
                    a.edx = (int32_t)px16;
                    a.ebx = (int32_t)py16;
                    a.ecx = (int32_t)cr;
                    a.stack[0] = (int32_t)cg;
                    a.stack[1] = (int32_t)cb;
                    a.stack[2] = bsz;
                    a.stack[3] = mask;
                    (void)ops->call_regs(0x43E6D0u, &a);
                } else if (ek == 3u
                           && (int32_t)(int16_t)m172_rd16(obj, 0x936u) == idx) {
                    memset(&a, 0, sizeof a);
                    a.eax = 3;
                    a.edx = (int32_t)px16;
                    a.ebx = (int32_t)py16;
                    if (m171_rd32(timer, 0x0Cu) != 0u) {
                        a.ecx = 0xFF;
                        a.stack[0] = 0xFF;
                        a.stack[1] = 0xFF;
                    } else {
                        a.ecx = 0;
                        a.stack[0] = 0;
                        a.stack[1] = 0xF8;
                    }
                    a.stack[2] = bsz;
                    a.stack[3] = mask;
                    (void)ops->call_regs(0x43E6D0u, &a);
                }
            }
        }
    }

    m172_wr16(obj, 0x926u, 0u);
    m172_wr16(obj, 0x934u, 0u);
    m172_wr16(obj, 0x936u, 0u);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)style;
    a.edx = 0;
    (void)ops->call_regs(0x4ECBD8u, &a);
}

/* hud_unit_names_draw (0x43F438). */
void ow_hud_unit_names_draw(uint8_t *obj, ow_lstrcpy_a_fn lstrcpy_a,
                            const ow_sound_ops *ops)
{
    int32_t cx = 0, cy = 0;
    int32_t idx;
    uint8_t *lbl = obj + 0x928u;
    uint8_t *e = obj;

    (void)snd_call(ops, 0x4E1C8Cu, 0,
                   (int32_t)(uintptr_t)&cx, (int32_t)(uintptr_t)&cy);

    for (idx = 0; idx < (int32_t)(int16_t)m172_rd16(obj, 0x924u);
         idx++, e += 0x74u) {
        uint8_t cr, cg, cb;
        int32_t vw = 0, vh = 0;
        int16_t *vp;
        int32_t basis, sx, sy;
        const int32_t *voff;
        int32_t rel[3], out[3];

        if ((int32_t)m171_rd32(e, 0x28u) > 1000)
            continue;
        if (e[0x24u] != 0u) {
            int32_t tm = (snd_call(ops, 0x4556F8u, 0, 0, 0) == 3
                          || snd_call(ops, 0x4556F8u, 0, 0, 0) == 4
                          || snd_call(ops, 0x4556F8u, 0, 0, 0) == 5);
            if (tm) {
                cr = 0xF8u; cg = 0u; cb = 0u;
            } else {
                cr = 0u; cg = 0xF8u; cb = 0u;
            }
        } else {
            int32_t tm = (snd_call(ops, 0x4556F8u, 0, 0, 0) == 3
                          || snd_call(ops, 0x4556F8u, 0, 0, 0) == 4
                          || snd_call(ops, 0x4556F8u, 0, 0, 0) == 5);
            if (tm) {
                cr = 0u; cg = 0u; cb = 0xF8u;
            } else {
                cr = 0xF8u; cg = 0u; cb = 0u;
            }
        }

        m171_wr32(e, 0x20u, m171_rd32(e, 0x20u) + 0x80u);
        (void)snd_call(ops, 0x4E06D4u,
                       (int32_t)(uintptr_t)&vw, (int32_t)(uintptr_t)&vh, 0);
        vp = (int16_t *)(uintptr_t)snd_call(ops, 0x4E0704u, 0, 0, 0);

        basis = snd_call(ops, 0x4E1D20u, 0, 0, 0);
        voff = (const int32_t *)(uintptr_t)snd_call(ops, 0x4E1D00u, 0, 0, 0);
        rel[0] = (int32_t)m171_rd32(e, 0x18u) + voff[0];
        rel[1] = (int32_t)m171_rd32(e, 0x1Cu) + voff[1];
        rel[2] = (int32_t)m171_rd32(e, 0x20u) + voff[2];
        (void)snd_call(ops, 0x4C6610u, basis,
                       (int32_t)(uintptr_t)rel, (int32_t)(uintptr_t)out);

        sx = (int32_t)(int16_t)snd_call(ops, 0x4E0610u, 0, 0, 0);
        sy = (int32_t)(int16_t)snd_call(ops, 0x4E0630u, 0, 0, 0);

        if (out[2] > 0) {
            int32_t px = (sx * out[0]) / out[2] + cx;
            int32_t py = (sy * out[1]) / out[2] + cy;
            int16_t px16 = (int16_t)px;
            int16_t py16 = (int16_t)py;

            vp[3] = (int16_t)(vp[3] - 40);
            vp[2] = (int16_t)(vp[2] - 60);
            vp[0] = (int16_t)(vp[0] + 30);
            vp[1] = (int16_t)(vp[1] + 20);
            if (vp[0] < px16 && (int32_t)px16 < (int32_t)vp[0] + (int32_t)vp[2] - 1
                && py16 > vp[1]
                && (int32_t)py16 < (int32_t)vp[1] + (int32_t)vp[3] - 1) {
                int32_t vy = (py * 480) / vh;
                int32_t vx = (px * 640) / vw;
                lbl[0x19u] = 0u;
                lbl[0x1Au] = 0u;
                lbl[0x1Bu] = 0u;
                lbl[0x15u] = cr;
                lbl[0x16u] = cg;
                lbl[0x17u] = cb;
                m172_wr16(lbl, 0x1Eu, (uint16_t)(int16_t)(vx - 30));
                m172_wr16(lbl, 0x20u, (uint16_t)(int16_t)(vy - 20));
                m172_wr16(lbl, 0x24u, (uint16_t)(int16_t)(vx + 30));
                m172_wr16(lbl, 0x26u, (uint16_t)(int16_t)(vy + 20));
                (void)lstrcpy_a((char *)(lbl + 0x28u), (const char *)(e + 0x2Cu));
                (void)snd_call(ops, 0x43DC14u, (int32_t)(uintptr_t)lbl, 0, 0);
            }
        }
    }

    m172_wr16(obj, 0x926u, 0u);
    m172_wr16(obj, 0x924u, 0u);
}

/* hud_radar_draw (0x43F878). */
void ow_hud_radar_draw(uint8_t *r, const ow_sound_ops *ops)
{
    int32_t vw = 0, vh = 0, vcx = 0, vcy = 0;
    int16_t x0, y0, x1, y1, scale;
    int32_t rw, rh, range;
    int32_t rot[9];
    uint8_t bg_pkt[24];
    int32_t k, i;
    int32_t pt_x[4], pt_y[4];
    uint8_t line_pkt[16];
    ow_cb_args a;

    memset(bg_pkt, 0, sizeof bg_pkt);
    memset(line_pkt, 0, sizeof line_pkt);

    (void)snd_call(ops, 0x4E06D4u,
                   (int32_t)(uintptr_t)&vw, (int32_t)(uintptr_t)&vh, 0);
    (void)snd_call(ops, 0x4E1C8Cu, 0,
                   (int32_t)(uintptr_t)&vcx, (int32_t)(uintptr_t)&vcy);

    x0 = (int16_t)(((int32_t)(int16_t)m172_rd16(r, 0x956u) * vw) / 640);
    y0 = (int16_t)(((int32_t)(int16_t)m172_rd16(r, 0x958u) * vh) / 480);
    x1 = (int16_t)(((int32_t)(int16_t)m172_rd16(r, 0x95Cu) * vw) / 640);
    y1 = (int16_t)(((int32_t)(int16_t)m172_rd16(r, 0x95Eu) * vh) / 480);

    rw = ((int32_t)x1 - (int32_t)x0) + 1;
    if (rw < 0)
        rw = -rw;
    rh = ((int32_t)y1 - (int32_t)y0) + 1;
    if (rh < 0)
        rh = -rh;

    scale = (int16_t)(((int32_t)(int16_t)m172_rd16(r, 0x974u) * rh) / 32);
    m172_wr16(r, 0x96Cu, 0u);
    m172_wr16(r, 0x96Eu, 0u);
    (void)snd_call(ops, 0x4C5DB0u,
                   (int32_t)(uintptr_t)(r + 0x96Cu),
                   (int32_t)(uintptr_t)rot, 0);

    bg_pkt[4] = 0u; bg_pkt[5] = 0u; bg_pkt[6] = 0u; bg_pkt[7] = 0x28u;
    m172_wr16(bg_pkt, 0x08u, (uint16_t)x0);
    m172_wr16(bg_pkt, 0x0Au, (uint16_t)y0);
    m172_wr16(bg_pkt, 0x0Cu, (uint16_t)(int16_t)(x1 + 1));
    m172_wr16(bg_pkt, 0x0Eu, (uint16_t)y0);
    m172_wr16(bg_pkt, 0x10u, (uint16_t)x0);
    m172_wr16(bg_pkt, 0x12u, (uint16_t)(int16_t)(y1 + 2));
    m172_wr16(bg_pkt, 0x14u, (uint16_t)(int16_t)(x1 + 1));
    m172_wr16(bg_pkt, 0x16u, (uint16_t)(int16_t)(y1 + 2));

    if ((snd_call(ops, 0x4E729Cu, 0, 0, 0) & 0xFF) != 0) {
        if ((int8_t)r[0x976u] == 0)
            (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)bg_pkt, 0, 0);
        if ((int8_t)r[0x976u] != 2) {
            memset(&a, 0, sizeof a);
            a.eax = 4;
            a.edx = (int32_t)(int16_t)((rw / 2) + (int32_t)x0);
            a.ebx = (int32_t)(int16_t)((rh / 2) + (int32_t)y0);
            a.ecx = (int32_t)r[0x951u];
            a.stack[0] = (int32_t)r[0x952u];
            a.stack[1] = (int32_t)r[0x953u];
            a.stack[2] = (int32_t)(int16_t)((rh / 3) - 1);
            a.stack[3] = 0;
            (void)ops->call_regs(0x43E6D0u, &a);
        }
    }

    range = (snd_call(ops, 0x420254u, 3, 0, 0) != 0) ? 1500 : 1000;

    for (k = 0; k < (int32_t)(int16_t)m172_rd16(r, 0x926u); k++) {
        uint8_t *e = r + (size_t)k * 0x74u;
        int32_t rel[3], out[3];
        int32_t bx, by;
        uint16_t ek;

        rel[0] = (int32_t)m171_rd32(e, 0x18u) - (int32_t)m171_rd32(r, 0x960u);
        rel[1] = (int32_t)m171_rd32(e, 0x1Cu) - (int32_t)m171_rd32(r, 0x964u);
        rel[2] = range;
        (void)snd_call(ops, 0x4C6610u, (int32_t)(uintptr_t)rot,
                       (int32_t)(uintptr_t)rel, (int32_t)(uintptr_t)out);
        if (out[2] <= 0)
            continue;

        /* Preserve exact integer-division order: X divides by out[2] then 100;
         * Y truncates (scale / 100) BEFORE multiplying by out[1]. */
        bx = (((out[0] * (int32_t)scale) / out[2]) / 100)
             + (rw / 2) + (int32_t)x0;
        by = ((rh / 2) + (int32_t)y0)
             - ((((int32_t)scale / 100) * out[1]) / out[2]);

        if (e[0x24u] != 0u) {
            int32_t tm = (snd_call(ops, 0x4556F8u, 0, 0, 0) == 3
                          || snd_call(ops, 0x4556F8u, 0, 0, 0) == 4
                          || snd_call(ops, 0x4556F8u, 0, 0, 0) == 5);
            if (tm) {
                r[0x94Du] = 0xF8u; r[0x94Eu] = 0u; r[0x94Fu] = 0u;
            } else {
                r[0x94Du] = 0u; r[0x94Eu] = 0xF8u; r[0x94Fu] = 0u;
            }
        } else {
            int32_t tm = (snd_call(ops, 0x4556F8u, 0, 0, 0) == 3
                          || snd_call(ops, 0x4556F8u, 0, 0, 0) == 4
                          || snd_call(ops, 0x4556F8u, 0, 0, 0) == 5);
            if (tm) {
                r[0x94Du] = 0u; r[0x94Eu] = 0u; r[0x94Fu] = 0xF8u;
            } else {
                r[0x94Du] = 0xF8u; r[0x94Eu] = 0u; r[0x94Fu] = 0u;
            }
        }

        ek = m172_rd16(e, 0x16u);
        if (ek == 1u || ek == 2u) {
            if (bx > (int32_t)x0 + 3 && bx < (int32_t)x1 - 3
                && by > (int32_t)y0 + 3 && by < (int32_t)y1 - 3) {
                memset(&a, 0, sizeof a);
                a.eax = (ek == 1u) ? 2 : 3;
                a.edx = (int32_t)(int16_t)bx;
                a.ebx = (int32_t)(int16_t)by;
                a.ecx = (int32_t)r[0x94Du];
                a.stack[0] = (int32_t)r[0x94Eu];
                a.stack[1] = (int32_t)r[0x94Fu];
                a.stack[2] = (int32_t)(int16_t)m172_rd16(r, 4u);
                a.stack[3] = (int32_t)(int16_t)m172_rd16(r, 2u);
                (void)ops->call_regs(0x43E6D0u, &a);
            }
        } else if (ek == 3u) {
            int32_t lx1 = (rw / 2) + (int32_t)x0;
            int32_t ly1 = (rh / 2) + (int32_t)y0;
            int32_t lx2 = bx;
            int32_t ly2 = by;
            int32_t pad = (int32_t)(int16_t)m172_rd16(r, 4u);
            int32_t jit = (int32_t)(int16_t)m172_rd16(r, 2u);
            int32_t min_cx = (int32_t)x0 + pad * 4;
            int32_t max_cx = (int32_t)x0 + rw - pad * 4;
            int32_t min_cy = (int32_t)y0 + pad * 4;
            int32_t max_cy = (int32_t)y0 + rh - pad * 7;

            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)&lx1;
            a.edx = (int32_t)(uintptr_t)&ly1;
            a.ebx = (int32_t)(uintptr_t)&lx2;
            a.ecx = (int32_t)(uintptr_t)&ly2;
            a.stack[0] = (int32_t)x0;
            a.stack[1] = (int32_t)y0;
            a.stack[2] = (int32_t)x0 + rw;
            a.stack[3] = (int32_t)y0 + rh;
            (void)ops->call_regs(0x43B270u, &a);

            if ((int32_t)(int16_t)m172_rd16(r, 0x936u) == k) {
                if (lx2 < min_cx) lx2 = min_cx;
                if (lx2 > max_cx) lx2 = max_cx;
                if (ly2 < min_cy) ly2 = min_cy;
                if (ly2 > max_cy) ly2 = max_cy;

                memset(&a, 0, sizeof a);
                a.ecx = 0;
                a.stack[0] = 0;
                a.stack[1] = 0xF8;
                a.stack[3] = jit;
                if (lx2 == min_cx) {
                    a.eax = 7;
                    a.edx = (int32_t)(int16_t)(lx2 + 1);
                    a.ebx = (int32_t)(int16_t)ly2;
                    a.stack[2] = (int32_t)(int16_t)(pad * 4);
                } else if (lx2 == max_cx) {
                    a.eax = 8;
                    a.edx = (int32_t)(int16_t)(lx2 - 1);
                    a.ebx = (int32_t)(int16_t)ly2;
                    a.stack[2] = (int32_t)(int16_t)(pad * 4);
                } else if (ly2 == min_cy) {
                    a.eax = 6;
                    a.edx = (int32_t)(int16_t)lx2;
                    a.ebx = (int32_t)(int16_t)(ly2 + 1);
                    a.stack[2] = (int32_t)(int16_t)(pad * 4);
                } else if (ly2 == max_cy) {
                    a.eax = 5;
                    a.edx = (int32_t)(int16_t)lx2;
                    a.ebx = (int32_t)(int16_t)(ly2 - 1);
                    a.stack[2] = (int32_t)(int16_t)(pad * 4);
                } else {
                    a.eax = 3;
                    a.edx = (int32_t)(int16_t)lx2;
                    a.ebx = (int32_t)(int16_t)ly2;
                    a.stack[2] = (int32_t)(int16_t)(pad * 3);
                }
                (void)ops->call_regs(0x43E6D0u, &a);
            } else if (lx2 >= min_cx && lx2 <= max_cx
                       && ly2 >= min_cy && ly2 <= max_cy) {
                memset(&a, 0, sizeof a);
                a.eax = 3;
                a.edx = (int32_t)(int16_t)lx2;
                a.ebx = (int32_t)(int16_t)ly2;
                a.ecx = 0;
                a.stack[0] = 0;
                a.stack[1] = 0xF8;
                a.stack[2] = (int32_t)(int16_t)(pad * 3);
                a.stack[3] = jit;
                (void)ops->call_regs(0x43E6D0u, &a);
            }
        }
    }

    /* Sweep trail: 4 points, 3 line segments drawn (4th segment to center is
     * constructed on the stack in the original binary but never submitted). */
    for (i = 0; i < 4; i++) {
        int32_t ang = (int32_t)m171_rd32(r, 0x978u) + i * 0x80;
        int32_t rad = (int32_t)m171_rd32(r, 0x97Cu + (size_t)i * 4u);
        int32_t s_val = snd_call(ops, 0x4C51C4u, ang, 0, 0);
        int32_t c_val = snd_call(ops, 0x4C5230u, ang, 0, 0);
        int32_t px = (((s_val * rad) / 1000) * rw) / 8192;
        int32_t py = ((((-c_val) * rad) / 1000) * rh) / 8192;
        int32_t half_w = rw / 2;
        int32_t nhalf_w = (-rw) / 2;
        int32_t half_h = rh / 2;
        int32_t nhalf_h = (-rh) / 2;

        if (half_w <= px) px = half_w - 1;
        if (nhalf_w >= px) px = nhalf_w + 1;
        if (half_h <= py) py = half_h - 1;
        if (nhalf_h >= py) py = nhalf_h + 1;

        pt_x[i] = px + half_w + (int32_t)x0;
        pt_y[i] = py + half_h + (int32_t)y0;
    }

    line_pkt[4] = 0u; line_pkt[6] = 0u; line_pkt[7] = 0x40u;
    line_pkt[5] = 0x50u;
    m175_set_line(line_pkt, pt_x[0], pt_y[0], pt_x[1], pt_y[1]);
    (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)line_pkt, 0, 0);

    line_pkt[5] = 0x82u;
    m175_set_line(line_pkt, pt_x[1], pt_y[1], pt_x[2], pt_y[2]);
    (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)line_pkt, 0, 0);

    line_pkt[5] = 0xB4u;
    m175_set_line(line_pkt, pt_x[2], pt_y[2], pt_x[3], pt_y[3]);
    (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)line_pkt, 0, 0);

    if ((snd_call(ops, 0x4E729Cu, 0, 0, 0) & 0xFF) == 0) {
        if ((int8_t)r[0x976u] != 2) {
            memset(&a, 0, sizeof a);
            a.eax = 4;
            a.edx = (int32_t)(int16_t)((rw / 2) + (int32_t)x0);
            a.ebx = (int32_t)(int16_t)((rh / 2) + (int32_t)y0);
            a.ecx = (int32_t)r[0x951u];
            a.stack[0] = (int32_t)r[0x952u];
            a.stack[1] = (int32_t)r[0x953u];
            a.stack[2] = (int32_t)(int16_t)((rh / 3) - 1);
            a.stack[3] = 0;
            (void)ops->call_regs(0x43E6D0u, &a);
        }
        if ((int8_t)r[0x976u] == 0)
            (void)snd_call(ops, 0x4F32C4u, (int32_t)(uintptr_t)bg_pkt, 0, 0);
    }

    m172_wr16(r, 0x934u, 0u);
    m172_wr16(r, 0x936u, 0u);
    m172_wr16(r, 0x926u, 0u);
}

/* Helper for hud_overlay_screen_draw (0x43B944) player-row color selection. */
static int32_t m175_sb_row_color(uint8_t *style, int32_t slot,
                                 const ow_hud_overlay_screen_ops *ops)
{
    ow_cb_args a;
    int32_t st;

    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)style;
    a.edx = 0xDE; a.ebx = 0xDE; a.ecx = 0xDE;
    (void)ops->call_regs(0x4ED8B4u, &a);

    memset(&a, 0, sizeof a);
    a.eax = slot;
    st = ops->call_regs(0x455730u, &a);
    if (st == 0)
        return 0;
    if (st == 2) {
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)style;
        a.edx = 0x64; a.ebx = 0x64; a.ecx = 0x64;
        (void)ops->call_regs(0x4ED8B4u, &a);
        return 1;
    }

    memset(&a, 0, sizeof a);
    if (ops->call_regs(0x4556F8u, &a) == 3
        || ops->call_regs(0x4556F8u, &a) == 4
        || ops->call_regs(0x4556F8u, &a) == 5) {
        int32_t role;
        memset(&a, 0, sizeof a);
        a.eax = slot;
        role = ops->call_regs(0x455630u, &a);
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)style;
        if (role == 1) {
            a.edx = 0; a.ebx = 0; a.ecx = 0xFF;
        } else {
            a.edx = 0xFF; a.ebx = 0; a.ecx = 0;
        }
        (void)ops->call_regs(0x4ED8B4u, &a);
    } else if (ops->call_regs(0x4556F8u, &a) == 1) {
        int32_t send_id = ops->call_regs(0x4555F0u, &a);
        int32_t cur_slot;
        memset(&a, 0, sizeof a);
        a.eax = send_id;
        cur_slot = ops->call_regs(0x456FE8u, &a);
        if (cur_slot == slot) {
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = 0xFF; a.ebx = 0; a.ecx = 0;
            (void)ops->call_regs(0x4ED8B4u, &a);
        }
    }
    return 1;
}

static void m175_sb_team_draw(uint8_t *style, int32_t i, int32_t val,
                              int32_t x, int32_t y, int32_t font,
                              const ow_hud_overlay_screen_ops *ops)
{
    char num[32];
    ow_cb_args a;

    ow_itoa10(val, num);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)style;
    a.edx = (int32_t)(uintptr_t)num;
    a.ebx = x;
    a.ecx = y;
    a.stack[0] = font;
    (void)ops->call_regs(0x4ECE34u, &a);
    (void)i;
}

static void m175_sb_team_fg(uint8_t *style, int32_t i,
                            const ow_hud_overlay_screen_ops *ops)
{
    ow_cb_args a;

    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)style;
    if (i == 0) {
        a.edx = 0; a.ebx = 0; a.ecx = 0xFF;
    } else {
        a.edx = 0xFF; a.ebx = 0; a.ecx = 0;
    }
    (void)ops->call_regs(0x4ED8B4u, &a);
}

/* hud_overlay_screen_draw (0x43B944). */
void ow_hud_overlay_screen_draw(uint8_t *sb,
                                const ow_hud_overlay_screen_globals *g,
                                const ow_hud_overlay_screen_ops *ops)
{
    uint8_t *style = sb + 0x28u;
    int8_t page;
    ow_cb_args a;

    if (m171_rd32(sb, 0x0Cu) == 0u)
        return;

    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)style;
    a.edx = (int32_t)sb[0x15u];
    a.ebx = (int32_t)sb[0x16u];
    a.ecx = (int32_t)sb[0x17u];
    (void)ops->call_regs(0x4ED8B4u, &a);

    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)style;
    a.edx = (int32_t)sb[0x19u];
    a.ebx = (int32_t)sb[0x1Au];
    a.ecx = (int32_t)sb[0x1Bu];
    (void)ops->call_regs(0x4ED8C0u, &a);

    page = (int8_t)sb[0x170u];
    if (page == 0) {
        int16_t *vp;
        int32_t cw, rh, x0, y0 = 0x34;
        int32_t compact, font, team_rows = 0;
        char hdr[32], team_buf[128], num[48];
        int32_t slot, y, i;

        memset(&a, 0, sizeof a);
        vp = (int16_t *)(uintptr_t)ops->call_regs(0x4E0704u, &a);
        vp[3] = (int16_t)(((int32_t)vp[3] * 300) / 480);
        cw = ((int32_t)vp[2] * 3) / 24;
        rh = ((int32_t)vp[3] * 3) / 44;
        x0 = (int32_t)vp[2] / 8;
        if (cw <= 60 || rh <= 10) {
            compact = 1;
            font = 0;
        } else {
            compact = 0;
            font = 1;
        }

        memset(&a, 0, sizeof a);
        if (ops->call_regs(0x4555C4u, &a) <= 0)
            return;

        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)style;
        a.edx = 0xDE; a.ebx = 0xDE; a.ecx = 0;
        (void)ops->call_regs(0x4ED8B4u, &a);

        /* Column headers 0x6F54..0x6F59 */
        ops->load_string(0x6F54u, hdr, 0x14);
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)style;
        a.edx = (int32_t)(uintptr_t)hdr;
        a.ebx = compact ? (x0 + cw) : x0;
        a.ecx = y0;
        a.stack[0] = font;
        a.stack[1] = a.ebx;
        a.stack[2] = a.ebx + cw - 1;
        (void)ops->call_regs(0x4ED364u, &a);

        ops->load_string(0x6F55u, hdr, 0x14);
        if (!compact) {
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = (int32_t)(uintptr_t)hdr;
            a.ebx = x0 + cw + 5;
            a.ecx = y0;
            a.stack[0] = font;
            a.stack[1] = a.ebx;
            a.stack[2] = x0 + cw * 2 + 4;
            (void)ops->call_regs(0x4ED364u, &a);
        }

        ops->load_string(0x6F56u, hdr, 0x14);
        if (!compact) {
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = (int32_t)(uintptr_t)hdr;
            a.ebx = x0 + cw * 2 + 5;
            a.ecx = y0;
            a.stack[0] = font;
            a.stack[1] = a.ebx;
            a.stack[2] = x0 + cw * 3 + 4;
            (void)ops->call_regs(0x4ED364u, &a);
        }

        ops->load_string(0x6F57u, hdr, 0x14);
        if (!compact) {
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = (int32_t)(uintptr_t)hdr;
            a.ebx = x0 + cw * 3 + 5;
            a.ecx = y0;
            a.stack[0] = font;
            a.stack[1] = a.ebx;
            a.stack[2] = x0 + cw * 4 + 4;
            (void)ops->call_regs(0x4ED364u, &a);
        }

        ops->load_string(0x6F58u, hdr, 0x14);
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)style;
        a.edx = (int32_t)(uintptr_t)hdr;
        a.ebx = compact ? (x0 + cw * 3 + 5) : (x0 + cw * 4 + 5);
        a.ecx = y0;
        a.stack[0] = font;
        a.stack[1] = a.ebx;
        a.stack[2] = compact ? (x0 + cw * 4 + 4) : (x0 + cw * 5 + 4);
        (void)ops->call_regs(0x4ED364u, &a);

        ops->load_string(0x6F59u, hdr, 0x14);
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)style;
        a.edx = (int32_t)(uintptr_t)hdr;
        a.ebx = compact ? (x0 + cw * 4 + 5) : (x0 + cw * 5 + 5);
        a.ecx = y0;
        a.stack[0] = font;
        a.stack[1] = a.ebx;
        a.stack[2] = compact ? (x0 + cw * 5 + 4) : (x0 + cw * 6 + 4);
        (void)ops->call_regs(0x4ED364u, &a);

        /* Team summary block when net_mode in {3, 4, 5} */
        memset(&a, 0, sizeof a);
        if (ops->call_regs(0x4556F8u, &a) == 3
            || ops->call_regs(0x4556F8u, &a) == 4
            || ops->call_regs(0x4556F8u, &a) == 5) {
            team_rows = 2;

            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = 0; a.ebx = 0; a.ecx = 0xFF;
            (void)ops->call_regs(0x4ED8B4u, &a);
            memset(&a, 0, sizeof a);
            a.eax = 1;
            a.edx = (int32_t)(uintptr_t)team_buf;
            (void)ops->call_regs(0x455644u, &a);
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = (int32_t)(uintptr_t)team_buf;
            a.ebx = compact ? (x0 + cw) : x0;
            a.ecx = y0 + rh;
            a.stack[0] = font;
            (void)ops->call_regs(0x4ECE34u, &a);

            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = 0xFF; a.ebx = 0; a.ecx = 0;
            (void)ops->call_regs(0x4ED8B4u, &a);
            memset(&a, 0, sizeof a);
            a.eax = 2;
            a.edx = (int32_t)(uintptr_t)team_buf;
            (void)ops->call_regs(0x455644u, &a);
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = (int32_t)(uintptr_t)team_buf;
            a.ebx = compact ? (x0 + cw) : x0;
            a.ecx = y0 + rh * 2;
            a.stack[0] = font;
            (void)ops->call_regs(0x4ECE34u, &a);

            if (!compact) {
                for (i = 0, y = y0 + rh; i < team_rows; i++, y += rh) {
                    m175_sb_team_fg(style, i, ops);
                    memset(&a, 0, sizeof a);
                    a.eax = i;
                    m175_sb_team_draw(style, i, ops->call_regs(0x437054u, &a),
                                      x0 + cw + 5, y, font, ops);
                }
                for (i = 0, y = y0 + rh; i < team_rows; i++, y += rh) {
                    m175_sb_team_fg(style, i, ops);
                    memset(&a, 0, sizeof a);
                    a.eax = i;
                    m175_sb_team_draw(style, i, ops->call_regs(0x4370E8u, &a),
                                      x0 + cw * 2 + 5, y, font, ops);
                }
                for (i = 0, y = y0 + rh; i < team_rows; i++, y += rh) {
                    m175_sb_team_fg(style, i, ops);
                    memset(&a, 0, sizeof a);
                    a.eax = i;
                    m175_sb_team_draw(style, i, ops->call_regs(0x437120u, &a),
                                      x0 + cw * 3 + 5, y, font, ops);
                }
            }
            for (i = 0, y = y0 + rh; i < team_rows; i++, y += rh) {
                m175_sb_team_fg(style, i, ops);
                memset(&a, 0, sizeof a);
                a.eax = i;
                m175_sb_team_draw(style, i, ops->call_regs(0x436E8Cu, &a),
                                  compact ? (x0 + cw * 3 + 5) : (x0 + cw * 4 + 5),
                                  y, font, ops);
            }

            y = y0 + rh;
            for (i = 0; i < team_rows; i++, y += rh) {
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)style;
                a.edx = 0xE9; a.ebx = 0xE9; a.ecx = 0;
                (void)ops->call_regs(0x4ED8B4u, &a);
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)style;
                a.edx = (int32_t)(uintptr_t)(compact ? g->str_na_compact
                                                     : g->str_na_full);
                a.ebx = compact ? (x0 + cw * 4 + 5) : (x0 + cw * 5 + 5);
                a.ecx = y;
                a.stack[0] = font;
                (void)ops->call_regs(0x4ECE34u, &a);
            }
        }

        /* Pass 0: Player names */
        y = y0 + rh + team_rows * rh;
        for (slot = 0; slot < 8; slot++) {
            int32_t name_ptr;
            if (!m175_sb_row_color(style, slot, ops))
                continue;
            memset(&a, 0, sizeof a);
            a.eax = slot;
            name_ptr = ops->call_regs(0x4555DCu, &a);
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = name_ptr;
            a.ebx = compact ? (x0 + cw) : x0;
            a.ecx = y;
            a.stack[0] = font;
            a.stack[1] = a.ebx;
            a.stack[2] = a.ebx + cw - 1;
            (void)ops->call_regs(0x4ED364u, &a);
            y += rh;
        }

        /* Pass 1..3: Kills, Deaths, Suicides (!compact only) */
        if (!compact) {
            y = y0 + rh + team_rows * rh;
            for (slot = 0; slot < 8; slot++) {
                int32_t v;
                if (!m175_sb_row_color(style, slot, ops))
                    continue;
                memset(&a, 0, sizeof a);
                a.eax = slot;
                v = ops->call_regs(0x436D70u, &a);
                ow_itoa10(v, num);
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)style;
                a.edx = (int32_t)(uintptr_t)num;
                a.ebx = x0 + cw + 5;
                a.ecx = y;
                a.stack[0] = font;
                (void)ops->call_regs(0x4ECE34u, &a);
                y += rh;
            }

            y = y0 + rh + team_rows * rh;
            for (slot = 0; slot < 8; slot++) {
                int32_t v;
                if (!m175_sb_row_color(style, slot, ops))
                    continue;
                memset(&a, 0, sizeof a);
                a.eax = slot;
                v = ops->call_regs(0x436D84u, &a);
                ow_itoa10(v, num);
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)style;
                a.edx = (int32_t)(uintptr_t)num;
                a.ebx = x0 + cw * 2 + 5;
                a.ecx = y;
                a.stack[0] = font;
                (void)ops->call_regs(0x4ECE34u, &a);
                y += rh;
            }

            y = y0 + rh + team_rows * rh;
            for (slot = 0; slot < 8; slot++) {
                int32_t v;
                if (!m175_sb_row_color(style, slot, ops))
                    continue;
                memset(&a, 0, sizeof a);
                a.eax = slot;
                v = ops->call_regs(0x436E08u, &a);
                ow_itoa10(v, num);
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)style;
                a.edx = (int32_t)(uintptr_t)num;
                a.ebx = x0 + cw * 3 + 5;
                a.ecx = y;
                a.stack[0] = font;
                (void)ops->call_regs(0x4ECE34u, &a);
                y += rh;
            }
        }

        /* Pass 4: Score (always) */
        y = y0 + rh + team_rows * rh;
        for (slot = 0; slot < 8; slot++) {
            int32_t v;
            if (!m175_sb_row_color(style, slot, ops))
                continue;
            memset(&a, 0, sizeof a);
            a.eax = slot;
            v = ops->call_regs(0x436BECu, &a);
            ow_itoa10(v, num);
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = (int32_t)(uintptr_t)num;
            a.ebx = compact ? (x0 + cw * 3 + 5) : (x0 + cw * 4 + 5);
            a.ecx = y;
            a.stack[0] = font;
            (void)ops->call_regs(0x4ECE34u, &a);
            y += rh;
        }

        /* Pass 5: Ping quality string (always) */
        y = y0 + rh + team_rows * rh;
        for (slot = 0; slot < 8; slot++) {
            int32_t ping;
            uint32_t sid;
            if (!m175_sb_row_color(style, slot, ops))
                continue;
            memset(&a, 0, sizeof a);
            a.eax = slot;
            ping = ops->call_regs(0x457478u, &a);
            if (ping > 700)
                sid = 0x9Au;
            else if (ping > 400)
                sid = 0x99u;
            else
                sid = 0x98u;
            ops->load_string(sid, num, 0x28);
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = (int32_t)(uintptr_t)num;
            a.ebx = compact ? (x0 + cw * 4 + 5) : (x0 + cw * 5 + 5);
            a.ecx = y;
            a.stack[0] = font;
            (void)ops->call_regs(0x4ECE34u, &a);
            y += rh;
        }
    } else if (page >= 1 && page <= 5) {
        int32_t p = (int32_t)page - 1;
        int16_t *vp;
        int32_t rh, c1, c2, k, y;
        char buf[128];

        memset(&a, 0, sizeof a);
        vp = (int16_t *)(uintptr_t)ops->call_regs(0x4E0704u, &a);
        vp[3] = (int16_t)(((int32_t)vp[3] * 300) / 480);
        rh = (int32_t)vp[3] / 13;
        c1 = ((int32_t)vp[2] * 168) / 320;
        c2 = c1 + (((int32_t)vp[2] * 76) / 320);

        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)style;
        a.edx = 0xDE; a.ebx = 0xDE; a.ecx = 0;
        (void)ops->call_regs(0x4ED8B4u, &a);

        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)style;
        a.edx = (int32_t)(uintptr_t)g->help_hdr[p][0];
        a.ebx = 0; a.ecx = 0x34; a.stack[0] = 0;
        (void)ops->call_regs(0x4ECE34u, &a);

        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)style;
        a.edx = (int32_t)(uintptr_t)g->help_hdr[p][1];
        a.ebx = c1; a.ecx = 0x34; a.stack[0] = 0;
        (void)ops->call_regs(0x4ECE34u, &a);

        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)style;
        a.edx = (int32_t)(uintptr_t)g->help_hdr[p][2];
        a.ebx = c2; a.ecx = 0x34; a.stack[0] = 0;
        (void)ops->call_regs(0x4ECE34u, &a);

        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)style;
        a.edx = 0xDE; a.ebx = 0xDE; a.ecx = 0xDE;
        (void)ops->call_regs(0x4ED8B4u, &a);

        y = 0x34 + rh;
        for (k = 0; k < 12; k++, y += rh) {
            uint32_t act = (uint32_t)(0x22 + p * 12 + k);
            uint32_t sid = (uint32_t)(0xDD + p * 12 + k);
            int32_t key;

            ops->load_string(sid, buf, 0x80);
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = (int32_t)(uintptr_t)buf;
            a.ebx = 0; a.ecx = y; a.stack[0] = 0;
            (void)ops->call_regs(0x4ECE34u, &a);

            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(act & 0xFFu);
            a.edx = 0;
            key = (ops->call_regs(0x4F36FCu, &a) & 0xFF) + 0x1F4;
            ops->load_string((uint32_t)key, buf, 0x80);
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = (int32_t)(uintptr_t)buf;
            a.ebx = c1; a.ecx = y; a.stack[0] = 0;
            (void)ops->call_regs(0x4ECE34u, &a);

            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(act & 0xFFu);
            a.edx = 1;
            key = (ops->call_regs(0x4F36FCu, &a) & 0xFF) + 0x1F4;
            ops->load_string((uint32_t)key, buf, 0x80);
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)style;
            a.edx = (int32_t)(uintptr_t)buf;
            a.ebx = c2; a.ecx = y; a.stack[0] = 0;
            (void)ops->call_regs(0x4ECE34u, &a);
        }
    } else if (page == 6) {
        memset(&a, 0, sizeof a);
        (void)ops->call_regs(0x47AE88u, &a);
    }
}

static void m175_vcall_sub(uint8_t *sub, ow_hud_sub_draw_fn call_sub)
{
    uint32_t vt = m171_rd32(sub, 0x10u);
    uint32_t fn = m171_rd32((const uint8_t *)(uintptr_t)vt, 0x0Cu);
    call_sub(fn, (uint32_t)(uintptr_t)sub, vt);
}

/* hud_finish_inner (0x4424E0). */
void ow_hud_finish_inner(uint8_t *hud, ow_hud_sub_draw_fn call_sub,
                         const ow_sound_ops *ops)
{
    int i;

    if ((int8_t)hud[1] == 1) {
        if ((snd_call(ops, 0x4E729Cu, 0, 0, 0) & 0xFF) != 0) {
            m175_vcall_sub(hud + 0x1824u, call_sub);
            m175_vcall_sub(hud + 0x1864u, call_sub);
            m175_vcall_sub(hud + 0x18A4u, call_sub);
        }
        if ((snd_call(ops, 0x455578u, 0, 0, 0) & 0xFF) == 0
            || snd_call(ops, 0x4557FCu, 0, 0, 0) != 0)
            (void)snd_call(ops, 0x43F438u, (int32_t)(uintptr_t)(hud + 0xAC8u),
                           0, 0);
        (void)snd_call(ops, 0x43EE14u, (int32_t)(uintptr_t)(hud + 0x17Cu),
                       0, 0);
        (void)snd_call(ops, 0x43E1F4u, (int32_t)(uintptr_t)(hud + 0x3308u),
                       0, 0);
        (void)snd_call(ops, 0x43E30Cu, (int32_t)(uintptr_t)(hud + 0x1624u),
                       0, 0);
        (void)snd_call(ops, 0x43E30Cu, (int32_t)(uintptr_t)(hud + 0x1654u),
                       0, 0);
        (void)snd_call(ops, 0x43E30Cu, (int32_t)(uintptr_t)(hud + 0x1684u),
                       0, 0);
        (void)snd_call(ops, 0x43E30Cu, (int32_t)(uintptr_t)(hud + 0x16B4u),
                       0, 0);
        (void)snd_call(ops, 0x43E30Cu, (int32_t)(uintptr_t)(hud + 0x15F4u),
                       0, 0);
        (void)snd_call(ops, 0x43DABCu, (int32_t)(uintptr_t)(hud + 0x20A8u),
                       0, 0);
        if ((snd_call(ops, 0x455578u, 0, 0, 0) & 0xFF) == 0
            || snd_call(ops, 0x4557ECu, 0, 0, 0) != 0)
            (void)snd_call(ops, 0x43F878u, (int32_t)(uintptr_t)(hud + 0x33ACu),
                           0, 0);
        for (i = 0; i < 6; i++)
            m175_vcall_sub(hud + 0x24C8u + (size_t)i * 0x5Cu, call_sub);
        if ((snd_call(ops, 0x4E729Cu, 0, 0, 0) & 0xFF) == 0) {
            m175_vcall_sub(hud + 0x1824u, call_sub);
            m175_vcall_sub(hud + 0x1864u, call_sub);
            m175_vcall_sub(hud + 0x18A4u, call_sub);
        }
    } else {
        (void)snd_call(ops, 0x43EE14u, (int32_t)(uintptr_t)(hud + 0x17Cu),
                       0, 0);
        (void)snd_call(ops, 0x43E30Cu, (int32_t)(uintptr_t)(hud + 0x1624u),
                       0, 0);
        (void)snd_call(ops, 0x43E30Cu, (int32_t)(uintptr_t)(hud + 0x15F4u),
                       0, 0);
        if ((snd_call(ops, 0x455578u, 0, 0, 0) & 0xFF) == 0
            || snd_call(ops, 0x4557ECu, 0, 0, 0) != 0)
            (void)snd_call(ops, 0x43F878u, (int32_t)(uintptr_t)(hud + 0x33ACu),
                           0, 0);
    }
}

/* hud_draw_inner (0x441E48). */
void ow_hud_draw_inner(uint8_t *hud, ow_hud_sub_draw_fn call_sub,
                       ow_lstrcpy_a_fn lstrcpy_a, const ow_sound_ops *ops)
{
    static const uint16_t slot_x[6][2] = {
        { 0x00B5u, 0x00DDu }, { 0x00E6u, 0x010Eu }, { 0x0116u, 0x013Eu },
        { 0x0146u, 0x016Eu }, { 0x0176u, 0x019Eu }, { 0x01A5u, 0x01CDu }
    };
    int i;

    (void)snd_call(ops, 0x43D9D8u, (int32_t)(uintptr_t)(hud + 0x1A9Cu), 0, 0);
    (void)snd_call(ops, 0x43D9D8u, (int32_t)(uintptr_t)(hud + 0x1CA0u), 0, 0);
    (void)snd_call(ops, 0x43D9D8u, (int32_t)(uintptr_t)(hud + 0x1EA4u), 0, 0);
    if ((snd_call(ops, 0x455578u, 0, 0, 0) & 0xFF) == 0
        || snd_call(ops, 0x4557FCu, 0, 0, 0) != 0)
        (void)snd_call(ops, 0x43F438u, (int32_t)(uintptr_t)(hud + 0xAC8u),
                       0, 0);
    (void)snd_call(ops, 0x43B944u, (int32_t)(uintptr_t)(hud + 8u), 0, 0);

    if (snd_call(ops, 0x420254u, 0x0C, 0, 0) != 0) {
        char fps_buf[24];
        int32_t fps = snd_call(ops, 0x4CC524u, 0, 0, 0);
        ow_itoa10(fps, fps_buf);
        (void)lstrcpy_a((char *)(hud + 0x22D4u), fps_buf);
        (void)snd_call(ops, 0x43D9D8u, (int32_t)(uintptr_t)(hud + 0x22ACu),
                       0, 0);
    }

    if ((int8_t)hud[1] == 1) {
        for (i = 0; i < 6; i++) {
            uint8_t *p = hud + 0x26F0u + (size_t)i * 0x204u;
            m172_wr16(p, 0x1Eu, slot_x[i][0]);
            m172_wr16(p, 0x20u, 0x01A7u);
            m172_wr16(p, 0x24u, slot_x[i][1]);
            m172_wr16(p, 0x26u, 0x01CBu);
        }
        for (i = 0; i < 6; i++)
            m175_vcall_sub(hud + 0x26F0u + (size_t)i * 0x204u, call_sub);
    } else {
        m171_wr32(hud, 0x22A4u, 4u);
        for (i = 0; i < 6; i++) {
            uint8_t *wslot = hud + 0x24C8u + (size_t)i * 0x5Cu;
            if ((int16_t)m172_rd16(wslot, 0x14u) == 1) {
                uint8_t *p = hud + 0x26F0u + (size_t)i * 0x204u;
                m172_wr16(p, 0x1Eu, 0x01B8u);
                m172_wr16(p, 0x20u, 0x01CAu);
                m172_wr16(p, 0x24u, 0x01D6u);
                m172_wr16(p, 0x26u, 0x01DCu);
                m171_wr32(p, 0x1FCu, 4u);
                m175_vcall_sub(p, call_sub);
            }
        }
    }

    (void)snd_call(ops, 0x43DC14u, (int32_t)(uintptr_t)(hud + 0x20A8u), 0, 0);
}

/* hud_prepare_inner (0x442030). */
void ow_hud_prepare_inner(uint8_t *hud, const ow_hud_prepare_globals *g,
                          const ow_view_setup_4e1498_ops *ops)
{
    static const int32_t s6_hud0[6] = {
        0, 0, 0x3F800000, 0x3F577778, 0x46, 0x23
    };
    static const int32_t s6_full0[6] = {
        0, 0, 0x3F800000, 0x3F800000, 0x46, 0x23
    };
    static const int32_t s6_v1[6] = {
        0, 0x3F3BBBBC, 0x3F800000, 0x3E888889, 0x46, 0x23
    };
    ow_cb_args a;
    uint8_t *sb = hud + 8u;
    uint8_t *radar = hud + 0x33ACu;

    /* 1. Action 0x59: HUD toggle */
    memset(&a, 0, sizeof a);
    a.eax = 0x59; a.edx = 0;
    if ((ops->call_regs(0x4CDC84u, &a) & 0xFF) != 0 && *g->latch_hud == 0) {
        int8_t mode = (int8_t)(-(int8_t)hud[1]);
        hud[1] = (uint8_t)mode;
        *g->latch_hud = 1;
        if (mode == 1) {
            if ((int8_t)hud[2] != 0) {
                hud[2] = 0u;
                m172_wr16(radar, 0x956u, 0x0027u);
                m172_wr16(radar, 0x958u, 0x018Bu);
                m172_wr16(radar, 0x95Cu, 0x0065u);
                m172_wr16(radar, 0x95Eu, 0x01C7u);
                radar[0x976u] = 0u;
            }
            (void)ops->call_eax_stack6(0x4E1498u, 0, s6_hud0);
            (void)ops->call_eax_stack6(0x4E1498u, 1, s6_v1);
            memset(&a, 0, sizeof a);
            a.eax = 3;
            (void)ops->call_regs(0x47AC64u, &a);
        } else {
            (void)ops->call_eax_stack6(0x4E1498u, 0, s6_full0);
            (void)ops->call_eax_stack6(0x4E1498u, 1, s6_v1);
        }
    } else {
        memset(&a, 0, sizeof a);
        a.eax = 0x59; a.edx = 0;
        if ((ops->call_regs(0x4CDC84u, &a) & 0xFF) == 0)
            *g->latch_hud = 0;
    }

    /* 2. Action 0x57: radar size cycle (when HUD minimized) */
    memset(&a, 0, sizeof a);
    a.eax = 0x57; a.edx = 0;
    if ((ops->call_regs(0x4CDC84u, &a) & 0xFF) != 0 && *g->latch_radar == 0) {
        *g->latch_radar = 1;
        if ((int8_t)hud[1] == -1) {
            int8_t rmode = (int8_t)((int8_t)hud[2] + 1);
            hud[2] = (uint8_t)rmode;
            if (rmode > 2)
                hud[2] = 0u;
            switch (hud[2]) {
            case 0u:
                m172_wr16(radar, 0x958u, 0x018Bu);
                m172_wr16(radar, 0x95Cu, 0x0065u);
                m172_wr16(radar, 0x95Eu, 0x01C7u);
                m172_wr16(radar, 0x956u, 0x0027u);
                radar[0x976u] = 0u;
                break;
            case 1u:
                m172_wr16(radar, 0x958u, 0x0131u);
                m172_wr16(radar, 0x95Cu, 0x00BDu);
                m172_wr16(radar, 0x95Eu, 0x01C7u);
                m172_wr16(radar, 0x956u, 0x0027u);
                radar[0x976u] = 0u;
                break;
            case 2u: {
                int32_t cx = 0, cy = 0, vw = 0, vh = 0;
                memset(&a, 0, sizeof a);
                a.eax = 0;
                a.edx = (int32_t)(uintptr_t)&cx;
                a.ebx = (int32_t)(uintptr_t)&cy;
                (void)ops->call_regs(0x4E1C8Cu, &a);
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)&vw;
                a.edx = (int32_t)(uintptr_t)&vh;
                (void)ops->call_regs(0x4E06D4u, &a);
                m172_wr16(radar, 0x956u, 0x00AAu);
                m172_wr16(radar, 0x958u, 0x005Au);
                m172_wr16(radar, 0x95Cu, 0x01D5u);
                m172_wr16(radar, 0x95Eu, 0x0185u);
                radar[0x976u] = 1u;
                break;
            }
            default:
                break;
            }
        }
    } else {
        memset(&a, 0, sizeof a);
        a.eax = 0x57; a.edx = 0;
        if ((ops->call_regs(0x4CDC84u, &a) & 0xFF) == 0)
            *g->latch_radar = 0;
    }

    /* 3. Action 0x5C: MP scoreboard toggle */
    memset(&a, 0, sizeof a);
    a.eax = 0x5C; a.edx = 0;
    if ((ops->call_regs(0x4CDC84u, &a) & 0xFF) != 0 && *g->latch_sb == 0
        && (ops->call_regs(0x455578u, &a) & 0xFF) != 0) {
        *g->latch_sb = 1;
        memset(&a, 0, sizeof a);
        (void)ops->call_regs(0x4375ACu, &a);
        if ((int8_t)sb[0x170u] == 0) {
            m171_wr32(sb, 0x0Cu, 0u);
            sb[0x170u] = 0xFFu;
        } else {
            sb[0x170u] = 0u;
            m171_wr32(sb, 0x0Cu, 1u);
        }
    } else {
        memset(&a, 0, sizeof a);
        a.eax = 0x5C; a.edx = 0;
        if ((ops->call_regs(0x4CDC84u, &a) & 0xFF) == 0)
            *g->latch_sb = 0;
    }

    /* 4. Action 0x5A: objectives page 6 toggle */
    memset(&a, 0, sizeof a);
    a.eax = 0x5A; a.edx = 0;
    if ((ops->call_regs(0x4CDC84u, &a) & 0xFF) != 0 && *g->latch_obj == 0) {
        *g->latch_obj = 1;
        memset(&a, 0, sizeof a);
        (void)ops->call_regs(0x4375ACu, &a);
        if ((int8_t)sb[0x170u] == 6) {
            m171_wr32(sb, 0x0Cu, 0u);
            sb[0x170u] = 0xFFu;
        } else {
            m171_wr32(sb, 0x0Cu, 1u);
            sb[0x170u] = 6u;
        }
    } else {
        memset(&a, 0, sizeof a);
        a.eax = 0x5A; a.edx = 0;
        if ((ops->call_regs(0x4CDC84u, &a) & 0xFF) == 0)
            *g->latch_obj = 0;
    }

    /* 5. Action 0x62: close overlay */
    memset(&a, 0, sizeof a);
    a.eax = 0x62; a.edx = 0;
    if ((ops->call_regs(0x4CDC84u, &a) & 0xFF) != 0 && *g->latch_close == 0) {
        m171_wr32(sb, 0x0Cu, 0u);
        *g->latch_close = 1;
        sb[0x170u] = 0xFFu;
    } else {
        memset(&a, 0, sizeof a);
        a.eax = 0x62; a.edx = 0;
        if ((ops->call_regs(0x4CDC84u, &a) & 0xFF) == 0)
            *g->latch_close = 0;
    }

    /* 6. Action 0x0B: cycle help pages 1..5 (preserving page 6 -> 1 -> 2 quirk) */
    memset(&a, 0, sizeof a);
    a.eax = 0x0B; a.edx = 0;
    if ((ops->call_regs(0x4CDC84u, &a) & 0xFF) != 0 && *g->latch_help == 0) {
        int8_t cur;
        *g->latch_help = 1;
        memset(&a, 0, sizeof a);
        (void)ops->call_regs(0x4375ACu, &a);
        if ((int8_t)sb[0x170u] > 5) {
            m171_wr32(sb, 0x0Cu, 1u);
            sb[0x170u] = 1u;
        }
        cur = (int8_t)sb[0x170u];
        if (cur == 5) {
            m171_wr32(sb, 0x0Cu, 0u);
            sb[0x170u] = 0xFFu;
        } else if (cur >= 1) {
            m171_wr32(sb, 0x0Cu, 1u);
            sb[0x170u] = (uint8_t)(cur + 1);
        } else {
            sb[0x170u] = 1u;
            m171_wr32(sb, 0x0Cu, 1u);
        }
    } else {
        memset(&a, 0, sizeof a);
        a.eax = 0x0B; a.edx = 0;
        if ((ops->call_regs(0x4CDC84u, &a) & 0xFF) == 0)
            *g->latch_help = 0;
    }

    /* 7. Auto-minimize below 512x384 */
    memset(&a, 0, sizeof a);
    if (ops->call_regs(0x4E72D4u, &a) < 0x180
        || ops->call_regs(0x4E72C8u, &a) < 0x200) {
        if ((int8_t)hud[1] != -1) {
            hud[1] = 0xFFu;
            (void)ops->call_eax_stack6(0x4E1498u, 0, s6_full0);
            (void)ops->call_eax_stack6(0x4E1498u, 1, s6_v1);
        }
    }
}

/* hud_stat_update (0x441754). */
void ow_hud_stat_update(uint8_t *hud, int32_t kind, int32_t val, int32_t sel,
                        ow_lstrcpy_a_fn lstrcpy_a, const ow_sound_ops *ops)
{
    uint16_t k = (uint16_t)((uint32_t)kind - 1u);
    int16_t v = (int16_t)val;
    int8_t s = (int8_t)sel;

    if (k > 0x0Bu)
        return;

    switch (k) {
    case 0: /* kind == 1: armor bar + damage icon */
        m172_wr16(hud, 0x1650u, (uint16_t)v);
        (void)snd_call(ops, 0x43E0ECu,
                       (int32_t)(uintptr_t)(hud + 0x3308u), (int32_t)v, 0);
        break;
    case 1: /* kind == 2: no-op */
        break;
    case 2:
    case 3:
    case 4:
    case 5:
    case 6:
    case 7: { /* kind == 3..8: weapon slots 0..5 */
        uint8_t *slot = hud + 0x24C8u + (size_t)(k - 2u) * 0x5Cu;
        const uint8_t *str;
        const uint8_t *fa;
        const uint8_t *fb;

        if (v < 0 || v >= 0x14) {
            str = hud + 0x4058u;
            fa = hud + 0x1A8Cu;
            fb = hud + 0x1A94u;
        } else {
            str = hud + 0x3D38u + (size_t)v * 40u;
            fa = hud + 0x194Cu + (size_t)v * 16u;
            fb = fa + 8u;
        }
        (void)lstrcpy_a((char *)(hud + 0x20D0u), (const char *)str);
        (void)snd_call(ops, 0x43DF34u,
                       (int32_t)(uintptr_t)slot,
                       (int32_t)(uintptr_t)fa,
                       (int32_t)(uintptr_t)fb);
        if ((int32_t)(int16_t)m172_rd16(slot, 0x14u) != (int32_t)s) {
            int i;
            uint8_t *q = hud + 0x20A8u;
            m171_wr32(slot, 0x58u, 4u);
            m172_wr16(slot, 0x14u, (uint16_t)(int16_t)s);
            for (i = 0; i < 6; i++) {
                uint8_t *p = hud + 0x26F0u + (size_t)i * 0x204u;
                if (m171_rd32(p, 0x1FCu) == 0u)
                    m171_wr32(p, 0x200u, 1u);
                m171_wr32(p, 0x1FCu, 5u);
            }
            if (m171_rd32(q, 0x1FCu) == 0u)
                m171_wr32(q, 0x200u, 1u);
            m171_wr32(q, 0x1FCu, 5u);
        }
        break;
    }
    case 8:  /* kind == 9 */
        m172_wr16(hud, 0x1680u, (uint16_t)v);
        break;
    case 9:  /* kind == 10 */
        m172_wr16(hud, 0x1620u, (uint16_t)v);
        break;
    case 10: /* kind == 11 */
        m172_wr16(hud, 0x16E0u, (uint16_t)v);
        break;
    case 11: /* kind == 12 */
        m172_wr16(hud, 0x16B0u, (uint16_t)v);
        break;
    default:
        break;
    }
}

/* batch 176: all 3 mission-active audio loops + transitive closure (29 hooks
 * including ow_crt_strstr in crt.c). */

static int32_t snd_call4(const ow_sound_ops *ops, uint32_t va,
                         int32_t eax, int32_t edx, int32_t ebx, int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return ops->call_regs(va, &a);
}

static uint8_t *a176_ptr(const ow_audio_state *s, uint32_t va)
{
    return s->audio_base + (size_t)(va - 0x00F89C3Cu);
}

static uint8_t a176_rd8(const ow_audio_state *s, uint32_t va)
{
    return *a176_ptr(s, va);
}

static int32_t a176_rds8(const ow_audio_state *s, uint32_t va)
{
    return (int32_t)(int8_t)(*a176_ptr(s, va));
}

static void a176_wr8(const ow_audio_state *s, uint32_t va, uint8_t v)
{
    *a176_ptr(s, va) = v;
}

static int32_t a176_rds16(const ow_audio_state *s, uint32_t va)
{
    return (int32_t)(int16_t)m172_rd16(a176_ptr(s, va), 0u);
}

static void a176_wr16(const ow_audio_state *s, uint32_t va, uint16_t v)
{
    m172_wr16(a176_ptr(s, va), 0u, v);
}

static uint32_t a176_rd32(const ow_audio_state *s, uint32_t va)
{
    return m171_rd32(a176_ptr(s, va), 0u);
}

static int32_t a176_rds32(const ow_audio_state *s, uint32_t va)
{
    return (int32_t)m171_rd32(a176_ptr(s, va), 0u);
}

static void a176_wr32(const ow_audio_state *s, uint32_t va, uint32_t v)
{
    m171_wr32(a176_ptr(s, va), 0u, v);
}

static uint8_t *d176_ptr(const ow_audio_state *s, uint32_t va)
{
    return s->dgroup_52bbe0 + (size_t)(va - 0x0052BBE0u);
}

static uint8_t d176_rd8(const ow_audio_state *s, uint32_t va)
{
    return *d176_ptr(s, va);
}

static int32_t d176_rds8(const ow_audio_state *s, uint32_t va)
{
    return (int32_t)(int8_t)(*d176_ptr(s, va));
}

static void d176_wr8(const ow_audio_state *s, uint32_t va, uint8_t v)
{
    *d176_ptr(s, va) = v;
}

static int32_t d176_rds32(const ow_audio_state *s, uint32_t va)
{
    return (int32_t)m171_rd32(d176_ptr(s, va), 0u);
}

static void d176_wr32(const ow_audio_state *s, uint32_t va, uint32_t v)
{
    m171_wr32(d176_ptr(s, va), 0u, v);
}

static void req176_set_pos(uint8_t *req, const void *vec3_src)
{
    uint8_t *dst = req + 0xD4u;
    memcpy(dst, vec3_src, 12u);
    m171_wr32(req, 0x28u, (uint32_t)(uintptr_t)dst);
}

static void req176_stop_if_active(const ow_audio_state *s,
                                  const ow_sound_ops *ops)
{
    if (snd_call(ops, 0x4D03CCu, *s->snd_dev, 0, 0) != 0) {
        int32_t sid = (int32_t)m171_rd32(s->snd_req_fa265c, 0u);
        if (sid != -1)
            (void)snd_call(ops, 0x4CD044u, sid, 0, 0);
    }
}

static uint32_t pack_tmsf_4b5c9c(int8_t t, int8_t m, int8_t sec, int8_t f)
{
    uint32_t hi = ((((uint32_t)(int32_t)f & 0xFFFFu) << 8)
                   | ((uint32_t)(int32_t)sec & 0xFFu)) << 16;
    uint32_t lo = ((uint32_t)(uint16_t)(int16_t)m << 8)
                  | ((uint32_t)(int32_t)t & 0xFFu);
    return hi | lo;
}

/* Group F: Win32 mixer helpers (0x4FF408, 0x4FF604, 0x4FFC50). */

void ow_mixer_set_cd_volume(uint8_t *mixer, uint32_t vol,
                            const int32_t *dev_count_13fafac,
                            uint32_t *preset2_52d4f4,
                            const ow_sound_ops *ops)
{
    int32_t i = 0;
    while (i < *dev_count_13fafac) {
        preset2_52d4f4[(size_t)i * 5u + 2u] = vol;
        (void)snd_call(ops, 0x4FF604u, (int32_t)(uintptr_t)mixer, 2, 0);
        i++;
    }
}

static void mixer_apply_tone_176(uint8_t *mixer, uint32_t ctrl_type,
                                 uint32_t val, const ow_mixer_ops *mops)
{
    uint8_t mxl[0xA8];
    uint8_t mc[0x94];
    uint8_t mxlc[0x18];
    uint8_t mcd[0x18];
    uint32_t vals[2];
    uint32_t dev_id = m171_rd32(mixer, 8u);

    memset(mxl, 0, sizeof mxl);
    memset(mc, 0, sizeof mc);
    memset(mxlc, 0, sizeof mxlc);
    memset(mcd, 0, sizeof mcd);

    m171_wr32(mxl, 0x00u, 0xA8u);
    m171_wr32(mxl, 0x18u, 4u); /* MIXERLINE_COMPONENTTYPE_DST_SPEAKERS */
    if (mops->get_line_info(dev_id, mxl, 3u) != 0u) {
        m171_wr32(mixer, 4u, 0u);
        return;
    }

    m171_wr32(mxlc, 0x00u, 0x18u);
    m171_wr32(mxlc, 0x04u, m171_rd32(mxl, 0x0Cu));
    m171_wr32(mxlc, 0x08u, ctrl_type);
    m171_wr32(mxlc, 0x0Cu, m171_rd32(mxl, 0x24u));
    m171_wr32(mxlc, 0x10u, 0x94u);
    m171_wr32(mxlc, 0x14u, (uint32_t)(uintptr_t)mc);
    if (mops->get_line_controls(dev_id, mxlc, 2u) != 0u) {
        m171_wr32(mixer, 4u, 0u);
        return;
    }

    vals[0] = val;
    vals[1] = val;
    m171_wr32(mcd, 0x00u, 0x18u);
    m171_wr32(mcd, 0x04u, m171_rd32(mc, 0x04u));
    m171_wr32(mcd, 0x08u, m171_rd32(mxl, 0x1Cu));
    m171_wr32(mcd, 0x0Cu, 0u);
    m171_wr32(mcd, 0x10u, 4u);
    m171_wr32(mcd, 0x14u, (uint32_t)(uintptr_t)vals);
    (void)mops->set_control_details(dev_id, mcd, 0u);
}

void ow_mixer_apply_preset(uint8_t *mixer, uint32_t preset,
                           const ow_mixer_preset_tables *t,
                           const ow_mixer_ops *mops,
                           const ow_sound_ops *ops)
{
    uint32_t p[5];
    memset(p, 0, sizeof p);
    if (preset <= 3u) {
        uint32_t dev_id = m171_rd32(mixer, 8u);
        memcpy(p, t->presets[preset] + (size_t)dev_id * 5u, sizeof p);
    }
    (void)snd_call(ops, 0x4FFC50u, (int32_t)(uintptr_t)mixer, 0x4, (int32_t)p[0]);
    (void)snd_call(ops, 0x4FFC50u, (int32_t)(uintptr_t)mixer, 0x1005, (int32_t)p[2]);
    (void)snd_call(ops, 0x4FFC50u, (int32_t)(uintptr_t)mixer, 0x1008, (int32_t)p[1]);
    if (m171_rd32(mixer, 4u) == 0u)
        return;
    mixer_apply_tone_176(mixer, 0x50030002u, p[3], mops);
    if (m171_rd32(mixer, 4u) == 0u)
        return;
    mixer_apply_tone_176(mixer, 0x50030003u, p[4], mops);
}

void ow_mixer_set_line_volume(uint8_t *mixer, uint32_t comp_type, uint32_t vol,
                              const char *str_cd_524cdb,
                              const ow_mixer_ops *mops,
                              const ow_sound_ops *ops)
{
    uint8_t mxl[0xA8];
    uint8_t mc[0x94];
    uint8_t mxlc[0x18];
    uint8_t mcd[0x18];
    uint32_t vals[2];
    uint32_t dev_id = m171_rd32(mixer, 8u);

    memset(mxl, 0, sizeof mxl);
    memset(mc, 0, sizeof mc);
    memset(mxlc, 0, sizeof mxlc);
    memset(mcd, 0, sizeof mcd);

    m171_wr32(mxl, 0x00u, 0xA8u);
    m171_wr32(mxl, 0x18u, comp_type);
    if (mops->get_line_info(dev_id, mxl, 3u) != 0u && comp_type == 0x1005u) {
        int32_t n = (int32_t)mops->aux_get_num_devs();
        while (n > 0) {
            n--;
            m171_wr32(mxl, 0x00u, 0xA8u);
            (void)mops->get_line_info((uint32_t)n, mxl, 0x50000000u);
            if (snd_call(ops, 0x513A7Cu,
                         (int32_t)(uintptr_t)(mxl + 0x38u),
                         (int32_t)(uintptr_t)str_cd_524cdb, 0) != 0)
                break;
        }
    }

    m171_wr32(mxlc, 0x00u, 0x18u);
    m171_wr32(mxlc, 0x04u, m171_rd32(mxl, 0x0Cu));
    m171_wr32(mxlc, 0x08u, 0x50030001u); /* MIXERCONTROL_CONTROLTYPE_VOLUME */
    m171_wr32(mxlc, 0x0Cu, m171_rd32(mxl, 0x24u));
    m171_wr32(mxlc, 0x10u, 0x94u);
    m171_wr32(mxlc, 0x14u, (uint32_t)(uintptr_t)mc);
    (void)mops->get_line_controls(dev_id, mxlc, 2u);

    vals[0] = vol;
    vals[1] = vol;
    m171_wr32(mcd, 0x00u, 0x18u);
    m171_wr32(mcd, 0x04u, m171_rd32(mc, 0x04u));
    m171_wr32(mcd, 0x08u, m171_rd32(mxl, 0x1Cu));
    m171_wr32(mcd, 0x0Cu, 0u);
    m171_wr32(mcd, 0x10u, 4u);
    m171_wr32(mcd, 0x14u, (uint32_t)(uintptr_t)vals);
    (void)mops->set_control_details(dev_id, mcd, 0u);
}

/* Group E: CD / MCI / timer helpers (0x4F8478, 0x4F84F8, 0x4F8654,
 * 0x4F966C, 0x4F968C, 0x4F96B4, 0x4CC564). */

int32_t ow_cd_set_play_range(uint8_t *cd_obj, uint32_t from, uint32_t to)
{
    if (m171_rd32(cd_obj, 0x24u) == 0u)
        return 0;
    m171_wr32(cd_obj, 0x14u, to);
    m171_wr32(cd_obj, 0x10u, from);
    if (from != 0u && m171_rd32(cd_obj, 0x24u) != 0u) {
        m171_wr32(cd_obj, 0x08u, 0xFFFFFFFFu);
        m171_wr32(cd_obj, 0x04u, 0xFFFFFFFFu);
    }
    return 1;
}

uint32_t ow_cd_status_pos(const uint8_t *cd_obj, uint32_t *out_pos,
                          const ow_cd_audio_ops *ops)
{
    uint32_t status[4];
    uint32_t err;
    if (m171_rd32(cd_obj, 0x24u) == 0u)
        return 0u;
    memset(status, 0, sizeof status);
    status[2] = 2u; /* MCI_STATUS_POSITION */
    err = ops->mci_send_command(m171_rd32(cd_obj, 0u), 0x814u, 0x100u, status);
    *out_pos = status[1];
    return err;
}

uint32_t ow_cd_status_mode(const uint8_t *cd_obj, uint32_t *out_mode,
                           const ow_cd_audio_ops *ops)
{
    uint32_t status[4];
    uint32_t err;
    if (m171_rd32(cd_obj, 0x24u) == 0u)
        return 0u;
    memset(status, 0, sizeof status);
    status[2] = 4u; /* MCI_STATUS_MODE */
    err = ops->mci_send_command(m171_rd32(cd_obj, 0u), 0x814u, 0x100u, status);
    if (err == 0u)
        *out_mode = status[1];
    return err;
}

int32_t ow_cd_music_play(uint8_t *cd_obj, uint32_t from, uint32_t to,
                         const ow_sound_ops *ops)
{
    int32_t obj = (int32_t)(uintptr_t)cd_obj;
    (void)snd_call(ops, 0x4F8478u, obj, (int32_t)from, (int32_t)to);
    (void)snd_call(ops, 0x4F86C4u, obj, 2, 0);
    return snd_call(ops, 0x4CC564u, 0, 0, 0);
}

int32_t ow_cd_music_pause(uint8_t *cd_obj, const ow_sound_ops *ops)
{
    return snd_call(ops, 0x4F86C4u, (int32_t)(uintptr_t)cd_obj, 4, 0);
}

int32_t ow_cd_music_pos(uint8_t *cd_obj, uint32_t *out_pos,
                        const ow_sound_ops *ops)
{
    return snd_call(ops, 0x4F84F8u, (int32_t)(uintptr_t)cd_obj,
                    (int32_t)(uintptr_t)out_pos, 0);
}

int32_t ow_time_mark_us(const ow_time_globals *g, uint32_t *baseline_us,
                        const ow_time_ops *ops)
{
    int32_t now = ow_time_now_us(g, ops);
    *baseline_us = (uint32_t)now;
    return now;
}

/* Group C: QMixer ambient & music-loop wrappers (0x4D24E0..0x4D2D78). */

void ow_qmix_music_play(const int32_t *waves, int32_t slot, int32_t vol,
                        int32_t pos, const ow_qmixer_globals *g,
                        const ow_qmixer_ops *ops, const ow_sound_ops *vops)
{
    int32_t err;
    (void)pos; /* original fills stack params on pos!=0 yet still passes NULL */
    if (*g->disabled != 0 || *g->session == 0)
        return;
    err = ops->set_volume(*g->session, *g->channel, 0, (vol * 32767) / 127);
    if (err != 0)
        (void)snd_error_report(err, g, ops, vops);
    err = ops->play_ex(*g->session, *g->channel, 0, waves[slot], -1, NULL);
    if (err != 0)
        (void)snd_error_report(err, g, ops, vops);
}

int32_t ow_qmix_music_get_pos(const ow_qmixer_globals *g,
                              const ow_qmixer_ops *ops,
                              const ow_sound_ops *vops)
{
    int32_t out0 = 0;
    int32_t out1 = 0;
    int32_t err;
    if (*g->disabled != 0 || *g->session == 0)
        return 0;
    err = ops->get_play_position(*g->session, *g->channel, &out0, &out1, 1);
    if (err != 0)
        (void)snd_error_report(err, g, ops, vops);
    return out1;
}

void ow_qmix_channel_set_vol(int32_t vol, const ow_qmixer_globals *g,
                             const ow_qmixer_ops *ops,
                             const ow_sound_ops *vops)
{
    int32_t err;
    if (*g->disabled != 0 || *g->session == 0)
        return;
    err = ops->set_volume(*g->session, *g->channel, 0, (vol * 32767) / 127);
    if (err != 0)
        (void)snd_error_report(err, g, ops, vops);
}

void ow_qmix_channel_stop(uint8_t flush, const ow_qmixer_globals *g,
                          const ow_qmixer_ops *ops, const ow_sound_ops *vops)
{
    int32_t err;
    if (*g->disabled != 0 || *g->session == 0)
        return;
    if (flush != 0u)
        err = ops->flush_channel(*g->session, *g->channel, 0);
    else
        err = ops->stop_channel(*g->session, *g->channel, 0x1000);
    if (err != 0)
        (void)snd_error_report(err, g, ops, vops);
}

void ow_qmix_ambient_play(const int32_t *waves, int32_t slot, int32_t vol,
                          const ow_qmixer_globals *g,
                          const ow_qmixer_ops *ops, const ow_sound_ops *vops)
{
    int32_t err;
    if (*g->disabled != 0 || *g->session == 0)
        return;
    err = ops->set_volume(*g->session, *g->channel, 0, (vol * 32767) / 127);
    if (err != 0)
        (void)snd_error_report(err, g, ops, vops);
    err = ops->play_ex(*g->session, *g->channel, 0, waves[slot], -1, NULL);
    if (err != 0)
        (void)snd_error_report(err, g, ops, vops);
}

/* Group D: sound_event_loop helpers (0x426958, 0x4B24D0, 0x4B2740). */

uint8_t *ow_entity_slot_426958(int32_t idx, uint8_t *table_647920)
{
    return table_647920 + (intptr_t)idx * 44;
}

void ow_sound_closest2_vec3(const int32_t *pts, int32_t count,
                            int32_t *out_idx, int32_t *out_dist,
                            const int32_t *listener_f8c2b8,
                            const ow_sound_ops *ops)
{
    int32_t best_dist[2];
    int32_t best_idx[2];
    int32_t i;

    best_dist[0] = -1;
    best_dist[1] = -1;
    best_idx[0] = -1;
    best_idx[1] = -1;
    for (i = 0; i < count; i++) {
        int32_t d = snd_call(ops, 0x4C68B8u,
                             (int32_t)(uintptr_t)(pts + (size_t)i * 3u),
                             (int32_t)(uintptr_t)listener_f8c2b8, 0);
        if (best_dist[0] == -1) {
            best_idx[0] = i;
            best_dist[0] = d;
        } else if (d < best_dist[0]) {
            best_dist[1] = best_dist[0];
            best_idx[1] = best_idx[0];
            best_dist[0] = d;
            best_idx[0] = i;
        } else if (best_dist[1] == -1 || d < best_dist[1]) {
            best_idx[1] = i;
            best_dist[1] = d;
        }
    }
    out_idx[0] = best_idx[0];
    out_dist[0] = best_dist[0];
    out_idx[1] = best_idx[1];
    out_dist[1] = best_dist[1];
}

void ow_sound_mission7_emitter(int32_t this_obj,
                               const ow_sound_mission7_globals *g,
                               const ow_sound_ops *ops)
{
    int32_t idx[2];
    int32_t dist[2];
    uint32_t limit;
    ow_cb_args a;

    idx[0] = 0;
    idx[1] = 1;
    dist[0] = -1;
    dist[1] = -1;
    memset(&a, 0, sizeof a);
    a.eax = this_obj;
    a.edx = (int32_t)(uintptr_t)g->pts_52bd98;
    a.ebx = 2;
    a.ecx = (int32_t)(uintptr_t)idx;
    a.stack[0] = (int32_t)(uintptr_t)dist;
    (void)ops->call_regs(0x4B24D0u, &a);

    m171_wr32(g->snd_req_fa265c, 0u, 0x87u);
    m171_wr32(g->snd_req_fa265c, 4u, 0u);
    limit = (uint32_t)(*g->radius_52cb34 * 300);
    if ((uint32_t)dist[0] <= limit) {
        req176_set_pos(g->snd_req_fa265c,
                       g->pts_52bd98 + (size_t)idx[0] * 3u);
        m171_wr32(g->snd_req_fa265c, 0x0Cu,
                  *g->underwater_f8c2d1 != 0u ? 0x21u : 0x63u);
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    } else if (snd_call(ops, 0x4D03CCu, *g->snd_dev_135638c, 0, 0) != 0) {
        int32_t sid = (int32_t)m171_rd32(g->snd_req_fa265c, 0u);
        if (sid != -1)
            (void)snd_call(ops, 0x4CD044u, sid, 0, 0);
    }
}

/* Group B: music state machine & cue helpers (0x4B29F8, 0x4B4DFC, 0x4B5C9C,
 * 0x4B380C, 0x4B4A24). */

void ow_music_cue_set(uint8_t *cue, uint8_t *hdr, uint8_t vol,
                      const uint32_t s[12])
{
    hdr[0] = (uint8_t)s[1];
    hdr[1] = (uint8_t)s[11];
    hdr[2] = (uint8_t)s[0];
    cue[0x1C] = 1u;
    cue[0x09] = 0u;
    m171_wr32(cue, 0x10u, 0u);
    cue[0x0B] = vol;
    cue[0x0C] = vol;
    m171_wr32(cue, 0x04u, s[9]);
    cue[0x08] = (uint8_t)s[10];
    cue[0x0A] = (uint8_t)s[11];
    cue[0x14] = (uint8_t)s[1];
    cue[0x15] = (uint8_t)s[2];
    cue[0x16] = (uint8_t)s[3];
    cue[0x17] = (uint8_t)s[4];
    cue[0x18] = (uint8_t)s[5];
    cue[0x19] = (uint8_t)s[6];
    cue[0x1A] = (uint8_t)s[7];
    cue[0x1B] = (uint8_t)s[8];
}

uint8_t ow_music_combat_check(const ow_audio_state *s)
{
    int32_t c_dc = a176_rds32(s, 0xF8C1DCu);
    int32_t c_e8 = a176_rds32(s, 0xF8C1E8u);
    int32_t hp = a176_rds32(s, 0xF8C1ECu);
    int32_t cd_slot = a176_rds32(s, 0xF8C1F8u);
    uint8_t res = 0u;

    if (cd_slot == 3) {
        if (a176_rds32(s, 0xF8C1D8u) == 2 && (c_dc > 0 || c_e8 > 0)) {
            res = 1u;
        } else if (c_e8 > 0) {
            if (hp <= 0x41) {
                if (c_e8 >= 2 || (c_e8 >= 1 && c_dc >= 1))
                    res = 1u;
            } else {
                if (c_e8 >= 3 || (c_e8 >= 1 && c_dc >= 2))
                    res = 1u;
            }
        }
    } else if (cd_slot == 2) {
        if (a176_rds32(s, 0xF8C1D4u) == -1)
            res = 1u;
        if (a176_rds32(s, 0xF8C1D8u) == 2 && (c_dc > 0 || c_e8 > 0))
            res = 1u;
        if (c_e8 > 1 || c_dc > 1)
            res = 1u;
    } else if (cd_slot == 1) {
        if (a176_rds32(s, 0xF8C1D8u) == 2 && c_dc > 0) {
            res = 1u;
        } else if (c_dc > 0) {
            if (hp <= 0x2D) {
                if (c_dc >= 2)
                    res = 1u;
            } else if (hp <= 0x4B) {
                if (c_dc >= 3)
                    res = 1u;
            } else if (hp <= 0x64) {
                if (c_dc >= 4)
                    res = 1u;
            }
        }
    }
    return res;
}

static void cd_update_segment_bounds_176(const ow_audio_state *s,
                                         const ow_sound_ops *ops)
{
    uint32_t cur, end_val, cur_min, cur_sec, end_min, end_sec;
    int32_t idx;
    const uint8_t *cue;

    a176_wr32(s, 0xF89C54u, (uint32_t)snd_call(ops, 0x4CC318u, 0, 0, 0));
    (void)snd_call(ops, 0x4F96B4u, (int32_t)s->cd_music_obj_va,
                   (int32_t)(uintptr_t)a176_ptr(s, 0xF89C58u), 0);
    cur = a176_rd32(s, 0xF89C58u) >> 8;
    a176_wr32(s, 0xF89C58u, cur);

    idx = a176_rds32(s, 0xF8C1F8u);
    cue = a176_ptr(s, 0xF8C09Cu + (uint32_t)idx * 0x20u);
    end_val = pack_tmsf_4b5c9c((int8_t)cue[0x18], (int8_t)cue[0x19],
                               (int8_t)cue[0x1A], (int8_t)cue[0x1B]) >> 8;
    a176_wr32(s, 0xF89C5Cu, end_val);
    a176_wr16(s, 0xF89C5Au, 0u);
    cur_min = cur & 0xFFu;
    cur_sec = (a176_rd32(s, 0xF89C58u) >> 8) & 0xFFu;
    a176_wr16(s, 0xF89C5Eu, 0u);
    a176_wr32(s, 0xF89C60u, cur_min * 60u + cur_sec);
    end_min = end_val & 0xFFu;
    end_sec = (a176_rd32(s, 0xF89C5Cu) >> 8) & 0xFFu;
    a176_wr32(s, 0xF89C64u, end_min * 60u + end_sec);
}

void ow_cd_track_play_segment(const ow_audio_state *s,
                              const ow_sound_ops *ops)
{
    int32_t mid = a176_rds16(s, 0xF8C096u);
    int32_t idx;
    uint8_t *cue;
    uint32_t from_tmsf, to_tmsf;
    int32_t vol;

    if (mid == 0x12 && a176_rds32(s, 0xF89C44u) > 0)
        return;
    if (mid == 6 && a176_rds32(s, 0xF8C1D4u) == 2
        && a176_rds32(s, 0xF89C44u) > 0)
        return;

    idx = a176_rds32(s, 0xF8C1F8u);
    cue = a176_ptr(s, 0xF8C09Cu + (uint32_t)idx * 0x20u);
    from_tmsf = pack_tmsf_4b5c9c((int8_t)cue[0x14], (int8_t)cue[0x15],
                                 (int8_t)cue[0x16], (int8_t)cue[0x17]);
    to_tmsf = pack_tmsf_4b5c9c((int8_t)cue[0x18], (int8_t)cue[0x19],
                               (int8_t)cue[0x1A], (int8_t)cue[0x1B]);
    m171_wr32(cue, 0x04u, from_tmsf);
    if (idx == a176_rds32(s, 0xF8C1D4u)) {
        int32_t va = (int32_t)(int8_t)cue[0x0B];
        int32_t vb = (int32_t)(int8_t)cue[0x0C];
        vol = (va * a176_rds32(s, 0xF8C234u) * vb) / 0x3F01;
    } else {
        vol = 0;
    }
    (void)snd_call(ops, 0x4FF408u, (int32_t)s->mixer_obj_va, vol, 0);
    (void)snd_call(ops, 0x47AC64u, 4, 0, 0);
    (void)snd_call(ops, 0x4F966Cu, (int32_t)s->cd_music_obj_va,
                   (int32_t)from_tmsf, (int32_t)to_tmsf);
    cd_update_segment_bounds_176(s, ops);
    a176_wr32(s, 0xF89C44u, a176_rd32(s, 0xF89C44u) + 1u);
}

static void music_cd_pause_capture_176(const ow_audio_state *s,
                                       const ow_sound_ops *ops)
{
    uint32_t pos = 0u;
    int32_t cur;
    (void)snd_call(ops, 0x4F968Cu, (int32_t)s->cd_music_obj_va,
                   (int32_t)(uintptr_t)&pos, 0);
    (void)snd_call(ops, 0x4F96B4u, (int32_t)s->cd_music_obj_va,
                   (int32_t)(uintptr_t)&pos, 0);
    a176_wr32(s, 0xF8C028u, 0xFFFFFFFEu);
    cur = a176_rds32(s, 0xF8C1D4u);
    a176_wr32(s, 0xF8C0A0u + (uint32_t)cur * 0x20u, pos);
}

void ow_music_track_switch(int8_t slot, const ow_audio_state *s,
                           const ow_sound_ops *ops)
{
    int32_t new_slot = (int32_t)slot;
    int32_t old_slot = a176_rds32(s, 0xF8C1D4u);
    int32_t old_is_qmix;
    int32_t cd_vol_a;
    uint32_t cd_mode = 0u;
    int32_t mode_err;
    int32_t cd_vol;

    a176_wr32(s, 0xF8C1D4u, (uint32_t)new_slot);
    a176_wr32(s, 0xF8C1D8u,
              (uint32_t)a176_rds8(s, 0xF8C0A6u + (uint32_t)new_slot * 0x20u));
    old_is_qmix = a176_rds8(s, 0xF8C0A5u + (uint32_t)old_slot * 0x20u);
    if (old_is_qmix == 1 && a176_rds16(s, 0xF8C096u) != 0x1A) {
        int32_t pos = snd_call(ops, 0x4D2694u, *s->snd_dev, 0, 0);
        a176_wr32(s, 0xF8C0A0u + (uint32_t)old_slot * 0x20u, (uint32_t)pos);
    }

    cd_vol_a = a176_rds8(s, 0xF8C0A7u + (uint32_t)a176_rds32(s, 0xF8C1F8u) * 0x20u);
    mode_err = snd_call(ops, 0x4F8654u, (int32_t)s->cd_obj_va,
                        (int32_t)(uintptr_t)&cd_mode, 0);
    if (mode_err == 0 && a176_rd8(s, 0xF89C72u) != 0u && cd_mode != 0x20Du)
        (void)snd_call(ops, 0x4F96A0u, (int32_t)s->cd_music_obj_va, 0, 0);

    if (a176_rds32(s, 0xF8C1D4u) == 0) {
        cd_vol_a = 0;
        if (old_slot != -1)
            (void)snd_call(ops, 0x4D288Cu, *s->snd_dev, 1, 0);
        a176_wr32(s, 0xF89C54u, 0u);
    } else if (a176_rd8(s, 0xF8C0A5u + (uint32_t)new_slot * 0x20u) == 1u) {
        cd_vol_a = 0;
        if (old_slot != -1)
            (void)snd_call(ops, 0x4D288Cu, *s->snd_dev, 1, 0);
        if (a176_rd8(s, 0xF89C85u) == 0u) {
            uint32_t off = (uint32_t)new_slot * 0x20u;
            int32_t va = a176_rds8(s, 0xF8C0A7u + off);
            int32_t vb = a176_rds8(s, 0xF8C0A8u + off);
            int32_t pos = a176_rds32(s, 0xF8C0A0u + off);
            int32_t qvol = (va * a176_rds32(s, 0xF8C230u) * vb) / 0x7EFF81;
            (void)snd_call4(ops, 0x4D24E0u, *s->snd_dev, new_slot, qvol, pos);
        }
        if (a176_rds16(s, 0xF8C096u) == 0x1A)
            music_cd_pause_capture_176(s, ops);
        a176_wr32(s, 0xF89C54u, 0u);
    } else {
        if (old_is_qmix == 1 && old_slot != -1) {
            (void)snd_call(ops, 0x4D288Cu, *s->snd_dev, 1, 0);
            if (a176_rd8(s, 0xF8C1CCu) != 0u) {
                music_cd_pause_capture_176(s, ops);
                (void)snd_call(ops, 0x4B5C9Cu, 0, 0, 0);
            }
            if (a176_rds16(s, 0xF8C096u) == 0x1A || cd_mode != 0x20Eu)
                (void)snd_call(ops, 0x4B5C9Cu, 0, 0, 0);
        } else if (old_slot != -1 || cd_mode != 0x20Eu) {
            music_cd_pause_capture_176(s, ops);
            (void)snd_call(ops, 0x4B5C9Cu, 0, 0, 0);
        }
        a176_wr32(s, 0xF89C54u, (uint32_t)snd_call(ops, 0x4CC318u, 0, 0, 0));
    }

    cd_vol = (cd_vol_a * a176_rds32(s, 0xF8C234u)
              * a176_rds8(s, 0xF8C0A8u + (uint32_t)new_slot * 0x20u)) / 0x3F01;
    (void)snd_call(ops, 0x4FF408u, (int32_t)s->mixer_obj_va, cd_vol, 0);
    (void)snd_call(ops, 0x47AC64u, 4, 0, 0);
    a176_wr8(s, 0xF8C02Cu, 1u);
}

static void music_play_sting_176(const ow_audio_state *s,
                                 int32_t vol_src,
                                 const ow_sound_ops *ops)
{
    int32_t old_vol = *s->sfx_vol_cur;
    int32_t scale = d176_rds8(s, 0x52BC1Cu);
    int32_t tmp;

    if (scale >= 0 && scale <= 0x7F)
        tmp = (scale * vol_src) / 0x7F;
    else
        tmp = vol_src;
    if (tmp < *s->sfx_vol_min)
        tmp = *s->sfx_vol_min;
    *s->sfx_vol_cur = tmp;

    m171_wr32(s->snd_req_fa265c, 0u, 0x5Du);
    (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    m171_wr32(s->snd_req_fa265c, 0u, 0x71u);
    (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    m171_wr32(s->snd_req_fa265c, 0u, 0x72u);
    (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);

    if (old_vol < *s->sfx_vol_min)
        old_vol = *s->sfx_vol_min;
    *s->sfx_vol_cur = old_vol;
}

void ow_music_state_transition(int8_t target, const ow_audio_state *s,
                               const ow_sound_ops *ops)
{
    int32_t timer = a176_rds32(s, 0xF8C028u);
    int32_t cur = a176_rds32(s, 0xF8C1D4u);
    int32_t tgt = (int32_t)target;
    uint8_t do_switch = 0u;
    uint8_t did_initial = 0u;

    if (cur == -1) {
        (void)snd_call(ops, 0x4B380Cu, tgt, 0, 0);
        did_initial = 1u;
        timer = -2;
    } else if (tgt != cur) {
        if (cur == 4 || a176_rds16(s, 0xF8C096u) == 0x1A)
            timer = -1;
        if (timer == -2)
            timer = a176_rds8(s, 0xF8C0A4u + (uint32_t)tgt * 0x20u);
        if (timer == -1) {
            do_switch = 1u;
            timer = -2;
        } else if (timer != -2) {
            int32_t delay = a176_rds8(s, 0xF8C0A4u + (uint32_t)tgt * 0x20u);
            if (timer > delay)
                timer = delay;
            else
                timer--;
            if (timer <= 6 && a176_rd8(s, 0xF8C02Cu) != 0u) {
                int32_t mid = a176_rds16(s, 0xF8C096u);
                int skip = 0;
                if (mid == 0x0E)
                    skip = 1;
                else if (mid == 0x0B && a176_rds32(s, 0xF8C2CCu) < -43000)
                    skip = 1;
                else if (mid == 0x0C && a176_rd8(s, 0xF8C23Bu) == 0u)
                    skip = 1;
                if (!skip) {
                    a176_wr32(s, 0xF8C028u, (uint32_t)timer);
                    music_play_sting_176(s, a176_rds32(s, 0xF8C230u), ops);
                    timer = a176_rds32(s, 0xF8C028u);
                    a176_wr8(s, 0xF8C02Cu, 0u);
                }
            }
        }
    } else {
        timer = -2;
        a176_wr8(s, 0xF8C02Cu, 1u);
    }

    a176_wr32(s, 0xF8C028u, (uint32_t)timer);
    if (do_switch != 0u) {
        if (a176_rds16(s, 0xF8C096u) == 8 && target == 6)
            a176_wr32(s, 0xF89C50u, 0u);
        (void)snd_call(ops, 0x4B380Cu, tgt, 0, 0);
    }

    if (a176_rd8(s, 0xF8C238u) != 0u
        && a176_rds32(s, 0xF8C1D4u) != a176_rds32(s, 0xF8C1F8u)) {
        uint32_t off = (uint32_t)a176_rds32(s, 0xF8C1D4u) * 0x20u;
        int32_t va = a176_rds8(s, 0xF8C0A7u + off);
        int32_t vb = a176_rds8(s, 0xF8C0A8u + off);
        int32_t qvol = (va * a176_rds32(s, 0xF8C230u) * vb) / 0x7EFF81;
        (void)snd_call(ops, 0x4D2770u, *s->snd_dev, qvol, 0);
    }
    if (a176_rd8(s, 0xF8C238u) != 0u
        && a176_rds32(s, 0xF8C1F8u) == a176_rds32(s, 0xF8C1D4u)) {
        uint32_t off = (uint32_t)a176_rds32(s, 0xF8C1D4u) * 0x20u;
        int32_t va = a176_rds8(s, 0xF8C0A7u + off);
        int32_t vb = a176_rds8(s, 0xF8C0A8u + off);
        int32_t cvol = (va * a176_rds32(s, 0xF8C234u) * vb) / 0x3F01;
        (void)snd_call(ops, 0x4FF408u, (int32_t)s->mixer_obj_va, cvol, 0);
        (void)snd_call(ops, 0x47AC64u, 4, 0, 0);
    }
    if (a176_rds32(s, 0xF8C1F8u) == a176_rds32(s, 0xF8C1D4u)
        && (do_switch != 0u || did_initial != 0u)) {
        cd_update_segment_bounds_176(s, ops);
    }
}

/* Group A: primary mission-active audio loops (0x4B5008, 0x4B3BA0, 0x4AF288). */

void ow_music_mission_tick(int32_t this_obj, const ow_audio_state *s,
                           const ow_sound_ops *ops)
{
    int32_t id = a176_rds16(s, 0xF8C096u);
    int32_t next_state = -1;
    int call_trans = 0;

    if (d176_rd8(s, 0x52BC1Du) == 0u && id != 0x1A)
        return;

    if (snd_call(ops, 0x4D03CCu, *s->snd_dev, 0, 0) != 0
        && a176_rds32(s, 0xF8C1D4u) == a176_rds32(s, 0xF8C1F8u)
        && a176_rds16(s, 0xF8C096u) != 0x1A) {
        uint32_t now = (uint32_t)snd_call(ops, 0x4CC318u, 0, 0, 0);
        uint32_t elap = (now - a176_rd32(s, 0xF89C54u)) / 1000000u;
        if (elap + a176_rd32(s, 0xF89C60u) >= a176_rd32(s, 0xF89C64u) - 1u)
            music_play_sting_176(s, a176_rds32(s, 0xF8C234u), ops);
    }

    if (a176_rds32(s, 0xF8C1ECu) <= 0) {
        id = a176_rds16(s, 0xF8C096u);
        if (id != 0x1A && id != 0x1B)
            return;
    }

    id = a176_rds16(s, 0xF8C096u);
    if (id == 8 && a176_rds32(s, 0xF8C1D4u) == 6) {
        int32_t t = a176_rds32(s, 0xF89C50u);
        int32_t q = (t * 0x59) / 0xFA0;
        a176_wr8(s, 0xF8C238u, 1u);
        if (t <= 0xFA0) {
            a176_wr8(s, 0xF8C168u, (uint8_t)(0x7F - q));
        } else {
            a176_wr8(s, 0xF8C168u, (uint8_t)(q - 0x33));
            if (t >= 0x1F40)
                a176_wr32(s, 0xF89C50u, 0u);
        }
    }

    if (a176_rd8(s, 0xF8C098u) == 0u) {
        next_state = 2;
        call_trans = 1;
    } else {
        int32_t cur = a176_rds32(s, 0xF8C1D4u);
        int32_t c_dc = a176_rds32(s, 0xF8C1DCu);
        int32_t c_e0 = a176_rds32(s, 0xF8C1E0u);
        int32_t c_e4 = a176_rds32(s, 0xF8C1E4u);
        int32_t c_e8 = a176_rds32(s, 0xF8C1E8u);

        id = a176_rds16(s, 0xF8C096u);
        switch (id) {
        case 0x1B:
            next_state = 2;
            call_trans = 1;
            break;
        case 0x00:
            if (cur == -1 || c_dc > 3 || c_e0 > 2 || (cur == 2 && c_dc > 0))
                next_state = 2;
            else
                next_state = 3;
            call_trans = 1;
            break;
        case 0x01:
            next_state = 3;
            call_trans = 1;
            break;
        case 0x02:
        case 0x03:
        case 0x04:
            next_state = a176_rd8(s, 0xF8C1C8u) != 0u ? 2 : 3;
            call_trans = 1;
            break;
        case 0x05:
            if (a176_rds32(s, 0xF89C48u) < 0x1F4) {
                next_state = 3;
            } else {
                uint8_t combat = (uint8_t)snd_call(ops, 0x4B4DFCu, this_obj, 0, 0);
                if (combat != 0u
                    || (a176_rds32(s, 0xF8C1D4u) == 2
                        && a176_rds32(s, 0xF8C1DCu) > 0))
                    next_state = 2;
                else
                    next_state = 3;
            }
            call_trans = 1;
            break;
        case 0x06:
            if (a176_rd8(s, 0xF8C1C9u) == 0u) {
                next_state = 3;
            } else {
                if (a176_rds32(s, 0xF8C1C4u) != -1) {
                    static const uint32_t s6[12] = {
                        1u, 0xAu, 0u, 0u, 0u, 0xBu, 0u, 0u, 0u, 0u, 0u, 2u
                    };
                    uint8_t *hdr = a176_ptr(s, 0xF8A448u);
                    uint8_t *cue = a176_ptr(s, 0xF8A46Cu);
                    a176_wr32(s, 0xF89C44u, 0u);
                    ow_music_cue_set(cue, hdr, 0x7Fu, s6);
                    a176_wr32(s, 0xF8C1F4u, (uint32_t)(int32_t)(int8_t)hdr[0]);
                    a176_wr32(s, 0xF8BB50u, (uint32_t)(uintptr_t)hdr);
                    a176_wr32(s, 0xF8C1F8u, (uint32_t)(int32_t)(int8_t)hdr[1]);
                    a176_wr32(s, 0xF8C1F0u, (uint32_t)(int32_t)(int8_t)hdr[2]);
                    memcpy(a176_ptr(s, 0xF8C0DCu), cue, 32u);
                }
                next_state = 2;
            }
            call_trans = 1;
            break;
        case 0x07:
            if (cur == -1) {
                next_state = 3;
            } else if ((a176_rds32(s, 0xF8C1D8u) == 2
                        && (c_e4 > 0 || c_e8 > 0))
                       || (c_e0 > 2 && c_e8 > 0)) {
                next_state = 2;
            } else {
                next_state = 3;
            }
            call_trans = 1;
            break;
        case 0x08:
            if (cur == -1) {
                next_state = 6;
            } else if ((c_e8 > 0 && c_dc > 1) || c_e8 > 1
                       || (cur == 2 && c_e0 > 0)) {
                next_state = 2;
            } else {
                next_state = 6;
            }
            call_trans = 1;
            break;
        case 0x09:
            if (a176_rds32(s, 0xF89C80u) <= 1) {
                next_state = 2;
            } else {
                if (a176_rd8(s, 0xF89C70u) == 0u)
                    a176_wr8(s, 0xF8C108u, 0u);
                next_state = 3;
            }
            call_trans = 1;
            break;
        case 0x0A:
            next_state = a176_rd8(s, 0xF8C2D0u) != 0u ? 1 : 3;
            call_trans = 1;
            break;
        case 0x0B:
            if (cur == -1) {
                next_state = 3;
            } else if (a176_rds32(s, 0xF8C2CCu) >= -43000) {
                uint8_t combat = (uint8_t)snd_call(ops, 0x4B4DFCu, this_obj, 0, 0);
                if (combat != 0u
                    || (a176_rds32(s, 0xF8C1D4u) == 2
                        && a176_rds32(s, 0xF8C1DCu) > 0))
                    next_state = 2;
                else
                    next_state = 3;
            } else {
                a176_wr8(s, 0xF89C72u, 1u);
                if (c_e8 > 4 || c_dc > 4)
                    next_state = 3;
                else if (c_e8 > 1 || c_dc > 1)
                    next_state = 3;
                else
                    next_state = 0;
            }
            call_trans = 1;
            break;
        case 0x0C:
            if (a176_rds32(s, 0xF8C2CCu) > -19000 && c_e4 > 0)
                next_state = 3;
            else if (a176_rd8(s, 0xF8C23Bu) != 0u)
                next_state = 5;
            else
                next_state = 0;
            call_trans = 1;
            break;
        case 0x0D:
            if (cur == -1)
                next_state = 6;
            else if (c_e0 >= 3 || (cur == 2 && c_e0 >= 1))
                next_state = 2;
            else
                next_state = 6;
            call_trans = 1;
            break;
        case 0x0E:
            if (a176_rds32(s, 0xF8C2C4u) <= -24000
                && a176_rds32(s, 0xF8C2CCu) <= 0x8CA0
                && a176_rd8(s, 0xF89C73u) != 0u) {
                next_state = 0;
            } else if (a176_rd8(s, 0xF89C73u) != 0u) {
                next_state = 3;
            } else {
                a176_wr8(s, 0xF89C72u, 1u);
                next_state = 2;
            }
            call_trans = 1;
            break;
        case 0x0F:
            if (cur == -1) {
                next_state = 2;
            } else if ((c_dc >= 8 && c_e8 >= 7)
                       || (c_dc >= 5 && c_e0 >= 2)
                       || c_e0 >= 3
                       || (cur == 2 && c_e0 > 0 && c_e4 > 0)) {
                next_state = 2;
            } else {
                next_state = 3;
            }
            call_trans = 1;
            break;
        case 0x10:
            if (a176_rd8(s, 0xF89C6Bu) != 0u) {
                a176_wr8(s, 0xF89C72u, 1u);
                next_state = 3;
                call_trans = 1;
            } else if (cur == -1) {
                next_state = 6;
                call_trans = 1;
            } else if (a176_rds32(s, 0xF89C48u) >= 0xBB8 && cur == 3) {
                next_state = 6;
                call_trans = 1;
            } else if ((c_e0 >= 2 && c_e8 >= 1)
                       || (cur == 3 && c_e0 > 0)
                       || (a176_rd8(s, 0xF89C6Cu) != 0u && c_e8 >= 1)) {
                if (a176_rd8(s, 0xF89C6Cu) != 0u && c_e8 >= 1)
                    a176_wr8(s, 0xF89C6Bu, 1u);
                (void)snd_call(ops, 0x4B4A24u, this_obj, 3, 0);
                a176_wr32(s, 0xF89C48u, 0u);
            } else {
                next_state = 6;
                call_trans = 1;
            }
            break;
        case 0x11:
            next_state = (a176_rd8(s, 0xF8C2D0u) != 0u
                          || a176_rd8(s, 0xF89C6Eu) != 0u) ? 1 : 2;
            call_trans = 1;
            break;
        case 0x12:
            next_state = a176_rd8(s, 0xF89C87u) != 0u ? 2 : 0;
            call_trans = 1;
            break;
        case 0x13:
            d176_wr8(s, 0x52BC1Cu, 0x64u);
            next_state = (a176_rd8(s, 0xF89C6Du) != 0u
                          || a176_rd8(s, 0xF89C6Cu) != 0u
                          || a176_rd8(s, 0xF89C6Fu) != 0u) ? 2 : 3;
            call_trans = 1;
            break;
        case 0x14:
            d176_wr8(s, 0x52BC1Cu, 0x64u);
            next_state = a176_rd8(s, 0xF8C2D0u) != 0u ? 1 : 3;
            call_trans = 1;
            break;
        case 0x15:
            next_state = 5;
            call_trans = 1;
            break;
        case 0x16:
            if (cur == -1)
                next_state = 3;
            else if ((c_e0 >= 2 && c_e8 > 0) || (cur == 2 && c_dc > 1))
                next_state = 2;
            else
                next_state = 3;
            call_trans = 1;
            break;
        case 0x17:
            if (cur == -1) {
                next_state = 0;
            } else if (c_dc > 0 && c_e8 > 0) {
                a176_wr8(s, 0xF89C68u, 1u);
                next_state = 2;
            } else if (a176_rd8(s, 0xF89C68u) == 0u) {
                next_state = 0;
            } else {
                next_state = 3;
            }
            call_trans = 1;
            break;
        case 0x18:
            if (a176_rd8(s, 0xF8C2D0u) != 0u)
                next_state = 1;
            else if (c_dc >= 3 || (cur == 2 && c_dc > 0))
                next_state = 2;
            else
                next_state = 3;
            call_trans = 1;
            break;
        case 0x19:
            if (a176_rd8(s, 0xF8C23Bu) != 0u) {
                if (a176_rds32(s, 0xF8C1F4u) != 0x0E) {
                    static const uint32_t s19[12] = {
                        2u, 0xEu, 0u, 0u, 0u, 0xEu, 2u, 3u, 0u, 0u, 7u, 5u
                    };
                    uint8_t *hdr = a176_ptr(s, 0xF8B82Cu);
                    uint8_t *cue = a176_ptr(s, 0xF8B8B0u);
                    ow_music_cue_set(cue, hdr, 0x64u, s19);
                    a176_wr32(s, 0xF8C1F4u, (uint32_t)(int32_t)(int8_t)hdr[0]);
                    a176_wr32(s, 0xF8C1F8u, (uint32_t)(int32_t)(int8_t)hdr[1]);
                    a176_wr32(s, 0xF8BB50u, (uint32_t)(uintptr_t)hdr);
                    a176_wr32(s, 0xF8C1F0u, (uint32_t)(int32_t)(int8_t)hdr[2]);
                    memcpy(a176_ptr(s, 0xF8C13Cu), cue, 32u);
                }
                if (cur != 5) {
                    if (a176_rd8(s, 0xF8C0A5u + (uint32_t)cur * 0x20u) == 1u)
                        a176_wr8(s, 0xF8C1CCu, 1u);
                } else {
                    a176_wr8(s, 0xF8C1CCu, 0u);
                }
                next_state = 5;
            } else if (c_dc > 3 || c_e0 > 2) {
                next_state = 2;
            } else {
                next_state = 3;
            }
            call_trans = 1;
            break;
        case 0x1A:
            if (a176_rds32(s, 0xF8C2D8u) != 2 || d176_rd8(s, 0x52BC1Du) != 0u) {
                next_state = a176_rds8(s, 0xF8C2D8u);
                call_trans = 1;
            }
            break;
        default:
            break;
        }
    }

    if (call_trans)
        (void)snd_call(ops, 0x4B4A24u, this_obj, next_state, 0);

    a176_wr32(s, 0xF8C1DCu, 0u);
    a176_wr32(s, 0xF8C1E0u, 0u);
    a176_wr32(s, 0xF8C1E4u, 0u);
    a176_wr32(s, 0xF8C1ECu, 0x64u);
    a176_wr32(s, 0xF8C1E8u, 0u);
}

static int32_t amb_slot_vol_176(const ow_audio_state *s, int32_t slot)
{
    intptr_t off = (intptr_t)slot * 12;
    int32_t va = (int32_t)(int8_t)(*(a176_ptr(s, 0xF8C17Du) + off));
    int32_t vb = (int32_t)(int8_t)(*(a176_ptr(s, 0xF8C17Eu) + off));
    return (va * (*s->sfx_vol_cur) * vb) / 0x7EFF81;
}

static void amb_select_slot_176(const ow_audio_state *s, int32_t slot,
                                const ow_sound_ops *ops)
{
    if (a176_rds32(s, 0xF8C1D0u) != slot) {
        (void)snd_call(ops, 0x4D2D78u, *s->snd_dev, 1, 0);
        if (a176_rd8(s, 0xF89C85u) == 0u)
            (void)snd_call(ops, 0x4D2B3Cu, *s->snd_dev, slot,
                           amb_slot_vol_176(s, slot));
        a176_wr32(s, 0xF8C1D0u, (uint32_t)slot);
    }
    if (a176_rd8(s, 0xF8C239u) != 0u && a176_rds32(s, 0xF8C1D0u) == slot)
        (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                       amb_slot_vol_176(s, slot), 0);
}

void ow_ambient_sound_tick(const ow_audio_state *s, const ow_sound_ops *ops)
{
    int32_t id = a176_rds16(s, 0xF8C094u);

    if (id >= 0x1C && id < 0)
        return;

    if ((id == 0x17 || id == 0x12) && a176_rds32(s, 0xF8C1D4u) == 0)
        a176_wr8(s, 0xF8C2D3u, 1u);

    id = a176_rds16(s, 0xF8C094u);
    if (id == 0x10 || id == 0x14 || id == 0x13 || id == 0x16) {
        int32_t t = a176_rds32(s, 0xF89C4Cu);
        if (t <= 0x3E8) {
            a176_wr8(s, 0xF8C17Eu, (uint8_t)(((0x3E8 - t) * 0x7F) / 0x3E8));
            if (a176_rds32(s, 0xF8C1D0u) == 0)
                (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                               amb_slot_vol_176(s, 0), 0);
        } else {
            a176_wr8(s, 0xF8C17Eu, (uint8_t)(((t - 0x3E8) * 0x7F) / 0x3E8));
            if (a176_rds32(s, 0xF8C1D0u) == 0)
                (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                               amb_slot_vol_176(s, 0), 0);
            if (a176_rds32(s, 0xF89C4Cu) >= 0x7D0)
                a176_wr32(s, 0xF89C4Cu, 0u);
        }
        if (a176_rds16(s, 0xF8C094u) == 0x10 && a176_rd8(s, 0xF89C71u) != 0u)
            a176_wr8(s, 0xF8C2D5u, 0u);
        else
            a176_wr8(s, 0xF8C2D5u, 1u);
    } else if (id == 0x19) {
        int32_t cur = a176_rds32(s, 0xF8C1D0u);
        int32_t t = a176_rds32(s, 0xF89C4Cu);
        int32_t q = t / 10;
        if (t <= 0x3E8) {
            *(a176_ptr(s, 0xF8C17Eu) + (intptr_t)cur * 12) =
                (uint8_t)(0x7F - q);
            if ((int32_t)(int8_t)a176_rds32(s, 0xF8C1D0u)
                == a176_rds32(s, 0xF8C1D0u))
                (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                               amb_slot_vol_176(s, a176_rds32(s, 0xF8C1D0u)), 0);
        } else {
            *(a176_ptr(s, 0xF8C17Eu) + (intptr_t)cur * 12) =
                (uint8_t)(q - 0x49);
            if ((int32_t)(int8_t)a176_rds32(s, 0xF8C1D0u)
                == a176_rds32(s, 0xF8C1D0u))
                (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                               amb_slot_vol_176(s, a176_rds32(s, 0xF8C1D0u)), 0);
            if (a176_rds32(s, 0xF89C4Cu) >= 0x7D0)
                a176_wr32(s, 0xF89C4Cu, 0u);
        }
        if (a176_rds16(s, 0xF8C094u) == 0x10 && a176_rd8(s, 0xF89C71u) != 0u)
            a176_wr8(s, 0xF8C2D5u, 0u);
        else
            a176_wr8(s, 0xF8C2D5u, 1u);
    }

    if (a176_rds16(s, 0xF8C094u) == 9 && a176_rds32(s, 0xF89C80u) >= 2)
        a176_wr8(s, 0xF8C2D4u, 1u);

    if (a176_rds16(s, 0xF8C094u) == 0x0D) {
        int32_t t = a176_rds32(s, 0xF89C4Cu);
        if (t <= 0x3E8) {
            a176_wr8(s, 0xF8C1BAu, (uint8_t)(((0x3E8 - t) * 0x7F) / 0x3E8));
            if (a176_rds32(s, 0xF8C1D0u) == 5)
                (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                               amb_slot_vol_176(s, 5), 0);
        } else {
            a176_wr8(s, 0xF8C1BAu, (uint8_t)(((t - 0x3E8) * 0x7F) / 0x3E8));
            if (a176_rds32(s, 0xF8C1D0u) == 5)
                (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                               amb_slot_vol_176(s, 5), 0);
            if (a176_rds32(s, 0xF89C4Cu) >= 0x7D0)
                a176_wr32(s, 0xF89C4Cu, 0u);
        }
        a176_wr8(s, 0xF8C2D4u, 1u);
    }

    if (a176_rds16(s, 0xF8C094u) == 8) {
        int32_t t = a176_rds32(s, 0xF89C4Cu);
        int32_t dist;
        if (t <= 0x3E8) {
            a176_wr8(s, 0xF8C1BAu, (uint8_t)(((0x3E8 - t) * 0x7F) / 0x3E8));
            if (a176_rds32(s, 0xF8C1D0u) == 5)
                (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                               amb_slot_vol_176(s, 5), 0);
        } else {
            a176_wr8(s, 0xF8C1BAu, (uint8_t)(((t - 0x3E8) * 0x7F) / 0x3E8));
            if (a176_rds32(s, 0xF8C1D0u) == 5)
                (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                               amb_slot_vol_176(s, 5), 0);
            if (a176_rds32(s, 0xF89C4Cu) >= 0x7D0)
                a176_wr32(s, 0xF89C4Cu, 0u);
        }
        dist = snd_call(ops, 0x4C68B8u,
                        (int32_t)(uintptr_t)d176_ptr(s, 0x52BBF0u),
                        (int32_t)(uintptr_t)a176_ptr(s, 0xF8C2B8u), 0);
        if (dist > 0x14B4) {
            a176_wr8(s, 0xF8C1BAu, 0x7Fu);
            a176_wr8(s, 0xF8C2D4u, 1u);
            if (a176_rds32(s, 0xF8C1D0u) == 5)
                (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                               amb_slot_vol_176(s, 5), 0);
        } else if (dist >= 0x1068) {
            a176_wr8(s, 0xF8C2D4u, 1u);
            a176_wr8(s, 0xF8C1BAu, (uint8_t)(((dist - 0x1068) * 0x7F) / 0x708));
            if (a176_rds32(s, 0xF8C1D0u) == 5)
                (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                               amb_slot_vol_176(s, 5), 0);
        }
    }

    id = a176_rds16(s, 0xF8C094u);
    if (id == 1 || id == 5) {
        int32_t y = a176_rds32(s, 0xF8C2BCu);
        a176_wr8(s, 0xF8C1A2u, 0x7Fu);
        if (y >= 0x9470 && y <= 0xE740) {
            int32_t z = a176_rds32(s, 0xF8C2C0u);
            if (z <= 0x4128) {
                if (z >= 0x2A80)
                    a176_wr8(s, 0xF8C1A2u,
                             (uint8_t)(((0x4128 - z) * 0x7F) / 0x16A8));
                y = a176_rds32(s, 0xF8C2BCu);
                if (y <= 0x9F2E)
                    a176_wr8(s, 0xF8C1A2u,
                             (uint8_t)((a176_rds8(s, 0xF8C1A2u) * (y - 0x9470)) / 0xABE));
                else if (y >= 0xDEA8)
                    a176_wr8(s, 0xF8C1A2u,
                             (uint8_t)((a176_rds8(s, 0xF8C1A2u) * (0xE740 - y)) / 0x898));
                if (a176_rds32(s, 0xF8C1D0u) == 3)
                    (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                                   amb_slot_vol_176(s, 3), 0);
                if (a176_rd8(s, 0xF8C2D1u) == 0u)
                    a176_wr8(s, 0xF8C2D2u, 1u);
            }
        }
    }

    if (a176_rds16(s, 0xF8C094u) == 0x0C) {
        int32_t p = a176_rds32(s, 0xF8C2CCu);
        if (p >= -19000) {
            if (p <= -18000)
                a176_wr8(s, 0xF8C1A2u, (uint8_t)(((p + 0x4A38) * 0x7F) / 0x3E8));
            else
                a176_wr8(s, 0xF8C1A2u, 0x7Fu);
            if (a176_rds32(s, 0xF8C1D0u) == 3)
                (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                               amb_slot_vol_176(s, 3), 0);
            if (a176_rd8(s, 0xF8C2D1u) == 0u)
                a176_wr8(s, 0xF8C2D2u, 1u);
        }
    }

    if (a176_rds16(s, 0xF8C094u) == 0x0C) {
        int32_t p = a176_rds32(s, 0xF8C2CCu);
        if (p < -19000) {
            if (p >= -20000)
                a176_wr8(s, 0xF8C1BAu,
                         (uint8_t)(((-19000 - p) * 0x7F) / 0x3E8));
            else
                a176_wr8(s, 0xF8C1BAu, 0x7Fu);
            if (a176_rds32(s, 0xF8C1D0u) == 5)
                (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                               amb_slot_vol_176(s, 5), 0);
            a176_wr8(s, 0xF8C2D4u, 1u);
        }
    }

    if (a176_rds16(s, 0xF8C094u) == 0x0B) {
        int32_t p = a176_rds32(s, 0xF8C2CCu);
        if (p <= -42000) {
            if (p >= -52000)
                a176_wr8(s, 0xF8C1A2u,
                         (uint8_t)(((-42000 - p) * 0x7F) / 0x2710));
            else
                a176_wr8(s, 0xF8C1A2u, 0x7Fu);
            if (a176_rds32(s, 0xF8C1D0u) == 3)
                (void)snd_call(ops, 0x4D2CACu, *s->snd_dev,
                               amb_slot_vol_176(s, 3), 0);
            if (a176_rd8(s, 0xF8C2D1u) == 0u)
                a176_wr8(s, 0xF8C2D2u, 1u);
        }
    }

    if (a176_rds16(s, 0xF8C094u) == 0x0E) {
        if (a176_rds32(s, 0xF8C2C4u) <= -24000) {
            int32_t p = a176_rds32(s, 0xF8C2CCu);
            if (p <= 0x9150) {
                if (p >= 0x8CA0) {
                    a176_wr8(s, 0xF8C108u,
                             (uint8_t)(0x7F - (((0x9150 - p) * 0x7F) / 0x4B0)));
                    a176_wr8(s, 0xF8C238u, 1u);
                }
                a176_wr8(s, 0xF8C2D2u, 1u);
            }
        }
    }

    if (a176_rd8(s, 0xF8C098u) != 0u && a176_rd8(s, 0xF8C1B4u) != 0u
        && a176_rd8(s, 0xF8C23Bu) != 0u) {
        amb_select_slot_176(s, 4, ops);
    } else if (a176_rd8(s, 0xF8C098u) != 0u && a176_rd8(s, 0xF8C184u) != 0u
               && a176_rd8(s, 0xF8C2D5u) != 0u) {
        amb_select_slot_176(s, 0, ops);
    } else if (a176_rd8(s, 0xF8C098u) != 0u && a176_rd8(s, 0xF8C190u) != 0u
               && a176_rd8(s, 0xF8C2D3u) != 0u) {
        amb_select_slot_176(s, 1, ops);
    } else if (a176_rd8(s, 0xF8C098u) != 0u && a176_rd8(s, 0xF8C1A8u) != 0u
               && a176_rd8(s, 0xF8C2D2u) != 0u) {
        amb_select_slot_176(s, 3, ops);
    } else if (a176_rd8(s, 0xF8C098u) != 0u && a176_rd8(s, 0xF8C1C0u) != 0u
               && a176_rd8(s, 0xF8C2D4u) != 0u) {
        amb_select_slot_176(s, 5, ops);
    } else if (a176_rd8(s, 0xF8C19Cu) != 0u && a176_rd8(s, 0xF8C2D1u) != 0u) {
        amb_select_slot_176(s, 2, ops);
    } else {
        (void)snd_call(ops, 0x4D2D78u, *s->snd_dev, 1, 0);
        a176_wr32(s, 0xF8C1D0u, 0xFFFFFFFFu);
    }
}

static void a176_closest_point(const int32_t *pts, int32_t count,
                               const uint8_t *listener,
                               const ow_sound_ops *ops,
                               int32_t *out_idx, int32_t *out_dist)
{
    int32_t best_idx = -1;
    int32_t best_dist = -1;
    int32_t i;

    for (i = 0; i < count; i++) {
        int32_t d = snd_call(ops, 0x4C68B8u,
                             (int32_t)(uintptr_t)(pts + (size_t)i * 3u),
                             (int32_t)(uintptr_t)listener, 0);
        if (best_dist == -1 || d < best_dist) {
            best_idx = i;
            best_dist = d;
        }
    }
    *out_idx = best_idx;
    *out_dist = best_dist;
}

void ow_sound_event_loop(int32_t this_obj, const ow_audio_state *s,
                         const ow_sound_ops *ops)
{
    int32_t pts_8b[50][3];
    int32_t pts_98[50][3];
    int32_t n_8b = 0;
    int32_t n_98 = 0;
    uint8_t has_8b = 0u;
    uint8_t has_98 = 0u;
    int32_t i;
    uint8_t m;
    int32_t trig_14, trig_18;

    for (i = 0; i < 0x32; i++) {
        uint32_t base = 0xF8BB54u + (uint32_t)i * 0x18u;
        int32_t sid = a176_rds16(s, base + 4u);
        int32_t disabled = a176_rds8(s, base + 6u);
        int32_t ent_idx = a176_rds8(s, base + 7u);
        uint8_t *pos = a176_ptr(s, base + 8u);

        if (sid == 0x83) {
            uint8_t *ent = (uint8_t *)(uintptr_t)(uint32_t)snd_call(
                ops, 0x426958u, ent_idx, 0, 0);
            uint8_t *p0 = (uint8_t *)(uintptr_t)m171_rd32(ent, 0u);
            uint8_t *p1 = (uint8_t *)(uintptr_t)m171_rd32(p0, 0x10u);
            uint8_t *p2 = (uint8_t *)(uintptr_t)m171_rd32(p1, 0x1Cu);
            m171_wr32(s->snd_req_fa265c, 0u, 0x83u);
            req176_set_pos(s->snd_req_fa265c, ent + 0x1Cu);
            m171_wr32(s->snd_req_fa265c, 4u, (uint32_t)ent_idx);
            if (p0[7] == 0u && (p2[0x0C] == 1u || p2[0x0C] == 0x31u
                                || p2[0x0C] == 0x61u)) {
                req176_stop_if_active(s, ops);
                m171_wr32(s->snd_req_fa265c, 0u, 0x83u);
                m171_wr32(s->snd_req_fa265c, 4u,
                          (uint32_t)a176_rds8(s, base + 7u));
                req176_set_pos(s->snd_req_fa265c, ent + 0x1Cu);
                (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
            } else {
                (void)snd_call(ops, 0x4AE6B4u, 1, 0, 0);
            }
        } else if (sid == 0x84) {
            uint8_t *ent = (uint8_t *)(uintptr_t)(uint32_t)snd_call(
                ops, 0x426958u, ent_idx, 0, 0);
            uint8_t *p0 = (uint8_t *)(uintptr_t)m171_rd32(ent, 0u);
            uint8_t *p1 = (uint8_t *)(uintptr_t)m171_rd32(p0, 0x10u);
            uint8_t *p2 = (uint8_t *)(uintptr_t)m171_rd32(p1, 0x18u);
            uint8_t *p3 = (uint8_t *)(uintptr_t)m171_rd32(p2, 0x18u);
            uint8_t *p4 = (uint8_t *)(uintptr_t)m171_rd32(p3, 0x14u);
            uint8_t *p5 = (uint8_t *)(uintptr_t)m171_rd32(p4, 0x08u);
            uint8_t *p6 = (uint8_t *)(uintptr_t)m171_rd32(p5, 0x18u);
            m171_wr32(s->snd_req_fa265c, 0u, 0x85u);
            m171_wr32(s->snd_req_fa265c, 4u, (uint32_t)i);
            req176_set_pos(s->snd_req_fa265c, ent + 0x1Cu);
            if (p0[7] == 0u && p6[0x0C] == 5u
                && a176_rds8(s, 0xF89C74u + (uint32_t)i) == 0) {
                a176_wr8(s, 0xF89C74u + (uint32_t)i, 1u);
                req176_stop_if_active(s, ops);
                m171_wr32(s->snd_req_fa265c, 0u, 0x85u);
                req176_set_pos(s->snd_req_fa265c, ent + 0x1Cu);
                m171_wr32(s->snd_req_fa265c, 4u, (uint32_t)i);
                (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
            } else if (((uint8_t *)(uintptr_t)m171_rd32(ent, 0u))[7] == 0u
                       && p6[0x0C] == 5u
                       && a176_rds8(s, 0xF89C74u + (uint32_t)i) == 1) {
                (void)snd_call(ops, 0x4CD1D4u, 1, 0, 0);
                a176_wr8(s, 0xF89C74u + (uint32_t)i, 0u);
            } else {
                (void)snd_call(ops, 0x4AE6B4u, 1, 0, 0);
            }
        } else if (sid == 0x85) {
            if (disabled == 0) {
                uint8_t *ent, *p0, *p1, *p2;
                uint8_t state;
                if (a176_rd8(s, 0xF8C24Cu) == 0u) {
                    a176_wr8(s, 0xF8C24Cu, 1u);
                    memcpy(a176_ptr(s, 0xF8C240u), pos, 12u);
                } else {
                    int32_t d_cur = snd_call(ops, 0x4C68B8u,
                                             (int32_t)(uintptr_t)a176_ptr(s, 0xF8C240u),
                                             (int32_t)(uintptr_t)a176_ptr(s, 0xF8C2B8u), 0);
                    int32_t d_new = snd_call(ops, 0x4C68B8u,
                                             (int32_t)(uintptr_t)pos,
                                             (int32_t)(uintptr_t)a176_ptr(s, 0xF8C2B8u), 0);
                    if (d_new < d_cur) {
                        a176_wr8(s, 0xF8C24Cu, 1u);
                        memcpy(a176_ptr(s, 0xF8C240u), pos, 12u);
                    }
                }
                ent = (uint8_t *)(uintptr_t)(uint32_t)snd_call(
                    ops, 0x426958u, ent_idx, 0, 0);
                p0 = (uint8_t *)(uintptr_t)m171_rd32(ent, 0u);
                p1 = (uint8_t *)(uintptr_t)m171_rd32(p0, 0x10u);
                p2 = (uint8_t *)(uintptr_t)m171_rd32(p1, 0x20u);
                m171_wr32(s->snd_req_fa265c, 0u, 0x85u);
                m171_wr32(s->snd_req_fa265c, 4u, (uint32_t)i);
                req176_set_pos(s->snd_req_fa265c, pos);
                state = p2[0x0C];
                if (state == 1u && a176_rds32(s, 0xF89C3Cu) == 0
                    && a176_rds8(s, 0xF89C78u) == 0) {
                    a176_wr8(s, 0xF89C78u, 1u);
                    (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
                } else if (state == 2u && a176_rds8(s, 0xF89C78u) == 1) {
                    a176_wr8(s, 0xF89C78u, 0u);
                } else {
                    (void)snd_call(ops, 0x4AE6B4u, 1, 0, 0);
                }
                a176_wr32(s, 0xF89C3Cu, (uint32_t)p2[0x0C]);
            }
        } else if (sid == 0x91) {
            int32_t k;
            for (k = 0; k < 2; k++) {
                if (a176_rds8(s, base + 6u) == 0) {
                    m171_wr32(s->snd_req_fa265c, 0u, 0x91u);
                    m171_wr32(s->snd_req_fa265c, 4u, (uint32_t)k);
                    req176_set_pos(s->snd_req_fa265c,
                                   d176_ptr(s, 0x52BD74u + (uint32_t)k * 12u));
                    (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
                }
            }
        } else if (sid == 0x8E) {
            if (disabled == 0) {
                m171_wr32(s->snd_req_fa265c, 0u, 0x8Eu);
                m171_wr32(s->snd_req_fa265c, 4u, (uint32_t)i);
                req176_set_pos(s->snd_req_fa265c, pos);
                (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
            }
        } else if (sid == 0x90) {
            if (a176_rd8(s, 0xF89C73u) == 0u && disabled == 0) {
                m171_wr32(s->snd_req_fa265c, 0u, 0x90u);
                m171_wr32(s->snd_req_fa265c, 4u, (uint32_t)i);
                req176_set_pos(s->snd_req_fa265c, pos);
                (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
            }
        } else if (sid == 0x8B) {
            if (disabled == 0) {
                has_8b = 1u;
                memcpy(pts_8b[n_8b], pos, 12u);
                a176_wr32(s, 0xF89C80u, a176_rd32(s, 0xF89C80u) + 1u);
                n_8b++;
            }
        } else if (sid == 0x98) {
            if (disabled == 0) {
                has_98 = 1u;
                memcpy(pts_98[n_98], pos, 12u);
                n_98++;
            }
        }
    }

    m = a176_rd8(s, 0xF89DFCu);
    if (m == 0x0Bu) {
        int32_t bi, bd;
        a176_closest_point(&pts_8b[0][0], n_8b, a176_ptr(s, 0xF8C2B8u),
                           ops, &bi, &bd);
        m171_wr32(s->snd_req_fa265c, 0u, 0x8Bu);
        m171_wr32(s->snd_req_fa265c, 4u, 1u);
        if (bi != -1 && bi < 5 && bd != -1 && has_8b != 0u) {
            req176_set_pos(s->snd_req_fa265c, pts_8b[bi]);
            (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        }
        /* original falls through unconditionally to stop check (0x4AF961) */
        req176_stop_if_active(s, ops);
    } else if (m == 0x18u && a176_rd8(s, 0xF89C84u) == 0u) {
        int32_t bi, bd;
        a176_closest_point(&pts_98[0][0], n_98, a176_ptr(s, 0xF8C2B8u),
                           ops, &bi, &bd);
        m171_wr32(s->snd_req_fa265c, 0u, 0x98u);
        m171_wr32(s->snd_req_fa265c, 4u, 2u);
        if (bi != -1 && bi < 5 && bd != -1 && has_98 != 0u) {
            req176_set_pos(s->snd_req_fa265c, pts_98[bi]);
            (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        }
        /* original falls through unconditionally to stop check (0x4AFA9C) */
        req176_stop_if_active(s, ops);
        if (a176_rd8(s, 0xF8C1CAu) != 0u) {
            int32_t cnt = d176_rds32(s, 0x52BBE0u);
            if (cnt < 1) {
                int32_t r1 = snd_call(ops, 0x4C65D9u, 0, 0, 0);
                int32_t r2;
                int32_t pick;
                m171_wr32(s->snd_req_fa265c, 0u, 0x9Au);
                d176_wr32(s, 0x52BBE0u, (uint32_t)((r1 & 7) + 1));
                r2 = snd_call(ops, 0x4C65D9u, 0, 0, 0);
                pick = r2 % 8;
                req176_set_pos(s->snd_req_fa265c,
                               d176_ptr(s, 0x52BC60u + (uint32_t)pick * 12u));
                (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
            } else {
                d176_wr32(s, 0x52BBE0u, (uint32_t)(cnt - 1));
            }
        }
    } else if (m == 0x07u) {
        (void)snd_call(ops, 0x4B2740u, this_obj, 0, 0);
    } else if (m == 0x09u) {
        if (a176_rd8(s, 0xF89C69u) == 0u && a176_rd8(s, 0xF89C6Au) != 0u) {
            m171_wr32(s->snd_req_fa265c, 0u, 0x89u);
            (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
            m171_wr32(s->snd_req_fa265c, 0u, 0x88u);
            req176_stop_if_active(s, ops);
        }
        a176_wr8(s, 0xF89C6Au, a176_rd8(s, 0xF89C69u));
        a176_wr8(s, 0xF89C69u, 0u);
    } else if (a176_rd8(s, 0xF89C86u) != 0u) {
        int32_t bi, bd;
        a176_closest_point((const int32_t *)d176_ptr(s, 0x52BE28u), 7,
                           a176_ptr(s, 0xF8C2B8u), ops, &bi, &bd);
        m171_wr32(s->snd_req_fa265c, 4u, 7u + 0x1Eu);
        m171_wr32(s->snd_req_fa265c, 0u, 0x59u);
        if ((uint32_t)bd <= (uint32_t)(*s->dist_52c6e4)) {
            req176_set_pos(s->snd_req_fa265c,
                           d176_ptr(s, 0x52BE28u + (uint32_t)bi * 12u));
            (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        } else {
            req176_stop_if_active(s, ops);
        }
    } else if (m == 0x10u) {
        int32_t bi, bd;
        a176_closest_point((const int32_t *)d176_ptr(s, 0x52BDBCu), 9,
                           a176_ptr(s, 0xF8C2B8u), ops, &bi, &bd);
        m171_wr32(s->snd_req_fa265c, 0u, 0x8Eu);
        m171_wr32(s->snd_req_fa265c, 4u, 3u);
        if (bi != -1 && bi < 9 && bd != -1 && a176_rd8(s, 0xF89C73u) != 0u) {
            req176_set_pos(s->snd_req_fa265c,
                           d176_ptr(s, 0x52BDBCu + (uint32_t)bi * 12u));
            (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        } else {
            req176_stop_if_active(s, ops);
        }
        m171_wr32(s->snd_req_fa265c, 0u, 0x8Fu);
        if (a176_rd8(s, 0xF89C73u) != 0u
            && !(a176_rds16(s, 0xF8C094u) == 0x0E
                 && a176_rds32(s, 0xF8C2C4u) <= -24000
                 && a176_rds32(s, 0xF8C2CCu) <= 0x9150)) {
            m171_wr32(s->snd_req_fa265c, 4u, 2u);
            req176_set_pos(s->snd_req_fa265c, d176_ptr(s, 0x52BC08u));
            (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        } else {
            req176_stop_if_active(s, ops);
        }
    } else if (m == 0x18u && a176_rd8(s, 0xF89C84u) != 0u) {
        int32_t lz = a176_rds32(s, 0xF8C2C0u);
        int32_t zmin = d176_rds32(s, 0x52BC2Cu);
        int32_t zuse = lz > zmin ? lz : zmin;
        int32_t k, bi, bd;
        m171_wr32(s->snd_req_fa265c, 0u, 0x98u);
        m171_wr32(s->snd_req_fa265c, 4u, 1u);
        req176_set_pos(s->snd_req_fa265c, d176_ptr(s, 0x52BBFCu));
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        for (k = 0; k < 4; k++)
            d176_wr32(s, 0x52BC38u + (uint32_t)k * 12u, (uint32_t)zuse);
        a176_closest_point((const int32_t *)d176_ptr(s, 0x52BC30u), 4,
                           a176_ptr(s, 0xF8C2B8u), ops, &bi, &bd);
        m171_wr32(s->snd_req_fa265c, 4u, 1u);
        m171_wr32(s->snd_req_fa265c, 0u, 0x95u);
        req176_set_pos(s->snd_req_fa265c,
                       d176_ptr(s, 0x52BC30u + (uint32_t)bi * 12u));
        if (bi != -1 && bi < 4 && bd > -1)
            (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        else
            req176_stop_if_active(s, ops);
    } else if (m == 0x19u && a176_rd8(s, 0xF89C6Fu) != 0u) {
        m171_wr32(s->snd_req_fa265c, 0u, 0x9Fu);
        m171_wr32(s->snd_req_fa265c, 4u, 1u);
        req176_set_pos(s->snd_req_fa265c, d176_ptr(s, 0x52BBE4u));
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    }

    m171_wr32(s->snd_req_fa265c, 4u, 1u);
    m171_wr32(s->snd_req_fa265c, 0u, 0x9Cu);
    if (a176_rd8(s, 0xF8C25Cu) != 0u) {
        req176_set_pos(s->snd_req_fa265c, a176_ptr(s, 0xF8C250u));
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    } else {
        req176_stop_if_active(s, ops);
    }

    if (a176_rd8(s, 0xF8C1C9u) != 0u) {
        m171_wr32(s->snd_req_fa265c, 4u, 1u);
        req176_set_pos(s->snd_req_fa265c, a176_ptr(s, 0xF8C2B8u));
        m171_wr32(s->snd_req_fa265c, 0u, 0x82u);
        if (a176_rds32(s, 0xF89C7Cu) < 0x0C
            && a176_rds32(s, 0xF89C50u) > 0x190) {
            (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
            a176_wr32(s, 0xF89C50u, 0u);
            a176_wr32(s, 0xF89C7Cu, a176_rd32(s, 0xF89C7Cu) + 1u);
        } else {
            (void)snd_call(ops, 0x4AE6B4u, 1, 0, 0);
        }
        m171_wr32(s->snd_req_fa265c, 0u, 0x8Au);
        m171_wr32(s->snd_req_fa265c, 4u, 2u);
        req176_set_pos(s->snd_req_fa265c, d176_ptr(s, 0x52BDB0u));
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    }

    trig_14 = d176_rds32(s, 0x52BC14u);
    if (trig_14 >= 0 && trig_14 <= 3) {
        m171_wr32(s->snd_req_fa265c, 4u, 1u);
        m171_wr32(s->snd_req_fa265c, 0u, 0x81u);
        req176_set_pos(s->snd_req_fa265c,
                       d176_ptr(s, 0x52BD50u + (uint32_t)trig_14 * 12u));
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    }

    trig_18 = d176_rds32(s, 0x52BC18u);
    if (trig_18 == 2) {
        m171_wr32(s->snd_req_fa265c, 4u, 2u);
        m171_wr32(s->snd_req_fa265c, 0u, 0x77u);
        if (a176_rd8(s, 0xF8C2D1u) != 0u)
            req176_set_pos(s->snd_req_fa265c, a176_ptr(s, 0xF8C2B8u));
        else
            req176_set_pos(s->snd_req_fa265c, d176_ptr(s, 0x52BC20u));
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    } else if (trig_18 == 5 || trig_18 == 4) {
        m171_wr32(s->snd_req_fa265c, 4u, 4u);
        m171_wr32(s->snd_req_fa265c, 0u, 0x77u);
        if (a176_rd8(s, 0xF8C2D1u) != 0u) {
            req176_set_pos(s->snd_req_fa265c, a176_ptr(s, 0xF8C2B8u));
            (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        } else {
            int32_t bi, bd;
            uint32_t tbl_va = d176_rds32(s, 0x52BC18u) == 4
                              ? 0x52BD08u : 0x52BCC0u;
            a176_closest_point((const int32_t *)d176_ptr(s, tbl_va), 6,
                               a176_ptr(s, 0xF8C2B8u), ops, &bi, &bd);
            if (bi != -1 && bi < 6 && bd > -1) {
                uint32_t pick_va = d176_rds32(s, 0x52BC18u) == 4
                                   ? 0x52BD08u : 0x52BCC0u;
                req176_set_pos(s->snd_req_fa265c,
                               d176_ptr(s, pick_va + (uint32_t)bi * 12u));
                m171_wr32(s->snd_req_fa265c, 0x0Cu, 0x3Cu);
                (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
            } else {
                req176_stop_if_active(s, ops);
            }
        }
    }
}

/* =========================================================================
 * Batch 177: 35 SP sub-ticks beneath 0x433F70 (177a leaves/clusters +
 * 177b camera subsystem & demolition/shatter FX).
 * ========================================================================= */

static int16_t m177_rds16(const uint8_t *p, size_t off)
{
    uint16_t v;
    memcpy(&v, p + off, sizeof v);
    return (int16_t)v;
}

static void m177_wr16(uint8_t *p, size_t off, int16_t v)
{
    uint16_t u = (uint16_t)v;
    memcpy(p + off, &u, sizeof u);
}

static int32_t m177_rds32(const uint8_t *p, size_t off)
{
    return (int32_t)m171_rd32(p, off);
}

static int32_t m177_approach(const ow_sound_ops *ops, int32_t cur, int32_t tgt,
                             int32_t rate)
{
    return snd_call(ops, 0x4C650Cu, cur, tgt, rate);
}

static int32_t m177_ang_approach(const ow_sound_ops *ops, int32_t cur,
                                 int32_t tgt, int32_t rate)
{
    return snd_call(ops, 0x4C6404u, cur, tgt, rate);
}

static uint32_t m177_isqrt(int32_t n)
{
    uint32_t rem = (uint32_t)n;
    uint32_t root = 0u;
    uint32_t bit = 0x40000000u;
    while (bit != 0u) {
        int32_t d = (int32_t)(rem - bit);
        if (d >= 0) {
            d = (int32_t)((uint32_t)d - root);
            if (d >= 0) {
                rem = (uint32_t)d;
                root = (root >> 1) | bit;
                bit >>= 2;
                continue;
            }
        }
        root >>= 1;
        bit >>= 2;
    }
    return root;
}

/* 177a: tiny leaves (0x4E1AF8, 0x4B5F08, 0x473B50, 0x4B5F18, 0x4B5F20,
 * 0x4B5F28, 0x4A2AEC). */

void ow_camera_set_look_target(const int32_t *pos, int32_t idx,
                               uint8_t *const *views_12d6cc8)
{
    uint8_t *v;
    if (idx >= 2)
        return;
    v = views_12d6cc8[idx];
    if (v == NULL)
        return;
    m171_wr32(v, 0xECu, (uint32_t)pos[0]);
    m171_wr32(views_12d6cc8[idx], 0xF0u, (uint32_t)pos[1]);
    m171_wr32(views_12d6cc8[idx], 0xF4u, (uint32_t)pos[2]);
}

void ow_sound_set_player_pos(const int32_t *pos, int32_t *dst_f8c2c4)
{
    memcpy(dst_f8c2c4, pos, 12u);
}

int32_t ow_player_health_pct(const uint8_t *player)
{
    int32_t hp = (int32_t)m177_rds16(player, 0x20u);
    int32_t max_hp = (int32_t)m177_rds16(player, 0x22u);
    return (hp * 100) / max_hp;
}

void ow_sound_set_player_hp(int32_t hp, int32_t *hp_f8c1ec)
{
    *hp_f8c1ec = hp;
}

void ow_sound_set_underwater(uint8_t flag, uint8_t *flag_f8c2d1)
{
    *flag_f8c2d1 = flag;
}

void ow_sound_set_splash_state(uint8_t active, const ow_splash_globals *g,
                               const ow_sound_ops *ops)
{
    if (active != 0u && *g->splash_f8c2d0 == 0u) {
        m171_wr32(g->snd_req_fa265c, 0u, 0x53u);
        req176_set_pos(g->snd_req_fa265c, g->player_pos_f8c2c4);
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    } else if (active == 0u) {
        m171_wr32(g->snd_req_fa265c, 0u, 0x80u);
        if (snd_call(ops, 0x4D03CCu, *g->snd_dev_135638c, 0, 0) != 0) {
            int32_t sid = m177_rds32(g->snd_req_fa265c, 0u);
            if (sid != -1)
                (void)snd_call(ops, 0x4CD044u, sid, 0, 0);
        }
        if (*g->splash_f8c2d0 != 0u) {
            m171_wr32(g->snd_req_fa265c, 0u, 0x6Cu);
            req176_set_pos(g->snd_req_fa265c, g->player_pos_f8c2c4);
            (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        }
    }
    *g->splash_f8c2d0 = active;
}

void ow_mission_voice_timer_tick(const ow_voice_timer_globals *g,
                                 const ow_sound_ops *ops)
{
    int32_t dt = (int32_t)(int16_t)snd_call(ops, 0x4CC53Cu, 0, 0, 0);
    int32_t t = *g->timer_f852bc + dt;
    *g->timer_f852bc = t;
    if (t >= 0x2BC) {
        *g->state_f852b8 = 0x13u;
        *g->voice_id_52bbcc = -1;
        *g->timer_f852bc = 0x2BC;
    }
}

/* 177a: powerup respawn & net event queue (0x466F28, 0x46E01C). */

void ow_net_queue_event4(uint8_t type, uint8_t param,
                         const ow_net_event4_globals *g,
                         const ow_sound_ops *ops)
{
    int32_t pos = *g->pos_7205f8;
    if (pos < 0x201) {
        uint8_t *dst = g->buf_71f3e0 + (*g->slot_720630) * 0x24C + pos;
        dst[0] = 0x2Au;
        dst[1] = type;
        dst[2] = param;
        dst[3] = 0u;
        *g->pos_7205f8 = pos + 4;
    } else {
        (void)snd_call(ops, 0x455578u, 0, 0, 0);
    }
}

void ow_powerup_respawn_tick(int32_t dt, const ow_powerup_respawn_globals *g,
                             const ow_sound_ops *ops)
{
    int32_t cnt;
    int32_t idx;
    uint8_t *slot;
    int16_t t;

    if (*g->enabled_7210d2 == 0u)
        return;
    cnt = (int32_t)(*g->count_7210d0);
    if (cnt < 1)
        return;
    if ((uint8_t)snd_call(ops, 0x455578u, 0, 0, 0) != 0u
        && snd_call(ops, 0x4555D0u, 0, 0, 0) == 0)
        return;

    t = (int16_t)(*g->timer_7210d4 + (int16_t)dt);
    *g->timer_7210d4 = t;
    if ((int32_t)t < 0x4B0)
        return;

    *g->timer_7210d4 = 0;
    idx = snd_call(ops, 0x4C65D9u, 0, 0, 0) % (int32_t)(*g->count_7210d0);
    slot = g->slots_7211e8 + (size_t)idx * 0x94u;
    if (slot[0] != 0u) {
        *g->timer_7210d4 = (int16_t)(*g->timer_7210d4 + 0x258);
        return;
    }
    slot[0] = 1u;
    slot[1] = 0u;
    if ((uint8_t)snd_call(ops, 0x455578u, 0, 0, 0) != 0u
        && snd_call(ops, 0x4555D0u, 0, 0, 0) != 0) {
        (void)snd_call(ops, 0x466F28u, 0x11, (int32_t)(uint8_t)idx, 0);
    }
}

/* 177a: target overlay tick & unit slot (0x436740, 0x438B88). */

void *ow_unit_slot_436740(int32_t idx, const int32_t *count_64b5e8,
                          void *const *table_64b1dc)
{
    if (idx < *count_64b5e8)
        return table_64b1dc[idx];
    return NULL;
}

void ow_target_overlay_tick(const ow_target_overlay_globals *g,
                            const ow_sound_ops *ops)
{
    int32_t dt;
    int i;

    if (*g->enabled_527c48 == 0u)
        return;
    dt = (int32_t)(int16_t)snd_call(ops, 0x4CC53Cu, 0, 0, 0);

    for (i = 0; i < 8; i++) {
        uint8_t *s = g->slots_6574b8 + (size_t)i * 0x24u;
        int32_t rem = m177_rds32(s, 0x14u);
        int32_t kind;
        int32_t hp, max_hp;

        if (rem < 1)
            continue;
        rem -= dt;
        if (rem < 0)
            rem = 0;
        m171_wr32(s, 0x14u, (uint32_t)rem);

        kind = (int32_t)(int8_t)s[0x18];
        if (kind == 0) {
            const uint8_t *u = (const uint8_t *)(uintptr_t)(uint32_t)snd_call(
                ops, 0x436740u, m177_rds32(s, 0x1Cu), 0, 0);
            hp = (int32_t)m177_rds16(u, 0x20u);
            max_hp = (int32_t)m177_rds16(u, 0x22u);
            /* 0x48257C is a 4-byte inline getter: return u + 0x24 */
            m171_wr32(s, 0x00u, m171_rd32(u, 0x24u));
            m171_wr32(s, 0x04u, m171_rd32(u, 0x28u));
            m171_wr32(s, 0x08u, m171_rd32(u, 0x2Cu));
            m171_wr32(s, 0x20u, 0xC0u);
        } else if (kind == 1) {
            const uint8_t *e = (const uint8_t *)(uintptr_t)(uint32_t)snd_call(
                ops, 0x426958u, m177_rds32(s, 0x1Cu), 0, 0);
            hp = (int32_t)m177_rds16(e, 0x0Eu);
            max_hp = (int32_t)m177_rds16(e, 0x0Cu);
            m171_wr32(s, 0x00u, m171_rd32(e, 0x1Cu));
            m171_wr32(s, 0x04u, m171_rd32(e, 0x20u));
            m171_wr32(s, 0x08u, m171_rd32(e, 0x24u));
            m171_wr32(s, 0x20u, m171_rd32(e, 0x14u));
        } else {
            m171_wr32(s, 0x14u, 0u);
            continue;
        }

        if (hp < 1) {
            m171_wr32(s, 0x14u, 0u);
        } else if (max_hp < 0x20) {
            int32_t bar = (int32_t)((16.0f / (float)max_hp) * (float)hp);
            if (bar > 0x10)
                bar = 0x10;
            m171_wr32(s, 0x0Cu, 0x10u);
            m171_wr32(s, 0x10u, (uint32_t)bar);
        } else {
            m171_wr32(s, 0x0Cu, (uint32_t)(max_hp >> 1));
            m171_wr32(s, 0x10u, (uint32_t)(hp >> 1));
            if (max_hp > 0x80) {
                int32_t bar = (int32_t)((64.0f / (float)max_hp) * (float)hp);
                if (bar > 0x40)
                    bar = 0x40;
                m171_wr32(s, 0x0Cu, 0x40u);
                m171_wr32(s, 0x10u, (uint32_t)bar);
            }
        }
    }
}

/* 177a: door anim cluster (0x4AE940, 0x4AF21C, 0x4AF264, 0x4235A0). */

void ow_sound_stop_current(const int32_t *snd_dev_135638c,
                           const int32_t *snd_req_id_fa265c,
                           const ow_sound_ops *ops)
{
    if (snd_call(ops, 0x4D03CCu, *snd_dev_135638c, 0, 0) != 0) {
        int32_t sid = *snd_req_id_fa265c;
        if (sid != -1)
            (void)snd_call(ops, 0x4CD044u, sid, 0, 0);
    }
}

void *ow_sound_door_pos_get(int32_t idx, uint8_t *table_f89c88)
{
    if (idx < 0x1E)
        return table_f89c88 + (ptrdiff_t)idx * 12;
    return NULL;
}

void *ow_sound_special_door_pos(void *pos_f89df0)
{
    return pos_f89df0;
}

void ow_door_anim_tick(const ow_door_anim_globals *g,
                       const ow_sound_ops *ops)
{
    int32_t i;
    for (i = 0; i < 0x14; i++) {
        uint8_t *e = g->doors_647754 + (size_t)i * 0x14u;
        int32_t st;

        if (e[0x11] == 0u)
            continue;
        st = (int32_t)(int8_t)e[0x10];
        if (st == 0)
            continue;

        if (st == 2) {
            uint8_t *n = (uint8_t *)(uintptr_t)m171_rd32(e, 0u);
            if (n != NULL) {
                int32_t last = (int32_t)n[6] - 1;
                if ((int32_t)n[7] < last) {
                    n[7] = (uint8_t)(n[7] + 1u);
                } else {
                    m171_wr32(e, 8u, 0x78u);
                    e[0x10] = 1u;
                }
            }
        } else if (st == 3) {
            uint8_t *n = (uint8_t *)(uintptr_t)m171_rd32(e, 0u);
            if (n != NULL) {
                if (n[7] > 0u)
                    n[7] = (uint8_t)(n[7] - 1u);
                else
                    e[0x10] = 0u;
            }
        } else if (e[4] != 0u && st == 1) {
            int32_t dt = (int32_t)(int16_t)snd_call(ops, 0x4CC53Cu, 0, 0, 0);
            int32_t t = m177_rds32(e, 8u) - dt;
            m171_wr32(e, 8u, (uint32_t)t);
            if (t < 1) {
                int32_t id = m177_rds32(e, 0x0Cu);
                const int32_t *pos;
                uint32_t get_va = (id == 0x1B69 || id == 0x1B66)
                                  ? 0x4AF264u : 0x4AF21Cu;
                m171_wr32(e, 8u, 0u);
                pos = (const int32_t *)(uintptr_t)(uint32_t)snd_call(
                    ops, get_va, (int32_t)(*g->sound_obj_a045a4), i, 0);
                if (pos != NULL) {
                    if (pos[0] == 0 && pos[1] == 0x280
                        && pos[2] == -0x65E0) {
                        m171_wr32(g->snd_req_fa265c, 0u, 0x5Cu);
                        m171_wr32(g->snd_req_fa265c, 4u, 0x14Du);
                        (void)snd_call(ops, 0x4AE940u,
                                       (int32_t)(*g->sound_obj_a045a4), 0, 0);
                    } else {
                        m171_wr32(g->snd_req_fa265c, 0u, 0x6Eu);
                        req176_set_pos(g->snd_req_fa265c, pos);
                        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
                    }
                }
                e[0x10] = 3u;
            }
        }
    }
}

/* 177a: patrol mover cluster (0x49DF20, 0x4B6A94, 0x427D84). */

void ow_vec3_look_angles(int16_t *out, const int32_t *from, const int32_t *to,
                         const ow_sound_ops *ops)
{
    int32_t dx = to[0] - from[0];
    int32_t dy = to[1] - from[1];
    int32_t dz = to[2] - from[2];
    int32_t to_xy[3];
    int32_t from_xy[3];
    int32_t hdist, yaw, pitch;

    to_xy[0] = to[0];
    to_xy[1] = to[1];
    to_xy[2] = 0;
    from_xy[0] = from[0];
    from_xy[1] = from[1];
    from_xy[2] = 0;
    hdist = snd_call(ops, 0x4C68B8u, (int32_t)(uintptr_t)to_xy,
                     (int32_t)(uintptr_t)from_xy, 0);
    yaw = (snd_call(ops, 0x4C52BCu, dx, dy, 0) + 0x1000) % 0x1000;
    pitch = -snd_call(ops, 0x4C52BCu, dz, hdist, 0);
    out[0] = (int16_t)pitch;
    out[1] = 0;
    out[2] = (int16_t)yaw;
}

uint8_t ow_sound_emitter_set_pos(int8_t slot, const int32_t *pos,
                                 uint8_t *emitters_f8bb54)
{
    ptrdiff_t off = (ptrdiff_t)slot * 24;
    if (emitters_f8bb54[off + 0x14] == 0u)
        return 0xFFu;
    memcpy(emitters_f8bb54 + off + 8, pos, 12u);
    return 0u;
}

void ow_patrol_mover_tick(const ow_patrol_mover_globals *g,
                          ow_ret_f32_cb get_dt_scaled,
                          const ow_sound_ops *ops)
{
    float dt = get_dt_scaled();
    int32_t idx = *g->ent_idx_648850;
    uint8_t *ent;
    uint8_t *node;
    double nt;
    float t, omt;
    int16_t ang[3];
    int32_t pos[3];
    int32_t prev, next;
    int8_t em_slot;
    int32_t lp;
    uint8_t *pr;

    if (idx < 0)
        return;
    ent = g->entities_647920 + (size_t)idx * 44u;
    if ((int32_t)m177_rds16(ent, 0x0Eu) < 1 || ent[0x28] == 0u)
        return;

    nt = (double)dt * 0.05 + (double)(*g->t_648884);
    *g->t_648884 = (float)nt;
    if (!(1.0 > nt)) {
        int32_t cur_next = *g->next_64888c;
        *g->prev_648888 = cur_next;
        *g->t_648884 = 0.0f;
        cur_next++;
        *g->next_64888c = (cur_next > 3) ? 0 : cur_next;
    }

    node = *g->node_648890;
    if (node == NULL)
        return;

    prev = *g->prev_648888;
    next = *g->next_64888c;
    (void)snd_call(ops, 0x49DF20u, (int32_t)(uintptr_t)ang,
                   (int32_t)(uintptr_t)(g->wps_648854 + (size_t)prev * 3u),
                   (int32_t)(uintptr_t)(g->wps_648854 + (size_t)next * 3u));
    (void)snd_call(ops, 0x4C5DB0u, (int32_t)(uintptr_t)ang,
                   (int32_t)(uintptr_t)(*g->node_648890 + 4u), 0);

    prev = *g->prev_648888;
    next = *g->next_64888c;
    t = *g->t_648884;
    omt = 1.0f - t;
    node = *g->node_648890;
    pos[0] = (int32_t)((float)g->wps_648854[(size_t)prev * 3u + 0u] * omt
                       + (float)g->wps_648854[(size_t)next * 3u + 0u] * t);
    m171_wr32(node, 0x28u, (uint32_t)pos[0]);
    pos[1] = (int32_t)((float)g->wps_648854[(size_t)prev * 3u + 1u] * omt
                       + (float)g->wps_648854[(size_t)next * 3u + 1u] * t);
    m171_wr32(node, 0x2Cu, (uint32_t)pos[1]);
    pos[2] = (int32_t)((float)g->wps_648854[(size_t)prev * 3u + 2u] * omt
                       + (float)g->wps_648854[(size_t)next * 3u + 2u] * t);
    m171_wr32(node, 0x30u, (uint32_t)pos[2]);

    ent = g->entities_647920 + (size_t)(*g->ent_idx_648850) * 44u;
    m171_wr32(ent, 0x1Cu, (uint32_t)pos[0]);
    m171_wr32(ent, 0x20u, (uint32_t)pos[1]);
    m171_wr32(ent, 0x24u, (uint32_t)pos[2]);
    ent[0x28] = 1u;

    em_slot = (int8_t)ent[0x19];
    if (em_slot >= 0) {
        (void)snd_call(ops, 0x4B6A94u, (int32_t)(*g->sound_obj_a045a4),
                       (int32_t)em_slot, (int32_t)(uintptr_t)pos);
    }

    lp = snd_call(ops, 0x435AF0u, 0, 0, 0);
    pr = (uint8_t *)(uintptr_t)(uint32_t)snd_call(ops, 0x47271Cu, lp, 0, 0);
    if (snd_call(ops, 0x4C68B8u, (int32_t)(uintptr_t)(pr + 0x298u),
                 (int32_t)(uintptr_t)pos, 0) < 0x1C0) {
        int32_t px = m177_rds32(pr, 0x298u);
        int32_t py = m177_rds32(pr, 0x29Cu);
        int32_t pz = m177_rds32(pr, 0x2A0u);
        m171_wr32(pr, 0x298u, (uint32_t)(px > pos[0] ? px + 0x40 : px - 0x40));
        m171_wr32(pr, 0x29Cu, (uint32_t)(py > pos[1] ? py + 0x40 : py - 0x40));
        if (pos[2] + 0x60 < pz)
            m171_wr32(pr, 0x2A0u, (uint32_t)(pz + 0x40));
    }
}

/* 177b: camera subsystem (0x4C6404, 0x4C8F38, 0x4E1B78, 0x4E1BD0,
 * 0x4A8458, 0x4A690C). */

int32_t ow_angle_approach_i16(int32_t cur, int32_t tgt, int32_t rate,
                              const ow_sound_ops *ops)
{
    int32_t diff = tgt - cur;
    int32_t fscale, step, next;

    while (diff >= 0x7FF)
        diff -= 0xFFF;
    while (diff < -0x7FF)
        diff += 0xFFF;

    if ((cur > 0x400 && tgt < -0x400) || (cur < -0x400 && tgt > 0x400))
        tgt = cur + diff;

    fscale = snd_call(ops, 0x4CC544u, 0, 0, 0);
    step = ((diff * rate * 20) / fscale) / 100;
    next = cur + step;

    if (next == cur) {
        if (cur != tgt)
            next = (diff > 0) ? (cur + 1) : (cur - 1);
    } else if (cur < tgt) {
        if (next > tgt)
            next = tgt;
    } else {
        if (next < tgt)
            next = tgt;
    }

    while (next >= 0x7FF)
        next -= 0xFFF;
    while (next < -0x7FF)
        next += 0xFFF;
    return next;
}

int32_t ow_world_raycast(int32_t a0, int32_t a1, int32_t a2, int32_t a3,
                         int32_t st0, int32_t st1, uint32_t *flag_f8d390,
                         const ow_sound_ops *ops)
{
    ow_cb_args a;
    int32_t cur_node;

    *flag_f8d390 = 0u;
    cur_node = snd_call(ops, 0x4CC834u, 0, 0, 0);
    memset(&a, 0, sizeof a);
    a.eax = a0;
    a.edx = a1;
    a.ebx = a2;
    a.ecx = a3;
    a.stack[0] = st0;
    a.stack[1] = st1;
    a.stack[2] = cur_node;
    return ops->call_regs(0x4C8FD0u, &a);
}

void ow_view_set_angles(const void *ang, int32_t idx,
                        uint8_t *const *views_12d6cd0)
{
    if (idx < 2 && views_12d6cd0[idx] != NULL)
        memcpy(views_12d6cd0[idx] + 0xE4u, ang, 8u);
}

void ow_view_set_pos(const void *pos, int32_t idx,
                     uint8_t *const *views_12d6cd0)
{
    if (idx < 2 && views_12d6cd0[idx] != NULL)
        memcpy(views_12d6cd0[idx] + 0xECu, pos, 12u);
}

void ow_camera_wall_clip(uint8_t *player, const ow_camera_globals *g,
                         const ow_sound_ops *ops)
{
    const uint8_t *f8 = (const uint8_t *)(uintptr_t)m171_rd32(player, 0xF8u);
    ow_cb_args a;
    const uint8_t *res;

    memset(&a, 0, sizeof a);
    a.eax = (int32_t)m177_rds16(f8, 0x16Cu);
    a.edx = 0;
    a.ebx = (int32_t)(uintptr_t)(player + 0x254u);
    a.ecx = (int32_t)(uintptr_t)(player + 0x37Cu);
    a.stack[0] = 0;
    a.stack[1] = 0;
    res = (const uint8_t *)(uintptr_t)(uint32_t)ops->call_regs(0x4C8F38u, &a);

    if (m177_rds32(res, 0u) == 0) {
        m171_wr32(player, 0x390u, 0u);
        return;
    }

    m171_wr32(player, 0x390u, m171_rd32(player, 0x390u) + 1u);
    m171_wr32(player, 0x37Cu, m171_rd32(res, 0x24u));
    m171_wr32(player, 0x380u, m171_rd32(res, 0x28u));
    m171_wr32(player, 0x384u, m171_rd32(res, 0x2Cu));

    g->tmp_in_f853c8[0] = m177_rds32(player, 0x37Cu) - m177_rds32(player, 0x254u);
    g->tmp_in_f853c8[1] = m177_rds32(player, 0x380u) - m177_rds32(player, 0x258u);
    g->tmp_in_f853c8[2] = m177_rds32(player, 0x384u) - m177_rds32(player, 0x25Cu);
    (void)snd_call(ops, 0x4C6610u, (int32_t)(uintptr_t)g->mat_f853e8,
                   (int32_t)(uintptr_t)g->tmp_in_f853c8,
                   (int32_t)(uintptr_t)g->tmp_out_f853dc);

    g->tmp_out_f853dc[1] += 0x60;
    if (g->tmp_out_f853dc[1] > -0x80)
        g->tmp_out_f853dc[1] = -0x80;

    g->tmp_in_f853c8[0] = g->tmp_out_f853dc[0];
    g->tmp_in_f853c8[1] = g->tmp_out_f853dc[1];
    g->tmp_in_f853c8[2] = g->tmp_out_f853dc[2];
    (void)snd_call(ops, 0x4C6684u, (int32_t)(uintptr_t)g->mat_f853e8,
                   (int32_t)(uintptr_t)g->tmp_in_f853c8,
                   (int32_t)(uintptr_t)g->tmp_out_f853dc);

    m171_wr32(player, 0x37Cu,
              (uint32_t)(m177_rds32(player, 0x254u) + g->tmp_out_f853dc[0]));
    m171_wr32(player, 0x380u,
              (uint32_t)(m177_rds32(player, 0x258u) + g->tmp_out_f853dc[1]));
    m171_wr32(player, 0x384u,
              (uint32_t)(m177_rds32(player, 0x25Cu) + g->tmp_out_f853dc[2]));

    if (player[0x19] == 0u) {
        int32_t min_z = m177_rds32(player, 0x25Cu) + 0x60;
        if (min_z > m177_rds32(player, 0x384u))
            m171_wr32(player, 0x384u, (uint32_t)min_z);
    }
}

void ow_camera_tick(uint8_t *p, const ow_camera_globals *g,
                    const ow_sound_ops *ops)
{
    uint8_t mod;
    uint8_t mode_u;
    int32_t fscale;

    mod = (uint8_t)snd_call(ops, 0x4CDC84u, 0x55, 0, 0);

    if ((uint8_t)snd_call(ops, 0x4CDC84u, 0x52, 0, 0) != 0u) {
        if (mod != 0u) {
            if (p[0x3A] != 0u) {
                m177_wr16(p, 0x352u, 0);
                m177_wr16(p, 0x354u, 0x400);
                m177_wr16(p, 0x350u, 0);
            } else {
                m177_wr16(p, 0x34Cu, (int16_t)m177_ang_approach(
                    ops, (int32_t)m177_rds16(p, 0x34Cu),
                    m177_rds32(p, 0x358u), 2));
            }
        } else {
            m177_wr16(p, 0x34Cu, (int16_t)m177_ang_approach(
                ops, (int32_t)m177_rds16(p, 0x34Cu), 0, 0x12));
        }
    } else if ((uint8_t)snd_call(ops, 0x4CDC84u, 0x53, 0, 0) != 0u
               && mod != 0u) {
        if (p[0x3A] != 0u) {
            m177_wr16(p, 0x352u, 0);
            m177_wr16(p, 0x354u, -0x400);
            m177_wr16(p, 0x350u, 0);
        } else {
            m177_wr16(p, 0x34Cu, (int16_t)m177_ang_approach(
                ops, (int32_t)m177_rds16(p, 0x34Cu),
                -m177_rds32(p, 0x358u), 2));
        }
    } else {
        m177_wr16(p, 0x34Cu, (int16_t)m177_ang_approach(
            ops, (int32_t)m177_rds16(p, 0x34Cu), 0, 0x12));
    }

    if ((uint8_t)snd_call(ops, 0x4CDC84u, 0x50, 0, 0) != 0u) {
        if (mod != 0u) {
            if (p[0x3A] != 0u) {
                m177_wr16(p, 0x352u, 0);
                m177_wr16(p, 0x354u, 0);
                m177_wr16(p, 0x350u, 0x400);
            } else {
                m177_wr16(p, 0x348u, (int16_t)m177_ang_approach(
                    ops, (int32_t)m177_rds16(p, 0x348u),
                    m177_rds32(p, 0x358u), 2));
            }
        } else {
            m177_wr16(p, 0x348u, (int16_t)m177_ang_approach(
                ops, (int32_t)m177_rds16(p, 0x348u), 0, 0x12));
        }
    } else if ((uint8_t)snd_call(ops, 0x4CDC84u, 0x51, 0, 0) != 0u
               && mod != 0u) {
        if (p[0x3A] != 0u) {
            m177_wr16(p, 0x352u, 0);
            m177_wr16(p, 0x354u, 0);
            m177_wr16(p, 0x350u, -0x400);
        } else {
            m177_wr16(p, 0x348u, (int16_t)m177_ang_approach(
                ops, (int32_t)m177_rds16(p, 0x348u),
                -m177_rds32(p, 0x358u), 2));
        }
    } else {
        m177_wr16(p, 0x348u, (int16_t)m177_ang_approach(
            ops, (int32_t)m177_rds16(p, 0x348u), 0, 0x12));
    }

    if ((uint8_t)snd_call(ops, 0x4CDC84u, 0x54, 0, 0) != 0u) {
        if (p[0x3A] != 0u) {
            m177_wr16(p, 0x352u, 0);
            m177_wr16(p, 0x354u, 0x800);
            m177_wr16(p, 0x350u, 0);
        } else {
            m177_wr16(p, 0x34Au, 0);
            m177_wr16(p, 0x34Cu, 0);
            m177_wr16(p, 0x350u, 0);
            m177_wr16(p, 0x352u, 0);
            m177_wr16(p, 0x354u, 0);
            m177_wr16(p, 0x348u, 0);
        }
    }

    fscale = snd_call(ops, 0x4CC544u, 0, 0, 0);
    m177_wr16(p, 0x350u, (int16_t)((int32_t)m177_rds16(p, 0x350u)
                                   + ((int32_t)m177_rds16(p, 0x348u) * 20)
                                     / fscale));
    fscale = snd_call(ops, 0x4CC544u, 0, 0, 0);
    m177_wr16(p, 0x354u, (int16_t)((int32_t)m177_rds16(p, 0x354u)
                                   + ((int32_t)m177_rds16(p, 0x34Cu) * 20)
                                     / fscale));

    mode_u = p[3];
    if (mode_u == 0x0Au) {
        m171_wr32(p, 0x364u, m171_rd32(p, 0x254u));
        m171_wr32(p, 0x368u, m171_rd32(p, 0x258u));
        m171_wr32(p, 0x36Cu, (uint32_t)(m177_rds32(p, 0x25Cu) + 0x60));
        m177_wr16(p, 0x35Cu, m177_rds16(p, 0x268u));
        m177_wr16(p, 0x35Eu, m177_rds16(p, 0x26Au));
        m177_wr16(p, 0x360u, m177_rds16(p, 0x26Cu));
    } else if (mode_u == 0x0Bu || mode_u == 0x0Cu || mode_u == 0x0Fu) {
        int32_t mode_s = (int32_t)(int8_t)p[3];
        const void *off_vec;
        int32_t z_rate;

        g->prev_pos_f85418[0] = m177_rds32(p, 0x364u);
        g->prev_pos_f85418[1] = m177_rds32(p, 0x368u);
        g->prev_pos_f85418[2] = m177_rds32(p, 0x36Cu);

        g->tmp_ang_f853d4[0] = (int16_t)(m177_rds16(p, 0x268u)
                                         + m177_rds16(p, 0x350u));
        g->tmp_ang_f853d4[1] = 0;
        g->tmp_ang_f853d4[2] = (int16_t)(m177_rds16(p, 0x26Cu)
                                         + m177_rds16(p, 0x354u));
        (void)snd_call(ops, 0x4C5DB0u, (int32_t)(uintptr_t)g->tmp_ang_f853d4,
                       (int32_t)(uintptr_t)g->mat_f853e8, 0);

        if (p[0x32] != 0u) {
            if (p[5] != 0u) {
                g->tmp_in_f853c8[0] = 0;
                g->tmp_in_f853c8[1] = -0x780;
                g->tmp_in_f853c8[2] = 0x140;
                off_vec = g->tmp_in_f853c8;
            } else {
                off_vec = p + 0x318u;
            }
        } else if (mode_s == 0x0F) {
            int32_t pitch = (int32_t)m177_rds16(p, 0x35Cu);
            int32_t tgt = (pitch > 0x355 || pitch < -0x355) ? 0x20 : 0x80;
            m171_wr32(p, 0x344u,
                      (uint32_t)m177_approach(ops, m177_rds32(p, 0x344u),
                                              tgt, 6));
            off_vec = p + 0x33Cu;
        } else if (mode_s == 0x0B) {
            int32_t pitch = (int32_t)m177_rds16(p, 0x35Cu);
            int32_t tgt = (pitch > 0x355 || pitch < -0x355) ? 0x40 : 0xA0;
            m171_wr32(p, 0x314u,
                      (uint32_t)m177_approach(ops, m177_rds32(p, 0x314u),
                                              tgt, 6));
            off_vec = p + 0x30Cu;
        } else if (mode_s == 0x0C) {
            int32_t pitch = (int32_t)m177_rds16(p, 0x35Cu);
            int32_t tgt = (pitch > 0x2AA || pitch < -0x2AA) ? 0x20 : 0x100;
            m171_wr32(p, 0x320u,
                      (uint32_t)m177_approach(ops, m177_rds32(p, 0x320u),
                                              tgt, 0x0A));
            off_vec = p + 0x318u;
        } else {
            off_vec = p + 0x33Cu;
        }

        (void)snd_call(ops, 0x4C6684u, (int32_t)(uintptr_t)g->mat_f853e8,
                       (int32_t)(uintptr_t)off_vec,
                       (int32_t)(uintptr_t)(p + 0x37Cu));
        m171_wr32(p, 0x37Cu,
                  (uint32_t)(m177_rds32(p, 0x37Cu) + m177_rds32(p, 0x254u)));
        m171_wr32(p, 0x380u,
                  (uint32_t)(m177_rds32(p, 0x380u) + m177_rds32(p, 0x258u)));
        m171_wr32(p, 0x384u,
                  (uint32_t)(m177_rds32(p, 0x384u) + m177_rds32(p, 0x25Cu)));
        (void)snd_call(ops, 0x4A8458u, (int32_t)(uintptr_t)p, 0, 0);

        if (p[0x32] != 0u) {
            m171_wr32(p, 0x388u, 2u);
        } else if (m177_rds32(p, 0x390u) != 0 || p[5] != 0u) {
            m171_wr32(p, 0x388u, 0x1Au);
        } else if ((snd_call(ops, 0x4CC55Cu, 0, 0, 0) & 7) != 0) {
            int32_t sm = m177_rds32(p, 0x388u) + 1;
            if (sm >= 0x5A)
                sm = 0x5A;
            m171_wr32(p, 0x388u, (uint32_t)sm);
        }

        m171_wr32(p, 0x364u, (uint32_t)m177_approach(
            ops, m177_rds32(p, 0x364u), m177_rds32(p, 0x37Cu),
            m177_rds32(p, 0x388u)));
        m171_wr32(p, 0x368u, (uint32_t)m177_approach(
            ops, m177_rds32(p, 0x368u), m177_rds32(p, 0x380u),
            m177_rds32(p, 0x388u)));

        mode_s = (int32_t)(int8_t)p[3];
        if (mode_s == 0x0F)
            z_rate = 0x12;
        else if (p[0x32] != 0u)
            z_rate = 2;
        else
            z_rate = 0x1A;
        m171_wr32(p, 0x36Cu, (uint32_t)m177_approach(
            ops, m177_rds32(p, 0x36Cu), m177_rds32(p, 0x384u), z_rate));

        if (p[0x32] == 0u && p[0x2A] == 0u) {
            g->tmp_in_f853c8[0] = m177_rds32(p, 0x364u) - m177_rds32(p, 0x254u);
            g->tmp_in_f853c8[1] = m177_rds32(p, 0x368u) - m177_rds32(p, 0x258u);
            g->tmp_in_f853c8[2] = m177_rds32(p, 0x36Cu) - m177_rds32(p, 0x25Cu);
            (void)snd_call(ops, 0x4C6610u, (int32_t)(uintptr_t)g->mat_f853e8,
                           (int32_t)(uintptr_t)g->tmp_in_f853c8,
                           (int32_t)(uintptr_t)g->tmp_out_f853dc);

            mode_s = (int32_t)(int8_t)p[3];
            if (mode_s == 0x0B) {
                if (m177_rds32(p, 0x390u) == 0) {
                    int32_t p310 = m177_rds32(p, 0x310u);
                    int32_t p314 = m177_rds32(p, 0x314u);
                    if (g->tmp_out_f853dc[1] < p310)
                        g->tmp_out_f853dc[1] = p310;
                    if (p314 - 0xA0 > g->tmp_out_f853dc[2])
                        g->tmp_out_f853dc[2] = p314 - 0xA0;
                    if (p314 + 0x80 < g->tmp_out_f853dc[2])
                        g->tmp_out_f853dc[2] = p314 + 0x80;
                } else {
                    int32_t p310 = m177_rds32(p, 0x310u);
                    if (g->tmp_out_f853dc[1] < p310)
                        g->tmp_out_f853dc[1] = m177_approach(
                            ops, g->tmp_out_f853dc[1], p310, 0x1A);
                }
            } else if (mode_s == 0x0F) {
                if (m177_rds32(p, 0x390u) == 0 && p[0x0C] == 0u) {
                    int32_t p344 = m177_rds32(p, 0x344u);
                    g->tmp_out_f853dc[1] = m177_approach(
                        ops, g->tmp_out_f853dc[1], m177_rds32(p, 0x340u), 0x12);
                    if (p344 - 0x60 > g->tmp_out_f853dc[2])
                        g->tmp_out_f853dc[2] = p344 - 0x60;
                    if (p344 + 0x60 < g->tmp_out_f853dc[2])
                        g->tmp_out_f853dc[2] = p344 + 0x60;
                } else if (g->tmp_out_f853dc[1] < m177_rds32(p, 0x310u)) {
                    g->tmp_out_f853dc[1] = m177_approach(
                        ops, g->tmp_out_f853dc[1], m177_rds32(p, 0x340u), 0x1A);
                }
            }

            g->tmp_in_f853c8[0] = g->tmp_out_f853dc[0];
            g->tmp_in_f853c8[1] = g->tmp_out_f853dc[1];
            g->tmp_in_f853c8[2] = g->tmp_out_f853dc[2];
            (void)snd_call(ops, 0x4C6684u, (int32_t)(uintptr_t)g->mat_f853e8,
                           (int32_t)(uintptr_t)g->tmp_in_f853c8,
                           (int32_t)(uintptr_t)g->tmp_out_f853dc);
            m171_wr32(p, 0x364u,
                      (uint32_t)(m177_rds32(p, 0x254u) + g->tmp_out_f853dc[0]));
            m171_wr32(p, 0x368u,
                      (uint32_t)(m177_rds32(p, 0x258u) + g->tmp_out_f853dc[1]));
            m171_wr32(p, 0x36Cu,
                      (uint32_t)(m177_rds32(p, 0x25Cu) + g->tmp_out_f853dc[2]));
        }

        if (p[0x32] != 0u || p[0x2A] != 0u) {
            int16_t dx = (int16_t)(m177_rds16(p, 0x254u) - m177_rds16(p, 0x364u));
            int16_t dy = (int16_t)(m177_rds16(p, 0x258u) - m177_rds16(p, 0x368u));
            int16_t dz = (int16_t)(m177_rds16(p, 0x25Cu) - m177_rds16(p, 0x36Cu));
            int32_t sq = (int32_t)dy * (int32_t)dy + (int32_t)dx * (int32_t)dx;
            int16_t dist = (int16_t)m177_isqrt(sq);
            int16_t yaw, pitch;

            g->tmp_ang_f853d4[0] = dx;
            g->tmp_ang_f853d4[1] = dy;
            g->tmp_ang_f853d4[2] = dz;
            if (g->tmp_ang_f853d4[1] == 0)
                g->tmp_ang_f853d4[1] = 1;
            if (dist == 0)
                dist = 1;
            yaw = (int16_t)snd_call(ops, 0x4C52BCu, (int32_t)g->tmp_ang_f853d4[0],
                                    (int32_t)g->tmp_ang_f853d4[1], 0);
            pitch = (int16_t)(-snd_call(ops, 0x4C52BCu,
                                        (int32_t)g->tmp_ang_f853d4[2],
                                        (int32_t)dist, 0));
            (void)snd_call(ops, 0x4C63DCu, (int32_t)(uintptr_t)&yaw, 0, 0);
            (void)snd_call(ops, 0x4C63DCu, (int32_t)(uintptr_t)&pitch, 0, 0);
            m177_wr16(p, 0x35Cu, (int16_t)m177_ang_approach(
                ops, (int32_t)m177_rds16(p, 0x35Cu), (int32_t)pitch, 0x1A));
            m177_wr16(p, 0x35Eu, (int16_t)m177_ang_approach(
                ops, (int32_t)m177_rds16(p, 0x35Eu), 0, 2));
            m177_wr16(p, 0x360u, (int16_t)m177_ang_approach(
                ops, (int32_t)m177_rds16(p, 0x360u), (int32_t)yaw,
                p[0x2A] != 0u ? 0x1A : 6));
        } else {
            int16_t tgt_pitch, tgt_roll, yaw;
            if (p[0x21] != 0u) {
                m171_wr32(p, 0x38Cu, 2u);
            } else {
                m171_wr32(p, 0x38Cu, (uint32_t)m177_approach(
                    ops, m177_rds32(p, 0x38Cu), 0x28, 2));
            }
            mode_s = (int32_t)(int8_t)p[3];
            tgt_pitch = (int16_t)(m177_rds16(p, 0x268u) + m177_rds16(p, 0x350u)
                                  + ((mode_s == 0x0B || mode_s == 0x0F)
                                     ? 0x0B : 0x16));
            m177_wr16(p, 0x35Cu, (int16_t)m177_ang_approach(
                ops, (int32_t)m177_rds16(p, 0x35Cu), (int32_t)tgt_pitch,
                m177_rds32(p, 0x38Cu)));

            if (p[0x19] != 0u && m177_rds32(p, 0x2ECu) > 0x140 && p[0x21] == 0u) {
                int32_t r = (int32_t)m177_rds16(p, 0x262u);
                if (p[0x1F] != 0u || p[0x4B] != 0u || p[0x4C] != 0u)
                    tgt_roll = (int16_t)r;
                else
                    tgt_roll = (int16_t)(r >> 1);
            } else {
                tgt_roll = 0;
            }
            m177_wr16(p, 0x35Eu, (int16_t)m177_ang_approach(
                ops, (int32_t)m177_rds16(p, 0x35Eu), (int32_t)tgt_roll, 6));

            yaw = (int16_t)(m177_rds16(p, 0x26Cu) + m177_rds16(p, 0x354u));
            (void)snd_call(ops, 0x4C63DCu, (int32_t)(uintptr_t)&yaw, 0, 0);
            m177_wr16(p, 0x360u, (int16_t)m177_ang_approach(
                ops, (int32_t)m177_rds16(p, 0x360u), (int32_t)yaw,
                m177_rds32(p, 0x388u)));
        }
        (void)snd_call(ops, 0x4C6324u, (int32_t)(uintptr_t)(p + 0x35Cu), 0, 0);
    } else if (mode_u == 0x0Du || mode_u == 0x0Eu) {
        int32_t mode_s = (int32_t)(int8_t)p[3];
        int16_t dx, dy, dz, dist, yaw, pitch;
        int32_t sq;

        g->prev_pos_f85418[0] = m177_rds32(p, 0x364u);
        g->prev_pos_f85418[1] = m177_rds32(p, 0x368u);
        g->prev_pos_f85418[2] = m177_rds32(p, 0x36Cu);

        if (mode_s == 0x0D) {
            int16_t ang[3];
            int32_t mat[9];
            ang[0] = m177_rds16(p, 0x350u);
            ang[1] = 0;
            ang[2] = (int16_t)(m177_rds16(p, 0x26Cu) + m177_rds16(p, 0x354u));
            (void)snd_call(ops, 0x4C5DB0u, (int32_t)(uintptr_t)ang,
                           (int32_t)(uintptr_t)mat, 0);
            (void)snd_call(ops, 0x4C6684u, (int32_t)(uintptr_t)mat,
                           (int32_t)(uintptr_t)(p + 0x324u),
                           (int32_t)(uintptr_t)(p + 0x37Cu));
            m171_wr32(p, 0x37Cu,
                      (uint32_t)(m177_rds32(p, 0x37Cu) + m177_rds32(p, 0x254u)));
            m171_wr32(p, 0x380u,
                      (uint32_t)(m177_rds32(p, 0x380u) + m177_rds32(p, 0x258u)));
            m171_wr32(p, 0x384u,
                      (uint32_t)(m177_rds32(p, 0x384u) + m177_rds32(p, 0x25Cu)));
            (void)snd_call(ops, 0x4A8458u, (int32_t)(uintptr_t)p, 0, 0);
            m171_wr32(p, 0x364u, (uint32_t)m177_approach(
                ops, m177_rds32(p, 0x364u), m177_rds32(p, 0x37Cu), 0x5A));
            m171_wr32(p, 0x368u, (uint32_t)m177_approach(
                ops, m177_rds32(p, 0x368u), m177_rds32(p, 0x380u), 0x5A));
            if (p[0x21] == 0u) {
                m171_wr32(p, 0x388u, (uint32_t)m177_approach(
                    ops, m177_rds32(p, 0x388u), 0x5A, 2));
            }
            m171_wr32(p, 0x36Cu, (uint32_t)m177_approach(
                ops, m177_rds32(p, 0x36Cu), m177_rds32(p, 0x384u),
                m177_rds32(p, 0x388u)));
        }

        dx = (int16_t)(m177_rds16(p, 0x254u) - m177_rds16(p, 0x364u));
        dy = (int16_t)(m177_rds16(p, 0x258u) - m177_rds16(p, 0x368u));
        dz = (int16_t)(m177_rds16(p, 0x25Cu) - m177_rds16(p, 0x36Cu));
        sq = (int32_t)dy * (int32_t)dy + (int32_t)dx * (int32_t)dx;
        dist = (int16_t)m177_isqrt(sq);
        if (dy == 0)
            dy = 1;
        if (dist == 0)
            dist = 1;
        yaw = (int16_t)snd_call(ops, 0x4C52BCu, (int32_t)dx, (int32_t)dy, 0);
        pitch = (int16_t)(-snd_call(ops, 0x4C52BCu, (int32_t)dz,
                                    (int32_t)dist, 0));
        if ((int32_t)(int8_t)p[3] == 0x0D)
            pitch = (int16_t)(pitch - 0xAA);
        if ((int32_t)(int8_t)p[3] == 0x0E)
            pitch = (int16_t)(pitch - 0x38);
        (void)snd_call(ops, 0x4C63DCu, (int32_t)(uintptr_t)&yaw, 0, 0);
        (void)snd_call(ops, 0x4C63DCu, (int32_t)(uintptr_t)&pitch, 0, 0);
        m177_wr16(p, 0x35Cu, (int16_t)m177_ang_approach(
            ops, (int32_t)m177_rds16(p, 0x35Cu), (int32_t)pitch, 0x12));
        m177_wr16(p, 0x35Eu, (int16_t)m177_ang_approach(
            ops, (int32_t)m177_rds16(p, 0x35Eu), 0, 2));
        m177_wr16(p, 0x360u, (int16_t)m177_ang_approach(
            ops, (int32_t)m177_rds16(p, 0x360u), (int32_t)yaw, 0x28));
        (void)snd_call(ops, 0x4C6324u, (int32_t)(uintptr_t)(p + 0x35Cu), 0, 0);
    } else if (mode_u == 0x10u) {
        int16_t dx, dy, dz, dist, yaw, pitch;
        int32_t sq;

        m171_wr32(p, 0x364u, (uint32_t)m177_approach(
            ops, m177_rds32(p, 0x364u), m177_rds32(p, 0x37Cu), 0x1A));
        m171_wr32(p, 0x368u, (uint32_t)m177_approach(
            ops, m177_rds32(p, 0x368u), m177_rds32(p, 0x380u), 0x1A));
        m171_wr32(p, 0x36Cu, (uint32_t)m177_approach(
            ops, m177_rds32(p, 0x36Cu), m177_rds32(p, 0x384u), 0x1A));

        dx = (int16_t)((m177_rds32(p, 0x370u) - m177_rds32(p, 0x364u)) / 32);
        dy = (int16_t)((m177_rds32(p, 0x374u) - m177_rds32(p, 0x368u)) / 32);
        dz = (int16_t)((m177_rds32(p, 0x378u) - m177_rds32(p, 0x36Cu)) / 32);
        sq = (int32_t)dy * (int32_t)dy + (int32_t)dx * (int32_t)dx;
        dist = (int16_t)m177_isqrt(sq);
        if (dy == 0)
            dy = 1;
        if (dist == 0)
            dist = 1;
        yaw = (int16_t)(snd_call(ops, 0x4C52BCu, (int32_t)dx, (int32_t)dy, 0)
                        + m177_rds16(p, 0x354u));
        pitch = (int16_t)(-snd_call(ops, 0x4C52BCu, (int32_t)dz,
                                    (int32_t)dist, 0)
                          + m177_rds16(p, 0x350u));
        (void)snd_call(ops, 0x4C63DCu, (int32_t)(uintptr_t)&yaw, 0, 0);
        (void)snd_call(ops, 0x4C63DCu, (int32_t)(uintptr_t)&pitch, 0, 0);
        m177_wr16(p, 0x35Cu, (int16_t)m177_ang_approach(
            ops, (int32_t)m177_rds16(p, 0x35Cu), (int32_t)pitch, 0x1A));
        m177_wr16(p, 0x35Eu, (int16_t)m177_ang_approach(
            ops, (int32_t)m177_rds16(p, 0x35Eu), 0, 2));
        m177_wr16(p, 0x360u, (int16_t)m177_ang_approach(
            ops, (int32_t)m177_rds16(p, 0x360u), (int32_t)yaw, 0x1A));
        (void)snd_call(ops, 0x4C6324u, (int32_t)(uintptr_t)(p + 0x35Cu), 0, 0);
    }

    if (m177_rds32(p, 0x394u) != 0) {
        int32_t sh = m177_rds32(p, 0x394u);
        m177_wr16(p, 0x35Cu, (int16_t)(m177_rds16(p, 0x35Cu) + (int16_t)sh));
        m171_wr32(p, 0x394u, (uint32_t)(-((sh * 2) / 3)));
    }
    (void)snd_call(ops, 0x4E1B78u, (int32_t)(uintptr_t)(p + 0x35Cu), 0, 0);
    (void)snd_call(ops, 0x4E1BD0u, (int32_t)(uintptr_t)(p + 0x364u), 0, 0);
}

/* 177b: demolition & shatter FX (0x427C28, 0x431E0C, 0x433E68, 0x49DE00,
 * 0x4DF1CC, 0x4DF6CC, 0x4E4B08, 0x4E5960, 0x426C94, 0x4270C4, 0x427324). */

int32_t *ow_vec3_jitter_rand(const int32_t *base, int32_t rx, int32_t ry,
                             int32_t rz, int32_t *out_647910,
                             const ow_sound_ops *ops)
{
    int32_t r[3];
    int i;
    r[0] = rx;
    r[1] = ry;
    r[2] = rz;
    for (i = 0; i < 3; i++) {
        if (r[i] != 0) {
            int32_t sign = snd_call(ops, 0x4C65D9u, 0, 0, 0) & 1;
            int32_t q = snd_call(ops, 0x4C65D9u, 0, 0, 0) / r[i];
            out_647910[i] = sign ? (base[i] + q) : (base[i] - q);
        }
    }
    return out_647910;
}

void *ow_particle_spawn_vel(const int32_t *pos, const int32_t *vel,
                            int32_t scale, int8_t kind,
                            const ow_sound_ops *ops)
{
    uint8_t *p = (uint8_t *)(uintptr_t)(uint32_t)snd_call(
        ops, 0x431EC8u, (int32_t)(uintptr_t)pos, scale, (int32_t)kind);
    if (p != NULL) {
        m171_wr32(p, 0x1Cu, (uint32_t)vel[0]);
        m171_wr32(p, 0x20u, (uint32_t)vel[1]);
        m171_wr32(p, 0x24u, (uint32_t)vel[2]);
    }
    return p;
}

void ow_collapse_marker_trigger(const int32_t *pos,
                                uint8_t *const *marker_64ac2c,
                                const ow_sound_ops *ops)
{
    uint8_t *m = *marker_64ac2c;
    if (m == NULL)
        return;
    memcpy(m + 0xECu, pos, 12u);
    (void)snd_call(ops, 0x49DE00u, 0xC0A, 0, 1);
}

void ow_world_switch_set_state(uint16_t id, uint16_t state,
                               uint8_t *const *switches_f8528c,
                               const ow_sound_ops *ops)
{
    int slot = -1;
    switch (id) {
    case 0x0067u: slot = 0; break;
    case 0x0C08u: slot = 1; break;
    case 0x0C09u: slot = 2; break;
    case 0x0BBAu: slot = 3; break;
    case 0x0C0Au: slot = 4; break;
    case 0x0BE1u: slot = 5; break;
    case 0x1B89u: slot = 6; break;
    case 0x1B58u: slot = 7; break;
    default: return;
    }
    (void)snd_call(ops, 0x4DF1CCu, (int32_t)(uintptr_t)switches_f8528c[slot],
                   (int32_t)(uint32_t)state, 0);
}

void ow_anim_node_set_frame(uint8_t *node, uint32_t frame,
                            const ow_sound_ops *ops)
{
    uint8_t *target;
    if (node == NULL)
        return;
    if (frame >= (uint32_t)node[6])
        return;
    if (node[0] != 9u)
        return;
    node[7] = (uint8_t)frame;
    target = (uint8_t *)(uintptr_t)m171_rd32(node, 0x0Cu);
    if (target != NULL && node[7] == node[9]) {
        (void)snd_call(ops, 0x4DF204u, (int32_t)(uintptr_t)target,
                       (int32_t)(uint32_t)node[8], 0);
    }
}

void ow_shatter_collect_tris(uint8_t *node,
                             const ow_shatter_collect_globals *g,
                             const ow_sound_ops *ops)
{
    *g->tri_count_12d6a1c = 0;
    *g->batch_count_12d6a20 = 0;
    *g->aux_count_12d6a24 = 0;
    *g->flag_a_12d6a4c = 1;
    *g->scale_cur_52d210 = *g->scale_src_52d214;
    *g->flag_b_12d6a50 = 1;
    (void)snd_call(ops, 0x4CC630u, (int32_t)(uintptr_t)node,
                   (int32_t)g->scratch_va, *g->xform_ctx_12d6a54);
    (void)snd_call(ops, 0x4DDB1Cu, (int32_t)(uintptr_t)node,
                   m177_rds32(node, 0x160u), 0);
    *g->flag_b_12d6a50 = 0;
    *g->flag_a_12d6a4c = 0;
    *g->batch_count_12d6a20 = *g->batch_count_12d6a20 + 1;
    (void)m174_call4(ops, 0x4E5960u, (int32_t)g->parts_buf_va,
                    *g->tri_count_12d6a1c, (int32_t)g->mats_buf_va,
                    (int32_t)g->scratch_va);
}

void ow_shatter_spawn(uint8_t *node, const int32_t *pos, int32_t base_vz,
                      int32_t ttl, const ow_shatter_spawn_globals *g,
                      const ow_sound_ops *ops)
{
    uint8_t *root;
    uint8_t *ctx;
    uint8_t *slot = NULL;
    int i, k;
    int32_t vx, vy;

    if (node == NULL)
        return;

    root = *g->root_12d7780;
    if (node[0] == 4u) {
        m171_wr32(root, 0xECu, (uint32_t)(pos[0] - m177_rds32(node, 4u)));
        m171_wr32(root, 0xF0u, (uint32_t)(pos[1] - m177_rds32(node, 8u)));
        m171_wr32(root, 0xF4u, (uint32_t)(pos[2] - m177_rds32(node, 0x0Cu)));
    } else {
        m171_wr32(root, 0xECu, (uint32_t)pos[0]);
        m171_wr32(root, 0xF0u, (uint32_t)pos[1]);
        m171_wr32(root, 0xF4u, (uint32_t)pos[2]);
    }
    root = *g->root_12d7780;
    m171_wr32(root, 0x160u, (uint32_t)(uintptr_t)node);

    ctx = *g->ctx_12d777c;
    m171_wr32(ctx, 0x18u, 0u);
    m171_wr32(ctx, 0x1Cu, 0u);
    m171_wr32(ctx, 0x20u, 0u);

    for (i = 0; i < 4; i++) {
        uint8_t *cand = g->slots_12d7784 + (size_t)i * 0x2B0u;
        if (m177_rds32(cand, 0u) == 0) {
            slot = cand;
            break;
        }
    }
    if (slot == NULL)
        return;

    for (k = 0; k < 2; k++) {
        size_t b = 0x10u + (size_t)k * 0x30u;
        vx = snd_call(ops, 0x4C65D9u, 0, 0, 0) & 0x1F;
        vy = snd_call(ops, 0x4C65D9u, 0, 0, 0) & 0x1F;
        m171_wr32(slot, b + 0x00u, (uint32_t)vx);
        m171_wr32(slot, b + 0x04u, (uint32_t)vy);
        m171_wr32(slot, b + 0x08u,
                  (uint32_t)((snd_call(ops, 0x4C65D9u, 0, 0, 0) & 0x1F) + base_vz));
        m171_wr32(slot, b + 0x0Cu, (uint32_t)vx);
        m171_wr32(slot, b + 0x10u, (uint32_t)(-vy));
        m171_wr32(slot, b + 0x14u,
                  (uint32_t)((snd_call(ops, 0x4C65D9u, 0, 0, 0) & 0x1F) + base_vz));
        m171_wr32(slot, b + 0x18u, (uint32_t)(-vx));
        m171_wr32(slot, b + 0x1Cu, (uint32_t)vy);
        m171_wr32(slot, b + 0x20u,
                  (uint32_t)((snd_call(ops, 0x4C65D9u, 0, 0, 0) & 0x1F) + base_vz));
        m171_wr32(slot, b + 0x24u, (uint32_t)(-vx));
        m171_wr32(slot, b + 0x28u, (uint32_t)(-vy));
        m171_wr32(slot, b + 0x2Cu,
                  (uint32_t)((snd_call(ops, 0x4C65D9u, 0, 0, 0) & 0x1F) + base_vz));
    }

    memset(slot + 0x70u, 0, 0x60u);

    if (root != NULL) {
        m171_wr32(slot, 0x08u, 0u);
        *g->cur_slot_12d8244 = slot;
        m171_wr32(slot, 0x04u, 0u);
        m171_wr32(slot, 0x0Cu, (uint32_t)ttl);
        (void)snd_call(ops, 0x4DF6CCu, (int32_t)(uintptr_t)root, 0, 0);
        m171_wr32(slot, 0x00u, 1u);
    }

    m177_wr16(slot, 0x138u, 0);
    m177_wr16(slot, 0x13Au, 0);
    m177_wr16(slot, 0x13Cu, 0);
    m177_wr16(slot, 0x130u, 0);
    m177_wr16(slot, 0x132u, 0);
    m177_wr16(slot, 0x134u, 0);
    (void)snd_call(ops, 0x4C5DB0u, (int32_t)(uintptr_t)(slot + 0x138u),
                   (int32_t)(uintptr_t)(slot + 0x140u), 0);
}

void ow_shatter_record_parts(const uint8_t *entries, int32_t count,
                             const uint8_t *mats, uint8_t *const *slot_12d8244,
                             const ow_sound_ops *ops)
{
    int32_t i;
    for (i = 0; i < count; i++) {
        const uint8_t *e = entries + (size_t)i * 0x20u;
        if (i < 0x10) {
            uint8_t *slot = *slot_12d8244;
            uint8_t *dst = slot + 0x170u + (size_t)i * 0x14u;
            int32_t mat_idx = m177_rds32(e, 0x18u);
            m171_wr32(slot, 4u, m171_rd32(slot, 4u) + 1u);
            m171_wr32(dst, 0x00u, m171_rd32(e, 0x00u));
            m171_wr32(dst, 0x10u, m171_rd32(e, 0x10u));
            (void)snd_call(ops, 0x4C6610u,
                           (int32_t)(uintptr_t)(mats + (size_t)mat_idx * 0x30u),
                           (int32_t)(uintptr_t)(e + 4u),
                           (int32_t)(uintptr_t)(dst + 4u));
        }
    }
}

static uint8_t *demo_local_player_177(const ow_sound_ops *ops)
{
    int32_t pid = 0;
    if ((uint8_t)snd_call(ops, 0x455578u, 0, 0, 0) != 0u)
        pid = snd_call(ops, 0x4555F0u, 0, 0, 0);
    return (uint8_t *)(uintptr_t)(uint32_t)snd_call(ops, 0x46E4C0u, pid, 0, 0);
}

static uint8_t *demo_ptr_177(const ow_demolition_globals *g, uint32_t va)
{
    return g->state_648294 + (va - 0x648294u);
}

void ow_blow_tower_tick(const ow_demolition_globals *g,
                        const ow_sound_ops *ops)
{
    uint8_t *st = g->state_648294;
    int16_t old_prob;
    int32_t prob;

    if (m177_rds16(st, 0x00u) == 0)
        return;

    if (m177_rds16(st, 0x02u) == 0) {
        uint8_t *pos = demo_ptr_177(g, 0x6482A4u);
        uint8_t *lp;
        m171_wr32(pos, 8u, (uint32_t)(m177_rds32(pos, 8u) - 0x6A0));
        (void)snd_call(ops, 0x433E68u, (int32_t)(uintptr_t)pos, 0, 0);
        g->vel_6478ec[0] = 0;
        g->vel_6478ec[1] = 0;
        g->vel_6478ec[2] = 0x20;
        m171_wr32(pos, 8u, (uint32_t)(m177_rds32(pos, 8u) + 0x6A0));
        (void)m174_call4(ops, 0x431E0Cu, (int32_t)(uintptr_t)pos,
                        (int32_t)(uintptr_t)g->vel_6478ec, 0x300, 0x0D);
        lp = demo_local_player_177(ops);
        m171_wr32(lp, 0x394u, (uint32_t)(-100));
        m171_wr32(g->snd_req_fa265c, 0u, 0x54u);
        req176_set_pos(g->snd_req_fa265c, pos);
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        m171_wr32(g->snd_req_fa265c, 0u, 0x4Eu);
        req176_set_pos(g->snd_req_fa265c, pos);
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        m171_wr32(g->snd_req_fa265c, 0u, 0x69u);
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    }

    old_prob = m177_rds16(st, 0x04u);
    m177_wr16(st, 0x02u, (int16_t)(m177_rds16(st, 0x02u) + 1));
    m177_wr16(st, 0x04u, (int16_t)(old_prob - 1));
    if ((int32_t)old_prob < 2)
        m177_wr16(st, 0x04u, 2);

    prob = (int32_t)m177_rds16(st, 0x04u);
    if ((snd_call(ops, 0x4C65D9u, 0, 0, 0) % prob) == 0) {
        uint8_t *pos = demo_ptr_177(g, 0x6482A4u);
        int32_t jptr = m174_call4(ops, 0x427C28u, (int32_t)(uintptr_t)pos,
                                 0x29, 0x29, 0x14);
        if ((snd_call(ops, 0x4C65D9u, 0, 0, 0) & 1) != 0) {
            int32_t kind = (snd_call(ops, 0x4C65D9u, 0, 0, 0) & 1) ? 2 : 3;
            uint8_t *lp;
            (void)snd_call(ops, 0x431EC8u, jptr, 0x500, kind);
            if ((snd_call(ops, 0x4C65D9u, 0, 0, 0) & 1) != 0) {
                (void)m174_call4(ops, 0x431E0Cu, jptr,
                                (int32_t)(uintptr_t)g->vel_6478ec, 0x500, 0x0D);
            }
            lp = demo_local_player_177(ops);
            m171_wr32(lp, 0x394u, (uint32_t)(-30));
            m171_wr32(g->snd_req_fa265c, 0u, 0x54u);
            req176_set_pos(g->snd_req_fa265c, pos);
            (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
            m171_wr32(g->snd_req_fa265c, 0u, 0x4Eu);
            req176_set_pos(g->snd_req_fa265c, (const void *)(uintptr_t)(uint32_t)jptr);
            (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        } else {
            int32_t kind = (snd_call(ops, 0x4C65D9u, 0, 0, 0) & 1) ? 2 : 3;
            (void)snd_call(ops, 0x431EC8u, jptr, 0x320, kind);
            if ((snd_call(ops, 0x4C65D9u, 0, 0, 0) & 1) != 0) {
                (void)m174_call4(ops, 0x431E0Cu, jptr,
                                (int32_t)(uintptr_t)g->vel_6478ec, 0x320, 0x0D);
            }
        }
        m171_wr32(g->snd_req_fa265c, 0u, 0x4Fu);
        req176_set_pos(g->snd_req_fa265c, (const void *)(uintptr_t)(uint32_t)jptr);
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    }

    if (m177_rds16(st, 0x06u) == m177_rds16(st, 0x02u)) {
        uint8_t *pos = demo_ptr_177(g, 0x6482A4u);
        uint8_t *node_a0;
        uint8_t *lp;
        int32_t kind = (snd_call(ops, 0x4C65D9u, 0, 0, 0) & 1) ? 2 : 3;
        (void)snd_call(ops, 0x431EC8u, (int32_t)(uintptr_t)pos, 0xF00, kind);
        m171_wr32(pos, 8u, (uint32_t)(m177_rds32(pos, 8u) - 0x640));
        (void)m174_call4(ops, 0x4E4B08u, m177_rds32(st, 0x08u),
                        (int32_t)(uintptr_t)pos, 0x14, 0x4B);
        m171_wr32(pos, 8u, (uint32_t)(m177_rds32(pos, 8u) - 0x6E0));
        (void)snd_call(ops, 0x433E68u, (int32_t)(uintptr_t)pos, 0, 0);

        node_a0 = (uint8_t *)(uintptr_t)m171_rd32(st, 0x0Cu);
        node_a0[7] = (uint8_t)(node_a0[6] - 1u);
        m177_wr16(st, 0x00u, 0);
        m177_wr16(st, 0x02u, 0);
        m177_wr16(st, 0x06u, 0x3C);
        m171_wr32(st, 0x0Cu, 0u);
        m171_wr32(pos, 0u, 0u);
        m171_wr32(pos, 4u, 0u);
        m171_wr32(pos, 8u, 0u);
        m177_wr16(st, 0x04u, 0x14);

        lp = demo_local_player_177(ops);
        m171_wr32(lp, 0x394u, (uint32_t)(-100));
        m171_wr32(g->snd_req_fa265c, 0u, 0x54u);
        req176_set_pos(g->snd_req_fa265c, pos);
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        m171_wr32(g->snd_req_fa265c, 0u, 0x4Eu);
        req176_set_pos(g->snd_req_fa265c, pos);
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    }
}

void ow_structure_collapse_reset(int32_t part_id, void *node,
                                 const ow_demolition_globals *g)
{
    m177_wr16(demo_ptr_177(g, 0x6482B2u), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x6482B4u), 0u, 0x4B);
    m177_wr16(demo_ptr_177(g, 0x6482B6u), 0u, 0x12C);
    m177_wr16(demo_ptr_177(g, 0x6482B0u), 0u, 0);

    if (node != NULL) {
        uint16_t k = (uint16_t)((uint32_t)part_id - 0x1B76u);
        uint32_t nv = (uint32_t)(uintptr_t)node;
        switch (k) {
        case 0x00u: m171_wr32(demo_ptr_177(g, 0x6482B8u), 0u, nv); break;
        case 0x0Au: m171_wr32(demo_ptr_177(g, 0x6482C0u), 0u, nv); break;
        case 0x0Bu: m171_wr32(demo_ptr_177(g, 0x6482C4u), 0u, nv); break;
        case 0x0Cu: m171_wr32(demo_ptr_177(g, 0x6482C8u), 0u, nv); break;
        case 0x0Du: m171_wr32(demo_ptr_177(g, 0x6482CCu), 0u, nv); break;
        case 0x0Eu: m171_wr32(demo_ptr_177(g, 0x6482D0u), 0u, nv); break;
        case 0x0Fu: m171_wr32(demo_ptr_177(g, 0x6482D4u), 0u, nv); break;
        case 0x10u: m171_wr32(demo_ptr_177(g, 0x6482D8u), 0u, nv); break;
        case 0x11u: m171_wr32(demo_ptr_177(g, 0x6482DCu), 0u, nv); break;
        case 0x12u: m171_wr32(demo_ptr_177(g, 0x6482E0u), 0u, nv); break;
        case 0x13u: m171_wr32(demo_ptr_177(g, 0x6482BCu), 0u, nv); break;
        default: break;
        }
    }

    m177_wr16(demo_ptr_177(g, 0x648318u), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x64831Au), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x64831Cu), 0u, 0);
    m171_wr32(demo_ptr_177(g, 0x648328u), 0u, 0x1F4u);
    m177_wr16(demo_ptr_177(g, 0x64832Eu), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x648330u), 0u, 0);
    m171_wr32(demo_ptr_177(g, 0x648334u), 0u, (uint32_t)(-0x6E));
    /* Original quirk at 0x42713B: unconditionally clears 0x6482BC. */
    m171_wr32(demo_ptr_177(g, 0x6482BCu), 0u, 0u);
    m171_wr32(demo_ptr_177(g, 0x648320u), 0u, (uint32_t)(-0x64));
    m171_wr32(demo_ptr_177(g, 0x648324u), 0u, (uint32_t)(-0x64));
    m171_wr32(demo_ptr_177(g, 0x648338u), 0u, 0x6Eu);
    m171_wr32(demo_ptr_177(g, 0x648348u), 0u, 0x6Eu);
    m171_wr32(demo_ptr_177(g, 0x64834Cu), 0u, 0x6Eu);
    m177_wr16(demo_ptr_177(g, 0x64832Cu), 0u, 0);
    m171_wr32(demo_ptr_177(g, 0x64833Cu), 0u, 0x1C2u);
    m177_wr16(demo_ptr_177(g, 0x648340u), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x648342u), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x648344u), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x648356u), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x648358u), 0u, -0x2D);
    m171_wr32(demo_ptr_177(g, 0x64835Cu), 0u, (uint32_t)(-0x28));
    m171_wr32(demo_ptr_177(g, 0x648360u), 0u, (uint32_t)(-0x28));
    m171_wr32(demo_ptr_177(g, 0x648364u), 0u, 0u);
    m177_wr16(demo_ptr_177(g, 0x648368u), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x64836Au), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x64836Cu), 0u, -0x2D);
    m171_wr32(demo_ptr_177(g, 0x648370u), 0u, (uint32_t)(-0x28));
    m171_wr32(demo_ptr_177(g, 0x648378u), 0u, 0u);
    m177_wr16(demo_ptr_177(g, 0x648380u), 0u, -0x2D);
    m177_wr16(demo_ptr_177(g, 0x6482E8u), 0u, -0x2D);
    m177_wr16(demo_ptr_177(g, 0x6482F2u), 0u, -0x2D);
    m171_wr32(demo_ptr_177(g, 0x64838Cu), 0u, 0u);
    m171_wr32(demo_ptr_177(g, 0x648350u), 0u, 0x226u);
    m177_wr16(demo_ptr_177(g, 0x648354u), 0u, 0);
    m171_wr32(demo_ptr_177(g, 0x648374u), 0u, 0x28u);
    m177_wr16(demo_ptr_177(g, 0x64837Cu), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x64837Eu), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x6482E4u), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x6482E6u), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x6482EEu), 0u, 0);
    m177_wr16(demo_ptr_177(g, 0x6482F0u), 0u, 0);
    m171_wr32(demo_ptr_177(g, 0x6482F8u), 0u, (uint32_t)(-0x32));
    m171_wr32(demo_ptr_177(g, 0x6482FCu), 0u, (uint32_t)(-0x32));
    m171_wr32(demo_ptr_177(g, 0x648390u), 0u, (uint32_t)(-0x540));
    m171_wr32(demo_ptr_177(g, 0x648384u), 0u, 0x32u);
    m171_wr32(demo_ptr_177(g, 0x648388u), 0u, 0x32u);
    m171_wr32(demo_ptr_177(g, 0x648300u), 0u, 0u);
    m171_wr32(demo_ptr_177(g, 0x648398u), 0u, 0x1100u);
    m171_wr32(demo_ptr_177(g, 0x648394u), 0u, 0x6980u);
}

static void collapse_step_part_177(const ow_demolition_globals *g,
                                   uint32_t node_va, uint32_t ang_va,
                                   size_t ang_off, int16_t ang_delta,
                                   uint32_t vel_va, int32_t xy_rate,
                                   int32_t z_tgt, int32_t z_rate,
                                   int check_z, int32_t z_min,
                                   const ow_sound_ops *ops)
{
    uint8_t *n = (uint8_t *)(uintptr_t)m171_rd32(demo_ptr_177(g, node_va), 0u);
    uint8_t *ang = demo_ptr_177(g, ang_va);
    uint8_t *vel = demo_ptr_177(g, vel_va);
    int32_t vx, vy, vz;

    if (check_z && m177_rds32(n, 0x30u) <= z_min)
        return;
    if (ang_delta != 0)
        m177_wr16(ang, ang_off, (int16_t)(m177_rds16(ang, ang_off) + ang_delta));
    (void)snd_call(ops, 0x4C5DB0u, (int32_t)(uintptr_t)ang,
                   (int32_t)(uintptr_t)(n + 4u), 0);

    n = (uint8_t *)(uintptr_t)m171_rd32(demo_ptr_177(g, node_va), 0u);
    vx = m177_rds32(vel, 0u);
    m171_wr32(n, 0x28u, (uint32_t)(m177_rds32(n, 0x28u) + vx));
    m171_wr32(vel, 0u, (uint32_t)m177_approach(ops, vx, 0, xy_rate));

    n = (uint8_t *)(uintptr_t)m171_rd32(demo_ptr_177(g, node_va), 0u);
    vy = m177_rds32(vel, 4u);
    m171_wr32(n, 0x2Cu, (uint32_t)(m177_rds32(n, 0x2Cu) + vy));
    m171_wr32(vel, 4u, (uint32_t)m177_approach(ops, vy, 0, xy_rate));

    n = (uint8_t *)(uintptr_t)m171_rd32(demo_ptr_177(g, node_va), 0u);
    vz = m177_rds32(vel, 8u);
    m171_wr32(n, 0x30u, (uint32_t)(m177_rds32(n, 0x30u) + vz));
    m171_wr32(vel, 8u, (uint32_t)m177_approach(ops, vz, z_tgt, z_rate));
}

void ow_structure_collapse_tick(const ow_demolition_globals *g,
                                const ow_sound_ops *ops)
{
    int32_t dt1, dt2, prob;
    uint8_t *pos = demo_ptr_177(g, 0x648390u);
    int32_t *svel = g->vel_6478ec + 3; /* 0x6478F8 */

    if (m177_rds16(demo_ptr_177(g, 0x6482B0u), 0u) == 0)
        return;

    if (m177_rds16(demo_ptr_177(g, 0x6482B2u), 0u) == 0) {
        uint8_t *lp;
        (void)snd_call(ops, 0x49DE00u, 0x1B89, 0, 1);
        svel[0] = 0;
        svel[1] = 0;
        svel[2] = 0x60;
        (void)m174_call4(ops, 0x431E0Cu, (int32_t)(uintptr_t)pos,
                        (int32_t)(uintptr_t)svel, 0x780, 0x0D);
        lp = demo_local_player_177(ops);
        m171_wr32(lp, 0x394u, (uint32_t)(-100));
        m171_wr32(g->snd_req_fa265c, 0u, 0x4Eu);
        req176_set_pos(g->snd_req_fa265c, pos);
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    }

    collapse_step_part_177(g, 0x6482CCu, 0x648318u, 2u, -0xC8, 0x648320u,
                           2, -300, 10, 1, 0x280, ops);
    collapse_step_part_177(g, 0x6482D0u, 0x64832Cu, 2u, -0x96, 0x648334u,
                           2, -300, 10, 1, 0x280, ops);
    collapse_step_part_177(g, 0x6482D4u, 0x648340u, 2u, -0xFA, 0x648348u,
                           2, -300, 10, 1, 0x280, ops);

    if (m177_rds16(demo_ptr_177(g, 0x6482B2u), 0u) > 0x78) {
        collapse_step_part_177(g, 0x6482D8u, 0x648354u, 2u, -0x19, 0x64835Cu,
                               2, -300, 10, 1, -0x1680, ops);
    }
    if (m177_rds16(demo_ptr_177(g, 0x6482B2u), 0u) > 0x82) {
        collapse_step_part_177(g, 0x6482DCu, 0x648368u, 2u, 0x1E, 0x648370u,
                               2, -300, 10, 1, -0x1680, ops);
    }
    if (m177_rds16(demo_ptr_177(g, 0x6482B2u), 0u) > 0x87) {
        int16_t step;
        uint8_t *n_c0;
        collapse_step_part_177(g, 0x6482E0u, 0x64837Cu, 2u, 0x1E, 0x648384u,
                               2, -300, 10, 1, -0x1680, ops);
        step = (int16_t)m177_approach(
            ops, (int32_t)m177_rds16(demo_ptr_177(g, 0x6482ECu), 0u),
            0x46, 1);
        m177_wr16(demo_ptr_177(g, 0x6482ECu), 0u, step);
        m177_wr16(demo_ptr_177(g, 0x6482E4u), 0u,
                  (int16_t)(m177_rds16(demo_ptr_177(g, 0x6482E4u), 0u) - step));
        m177_wr16(demo_ptr_177(g, 0x6482E6u), 0u,
                  (int16_t)(m177_rds16(demo_ptr_177(g, 0x6482E6u), 0u) + step));
        n_c0 = (uint8_t *)(uintptr_t)m171_rd32(demo_ptr_177(g, 0x6482C0u), 0u);
        (void)snd_call(ops, 0x4C5DB0u,
                       (int32_t)(uintptr_t)demo_ptr_177(g, 0x6482E4u),
                       (int32_t)(uintptr_t)(n_c0 + 4u), 0);

        step = m177_rds16(demo_ptr_177(g, 0x6482ECu), 0u);
        collapse_step_part_177(g, 0x6482C4u, 0x6482EEu, 0u,
                               (int16_t)(step << 2), 0x6482F8u,
                               1, -75, 10, 0, 0, ops);
        collapse_step_part_177(g, 0x6482C8u, 0x648304u, 0u, 0x28, 0x64830Cu,
                               1, -150, 6, 0, 0, ops);
    }

    dt1 = snd_call(ops, 0x4CC53Cu, 0, 0, 0);
    m177_wr16(demo_ptr_177(g, 0x6482B2u), 0u,
              (int16_t)(m177_rds16(demo_ptr_177(g, 0x6482B2u), 0u) + (int16_t)dt1));
    dt2 = snd_call(ops, 0x4CC53Cu, 0, 0, 0);
    m177_wr16(demo_ptr_177(g, 0x6482B4u), 0u,
              (int16_t)(m177_rds16(demo_ptr_177(g, 0x6482B4u), 0u) - (int16_t)dt2));
    if (m177_rds16(demo_ptr_177(g, 0x6482B4u), 0u) < 2)
        m177_wr16(demo_ptr_177(g, 0x6482B4u), 0u, 2);

    prob = (int32_t)m177_rds16(demo_ptr_177(g, 0x6482B4u), 0u);
    if ((snd_call(ops, 0x4C65D9u, 0, 0, 0) % prob) == 0) {
        int32_t jptr = m174_call4(ops, 0x427C28u, (int32_t)(uintptr_t)pos,
                                 0x15, 0x15, 9);
        if ((snd_call(ops, 0x4C65D9u, 0, 0, 0) & 1) != 0) {
            int32_t kind = (snd_call(ops, 0x4C65D9u, 0, 0, 0) & 1) ? 2 : 3;
            uint8_t *lp;
            (void)snd_call(ops, 0x431EC8u, jptr, 0x780, kind);
            if ((snd_call(ops, 0x4C65D9u, 0, 0, 0) & 1) != 0) {
                (void)m174_call4(ops, 0x431E0Cu, jptr,
                                (int32_t)(uintptr_t)svel, 0x3C0, 0x0D);
            }
            lp = demo_local_player_177(ops);
            m171_wr32(lp, 0x394u, (uint32_t)(-30));
            m171_wr32(g->snd_req_fa265c, 0u, 0x4Eu);
            req176_set_pos(g->snd_req_fa265c,
                           (const void *)(uintptr_t)(uint32_t)jptr);
            (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
        } else {
            (void)snd_call(ops, 0x431EC8u, jptr, 0x500, 2);
            if ((snd_call(ops, 0x4C65D9u, 0, 0, 0) & 1) != 0) {
                (void)m174_call4(ops, 0x431E0Cu, jptr,
                                (int32_t)(uintptr_t)svel, 0x280, 0x0D);
            }
        }
        m171_wr32(g->snd_req_fa265c, 0u, 0x4Fu);
        req176_set_pos(g->snd_req_fa265c,
                       (const void *)(uintptr_t)(uint32_t)jptr);
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    }

    if (m177_rds16(demo_ptr_177(g, 0x6482B6u), 0u)
        <= m177_rds16(demo_ptr_177(g, 0x6482B2u), 0u)) {
        uint8_t *lp;
        int32_t kind = (snd_call(ops, 0x4C65D9u, 0, 0, 0) & 1) ? 2 : 3;
        (void)snd_call(ops, 0x431EC8u, (int32_t)(uintptr_t)pos, 0x1900, kind);
        (void)m174_call4(ops, 0x431E0Cu, (int32_t)(uintptr_t)pos,
                        (int32_t)(uintptr_t)svel, 0x500, 0x0D);
        m171_wr32(pos, 8u, (uint32_t)(m177_rds32(pos, 8u) - 0x12C0));
        (void)snd_call(ops, 0x49DE00u, 0x1B89, 0, 2);
        (void)snd_call(ops, 0x4270C4u, 0, 0, 0);
        lp = demo_local_player_177(ops);
        m171_wr32(lp, 0x394u, (uint32_t)(-100));
        m171_wr32(g->snd_req_fa265c, 0u, 0x4Eu);
        req176_set_pos(g->snd_req_fa265c, pos);
        (void)snd_call(ops, 0x4AE6B4u, 0, 0, 0);
    }
}

/* =========================================================================
 * Batch 178: 0x411E78 Units/AI tick and 20 sub-routines (+ 4 <5B inlines:
 * 0x4548C4 no-op, 0x482550 actor+0x18=side, 0x4824F4 actor+0x30,
 * 0x48257C actor+0x24).
 * ========================================================================= */

static int32_t call_regs4(uint32_t va, const ow_units_ops *ops,
                          int32_t eax, int32_t edx, int32_t ebx, int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return ops->call_regs(va, &a);
}

static int32_t call_regs4_s1(uint32_t va, const ow_units_ops *ops,
                             int32_t eax, int32_t edx, int32_t ebx,
                             int32_t ecx, int32_t s0)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    a.stack[0] = s0;
    return ops->call_regs(va, &a);
}

static int32_t u178_abs(int32_t x)
{
    return x < 0 ? -x : x;
}

static void u178_dematerialize(uint8_t *s, const ow_units_globals *g,
                               const ow_units_ops *ops)
{
    int32_t m;
    for (m = 0; m < (int32_t)(int8_t)s[0x39]; m++) {
        int32_t slot;
        int32_t mem = (int32_t)m177_rds16(s, 0x3Cu) + m;
        (void)call_regs4(0x453490u, ops, mem, 0, 0, 0);
        for (slot = 0; slot < 0x30; slot++) {
            int32_t cur_mem = (int32_t)m177_rds16(s, 0x3Cu) + m;
            if ((int32_t)(int8_t)g->vis_owners_533ad4[slot] == cur_mem)
                g->vis_owners_533ad4[slot] = 0xFFu;
        }
    }
    s[0x3F] = 0u;
    m177_wr16(s, 0x42u, 0x5A);
}

int32_t ow_unit_count_get(const int32_t *count_530010)
{
    return *count_530010;
}

int32_t ow_actor_list_count(const int32_t *count_64b5e8)
{
    return *count_64b5e8;
}

void *ow_actor_list_base(void *base_64b1dc)
{
    return base_64b1dc;
}

void ow_actor_bind_node(uint8_t *actor, void *node)
{
    actor[8] = 1u;
    m171_wr32(actor, 4u, (uint32_t)(uintptr_t)node);
}

void ow_actor_set_pos(uint8_t *actor, const int32_t *pos)
{
    m171_wr32(actor, 0x24u, (uint32_t)pos[0]);
    m171_wr32(actor, 0x28u, (uint32_t)pos[1]);
    m171_wr32(actor, 0x2Cu, (uint32_t)pos[2]);
}

void ow_actor_set_angles(uint8_t *actor, const int16_t *ang)
{
    m177_wr16(actor, 0x30u, ang[0]);
    m177_wr16(actor, 0x32u, ang[1]);
    m177_wr16(actor, 0x34u, ang[2]);
}

void *ow_nav_point_get(int32_t idx, uint8_t *nav_a01ac0)
{
    return nav_a01ac0 + (ptrdiff_t)idx * 24;
}

int32_t ow_live_unit_attach_visual(int32_t idx, uint8_t *vis,
                                   uint8_t *const *live_71b878,
                                   const ow_units_ops *ops)
{
    (void)call_regs4(0x4824B0u, ops, (int32_t)(uintptr_t)live_71b878[idx],
                     (int32_t)(uintptr_t)vis, 0, 0);
    live_71b878[idx][0x10] = 1u;
    m171_wr32(vis, 0x15Cu, (uint32_t)(idx + 1));
    return 1;
}

uint8_t ow_live_unit_arrived(int32_t idx, const int32_t *nav, int32_t rad,
                             const int32_t *count_71bc60,
                             uint8_t *const *live_71b878,
                             const ow_units_ops *ops)
{
    uint8_t *u;
    if (idx < 0 || idx > *count_71bc60)
        return 0u;
    u = live_71b878[idx];
    if (ops->vcall04(u) == 0u)
        return 0u;
    if (u[0x46] != 0u)
        return 1u;
    if (call_regs4(0x4C68B8u, ops, (int32_t)(uintptr_t)nav,
                   (int32_t)(uintptr_t)(u + 0x24u), 0, 0) > rad)
        return 0u;
    u[0x46] = 1u;
    return 1u;
}

int32_t *ow_formation_offset_local(int32_t form, int32_t rank, int32_t spacing,
                                   int32_t *out, const int32_t *tab6_527b80,
                                   const int32_t *tab7_527bc8)
{
    if (rank == 0) {
        out[0] = 0;
        out[1] = 0;
        out[2] = 0;
        return out;
    }
    switch ((uint8_t)form) {
    case 0u:
        out[0] = (-spacing) * rank;
        out[1] = 0;
        out[2] = 0;
        return out;
    case 1u:
        out[0] = spacing * rank;
        out[1] = 0;
        out[2] = 0;
        return out;
    case 2u:
        out[0] = 0;
        out[1] = (-spacing) * rank;
        out[2] = 0;
        return out;
    case 3u:
        out[0] = (-spacing) * rank;
        out[1] = (-spacing) * rank;
        out[2] = 0;
        return out;
    case 4u:
        out[0] = spacing * rank;
        out[1] = (-spacing) * rank;
        out[2] = 0;
        return out;
    case 5u: {
        int32_t k = (rank + 1) / 2;
        int32_t mag = spacing * k;
        out[0] = (rank & 1) ? mag : (-spacing) * k;
        out[1] = -mag;
        out[2] = 0;
        return out;
    }
    case 6u:
        out[0] = tab6_527b80[(size_t)rank * 2u + 0u] * spacing;
        out[1] = tab6_527b80[(size_t)rank * 2u + 1u] * spacing;
        out[2] = 0;
        return out;
    case 7u:
        out[0] = tab7_527bc8[(size_t)rank * 2u + 0u] * spacing;
        out[1] = tab7_527bc8[(size_t)rank * 2u + 1u] * spacing;
        out[2] = 0;
        return out;
    default:
        out[0] = 0;
        out[1] = 0;
        out[2] = 0;
        return out;
    }
}

int32_t *ow_formation_offset_world(int8_t form, int32_t rank, int32_t spacing,
                                   int32_t *out, const int32_t *mat,
                                   const ow_units_ops *ops)
{
    int32_t tmp[3];
    (void)call_regs4(0x4334B0u, ops, (int32_t)form, rank, spacing,
                     (int32_t)(uintptr_t)tmp);
    (void)call_regs4(0x4C6684u, ops, (int32_t)(uintptr_t)mat,
                     (int32_t)(uintptr_t)tmp, (int32_t)(uintptr_t)out, 0);
    return out;
}

void ow_trigger_event_fire(const uint8_t *ev, const ow_trigger_fire_globals *g,
                           const ow_units_ops *ops)
{
    uint32_t i;
    for (i = 0u; i < *g->trig_count_a026ec; i++) {
        uint8_t *trig = g->trigs_a026f0 + (size_t)i * 0x14u;
        if (call_regs4(0x485B98u, ops, (int32_t)(uintptr_t)trig,
                       (int32_t)(uintptr_t)ev, 0, 0) != 0) {
            uint32_t j;
            for (j = 0u; j < *g->act_count_a02ad8; j++) {
                const uint8_t *act = g->acts_a02adc + (size_t)j * 0x18u;
                if (m171_rd32(act, 0u) == i)
                    (void)call_regs4(0x484F30u, ops, (int32_t)j, 0, 0, 0);
            }
            (void)call_regs4(0x41427Cu, ops, (int32_t)i, 0, 0, 0);
            if (trig[0] == 5u)
                m171_wr32(trig, 0x10u, 1u);
        }
    }
}

int32_t ow_mission_unit_find(int32_t mis_id, int32_t *out_is_player,
                             const int16_t *player_id_a026d2,
                             const ow_units_ops *ops)
{
    int32_t cnt, i;
    *out_is_player = (mis_id == (int32_t)(*player_id_a026d2)) ? 1 : 0;
    cnt = call_regs4(0x4117E8u, ops, 0, 0, 0, 0);
    for (i = 0; i < cnt; i++) {
        const uint8_t *s = (const uint8_t *)(uintptr_t)(uint32_t)call_regs4(
            0x4117F0u, ops, i, 0, 0, 0);
        if ((int32_t)(int8_t)s[0x20] == mis_id)
            return i;
    }
    return -1;
}

void ow_squad_waypoint_tick(uint8_t *s, const ow_units_ops *ops)
{
    int32_t oidx = (int32_t)(int8_t)s[0xA7];
    int32_t step = m177_rds32(s, 0x98u);
    uint8_t nav_id = s[oidx * 16 + step + 0xAF];
    const uint8_t *nav = (const uint8_t *)(uintptr_t)(uint32_t)call_regs4(
        0x4843A8u, ops, (int32_t)(uint32_t)nav_id, 0, 0, 0);
    uint8_t trig[0x14];
    int32_t nsteps, idx;

    if (s[0xA5] != 0u)
        return;

    if (s[0x3F] != 0u) {
        int32_t arrived = 0;
        int32_t first = (int32_t)m177_rds16(s, 0x3Cu);
        int32_t m;
        for (m = first; m < (int32_t)(int8_t)s[0x39] + (int32_t)m177_rds16(s, 0x3Cu); m++) {
            if ((uint8_t)call_regs4(0x454A34u, ops, m, (int32_t)(uintptr_t)nav,
                                    m177_rds32(nav, 0x0Cu), 0) != 0u) {
                arrived++;
            }
        }
        if (arrived < (int32_t)(int8_t)s[0x3B]) {
            for (idx = (int32_t)m177_rds16(s, 0x3Cu);
                 idx < (int32_t)(int8_t)s[0x39] + (int32_t)m177_rds16(s, 0x3Cu);
                 idx++) {
                uint8_t *u = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
                    0x453450u, ops, idx, 0, 0, 0);
                u[0x169] = 0u;
            }
            return;
        }
    } else {
        if (call_regs4(0x4C68B8u, ops, (int32_t)(uintptr_t)nav,
                       (int32_t)(uintptr_t)(s + 0x48u), 0, 0)
            > m177_rds32(nav, 0x0Cu)) {
            return;
        }
    }

    (void)call_regs4(0x4843D4u, ops, 0, 0, 0, 0);
    memset(trig, 0, sizeof trig);
    trig[0] = 1u;
    m171_wr32(trig, 4u, (uint32_t)(int32_t)(int8_t)s[0x20]);
    m171_wr32(trig, 8u, 4u);
    oidx = (int32_t)(int8_t)s[0xA7];
    step = m177_rds32(s, 0x98u);
    m171_wr32(trig, 0x0Cu, (uint32_t)s[oidx * 16 + step + 0xAF]);
    m171_wr32(trig, 0x10u, 0u);
    (void)call_regs4(0x485E2Cu, ops, (int32_t)(uintptr_t)trig, 0, 0, 0);

    step = m177_rds32(s, 0x98u) + 1;
    m171_wr32(s, 0x98u, (uint32_t)step);
    oidx = (int32_t)(int8_t)s[0xA7];
    nsteps = (int32_t)(uint32_t)s[oidx * 16 + 0xAE];
    if (nsteps <= step) {
        m171_wr32(s, 0xA0u, 0u);
        m171_wr32(s, 0x98u, 0u);
        for (idx = (int32_t)m177_rds16(s, 0x3Cu);
             idx < (int32_t)(int8_t)s[0x39] + (int32_t)m177_rds16(s, 0x3Cu);
             idx++) {
            uint8_t *u1 = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
                0x453450u, ops, idx, 0, 0, 0);
            uint8_t *u2;
            u1[0x46] = 0u;
            u2 = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
                0x453450u, ops, idx, 0, 0, 0);
            u2[0x169] = 1u;
        }
    }
    m171_wr32(s, 0xA0u, 0u);
    for (idx = (int32_t)m177_rds16(s, 0x3Cu);
         idx < (int32_t)(int8_t)s[0x39] + (int32_t)m177_rds16(s, 0x3Cu);
         idx++) {
        uint8_t *u1 = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
            0x453450u, ops, idx, 0, 0, 0);
        uint8_t *u2;
        u1[0x46] = 0u;
        u2 = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
            0x453450u, ops, idx, 0, 0, 0);
        u2[0x169] = 1u;
    }
}

void ow_squad_abstract_combat(uint8_t *s, const ow_units_globals *g,
                              const ow_units_ops *ops)
{
    uint8_t *t;
    const uint8_t *ts;
    int32_t mdist, i;

    if ((int32_t)(int8_t)s[0x3B] < 1 || s[0xDA] != 1u
        || m177_rds32(s, 0xE4u) > 0)
        return;

    t = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
        0x436740u, ops, (int32_t)m177_rds16(s, 0xDCu), 0, 0, 0);
    if (t == NULL || m177_rds32(t, 0u) != 2)
        return;
    if (ops->vcall04(t) == 0u) {
        s[0xDA] = 0u;
        return;
    }

    ts = g->squads_530014 + (size_t)m177_rds32(t, 0x14Cu) * 0xE8u;
    if (ts[0x3F] != 0u && s[0x3F] != 0u)
        return;

    mdist = u178_abs(m177_rds32(s, 0x48u) - m177_rds32(ts, 0x48u))
          + u178_abs(m177_rds32(s, 0x4Cu) - m177_rds32(ts, 0x4Cu))
          + u178_abs(m177_rds32(s, 0x50u) - m177_rds32(ts, 0x50u));
    if (mdist > 0x3E80)
        return;

    for (i = 0; i < (int32_t)(int8_t)s[0x3B]; i++) {
        int32_t hit_type, dmg;
        if ((call_regs4(0x4C65D9u, ops, 0, 0, 0, 0) & 7) != 0)
            continue;
        hit_type = (int32_t)(int16_t)(uint8_t)(call_regs4(0x4C65D9u, ops, 0, 0, 0, 0) & 3);
        dmg = (int32_t)(int16_t)((call_regs4(0x4C65D9u, ops, 0, 0, 0, 0) % 5) + 1);
        ops->vcall08(t, 0, dmg, hit_type, NULL);
    }
    m171_wr32(s, 0xE4u,
              (uint32_t)((call_regs4(0x4C65D9u, ops, 0, 0, 0, 0) & 0xFF) + 0xB4));
}

void ow_squad_abstract_move(uint8_t *s, const int32_t *dst, int32_t dt)
{
    int32_t dx = dst[0] - m177_rds32(s, 0x48u);
    int32_t dy = dst[1] - m177_rds32(s, 0x4Cu);
    int32_t dz = dst[2] - m177_rds32(s, 0x50u);
    int32_t ax = u178_abs(dx), ay = u178_abs(dy), az = u178_abs(dz);
    int32_t mn = (ax < ay) ? ax : ay;
    int32_t mx = (ax < ay) ? ay : ax;
    int32_t dist = (mn / 2) + mx + (az / 4);
    int32_t step;
    int32_t kind = m177_rds32(s, 0x34u);

    if (dist < 1)
        dist = 1;
    if (kind == 0x1394 || kind == 0x410 || kind == 0x424
        || kind == 0x13A4 || kind == 0x4B0 || kind == 0x514) {
        step = (int32_t)((uint32_t)dt << 7);
    } else {
        step = (int32_t)((uint32_t)dt << 5) / 2;
    }

    m171_wr32(s, 0x48u, (uint32_t)(m177_rds32(s, 0x48u) + (dx * step) / dist));
    m171_wr32(s, 0x4Cu, (uint32_t)(m177_rds32(s, 0x4Cu) + (dy * step) / dist));
    m171_wr32(s, 0x50u, (uint32_t)(m177_rds32(s, 0x50u) + (dz * step) / dist));
}

void ow_squad_unmaterialized_order_tick(uint8_t *s, int32_t dt,
                                        const ow_units_globals *g,
                                        const ow_units_ops *ops)
{
    int32_t oidx = (int32_t)(int8_t)s[0xA7];
    uint8_t *ord = s + oidx * 16;
    uint8_t otype = ord[0xAC];

    if (otype > 0x0Au)
        return;

    switch (otype) {
    case 0u: {
        uint8_t nav_id = ord[m177_rds32(s, 0x98u) + 0xAF];
        int32_t nav = call_regs4(0x4843A8u, ops, (int32_t)(uint32_t)nav_id, 0, 0, 0);
        (void)call_regs4(0x4124DCu, ops, (int32_t)(uintptr_t)s, nav, dt, 0);
        break;
    }
    case 1u: {
        uint8_t nav_id = ord[m177_rds32(s, 0x98u) + 0xAF];
        int32_t nav = call_regs4(0x4843A8u, ops, (int32_t)(uint32_t)nav_id, 0, 0, 0);
        (void)call_regs4(0x4124DCu, ops, (int32_t)(uintptr_t)s, nav, dt, 0);
        if (m177_rds32(s, 0xE4u) < 1 && s[0xDA] == 1u)
            (void)call_regs4(0x4119C4u, ops, (int32_t)(uintptr_t)s, 0, 0, 0);
        break;
    }
    case 2u:
        if (s[0xDA] == 0u) {
            uint8_t nav_id = ord[m177_rds32(s, 0x98u) + 0xAF];
            int32_t nav = call_regs4(0x4843A8u, ops, (int32_t)(uint32_t)nav_id, 0, 0, 0);
            (void)call_regs4(0x4124DCu, ops, (int32_t)(uintptr_t)s, nav, dt, 0);
        } else if (m177_rds32(s, 0xE4u) < 1 && s[0xDA] == 1u) {
            (void)call_regs4(0x4119C4u, ops, (int32_t)(uintptr_t)s, 0, 0, 0);
        }
        break;
    case 3u: {
        uint8_t sub = ord[0xAD];
        const void *dst = NULL;
        if (sub == 0u) {
            int32_t is_player = 0;
            int32_t idx = call_regs4(0x4860C4u, ops, (int32_t)(uint32_t)ord[0xAF],
                                     (int32_t)(uintptr_t)&is_player, 0, 0);
            if (is_player != 0) {
                uint8_t *p = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
                    0x472714u, ops, 0, 0, 0, 0);
                dst = p + 0x24u; /* inline 0x48257C */
            } else {
                const uint8_t *ts = g->squads_530014 + (ptrdiff_t)idx * 0xE8;
                if ((int32_t)(int8_t)ts[0x3B] > 0)
                    dst = ts + 0x48u;
            }
        } else if (sub == 2u) {
            uint8_t nav_id = ord[m177_rds32(s, 0x98u) + 0xAF];
            dst = (const void *)(uintptr_t)(uint32_t)call_regs4(
                0x4843A8u, ops, (int32_t)(uint32_t)nav_id, 0, 0, 0);
        }
        if (dst != NULL) {
            (void)call_regs4(0x4124DCu, ops, (int32_t)(uintptr_t)s,
                             (int32_t)(uintptr_t)dst, dt, 0);
        }
        if (m177_rds32(s, 0xE4u) < 1 && s[0xDA] == 1u)
            (void)call_regs4(0x4119C4u, ops, (int32_t)(uintptr_t)s, 0, 0, 0);
        break;
    }
    case 4u:
    case 5u:
        if (m177_rds32(s, 0xE4u) < 1 && s[0xDA] == 1u)
            (void)call_regs4(0x4119C4u, ops, (int32_t)(uintptr_t)s, 0, 0, 0);
        break;
    case 7u:
        if (s[0x3F] != 0u) {
            uint8_t *s2 = g->squads_530014 + (size_t)(int32_t)(int8_t)s[0x30] * 0xE8u;
            u178_dematerialize(s2, g, ops);
        }
        s[0x40] = 0u;
        break;
    default:
        break;
    }
}

void ow_squad_materialize(int32_t squad_idx, const ow_units_globals *g,
                          const ow_units_ops *ops)
{
    uint8_t *s = g->squads_530014 + (size_t)squad_idx * 0xE8u;
    int32_t parent;
    int32_t m, rank = 0;

    (void)call_regs4(0x4C5DB0u, ops, (int32_t)(uintptr_t)(s + 0x60u),
                     (int32_t)(uintptr_t)(s + 0x68u), 0, 0);
    parent = call_regs4(0x4CCB58u, ops, (int32_t)(int8_t)s[0x38], 0, 0, 0);

    for (m = 0; m < (int32_t)(int8_t)s[0x39]; m++) {
        int32_t slot = -1;
        int32_t k, mem_id;
        uint8_t *live;

        for (k = 0; k < 0x30; k++) {
            if ((int8_t)g->vis_owners_533ad4[k] < 0) {
                slot = k;
                break;
            }
        }
        if (slot < 0)
            return;

        mem_id = (int32_t)m177_rds16(s, 0x3Cu) + m;
        (void)call_regs4(0x453464u, ops, mem_id,
                         (int32_t)(uintptr_t)g->vis_nodes_533a14[slot], 0, 0);
        g->vis_owners_533ad4[slot] = (uint8_t)(s[0x3C] + (uint8_t)m);

        if (s[0xA5] != 0u) {
            uint8_t *lu = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
                0x453450u, ops, mem_id, 0, 0, 0);
            parent = call_regs4(0x4CCB58u, ops, (int32_t)m177_rds16(lu, 0x148u),
                                0, 0, 0);
        }
        m171_wr32(g->vis_nodes_533a14[slot], 0x160u, (uint32_t)parent);

        live = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
            0x453450u, ops, mem_id, 0, 0, 0);
        if (ops->vcall04(live) != 0u) {
            int32_t off[3];
            (void)call_regs4_s1(0x4335E4u, ops, (int32_t)(int8_t)s[0x3E],
                                rank, 0x100, (int32_t)(uintptr_t)off,
                                (int32_t)(uintptr_t)(s + 0x68u));
            off[0] += m177_rds32(s, 0x48u);
            off[1] += m177_rds32(s, 0x4Cu);
            off[2] += m177_rds32(s, 0x50u);
            (void)call_regs4(0x4824F8u, ops, (int32_t)(uintptr_t)live,
                             (int32_t)(uintptr_t)off, 0, 0);
            (void)call_regs4(0x48250Cu, ops, (int32_t)(uintptr_t)live,
                             (int32_t)(uintptr_t)(s + 0x60u), 0, 0);
            m171_wr32(live, 0x18u, (uint32_t)(int32_t)(int8_t)s[0x44]); /* inline 0x482550 */
            ops->vcall14(live, (int32_t)(int8_t)s[0x30], rank);
            /* inline 0x4548C4 no-op */
            m171_wr32(g->vis_nodes_533a14[slot], 0x10u, 1u);
            live[0x16B] = s[0x98];
            rank++;
        } else {
            m171_wr32(g->vis_nodes_533a14[slot], 0x10u, 0u);
        }
    }
    s[0x3F] = 1u;
    m177_wr16(s, 0x42u, 0x5A);
}

void ow_units_lod_materialize(const int32_t *focus_pts, int32_t focus_cnt,
                              int32_t dt, const ow_units_globals *g,
                              const ow_units_ops *ops)
{
    int32_t scores[64];
    int32_t top9[9];
    int32_t i, j, k, n, worst;

    for (i = 0; i < *g->unit_count_530010; i++) {
        uint8_t *s = g->squads_530014 + (size_t)i * 0xE8u;
        int32_t cd = (int32_t)m177_rds16(s, 0x42u) - (int32_t)(int16_t)dt;
        int32_t best;

        if (cd < 0)
            cd = 0;
        m177_wr16(s, 0x42u, (int16_t)cd);

        best = u178_abs(m177_rds32(s, 0x48u) - focus_pts[0])
             + u178_abs(m177_rds32(s, 0x4Cu) - focus_pts[1])
             + (u178_abs(m177_rds32(s, 0x50u) - focus_pts[2]) >> 2);
        for (j = 1; j < focus_cnt; j++) {
            int32_t d = u178_abs(m177_rds32(s, 0x48u) - focus_pts[(size_t)j * 3u + 0u])
                      + u178_abs(m177_rds32(s, 0x4Cu) - focus_pts[(size_t)j * 3u + 1u])
                      + (u178_abs(m177_rds32(s, 0x50u) - focus_pts[(size_t)j * 3u + 2u]) >> 2);
            if (d < best)
                best = d;
        }

        if (m177_rds16(s, 0x42u) > 0) {
            if (s[0x3F] != 0u)
                best >>= 2;
            else
                best <<= 2;
        }
        if (s[0xA5] == 0u && (s[0x40] == 0u || (int32_t)(int8_t)s[0x3B] < 1)) {
            if (best < 0x2000000)
                best = 0x2000000;
        }
        scores[i] = best;
    }

    n = *g->unit_count_530010;
    if (n >= 1) {
        worst = 0;
        for (k = 0; k < 9; k++) {
            if (k < n) {
                top9[k] = k;
                if (scores[worst] < scores[k])
                    worst = k;
            }
        }
        for (i = 9; i < n; i++) {
            if (scores[i] < scores[top9[worst]]) {
                top9[worst] = i;
                worst = 0;
                for (k = 1; k < 9; k++) {
                    if (scores[top9[worst]] < scores[top9[k]])
                        worst = k;
                }
            }
        }
    }

    n = *g->unit_count_530010;
    for (i = 0; i < n; i++)
        scores[i] = 0;
    for (k = 0; k < 9; k++) {
        if (k < n)
            scores[top9[k]] = 1;
    }

    for (i = 0; i < *g->unit_count_530010; i++) {
        uint8_t *s = g->squads_530014 + (size_t)i * 0xE8u;
        if (s[0x3F] != 0u && scores[i] == 0)
            u178_dematerialize(s, g, ops);
    }

    for (i = 0; i < *g->unit_count_530010; i++) {
        uint8_t *s = g->squads_530014 + (size_t)i * 0xE8u;
        if (s[0x3F] == 0u && scores[i] == 1 && s[0x40] != 0u)
            (void)call_regs4(0x41230Cu, ops, i, 0, 0, 0);
    }
}

void ow_squad_acquire_target(uint8_t *s, const ow_units_globals *g,
                             const ow_units_ops *ops)
{
    uint8_t found = 0u;
    int32_t best_score = 0;
    int32_t best_idx = 0;
    int32_t cnt = call_regs4(0x436738u, ops, 0, 0, 0, 0);
    uint8_t *const *list = (uint8_t *const *)(uintptr_t)(uint32_t)call_regs4(
        0x436754u, ops, 0, 0, 0, 0);
    int32_t i;

    if (cnt < 1)
        return;

    for (i = 0; i < cnt; i++) {
        uint8_t *a = list[i];
        int32_t dx, dy, dz, ax, ay, az, mn, mx, dist32, score;
        int32_t oidx;
        const uint8_t *ord;

        if (ops->vcall04(a) == 0u)
            continue;
        if (m177_rds32(a, 0x18u) == (int32_t)(int8_t)s[0x44])
            continue;

        /* inline 0x48257C: a + 0x24 */
        dx = m177_rds32(a, 0x24u) - m177_rds32(s, 0x48u);
        dy = m177_rds32(a, 0x28u) - m177_rds32(s, 0x4Cu);
        dz = m177_rds32(a, 0x2Cu) - m177_rds32(s, 0x50u);
        ax = u178_abs(dx);
        ay = u178_abs(dy);
        az = u178_abs(dz);
        mn = (ax < ay) ? ax : ay;
        mx = (ax < ay) ? ay : ax;
        dist32 = (mx + (mn >> 1) + (az >> 2)) / 32;
        if (dist32 < 1)
            dist32 = 1;

        score = (int32_t)(uint16_t)m177_rds16(a, 0x12u) - dist32;
        if ((int32_t)m177_rds16(s, 0xDCu) == i && s[0xDA] == 1u)
            score += 0x14;

        oidx = (int32_t)(int8_t)s[0xA7];
        ord = s + oidx * 16;
        if (ord[0xAC] == 3u && m177_rds32(a, 0u) == 2) {
            const uint8_t *ts = g->squads_530014 + (size_t)m177_rds32(a, 0x14Cu) * 0xE8u;
            if ((int32_t)(int8_t)ts[0x20] == (int32_t)(uint32_t)ord[0xAF])
                score += 0xC8;
        }

        if ((int16_t)score > (int16_t)best_score) {
            best_score = score;
            best_idx = i;
            found = 1u;
        }
    }

    s[0xDA] = found;
    m177_wr16(s, 0xDCu, (int16_t)best_idx);
    m177_wr16(s, 0xDEu, (int16_t)best_score);
    if (found != 0u) {
        if (s[0xA4] == 0u)
            s[0xA4] = 1u;
    } else {
        s[0xA4] = 0u;
    }
}

void ow_units_update_tick(const int32_t *focus_pts, int32_t focus_cnt,
                          const ow_units_globals *g, const ow_units_ops *ops)
{
    int32_t dt = (int32_t)(int16_t)call_regs4(0x4CC53Cu, ops, 0, 0, 0, 0);
    int32_t i;

    (void)call_regs4(0x412760u, ops, (int32_t)(uintptr_t)focus_pts,
                     focus_cnt, dt, 0);

    for (i = 0; i < *g->unit_count_530010; i++) {
        uint8_t *s = g->squads_530014 + (size_t)i * 0xE8u;
        int32_t alive;

        if (s[0x40] != 0u && (int32_t)(int8_t)s[0x3B] > 0) {
            int32_t cd = m177_rds32(s, 0xE4u);
            if (cd > 0) {
                cd -= dt;
                if (cd <= 0)
                    cd = 0;
                m171_wr32(s, 0xE4u, (uint32_t)cd);
            }

            if (s[0x3F] != 0u) {
                int32_t m, rank;
                int32_t oidx;
                uint8_t otype;

                (void)call_regs4(0x4C5DB0u, ops, (int32_t)(uintptr_t)(s + 0x60u),
                                 (int32_t)(uintptr_t)(s + 0x68u), 0, 0);
                if (m177_rds16(s, 0xE0u) <= 0) {
                    (void)call_regs4(0x413FE0u, ops, (int32_t)(uintptr_t)s, 0, 0, 0);
                    m177_wr16(s, 0xE0u,
                              (int16_t)((call_regs4(0x4C65D9u, ops, 0, 0, 0, 0) & 0x1F) + 0x69));
                } else {
                    m177_wr16(s, 0xE0u, (int16_t)(m177_rds16(s, 0xE0u) - (int16_t)dt));
                }

                for (m = 0; m < (int32_t)(int8_t)s[0x39]; m++) {
                    uint8_t *u = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
                        0x453450u, ops, (int32_t)m177_rds16(s, 0x3Cu) + m, 0, 0, 0);
                    if (u[0x10] != 0u)
                        ops->vcall28(u, (int32_t)(int16_t)dt);
                }

                s[0x3B] = 0u;
                rank = 0;
                for (m = 0; m < (int32_t)(int8_t)s[0x39]; m++) {
                    uint8_t *u = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
                        0x453450u, ops, (int32_t)m177_rds16(s, 0x3Cu) + m, 0, 0, 0);
                    if (ops->vcall04(u) == 0u)
                        continue;
                    m171_wr32(u, 0x150u, (uint32_t)rank);
                    if (rank == 0) {
                        /* inline 0x48257C (u+0x24) and 0x4824F4 (u+0x30) */
                        m171_wr32(s, 0x48u, m171_rd32(u, 0x24u));
                        m171_wr32(s, 0x4Cu, m171_rd32(u, 0x28u));
                        m171_wr32(s, 0x50u, m171_rd32(u, 0x2Cu));
                        m177_wr16(s, 0x60u, m177_rds16(u, 0x30u));
                        m177_wr16(s, 0x62u, m177_rds16(u, 0x32u));
                        m177_wr16(s, 0x64u, m177_rds16(u, 0x34u));
                    }
                    s[0x3B] = (uint8_t)(s[0x3B] + 1u);
                    rank++;
                }

                oidx = (int32_t)(int8_t)s[0xA7];
                otype = s[oidx * 16 + 0xAC];
                if (otype >= 1u && otype <= 5u) {
                    if (m177_rds32(s, 0xE4u) < 1 && s[0xDA] == 1u)
                        (void)call_regs4(0x4119C4u, ops, (int32_t)(uintptr_t)s, 0, 0, 0);
                } else if (otype == 7u) {
                    if (s[0x3F] != 0u) {
                        uint8_t *s2 = g->squads_530014 + (size_t)(int32_t)(int8_t)s[0x30] * 0xE8u;
                        u178_dematerialize(s2, g, ops);
                    }
                    s[0x40] = 0u;
                }
            } else {
                if (m177_rds16(s, 0xE0u) <= 0) {
                    (void)call_regs4(0x413FE0u, ops, (int32_t)(uintptr_t)s, 0, 0, 0);
                    m177_wr16(s, 0xE0u,
                              (int16_t)((call_regs4(0x4C65D9u, ops, 0, 0, 0, 0) & 0x1F) + 0x69));
                } else {
                    m177_wr16(s, 0xE0u, (int16_t)(m177_rds16(s, 0xE0u) - (int16_t)dt));
                }
                (void)call_regs4(0x411B7Cu, ops, (int32_t)(uintptr_t)s, dt, 0, 0);
            }
        }

        alive = (int32_t)(int8_t)s[0x3B];
        if (alive > 0) {
            int32_t sx = 0, sy = 0, sz = 0, d;
            for (d = 0; d < (int32_t)(int8_t)s[0x3B]; d++) {
                uint8_t *u1 = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
                    0x453450u, ops, (int32_t)m177_rds16(s, 0x3Cu) + d, 0, 0, 0);
                uint8_t *u2, *u3;
                sx += m177_rds32(u1, 0x24u);
                u2 = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
                    0x453450u, ops, (int32_t)m177_rds16(s, 0x3Cu) + d, 0, 0, 0);
                sy += m177_rds32(u2, 0x28u);
                u3 = (uint8_t *)(uintptr_t)(uint32_t)call_regs4(
                    0x453450u, ops, (int32_t)m177_rds16(s, 0x3Cu) + d, 0, 0, 0);
                sz += m177_rds32(u3, 0x2Cu);
            }
            alive = (int32_t)(int8_t)s[0x3B];
            m171_wr32(s, 0x54u, (uint32_t)(sx / alive));
            m171_wr32(s, 0x58u, (uint32_t)(sy / (int32_t)(int8_t)s[0x3B]));
            m171_wr32(s, 0x5Cu, (uint32_t)(sz / (int32_t)(int8_t)s[0x3B]));
        }

        if (s[0xA5] != 0u) {
            const uint8_t *p = (const uint8_t *)(uintptr_t)(uint32_t)call_regs4(
                0x47271Cu, ops, 0, 0, 0, 0);
            const uint8_t *w = (const uint8_t *)(uintptr_t)(uint32_t)call_regs4(
                0x4843D4u, ops, 0, 0, 0, 0);
            /* inline 0x48257C (p+0x24) and 0x4824F4 (p+0x30) */
            m171_wr32(s, 0x48u, m171_rd32(p, 0x24u));
            m171_wr32(s, 0x4Cu, m171_rd32(p, 0x28u));
            m171_wr32(s, 0x50u, m171_rd32(p, 0x2Cu));
            m177_wr16(s, 0x60u, m177_rds16(p, 0x30u));
            m177_wr16(s, 0x62u, m177_rds16(p, 0x32u));
            s[0xA7] = 0u;
            m177_wr16(s, 0x64u, m177_rds16(p, 0x34u));
            s[0xAC] = w[0x30BC];
            s[0xAD] = w[0x30BD];
            s[0xAF] = w[0x30BF];
        }

        if (s[0x40] != 0u && (int32_t)(int8_t)s[0x3B] > 0)
            (void)call_regs4(0x411808u, ops, (int32_t)(uintptr_t)s, 0, 0, 0);
    }
}

/* =========================================================================
 * Batch 179: 0x4A9888 Projectile & Env Pool Tick (29 hooks + 3 <5B inlines:
 * 0x4172FC u8[t]=2, 0x438300 u8[t]=0, 0x48257C actor+0x24).
 * ========================================================================= */

static int32_t ray_call(const ow_proj_ops *ops, uint32_t va,
                        int32_t eax, int32_t edx, int32_t ebx, int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return ops->call_regs(va, &a);
}

static int32_t p179_f32_bits(float v)
{
    int32_t bits;
    memcpy(&bits, &v, sizeof bits);
    return bits;
}

static float p179_rdf32(const uint8_t *p, size_t off)
{
    float v;
    memcpy(&v, p + off, sizeof v);
    return v;
}

static void p179_wrf32(uint8_t *p, size_t off, float v)
{
    memcpy(p + off, &v, sizeof v);
}

static int32_t p179_abs32(int32_t v)
{
    return v < 0 ? (int32_t)(0u - (uint32_t)v) : v;
}

static int32_t p179_isqrt(int32_t n)
{
    uint32_t root = 0u;
    uint32_t bit = 0x40000000u;
    int32_t rem = n;
    while (bit != 0u) {
        if (rem >= (int32_t)bit) {
            int32_t t = rem - (int32_t)bit;
            if (t >= (int32_t)root) {
                rem = t - (int32_t)root;
                root = (root >> 1) | bit;
                bit >>= 2;
                continue;
            }
        }
        root >>= 1;
        bit >>= 2;
    }
    return (int32_t)root;
}

static void p179_stop_loop_snd(uint8_t *proj, const ow_proj_globals *g,
                               const ow_proj_ops *ops)
{
    int32_t sid = (int32_t)(int16_t)ray_call(
        ops, 0x4B2920u, (int32_t)(*g->sound_obj_a045a4),
        (int32_t)m171_rd32(proj, 0x2Cu), 0, 0);
    m171_wr32(g->snd_req_fa265c, 0x00u, (uint32_t)sid);
    m171_wr32(g->snd_req_fa265c, 0x04u,
              (uint32_t)(int32_t)m177_rds16(proj, 0x36u));
    (void)ray_call(ops, 0x4AE940u, (int32_t)(*g->sound_obj_a045a4), 0, 0, 0);
}

static void p179_play_pos_snd(const uint8_t *pos, uint32_t snd_id, int32_t mode,
                              const ow_proj_globals *g, const ow_proj_ops *ops)
{
    uint8_t *pos_dst = g->snd_req_fa265c + 0xD4u;
    memcpy(pos_dst, pos, 12u);
    m171_wr32(g->snd_req_fa265c, 0x00u, snd_id);
    m171_wr32(g->snd_req_fa265c, 0x28u, (uint32_t)(uintptr_t)pos_dst);
    (void)ray_call(ops, 0x4AE6B4u, mode, 0, 0, 0);
}

int32_t ow_proj_loop_sound_id(uint32_t type)
{
    static const int16_t lut[42] = {
        0x41, 0x35, 0x3A, 0x3D, 0x39, 0x43, 0x46, 0x40,
        0x40, 0x42, 0x34, 0x37, 0x3B, 0x44,   -1, 0x3A,
        0x38, 0x3C, 0x3F, 0x36, 0x24, 0x23, 0x2D, 0x26,
        0x22, 0x27, 0x2A, 0x29, 0x2C, 0x29, 0x2B, 0x28,
        0x45, 0x2C, 0x4A, 0x97, 0x22, 0x22, 0x28, 0x2B,
        0x9D, 0x37
    };
    if (type > 0x29u)
        return -1;
    return (int32_t)lut[type];
}

void ow_ballistic_slot_free(uint8_t *proj)
{
    uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x28u);
    m[0] = 0u;
}

void ow_homing_slot_free(uint8_t *proj)
{
    uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x28u);
    m[0] = 0u;
    m171_wr32(m, 0x04u, 0u);
}

void ow_swarm_slot_free(uint8_t *proj)
{
    uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x28u);
    m[0x1E] = 0u;
}

void ow_proj_linear_step(uint8_t *proj, float dt_sec, int32_t gravity)
{
    uint8_t *m;
    int k;

    memcpy(proj + 0x0Cu, proj, 12u);
    m = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x28u);
    if (m[0x14] != 0u) {
        float vz = (float)((double)p179_rdf32(m, 0x0Cu) -
                           (double)gravity * (double)dt_sec);
        p179_wrf32(m, 0x0Cu, vz);
    }
    m = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x28u);
    for (k = 0; k < 3; k++) {
        double v = (double)p179_rdf32(m, 4u + (size_t)k * 4u) * (double)dt_sec;
        int32_t p = (int32_t)(v + (double)m177_rds32(proj, (size_t)k * 4u));
        m171_wr32(proj, (size_t)k * 4u, (uint32_t)p);
    }
}

void ow_proj_free(uint8_t *proj, const ow_proj_globals *g,
                  const ow_proj_ops *ops)
{
    uint32_t type = m171_rd32(proj, 0x2Cu);
    uint8_t vk, mk, tk;

    m177_wr16(proj, 0x30u, 0);
    proj[0x40] = 0u;
    if (type == 0x18u || type == 0x24u || type == 0x25u ||
        type == 0x16u || type == 0x0Au) {
        p179_stop_loop_snd(proj, g, ops);
    }

    vk = proj[0x41];
    if (vk == 1u || vk == 3u) {
        uint8_t *vis = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x20u);
        vis[0] = 0u;
    } else if (vk == 2u) {
        uint8_t *vis = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x20u);
        uint8_t *sub;
        vis[0] = 0u;
        sub = (uint8_t *)(uintptr_t)m171_rd32(vis, 0x04u);
        m171_wr32(sub, 0x0Cu, 0u);
    }

    mk = proj[0x43];
    if (mk == 1u) {
        uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x28u);
        m[0] = 0u;
    } else if (mk == 2u) {
        (void)ray_call(ops, 0x451760u, (int32_t)(uintptr_t)proj, 0, 0, 0);
    } else if (mk == 3u) {
        (void)ray_call(ops, 0x45161Cu, (int32_t)(uintptr_t)proj, 0, 0, 0);
    } else if (mk == 4u) {
        (void)ray_call(ops, 0x48FEE0u, (int32_t)(uintptr_t)proj, 0, 0, 0);
    }

    tk = proj[0x42];
    if (tk == 1u) {
        uint8_t *t = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x24u);
        t[0] = 0u;
    } else if (tk == 2u) {
        /* inline 4B 0x4172FC */
        uint8_t *t = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x24u);
        t[0] = 2u;
    } else if (tk == 3u) {
        /* inline 4B 0x438300 */
        uint8_t *t = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x24u);
        t[0] = 0u;
    }

    proj[0x43] = 0u;
    proj[0x42] = 0u;
    proj[0x41] = 0u;
}

void ow_trail_ribbon_tick(uint8_t *pool, int32_t cnt, int8_t dt)
{
    int32_t i;
    uint8_t *p = pool;

    for (i = 0; i < cnt; i++, p += 0x7Cu) {
        int16_t acc, step;
        int32_t drift;
        if (p[0] == 0u)
            continue;
        acc = (int16_t)(m177_rds16(p, 0x72u) + (int16_t)dt);
        step = m177_rds16(p, 0x74u);
        m177_wr16(p, 0x72u, acc);
        if (acc >= step) {
            acc = (int16_t)(acc - step);
            m177_wr16(p, 0x72u, acc);
            if (acc >= m177_rds16(p, 0x74u))
                m177_wr16(p, 0x72u, 0);
            if ((int8_t)p[0] == 1) {
                if ((int8_t)p[1] < (int8_t)p[2])
                    p[1] = (uint8_t)((int8_t)p[1] + 1);
                p[3] = (uint8_t)((int8_t)p[3] + 1);
                if ((int8_t)p[3] > 8)
                    p[3] = 0u;
            } else {
                p[1] = (uint8_t)((int8_t)p[1] - 1);
                p[0] = (uint8_t)(p[0] + 1u);
                if ((int8_t)p[1] == 0) {
                    p[3] = 0u;
                    p[1] = 0u;
                    p[0] = 0u;
                }
            }
        }
        drift = (int32_t)(int8_t)p[0x70];
        if (drift != 0) {
            int k;
            for (k = 0; k < 9; k++) {
                size_t zoff = 0x0Cu + (size_t)k * 12u;
                m171_wr32(p, zoff, (uint32_t)(m177_rds32(p, zoff) + drift));
            }
        }
        if ((int8_t)p[0] == 1) {
            int32_t idx = (int32_t)(int8_t)p[3];
            const uint8_t *src = (const uint8_t *)(uintptr_t)m171_rd32(p, 0x78u);
            uint8_t *dst = p + 4 + idx * 12;
            memcpy(dst, src, 12u);
        }
    }
}

void ow_homing_steer_angles(uint8_t *slot, float dt, const ow_proj_ops *ops)
{
    const uint8_t *tgt = (const uint8_t *)(uintptr_t)m171_rd32(slot, 0x18u);
    const uint8_t *pos = (const uint8_t *)(uintptr_t)m171_rd32(slot, 0x10u);
    int32_t dx = m177_rds32(tgt, 0u) - m177_rds32(pos, 0u);
    int32_t dy = m177_rds32(tgt, 4u) - m177_rds32(pos, 4u);
    int32_t dz = m177_rds32(tgt, 8u) - m177_rds32(pos, 8u);
    int32_t ax = p179_abs32(dx);
    int32_t ay = p179_abs32(dy);
    int32_t hdist = (ax < ay) ? ((ax >> 1) + ay) : ((ay >> 1) + ax);
    int32_t yaw = (ray_call(ops, 0x4C52BCu, dx, dy, 0, 0) + 0x1000) % 0x1000;
    int32_t pitch = (0x1000 - ray_call(ops, 0x4C52BCu, dz, hdist, 0, 0)) % 0x1000;
    int32_t cur, adiff;
    float step;

    if (pitch > 0x400 && pitch < 0xC00)
        pitch = (0x400 - pitch + 0x1000) % 0x1000;

    /* Yaw at +0x0C */
    cur = (int32_t)m177_rds16(slot, 0x0Cu);
    if (cur - yaw > 0x800)
        yaw += 0x1000;
    if (yaw - cur > 0x800)
        yaw -= 0x1000;
    adiff = p179_abs32(cur - yaw);
    step = (float)((double)m177_rds16(slot, 0x28u) * (double)dt);
    if (!((double)adiff > (double)step)) {
        m177_wr16(slot, 0x0Cu, (int16_t)yaw);
    } else if (cur < yaw) {
        m177_wr16(slot, 0x0Cu,
                  (int16_t)(int32_t)((double)m177_rds16(slot, 0x0Cu) + (double)step));
    } else {
        m177_wr16(slot, 0x0Cu,
                  (int16_t)(int32_t)((double)m177_rds16(slot, 0x0Cu) - (double)step));
    }
    if (m177_rds16(slot, 0x34u) > 0) {
        double w = (double)m177_rds16(slot, 0x34u) * (double)dt;
        int32_t mod = (int32_t)(w * 0.5);
        int32_t r = ray_call(ops, 0x4C65D9u, 0, 0, 0, 0) % mod;
        int32_t ny = (int32_t)((double)r - w * 0.25 + (double)m177_rds16(slot, 0x0Cu));
        m177_wr16(slot, 0x0Cu, (int16_t)ny);
    }
    if (m177_rds16(slot, 0x0Cu) >= 0x1000)
        m177_wr16(slot, 0x0Cu, (int16_t)(m177_rds16(slot, 0x0Cu) - 0x1000));
    if (m177_rds16(slot, 0x0Cu) < 0)
        m177_wr16(slot, 0x0Cu, (int16_t)(m177_rds16(slot, 0x0Cu) + 0x1000));

    /* Pitch at +0x08 */
    cur = (int32_t)m177_rds16(slot, 0x08u);
    if (cur - pitch > 0x800)
        pitch += 0x1000;
    if (pitch - cur > 0x800)
        pitch -= 0x1000;
    adiff = p179_abs32(cur - pitch);
    step = (float)((double)m177_rds16(slot, 0x28u) * (double)dt);
    if (!((double)adiff > (double)step)) {
        m177_wr16(slot, 0x08u, (int16_t)pitch);
    } else if (cur < pitch) {
        m177_wr16(slot, 0x08u,
                  (int16_t)(int32_t)((double)m177_rds16(slot, 0x08u) + (double)step));
    } else {
        m177_wr16(slot, 0x08u,
                  (int16_t)(int32_t)((double)m177_rds16(slot, 0x08u) - (double)step));
    }
    if (m177_rds16(slot, 0x34u) > 0) {
        double w = (double)m177_rds16(slot, 0x34u) * (double)dt;
        int32_t mod = (int32_t)(w * 0.5);
        int32_t r = ray_call(ops, 0x4C65D9u, 0, 0, 0, 0) % mod;
        int32_t np = (int32_t)((double)r - w * 0.25 + (double)m177_rds16(slot, 0x08u));
        m177_wr16(slot, 0x08u, (int16_t)np);
    }
    if (m177_rds16(slot, 0x08u) >= 0x1000)
        m177_wr16(slot, 0x08u, (int16_t)(m177_rds16(slot, 0x08u) - 0x1000));
    if (m177_rds16(slot, 0x08u) < 0)
        m177_wr16(slot, 0x08u, (int16_t)(m177_rds16(slot, 0x08u) + 0x1000));
}

void ow_homing_mover_tick(uint8_t *pool, int32_t cnt, int32_t grav,
                          const ow_proj_ops *ops)
{
    float dt = ops->frame_dt_scaled_sec();
    int32_t i;
    uint8_t *s = pool;

    for (i = 0; i < cnt; i++, s += 0x3Cu) {
        uint8_t *vis;
        int32_t local_mat[9];
        void *mat_ptr;
        int16_t cur_spd, tgt_spd;
        int32_t v_in[3], v_out[3];
        uint8_t *pos;

        if (s[0] == 0u)
            continue;
        if (s[1] != 0u || m177_rds16(s, 0x30u) > 0) {
            int32_t rem = (int32_t)m177_rds16(s, 0x30u);
            int32_t drop = (int32_t)m177_rds16(s, 0x32u);
            int32_t ng;
            if (rem > 0 && drop <= rem)
                drop = rem;
            m177_wr16(s, 0x30u, (int16_t)(rem - drop));
            pos = (uint8_t *)(uintptr_t)m171_rd32(s, 0x10u);
            m171_wr32(pos, 8u, (uint32_t)(m177_rds32(pos, 8u) - drop));
            ng = (int32_t)((double)(int16_t)grav * (double)dt +
                           (double)m177_rds16(s, 0x32u));
            m177_wr16(s, 0x32u, (int16_t)ng);
        }
        if (s[0x14] == 2u)
            m171_wr32(s, 0x18u, (uint32_t)(uintptr_t)(s + 0x1Cu));
        if (s[0x14] != 0u) {
            ow_cb_args a;
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)s;
            a.stack[0] = p179_f32_bits(dt);
            (void)ops->call_regs(0x451770u, &a);
        }

        vis = (uint8_t *)(uintptr_t)m171_rd32(s, 0x04u);
        if (vis != NULL) {
            m177_wr16(vis, 0xE4u, m177_rds16(s, 0x08u));
            m177_wr16(vis, 0xE6u, m177_rds16(s, 0x0Au));
            m177_wr16(vis, 0xE8u, m177_rds16(s, 0x0Cu));
            mat_ptr = vis + 0xB4u;
        } else {
            mat_ptr = local_mat;
        }
        if (vis == NULL || s[0x14] != 0u) {
            (void)ray_call(ops, 0x4C5DB0u, (int32_t)(uintptr_t)(s + 0x08u),
                           (int32_t)(uintptr_t)mat_ptr, 0, 0);
        }

        cur_spd = m177_rds16(s, 0x2Au);
        tgt_spd = m177_rds16(s, 0x2Cu);
        if (cur_spd < tgt_spd) {
            float delta = (float)((double)m177_rds16(s, 0x2Eu) * (double)dt);
            float ftgt = (float)tgt_spd;
            float nv = (float)((double)cur_spd + (double)delta);
            float picked = (nv < ftgt) ? nv : ftgt;
            int16_t nc = (int16_t)(int32_t)picked;
            int16_t t2 = m177_rds16(s, 0x2Cu);
            if (nc > t2)
                nc = t2;
            m177_wr16(s, 0x2Au, nc);
        } else if (cur_spd > tgt_spd) {
            /* Original Watcom bug at 0x451B7F: picks min(nv, ftgt) then clamps >= tgt. */
            float delta = (float)((double)m177_rds16(s, 0x2Eu) * (double)dt);
            float ftgt = (float)tgt_spd;
            float nv = (float)((double)cur_spd - (double)delta);
            float picked = (nv < ftgt) ? nv : ftgt;
            int16_t nc = (int16_t)(int32_t)picked;
            int16_t t2 = m177_rds16(s, 0x2Cu);
            if (nc < t2)
                nc = t2;
            m177_wr16(s, 0x2Au, nc);
        }

        v_in[0] = 0;
        v_in[1] = (int32_t)((double)m177_rds16(s, 0x2Au) * (double)dt);
        v_in[2] = 0;
        (void)ray_call(ops, 0x4C6684u, (int32_t)(uintptr_t)mat_ptr,
                       (int32_t)(uintptr_t)v_in, (int32_t)(uintptr_t)v_out, 0);
        if (s[2] == 1u)
            (void)ray_call(ops, 0x43883Cu, (int32_t)(uintptr_t)s, 0, 0, 0);
        pos = (uint8_t *)(uintptr_t)m171_rd32(s, 0x10u);
        m171_wr32(pos, 0u, (uint32_t)(m177_rds32(pos, 0u) + v_out[0]));
        m171_wr32(pos, 4u, (uint32_t)(m177_rds32(pos, 4u) + v_out[1]));
        m171_wr32(pos, 8u, (uint32_t)(m177_rds32(pos, 8u) + v_out[2]));
    }
}

void ow_ballistic_mover_tick(uint8_t *pool, int32_t cnt, int32_t grav,
                             const ow_proj_ops *ops)
{
    float dt = ops->frame_dt_scaled_sec();
    int32_t i;
    uint8_t *s = pool;

    for (i = 0; i < cnt; i++, s += 0x14u) {
        float vx, vy, vz;
        double drag;
        uint8_t *pos;

        if (s[0] == 0u || s[3] != 0u)
            continue;
        vz = (float)((double)p179_rdf32(s, 0x0Cu) -
                     (double)(int16_t)grav * (double)dt);
        if (vz < -4096.0f)
            vz = -4096.0f;
        p179_wrf32(s, 0x0Cu, vz);

        vx = p179_rdf32(s, 0x04u);
        vy = p179_rdf32(s, 0x08u);
        pos = (uint8_t *)(uintptr_t)m171_rd32(s, 0x10u);
        m171_wr32(pos, 0u,
                  (uint32_t)(int32_t)((double)m177_rds32(pos, 0u) +
                                      (double)vx * (double)dt));
        m171_wr32(pos, 4u,
                  (uint32_t)(int32_t)((double)m177_rds32(pos, 4u) +
                                      (double)vy * (double)dt));
        m171_wr32(pos, 8u,
                  (uint32_t)(int32_t)((double)m177_rds32(pos, 8u) +
                                      (double)vz * (double)dt));
        drag = 1.0 - (double)dt * 0.1;
        p179_wrf32(s, 0x04u, (float)((double)vx * drag));
        p179_wrf32(s, 0x08u, (float)((double)vy * drag));
    }
}

void ow_swarm_mover_tick(uint8_t *pool, int32_t cnt, const ow_proj_ops *ops)
{
    float dt = ops->frame_dt_scaled_sec();
    int32_t i;
    uint8_t *s = pool;

    for (i = 0; i < cnt; i++, s += 0x20u) {
        int32_t step;
        const uint8_t *tgt;
        uint8_t *pos;
        int32_t mat[9], v_in[3], v_out[3];
        int k;

        if (s[0x1E] == 0u)
            continue;
        step = (int32_t)((double)m177_rds16(s, 0x1Cu) * (double)dt);
        tgt = (const uint8_t *)(uintptr_t)m171_rd32(s, 0x08u);
        if (tgt != NULL) {
            int32_t dx, dy, dz, dist;
            pos = (uint8_t *)(uintptr_t)m171_rd32(s, 0x0Cu);
            dx = m177_rds32(tgt, 0u) - m177_rds32(pos, 0u);
            dy = m177_rds32(tgt, 4u) - m177_rds32(pos, 4u);
            dz = m177_rds32(tgt, 8u) - m177_rds32(pos, 8u);
            dist = ray_call(ops, 0x4C68B8u, (int32_t)(uintptr_t)tgt,
                            (int32_t)(uintptr_t)pos, 0, 0);
            if (dist < 2)
                dist = 2;
            m171_wr32(pos, 0u, (uint32_t)(m177_rds32(pos, 0u) + (dx * step) / dist));
            m171_wr32(pos, 4u, (uint32_t)(m177_rds32(pos, 4u) + (dy * step) / dist));
            m171_wr32(pos, 8u, (uint32_t)(m177_rds32(pos, 8u) + (dz * step) / dist));
        }

        for (k = 0; k < 3; k++) {
            size_t ao = (size_t)k * 2u;
            double ang = (double)m177_rds16(s, ao) +
                         ((double)m177_rds16(s, 0x14u + ao) * (double)dt) * 60.0;
            m177_wr16(s, ao, (int16_t)(int32_t)ang);
        }

        (void)ray_call(ops, 0x4C5DB0u, (int32_t)(uintptr_t)s,
                       (int32_t)(uintptr_t)mat, 0, 0);
        v_in[0] = 0;
        v_in[1] = (step * 3) >> 3;
        v_in[2] = 0;
        (void)ray_call(ops, 0x4C6684u, (int32_t)(uintptr_t)mat,
                       (int32_t)(uintptr_t)v_in, (int32_t)(uintptr_t)v_out, 0);
        pos = (uint8_t *)(uintptr_t)m171_rd32(s, 0x0Cu);
        m171_wr32(pos, 0u, (uint32_t)(m177_rds32(pos, 0u) + v_out[0]));
        m171_wr32(pos, 4u, (uint32_t)(m177_rds32(pos, 4u) + v_out[1]));
        m171_wr32(pos, 8u, (uint32_t)(m177_rds32(pos, 8u) + v_out[2]));

        if ((ray_call(ops, 0x4C65D9u, 0, 0, 0, 0) & 0x1F) == 0) {
            m177_wr16(s, 0x14u,
                      (int16_t)((ray_call(ops, 0x4C65D9u, 0, 0, 0, 0) & 0x7F) - 0x40));
            m177_wr16(s, 0x16u,
                      (int16_t)((ray_call(ops, 0x4C65D9u, 0, 0, 0, 0) & 0x7F) - 0x40));
            m177_wr16(s, 0x18u,
                      (int16_t)((ray_call(ops, 0x4C65D9u, 0, 0, 0, 0) & 0x7F) - 0x40));
        }
    }
}

void ow_burn_slot_step(uint8_t *slot, float dt, const ow_proj_ops *ops)
{
    float ttl;
    uint8_t *vis;
    int32_t rad;

    if (slot[0x11] == 0u)
        return;
    ttl = p179_rdf32(slot, 0x14u) - dt;
    p179_wrf32(slot, 0x14u, ttl);
    if ((int32_t)m171_rd32(slot, 0x14u) < 0x3F800000) {
        slot[0x11] = 0u;
        m171_wr32(slot, 0x14u, 0u);
        vis = (uint8_t *)(uintptr_t)m171_rd32(slot, 0x18u);
        if (vis != NULL) {
            vis[0] = 0u;
            m171_wr32(slot, 0x18u, 0u);
        }
        return;
    }

    vis = (uint8_t *)(uintptr_t)m171_rd32(slot, 0x18u);
    if (vis != NULL)
        vis[0x08] = 3u;
    if ((int8_t)slot[0x10] != 0)
        return;
    rad = m177_rds32(slot, 0x0Cu);
    if (rad < 16)
        return;

    {
        int n;
        for (n = 0; n < 2; n++) {
            int32_t p[3];
            int k;
            for (k = 0; k < 3; k++) {
                int32_t r = m177_rds32(slot, 0x0Cu);
                int32_t rnd = ray_call(ops, 0x4C65D9u, 0, 0, 0, 0);
                p[k] = m177_rds32(slot, (size_t)k * 4u) + (rnd % (2 * r)) -
                       m177_rds32(slot, 0x0Cu);
            }
            (void)ray_call(ops, 0x431EC8u, (int32_t)(uintptr_t)p,
                           m177_rds32(slot, 0x0Cu) >> 3, 7, 0);
        }
    }
}

int32_t ow_burn_pool_tick(float dt, const ow_proj_globals *g,
                          const ow_proj_ops *ops)
{
    int32_t best_idx[2];
    int32_t best_dist[2];
    int32_t cam[3];
    const int32_t *vo;
    int32_t i;

    best_idx[0] = -1;
    best_idx[1] = -1;
    best_dist[0] = -1;
    best_dist[1] = -1;

    vo = (const int32_t *)(uintptr_t)(uint32_t)ray_call(ops, 0x4E1D00u, 0, 0, 0, 0);
    cam[0] = -vo[0];
    cam[1] = -vo[1];
    cam[2] = -vo[2];

    for (i = 0; i < 16; i++) {
        uint8_t *slot = g->burns_64a60c + (size_t)i * 0x20u;
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)slot;
        a.stack[0] = p179_f32_bits(dt);
        (void)ops->call_regs(0x433698u, &a);

        if (slot[0x11] != 0u && (int8_t)slot[0x10] == 1) {
            int32_t d = ray_call(ops, 0x4C68B8u, (int32_t)(uintptr_t)slot,
                                 (int32_t)(uintptr_t)cam, 0, 0);
            if (best_dist[0] == -1) {
                best_idx[0] = i;
                best_dist[0] = d;
            } else if (d < best_dist[0]) {
                best_dist[1] = best_dist[0];
                best_idx[1] = best_idx[0];
                best_dist[0] = d;
                best_idx[0] = i;
            } else if (best_dist[1] == -1 || d < best_dist[1]) {
                best_idx[1] = i;
                best_dist[1] = d;
            }
        }
    }

    for (i = 0; i < 2; i++) {
        m171_wr32(g->snd_req_fa265c, 0x04u, (uint32_t)i);
        m171_wr32(g->snd_req_fa265c, 0x00u, 0x59u);
        if (best_idx[i] == -1) {
            (void)ray_call(ops, 0x4AE940u, (int32_t)(*g->sound_obj_a045a4),
                           0, 0, 0);
        } else {
            const uint8_t *slot = g->burns_64a60c + (size_t)best_idx[i] * 0x20u;
            uint8_t *pos_dst = g->snd_req_fa265c + 0xD4u;
            memcpy(pos_dst, slot, 12u);
            m171_wr32(g->snd_req_fa265c, 0x28u, (uint32_t)(uintptr_t)pos_dst);
            (void)ray_call(ops, 0x4AE6B4u, 0, 0, 0, 0);
        }
    }
    return 1;
}

void ow_vec3_normalize_q12(const int32_t *in, int32_t *out)
{
    int32_t d2 = in[1] * in[1] + in[0] * in[0] + in[2] * in[2];
    int32_t len = p179_isqrt(d2);
    int32_t s;
    if (len == 0)
        len = 1;
    s = 0x0FFF0000 / len;
    out[0] = (in[0] * s) >> 16;
    out[1] = (in[1] * s) >> 16;
    out[2] = (in[2] * s) >> 16;
}

int32_t ow_voxel_grid_cell_empty(int32_t x, int32_t y, int32_t z,
                                 const uint8_t *voxel_12d6c44)
{
    const uint32_t *bits = (const uint32_t *)(uintptr_t)m171_rd32(voxel_12d6c44, 0x2Cu);
    int32_t min_x, min_y, min_z, cell_sz, ix, iy, iz, bit;

    if (bits == NULL)
        return 0;
    min_x = m177_rds32(voxel_12d6c44, 0x00u);
    if (x < min_x || x > min_x + m177_rds32(voxel_12d6c44, 0x0Cu))
        return 0;
    min_y = m177_rds32(voxel_12d6c44, 0x04u);
    if (y < min_y || y > min_y + m177_rds32(voxel_12d6c44, 0x10u))
        return 0;
    min_z = m177_rds32(voxel_12d6c44, 0x08u);
    if (z < min_z || z > min_z + m177_rds32(voxel_12d6c44, 0x14u))
        return 0;

    cell_sz = m177_rds32(voxel_12d6c44, 0x18u);
    iz = (z - min_z) / cell_sz;
    iy = (y - min_y) / cell_sz;
    ix = (x - min_x) / cell_sz;
    bit = ix + iy * m177_rds32(voxel_12d6c44, 0x1Cu) +
          iz * m177_rds32(voxel_12d6c44, 0x28u);
    return (bits[bit >> 5] & (1u << (bit & 31))) == 0u ? 1 : 0;
}

void ow_collide_push_vec(int32_t *out, const uint8_t *hits, int16_t idx)
{
    const uint8_t *h = hits + (int32_t)idx * 32;
    int32_t depth = m177_rds32(h, 0x14u);
    out[0] = (-m177_rds32(h, 0x08u) * depth) >> 12;
    out[1] = (-m177_rds32(h, 0x0Cu) * depth) >> 12;
    out[2] = (-m177_rds32(h, 0x10u) * depth) >> 12;
}

int32_t ow_terrain_height_at(uint8_t *q, const int32_t *pos,
                             void *const *world_656b48,
                             const ow_proj_ops *ops)
{
    if (q[0x25] != 0u) {
        m171_wr32(q, 0x0Cu, m171_rd32(q, 0x00u));
        m171_wr32(q, 0x10u, m171_rd32(q, 0x04u));
    } else {
        memcpy(q + 0x0Cu, q, 12u);
    }
    memcpy(q, pos, 12u);
    return ray_call(ops, 0x4EBFECu, (int32_t)(uintptr_t)(*world_656b48),
                    (int32_t)(uintptr_t)q, 0, 0);
}

void ow_part_collide_world(uint8_t *part, uint8_t *hits, int32_t test_terrain,
                           void *extra, void *arg4, const ow_proj_globals *g,
                           const ow_proj_ops *ops)
{
    /* Offsets inside g->col_block_1353698 (base 0x1353698):
     * +0x00 arg4, +0x04 extra, +0x08 part, +0x0C pts[...],
     * +0x9C rem (1353734), +0xA0 flag (1353738), +0xA8 cur (1353740),
     * +0xAC rad (1353744), +0xB0 ray_mode (1353748),
     * +0xB4..B9 i16 norm[3] (135374C..50), +0xBC plane_d (1353754),
     * +0xC0 btype (1353758), +0xC1 bmat (1353759), +0xC4 boid (135375C),
     * +0xC8..D0 sphere center (1353760..68), +0xD4 sphere r_sq (135376C),
     * +0xD8 cmd_cnt (1353770), +0xDC..100 cmds[10] (1353774..98) */
    uint8_t *cb = g->col_block_1353698;
    int32_t nprobes = m177_rds32(part, 0xF8u);
    int32_t culled = 0;
    int32_t i, rad, r_sq;
    const uint8_t *bounds;
    uint8_t btype;

    m171_wr32(cb, 0xB0u, 0u);
    m171_wr32(cb, 0x9Cu, (uint32_t)nprobes);
    m171_wr32(cb, 0xA0u, 0u);
    m171_wr32(hits, 0x00u, 0u);
    m171_wr32(cb, 0xD8u, 0u);

    if (nprobes > 0) {
        const uint8_t *pr = part + 0xFCu;
        uint8_t *h = hits;
        uint8_t shift = *g->voxel_shift_52d2b8;
        for (i = 0; i < m177_rds32(cb, 0x9Cu); i++, pr += 8u, h += 0x20u) {
            int32_t wpos[3];
            m171_wr32(h, 0x04u, 0u);
            m177_wr16(h, 0x1Eu, 0);
            m171_wr32(h, 0x18u, 0u);
            m177_wr16(h, 0x22u, -1);
            m177_wr16(h, 0x20u, 0);
            m177_wr16(h, 0x1Cu, 0);
            (void)ray_call(ops, 0x4C676Cu, (int32_t)(uintptr_t)(part + 0xB4u),
                           (int32_t)(uintptr_t)pr, (int32_t)(uintptr_t)wpos, 0);
            wpos[0] += m177_rds32(part, 0xECu);
            wpos[1] += m177_rds32(part, 0xF0u);
            wpos[2] += m177_rds32(part, 0xF4u);
            if (ray_call(ops, 0x4DFB18u, wpos[0] >> shift, wpos[1] >> shift,
                         wpos[2] >> shift, 0) != 0) {
                culled++;
                m171_wr32(h, 0x04u, 2u);
            }
        }
    }

    for (i = 0; i < 10; i++)
        m171_wr32(cb, 0xDCu + (size_t)i * 4u, 0u);

    m171_wr32(cb, 0x08u, (uint32_t)(uintptr_t)part);
    m171_wr32(cb, 0x04u, (uint32_t)(uintptr_t)extra);
    m171_wr32(cb, 0x00u, (uint32_t)(uintptr_t)arg4);

    bounds = (const uint8_t *)(uintptr_t)m171_rd32(part, 0x160u);
    if (bounds != NULL && bounds[0] == 1u)
        rad = m177_rds32(bounds, 0x10u);
    else
        rad = 1000;
    m171_wr32(cb, 0xACu, (uint32_t)rad);
    r_sq = rad * rad;

    if (culled != m177_rds32(part, 0xF8u)) {
        uint8_t *cn = (uint8_t *)(uintptr_t)(uint32_t)ray_call(ops, 0x4CC834u, 0, 0, 0, 0);
        m171_wr32(cb, 0xA8u, (uint32_t)(uintptr_t)cn);
        if (m171_rd32(cn, 0x160u) != 0u && test_terrain != 0) {
            *g->col_mode_1353054 = 0;
            (void)ray_call(ops, 0x4E82E4u, (int32_t)(uintptr_t)cn,
                           (int32_t)(uintptr_t)(part + 0xECu),
                           (int32_t)(uintptr_t)hits, r_sq);
        }
    }

    nprobes = m177_rds32(part, 0xF8u);
    if (nprobes > 0) {
        uint8_t *h = hits;
        for (i = 0; i < m177_rds32(part, 0xF8u); i++, h += 0x20u) {
            if (m171_rd32(h, 0x04u) == 2u || m171_rd32(cb, 0xA0u) != 0u) {
                m171_wr32(cb, 0x9Cu, m171_rd32(cb, 0x9Cu) + 1u);
                m171_wr32(h, 0x04u, 0u);
            }
        }
    }

    {
        uint8_t *cur = (uint8_t *)(uintptr_t)(uint32_t)ray_call(ops, 0x4CC82Cu, 0, 0, 0, 0);
        m171_wr32(cb, 0xA8u, (uint32_t)(uintptr_t)cur);
        while (m177_rds32(cb, 0x9Cu) > 0) {
            cur = (uint8_t *)(uintptr_t)m171_rd32(cb, 0xA8u);
            if (cur == NULL)
                break;
            *g->col_mode_1353054 = 0;
            if (m171_rd32(cur, 0x0Cu) != 0u && cur != part &&
                m171_rd32(cur, 0x10u) != 0u && m171_rd32(cur, 0x160u) != 0u) {
                int32_t diff[3], loc[3];
                *g->col_mat_1353058 = cur + 0xB4u;
                diff[0] = m177_rds32(part, 0xECu) - m177_rds32(cur, 0xECu);
                diff[1] = m177_rds32(part, 0xF0u) - m177_rds32(cur, 0xF0u);
                diff[2] = m177_rds32(part, 0xF4u) - m177_rds32(cur, 0xF4u);
                *g->col_mode_1353054 = 1;
                (void)ray_call(ops, 0x4C6610u, (int32_t)(uintptr_t)(*g->col_mat_1353058),
                               (int32_t)(uintptr_t)diff, (int32_t)(uintptr_t)loc, r_sq);
                (void)ray_call(ops, 0x4E82E4u, (int32_t)(uintptr_t)m171_rd32(cb, 0xA8u),
                               (int32_t)(uintptr_t)loc, (int32_t)(uintptr_t)hits, r_sq);
            }
            cur = (uint8_t *)(uintptr_t)m171_rd32(cb, 0xA8u);
            m171_wr32(cb, 0xA8u, m171_rd32(cur, 0x164u));
        }
    }

    btype = cb[0xC0u];
    if (btype == 1u) {
        if (m177_rds32(part, 0xF8u) > 0) {
            const uint8_t *pr = part + 0xFCu;
            uint8_t *h = hits;
            for (i = 0; i < m177_rds32(part, 0xF8u); i++, pr += 8u, h += 0x20u) {
                int32_t wpos[3], nx, ny, nz, depth;
                if (m171_rd32(h, 0x04u) != 0u)
                    continue;
                (void)ray_call(ops, 0x4C676Cu, (int32_t)(uintptr_t)(part + 0xB4u),
                               (int32_t)(uintptr_t)pr, (int32_t)(uintptr_t)wpos, 0);
                wpos[0] += m177_rds32(part, 0xECu);
                wpos[1] += m177_rds32(part, 0xF0u);
                wpos[2] += m177_rds32(part, 0xF4u);
                nx = (int32_t)m177_rds16(cb, 0xB4u);
                ny = (int32_t)m177_rds16(cb, 0xB6u);
                nz = (int32_t)m177_rds16(cb, 0xB8u);
                depth = (wpos[0] * nx + wpos[1] * ny + wpos[2] * nz) / 4096 +
                        m177_rds32(cb, 0xBCu);
                if (depth > 0) {
                    m171_wr32(h, 0x18u, 0u);
                    m177_wr16(h, 0x20u, 0);
                    m171_wr32(h, 0x04u, 1u);
                    m171_wr32(h, 0x08u, (uint32_t)nx);
                    m177_wr16(h, 0x22u, m177_rds16(cb, 0xC4u));
                    m171_wr32(h, 0x0Cu, (uint32_t)ny);
                    m171_wr32(h, 0x14u, (uint32_t)depth);
                    m177_wr16(h, 0x1Cu, (int16_t)(uint16_t)cb[0xC1u]);
                    m171_wr32(h, 0x10u, (uint32_t)nz);
                }
            }
        }
    } else if (btype == 2u) {
        if (m177_rds32(part, 0xF8u) > 0) {
            const uint8_t *pr = part + 0xFCu;
            uint8_t *h = hits;
            for (i = 0; i < m177_rds32(part, 0xF8u); i++, pr += 8u, h += 0x20u) {
                int32_t wpos[3], diff[3], d2;
                if (m171_rd32(h, 0x04u) != 0u)
                    continue;
                (void)ray_call(ops, 0x4C676Cu, (int32_t)(uintptr_t)(part + 0xB4u),
                               (int32_t)(uintptr_t)pr, (int32_t)(uintptr_t)wpos, 0);
                wpos[0] += m177_rds32(part, 0xECu);
                wpos[1] += m177_rds32(part, 0xF0u);
                wpos[2] += m177_rds32(part, 0xF4u);
                diff[0] = wpos[0] - m177_rds32(cb, 0xC8u);
                diff[1] = wpos[1] - m177_rds32(cb, 0xCCu);
                diff[2] = wpos[2] - m177_rds32(cb, 0xD0u);
                d2 = diff[0] * diff[0] + diff[1] * diff[1] + diff[2] * diff[2];
                if (d2 > m177_rds32(cb, 0xD4u)) {
                    int32_t norm[3];
                    m171_wr32(h, 0x04u, 1u);
                    m177_wr16(h, 0x22u, m177_rds16(cb, 0xC4u));
                    m171_wr32(h, 0x18u, 0u);
                    m177_wr16(h, 0x1Cu, (int16_t)(uint16_t)cb[0xC1u]);
                    m177_wr16(h, 0x20u, 0);
                    (void)ray_call(ops, 0x4C5140u, (int32_t)(uintptr_t)diff,
                                   (int32_t)(uintptr_t)norm, 0, 0);
                    m171_wr32(h, 0x08u, (uint32_t)norm[0]);
                    m171_wr32(h, 0x0Cu, (uint32_t)norm[1]);
                    m171_wr32(h, 0x10u, (uint32_t)norm[2]);
                    m171_wr32(h, 0x14u,
                              (uint32_t)(p179_isqrt(d2 - m177_rds32(cb, 0xD4u)) >> 1));
                }
            }
        }
    }

    for (i = 0; i < m177_rds32(cb, 0xD8u); i++) {
        const uint8_t *cmd = (const uint8_t *)(uintptr_t)m171_rd32(cb, 0xDCu + (size_t)i * 4u);
        if (cmd[0] == 8u || cmd[0] == 7u) {
            (void)ray_call(ops, 0x4DF204u, (int32_t)m171_rd32(cmd, 0x0Cu),
                           (int32_t)(uint32_t)cmd[0x0Bu], 0, 0);
        }
    }
}

void ow_world_cell_ray(uint8_t *part, uint8_t *out, int32_t rad,
                       const ow_proj_globals *g, const ow_proj_ops *ops)
{
    uint8_t *cb = g->col_block_1353698;
    uint8_t stk_hits[0x184];
    int32_t r_sq = rad * rad;
    int32_t nprobes = m177_rds32(part, 0xF8u);
    int32_t i;
    uint8_t *cn;

    m171_wr32(cb, 0xACu, (uint32_t)rad);
    m171_wr32(out, 0x00u, 0u);
    m171_wr32(cb, 0xB0u, 1u);
    m171_wr32(cb, 0x9Cu, (uint32_t)nprobes);
    m171_wr32(cb, 0xA0u, 0u);
    m171_wr32(stk_hits, 0x00u, 0u);

    for (i = 0; i < nprobes; i++) {
        uint8_t *h = stk_hits + (size_t)i * 0x20u;
        m171_wr32(h, 0x04u, 0u);
        m171_wr32(h, 0x18u, 0u);
        m177_wr16(h, 0x1Eu, 0);
        m177_wr16(h, 0x22u, -1);
        m177_wr16(h, 0x20u, 0);
        m177_wr16(h, 0x1Cu, 0);
    }

    m171_wr32(cb, 0x08u, (uint32_t)(uintptr_t)part);
    cn = (uint8_t *)(uintptr_t)(uint32_t)ray_call(ops, 0x4CC834u, 0, 0, 0, 0);
    m171_wr32(cb, 0xA8u, (uint32_t)(uintptr_t)cn);
    if (m171_rd32(cn, 0x160u) != 0u) {
        *g->col_mode_1353054 = 0;
        (void)ray_call(ops, 0x4E82E4u, (int32_t)(uintptr_t)cn,
                       (int32_t)(uintptr_t)(part + 0xECu),
                       (int32_t)(uintptr_t)stk_hits, r_sq);
    }

    for (i = 0; i < m177_rds32(part, 0xF8u); i++) {
        const uint8_t *h = stk_hits + (size_t)i * 0x20u;
        if (m171_rd32(h, 0x04u) != 0u) {
            size_t pt_off = 0x0Cu + (size_t)i * 12u;
            m171_wr32(out, 0x00u, 1u);
            m177_wr16(out, 0x0Au, m177_rds16(h, 0x22u));
            m177_wr16(out, 0x0Cu, m177_rds16(h, 0x20u));
            m171_wr32(out, 0x24u, m171_rd32(cb, pt_off));
            m171_wr32(out, 0x28u, m171_rd32(cb, pt_off + 4u));
            m171_wr32(out, 0x2Cu, m171_rd32(cb, pt_off + 8u));
            break;
        }
    }
}

void ow_world_ray_segment(const int32_t *p0, const int32_t *p1, int32_t steps,
                          uint8_t *out, uint8_t *col_block_1353698,
                          const ow_proj_ops *ops)
{
    /* part at 0x135379C = col_block + 0x104:
     * +0xEC (0x1353888 = +0x1F0) midpoint[3],
     * +0xF8 (0x1353894 = +0x1FC) probe_cnt,
     * +0xFC (0x1353898 = +0x200) probes[9] stride 8 */
    uint8_t *part = col_block_1353698 + 0x104u;
    uint8_t *mid = col_block_1353698 + 0x1F0u;
    uint8_t *probes = col_block_1353698 + 0x200u;
    int32_t dist, dx, dy, dz, k;
    int16_t p0x, p0y, p0z;

    if (steps > 8)
        steps = 8;
    if (steps <= 0)
        return;

    m171_wr32(mid, 0u, (uint32_t)((p0[0] + p1[0]) >> 1));
    m171_wr32(mid, 4u, (uint32_t)((p0[1] + p1[1]) >> 1));
    m171_wr32(mid, 8u, (uint32_t)((p0[2] + p1[2]) >> 1));

    dist = ray_call(ops, 0x4C68B8u, (int32_t)(uintptr_t)p0,
                    (int32_t)(uintptr_t)mid, 0, 0);
    dx = (p1[0] - p0[0]) / steps;
    dy = (p1[1] - p0[1]) / steps;
    dz = (p1[2] - p0[2]) / steps;

    p0x = (int16_t)(p0[0] - m177_rds32(mid, 0u));
    p0y = (int16_t)(p0[1] - m177_rds32(mid, 4u));
    p0z = (int16_t)(p0[2] - m177_rds32(mid, 8u));
    m177_wr16(probes, 0u, p0x);
    m177_wr16(probes, 2u, p0y);
    m177_wr16(probes, 4u, p0z);
    m171_wr32(col_block_1353698, 0x1FCu, 1u);

    for (k = 1; k <= steps; k++) {
        size_t off = (size_t)k * 8u;
        m177_wr16(probes, off + 0u, (int16_t)(p0x + dx * k));
        m177_wr16(probes, off + 2u, (int16_t)(p0y + dy * k));
        m177_wr16(probes, off + 4u, (int16_t)(p0z + dz * k));
        m171_wr32(col_block_1353698, 0x1FCu, m171_rd32(col_block_1353698, 0x1FCu) + 1u);
    }

    (void)ray_call(ops, 0x4EB8ECu, (int32_t)(uintptr_t)part,
                   (int32_t)(uintptr_t)out, dist, 0);
}

int32_t ow_proj_world_ray_hit(uint8_t *proj, int32_t *oid, int32_t *sid,
                              uint8_t *ray_hit_f85424, const ow_proj_ops *ops)
{
    int32_t dx = m177_rds32(proj, 0u) - m177_rds32(proj, 0x0Cu);
    int32_t dy = m177_rds32(proj, 4u) - m177_rds32(proj, 0x10u);
    int32_t dz = m177_rds32(proj, 8u) - m177_rds32(proj, 0x14u);
    int32_t steps = (p179_abs32(dx) + p179_abs32(dy) + p179_abs32(dz)) >> 8;
    int32_t hit;

    if (steps > 8)
        steps = 8;
    if (steps < 1)
        steps = 1;

    m171_wr32(ray_hit_f85424, 0x00u, 0u);
    (void)ray_call(ops, 0x4EBA08u, (int32_t)(uintptr_t)proj,
                   (int32_t)(uintptr_t)(proj + 0x0Cu), steps,
                   (int32_t)(uintptr_t)ray_hit_f85424);
    hit = m177_rds32(ray_hit_f85424, 0x00u);
    if (hit == 1) {
        int32_t ov = (int32_t)m177_rds16(ray_hit_f85424, 0x0Au);
        int32_t sv = (int32_t)m177_rds16(ray_hit_f85424, 0x0Cu);
        *oid = ov;
        *sid = sv;
        if (ov > 2000 && ov < 3000)
            hit = 0;
        if (ov == 100 || ov == 200 || ov == 300 || ov == 400)
            hit = 0;
    }
    return hit;
}

void *ow_ground_height_query(const int32_t *pos, const ow_proj_globals *g,
                             const ow_proj_ops *ops)
{
    /* Offsets from g->ground_657258 (base 0x657258):
     * +0x00 push_vec[3], +0x0C out (0x657264): +0x0C b0, +0x0D is_terr,
     * +0x10 z (0x657268), +0x14..18 norm_i16[3], +0x1C ray_f5 (0x657274),
     * +0x20 q (0x657278), +0x44 q_found (0x65729C), +0x46..4A q_norm[3],
     * +0x50 part (0x6572A8), +0x104 extra (0x65735C), +0x13C part_pos (0x657394) */
    uint8_t *gb = g->ground_657258;
    uint8_t stk_hits[0x184];
    int32_t tz;
    ow_cb_args a;

    gb[0x0Cu] = 0u;
    tz = ray_call(ops, 0x4EBFB4u, (int32_t)(uintptr_t)(gb + 0x20u),
                  (int32_t)(uintptr_t)pos, 0, 0);
    m171_wr32(gb, 0x10u, (uint32_t)tz);
    if (gb[0x44u] != 0u) {
        m177_wr16(gb, 0x14u, m177_rds16(gb, 0x46u));
        m177_wr16(gb, 0x16u, m177_rds16(gb, 0x48u));
        m177_wr16(gb, 0x18u, m177_rds16(gb, 0x4Au));
    }

    gb[0x0Du] = 0u;
    memcpy(gb + 0x13Cu, pos, 12u);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)(gb + 0x50u);
    a.edx = (int32_t)(uintptr_t)stk_hits;
    a.ebx = 1;
    a.ecx = (int32_t)(uintptr_t)(gb + 0x104u);
    a.stack[0] = (int32_t)(uintptr_t)pos;
    (void)ops->call_regs(0x4EAFF0u, &a);

    if (m171_rd32(stk_hits, 0x04u) != 0u &&
        (uint32_t)ray_call(ops, 0x4CC834u, 0, 0, 0, 0) == m171_rd32(stk_hits, 0x18u) &&
        m177_rds32(stk_hits, 0x10u) < -0x400) {
        int32_t mz;
        (void)ray_call(ops, 0x431734u, (int32_t)(uintptr_t)gb,
                       (int32_t)(uintptr_t)stk_hits, 0, 0);
        mz = pos[2] - 0x140 + m177_rds32(gb, 0x08u);
        if (gb[0x44u] != 0u) {
            if (mz > m177_rds32(gb, 0x10u)) {
                m171_wr32(gb, 0x10u, (uint32_t)mz);
                m177_wr16(gb, 0x14u, (int16_t)m177_rds32(stk_hits, 0x08u));
                m177_wr16(gb, 0x16u, (int16_t)m177_rds32(stk_hits, 0x0Cu));
                gb[0x0Du] = 0u;
                m177_wr16(gb, 0x18u, (int16_t)m177_rds32(stk_hits, 0x10u));
            } else {
                gb[0x0Du] = 1u;
            }
        } else {
            m171_wr32(gb, 0x10u, (uint32_t)mz);
            m177_wr16(gb, 0x14u, (int16_t)m177_rds32(stk_hits, 0x08u));
            m177_wr16(gb, 0x16u, (int16_t)m177_rds32(stk_hits, 0x0Cu));
            gb[0x0Du] = 0u;
            m177_wr16(gb, 0x18u, (int16_t)m177_rds32(stk_hits, 0x10u));
        }
    } else if (gb[0x44u] != 0u) {
        m177_wr16(gb, 0x14u, m177_rds16(gb, 0x46u));
        m177_wr16(gb, 0x16u, m177_rds16(gb, 0x48u));
        gb[0x0Du] = 1u;
        m177_wr16(gb, 0x18u, m177_rds16(gb, 0x4Au));
    } else {
        m177_wr16(gb, 0x14u, 0);
        m177_wr16(gb, 0x16u, 0);
        m177_wr16(gb, 0x18u, -4095);
        m171_wr32(gb, 0x10u, 0xFFFB1E00u);
    }
    return gb + 0x0Cu;
}

void *ow_ballistic_ground_test(const int32_t *pos, int32_t up_tiles,
                               int32_t down_tiles, const ow_proj_globals *g,
                               const ow_proj_ops *ops)
{
    uint8_t *gb = g->ground_657258;
    int32_t p_hi[3], p_lo[3];
    int32_t tz;
    const uint8_t *ray;
    ow_cb_args a;

    p_hi[0] = pos[0];
    p_hi[1] = pos[1];
    p_hi[2] = pos[2] + (int32_t)((uint32_t)up_tiles << 5);
    p_lo[0] = pos[0];
    p_lo[1] = pos[1];
    p_lo[2] = pos[2] - (int32_t)((uint32_t)down_tiles << 5);

    gb[0x0Cu] = 0u;
    tz = ray_call(ops, 0x4EBFB4u, (int32_t)(uintptr_t)(gb + 0x20u),
                  (int32_t)(uintptr_t)pos, 0, 0);
    m171_wr32(gb, 0x10u, (uint32_t)tz);
    if (gb[0x44u] != 0u) {
        m177_wr16(gb, 0x14u, m177_rds16(gb, 0x46u));
        m177_wr16(gb, 0x16u, m177_rds16(gb, 0x48u));
        m177_wr16(gb, 0x18u, m177_rds16(gb, 0x4Au));
    }

    gb[0x0Du] = 0u;
    memset(&a, 0, sizeof a);
    a.eax = 0x4D2;
    a.edx = 0;
    a.ebx = (int32_t)(uintptr_t)p_hi;
    a.ecx = (int32_t)(uintptr_t)p_lo;
    a.stack[0] = 0;
    a.stack[1] = 0;
    ray = (const uint8_t *)(uintptr_t)(uint32_t)ops->call_regs(0x4C8F38u, &a);

    m171_wr32(gb, 0x1Cu, ((ray[0] & 5u) == 5u) ? 1u : 0u);
    if (m171_rd32(ray, 0x00u) != 0u) {
        m171_wr32(gb, 0x10u, m171_rd32(ray, 0x2Cu));
        gb[0x0Du] = 0u;
        m177_wr16(gb, 0x14u, m177_rds16(ray, 0x14u));
        m177_wr16(gb, 0x16u, m177_rds16(ray, 0x18u));
        m177_wr16(gb, 0x18u, m177_rds16(ray, 0x1Cu));
    } else if (gb[0x44u] != 0u) {
        m177_wr16(gb, 0x14u, m177_rds16(gb, 0x46u));
        m177_wr16(gb, 0x16u, m177_rds16(gb, 0x48u));
        gb[0x0Du] = 1u;
        m177_wr16(gb, 0x18u, m177_rds16(gb, 0x4Au));
    } else {
        m177_wr16(gb, 0x14u, 0);
        m177_wr16(gb, 0x16u, 0);
        m177_wr16(gb, 0x18u, -4095);
        m171_wr32(gb, 0x10u, 0xFFFB1E00u);
    }
    return gb + 0x0Cu;
}

int32_t ow_actor_segment_hit(uint8_t *const *actors, int32_t cnt,
                             const int32_t *p0, const int32_t *p1,
                             int32_t seg_len, int32_t rad,
                             const ow_proj_ops *ops)
{
    int32_t i;

    if (seg_len < 1)
        seg_len = 1;

    for (i = 0; i < cnt; i++) {
        const uint8_t *actor = actors[i];
        const uint8_t *vis = (const uint8_t *)(uintptr_t)m171_rd32(actor, 0x04u);
        const uint8_t *bounds;
        int32_t r, outer_r, inner_sq, outer_sq;
        int32_t d0[3], d1[3], max_d0, d1_sq, d0_sq;

        if (vis == NULL)
            continue;
        if (m171_rd32(actor, 0x00u) == 2u) {
            if (m171_rd32(vis, 0x0Cu) == 0u || m171_rd32(vis, 0x10u) == 0u)
                continue;
        }
        bounds = (const uint8_t *)(uintptr_t)m171_rd32(vis, 0x160u);
        if (bounds == NULL)
            continue;
        if (ray_call(ops, 0x4C68B8u, (int32_t)(uintptr_t)p1,
                     (int32_t)(uintptr_t)(vis + 0xECu), 0, 0) <= rad) {
            return i;
        }
        if ((uint16_t)m177_rds16(bounds, 0x02u) == 0u)
            continue;

        r = p179_abs32(bounds[0] == 0u ? m177_rds32(bounds, 0x28u)
                                       : m177_rds32(bounds, 0x10u));
        inner_sq = (r >> 1) + rad;
        inner_sq *= inner_sq;
        outer_r = r + rad;
        outer_sq = outer_r * outer_r;

        d0[0] = m177_rds32(vis, 0xECu) - p0[0];
        d0[1] = m177_rds32(vis, 0xF0u) - p0[1];
        d0[2] = m177_rds32(vis, 0xF4u) - p0[2];
        d1[0] = m177_rds32(vis, 0xECu) - p1[0];
        d1[1] = m177_rds32(vis, 0xF0u) - p1[1];
        d1[2] = m177_rds32(vis, 0xF4u) - p1[2];

        max_d0 = p179_abs32(d0[0]);
        if (p179_abs32(d0[1]) > max_d0)
            max_d0 = p179_abs32(d0[1]);
        if (p179_abs32(d0[2]) > max_d0)
            max_d0 = p179_abs32(d0[2]);
        if (max_d0 - seg_len > outer_r)
            continue;

        d1_sq = d1[0] * d1[0] + d1[1] * d1[1] + d1[2] * d1[2];
        if ((int32_t)((uint32_t)d1_sq - (uint32_t)outer_sq) < 0) {
            ow_cb_args a;
            const uint8_t *ray;
            if ((int32_t)((uint32_t)d1_sq - (uint32_t)inner_sq) < 0)
                return i;
            memset(&a, 0, sizeof a);
            a.eax = -1;
            a.edx = -1;
            a.ebx = (int32_t)(uintptr_t)p0;
            a.ecx = (int32_t)(uintptr_t)p1;
            a.stack[0] = 0;
            a.stack[1] = 1;
            a.stack[2] = (int32_t)(uintptr_t)vis;
            ray = (const uint8_t *)(uintptr_t)(uint32_t)ops->call_regs(0x4C8FD0u, &a);
            if (m171_rd32(ray, 0x00u) == 1u)
                return i;
            continue;
        }

        d0_sq = d0[0] * d0[0] + d0[1] * d0[1] + d0[2] * d0[2];
        if ((int32_t)((uint32_t)d0_sq - (uint32_t)outer_sq) < 0) {
            ow_cb_args a;
            const uint8_t *ray;
            if ((int32_t)((uint32_t)d0_sq - (uint32_t)inner_sq) < 0)
                return i;
            memset(&a, 0, sizeof a);
            a.eax = -1;
            a.edx = -1;
            a.ebx = (int32_t)(uintptr_t)p0;
            a.ecx = (int32_t)(uintptr_t)p1;
            a.stack[0] = 0;
            a.stack[1] = 1;
            a.stack[2] = (int32_t)(uintptr_t)vis;
            ray = (const uint8_t *)(uintptr_t)(uint32_t)ops->call_regs(0x4C8FD0u, &a);
            if (m171_rd32(ray, 0x00u) == 1u)
                return i;
            continue;
        }

        {
            int32_t vx = d1[0] - d0[0];
            int32_t vy = d1[1] - d0[1];
            int32_t vz = d1[2] - d0[2];
            int32_t t = (d0[0] * vx + d0[1] * vy + d0[2] * vz) / seg_len;
            int32_t perp_sq;
            ow_cb_args a;
            const uint8_t *ray;

            if (t < 0)
                continue;
            perp_sq = d0_sq - t * t;
            if (perp_sq <= inner_sq)
                return i;
            if (perp_sq > outer_sq)
                continue;
            memset(&a, 0, sizeof a);
            a.eax = 0;
            a.edx = 0;
            a.ebx = (int32_t)(uintptr_t)p0;
            a.ecx = (int32_t)(uintptr_t)p1;
            a.stack[0] = 0;
            a.stack[1] = 1;
            a.stack[2] = (int32_t)(uintptr_t)vis;
            ray = (const uint8_t *)(uintptr_t)(uint32_t)ops->call_regs(0x4C8FD0u, &a);
            if (m171_rd32(ray, 0x00u) == 1u)
                return i;
        }
    }
    return -1;
}

int32_t ow_proj_collide_step(uint8_t *proj, const ow_proj_globals *g,
                             const ow_proj_ops *ops)
{
    static const float k02 = 0.2f; /* 0x3E4CCCCD */
    uint8_t *const *actors = (uint8_t *const *)(uintptr_t)(uint32_t)ray_call(
        ops, 0x436754u, 0, 0, 0, 0);
    int32_t actor_cnt = ray_call(ops, 0x436738u, 0, 0, 0, 0);
    uint32_t type = m171_rd32(proj, 0x2Cu);
    int32_t hit_idx = 0;
    int32_t base_idx = 0;
    uint8_t done = 0u;

    if (type == 6u || type == 9u) {
        hit_idx = -1;
        base_idx = -1;
        done = 1u;
    }

    while (!done) {
        int32_t adx = p179_abs32(m177_rds32(proj, 0u) - m177_rds32(proj, 0x0Cu));
        int32_t ady = p179_abs32(m177_rds32(proj, 4u) - m177_rds32(proj, 0x10u));
        int32_t adz = p179_abs32(m177_rds32(proj, 8u) - m177_rds32(proj, 0x14u));
        int32_t md = adx;
        ow_cb_args a;
        int32_t rel;

        if (ady > md)
            md = ady;
        if (adz > md)
            md = adz;

        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)(actors + hit_idx);
        a.edx = actor_cnt - hit_idx;
        a.ebx = (int32_t)(uintptr_t)(proj + 0x0Cu);
        a.ecx = (int32_t)(uintptr_t)proj;
        a.stack[0] = (md * 3) >> 1;
        a.stack[1] = (int32_t)m177_rds16(proj, 0x3Au);
        rel = ops->call_regs(0x477AA0u, &a);
        hit_idx = rel;
        if (rel < 0) {
            done = 1u;
            break;
        }

        {
            int32_t idx = rel + base_idx;
            uint8_t *t = actors[idx];
            const uint8_t *vis = (const uint8_t *)(uintptr_t)m171_rd32(t, 0x04u);
            const uint8_t *bounds = (const uint8_t *)(uintptr_t)m171_rd32(vis, 0x160u);
            int32_t owner_idx = (int32_t)m177_rds16(proj, 0x34u);
            int32_t owner_grp = (int32_t)m177_rds16(proj, 0x32u);
            uint32_t ptype = m171_rd32(proj, 0x2Cu);
            uint8_t ignore = 0u;

            if (owner_idx == idx)
                ignore = 1u;
            if (owner_grp >= 1000 &&
                owner_grp == (int32_t)(uint16_t)m177_rds16(bounds, 0x02u))
                ignore = 1u;
            if (owner_grp < 1000 &&
                (uint8_t)ray_call(ops, 0x455578u, 0, 0, 0, 0) == 0u) {
                uint8_t *owner = actors[owner_idx];
                if (m171_rd32(owner, 0x18u) == m171_rd32(t, 0x18u) &&
                    m171_rd32(t, 0x00u) != 2u) {
                    ignore = 1u;
                }
            }
            if ((ptype == 7u || ptype == 8u) && owner_grp < 1000) {
                uint8_t mp = (uint8_t)ray_call(ops, 0x455578u, 0, 0, 0, 0);
                uint8_t *owner = actors[owner_idx];
                if (mp == 0u) {
                    if (m171_rd32(owner, 0x18u) == m171_rd32(t, 0x18u))
                        ignore = 1u;
                } else if (m171_rd32(t, 0x18u) == m171_rd32(owner, 0x18u)) {
                    int32_t mode = ray_call(ops, 0x4556F8u, 0, 0, 0, 0);
                    if (mode == 3 ||
                        ray_call(ops, 0x4556F8u, 0, 0, 0, 0) == 4) {
                        ignore = 1u;
                    }
                }
            }
            if (m171_rd32(proj, 0x2Cu) == 0x13u &&
                (double)m177_rds16(proj, 0x30u) < 1800.0) {
                ignore = 0u;
            }

            if (ignore != 0u) {
                hit_idx = idx + 1;
                base_idx = idx + 1;
            } else {
                hit_idx = idx;
                done = 1u;
                if (m171_rd32(proj, 0x2Cu) == 0x17u &&
                    m171_rd32(actors[idx], 0x00u) == 0u) {
                    p179_play_pos_snd(proj, 0x25u, 0, g, ops);
                }
            }
        }
    }

    type = m171_rd32(proj, 0x2Cu);
    if ((type == 7u || type == 8u) && m177_rds16(proj, 0x30u) >= 0xD98)
        hit_idx = -1;

    if (hit_idx >= 0) {
        if (m171_rd32(proj, 0x2Cu) == 0x0Au) {
            uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x28u);
            float vx = p179_rdf32(m, 0x04u);
            float vy = p179_rdf32(m, 0x08u);
            int32_t vz_i = (int32_t)p179_rdf32(m, 0x0Cu);
            p179_wrf32(m, 0x04u, (float)(((-vx) * 4.0f) * k02));
            p179_wrf32(m, 0x08u, (float)(((-vy) * 4.0f) * k02));
            p179_wrf32(m, 0x0Cu, (float)((p179_abs32(vz_i) * 4) / 5));
            memcpy(proj, proj + 0x0Cu, 12u);
            return 0;
        }
        {
            uint8_t *t = actors[hit_idx];
            /* inline 4B 0x48257C: actor + 0x24 */
            m171_wr32(proj, 0u, (uint32_t)((m177_rds32(proj, 0u) + m177_rds32(t, 0x24u)) / 2));
            m171_wr32(proj, 4u, (uint32_t)((m177_rds32(proj, 4u) + m177_rds32(t, 0x28u)) / 2));
            m171_wr32(proj, 8u, (uint32_t)((m177_rds32(proj, 8u) + m177_rds32(t, 0x2Cu)) / 2));

            if (t != NULL) {
                const uint8_t *dmg_desc = (const uint8_t *)(uintptr_t)m171_rd32(proj, 0x1Cu);
                if (m177_rds16(dmg_desc, 0u) <= 0) {
                    int16_t dir[3];
                    dir[0] = (int16_t)(m177_rds16(proj, 0u) - m177_rds16(proj, 0x0Cu));
                    dir[1] = (int16_t)(m177_rds16(proj, 4u) - m177_rds16(proj, 0x10u));
                    dir[2] = (int16_t)(m177_rds16(proj, 8u) - m177_rds16(proj, 0x14u));
                    if (m171_rd32(t, 0x00u) == 0u &&
                        (uint8_t)ray_call(ops, 0x455578u, 0, 0, 0, 0) != 0u) {
                        ow_cb_args a;
                        memset(&a, 0, sizeof a);
                        a.eax = (int32_t)(int16_t)m177_rds32(t, 0x0Cu);
                        a.edx = 0;
                        a.ebx = (int32_t)m177_rds16(proj, 0x38u);
                        a.ecx = (int32_t)m177_rds16(dmg_desc, 0x02u);
                        a.stack[0] = (int32_t)(uintptr_t)dir;
                        a.stack[1] = (int32_t)m177_rds16(proj, 0x32u);
                        a.stack[2] = (int32_t)m177_rds16(proj, 0x34u);
                        (void)ops->call_regs(0x472728u, &a);
                        return 1;
                    }
                    ops->vcall0C(t, (int32_t)m177_rds16(proj, 0x34u),
                                 (int32_t)m177_rds16(proj, 0x2Cu));
                    ops->vcall08(t, 0, (int32_t)m177_rds16(proj, 0x38u),
                                 (int32_t)m177_rds16(dmg_desc, 0x02u), dir);
                    if (proj[0x42] == 3u) {
                        uint8_t *trail = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x24u);
                        if ((int8_t)trail[0xD9u] == 0) {
                            m171_wr32(g->snd_req_fa265c, 0x00u, 0x4Bu);
                            (void)ray_call(ops, 0x4AE6B4u, 0, 0, 0, 0);
                            if (m171_rd32(t, 0x00u) == 0u) {
                                uint32_t sid = 0x32u + ((int8_t)t[0x46u] == 0 ? 1u : 0u);
                                m171_wr32(g->snd_req_fa265c, 0x00u, sid);
                                (void)ray_call(ops, 0x4AE6B4u, 0, 0, 0, 0);
                            }
                        }
                        trail = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x24u);
                        trail[0xD9u] = 1u;
                        m177_wr16(trail, 0xDAu, (int16_t)hit_idx);
                    }
                } else {
                    ops->vcall0C(t, (int32_t)m177_rds16(proj, 0x34u),
                                 (int32_t)m177_rds16(proj, 0x2Cu));
                }
            }
            return 1;
        }
    }

    /* Ground pass */
    {
        uint8_t *gr = (uint8_t *)(uintptr_t)(uint32_t)ray_call(
            ops, 0x438070u, (int32_t)(uintptr_t)proj, 0, 0, 0);
        int32_t gz;
        if (m171_rd32(proj, 0x2Cu) == 0x13u)
            m171_wr32(gr, 0x04u, (uint32_t)(m177_rds32(gr, 0x04u) + 0x18));
        gz = m177_rds32(gr, 0x04u);
        if (gz >= m177_rds32(proj, 0x08u)) {
            uint32_t ptype = m171_rd32(proj, 0x2Cu);
            if (ptype == 6u || ptype == 7u || ptype == 8u || ptype == 9u) {
                uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x28u);
                if (m[3] == 0u) {
                    m171_wr32(g->snd_req_fa265c, 0x0Cu, 0x50u);
                    p179_play_pos_snd(proj, 0x3Eu, 0, g, ops);
                }
                (void)ray_call(ops, 0x451724u, (int32_t)m171_rd32(proj, 0x28u), 0, 0, 0);
                m171_wr32(proj, 0x08u, (uint32_t)m177_rds32(gr, 0x04u));
                return 0;
            }
            if (ptype == 2u || ptype == 0x0Au || ptype == 0x0Bu ||
                ptype == 0x13u || ptype == 0x1Fu) {
                uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x28u);
                float vx = p179_rdf32(m, 0x04u);
                float vy = p179_rdf32(m, 0x08u);
                float vz = p179_rdf32(m, 0x0Cu);
                float nvx = (float)((vx * 4.0f) * k02);
                float nvy = (float)((vy * 4.0f) * k02);
                float nvz = (float)((-(vz * 3.0f)) * 0.25f);
                int32_t nz, sum;
                double avx, avy, avz;

                p179_wrf32(m, 0x04u, nvx);
                p179_wrf32(m, 0x08u, nvy);
                p179_wrf32(m, 0x0Cu, nvz);
                nz = gz + ((gz - m177_rds32(proj, 0x08u)) * 5) / 6;
                m171_wr32(proj, 0x08u, (uint32_t)nz);

                avx = nvx < 0.0f ? -(double)nvx : (double)nvx;
                avy = nvy < 0.0f ? -(double)nvy : (double)nvy;
                avz = nvz < 0.0f ? -(double)nvz : (double)nvz;
                sum = (int32_t)(avx + avy + avz);
                if (sum > 0x28A) {
                    int32_t vol = sum / 12;
                    if (vol < 0x32)
                        vol = 0x32;
                    if (vol > 0x63)
                        vol = 0x63;
                    m171_wr32(g->snd_req_fa265c, 0x0Cu, (uint32_t)vol);
                    p179_play_pos_snd(proj, 0x62u, 0, g, ops);
                }
                if (m171_rd32(proj, 0x2Cu) == 0x13u &&
                    (int32_t)m171_rd32(m, 0x0Cu) < 0x40000000) {
                    uint8_t *vis = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x20u);
                    m171_wr32(vis, 0x08u, 0u);
                    m171_wr32(vis, 0x0Cu, 0u);
                    m171_wr32(vis, 0x10u, 0u);
                    return 0;
                }
                return (int32_t)m171_rd32(m, 0x0Cu) >= 0x3F800000 ? 0 : 1;
            }
            if (ptype == 0u || ptype == 1u) {
                if ((ray_call(ops, 0x4C65D9u, 0, 0, 0, 0) & 0xF) <= 1)
                    p179_play_pos_snd(proj, 0x50u, 0, g, ops);
            }
            return 1;
        }
    }

    /* World ray pass */
    {
        int32_t oid = 0, sid = 0;
        if (proj[0x43] == 3u) {
            uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x28u);
            if (m[3] != 0u)
                return 0;
            if (ray_call(ops, 0x4A8C4Cu, (int32_t)(uintptr_t)proj,
                         (int32_t)(uintptr_t)&oid, (int32_t)(uintptr_t)&sid, 0) == 0)
                return 0;
            {
                const uint8_t *bg = (const uint8_t *)(uintptr_t)(uint32_t)ray_call(
                    ops, 0x437F04u, (int32_t)(uintptr_t)(proj + 0x0Cu), 0, 20, 0);
                int32_t bz = m177_rds32(bg, 0x04u);
                if (bz >= m177_rds32(proj, 0x08u))
                    m171_wr32(proj, 0x08u, (uint32_t)bz);
                else
                    memcpy(proj, proj + 0x0Cu, 12u);
                m = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x28u);
                m[3] = 1u;
                return 0;
            }
        }

        if (ray_call(ops, 0x4A8C4Cu, (int32_t)(uintptr_t)proj,
                     (int32_t)(uintptr_t)&oid, (int32_t)(uintptr_t)&sid, 0) == 0)
            return 0;

        type = m171_rd32(proj, 0x2Cu);
        if (type == 0x13u) {
            uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x28u);
            if (oid == 0xC1E) {
                if ((uint8_t)ray_call(ops, 0x455578u, 0, 0, 0, 0) == 0u ||
                    (int32_t)m177_rds16(proj, 0x34u) ==
                        ray_call(ops, 0x4555F0u, 0, 0, 0, 0)) {
                    if ((uint8_t)ray_call(ops, 0x455578u, 0, 0, 0, 0) != 0u) {
                        (void)ray_call(ops, 0x4672F4u, 5,
                                       (int32_t)(uint16_t)m177_rds16(proj, 0x34u),
                                       1, 0);
                    }
                    (void)ray_call(ops, 0x436764u,
                                   (int32_t)m177_rds16(proj, 0x34u), 1, 0, 0);
                    (void)ray_call(ops, 0x48616Cu, 0, 0, 0, 0);
                }
            } else if (oid == 0xC20) {
                if ((uint8_t)ray_call(ops, 0x455578u, 0, 0, 0, 0) == 0u ||
                    (int32_t)m177_rds16(proj, 0x34u) ==
                        ray_call(ops, 0x4555F0u, 0, 0, 0, 0)) {
                    if ((uint8_t)ray_call(ops, 0x455578u, 0, 0, 0, 0) != 0u) {
                        (void)ray_call(ops, 0x4672F4u, 6,
                                       (int32_t)(uint16_t)m177_rds16(proj, 0x34u),
                                       1, 0);
                    }
                    (void)ray_call(ops, 0x436764u,
                                   (int32_t)m177_rds16(proj, 0x34u), 1, 0, 0);
                    (void)ray_call(ops, 0x48616Cu, 0, 0, 0, 0);
                    return 1;
                }
            }
            p179_wrf32(m, 0x04u, (float)(((-p179_rdf32(m, 0x04u)) * 4.0f) * k02));
            p179_wrf32(m, 0x08u, (float)(((-p179_rdf32(m, 0x08u)) * 4.0f) * k02));
            memcpy(proj, proj + 0x0Cu, 12u);
            return 0;
        }
        if (type == 0x0Au) {
            uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(proj, 0x28u);
            p179_wrf32(m, 0x04u, (float)(((-p179_rdf32(m, 0x04u)) * 4.0f) * k02));
            p179_wrf32(m, 0x08u, (float)(((-p179_rdf32(m, 0x08u)) * 4.0f) * k02));
            memcpy(proj, proj + 0x0Cu, 12u);
            return 0;
        }
        if (oid == 0xFA5)
            (void)ray_call(ops, 0x426A04u, sid, (int32_t)(uintptr_t)proj, 0, 0);
        if ((oid >= 0xFA0 && oid < 0x1194) || oid == 1) {
            if (oid != 1) {
                (void)ray_call(ops, 0x426674u, (int32_t)(uint16_t)oid,
                               (int32_t)(uint16_t)sid,
                               (int32_t)m177_rds16(proj, 0x38u), 0);
            }
            type = m171_rd32(proj, 0x2Cu);
            if ((type == 0u || type == 1u) &&
                (ray_call(ops, 0x4C65D9u, 0, 0, 0, 0) & 0xF) <= 1) {
                p179_play_pos_snd(proj, 0x50u, 0, g, ops);
            }
        }
        return 1;
    }
}

void *ow_explosion_particle_spawn(const int32_t *pos, int32_t scale,
                                  int8_t kind, int32_t flash,
                                  const ow_proj_ops *ops)
{
    uint8_t *p = (uint8_t *)(uintptr_t)(uint32_t)ray_call(
        ops, 0x431EC8u, (int32_t)(uintptr_t)pos, scale, (int32_t)kind, flash);
    if (p != NULL) {
        ow_cb_args a;
        int32_t light;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)pos;
        a.edx = 1;
        a.ebx = ((int32_t)((uint32_t)scale << 2)) / 32;
        a.ecx = flash;
        a.stack[0] = 0xFF;
        light = ops->call_regs(0x4E7020u, &a);
        m171_wr32(p, 0x2Cu, (uint32_t)light);
    }
    return p;
}

void ow_destructible_splash_loop(const int32_t *pos, int32_t rad, int16_t dmg,
                                 const ow_proj_globals *g,
                                 const ow_proj_ops *ops)
{
    int32_t i;
    uint8_t *d = g->destr_647920;

    for (i = 0; i < *g->destr_count_64791c; i++, d += 0x2Cu) {
        int32_t dx, dy, dz, m;
        if ((int8_t)d[0x28u] != 1)
            continue;
        if (m177_rds16(d, 0x0Eu) <= 0)
            continue;
        dx = p179_abs32(m177_rds32(d, 0x1Cu) - pos[0]);
        dy = p179_abs32(m177_rds32(d, 0x20u) - pos[1]);
        dz = p179_abs32(m177_rds32(d, 0x24u) - pos[2]);
        m = dy >= dz ? dy : dz;
        if (dx >= m)
            m = dx;
        if (m - m177_rds32(d, 0x14u) <= rad) {
            (void)ray_call(ops, 0x42649Cu, (int32_t)(uintptr_t)d,
                           (int32_t)dmg, 0, 0);
        }
    }
}

uint8_t ow_proj_detonate(int16_t slot_idx, const ow_proj_globals *g,
                         const ow_proj_ops *ops)
{
    uint8_t *s = g->projs_f85454 + (int32_t)slot_idx * 0x44;
    const uint8_t *dmg_desc = (const uint8_t *)(uintptr_t)m171_rd32(s, 0x1Cu);
    int32_t rad = (int32_t)m177_rds16(dmg_desc, 0x00u);
    uint32_t type = m171_rd32(s, 0x2Cu);
    int32_t do_default = 0;

    switch (type) {
    case 0x00u:
    case 0x11u:
        (void)ray_call(ops, 0x431EC8u, (int32_t)(uintptr_t)s, 0x40, 7, 0);
        break;
    case 0x14u:
    case 0x15u:
        (void)ray_call(ops, 0x431EC8u, (int32_t)(uintptr_t)s, 0x20, 9, 0);
        break;
    case 0x20u:
        (void)ray_call(ops, 0x431E54u, (int32_t)(uintptr_t)s, 0xA0, 3, 0x14);
        break;
    case 0x01u:
        (void)ray_call(ops, 0x431EC8u, (int32_t)(uintptr_t)s, 0x60, 8, 0);
        break;
    case 0x04u:
    case 0x1Eu:
        (void)ray_call(ops, 0x431EC8u, (int32_t)(uintptr_t)s, 0x20, 7, 0);
        break;
    case 0x0Au:
        (void)ray_call(ops, 0x431EC8u, (int32_t)(uintptr_t)s, 0x60, 7, 0);
        break;
    case 0x12u: {
        ow_cb_args a;
        p179_stop_loop_snd(s, g, ops);
        p179_play_pos_snd(s, 0x4Fu, 0, g, ops);
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)s;
        a.edx = 0x1E0;
        a.ebx = 1;
        a.ecx = 0x1A;
        a.stack[0] = 0x44960000; /* 1200.0f */
        a.stack[1] = (int32_t)m177_rds16(s, 0x34u);
        (void)ops->call_regs(0x433814u, &a);
        /* Quirk at 0x4AB4CF: passes ecx=0x1A preserved across 0x433814 */
        (void)ray_call(ops, 0x431E54u, (int32_t)(uintptr_t)s, 0x280, 2, 0x1A);
        break;
    }
    case 0x0Bu:
        p179_stop_loop_snd(s, g, ops);
        p179_play_pos_snd(s, 0x4Fu, 0, g, ops);
        (void)ray_call(ops, 0x431EC8u, (int32_t)(uintptr_t)s, 0x80, 7, 0);
        (void)ray_call(ops, 0x4AD57Cu, (int32_t)(uintptr_t)s,
                       (int32_t)m177_rds16(s, 0x32u),
                       (int32_t)m177_rds16(s, 0x34u), 0);
        break;
    case 0x16u:
        p179_play_pos_snd(s, 0x4Du, 0, g, ops);
        (void)ray_call(ops, 0x431EC8u, (int32_t)(uintptr_t)s, 0x30, 0x0A, 0);
        p179_stop_loop_snd(s, g, ops);
        break;
    case 0x02u:
    case 0x03u:
    case 0x05u:
    case 0x07u:
    case 0x08u:
    case 0x09u:
    case 0x1Au:
    case 0x1Cu:
    case 0x1Fu:
    case 0x21u:
    case 0x22u: {
        int32_t r;
        if (type == 0x03u || type == 0x05u || type == 0x02u ||
            type == 0x1Au || type == 0x1Fu || type == 0x21u || type == 0x1Cu) {
            p179_stop_loop_snd(s, g, ops);
        }
        p179_play_pos_snd(s, 0x4Fu, 0, g, ops);
        if (m171_rd32(s, 0x2Cu) == 0x1Cu)
            p179_play_pos_snd(s, 0x4Eu, 0, g, ops);
        r = ray_call(ops, 0x4C65D9u, 0, 0, 0, 0);
        (void)ray_call(ops, 0x431E54u, (int32_t)(uintptr_t)s,
                       (rad * 3) >> 1, (r & 1) ? 2 : 3, 0x1B);
        break;
    }
    case 0x06u: {
        uint8_t *p;
        p179_play_pos_snd(s, 0x4Fu, 0, g, ops);
        p = (uint8_t *)(uintptr_t)(uint32_t)ray_call(
            ops, 0x431E54u, (int32_t)(uintptr_t)s, 0x300, 2, 0x1D);
        if (p != NULL)
            m171_wr32(p, 0x18u, (uint32_t)(m177_rds32(p, 0x18u) + 0x100));
        break;
    }
    case 0x18u:
    case 0x19u:
    case 0x23u:
    case 0x24u:
    case 0x25u: {
        uint8_t *p;
        if (type == 0x19u || type == 0x18u || type == 0x24u || type == 0x25u)
            p179_stop_loop_snd(s, g, ops);
        if (m171_rd32(s, 0x2Cu) == 0x23u) {
            m171_wr32(g->snd_req_fa265c, 0x00u, 0x9Bu);
            m171_wr32(g->snd_req_fa265c, 0x04u,
                      (uint32_t)(int32_t)m177_rds16(s, 0x36u));
            (void)ray_call(ops, 0x4AE940u, (int32_t)(*g->sound_obj_a045a4),
                           0, 0, 0);
        }
        p179_play_pos_snd(s, 0x4Cu, 0, g, ops);
        p = (uint8_t *)(uintptr_t)(uint32_t)ray_call(
            ops, 0x431E54u, (int32_t)(uintptr_t)s, (rad / 4) + 0x10, 4, 0x10);
        if (p != NULL)
            m177_wr16(p, 0x06u, 0x10);
        break;
    }
    case 0x1Du:
        (void)ray_call(ops, 0x431E54u, (int32_t)(uintptr_t)s, 0x80, 2, 0x14);
        p179_stop_loop_snd(s, g, ops);
        p179_play_pos_snd(s, 0x4Fu, 0, g, ops);
        m171_wr32(s, 0x08u, (uint32_t)(m177_rds32(s, 0x08u) + 0x60));
        (void)ray_call(ops, 0x4AD57Cu, (int32_t)(uintptr_t)s,
                       (int32_t)m177_rds16(s, 0x32u),
                       (int32_t)m177_rds16(s, 0x34u), 0);
        /* Original falls through at 0x4AB873 into default explosion handler! */
        do_default = 1;
        break;
    case 0x10u:
    case 0x13u:
        break;
    default:
        do_default = 1;
        break;
    }

    if (do_default) {
        uint32_t t2 = m171_rd32(s, 0x2Cu);
        int32_t r;
        if (t2 == 0x1Au || t2 == 0x17u || t2 == 0x0Cu ||
            t2 == 0x0Au || t2 == 0x1Bu) {
            p179_stop_loop_snd(s, g, ops);
        }
        p179_play_pos_snd(s, 0x4Fu, 0, g, ops);
        r = ray_call(ops, 0x4C65D9u, 0, 0, 0, 0);
        (void)ray_call(ops, 0x431E54u, (int32_t)(uintptr_t)s,
                       ((rad * 3) >> 1) + 0x20, (r & 1) ? 2 : 3, 0x14);
    }

    if (rad > 0) {
        uint8_t *const *actors = (uint8_t *const *)(uintptr_t)(uint32_t)ray_call(
            ops, 0x436754u, 0, 0, 0, 0);
        int32_t cnt = ray_call(ops, 0x436738u, 0, 0, 0, 0);
        int32_t i;

        for (i = 0; i < cnt; i++) {
            uint8_t *a = actors[i];
            int32_t ar = 0;
            int32_t dx, dy, dz, md;
            uint32_t ptype;
            ow_cb_args ra;
            const uint8_t *ray;

            if (a[0x10u] == 0u || ops->vcall04(a) == 0u)
                continue;
            if (m171_rd32(a, 0x00u) == 2u) {
                if (a[0x08u] != 0u) {
                    const uint8_t *vis = (const uint8_t *)(uintptr_t)m171_rd32(a, 0x04u);
                    const uint8_t *b = (const uint8_t *)(uintptr_t)m171_rd32(vis, 0x160u);
                    int32_t ogrp = (int32_t)m177_rds16(s, 0x32u);
                    uint16_t bid = (uint16_t)m177_rds16(b, 0x02u);
                    if ((int32_t)bid == ogrp && ogrp >= 1000)
                        continue;
                    if (bid != 0u) {
                        ar = p179_abs32(b[0] == 0u ? m177_rds32(b, 0x28u)
                                                   : m177_rds32(b, 0x10u));
                    }
                }
            } else {
                ar = 0xA0;
            }
            if (a[0x10u] == 0u)
                continue;

            dx = p179_abs32(m177_rds32(a, 0x24u) - m177_rds32(s, 0x00u));
            dy = p179_abs32(m177_rds32(a, 0x28u) - m177_rds32(s, 0x04u));
            dz = p179_abs32(m177_rds32(a, 0x2Cu) - m177_rds32(s, 0x08u));
            md = dx >= dy ? dx : dy;
            if (dz > md)
                md = dz;
            if (md > ar + rad)
                continue;

            ptype = m171_rd32(s, 0x2Cu);
            if (ptype >= 6u && ptype <= 9u)
                m171_wr32(s, 0x08u, (uint32_t)(m177_rds32(s, 0x08u) + 0x20));

            memset(&ra, 0, sizeof ra);
            ra.eax = 0;
            ra.edx = 0;
            ra.ebx = (int32_t)(uintptr_t)(a + 0x24u);
            ra.ecx = (int32_t)(uintptr_t)s;
            ra.stack[0] = 0;
            ra.stack[1] = 1;
            ray = (const uint8_t *)(uintptr_t)(uint32_t)ops->call_regs(0x4C8F38u, &ra);
            if (m171_rd32(ray, 0x00u) != 0u)
                continue;

            {
                const uint8_t *dd = (const uint8_t *)(uintptr_t)m171_rd32(s, 0x1Cu);
                int16_t dir[3];
                dir[0] = (int16_t)(m177_rds16(s, 0u) - m177_rds16(s, 0x0Cu));
                dir[1] = (int16_t)(m177_rds16(s, 4u) - m177_rds16(s, 0x10u));
                dir[2] = (int16_t)(m177_rds16(s, 8u) - m177_rds16(s, 0x14u));
                if (m171_rd32(a, 0x00u) == 0u &&
                    (uint8_t)ray_call(ops, 0x455578u, 0, 0, 0, 0) != 0u) {
                    ow_cb_args da;
                    memset(&da, 0, sizeof da);
                    da.eax = (int32_t)(int16_t)m177_rds32(a, 0x0Cu);
                    da.edx = 0;
                    da.ebx = (int32_t)m177_rds16(s, 0x38u);
                    da.ecx = (int32_t)m177_rds16(dd, 0x02u);
                    da.stack[0] = (int32_t)(uintptr_t)dir;
                    da.stack[1] = (int32_t)m177_rds16(s, 0x32u);
                    da.stack[2] = (int32_t)m177_rds16(s, 0x34u);
                    (void)ops->call_regs(0x472728u, &da);
                } else {
                    ops->vcall08(a, 0, (int32_t)m177_rds16(s, 0x38u),
                                 (int32_t)m177_rds16(dd, 0x02u), dir);
                }
            }
        }

        {
            const uint8_t *dd = (const uint8_t *)(uintptr_t)m171_rd32(s, 0x1Cu);
            (void)ray_call(ops, 0x426AFCu, (int32_t)(uintptr_t)s, rad,
                           (int32_t)m177_rds16(s, 0x38u),
                           (int32_t)m177_rds16(dd, 0x02u));
        }
    }

    (void)ray_call(ops, 0x4A8B58u,
                   (int32_t)(uintptr_t)(g->projs_f85454 + (int32_t)slot_idx * 0x44),
                   0, 0, 0);
    return 1u;
}

uint8_t ow_proj_env_pool_tick(float dt_frames, const ow_proj_globals *g,
                              const ow_proj_ops *ops)
{
    float dt_sec = (float)((double)dt_frames * (1.0 / 60.0));
    uint8_t outball_expired = 0u;
    int32_t i;
    uint8_t *s;

    /* Pass 1: snapshot prev positions & update Outball radar */
    for (i = 0, s = g->projs_f85454; i < 90; i++, s += 0x44u) {
        if (m177_rds16(s, 0x30u) <= 0)
            continue;
        memcpy(s + 0x0Cu, s, 12u);
        if (m171_rd32(s, 0x2Cu) == 0x13u)
            (void)ray_call(ops, 0x4722FCu, (int32_t)(uintptr_t)s, 0x7D00, 2, 0);
    }

    /* 6 unconditional sub-ticks */
    (void)ray_call(ops, 0x416F0Cu, (int32_t)(uintptr_t)g->trails_f8846c, 24,
                   (int32_t)(int8_t)(int32_t)dt_frames, 0);
    (void)ray_call(ops, 0x451A80u, (int32_t)(uintptr_t)g->homing_f87e0c, 24, 0, 0);
    (void)ray_call(ops, 0x451624u, (int32_t)(uintptr_t)g->ballistic_f8900c, 48, 0x480, 0);
    (void)ray_call(ops, 0x48FF48u, (int32_t)(uintptr_t)g->swarm_f8969c, 20, 0, 0);
    {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.stack[0] = p179_f32_bits(dt_frames);
        (void)ops->call_regs(0x433874u, &a);
    }
    (void)ray_call(ops, 0x4385C4u, (int32_t)(uintptr_t)g->lightning_f8991c, 3, 0, 0);

    /* Pass 2: linear step, flare lure, collision/TTL, dynamic light, loop sound */
    for (i = 0, s = g->projs_f85454; i < 90; i++, s += 0x44u) {
        uint32_t type;
        void *light;

        if (m177_rds16(s, 0x30u) <= 0)
            continue;

        if (s[0x43u] == 1u) {
            ow_cb_args a;
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)s;
            a.stack[0] = p179_f32_bits(dt_sec);
            a.stack[1] = 0x480;
            (void)ops->call_regs(0x41E59Cu, &a);
        }

        if (m171_rd32(s, 0x2Cu) == 0x0Au) {
            int32_t j;
            uint8_t *sj = g->projs_f85454;
            for (j = 0; j < 90; j++, sj += 0x44u) {
                uint8_t mk;
                if (j == i || sj[0x40u] == 0u)
                    continue;
                mk = sj[0x43u];
                if (mk != 2u && mk != 4u)
                    continue;
                if (ray_call(ops, 0x4C68B8u, (int32_t)(uintptr_t)s,
                             (int32_t)(uintptr_t)sj, 0, 0) > 0x2580)
                    continue;
                mk = sj[0x43u];
                if (mk == 2u) {
                    uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(sj, 0x28u);
                    if (m[0x14u] != 0u)
                        m171_wr32(m, 0x18u, (uint32_t)(uintptr_t)s);
                } else if (mk == 4u) {
                    uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(sj, 0x28u);
                    m171_wr32(m, 0x08u, (uint32_t)(uintptr_t)s);
                }
            }
        }

        if (ray_call(ops, 0x4A8D28u, (int32_t)(uintptr_t)s, 0, 0, 0) != 0) {
            type = m171_rd32(s, 0x2Cu);
            if (type == 0x22u) {
                uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(s, 0x28u);
                if (m[2] == 0u) {
                    uint8_t *dd = (uint8_t *)(uintptr_t)m171_rd32(s, 0x1Cu);
                    m177_wr16(s, 0x30u, 0x0F);
                    m177_wr16(dd, 0x02u, 0);
                    m177_wr16(s, 0x38u, m177_rds16(dd, 0x02u));
                }
                m = (uint8_t *)(uintptr_t)m171_rd32(s, 0x28u);
                m[2] = 1u;
            } else if (type == 0xAF1u) {
                if ((double)m177_rds16(s, 0x30u) < 4.0)
                    m177_wr16(s, 0x30u, 4);
            } else {
                m177_wr16(s, 0x30u, 0);
                (void)ray_call(ops, 0x4AB374u, 0, (int32_t)(int16_t)i, 0, 0);
                if (g->lights_f87484[i] != NULL) {
                    (void)ray_call(ops, 0x4E71CCu,
                                   (int32_t)(uintptr_t)g->lights_f87484[i], 0, 0, 0);
                    g->lights_f87484[i] = NULL;
                }
            }
        } else {
            if (m171_rd32(s, 0x2Cu) == 0x13u &&
                (double)m177_rds16(s, 0x30u) > 3.0) {
                const uint8_t *w = (const uint8_t *)(uintptr_t)(uint32_t)ray_call(
                    ops, 0x4843D4u, 0, 0, 0, 0);
                if (w[0x3BA9u] != 0u) {
                    const uint8_t *w2 = (const uint8_t *)(uintptr_t)(uint32_t)ray_call(
                        ops, 0x4843D4u, 0, 0, 0, 0);
                    if (m177_rds32(s, 0x08u) < m177_rds32(w2, 0x3BA0u))
                        m177_wr16(s, 0x30u, 3);
                }
            }
            m177_wr16(s, 0x30u,
                      (int16_t)(int32_t)((double)m177_rds16(s, 0x30u) -
                                         (double)dt_frames));
            if (m177_rds16(s, 0x30u) <= 0 && m171_rd32(s, 0x2Cu) == 0x22u) {
                uint8_t *m = (uint8_t *)(uintptr_t)m171_rd32(s, 0x28u);
                if (m[2] == 0u) {
                    m177_wr16(s, 0x30u, 0x0F);
                    m[2] = 1u;
                }
            }
            if (m177_rds16(s, 0x30u) <= 0) {
                const uint8_t *dd;
                type = m171_rd32(s, 0x2Cu);
                if (type == 0x13u)
                    outball_expired = 1u;
                else if (type == 0x0Bu)
                    p179_play_pos_snd(s, 0x74u, 0, g, ops);
                dd = (const uint8_t *)(uintptr_t)m171_rd32(s, 0x1Cu);
                if (m177_rds16(dd, 0x00u) > 0)
                    (void)ray_call(ops, 0x4AB374u, 0, (int32_t)(int16_t)i, 0, 0);
                else
                    (void)ray_call(ops, 0x4A8B58u, (int32_t)(uintptr_t)s, 0, 0, 0);
                if (g->lights_f87484[i] != NULL) {
                    (void)ray_call(ops, 0x4E71CCu,
                                   (int32_t)(uintptr_t)g->lights_f87484[i], 0, 0, 0);
                    g->lights_f87484[i] = NULL;
                }
            }
        }

        light = g->lights_f87484[i];
        if (light != NULL) {
            type = m171_rd32(s, 0x2Cu);
            if (type == 0u || type == 3u || type == 5u || type == 0x18u ||
                type == 0x1Bu || type == 0x1Cu || type == 0x1Du ||
                type == 0x21u || type == 0x23u || type == 0x24u || type == 0x25u) {
                (void)ray_call(ops, 0x4E71DCu, (int32_t)(uintptr_t)light,
                               (int32_t)(uintptr_t)s, 0, 0);
            } else if ((type >= 6u && type <= 9u) || type == 0x11u) {
                /* no-op */
            } else {
                const uint8_t *lb = (const uint8_t *)light;
                int32_t lvl = m177_rds32(lb, 0x48u);
                if (lvl <= 3) {
                    (void)ray_call(ops, 0x4E71CCu, (int32_t)(uintptr_t)light, 0, 0, 0);
                    g->lights_f87484[i] = NULL;
                } else {
                    int32_t dec = (m171_rd32(s, 0x2Cu) == 1u) ? 12 : 3;
                    (void)ray_call(ops, 0x4E723Cu, (int32_t)(uintptr_t)light,
                                   lvl - dec, 0, 0);
                }
            }
        }

        /* Sound switch (runs even after detonation cleared lights_f87484[i]) */
        type = m171_rd32(s, 0x2Cu);
        if (type == 0x10u) {
            const int32_t *vo = (const int32_t *)(uintptr_t)(uint32_t)ray_call(
                ops, 0x4E1D00u, 0, 0, 0, 0);
            int32_t cam[3], dist, cur_best;
            cam[0] = -vo[0];
            cam[1] = -vo[1];
            cam[2] = -vo[2];
            dist = ray_call(ops, 0x4C68B8u, (int32_t)(uintptr_t)s,
                            (int32_t)(uintptr_t)cam, 0, 0);
            cur_best = m177_rds32(g->beam_f8c008, 0x00u);
            if (cur_best == -1 || dist <= cur_best) {
                m171_wr32(g->beam_f8c008, 0x00u, (uint32_t)dist);
                memcpy(g->beam_f8c008 + 0x04u, s, 12u);
                g->beam_f8c008[0x10u] = 1u;
            }
        } else if (type == 0x23u) {
            m171_wr32(g->snd_req_fa265c, 0x04u,
                      (uint32_t)(int32_t)m177_rds16(s, 0x36u));
            p179_play_pos_snd(s, 0x9Bu, 1, g, ops);
        } else if (type <= 5u || (type >= 0x0Au && type <= 0x0Du) ||
                   (type >= 0x11u && type <= 0x21u) ||
                   (type >= 0x24u && type <= 0x29u)) {
            int32_t sid = (int32_t)(int16_t)ray_call(
                ops, 0x4B2920u, (int32_t)(*g->sound_obj_a045a4),
                (int32_t)type, 0, 0);
            m171_wr32(g->snd_req_fa265c, 0x04u,
                      (uint32_t)(int32_t)m177_rds16(s, 0x36u));
            p179_play_pos_snd(s, (uint32_t)sid, 1, g, ops);
        }
    }

    if (outball_expired == 1u)
        (void)ray_call(ops, 0x48616Cu, 0, 0, 0, 0);
    return 1u;
}

/* ============================================================================
 * Batch 180: Player helpers, HUD nav/auto-target, physics collision & kbd
 * readers (35 functions: 180a 19 hooks + 180b 16 hooks).
 * ============================================================================ */

static int32_t call1(const ow_player_ops *ops, uint32_t va,
                     int32_t eax, int32_t edx, int32_t ebx, int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return ops->call_regs(va, &a);
}

static void p180_strcpy(char *dst, const char *src)
{
    while ((*dst++ = *src++) != '\0') {
    }
}

static int p180_strcmp(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

static void p180_itoa10(int32_t val, char *buf)
{
    char tmp[16];
    uint32_t u;
    int n = 0;
    int p = 0;
    if (val < 0) {
        buf[p++] = '-';
        u = (uint32_t)(-(val + 1)) + 1u;
    } else {
        u = (uint32_t)val;
    }
    if (u == 0u) {
        tmp[n++] = '0';
    } else {
        while (u != 0u) {
            tmp[n++] = (char)('0' + (u % 10u));
            u /= 10u;
        }
    }
    while (n > 0)
        buf[p++] = tmp[--n];
    buf[p] = '\0';
}

/* 180a-1: player_world_bounds_check (0x470EA4) */
void ow_player_world_bounds_check(uint8_t *player, const ow_player_globals *g,
                                  const ow_player_ops *ops)
{
    const uint8_t *w = (const uint8_t *)(uintptr_t)(uint32_t)call1(
        ops, 0x4843D4u, 0, 0, 0, 0);
    uint8_t warn = 0u;
    int32_t lim;

    /* North: w+0x3B8C << 5 vs p+0x29C (mode w+0x3BA4); quirk +1 on clamp */
    lim = (int32_t)((uint32_t)m177_rds32(w, 0x3B8Cu) << 5);
    if (m177_rds32(player, 0x29Cu) > lim) {
        uint8_t mode = w[0x3BA4u];
        if (mode == 0u) {
            warn = 1u;
        } else if (mode == 2u) {
            if (m177_rds16(player, 0x4612u) < 1)
                m177_wr16(player, 0x4612u, 1);
        } else if (mode == 1u) {
            m171_wr32(player, 0x29Cu, (uint32_t)(lim + 1));
        }
    }

    /* South: w+0x3B90 << 5 vs p+0x29C (mode w+0x3BA5) */
    lim = (int32_t)((uint32_t)m177_rds32(w, 0x3B90u) << 5);
    if (m177_rds32(player, 0x29Cu) < lim) {
        uint8_t mode = w[0x3BA5u];
        if (mode == 0u) {
            warn = 1u;
        } else if (mode == 2u) {
            if (m177_rds16(player, 0x4612u) < 1)
                m177_wr16(player, 0x4612u, 1);
        } else if (mode == 1u) {
            m171_wr32(player, 0x29Cu, (uint32_t)lim);
        }
    }

    /* East: w+0x3B94 << 5 vs p+0x298 (mode w+0x3BA6) */
    lim = (int32_t)((uint32_t)m177_rds32(w, 0x3B94u) << 5);
    if (m177_rds32(player, 0x298u) > lim) {
        uint8_t mode = w[0x3BA6u];
        if (mode == 0u) {
            warn = 1u;
        } else if (mode == 2u) {
            if (m177_rds16(player, 0x4612u) < 1)
                m177_wr16(player, 0x4612u, 1);
        } else if (mode == 1u) {
            m171_wr32(player, 0x298u, (uint32_t)lim);
        }
    }

    /* West: w+0x3B98 << 5 vs p+0x298 (mode w+0x3BA7) */
    lim = (int32_t)((uint32_t)m177_rds32(w, 0x3B98u) << 5);
    if (m177_rds32(player, 0x298u) < lim) {
        uint8_t mode = w[0x3BA7u];
        if (mode == 0u) {
            warn = 1u;
        } else if (mode == 2u) {
            if (m177_rds16(player, 0x4612u) < 1)
                m177_wr16(player, 0x4612u, 1);
        } else if (mode == 1u) {
            m171_wr32(player, 0x298u, (uint32_t)lim);
        }
    }

    /* Top: w+0x3B9C << 5 vs p+0x2A0 (mode w+0x3BA8) */
    lim = (int32_t)((uint32_t)m177_rds32(w, 0x3B9Cu) << 5);
    if (m177_rds32(player, 0x2A0u) > lim) {
        uint8_t mode = w[0x3BA8u];
        if (mode == 0u) {
            warn = 1u;
        } else if (mode == 2u) {
            if (m177_rds16(player, 0x4612u) < 1)
                m177_wr16(player, 0x4612u, 1);
        } else if (mode == 1u) {
            m171_wr32(player, 0x2A0u, (uint32_t)lim);
        }
    }

    /* Bottom: w+0x3BA0 << 5 vs p+0x2A0 (mode w+0x3BA9); p+0x49 clamp quirk */
    lim = (int32_t)((uint32_t)m177_rds32(w, 0x3BA0u) << 5);
    if (m177_rds32(player, 0x2A0u) < lim) {
        uint8_t mode = w[0x3BA9u];
        if (mode == 0u) {
            warn = 1u;
        } else if (mode == 2u) {
            if (m177_rds16(player, 0x4612u) < 1) {
                if (player[0x49u] == 0u)
                    m177_wr16(player, 0x4612u, 1);
                else
                    m171_wr32(player, 0x2A0u, (uint32_t)lim);
            }
        } else if (mode == 1u) {
            m171_wr32(player, 0x2A0u, (uint32_t)lim);
        }
    }

    if (m177_rds16(player, 0x4612u) == 1) {
        (void)call1(ops, 0x4740E4u, (int32_t)(uintptr_t)player,
                    (int32_t)(uintptr_t)g->msg_oob_kill_747e7c, 0, 0);
        player[0x76u] = 1u;
        if ((uint8_t)call1(ops, 0x455578u, 0, 0, 0, 0) != 0u) {
            if (call1(ops, 0x4556F8u, 0, 0, 0, 0) == 4 &&
                (player[0x79u] != 0u || player[0x7Au] != 0u)) {
                (void)call1(ops, 0x4569E4u,
                            (int32_t)(uintptr_t)(player + 0x44u), 0, 0, 0);
            }
            if (call1(ops, 0x4556F8u, 0, 0, 0, 0) == 2) {
                (void)call1(ops, 0x456DACu,
                            (int32_t)(uintptr_t)(player + 0x44u), 0, 0, 0);
            }
        }
    }

    if (warn != 0u && m177_rds16(player, 0x4614u) < 1) {
        (void)call1(ops, 0x4740E4u, (int32_t)(uintptr_t)player,
                    (int32_t)(uintptr_t)g->msg_oob_warn_747ffc, 0, 0);
        m177_wr16(player, 0x4614u, 1);
    } else if (warn == 0u && m177_rds16(player, 0x4614u) > 0) {
        m177_wr16(player, 0x4614u, 0);
        (void)call1(ops, 0x4740E4u, (int32_t)(uintptr_t)player,
                    (int32_t)(uintptr_t)g->msg_oob_clear_747efc, 0, 0);
    }
}

/* 180a-2: pickup_find_near (0x46E2B0) */
void *ow_pickup_find_near(const int32_t *pos, int32_t radius,
                          const ow_player_globals *g,
                          const ow_player_ops *ops)
{
    int32_t i;
    for (i = 0; i < (int32_t)(*g->pickup_cnt_7210d0); i++) {
        uint8_t *slot = g->pickups_721158 + (size_t)i * 0x94u;
        int32_t d;
        if (slot[0x90u] == 0u)
            continue;
        /* Original quirk at 0x46E2E2: tests fixed pickups[0]+0x91 (0x7211E9) */
        if (g->pickups_721158[0x91u] != 0u)
            continue;
        d = call1(ops, 0x4C68B8u, (int32_t)(uintptr_t)pos,
                  (int32_t)(uintptr_t)slot, 0, 0);
        if (d < m177_rds32(slot, 0x10u) + radius)
            return slot;
    }
    return NULL;
}

/* 180a-3: trigger_player_area_tick (0x485EB8) */
uint8_t ow_trigger_player_area_tick(const int32_t *pos,
                                    const ow_player_globals *g,
                                    const ow_player_ops *ops)
{
    uint8_t hit = 0u;
    int32_t i;

    for (i = 0; i < (int32_t)(*g->area_cnt_a026a1); i++) {
        uint8_t idx;
        const uint8_t *e;
        int32_t dx, dy, dz, m, rad;
        uint8_t ev[20];
        uint32_t si;

        if (g->area_done_a026ba[i] != 0u)
            continue;
        idx = g->area_idx_a026a2[i];
        e = g->nav_a01ac0 + (size_t)idx * 0x18u;
        dx = p179_abs32(pos[0] - m177_rds32(e, 0x00u));
        dy = p179_abs32(pos[1] - m177_rds32(e, 0x04u));
        dz = p179_abs32(pos[2] - m177_rds32(e, 0x08u));
        m = dy >= dz ? dy : dz;
        if (dx >= m)
            m = dx;
        rad = m177_rds32(e, 0x0Cu);
        if (m >= p179_abs32(rad))
            continue;
        if (rad > 0)
            g->area_done_a026ba[i] = 1u;
        hit = 1u;

        memset(ev, 0, sizeof ev);
        ev[0] = 1u;
        m171_wr32(ev, 0x04u, (uint32_t)(int32_t)(*g->player_mis_a026d2));
        m171_wr32(ev, 0x08u, 4u);
        m171_wr32(ev, 0x0Cu, (uint32_t)idx);
        m171_wr32(ev, 0x10u, 0u);

        for (si = 0u; si < *g->trig_cnt_a026ec; si++) {
            uint8_t *t = g->trigs_a026f0 + (size_t)si * 0x14u;
            if (call1(ops, 0x485B98u, (int32_t)(uintptr_t)t,
                      (int32_t)(uintptr_t)ev, 0, 0) != 0) {
                uint32_t di;
                for (di = 0u; di < *g->act_cnt_a02ad8; di++) {
                    if (m171_rd32(g->acts_a02adc, (size_t)di * 0x18u) == si)
                        (void)call1(ops, 0x484F30u, (int32_t)di, 0, 0, 0);
                }
                (void)call1(ops, 0x41427Cu, (int32_t)si, 0, 0, 0);
                if (t[0] == 5u)
                    m171_wr32(t, 0x10u, 1u);
            }
        }
    }
    return hit;
}

/* 180a-4: player_hud_nav_markers (0x46E4D0) */
void ow_player_hud_nav_markers(uint8_t *player, const ow_player_ops *ops)
{
    uint8_t m[0x74];
    const uint8_t *w;
    int32_t i;

    (void)call1(ops, 0x43E598u, (int32_t)(uintptr_t)m, 3, 0, 0);
    w = (const uint8_t *)(uintptr_t)(uint32_t)call1(ops, 0x4843D4u, 0, 0, 0, 0);
    m177_wr16(m, 0x02u, 3);
    for (i = 0; i < (int32_t)w[0x3081u]; i++) {
        const uint8_t *wp;
        if (w[0x309Au + (size_t)i] != 0u)
            continue;
        wp = w + 0x24A0u + (size_t)w[0x3082u + (size_t)i] * 0x18u;
        if ((wp[0x14u] & 1u) != 0u)
            continue;
        memcpy(m + 0x04u, wp, 12u);
        (void)call1(ops, 0x441340u, (int32_t)(uintptr_t)(player + 0x56Cu),
                    (int32_t)(uintptr_t)m, 0, 0);
    }
}

/* 180a-5: player_hud_trail_push (0x4412D0) */
void ow_player_hud_trail_push(uint8_t *hud, int32_t val)
{
    uint8_t *r = hud + 0x33ACu;
    int32_t ang;
    m171_wr32(r, 0x97Cu, m171_rd32(r, 0x980u));
    m171_wr32(r, 0x980u, m171_rd32(r, 0x984u));
    m171_wr32(r, 0x984u, m171_rd32(r, 0x988u));
    m171_wr32(r, 0x988u, (uint32_t)val);
    ang = m177_rds32(r, 0x978u) + 0x80;
    if (ang > 0x800)
        ang -= 0x1000;
    m171_wr32(r, 0x978u, (uint32_t)ang);
}

/* 180a-6: hud_marker_init (0x43E598) */
void *ow_hud_marker_init(uint8_t *m)
{
    m171_wr32(m, 0x0Cu, 0u);
    m[0x10u] = 0u;
    m171_wr32(m, 0x08u, 0u);
    m171_wr32(m, 0x04u, 0u);
    m171_wr32(m, 0x14u, 0u);
    m177_wr16(m, 0x02u, 0);
    m[0x18u] = '\0';
    m[0x72u] = 0u;
    return m;
}

/* 180a-7: hud_marker_add (0x441340) */
int32_t ow_hud_marker_add(uint8_t *hud, uint8_t *m, const ow_player_ops *ops)
{
    int32_t kind, dist;

    if (m == NULL)
        return -1;
    kind = (int32_t)m177_rds16(m, 0x02u);
    dist = call1(ops, 0x4C68B8u, (int32_t)(uintptr_t)(hud + 0x24B0u),
                 (int32_t)(uintptr_t)(m + 0x04u), 0, 0);
    if (kind == 2 || kind == 3) {
        m171_wr32(m, 0x14u, (uint32_t)dist);
    } else {
        int32_t d32 = dist / 32;
        if (d32 > m177_rds32(m, 0x14u) &&
            call1(ops, 0x420254u, 3, 0, 0, 0) == 0) {
            return -1;
        }
        m171_wr32(m, 0x14u, (uint32_t)(int32_t)(int16_t)(p179_abs32(dist) / 32));
    }

    kind = (int32_t)(uint16_t)(m172_rd16(m, 0x02u) - 1u);
    if (kind == 0 || kind == 1 || kind == 2) {
        (void)call1(ops, 0x43EBE4u, (int32_t)(uintptr_t)(hud + 0x17Cu),
                    (int32_t)(uintptr_t)m, 0, 0);
        (void)call1(ops, 0x43EBE4u, (int32_t)(uintptr_t)(hud + 0x33ACu),
                    (int32_t)(uintptr_t)m, 0, 0);
    } else if (kind == 4) {
        int32_t delta[3];
        int16_t ang[3];
        int32_t yaw;
        delta[0] = m177_rds32(m, 0x04u) - m177_rds32(hud, 0x24B0u);
        delta[1] = m177_rds32(m, 0x08u) - m177_rds32(hud, 0x24B4u);
        delta[2] = m177_rds32(m, 0x0Cu) - m177_rds32(hud, 0x24B8u);
        memset(ang, 0, sizeof ang);
        (void)call1(ops, 0x410010u, (int32_t)(uintptr_t)delta, dist,
                    (int32_t)(uintptr_t)ang, 0);
        yaw = (int32_t)ang[2] - (int32_t)m177_rds16(hud, 0x24C0u);
        (void)call1(ops, 0x4C63A4u, (int32_t)(uintptr_t)&yaw, 0, 0, 0);
        if (m177_rds32(m, 0x14u) <= 1000 && yaw <= 910 && yaw >= -910) {
            int32_t lp = (int32_t)(int16_t)call1(ops, 0x435AF0u, 0, 0, 0, 0);
            const uint8_t *actor = (const uint8_t *)(uintptr_t)(uint32_t)call1(
                ops, 0x435EB0u, lp, 0, 0, 0);
            ow_cb_args a;
            const uint8_t *los;
            int32_t sid;
            memset(&a, 0, sizeof a);
            a.eax = m177_rds32(actor, 0x15Cu);
            a.edx = 0;
            a.ebx = (int32_t)(uintptr_t)(hud + 0x24B0u);
            a.ecx = (int32_t)(uintptr_t)(m + 0x04u);
            a.stack[0] = 0;
            a.stack[1] = 1;
            los = (const uint8_t *)(uintptr_t)(uint32_t)ops->call_regs(
                0x4C8F38u, &a);
            sid = (int32_t)(int8_t)m[0x72u];
            if (m171_rd32(los, 0x00u) == 0u) {
                (void)call1(ops, 0x43F29Cu, (int32_t)(uintptr_t)(hud + 0xAC8u),
                            (int32_t)(uintptr_t)m, 0, 0);
                if (sid != -1 && sid != -2) {
                    uint8_t *rec = (uint8_t *)(uintptr_t)(uint32_t)call1(
                        ops, 0x47271Cu, sid, 0, 0, 0);
                    m171_wr32(rec, 0x48E0u, 1u);
                }
            } else if (sid != -1 && sid != -2) {
                uint8_t *rec = (uint8_t *)(uintptr_t)(uint32_t)call1(
                    ops, 0x47271Cu, sid, 0, 0, 0);
                m171_wr32(rec, 0x48E0u, 0u);
            }
        }
    }

    return dist / 32;
}

static void p180_copy_marker(uint8_t *dst, const uint8_t *src)
{
    dst[0x10u] = src[0x10u];
    m177_wr16(dst, 0x02u, m177_rds16(src, 0x02u));
    m171_wr32(dst, 0x14u, m171_rd32(src, 0x14u));
    memcpy(dst + 0x04u, src + 0x04u, 12u);
    p180_strcpy((char *)(dst + 0x18u), (const char *)(src + 0x18u));
    dst[0x72u] = src[0x72u];
}

/* 180a-8: hud_compass_marker_push (0x43EBE4) */
void ow_hud_compass_marker_push(uint8_t *c, const uint8_t *m)
{
    int32_t cnt = (int32_t)m177_rds16(c, 0x926u);
    uint8_t *slots = c + 0x14u;

    if (cnt < 20) {
        int32_t far_idx, near_idx, mk, md;
        p180_copy_marker(slots + (size_t)cnt * 0x74u, m);
        far_idx = (int32_t)m177_rds16(c, 0x934u);
        mk = (int32_t)m177_rds16(m, 0x02u);
        md = m177_rds32(m, 0x14u);
        if (md > m177_rds32(slots, (size_t)far_idx * 0x74u + 0x14u) &&
            mk != 3 && mk != 2) {
            m177_wr16(c, 0x934u, (int16_t)cnt);
        }
        near_idx = (int32_t)m177_rds16(c, 0x936u);
        if (md < m177_rds32(slots, (size_t)near_idx * 0x74u + 0x14u) &&
            mk == 3) {
            m177_wr16(c, 0x936u, (int16_t)cnt);
        }
        m177_wr16(c, 0x926u, (int16_t)(cnt + 1));
    } else {
        int32_t far_idx = (int32_t)m177_rds16(c, 0x934u);
        int32_t mk = (int32_t)m177_rds16(m, 0x02u);
        int32_t md = m177_rds32(m, 0x14u);
        if (md < m177_rds32(slots, (size_t)far_idx * 0x74u + 0x14u) ||
            mk == 3 || mk == 2) {
            int32_t max_d = -1;
            int32_t min_d = 0xFFFF;
            int16_t i;
            p180_copy_marker(slots + (size_t)far_idx * 0x74u, m);
            for (i = 0; i < 20; i++) {
                const uint8_t *s = slots + (size_t)i * 0x74u;
                int32_t sd = m177_rds32(s, 0x14u);
                int32_t sk = (int32_t)m177_rds16(s, 0x02u);
                if (sd > max_d && sk != 3 && sk != 2) {
                    max_d = sd;
                    m177_wr16(c, 0x934u, i);
                }
                if (sk == 3 && sd < min_d) {
                    min_d = sd;
                    m177_wr16(c, 0x936u, i);
                }
            }
        }
    }
}

/* 180a-9: player_aim_origin_set (0x4392D0) */
void ow_player_aim_origin_set(const int32_t *pos, int32_t *aim_origin_6575d8)
{
    aim_origin_6575d8[3] = 1;
    aim_origin_6575d8[0] = pos[0];
    aim_origin_6575d8[1] = pos[1];
    aim_origin_6575d8[2] = pos[2];
}

/* 180a-10: auto_target_scan (0x436554) */
uint8_t ow_auto_target_scan(const int32_t *mat, const int32_t *orig,
                            uint8_t *slot, float scale,
                            const ow_player_globals *g,
                            const ow_player_ops *ops)
{
    int32_t best_off = 0x5F5E0FF;
    uint8_t *best_a = NULL;
    const int32_t *best_pos = NULL;
    int32_t best_idx = 0;
    uint8_t found = 0u;
    int32_t i;
    ow_cb_args a;
    const uint8_t *los;

    for (i = 0; i < *g->actor_cnt_64b5e8; i++) {
        uint8_t *act = g->actors_64b1dc[i];
        const int32_t *pos;
        int32_t delta[3], loc[3];
        int32_t dist, off;
        double max_d;

        if (act == NULL || act[0x10u] == 0u)
            continue;
        if (m177_rds32(act, 0x18u) == (int32_t)(int8_t)slot[0])
            continue;
        if (ops->vcall04(act) == 0u)
            continue;

        pos = (const int32_t *)(act + 0x24u);
        delta[0] = pos[0] - orig[0];
        delta[1] = pos[1] - orig[1];
        delta[2] = pos[2] - orig[2];
        dist = call1(ops, 0x4C68B8u, (int32_t)(uintptr_t)pos,
                     (int32_t)(uintptr_t)orig, 0, 0);
        max_d = (double)((int32_t)((uint32_t)(int32_t)m177_rds16(act, 0x12u) << 5)) *
                (double)scale;
        if ((double)dist > max_d)
            continue;
        if (dist > (int32_t)((uint32_t)(int32_t)m177_rds16(slot, 0x06u) << 5))
            continue;

        (void)call1(ops, 0x4C6610u, (int32_t)(uintptr_t)mat,
                    (int32_t)(uintptr_t)delta, (int32_t)(uintptr_t)loc, 0);
        off = p179_abs32(loc[0]) + p179_abs32(loc[2]);
        if (loc[1] < 1)
            continue;
        if ((off * 8) / loc[1] > 0)
            continue;
        if (loc[1] <= 1)
            continue;
        if (best_pos == NULL || off < best_off) {
            best_idx = i;
            best_a = act;
            best_off = off;
            best_pos = pos;
            found = 1u;
        }
    }

    slot[0x08u] = found;
    if (found == 0u) {
        (void)call1(ops, 0x44F1E0u, (int32_t)(uintptr_t)slot, 0, 0, 0);
        return 0u;
    }

    memset(&a, 0, sizeof a);
    a.eax = 0;
    a.edx = 0;
    a.ebx = (int32_t)(uintptr_t)orig;
    a.ecx = (int32_t)(uintptr_t)best_pos;
    a.stack[0] = 0;
    a.stack[1] = 1;
    los = (const uint8_t *)(uintptr_t)(uint32_t)ops->call_regs(0x4C8F38u, &a);
    if (m171_rd32(los, 0x00u) != 0u) {
        (void)call1(ops, 0x44F1E0u, (int32_t)(uintptr_t)slot, 0, 0, 0);
        return 0u;
    }

    m171_wr32(slot, 0x0Cu, (uint32_t)(uintptr_t)best_a);
    m177_wr16(slot, 0x0Au, (int16_t)best_idx);
    m171_wr32(slot, 0x10u, (uint32_t)(uintptr_t)best_pos);
    return 1u;
}

/* 180a-11: target_slot_clear (0x44F1E0) */
void ow_target_slot_clear(uint8_t *slot)
{
    slot[0x08u] = 0u;
    m171_wr32(slot, 0x10u, 0u);
    m171_wr32(slot, 0x0Cu, 0u);
}

/* 180a-12: target_validate (0x44F21C) */
void ow_target_validate(uint8_t *slot, const int32_t *orig, float scale,
                        const ow_player_ops *ops)
{
    uint8_t *act;
    const int32_t *pos;
    int32_t dx, dy, dz, m, cheb, max_r;
    int32_t tmp[3];
    const int32_t *dst;
    ow_cb_args a;
    const uint8_t *los;

    if ((int8_t)slot[0x08u] == 0)
        return;
    if (slot[0x08u] != 1u)
        goto clear_slot;

    act = (uint8_t *)(uintptr_t)m171_rd32(slot, 0x0Cu);
    if (act[0x10u] == 0u || ops->vcall04(act) == 0u)
        goto clear_slot;

    pos = (const int32_t *)(act + 0x24u);
    max_r = (int32_t)((double)m177_rds16(act, 0x12u) * ((double)scale + 0.01));
    dx = p179_abs32(pos[0] - orig[0]);
    dy = p179_abs32(pos[1] - orig[1]);
    dz = p179_abs32(pos[2] - orig[2]);
    m = dx >= dy ? dx : dy;
    if (dz > m)
        m = dz;
    cheb = m / 32;
    if (cheb < 1)
        cheb = 1;

    if (cheb > (int32_t)m177_rds16(slot, 0x06u) || (max_r - cheb) < 0)
        goto clear_slot;

    dst = pos;
    if (m177_rds32(act, 0x00u) == 2 && m177_rds16(act, 0x14Au) == 0x44C) {
        tmp[0] = pos[0];
        tmp[1] = pos[1];
        tmp[2] = pos[2] + 0x1E0;
        dst = tmp;
    }

    memset(&a, 0, sizeof a);
    a.eax = 0;
    a.edx = 0;
    a.ebx = (int32_t)(uintptr_t)orig;
    a.ecx = (int32_t)(uintptr_t)dst;
    a.stack[0] = 0;
    a.stack[1] = 1;
    los = (const uint8_t *)(uintptr_t)(uint32_t)ops->call_regs(0x4C8F38u, &a);
    if (m171_rd32(los, 0x00u) == 0u)
        return;

clear_slot:
    slot[0x08u] = 0u;
    m171_wr32(slot, 0x10u, 0u);
    m171_wr32(slot, 0x0Cu, 0u);
}

/* 180a-13: reticle_state_set (0x4ADD90) */
void ow_reticle_state_set(int32_t idx, uint8_t locked, uint8_t *reticle_f89be8)
{
    uint8_t *p = reticle_f89be8 + ((size_t)(uint32_t)idx << 6);
    int i;
    for (i = 0; i < 4; i++) {
        uint8_t *v = p + (size_t)i * 16u;
        if (locked == 0u) {
            v[4] = 0u;
            v[5] = 0xF8u;
            v[6] = 0u;
        } else {
            v[4] = 0xF8u;
            v[5] = 0u;
            v[6] = 0u;
        }
    }
}

/* 180a-14: target_box_update (0x4373B0) */
void ow_target_box_update(const char *name, int16_t dx, int16_t bx, int32_t ecx,
                          uint8_t *target_box_657130)
{
    p180_strcpy((char *)(target_box_657130 + 0x01u), name);
    m177_wr16(target_box_657130, 0x2Au, dx);
    m177_wr16(target_box_657130, 0x2Cu, bx);
    m171_wr32(target_box_657130, 0x30u, (uint32_t)ecx);
    target_box_657130[0x00u] = 1u;
}

/* 180a-15: target_box_clear (0x4373F4) */
void ow_target_box_clear(uint8_t *target_box_657130)
{
    target_box_657130[0x00u] = 0u;
}

/* 180a-16: weapon_cooldown_tick (0x475808) */
void ow_weapon_cooldown_tick(uint8_t *w, int32_t dt)
{
    int32_t cd, iv;

    if (m177_rds32(w, 0x00u) < 0)
        return;
    cd = (int32_t)m177_rds16(w, 0x10u);
    if (cd > 0) {
        cd -= dt;
        m177_wr16(w, 0x10u, cd > 0 ? (int16_t)cd : 0);
        return;
    }
    iv = (int32_t)m177_rds16(w, 0x08u);
    if (iv >= 1) {
        int16_t acc = (int16_t)((int32_t)m177_rds16(w, 0x18u) + dt);
        m177_wr16(w, 0x18u, acc);
        if (acc >= (int16_t)iv) {
            int32_t rem = (int32_t)acc - iv;
            int32_t cap = iv - 1;
            int16_t ammo, max_a;
            if (rem >= cap)
                rem = cap;
            m177_wr16(w, 0x18u, (int16_t)rem);
            ammo = (int16_t)(m177_rds16(w, 0x0Eu) + 1);
            max_a = m177_rds16(w, 0x0Cu);
            if (ammo > max_a)
                ammo = max_a;
            m177_wr16(w, 0x0Eu, ammo);
        }
    }
}

/* 180a-17: hud_ammo_format (0x441664) */
void ow_hud_ammo_format(uint8_t *hud, int16_t slot, int16_t val)
{
    int32_t idx = (int32_t)slot - 3;
    uint8_t *e = hud + 0x26F0u + (size_t)idx * 0x204u;
    int32_t v = (int32_t)val;

    if (v == m177_rds32(e, 0x1F4u))
        return;
    m171_wr32(e, 0x1F4u, (uint32_t)v);
    p180_itoa10(v, (char *)(e + 0x28u));
    if (m171_rd32(e, 0x1FCu) == 0u)
        m171_wr32(e, 0x200u, 1u);
    m171_wr32(e, 0x1FCu, 5u);
    m171_wr32(hud + 0x24C8u + (size_t)idx * 0x5Cu, 0x58u, 4u);
}

/* 180a-18: hud_player_pos_update (0x441520) */
void ow_hud_player_pos_update(uint8_t *hud, int32_t x, int32_t y, int32_t z,
                              const ow_player_ops *ops)
{
    int32_t cur[3];
    cur[0] = x;
    cur[1] = y;
    cur[2] = z;

    m171_wr32(hud, 0x3D14u, 5000u);
    m171_wr32(hud, 0x3D0Cu, (uint32_t)x);
    m171_wr32(hud, 0x3D10u, (uint32_t)y);
    if (m177_rds32(hud, 0x24B0u) != -10000) {
        int32_t d = call1(ops, 0x4C68B8u, (int32_t)(uintptr_t)cur,
                          (int32_t)(uintptr_t)(hud + 0x24B0u), 0, 0);
        m177_wr16(hud, 0x24C4u, (int16_t)((d / 32) * 12));
    }
    m171_wr32(hud, 0x24B4u, (uint32_t)y);
    m171_wr32(hud, 0x24B8u, (uint32_t)z);
    m171_wr32(hud, 0x24B0u, (uint32_t)x);
}

/* 180a-19: burn_zone_check (0x433A14) */
int32_t ow_burn_zone_check(const int32_t *pos, const uint8_t *burns_64a60c,
                           const ow_player_ops *ops)
{
    int32_t i;
    for (i = 0; i < 16; i++) {
        const uint8_t *z = burns_64a60c + (size_t)i * 0x20u;
        int32_t d;
        int8_t r;
        if (z[0x11u] == 0u || (int8_t)z[0x10u] != 1)
            continue;
        d = call1(ops, 0x4C68B8u, (int32_t)(uintptr_t)pos,
                  (int32_t)(uintptr_t)z, 0, 0);
        if (d > m177_rds32(z, 0x0Cu))
            continue;
        r = (int8_t)(uint8_t)(z[0x1Cu] + 1u);
        if (r > 0)
            return (int32_t)r;
    }
    return 0;
}

/* 180b-1: hud_flag_get (0x4371F4) */
uint8_t ow_hud_flag_get(const uint8_t *hud_flag_656dac)
{
    return *hud_flag_656dac;
}

/* 180b-2: hud_flag_set (0x4371EC) */
void ow_hud_flag_set(uint8_t v, uint8_t *hud_flag_656dac)
{
    *hud_flag_656dac = v;
}

/* 180b-3: input_action_read (0x4CDCF8) */
uint8_t ow_input_action_read(int32_t act, int32_t slot, int32_t dev,
                             uint8_t *input_hist_fa273c,
                             const ow_player_ops *ops)
{
    if (slot == 0) {
        uint8_t v = 0u;
        if (act == 7)
            return (uint8_t)call1(ops, 0x505A1Cu, dev, 0, 0, 0);
        if (dev == 1)
            v = (uint8_t)call1(ops, 0x4F380Cu, (int32_t)(uint8_t)act, 0, 0, 0);
        if (dev == 2)
            v = (uint8_t)call1(ops, 0x4F3C7Cu, (int32_t)(uint8_t)act, 0, 0, 0);
        if (dev == 4)
            v = (uint8_t)call1(ops, 0x4E6960u, (int32_t)(uint8_t)act, 0, 0, 0);
        input_hist_fa273c[(size_t)act * 8u] |= v;
        return v;
    }
    if (slot > 0 && slot < 8)
        return input_hist_fa273c[(size_t)act * 8u + (size_t)slot];
    return 0u;
}

/* 180b-4: input_dev_any_pressed (0x505A1C) */
uint8_t ow_input_dev_any_pressed(int32_t dev, const ow_player_ops *ops)
{
    uint8_t v = 0u;
    if (dev == 1)
        v = (uint8_t)call1(ops, 0x4F37F0u, 0, 0, 0, 0);
    if (dev == 2)
        v = (uint8_t)call1(ops, 0x4F3BB0u, 0, 0, 0, 0);
    if (dev == 4)
        v = (uint8_t)call1(ops, 0x4E6354u, 0, 0, 0, 0);
    return v;
}

/* 180b-5: input_any_move_pressed (0x4CDC6C) */
uint8_t ow_input_any_move_pressed(const ow_player_ops *ops)
{
    uint8_t a = (uint8_t)call1(ops, 0x4F3BB0u, 0, 0, 0, 0);
    uint8_t b = (uint8_t)call1(ops, 0x4E6354u, 0, 0, 0, 0);
    uint8_t c = (uint8_t)call1(ops, 0x4F37F0u, 0, 0, 0, 0);
    return (uint8_t)(a | b | c);
}

/* 180b-6: kbd_turn_read (0x42C314) */
void ow_kbd_turn_read(uint8_t *p, uint8_t *kbd_scratch_648898,
                      const ow_player_ops *ops)
{
    uint8_t left = (uint8_t)p179_abs32((int32_t)(int8_t)p[0x49u]);
    uint8_t right = (uint8_t)p179_abs32((int32_t)(int8_t)p[0x4Au]);
    int32_t rate;

    kbd_scratch_648898[1] = left;
    kbd_scratch_648898[2] = right;
    kbd_scratch_648898[0] = (uint8_t)(right - left);

    rate = m177_rds32(p, 0xF4u) -
           ((m177_rds32(p, 0xF4u) * m177_rds32(p, 0x74u)) /
            m177_rds32(p, 0xCCu)) / 3;

    if (kbd_scratch_648898[1] != 0u && p[0x20u] == 0u) {
        int32_t v = call1(ops, 0x4C650Cu, m177_rds32(p, 0x84u),
                          -(int32_t)(int16_t)rate, 10, 0);
        m171_wr32(p, 0x84u, (uint32_t)v);
        if (p[0x21u] == 0u && p[0x1Fu] == 0u) {
            int32_t r;
            m171_wr32(p, 0x80u, 0u);
            r = call1(ops, 0x4C650Cu, (int32_t)m177_rds16(p, 0x262u),
                      0x31C, 10, 0);
            m177_wr16(p, 0x262u, (int16_t)r);
        }
    }
    if (kbd_scratch_648898[2] != 0u && p[0x20u] == 0u) {
        int32_t v = call1(ops, 0x4C650Cu, m177_rds32(p, 0x84u),
                          (int32_t)(int16_t)rate, 10, 0);
        m171_wr32(p, 0x84u, (uint32_t)v);
        if (p[0x21u] == 0u && p[0x1Fu] == 0u) {
            int32_t r;
            m171_wr32(p, 0x80u, 0u);
            r = call1(ops, 0x4C650Cu, (int32_t)m177_rds16(p, 0x262u),
                      -0x31C, 10, 0);
            m177_wr16(p, 0x262u, (int16_t)r);
        }
    }
}

/* 180b-7: kbd_walk_read (0x42CAE4) */
void ow_kbd_walk_read(uint8_t *p, uint8_t *kbd_scratch_648898,
                      const ow_player_ops *ops)
{
    uint8_t a = (uint8_t)p179_abs32((int32_t)(int8_t)p[0x47u]);
    uint8_t b = (uint8_t)p179_abs32((int32_t)(int8_t)p[0x48u]);

    kbd_scratch_648898[3] = a;
    kbd_scratch_648898[4] = b;
    kbd_scratch_648898[0] = (uint8_t)(a - b);

    if (p[0x20u] == 0u) {
        if (kbd_scratch_648898[3] != 0u && p[0x3Au] == 0u) {
            int32_t v = call1(ops, 0x4C650Cu, m177_rds32(p, 0x7Cu),
                              -m177_rds32(p, 0xECu), 10, 0);
            m171_wr32(p, 0x7Cu, (uint32_t)v);
        } else if (kbd_scratch_648898[4] != 0u) {
            int32_t v = call1(ops, 0x4C650Cu, m177_rds32(p, 0x7Cu),
                              m177_rds32(p, 0xECu), 10, 0);
            m171_wr32(p, 0x7Cu, (uint32_t)v);
        }
    }
}

/* 180b-8: kbd_pitch_read (0x42D094) */
void ow_kbd_pitch_read(uint8_t *p, uint8_t *kbd_scratch_648898)
{
    uint8_t a = (uint8_t)p179_abs32((int32_t)(int8_t)p[0x4Bu]);
    uint8_t b = (uint8_t)p179_abs32((int32_t)(int8_t)p[0x4Cu]);

    kbd_scratch_648898[1] = a;
    kbd_scratch_648898[2] = b;
    kbd_scratch_648898[0] = (uint8_t)(b - a);

    if (a != 0u) {
        int32_t v = m177_rds32(p, 0x80u) + m177_rds32(p, 0xD8u);
        int32_t lim = m177_rds32(p, 0xF0u);
        if (v > lim)
            v = lim;
        m171_wr32(p, 0x80u, (uint32_t)v);
    }
    if (kbd_scratch_648898[2] != 0u) {
        int32_t v = m177_rds32(p, 0x80u) - m177_rds32(p, 0xD8u);
        int32_t lim = -m177_rds32(p, 0xF0u);
        if (v < lim)
            v = lim;
        m171_wr32(p, 0x80u, (uint32_t)v);
    }
}

/* 180b-9: kbd_airborne_read (0x42DD84) */
void ow_kbd_airborne_read(uint8_t *p, uint8_t *kbd_scratch_648898,
                          const ow_player_ops *ops)
{
    uint8_t left = (uint8_t)p179_abs32((int32_t)(int8_t)p[0x43u]);
    uint8_t right = (uint8_t)p179_abs32((int32_t)(int8_t)p[0x44u]);

    kbd_scratch_648898[1] = left;
    kbd_scratch_648898[2] = right;
    kbd_scratch_648898[0] = (uint8_t)(right - left);

    if (left != 0u) {
        p[0x29u] = 0u;
        p[0x28u] = 1u;
        if (p[0x19u] != 0u) {
            int32_t v = call1(ops, 0x4C650Cu, m177_rds32(p, 0x84u),
                              -m177_rds32(p, 0xF4u), 10, 0);
            m171_wr32(p, 0x84u, (uint32_t)v);
            if ((int8_t)p[0x03u] != 10) {
                int32_t r = call1(ops, 0x4C650Cu,
                                  (int32_t)m177_rds16(p, 0x262u),
                                  0x1DD, 10, 0);
                m177_wr16(p, 0x262u, (int16_t)r);
            }
        } else {
            int32_t v = call1(ops, 0x4C650Cu, m177_rds32(p, 0x84u),
                              -m177_rds32(p, 0xE8u), 6, 0);
            m171_wr32(p, 0x84u, (uint32_t)v);
            if (m177_rds32(p, 0x74u) > m177_rds32(p, 0xBCu) &&
                (int8_t)p[0x03u] != 10) {
                int32_t r = call1(ops, 0x4C650Cu,
                                  (int32_t)m177_rds16(p, 0x262u),
                                  0x1DD, 10, 0);
                m177_wr16(p, 0x262u, (int16_t)r);
            }
        }
    } else {
        p[0x28u] = 0u;
    }

    if (kbd_scratch_648898[2] != 0u) {
        p[0x28u] = 0u;
        p[0x29u] = 1u;
        if (p[0x19u] != 0u) {
            int32_t v = call1(ops, 0x4C650Cu, m177_rds32(p, 0x84u),
                              m177_rds32(p, 0xF4u), 10, 0);
            m171_wr32(p, 0x84u, (uint32_t)v);
            if ((int8_t)p[0x03u] != 10) {
                int32_t r = call1(ops, 0x4C650Cu,
                                  (int32_t)m177_rds16(p, 0x262u),
                                  -0x1DD, 10, 0);
                m177_wr16(p, 0x262u, (int16_t)r);
            }
        } else {
            int32_t v = call1(ops, 0x4C650Cu, m177_rds32(p, 0x84u),
                              m177_rds32(p, 0xE8u), 6, 0);
            m171_wr32(p, 0x84u, (uint32_t)v);
            if (m177_rds32(p, 0x74u) > m177_rds32(p, 0xBCu) &&
                (int8_t)p[0x03u] != 10) {
                int32_t r = call1(ops, 0x4C650Cu,
                                  (int32_t)m177_rds16(p, 0x262u),
                                  -0x1DD, 10, 0);
                m177_wr16(p, 0x262u, (int16_t)r);
            }
        }
    } else {
        p[0x29u] = 0u;
    }
}

/* 180b-10: player_angles_integrate (0x42B9D4) */
void ow_player_angles_integrate(uint8_t *p, const ow_player_ops *ops)
{
    double dt_d;
    float sc;
    int k;
    int16_t ang_tmp[3];

    if ((double)ops->frame_dt_sec() > 10.0)
        dt_d = 10.0;
    else
        dt_d = (double)ops->frame_dt_sec();
    sc = (float)(dt_d * (1.0 / 3.0));

    if (p[0x07u] != 0u) {
        for (k = 0; k < 3; k++) {
            double df = (double)m177_rds32(p, 0x7Cu + (size_t)k * 4u) *
                        (double)sc * (double)0.015625f;
            int16_t step = (int16_t)(int32_t)df;
            int16_t cur = m177_rds16(p, 0x260u + (size_t)k * 2u);
            m177_wr16(p, 0x260u + (size_t)k * 2u,
                      (int16_t)(cur + ((int32_t)step >> 1)));
        }
    } else {
        for (k = 0; k < 3; k++) {
            double df = (double)m177_rds32(p, 0x7Cu + (size_t)k * 4u) *
                        (double)sc * (double)0.015625f;
            int16_t cur = m177_rds16(p, 0x260u + (size_t)k * 2u);
            m177_wr16(p, 0x260u + (size_t)k * 2u,
                      (int16_t)(int32_t)((double)cur + df));
        }
    }

    (void)call1(ops, 0x4C6324u, (int32_t)(uintptr_t)(p + 0x260u), 0, 0, 0);
    ang_tmp[0] = m177_rds16(p, 0x260u);
    ang_tmp[1] = m177_rds16(p, 0x262u);
    ang_tmp[2] = m177_rds16(p, 0x264u);
    (void)call1(ops, 0x4C5DB0u, (int32_t)(uintptr_t)ang_tmp,
                (int32_t)(uintptr_t)(p + 0x28Cu), 0, 0);
    (void)call1(ops, 0x4C5DB0u, (int32_t)(uintptr_t)(p + 0x270u),
                (int32_t)(uintptr_t)(p + 0x2BCu), 0, 0);
}

/* 180b-11: player_pos_integrate (0x42BBCC) */
void ow_player_pos_integrate(uint8_t *p, uint8_t *kbd_scratch_648898,
                             const ow_player_ops *ops)
{
    uint8_t *loc_d = kbd_scratch_648898 + 0x08u; /* 0x6488A0..A8 */
    uint8_t *wld_d = kbd_scratch_648898 + 0x14u; /* 0x6488AC..B4 */
    double dt_d;
    float sc;
    int k;

    if ((double)ops->frame_dt_sec() > 10.0)
        dt_d = 10.0;
    else
        dt_d = (double)ops->frame_dt_sec();
    sc = (float)(dt_d * (1.0 / 3.0));

    if (p[0x32u] != 0u) {
        int32_t dx = call1(ops, 0x4C650Cu, m177_rds32(p, 0x70u), 0, 40, 0) / 16;
        int32_t dy = call1(ops, 0x4C650Cu, m177_rds32(p, 0x74u), 0, 40, 0) / 16;
        int32_t dz = (int32_t)((double)m177_rds32(p, 0x78u) *
                               (double)sc * (double)0.0625f);
        m171_wr32(loc_d, 0u, (uint32_t)dx);
        m171_wr32(loc_d, 4u, (uint32_t)dy);
        m171_wr32(loc_d, 8u, (uint32_t)dz);
    } else if (p[0x07u] != 0u) {
        for (k = 0; k < 3; k++) {
            int32_t dv = (int32_t)((double)m177_rds32(p, 0x70u + (size_t)k * 4u) *
                                   (double)sc * (double)0.0625f);
            m171_wr32(loc_d, (size_t)k * 4u, (uint32_t)(dv >> 1));
        }
    } else {
        for (k = 0; k < 3; k++) {
            int32_t dv = (int32_t)((double)m177_rds32(p, 0x70u + (size_t)k * 4u) *
                                   (double)sc * (double)0.0625f);
            m171_wr32(loc_d, (size_t)k * 4u, (uint32_t)dv);
        }
    }

    (void)call1(ops, 0x4C6684u, (int32_t)(uintptr_t)(p + 0x2BCu),
                (int32_t)(uintptr_t)loc_d, (int32_t)(uintptr_t)wld_d, 0);
    for (k = 0; k < 3; k++) {
        int32_t cur = m177_rds32(p, 0x254u + (size_t)k * 4u);
        cur += m177_rds32(wld_d, (size_t)k * 4u);
        m171_wr32(p, 0x254u + (size_t)k * 4u, (uint32_t)cur);
    }
}

static void p180_anub05_fog_clip(uint32_t fog_bits, int32_t clip,
                                 const ow_player_ops *ops)
{
    const char *w = (const char *)(uintptr_t)(uint32_t)call1(
        ops, 0x4843D4u, 0, 0, 0, 0);
    if (p180_strcmp(w, "anub05") == 0) {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.stack[0] = (int32_t)fog_bits;
        (void)ops->call_regs(0x4E7EA8u, &a);
        (void)call1(ops, 0x4D4DECu, clip, 0, 0, 0);
    }
}

static void p180_accum_push(uint8_t *acc_vec, const int32_t *push_vec)
{
    int k;
    for (k = 0; k < 3; k++) {
        int32_t pv = push_vec[k];
        int32_t av = m177_rds32(acc_vec, (size_t)k * 4u);
        if (p179_abs32(pv) > p179_abs32(av)) {
            if (pv > 0 && av >= 0)
                m171_wr32(acc_vec, (size_t)k * 4u, (uint32_t)pv);
            else if (pv < 0 && av <= 0)
                m171_wr32(acc_vec, (size_t)k * 4u, (uint32_t)pv);
        }
    }
}

static void p180_slide_push_turn(uint8_t *p, uint8_t *hits, int32_t hit_idx,
                                 uint8_t *acc_vec, const ow_player_ops *ops)
{
    int16_t slide[3];
    int32_t push[3];
    (void)call1(ops, 0x4315CCu, (int32_t)(uintptr_t)p,
                (int32_t)(uintptr_t)(hits + (size_t)hit_idx * 0x20u + 0x08u),
                (int32_t)(uintptr_t)slide, 0);
    (void)call1(ops, 0x431734u, (int32_t)(uintptr_t)push,
                (int32_t)(uintptr_t)hits, hit_idx, 0);
    p180_accum_push(acc_vec, push);
    if (slide[0] > 0xDAC)
        p[0x0Eu] = 1u;
    if (p[0x43u] == 0u && p[0x44u] == 0u &&
        m177_rds32(p, 0x74u) >= m177_rds32(p, 0xBCu)) {
        int32_t yaw = call1(ops, 0x4C6404u, (int32_t)m177_rds16(p, 0x264u),
                            (int32_t)slide[1], 10, 0);
        m177_wr16(p, 0x264u, (int16_t)yaw);
    }
}

static void p180_play_snd_at(const ow_player_globals *g, uint32_t snd_id,
                             int set_flag1, const void *pos12,
                             const ow_player_ops *ops)
{
    uint8_t *pos_dst = g->snd_req_fa265c + 0xD4u; /* 0xFA2730 */
    memcpy(pos_dst, pos12, 12u);
    m171_wr32(g->snd_req_fa265c, 0x00u, snd_id);
    if (set_flag1)
        m171_wr32(g->snd_req_fa265c, 0x04u, 1u);
    m171_wr32(g->snd_req_fa265c, 0x28u, (uint32_t)(uintptr_t)pos_dst);
    (void)call1(ops, 0x4AE6B4u, 0, 0, 0, 0);
}

static void p180_deal_dmg(uint8_t *p, int32_t a1, int32_t dmg, int32_t hit_type,
                          const ow_player_ops *ops)
{
    int32_t slot = (int32_t)(int8_t)p[0];
    if ((uint8_t)call1(ops, 0x455578u, 0, 0, 0, 0) != 0u) {
        if (call1(ops, 0x4555F0u, 0, 0, 0, 0) == slot) {
            uint8_t *rec = (uint8_t *)(uintptr_t)(uint32_t)call1(
                ops, 0x47271Cu, slot, 0, 0, 0);
            ow_cb_args a;
            memset(&a, 0, sizeof a);
            a.eax = slot;
            a.edx = a1;
            a.ebx = dmg;
            a.ecx = hit_type;
            a.stack[0] = 0;
            a.stack[1] = 0x64;
            a.stack[2] = (int32_t)m177_rds16(rec, 0x38u);
            (void)ops->call_regs(0x472728u, &a);
            return;
        }
        {
            uint8_t *rec = (uint8_t *)(uintptr_t)(uint32_t)call1(
                ops, 0x47271Cu, slot, 0, 0, 0);
            ops->vcall08(rec, a1, dmg, hit_type, NULL);
            return;
        }
    }
    {
        uint8_t *rec = (uint8_t *)(uintptr_t)(uint32_t)call1(
            ops, 0x47271Cu, slot, 0, 0, 0);
        ops->vcall08(rec, a1, dmg, hit_type, NULL);
    }
}

/* 180b-12: player_physics_collide (0x42F8E0) */
void ow_player_physics_collide(uint8_t *p, const ow_player_globals *g,
                               const ow_player_ops *ops)
{
    uint8_t *ks = g->kbd_scratch_648898;
    uint8_t *pinch_vec = ks + 0x44u; /* 0x6488DC..E4 */
    uint8_t *fog_sv = ks + 0x50u;    /* 0x6488E8 */
    uint8_t *pinch_fl = ks + 0x51u;  /* 0x6488E9 */
    uint8_t *acc_vec = ks + 0x54u;   /* 0x6488EC..F4 */
    uint8_t *obj = (uint8_t *)(uintptr_t)m171_rd32(p, 0xF8u);
    uint8_t hits[0x184];
    uint8_t qres[0x54];
    int32_t slot = (int32_t)(int8_t)p[0];

    p[0x0Cu] = 0u;
    p[0x0Eu] = 0u;
    m171_wr32(acc_vec, 0u, 0u);
    m171_wr32(acc_vec, 4u, 0u);
    m171_wr32(acc_vec, 8u, 0u);
    *pinch_fl = 0u;
    memset(hits, 0, sizeof hits);
    memset(qres, 0, sizeof qres);

    /* Stage 1: world_point_query zone triggers */
    if (obj != NULL) {
        (void)call1(ops, 0x4E32A0u, (int32_t)(uintptr_t)(p + 0x254u),
                    (int32_t)(uintptr_t)qres, 0, 0);
        if (m171_rd32(qres, 0x00u) != 0u) {
            int32_t t0 = (int32_t)m177_rds16(qres, 0x04u);
            int32_t t1 = (int32_t)m177_rds16(qres, 0x0Cu);

            /* Water (0x1644) / acid (0x1648) */
            if (t0 == 0x1644 || t1 == 0x1644 || t0 == 0x1648 || t1 == 0x1648) {
                uint16_t cnt = (uint16_t)(m172_rd16(p, 0x62u) + 1u);
                m177_wr16(obj, 0x168u, 0x14);
                p[0x07u] = 1u;
                m177_wr16(p, 0x62u, (int16_t)cnt);
                if (cnt == 1u) {
                    int32_t sp[3];
                    sp[0] = m177_rds32(p, 0x254u);
                    sp[1] = m177_rds32(p, 0x258u);
                    sp[2] = m177_rds32(p, 0x25Cu) + 0x40;
                    (void)call1(ops, 0x433E28u, (int32_t)(uintptr_t)sp, 0, 0, 0);
                    p180_anub05_fog_clip(0x43160000u, 200, ops);
                }
                if ((t0 == 0x1648 || t1 == 0x1648) &&
                    call1(ops, 0x4C65D9u, 0, 0, 0, 0) < 0x800) {
                    p180_deal_dmg(p, 1, 1, 1, ops);
                }
            } else {
                if (p[0x07u] != 0u) {
                    int32_t sp[3];
                    sp[0] = m177_rds32(p, 0x254u);
                    sp[1] = m177_rds32(p, 0x258u);
                    sp[2] = m177_rds32(p, 0x25Cu) + 0x40;
                    (void)call1(ops, 0x433E28u, (int32_t)(uintptr_t)sp, 0, 0, 0);
                    p180_anub05_fog_clip(0x43960000u, 400, ops);
                }
                m177_wr16(obj, 0x168u, 0);
                p[0x07u] = 0u;
                m177_wr16(p, 0x62u, 0);
            }

            /* Fog zone (0x1645) */
            if (t0 == 0x1645 || t1 == 0x1645) {
                int8_t s3 = (int8_t)p[0x03u];
                if (s3 != 0x0F && s3 != 0x0A) {
                    m171_wr32(p, 0x388u, 1u);
                    *fog_sv = p[0x03u];
                    p[0x03u] = 0x0Fu;
                    p180_anub05_fog_clip(0x43960000u, 400, ops);
                }
            } else if ((int8_t)p[0x03u] == 0x0F) {
                m171_wr32(p, 0x388u, 2u);
                p[0x03u] = *fog_sv;
                p180_anub05_fog_clip(0x44AF0000u, 1500, ops);
            }

            /* Currents / wind (0x1649/4A/4B) & updraft (0x164C) */
            if (t0 == 0x1649 || t1 == 0x1649)
                m171_wr32(p, 0x78u, (uint32_t)(m177_rds32(p, 0x78u) - 0x10));
            if (t0 == 0x164A || t1 == 0x164A)
                m171_wr32(p, 0x78u, (uint32_t)(m177_rds32(p, 0x78u) - 0x20));
            if (t0 == 0x164B || t1 == 0x164B)
                m171_wr32(p, 0x78u, (uint32_t)(m177_rds32(p, 0x78u) - 0x30));
            if (t0 == 0x164C || t1 == 0x164C) {
                if (p[0x05u] != 0u) {
                    int32_t vz;
                    p[0x2Fu] = 1u;
                    vz = call1(ops, 0x4C650Cu, m177_rds32(p, 0x78u),
                               m177_rds32(p, 0xC8u), 10, 0);
                    m171_wr32(p, 0x78u, (uint32_t)vz);
                }
            } else {
                p[0x2Fu] = 0u;
            }

            /* Lava (0x1647) */
            if (t0 == 0x1647 || t1 == 0x1647) {
                if ((uint8_t)call1(ops, 0x455578u, 0, 0, 0, 0) != 0u &&
                    call1(ops, 0x4555F0u, 0, 0, 0, 0) == slot) {
                    uint8_t *rec = (uint8_t *)(uintptr_t)(uint32_t)call1(
                        ops, 0x47271Cu, slot, 0, 0, 0);
                    int32_t ht = (int32_t)(int16_t)(
                        ((int32_t)(int16_t)call1(ops, 0x4CC53Cu, 0, 0, 0, 0) / 4) + 1);
                    int32_t dm = (int32_t)(int16_t)(
                        ((int32_t)(int16_t)call1(ops, 0x4CC53Cu, 0, 0, 0, 0) / 2) + 1);
                    ow_cb_args a;
                    memset(&a, 0, sizeof a);
                    a.eax = slot;
                    a.edx = 0;
                    a.ebx = dm;
                    a.ecx = ht;
                    a.stack[0] = 0;
                    a.stack[1] = 0x64;
                    a.stack[2] = (int32_t)m177_rds16(rec, 0x38u);
                    (void)ops->call_regs(0x472728u, &a);
                } else {
                    uint8_t *rec = (uint8_t *)(uintptr_t)(uint32_t)call1(
                        ops, 0x47271Cu, slot, 0, 0, 0);
                    int32_t ht = (int32_t)(int16_t)(
                        ((int32_t)(int16_t)call1(ops, 0x4CC53Cu, 0, 0, 0, 0) / 4) + 1);
                    int32_t dm = (int32_t)(int16_t)(
                        ((int32_t)(int16_t)call1(ops, 0x4CC53Cu, 0, 0, 0, 0) / 2) + 1);
                    ops->vcall08(rec, 0, dm, ht, NULL);
                }
            }

            /* One-shot area triggers (0x164E / 0x164F) */
            if (t0 == 0x164E || t1 == 0x164E) {
                uint8_t *rec = (uint8_t *)(uintptr_t)(uint32_t)call1(
                    ops, 0x47271Cu, slot, 0, 0, 0);
                if (rec[0x4629u] == 0u) {
                    const uint8_t *w = (const uint8_t *)(uintptr_t)(uint32_t)call1(
                        ops, 0x4843D4u, 0, 0, 0, 0);
                    uint8_t ev[20];
                    memset(ev, 0, sizeof ev);
                    ev[0] = 1u;
                    m171_wr32(ev, 0x04u, (uint32_t)(int32_t)m177_rds16(w, 0x30B2u));
                    m171_wr32(ev, 0x08u, 5u);
                    m171_wr32(ev, 0x0Cu, 0x164Eu);
                    m171_wr32(ev, 0x10u, 0u);
                    (void)call1(ops, 0x485E2Cu, (int32_t)(uintptr_t)ev, 0, 0, 0);
                    rec = (uint8_t *)(uintptr_t)(uint32_t)call1(
                        ops, 0x47271Cu, slot, 0, 0, 0);
                    rec[0x4629u] = 1u;
                }
            }
            if (t0 == 0x164F || t1 == 0x164F) {
                uint8_t *rec = (uint8_t *)(uintptr_t)(uint32_t)call1(
                    ops, 0x47271Cu, slot, 0, 0, 0);
                if (rec[0x462Au] == 0u) {
                    const uint8_t *w = (const uint8_t *)(uintptr_t)(uint32_t)call1(
                        ops, 0x4843D4u, 0, 0, 0, 0);
                    uint8_t ev[20];
                    memset(ev, 0, sizeof ev);
                    ev[0] = 1u;
                    m171_wr32(ev, 0x04u, (uint32_t)(int32_t)m177_rds16(w, 0x30B2u));
                    m171_wr32(ev, 0x08u, 5u);
                    m171_wr32(ev, 0x0Cu, 0x164Fu);
                    m171_wr32(ev, 0x10u, 0u);
                    (void)call1(ops, 0x485E2Cu, (int32_t)(uintptr_t)ev, 0, 0, 0);
                    rec = (uint8_t *)(uintptr_t)(uint32_t)call1(
                        ops, 0x47271Cu, slot, 0, 0, 0);
                    rec[0x462Au] = 1u;
                }
            }

            /* Killzone (0x15E1) */
            if (t0 == 0x15E1 || t1 == 0x15E1) {
                p[0x33u] = 1u;
                p180_deal_dmg(p, 0, 500, 500, ops);
            }

            /* MP flag bases (0xC21 / 0xC22) */
            if (t0 == 0xC21 || t1 == 0xC21) {
                if ((uint8_t)call1(ops, 0x455578u, 0, 0, 0, 0) != 0u &&
                    call1(ops, 0x4555F0u, 0, 0, 0, 0) == slot) {
                    p[0x37u] = 1u;
                    (void)call1(ops, 0x456364u, 0, (int32_t)(uintptr_t)p, 0, 0);
                }
            } else {
                p[0x37u] = 0u;
            }
            if (t0 == 0xC22 || t1 == 0xC22) {
                if ((uint8_t)call1(ops, 0x455578u, 0, 0, 0, 0) != 0u &&
                    call1(ops, 0x4555F0u, 0, 0, 0, 0) == slot) {
                    p[0x38u] = 1u;
                    (void)call1(ops, 0x456364u, 1, (int32_t)(uintptr_t)p, 0, 0);
                }
            } else {
                p[0x38u] = 0u;
            }

            /* Switches (0x1B63, 0x1B69, 0x1B6B, 0x1B68) */
            if (t0 == 0x1B63 || t1 == 0x1B63) {
                int32_t sub = (int32_t)m177_rds16(qres, 0x06u);
                (void)call1(ops, 0x4232C4u, sub, 0, 0, 0);
            }
            if (t0 == 0x1B69 || t1 == 0x1B69) {
                int32_t sub = (int32_t)m177_rds16(qres, 0x06u);
                uint8_t sw_ok = 0u;
                uint8_t *rec;
                p[0x1Bu] = 1u;
                rec = (uint8_t *)(uintptr_t)(uint32_t)call1(
                    ops, 0x47271Cu, slot, 0, 0, 0);
                if (rec[0x4628u] == 0u) {
                    char msg[0x80];
                    ow_cb_args a;
                    memset(&a, 0, sizeof a);
                    a.stack[0] = (int32_t)(uintptr_t)g->str_handle_12b20f8;
                    a.stack[1] = 0xB4;
                    a.stack[2] = (int32_t)(uintptr_t)msg;
                    a.stack[3] = 0x80;
                    (void)ops->call_regs(0x4D9BB4u, &a);
                    rec = (uint8_t *)(uintptr_t)(uint32_t)call1(
                        ops, 0x47271Cu, slot, 0, 0, 0);
                    (void)call1(ops, 0x4740E4u, (int32_t)(uintptr_t)rec,
                                (int32_t)(uintptr_t)msg, 0, 0);
                    if (p[0x1Bu] != 0u && p[0x1Cu] == 0u) {
                        const void *dpos = (const void *)(uintptr_t)(uint32_t)call1(
                            ops, 0x4AF264u, (int32_t)(*g->sound_obj_a045a4),
                            sub, 0, 0);
                        if (dpos != NULL)
                            p180_play_snd_at(g, 0x67u, 0, dpos, ops);
                    }
                } else {
                    sw_ok = (uint8_t)call1(ops, 0x4232C4u, sub, 0, 0, 0);
                }
                if (sw_ok != 0u) {
                    const void *dpos = (const void *)(uintptr_t)(uint32_t)call1(
                        ops, 0x4AF264u, (int32_t)(*g->sound_obj_a045a4),
                        sub, 0, 0);
                    if (dpos != NULL)
                        p180_play_snd_at(g, 0x5Au, 0, dpos, ops);
                }
            }
            if (t0 == 0x1B6B || t1 == 0x1B6B)
                (void)call1(ops, 0x423484u, 3, 0, 0, 0);
            if (t0 == 0x1B68 || t1 == 0x1B68) {
                int32_t dt = (int32_t)(int16_t)call1(ops, 0x4CC53Cu, 0, 0, 0, 0);
                (void)call1(ops, 0x423768u, dt, 0, 0, 0);
                p180_play_snd_at(g, 0x88u, 1, g->switch_pos_f8c2b8, ops);
            }
        } else {
            /* qres.count == 0: exit water & fog cleanup */
            if (p[0x07u] != 0u) {
                int32_t sp[3];
                sp[0] = m177_rds32(p, 0x254u);
                sp[1] = m177_rds32(p, 0x258u);
                sp[2] = m177_rds32(p, 0x25Cu) + 0x40;
                (void)call1(ops, 0x433E28u, (int32_t)(uintptr_t)sp, 0, 0, 0);
                p180_anub05_fog_clip(0x43960000u, 400, ops);
            }
            m177_wr16(obj, 0x168u, 0);
            p[0x07u] = 0u;
            m177_wr16(p, 0x62u, 0);
            p[0x2Fu] = 0u;
            p[0x37u] = 0u;
            p[0x38u] = 0u;
            if ((int8_t)p[0x03u] == 0x0F) {
                m171_wr32(p, 0x388u, 2u);
                p[0x03u] = *fog_sv;
                p180_anub05_fog_clip(0x44AF0000u, 1500, ops);
            }
        }
    }

    /* Stage 2: part_collide_world */
    if (obj != NULL) {
        int32_t rot[9];
        ow_cb_args a;
        memcpy(obj + 0xECu, p + 0x254u, 12u);
        (void)call1(ops, 0x4C5DB0u, (int32_t)(uintptr_t)(p + 0x284u),
                    (int32_t)(uintptr_t)rot, 0, 0);
        m171_wr32(p, 0x280u, (uint32_t)(m177_rds32(p, 0x280u) +
                  (p[0x19u] != 0u ? 0x40 : 0x20)));
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)obj;
        a.edx = (int32_t)(uintptr_t)hits;
        a.ebx = 1;
        a.ecx = (int32_t)(uintptr_t)rot;
        a.stack[0] = (int32_t)(uintptr_t)(p + 0x278u);
        (void)ops->call_regs(0x4EAFF0u, &a);
    }

    /* Stage 3: MP flag/ball & item/dead-glider scans */
    if ((uint8_t)call1(ops, 0x455578u, 0, 0, 0, 0) != 0u &&
        call1(ops, 0x4555F0u, 0, 0, 0, 0) == slot &&
        p[0x32u] == 0u) {
        if (call1(ops, 0x4556F8u, 0, 0, 0, 0) == 4) {
            int k;
            for (k = 0; k < 5; k++) {
                if (m171_rd32(hits, (size_t)k * 0x20u + 0x04u) != 0u &&
                    m177_rds16(hits, (size_t)k * 0x20u + 0x22u) == 0xAFA) {
                    (void)call1(ops, 0x455D80u, 0, (int32_t)(uintptr_t)p, 0, 0);
                    break;
                }
            }
            for (k = 0; k < 5; k++) {
                if (m171_rd32(hits, (size_t)k * 0x20u + 0x04u) != 0u &&
                    m177_rds16(hits, (size_t)k * 0x20u + 0x22u) == 0xAFB) {
                    if (call1(ops, 0x4556F8u, 0, 0, 0, 0) == 4)
                        (void)call1(ops, 0x455D80u, 1, (int32_t)(uintptr_t)p, 0, 0);
                    break;
                }
            }
        }
        if (call1(ops, 0x4556F8u, 0, 0, 0, 0) == 2) {
            int k;
            for (k = 0; k < 5; k++) {
                if (m171_rd32(hits, (size_t)k * 0x20u + 0x04u) != 0u &&
                    m177_rds16(hits, (size_t)k * 0x20u + 0x22u) == 0xAF2) {
                    (void)call1(ops, 0x456C84u, (int32_t)(uintptr_t)p, 0, 0, 0);
                    break;
                }
            }
        }
    }

    {
        int k;
        for (k = 0; k < 6; k++) {
            int32_t tag;
            if (m171_rd32(hits, (size_t)k * 0x20u + 0x04u) == 0u)
                continue;
            tag = (int32_t)m177_rds16(hits, (size_t)k * 0x20u + 0x22u);
            if (tag >= 0x9C4 && tag < 0xBB8) {
                int32_t sub = (int32_t)m177_rds16(hits, (size_t)k * 0x20u + 0x20u);
                int32_t rec = call1(ops, 0x47271Cu, slot, 0, 0, 0);
                (void)call1(ops, 0x473B9Cu, rec, tag, sub, 0);
                return;
            }
            if (tag == 0x1B65)
                (void)call1(ops, 0x474C3Cu, slot, 0, 0, 0);
            if (p[0x32u] != 0u && p[0x05u] != 0u) {
                p180_slide_push_turn(p, hits, k, acc_vec, ops);
                m171_wr32(p, 0x70u, 0u);
                m171_wr32(p, 0x74u, 0u);
                m171_wr32(p, 0x78u, 0u);
                m171_wr32(p, 0x7Cu, 0u);
                m171_wr32(p, 0x80u, 0u);
                m171_wr32(p, 0x84u, 0u);
                if (call1(ops, 0x4C65D9u, 0, 0, 0, 0) < 0x1F40) {
                    int odd = call1(ops, 0x4C65D9u, 0, 0, 0, 0) & 1;
                    int32_t jpos;
                    jpos = call1(ops, 0x427C28u, (int32_t)(uintptr_t)(p + 0x254u),
                                 0x64, 0x64, 0x12C);
                    (void)call1(ops, 0x431EC8u, jpos, odd ? 0x300 : 0x480, 2, 0x12C);
                    jpos = call1(ops, 0x427C28u, (int32_t)(uintptr_t)(p + 0x254u),
                                 0x64, 0x64, 0x12C);
                    (void)call1(ops, 0x431E0Cu, jpos,
                                (int32_t)(uintptr_t)g->debris_vel_527b74,
                                odd ? 0x180 : 0x240, 0x0D);
                }
                return;
            }
        }
    }

    /* Stage 4: normal filtering, pinch checks, bounceback, hit resolution */
    if (m171_rd32(hits, 0x04u) != 0u && m177_rds32(hits, 0x10u) <= 0)
        m171_wr32(hits, 0x04u, 0u);
    if (p[0x05u] == 0u) {
        if (m171_rd32(hits, 0x64u) != 0u && m177_rds32(hits, 0x70u) < -0x800)
            m171_wr32(hits, 0x64u, 0u);
        if (m171_rd32(hits, 0x24u) != 0u && m177_rds32(hits, 0x30u) < -0x800)
            m171_wr32(hits, 0x24u, 0u);
        if (m171_rd32(hits, 0x44u) != 0u && m177_rds32(hits, 0x50u) < -0x800)
            m171_wr32(hits, 0x44u, 0u);
    }
    if (m171_rd32(hits, 0x84u) != 0u && m177_rds32(hits, 0x90u) > 0)
        m171_wr32(hits, 0x84u, 0u);

    /* Pinch checks */
    if (m171_rd32(hits, 0x04u) != 0u && m171_rd32(hits, 0x84u) != 0u &&
        (p179_abs32(m177_rds32(hits, 0x08u) - m177_rds32(hits, 0x88u)) > 0xC00 ||
         p179_abs32(m177_rds32(hits, 0x0Cu) - m177_rds32(hits, 0x8Cu)) > 0xC00) &&
        m177_rds32(hits, 0x10u) > 0) {
        m171_wr32(pinch_vec, 0u, (uint32_t)((m177_rds32(hits, 0x08u) + m177_rds32(hits, 0x88u)) >> 2));
        m171_wr32(pinch_vec, 4u, (uint32_t)((m177_rds32(hits, 0x0Cu) + m177_rds32(hits, 0x8Cu)) >> 2));
        *pinch_fl = 1u;
    }
    if (m171_rd32(hits, 0x24u) != 0u && m171_rd32(hits, 0x64u) != 0u &&
        m171_rd32(hits, 0x44u) == 0u &&
        (p179_abs32(m177_rds32(hits, 0x28u) - m177_rds32(hits, 0x68u)) > 0xC00 ||
         (p179_abs32(m177_rds32(hits, 0x2Cu) - m177_rds32(hits, 0x6Cu)) > 0xC00 &&
          m177_rds32(hits, 0x70u) > -0x800))) {
        m171_wr32(pinch_vec, 0u, (uint32_t)((m177_rds32(hits, 0x28u) + m177_rds32(hits, 0x68u)) >> 2));
        m171_wr32(pinch_vec, 4u, (uint32_t)((m177_rds32(hits, 0x2Cu) + m177_rds32(hits, 0x6Cu)) >> 2));
        *pinch_fl = 1u;
    }
    if (m171_rd32(hits, 0x44u) != 0u && m171_rd32(hits, 0x64u) != 0u &&
        m171_rd32(hits, 0x24u) == 0u &&
        (p179_abs32(m177_rds32(hits, 0x48u) - m177_rds32(hits, 0x68u)) > 0xC00 ||
         (p179_abs32(m177_rds32(hits, 0x4Cu) - m177_rds32(hits, 0x6Cu)) > 0xC00 &&
          m177_rds32(hits, 0x70u) > -0x800))) {
        m171_wr32(pinch_vec, 0u, (uint32_t)((m177_rds32(hits, 0x48u) + m177_rds32(hits, 0x68u)) >> 2));
        m171_wr32(pinch_vec, 4u, (uint32_t)((m177_rds32(hits, 0x4Cu) + m177_rds32(hits, 0x6Cu)) >> 2));
        *pinch_fl = 1u;
    }
    if (m171_rd32(hits, 0x44u) != 0u && m171_rd32(hits, 0x24u) != 0u) {
        m171_wr32(pinch_vec, 0u, (uint32_t)((m177_rds32(hits, 0x48u) + m177_rds32(hits, 0x28u)) >> 2));
        m171_wr32(pinch_vec, 4u, (uint32_t)((m177_rds32(hits, 0x4Cu) + m177_rds32(hits, 0x2Cu)) >> 2));
        *pinch_fl = 1u;
    }

    /* Bounceback flags */
    if (m171_rd32(hits, 0x04u) != 0u && (p[0x14u] != 0u || p[0x16u] != 0u)) {
        int32_t vy = m177_rds32(p, 0x74u);
        if (vy >= 0 && m177_rds32(hits, 0x10u) > 0) {
            int32_t nv = -(vy >> 1);
            if (nv >= -0x400)
                nv = -0x400;
            m171_wr32(p, 0x74u, (uint32_t)nv);
        }
        *pinch_fl = 1u;
    }
    if (m171_rd32(hits, 0x24u) != 0u && (p[0x10u] != 0u || p[0x12u] != 0u)) {
        int32_t vy = m177_rds32(p, 0x74u);
        if (vy >= 0) {
            int32_t nv = -(vy >> 1);
            if (nv >= -0x400)
                nv = -0x400;
            m171_wr32(p, 0x74u, (uint32_t)nv);
        }
        *pinch_fl = 1u;
    }
    if (m171_rd32(hits, 0x44u) != 0u && (p[0x0Fu] != 0u || p[0x11u] != 0u)) {
        int32_t vy = m177_rds32(p, 0x74u);
        if (vy >= 0) {
            int32_t nv = -(vy >> 1);
            if (nv >= -0x400)
                nv = -0x400;
            m171_wr32(p, 0x74u, (uint32_t)nv);
        }
        *pinch_fl = 1u;
    }
    p[0x15u] = p[0x13u]; p[0x13u] = 0u;
    p[0x16u] = p[0x14u]; p[0x14u] = 0u;
    p[0x11u] = p[0x0Fu]; p[0x0Fu] = 0u;
    p[0x12u] = p[0x10u]; p[0x10u] = 0u;

    /* Resolve hit 0 (front), hit 3 (back), hit 1 (left), hit 2 (right) */
    if (m171_rd32(hits, 0x04u) != 0u) {
        p[0x0Cu] = 1u;
        m177_wr16(p, 0x4Eu, (int16_t)(m177_rds16(p, 0x4Eu) + 1));
        p[0x13u] = 1u;
        p180_slide_push_turn(p, hits, 0, acc_vec, ops);
        if (p[0x19u] != 0u && m177_rds32(p, 0x78u) > 0 && m177_rds32(hits, 0x10u) > 0x555)
            m171_wr32(p, 0x78u, (uint32_t)(-m177_rds32(p, 0x78u)));
        if (p[0x05u] != 0u && m177_rds32(hits, 0x10u) > 0x555) {
            m171_wr32(p, 0x7Cu, 0xB40u);
            m171_wr32(p, 0x9Cu, (uint32_t)(-m177_rds32(p, 0xBCu)));
        }
        m177_wr16(p, 0x50u, 0);
    }
    if (m171_rd32(hits, 0x64u) != 0u) {
        p[0x0Cu] = 1u;
        m177_wr16(p, 0x4Eu, (int16_t)(m177_rds16(p, 0x4Eu) + 1));
        p180_slide_push_turn(p, hits, 3, acc_vec, ops);
        if (p[0x05u] != 0u) {
            int32_t nz = m177_rds32(hits, 0x70u);
            if (nz < -0x71)
                m171_wr32(p, 0x7Cu, (uint32_t)(-0xB40));
            else if (nz > 0x71)
                m171_wr32(p, 0x7Cu, 0xB40u);
        }
        m177_wr16(p, 0x50u, 0);
    }
    if (m171_rd32(hits, 0x24u) != 0u) {
        p[0x0Cu] = 1u;
        m177_wr16(p, 0x4Eu, (int16_t)(m177_rds16(p, 0x4Eu) + 1));
        p[0x0Fu] = 1u;
        p180_slide_push_turn(p, hits, 1, acc_vec, ops);
        if (p[0x19u] != 0u)
            m171_wr32(p, 0x70u, m171_rd32(p, 0xBCu));
        m177_wr16(p, 0x50u, 0);
    }
    if (m171_rd32(hits, 0x44u) != 0u) {
        p[0x0Cu] = 1u;
        m177_wr16(p, 0x4Eu, (int16_t)(m177_rds16(p, 0x4Eu) + 1));
        p[0x10u] = 1u;
        p180_slide_push_turn(p, hits, 2, acc_vec, ops);
        if (p[0x19u] != 0u)
            m171_wr32(p, 0x70u, (uint32_t)(-m177_rds32(p, 0xBCu)));
        m177_wr16(p, 0x50u, 0);
    }

    /* Stage 5: apply accumulated push, ground raycast & terrain, floor hit 4, glider crash */
    if (p[0x0Cu] != 0u) {
        int k;
        for (k = 0; k < 3; k++) {
            int32_t av = m177_rds32(acc_vec, (size_t)k * 4u);
            m171_wr32(p, 0x254u + (size_t)k * 4u,
                      (uint32_t)(m177_rds32(p, 0x254u + (size_t)k * 4u) + av));
            m171_wr32(p, 0x94u + (size_t)k * 4u, (uint32_t)(av >> 8));
        }
    }

    {
        int32_t p_lo[3], p_hi[3];
        ow_cb_args a;
        const uint8_t *ray;
        int32_t tz;

        p_lo[0] = m177_rds32(p, 0x254u);
        p_lo[1] = m177_rds32(p, 0x258u);
        p_lo[2] = m177_rds32(p, 0x25Cu) - 0x280;

        if (m177_rds32(p, 0x78u) <= 0 && m171_rd32(hits, 0x04u) == 0u) {
            int32_t z = m177_rds32(p, 0x25Cu) + 0x60;
            if (m177_rds32(p, 0x78u) <= -0x750)
                z += 0x100;
            m171_wr32(p, 0x25Cu, (uint32_t)z);
        }

        p_hi[0] = m177_rds32(p, 0x254u);
        p_hi[1] = m177_rds32(p, 0x258u);
        p_hi[2] = m177_rds32(p, 0x25Cu) + 0x40;

        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(int8_t)p[0x01u];
        a.edx = 0;
        a.ebx = (int32_t)(uintptr_t)p_hi;
        a.ecx = (int32_t)(uintptr_t)p_lo;
        a.stack[0] = 0;
        a.stack[1] = 0;
        ray = (const uint8_t *)(uintptr_t)(uint32_t)ops->call_regs(0x4C8F38u, &a);
        if (m171_rd32(ray, 0x00u) != 0u) {
            if (m177_rds32(ray, 0x1Cu) < -0x800) {
                m171_wr32(p, 0x2F0u, m171_rd32(ray, 0x2Cu));
            } else {
                m171_wr32(p, 0x2F0u, 0xFFFB1E00u);
                if (m171_rd32(hits, 0x84u) != 0u) {
                    m171_wr32(p, 0x94u, (uint32_t)(-(m177_rds32(ray, 0x14u) >> 7)));
                    m171_wr32(p, 0x98u, (uint32_t)(-(m177_rds32(ray, 0x18u) >> 7)));
                }
            }
        } else {
            m171_wr32(p, 0x2F0u, 0xFFFB1E00u);
        }

        tz = call1(ops, 0x4EBFB4u, (int32_t)(uintptr_t)(p + 0x398u),
                   (int32_t)(uintptr_t)(p + 0x254u), 0, 0);

        if (m177_rds32(p, 0x78u) <= 0 && m171_rd32(hits, 0x04u) == 0u) {
            int32_t z = m177_rds32(p, 0x25Cu) - 0x60;
            if (m177_rds32(p, 0x78u) <= -0x750)
                z -= 0x100;
            m171_wr32(p, 0x25Cu, (uint32_t)z);
        }

        if (p[0x3BCu] != 0u && tz > m177_rds32(p, 0x2F0u) &&
            m177_rds16(p, 0x3C2u) < -0x800) {
            m171_wr32(p, 0x2F0u, (uint32_t)tz);
        }
        m171_wr32(p, 0x2ECu,
                  (uint32_t)(m177_rds32(p, 0x25Cu) - m177_rds32(p, 0x2F0u) - 0x60));
    }

    /* Floor hit 4 */
    if (m171_rd32(hits, 0x84u) != 0u) {
        int16_t slide[3];
        int32_t push4[3];
        p[0x0Cu] = 1u;
        m177_wr16(p, 0x4Eu, (int16_t)(m177_rds16(p, 0x4Eu) + 1));
        p[0x14u] = 1u;
        (void)call1(ops, 0x4315CCu, (int32_t)(uintptr_t)p,
                    (int32_t)(uintptr_t)(hits + 0x88u),
                    (int32_t)(uintptr_t)slide, 0);
        (void)call1(ops, 0x431734u, (int32_t)(uintptr_t)push4,
                    (int32_t)(uintptr_t)hits, 4, 0);
        if (m177_rds32(hits, 0x90u) < -0x800 &&
            m177_rds32(p, 0x2F0u) > m177_rds32(p, 0x25Cu) &&
            m177_rds32(p, 0x78u) <= 0) {
            m171_wr32(p, 0x25Cu, (uint32_t)(m177_rds32(p, 0x2F0u) + 0x60));
            m171_wr32(p, 0x2ECu, 0u);
            if (p[0x19u] != 0u) {
                int32_t vz = m177_rds32(p, 0x78u);
                p[0x1Du] = 1u;
                if (vz < -1504)
                    p[0x39u] = (uint8_t)(-((vz * 100 / 235) / 16));
            }
            p[0x19u] = 0u;
        } else if (m177_rds32(p, 0x2F0u) < m177_rds32(p, 0x25Cu)) {
            int k;
            for (k = 0; k < 3; k++) {
                m171_wr32(p, 0x254u + (size_t)k * 4u,
                          (uint32_t)(m177_rds32(p, 0x254u + (size_t)k * 4u) + push4[k]));
            }
        }
        /* Original quirk at 0x43134A: reads hits[3].nz ([esp+0x70]) for glider pitch */
        if (p[0x05u] != 0u) {
            int32_t nz3 = m177_rds32(hits, 0x70u);
            if (nz3 < -0x71)
                m171_wr32(p, 0x7Cu, (uint32_t)(-0xB40));
            else if (nz3 > 0x71)
                m171_wr32(p, 0x7Cu, 0xB40u);
        }
        m177_wr16(p, 0x50u, 0);
    }

    if (*pinch_fl != 0u) {
        m171_wr32(p, 0x94u, (uint32_t)(-(m177_rds32(pinch_vec, 0u) >> 8)));
        m171_wr32(p, 0x98u, (uint32_t)(-(m177_rds32(pinch_vec, 4u) >> 8)));
        m171_wr32(p, 0x9Cu, (uint32_t)(-(m177_rds32(pinch_vec, 8u) >> 8)));
    }

    {
        int k;
        for (k = 0; k < 3; k++) {
            int32_t imp = m177_rds32(p, 0x94u + (size_t)k * 4u);
            m171_wr32(p, 0x254u + (size_t)k * 4u,
                      (uint32_t)(m177_rds32(p, 0x254u + (size_t)k * 4u) + imp));
        }
        for (k = 0; k < 3; k++) {
            int32_t imp = call1(ops, 0x4C650Cu,
                                m177_rds32(p, 0x94u + (size_t)k * 4u), 0, 10, 0);
            m171_wr32(p, 0x94u + (size_t)k * 4u, (uint32_t)imp);
        }
    }

    if (p[0x0Eu] != 0u && p[0x05u] != 0u) {
        const uint8_t *rec;
        uint32_t snd2;
        int32_t body;
        p180_deal_dmg(p, 0, 20, 1, ops);
        (void)call1(ops, 0x431EC8u, (int32_t)(uintptr_t)(p + 0x254u),
                    0x200, 2, 1);
        p180_play_snd_at(g, 0x4Fu, 0, p + 0x254u, ops);
        rec = (const uint8_t *)(uintptr_t)(uint32_t)call1(
            ops, 0x47271Cu, slot, 0, 0, 0);
        snd2 = (uint32_t)(0x30 + ((int8_t)rec[0x46u] == 0 ? 1 : 0));
        p180_play_snd_at(g, snd2, 0, p + 0x254u, ops);
        m177_wr16(p, 0x260u, 0);
        m177_wr16(p, 0x262u, 0);
        m171_wr32(p, 0x7Cu, 0u);
        m171_wr32(p, 0x80u, 0u);
        m171_wr32(p, 0x84u, 0u);
        p[0x21u] = 0u;
        p[0x20u] = 0u;
        p[0x1Fu] = 0u;
        p[0x2Bu] = 0u;
        p[0x2Cu] = 0u;
        (void)call1(ops, 0x435E54u, slot, 0, 0, 0);
        body = call1(ops, 0x46E4C0u, slot, 0, 0, 0);
        (void)call1(ops, 0x431A60u, body, 0, 0, 0);
    }

    if (p[0x0Cu] == 0u)
        memcpy(p + 0x2F4u, p + 0x254u, 12u);
}

static int p180_test_halfspaces(uint8_t nplanes, const uint8_t *m1,
                                const int32_t *pos, const ow_player_ops *ops)
{
    /* m1: 3x3 mat (+0x00..0x23), d1: 3xi32 (+0x24..0x2F),
     * m2: 3x3 mat (+0x30..0x53), d2: 3xi32 (+0x54..0x5F) */
    int32_t t[3];
    (void)call1(ops, 0x4C6610u, (int32_t)(uintptr_t)m1,
                (int32_t)(uintptr_t)pos, (int32_t)(uintptr_t)t, 0);
    if (t[0] + m177_rds32(m1, 0x24u) <= 0) return 0;
    if (t[1] + m177_rds32(m1, 0x28u) <= 0) return 0;
    if (t[2] + m177_rds32(m1, 0x2Cu) <= 0) return 0;
    if (nplanes <= 3u) return 1;
    (void)call1(ops, 0x4C6610u, (int32_t)(uintptr_t)(m1 + 0x30u),
                (int32_t)(uintptr_t)pos, (int32_t)(uintptr_t)t, 0);
    if (t[0] + m177_rds32(m1, 0x54u) <= 0) return 0;
    if (nplanes <= 4u) return 1;
    if (t[1] + m177_rds32(m1, 0x58u) <= 0) return 0;
    if (nplanes <= 5u) return 1;
    if (t[2] + m177_rds32(m1, 0x5Cu) <= 0) return 0;
    return 1;
}

static void p180_wpq_push(const ow_player_globals *g, uint32_t node_ptr,
                          const int32_t *pos, uint32_t tag, uint32_t sub,
                          int32_t scale)
{
    int32_t sp = *g->wpq_sp_12d736c;
    uint8_t *dst = (*g->wpq_stack_52d28c) + (size_t)sp * 0x1Cu;
    m171_wr32(dst, 0x00u, node_ptr);
    m171_wr32(dst, 0x04u, (uint32_t)pos[0]);
    m171_wr32(dst, 0x08u, (uint32_t)pos[1]);
    m171_wr32(dst, 0x0Cu, (uint32_t)pos[2]);
    m171_wr32(dst, 0x10u, tag);
    m171_wr32(dst, 0x14u, sub);
    m171_wr32(dst, 0x18u, (uint32_t)scale);
    if (sp < 0xC8)
        *g->wpq_sp_12d736c = sp + 1;
}

/* 180b-13: world_point_query (0x4E32A0) */
void ow_world_point_query(const int32_t *pos, uint8_t *out,
                          const ow_player_globals *g,
                          const ow_player_ops *ops)
{
    const uint8_t *root_obj = *g->world_root_12d7368;
    uint32_t root_node;
    int32_t root_scale;
    int32_t stop = 0;

    m171_wr32(out, 0x00u, 0u);
    if (root_obj == NULL)
        return;
    root_node = m171_rd32(root_obj, 0x160u);
    if (root_node == 0u)
        return;

    *g->wpq_sp_12d736c = 0;
    root_scale = call1(ops, 0x4DF86Cu, 0, 0, 0, 0);
    p180_wpq_push(g, root_node, pos, 0u, 0u, root_scale);

    while (stop == 0) {
        int32_t sp = *g->wpq_sp_12d736c - 1;
        uint8_t *frame;
        const uint8_t *n;
        int32_t cur_pos[3];
        uint32_t cur_tag, cur_sub;
        int32_t cur_scale;
        uint8_t op;

        *g->wpq_sp_12d736c = sp;
        if (sp < 0)
            break;
        frame = (*g->wpq_stack_52d28c) + (size_t)sp * 0x1Cu;
        n = (const uint8_t *)(uintptr_t)m171_rd32(frame, 0x00u);
        cur_pos[0] = m177_rds32(frame, 0x04u);
        cur_pos[1] = m177_rds32(frame, 0x08u);
        cur_pos[2] = m177_rds32(frame, 0x0Cu);
        cur_tag = m171_rd32(frame, 0x10u);
        cur_sub = m171_rd32(frame, 0x14u);
        cur_scale = m177_rds32(frame, 0x18u);

        op = n[0];
        if (op == 1u) {
            int32_t r;
            uint32_t nt, ns;
            int i, cnt;
            if ((n[0x15u] & 1u) != 0u)
                continue;
            r = m177_rds32(n, 0x10u);
            if (r <= 0xB504) {
                int32_t dx = m177_rds32(n, 0x04u) - cur_pos[0];
                int32_t dy = m177_rds32(n, 0x08u) - cur_pos[1];
                int32_t dz = m177_rds32(n, 0x0Cu) - cur_pos[2];
                int32_t d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < 0 || d2 >= r * r)
                    continue;
            }
            if (m172_rd16(n, 0x02u) != 0u) {
                nt = (uint32_t)m172_rd16(n, 0x02u);
                ns = (uint32_t)m172_rd16(n, 0x16u);
            } else {
                nt = cur_tag;
                ns = cur_sub;
            }
            cnt = (int)n[0x14u];
            for (i = 0; i < cnt; i++) {
                p180_wpq_push(g, m171_rd32(n, 0x18u + (size_t)i * 4u),
                              cur_pos, nt, ns, cur_scale);
            }
        } else if (op == 2u) {
            uint8_t sh = (uint8_t)(cur_scale & 0xFF);
            int32_t dx = (m177_rds32(n, 0x04u) - cur_pos[0]) >> sh;
            int32_t dy = (m177_rds32(n, 0x08u) - cur_pos[1]) >> sh;
            int32_t dz = (m177_rds32(n, 0x0Cu) - cur_pos[2]) >> sh;
            uint32_t d2 = (uint32_t)(dx * dx + dy * dy + dz * dz);
            int32_t i, cnt = m177_rds32(n, 0x10u);
            for (i = 0; i < cnt; i++) {
                const uint8_t *e = (const uint8_t *)(uintptr_t)m171_rd32(
                    n, 0x14u + (size_t)i * 4u);
                if (d2 >= m171_rd32(e, 0x04u) && d2 < m171_rd32(e, 0x00u)) {
                    p180_wpq_push(g, m171_rd32(e, 0x08u),
                                  cur_pos, cur_tag, cur_sub, cur_scale);
                    break;
                }
            }
        } else if (op == 3u) {
            uint32_t nt, ns;
            if (m172_rd16(n, 0x02u) != 0u) {
                nt = (uint32_t)m172_rd16(n, 0x02u);
                ns = (uint32_t)n[0x04u];
            } else {
                nt = cur_tag;
                ns = cur_sub;
            }
            p180_wpq_push(g, m171_rd32(n, 0x20u + (size_t)n[0x0Cu] * 4u),
                          cur_pos, nt, ns, cur_scale);
        } else if (op == 4u) {
            uint32_t nt, ns;
            int i, cnt;
            if ((n[0x13u] & 1u) != 0u)
                continue;
            cur_pos[0] -= m177_rds32(n, 0x04u);
            cur_pos[1] -= m177_rds32(n, 0x08u);
            cur_pos[2] -= m177_rds32(n, 0x0Cu);
            m171_wr32(frame, 0x04u, (uint32_t)cur_pos[0]);
            m171_wr32(frame, 0x08u, (uint32_t)cur_pos[1]);
            m171_wr32(frame, 0x0Cu, (uint32_t)cur_pos[2]);
            if (m172_rd16(n, 0x02u) != 0u) {
                nt = (uint32_t)m172_rd16(n, 0x02u);
                ns = (uint32_t)m172_rd16(n, 0x10u);
            } else {
                nt = cur_tag;
                ns = cur_sub;
            }
            cnt = (int)n[0x12u];
            for (i = 0; i < cnt; i++) {
                p180_wpq_push(g, m171_rd32(n, 0x14u + (size_t)i * 4u),
                              cur_pos, nt, ns, cur_scale);
            }
        } else if (op == 5u) {
            int32_t rel[3];
            uint32_t nt, ns;
            int i, cnt;
            if ((n[0x37u] & 1u) != 0u)
                continue;
            rel[0] = cur_pos[0] - m177_rds32(n, 0x28u);
            rel[1] = cur_pos[1] - m177_rds32(n, 0x2Cu);
            rel[2] = cur_pos[2] - m177_rds32(n, 0x30u);
            (void)call1(ops, 0x4C6610u, (int32_t)(uintptr_t)(n + 0x04u),
                        (int32_t)(uintptr_t)rel, (int32_t)(uintptr_t)cur_pos, 0);
            m171_wr32(frame, 0x04u, (uint32_t)cur_pos[0]);
            m171_wr32(frame, 0x08u, (uint32_t)cur_pos[1]);
            m171_wr32(frame, 0x0Cu, (uint32_t)cur_pos[2]);
            if (m172_rd16(n, 0x02u) != 0u) {
                nt = (uint32_t)m172_rd16(n, 0x02u);
                ns = (uint32_t)m172_rd16(n, 0x34u);
            } else {
                nt = cur_tag;
                ns = cur_sub;
            }
            cnt = (int)n[0x36u];
            for (i = 0; i < cnt; i++) {
                p180_wpq_push(g, m171_rd32(n, 0x38u + (size_t)i * 4u),
                              cur_pos, nt, ns, cur_scale);
            }
        } else if (op == 8u) {
            if (n[0x07u] == 1u || (int8_t)n[0x05u] != -2)
                continue;
            if (p180_test_halfspaces(n[0x04u], n + 0x10u, cur_pos, ops) != 0)
                stop = 1;
        } else if (op == 9u) {
            uint32_t nt, ns;
            if (m172_rd16(n, 0x02u) != 0u) {
                nt = (uint32_t)m172_rd16(n, 0x02u);
                ns = (uint32_t)m172_rd16(n, 0x04u);
            } else {
                nt = cur_tag;
                ns = cur_sub;
            }
            p180_wpq_push(g, m171_rd32(n, 0x10u + (size_t)n[0x07u] * 4u),
                          cur_pos, nt, ns, cur_scale);
        } else if (op == 11u) {
            uint32_t nt, ns, child;
            int all_out = 1;
            int i, cnt;
            if ((n[0x04u] & 1u) != 0u)
                continue;
            if (m172_rd16(n, 0x02u) != 0u) {
                nt = (uint32_t)m172_rd16(n, 0x02u);
                ns = (uint32_t)n[0x05u];
            } else {
                nt = cur_tag;
                ns = cur_sub;
            }
            cnt = (int)n[0x06u];
            for (i = 0; i < cnt && all_out != 0; i++) {
                const uint8_t *vol = (const uint8_t *)(uintptr_t)m171_rd32(
                    n, 0x10u + (size_t)i * 4u);
                if (p180_test_halfspaces(vol[0], vol + 0x04u, cur_pos, ops) != 0)
                    all_out = 0;
            }
            child = m171_rd32(n, all_out != 0 ? 0x08u : 0x0Cu);
            if (child != 0u)
                p180_wpq_push(g, child, cur_pos, nt, ns, cur_scale);
        } else if (op == 12u) {
            int32_t nscl = (int32_t)m172_rd16(n, 0x04u);
            int32_t diff = cur_scale - nscl;
            int i, cnt;
            if (diff < 0) {
                uint8_t sh = (uint8_t)(p179_abs32(diff) & 0xFF);
                cur_pos[0] = (int32_t)((uint32_t)cur_pos[0] << sh);
                cur_pos[1] = (int32_t)((uint32_t)cur_pos[1] << sh);
                cur_pos[2] = (int32_t)((uint32_t)cur_pos[2] << sh);
            } else if (diff > 0) {
                uint8_t sh = (uint8_t)(diff & 0xFF);
                cur_pos[0] >>= sh;
                cur_pos[1] >>= sh;
                cur_pos[2] >>= sh;
            }
            m171_wr32(frame, 0x04u, (uint32_t)cur_pos[0]);
            m171_wr32(frame, 0x08u, (uint32_t)cur_pos[1]);
            m171_wr32(frame, 0x0Cu, (uint32_t)cur_pos[2]);
            cnt = (int)m172_rd16(n, 0x06u);
            for (i = 0; i < cnt; i++) {
                p180_wpq_push(g, m171_rd32(n, 0x08u + (size_t)i * 4u),
                              cur_pos, cur_tag, cur_sub, nscl);
            }
        } else if (op == 13u) {
            if (p180_test_halfspaces(n[0x04u], n + 0x10u, cur_pos, ops) != 0) {
                uint32_t idx = m171_rd32(out, 0x00u);
                uint8_t *dst = out + (size_t)idx * 8u;
                uint32_t cmd_node;
                if (m172_rd16(n, 0x02u) == 0u) {
                    m177_wr16(dst, 0x04u, (int16_t)(uint16_t)cur_tag);
                    m177_wr16(dst, 0x06u, (int16_t)(uint16_t)cur_sub);
                } else {
                    m177_wr16(dst, 0x04u, m177_rds16(n, 0x02u));
                    m177_wr16(dst, 0x06u, (int16_t)(uint16_t)n[0x05u]);
                }
                m171_wr32(dst, 0x08u, m171_rd32(n, 0x0Cu));
                m171_wr32(out, 0x00u, idx + 1u);
                cmd_node = m171_rd32(n, 0x08u);
                if (cmd_node != 0u) {
                    (void)call1(ops, 0x4DF204u, (int32_t)cmd_node,
                                (int32_t)n[0x06u], 0, 0);
                }
            }
        }
    }
}

/* 180b-14: world_query_scale_get (0x4DF86C) */
int32_t ow_world_query_scale_get(const int32_t *wpq_scale_52d218)
{
    return *wpq_scale_52d218;
}

/* 180b-15: player_slide_response (0x4315CC) */
void ow_player_slide_response(const uint8_t *p, const int32_t *nrm,
                              int16_t *out, const ow_player_ops *ops)
{
    int32_t nx = nrm[0];
    int32_t ny = nrm[1];
    int32_t nz = nrm[2];
    int32_t sp;
    int32_t rem;
    uint32_t root = 0u, bit = 0x40000000u;
    int32_t h, ny_c, h_c;
    int16_t d16;
    int32_t ad, att;

    if (p[0x23u] != 0u) {
        sp = (int32_t)((uint32_t)m177_rds32(p, 0x74u) << 12) / m177_rds32(p, 0xBCu);
    } else if (p[0x24u] != 0u || (p[0x19u] != 0u && p[0x05u] == 0u)) {
        sp = (int32_t)((uint32_t)m177_rds32(p, 0x74u) << 12) / m177_rds32(p, 0xC0u);
    } else if (p[0x19u] != 0u) {
        sp = (int32_t)((uint32_t)m177_rds32(p, 0x74u) << 12) / m177_rds32(p, 0xCCu);
    } else {
        sp = 0;
    }
    sp = (int32_t)(int16_t)sp;
    if (sp > 0x1000)
        sp = 0x1000;
    out[0] = (int16_t)sp;

    rem = ny * ny + nx * nx;
    while (bit != 0u) {
        int32_t t = rem - (int32_t)bit;
        if (t >= 0) {
            t -= (int32_t)root;
            if (t >= 0) {
                rem = t;
                root = (root >> 1) | bit;
                bit >>= 2;
                continue;
            }
        }
        root >>= 1;
        bit >>= 2;
    }
    h = (int32_t)root;
    ny_c = ny != 0 ? ny : 1;
    h_c = h != 0 ? h : 1;

    out[1] = (int16_t)call1(ops, 0x4C52BCu, nx, ny_c, 0, 0);
    out[2] = (int16_t)(-call1(ops, 0x4C52BCu, nz, h_c, 0, 0));

    d16 = (int16_t)(m177_rds16(p, 0x264u) - out[1]);
    (void)call1(ops, 0x4C63DCu, (int32_t)(uintptr_t)&d16, 0, 0, 0);
    if (d16 > 0)
        out[1] = (int16_t)(out[1] + 0x400);
    else
        out[1] = (int16_t)(out[1] - 0x400);

    ad = (int32_t)(int16_t)p179_abs32((int32_t)d16);
    att = ((int32_t)out[0] * (0x1000 - (ad << 2))) >> 12;
    out[0] = (int16_t)p179_abs32(att);
}

/* 180b-16: player_anim_posture_step (0x416434) */
void ow_player_anim_posture_step(uint8_t *p, const ow_player_globals *g,
                                 const ow_player_ops *ops)
{
    uint8_t prev = p[0x24Cu];
    p[0x24Du] = prev;
    m171_wr32(p, 0x248u, 8u);

    if (p[0x32u] != 0u) {
        if (p[0x31u] != 0u) {
            p[0x31u] = 0u;
            p[0x24Cu] = p[0x24Eu];
        }
        if (m177_rds32(p, 0x2ECu) <= 0x60 && p[0x24Du] == 0x0Eu)
            p[0x24Cu] = 0x0Fu;
        goto apply_transition;
    }

    if (p[0x23u] != 0u && p[0x19u] == 0u)
        p[0x24Cu] = p[0x25u] != 0u ? 5u : 4u;
    if (p[0x24u] != 0u && p[0x19u] == 0u)
        p[0x24Cu] = p[0x25u] != 0u ? 9u : 8u;

    if (p[0x26u] != 0u && p[0x19u] == 0u) {
        m171_wr32(p, 0x248u, 0x0Bu);
        p[0x24Cu] = 6u;
    } else if (p[0x27u] != 0u && p[0x19u] == 0u) {
        m171_wr32(p, 0x248u, 0x0Bu);
        p[0x24Cu] = 7u;
    } else {
        m171_wr32(p, 0x248u, 8u);
    }

    if (p[0x23u] == 0u && p[0x24u] == 0u && p[0x25u] == 0u &&
        p[0x28u] == 0u && p[0x29u] == 0u && p[0x26u] == 0u &&
        p[0x27u] == 0u && p[0x2Au] == 0u && p[0x19u] == 0u) {
        if ((uint8_t)call1(ops, 0x415B0Cu, (int32_t)(uintptr_t)(p + 0x10Cu),
                           0, 0, 0) != 0u ||
            (p[0x30u] != 0u && m177_rds32(p, 0x74u) == 0)) {
            p[0x24Cu] = 0u;
        }
    }

    if (p[0x1Eu] != 0u && p[0x19u] == 0u && p[0x2Au] == 0u &&
        m177_rds32(p, 0x74u) > 0) {
        p[0x24Cu] = 0x0Au;
        p[0x1Eu] = 0u;
    }

    if (p[0x2Au] != 0u) {
        int16_t dt = (int16_t)call1(ops, 0x4CC53Cu, 0, 0, 0, 0);
        if (dt >= m177_rds16(p, 0x68u) && p[0x19u] == 0u)
            p[0x24Cu] = 3u;
    }

    if (p[0x18u] != 0u || (p[0x19u] != 0u && m177_rds32(p, 0x2ECu) > 0xA0)) {
        if (p[0x24Cu] != 0x0Bu)
            p[0x24Cu] = 0x0Bu;
    }

    if (p[0x28u] != 0u && p[0x19u] == 0u) {
        int8_t d = (int8_t)p[0x24Du];
        if (d == 0 || d == 0x0A || d >= 0x15) {
            if (p[0x24Du] != 0x0Au ||
                (uint8_t)call1(ops, 0x415B0Cu,
                               (int32_t)(uintptr_t)(p + 0x10Cu), 0, 0, 0) != 0u) {
                p[0x24Cu] = 1u;
            }
        }
    }
    if (p[0x29u] != 0u && p[0x19u] == 0u) {
        int8_t d = (int8_t)p[0x24Du];
        if (d == 0 || d == 0x0A || d >= 0x15) {
            if (p[0x24Du] == 0x0Au) {
                if ((uint8_t)call1(ops, 0x415B0Cu,
                                   (int32_t)(uintptr_t)(p + 0x10Cu),
                                   0, 0, 0) != 0u) {
                    p[0x24Cu] = 2u;
                }
            } else {
                p[0x24Cu] = 1u;
            }
        }
    }

    if (p[0x1Du] != 0u) {
        int32_t vy = m177_rds32(p, 0x74u);
        int32_t dyaw = p179_abs32(
            p179_abs32((int32_t)m177_rds16(p, 0x264u)) -
            p179_abs32((int32_t)m177_rds16(p, 0x274u)));
        p[0x1Du] = 0u;
        if (vy < m177_rds32(p, 0xBCu) || dyaw > 0xAA) {
            m171_wr32(p, 0x74u, 0u);
            p[0x24Cu] = 0x0Cu;
        } else {
            p[0x24Cu] = 0x0Au;
        }
    }

    if (p[0x05u] != 0u)
        p[0x24Cu] = 0x0Du;

    {
        const uint8_t *rec = (const uint8_t *)(uintptr_t)(uint32_t)call1(
            ops, 0x47271Cu, (int32_t)(int8_t)p[0], 0, 0, 0);
        if (m172_rd16(rec, 0x4612u) != 0u || p[0x04u] != 0u)
            p[0x24Cu] = 0x0Eu;
    }

    if (p[0x05u] == 0u &&
        m172_rd16(p, 0x66u) <= m172_rd16(p, 0x64u) &&
        (uint8_t)call1(ops, 0x415B0Cu, (int32_t)(uintptr_t)(p + 0x10Cu),
                       0, 0, 0) != 0u) {
        uint16_t t64 = m172_rd16(p, 0x64u);
        int32_t fidx, r;
        if (t64 < 0x1C20u) {
            fidx = call1(ops, 0x4C65D9u, 0, 0, 0, 0) & 3;
            *g->fidget_idx_643260 = fidx;
        } else {
            fidx = *g->fidget_idx_643260 +
                   (call1(ops, 0x4C65D9u, 0, 0, 0, 0) & 3) + 1;
            if (fidx > 8)
                fidx -= 8;
            *g->fidget_idx_643260 = fidx;
        }
        r = call1(ops, 0x4C65D9u, 0, 0, 0, 0);
        m177_wr16(p, 0x66u,
                  (int16_t)(uint16_t)(m172_rd16(p, 0x66u) + (uint16_t)((r & 0x1FF) + 0x78)));

        switch ((uint32_t)fidx) {
        case 0u: p[0x24Cu] = 0x15u; break;
        case 1u: p[0x24Cu] = 0x16u; break;
        case 2u: p[0x24Cu] = 0x17u; break;
        case 3u: p[0x24Cu] = 0x18u; break;
        case 4u:
            p[0x24Cu] = 0x19u;
            if (call1(ops, 0x4D32ACu, 0, 0, 0, 0) != 0)
                (void)call1(ops, 0x487A10u, (int8_t)p[2] == 0 ? 0x22 : 0x20, -1, 0, 0);
            break;
        case 5u:
            p[0x24Cu] = 0x1Au;
            if (call1(ops, 0x4D32ACu, 0, 0, 0, 0) != 0)
                (void)call1(ops, 0x487A10u, (int8_t)p[2] == 0 ? 0x20 : 0x21, -1, 0, 0);
            break;
        case 6u:
            p[0x24Cu] = 0x1Bu;
            if (call1(ops, 0x4D32ACu, 0, 0, 0, 0) != 0)
                (void)call1(ops, 0x487A10u, (int8_t)p[2] == 0 ? 0x21 : 0x1F, -1, 0, 0);
            break;
        case 7u:
            p[0x24Cu] = 0x1Cu;
            if (call1(ops, 0x4D32ACu, 0, 0, 0, 0) != 0) {
                int32_t vid = 0x29;
                if ((int8_t)p[2] == 0 &&
                    (call1(ops, 0x4C65D9u, 0, 0, 0, 0) & 1) == 1) {
                    vid = 0x1F;
                }
                (void)call1(ops, 0x487A10u, vid, -1, 0, 0);
            }
            break;
        case 8u:
            p[0x24Cu] = 0x1Du;
            if (call1(ops, 0x4D32ACu, 0, 0, 0, 0) != 0 && (int8_t)p[2] == 1)
                (void)call1(ops, 0x487A10u, 0x22, -1, 0, 0);
            break;
        default:
            break;
        }
        {
            int32_t r2 = call1(ops, 0x4C65D9u, 0, 0, 0, 0);
            m177_wr16(p, 0x66u,
                      (int16_t)(uint16_t)((uint32_t)m172_rd16(p, 0x64u) + 0x12Cu + (uint32_t)(r2 >> 6)));
        }
    }

apply_transition:
    if (p[0x24Cu] != p[0x24Du]) {
        p[0x08u] = 1u;
        m171_wr32(p, 0x250u, 0u);
    } else if (p[0x24Cu] != 0u || p[0x30u] == 0u) {
        p[0x08u] = 0u;
    }

    if (p[0x08u] != 0u) {
        (void)call1(ops, 0x414E88u, (int32_t)(uintptr_t)(p + 0x10Cu),
                    (int32_t)(int8_t)p[0x24Cu], (int32_t)(int8_t)p[2], 0);
    }

    if (p[0x07u] != 0u && p[0x32u] == 0u)
        m171_wr32(p, 0x248u, (uint32_t)(m177_rds32(p, 0x248u) >> 1));
}

/* ============================================================================
 * Batch 181: Phase 2 closing batch (6 hooks, 36,815 B)
 *   - 0x452244 unit_stats_init_by_type (2,662 B)
 *   - 0x41EFD4 action_cheat_dispatch (4,533 B)
 *   - 0x428980 player_body_control_tick (12,371 B)
 *   - 0x46E974 player_local_actions_tick (9,520 B)
 *   - 0x47117C player_sim_tick (1,852 B)
 *   - 0x433F70 mission_sim_tick (5,877 B)
 * ============================================================================ */

static int32_t call0(uint32_t va, const ow_close181_ops *ops,
                     int32_t eax, int32_t edx, int32_t ebx, int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return ops->call_regs(va, &a);
}

static int32_t c181_load_str(const ow_close181_globals *g,
                             const ow_close181_ops *ops,
                             int32_t id, char *buf, int32_t bufsz)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.stack[0] = (int32_t)(uintptr_t)g->str_handle_12b20f8;
    a.stack[1] = id;
    a.stack[2] = (int32_t)(uintptr_t)buf;
    a.stack[3] = bufsz;
    return ops->call_regs(0x4D9BB4u, &a);
}

static int32_t c181_load_str_arg(const ow_close181_globals *g,
                                 const ow_close181_ops *ops,
                                 int32_t id, char *buf, int32_t bufsz,
                                 int32_t arg4)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.stack[0] = (int32_t)(uintptr_t)g->str_handle_12b20f8;
    a.stack[1] = id;
    a.stack[2] = (int32_t)(uintptr_t)buf;
    a.stack[3] = bufsz;
    a.stack[4] = arg4;
    return ops->call_regs(0x4D9BB4u, &a);
}

static void c181_snd_pos_copy(uint8_t *snd_req, const void *pos)
{
    memcpy(snd_req + 0xD4u, pos, 12u);
    m171_wr32(snd_req, 0x28u, (uint32_t)(uintptr_t)(snd_req + 0xD4u));
}

static int32_t c181_f32_bits(float v)
{
    uint32_t u = 0u;
    memcpy(&u, &v, 4u);
    return (int32_t)u;
}

static int32_t c181_abs32(int32_t v)
{
    return v < 0 ? -v : v;
}

static uint8_t c181_abs8(int8_t v)
{
    int32_t x = (int32_t)v;
    return (uint8_t)(x < 0 ? -x : x);
}

static int32_t c181_approach(const ow_close181_ops *ops,
                             int32_t cur, int32_t tgt, int32_t step)
{
    return call0(0x4C650Cu, ops, cur, tgt, step, 0);
}

static int32_t c181_streq(const char *a, const char *b)
{
    if (a == NULL || b == NULL)
        return 0;
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static uint32_t c181_strlen(const char *s)
{
    uint32_t n = 0u;
    if (s == NULL)
        return 0u;
    while (s[n] != '\0')
        n++;
    return n;
}

/* 0x452244: unit_stats_init_by_type(slot EAX, type_id EDX) */
void ow_unit_stats_init_by_type(int32_t slot, int32_t type_id,
                                uint8_t *const *live_units_71b878)
{
    uint8_t *u = live_units_71b878[slot];
    uint16_t hp = 0u, arm = 0u, code = 0u;
    int matched = 1;

    switch (type_id) {
    case 0x0064: hp =  50u; arm =  2u; code = 0x14u; break;
    case 0x0096: hp =  50u; arm =  2u; code = 0x15u; break;
    case 0x00C8: hp =  50u; arm =  3u; code = 0x16u; break;
    case 0x00FA: hp =  50u; arm =  3u; code = 0x17u; break;
    case 0x012C: hp =  50u; arm =  3u; code = 0x18u; break;
    case 0x015E: hp =  50u; arm =  3u; code = 0x19u; break;
    case 0x0190: hp =  50u; arm =  4u; code = 0x1Au; break;
    case 0x01C2: hp =  50u; arm =  4u; code = 0x1Bu; break;
    case 0x03E8: hp =  20u; arm =  2u; code = 0x00u; break;
    case 0x03FC: hp =   8u; arm =  0u; code = 0x01u; break;
    case 0x0406: hp =  18u; arm =  1u; code = 0x02u; break;
    case 0x0410: hp =  50u; arm =  4u; code = 0x0Cu; break;
    case 0x0424: hp =  22u; arm =  1u; code = 0x05u; break;
    case 0x042E: hp =  35u; arm =  3u; code = 0x03u; break;
    case 0x0438: hp =  30u; arm =  2u; code = 0x07u; break;
    case 0x0442: hp =  18u; arm =  1u; code = 0x0Eu; break;
    case 0x044C: hp =  20u; arm =  3u; code = 0x0Au; break;
    case 0x0456: hp =  15u; arm =  0u; code = 0x0Fu; break;
    case 0x0474: hp = 240u; arm = 10u; code = 0x21u; break;
    case 0x047E: hp =  80u; arm =  5u; code = 0x0Du; break;
    case 0x0488: hp =  60u; arm =  4u; code = 0x04u; break;
    case 0x0492: hp = 120u; arm =  4u; code = 0x06u; break;
    case 0x04A6: hp =   2u; arm =  0u; code = 0x08u; break;
    case 0x04B0: hp =  70u; arm =  8u; code = 0x12u; break;
    case 0x04BA: hp =  25u; arm =  2u; code = 0x07u; break;
    case 0x04CE: hp =  18u; arm =  1u; code = 0x09u; break;
    case 0x04D8: hp =  18u; arm =  1u; code = 0x13u; break;
    case 0x04E2: hp =  18u; arm =  1u; code = 0x20u; break;
    case 0x04EC: hp = 160u; arm =  5u; code = 0x1Cu; break;
    case 0x04F6: hp = 180u; arm =  6u; code = 0x22u; break;
    case 0x0514: hp =  40u; arm =  6u; code = 0x23u; break;
    case 0x1394: hp =  60u; arm =  9u; code = 0x10u; break;
    case 0x13A4: hp =  50u; arm =  8u; code = 0x11u; break;
    case 0x13B0: hp =  25u; arm =  2u; code = 0x1Eu; break;
    case 0x13BA: hp =  35u; arm =  3u; code = 0x1Fu; break;
    case 0x13C4: hp = 105u; arm =  8u; code = 0x1Du; break;
    default: matched = 0; break;
    }

    if (matched) {
        m177_wr16(u, 0x020u, (int16_t)hp);
        m177_wr16(u, 0x022u, (int16_t)hp);
        m177_wr16(u, 0x0C8u, (int16_t)arm);
        m177_wr16(u, 0x148u, (int16_t)code);
    }
}

/* 0x41EFD4: action_cheat_dispatch(action_id EAX) -> EAX */
int32_t ow_action_cheat_dispatch(int32_t action_id,
                                 const ow_close181_globals *g,
                                 const ow_close181_ops *ops)
{
    int32_t *F = g->cheat_flags_647418;
    int32_t slot = 0;
    int32_t sp_ok;
    int32_t i;
    char buf1[0x80];
    char buf2[0x80];
    uint8_t pkt[0x258];

    if (call0(0x4D94F8u, ops, 0, 0, 0, 0) == 0 && *g->action_gate_527b34 == 0)
        return 0;

    m171_wr32(g->snd_req_fa265c, 0x00u, 0x68u);
    (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);

    *g->players_ptr_647524 = (uint8_t *)(uintptr_t)(uint32_t)call0(
        0x472714u, ops, 0, 0, 0, 0);

    for (i = 0; i < 8; i++) {
        uint8_t *rec = *g->players_ptr_647524 + (size_t)i * 0x48E4u;
        if (rec[0x10u] != 0u && m171_rd32(rec, 0x00u) == 0u) {
            slot = i;
            break;
        }
    }

    sp_ok = ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) == 0u) ? 1 : 0;
    F[0] = sp_ok;

    if ((uint32_t)action_id > 0x20u)
        return call0(0x4D94F8u, ops, 0, 0, 0, 0);

    {
        size_t soff = (size_t)slot * 0x48E4u;
        switch ((uint32_t)action_id) {
        case 0u: /* SINGLETRAC */
            if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u) {
                for (i = 0; i < 28; i++)
                    F[i] = 0;
            }
            (void)c181_load_str(g, ops, 0x7BB, buf1, 0x80);
            (void)call0(0x4740E4u, ops,
                        (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                        (int32_t)(uintptr_t)buf1, 0, 0);
            break;

        case 1u: /* KEYMASTER */
            if (sp_ok == 0)
                break;
            F[1] = (F[1] == 0) ? 1 : 0;
            if (F[1] != 0) {
                (void)call0(0x487A10u, ops, 0x28, -1, 0, 0);
                (void)call0(0x473968u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            0, 0, 0);
                (void)call0(0x473978u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            0, 0, 0);
                (*g->players_ptr_647524 + soff)[0x5Bu] = 1u;
                (void)c181_load_str(g, ops, 0x7A0, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
            } else {
                (void)call0(0x473970u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            0, 0, 0);
                (void)call0(0x473980u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            0, 0, 0);
                (*g->players_ptr_647524 + soff)[0x5Bu] = 0u;
                (void)c181_load_str(g, ops, 0x7A1, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
            }
            break;

        case 2u: /* MACLEOD */
            if (sp_ok == 0)
                break;
            F[2] = (F[2] == 0) ? 1 : 0;
            if (F[2] != 0) {
                (void)call0(0x487A10u, ops, 0x28, -1, 0, 0);
                (void)call0(0x473968u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            0, 0, 0);
                (void)c181_load_str(g, ops, 0x7A2, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
            } else {
                (void)call0(0x473970u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            0, 0, 0);
                (void)c181_load_str(g, ops, 0x7A3, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
            }
            break;

        case 3u: /* THRASHER */
            if (sp_ok == 0 && F[28] == 0)
                break;
            F[3] = (F[3] == 0) ? 1 : 0;
            if (F[3] != 0) {
                *g->saved_sig_647520 = *g->sig_scale_748508;
                *g->sig_scale_748508 = 1000;
                (void)c181_load_str(g, ops, 0x7A4, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
            } else {
                *g->sig_scale_748508 = *g->saved_sig_647520;
                (void)c181_load_str(g, ops, 0x7A5, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
            }
            break;

        case 4u: /* DIRTYHARRY */
            if (sp_ok == 0)
                break;
            F[4] = (F[4] == 0) ? 1 : 0;
            if (F[4] != 0) {
                (void)call0(0x473978u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            0, 0, 0);
                (void)c181_load_str(g, ops, 0x7A6, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
            } else {
                (void)call0(0x473980u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            0, 0, 0);
                (void)c181_load_str(g, ops, 0x7A7, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
            }
            break;

        case 5u: /* CAMPER */
            if (sp_ok == 0 && F[28] == 0)
                break;
            F[5] = (F[5] == 0) ? 1 : 0;
            if (F[5] != 0) {
                uint8_t *p = *g->players_ptr_647524 + soff;
                for (i = 0; i < 6; i++) {
                    uint8_t *w = p + 0x40Cu + (size_t)i * 0x38u;
                    if (m177_rds32(w, 0x00u) != -1) {
                        int16_t max_a = m177_rds16(w, 0x0Cu);
                        m177_wr16(w, 0x0Eu, max_a);
                    }
                }
                F[5] = 0;
                (void)c181_load_str(g, ops, 0x7A8, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
            }
            break;

        case 6u: /* SNEAKERS */
            if (sp_ok == 0 && F[28] == 0)
                break;
            F[6] = (F[6] == 0) ? 1 : 0;
            if (F[6] != 0) {
                m171_wr32(*g->players_ptr_647524 + soff, 0x4620u, 0x8CA0u);
                (void)c181_load_str(g, ops, 0x7A9, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
            } else {
                m171_wr32(*g->players_ptr_647524 + soff, 0x4620u, 0u);
                (void)c181_load_str(g, ops, 0x7AA, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
            }
            break;

        case 8u: /* BADGER */
            if (sp_ok == 0)
                break;
            F[8] = (F[8] == 0) ? 1 : 0;
            if (F[8] != 0) {
                (void)c181_load_str(g, ops, 0x7AD, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
                (*g->players_ptr_647524 + soff)[0x5Bu] = 1u;
            } else {
                (void)c181_load_str(g, ops, 0x7AE, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
                (*g->players_ptr_647524 + soff)[0x5Bu] = 0u;
            }
            break;

        case 9u: /* BAUMER */
        case 10u: /* SHOWALL */
        case 11u: /* NOCD */
        case 20u: /* JUMPOASIS */
        case 21u: /* JUMPANUBIS */
        case 22u: /* JUMPRAGNAROK */
        case 23u: /* JUMPJUGGERNAUT */
        case 24u: /* JUMPDEAD */
            if (sp_ok == 0)
                break;
            F[action_id] = (F[action_id] == 0) ? 1 : 0;
            break;

        case 12u: /* FRAMERATE */
            if (sp_ok == 0 && F[28] == 0)
                break;
            F[12] = (F[12] == 0) ? 1 : 0;
            (void)c181_load_str(g, ops, F[12] != 0 ? 0x7B8 : 0x7B9, buf1, 0x80);
            (void)call0(0x4740E4u, ops,
                        (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                        (int32_t)(uintptr_t)buf1, 0, 0);
            break;

        case 13u: /* GOHOME */
            if (sp_ok == 0)
                break;
            (void)c181_load_str(g, ops, 0x7B6, buf1, 0x80);
            (void)call0(0x4740E4u, ops,
                        (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                        (int32_t)(uintptr_t)buf1, 0, 0);
            (void)call0(0x47498Cu, ops, 0, 0, 0, 0);
            F[13] = 0;
            break;

        case 14u: /* WEAPONCAM */
            if (sp_ok == 0 && F[28] == 0)
                break;
            F[14] = (F[14] == 0) ? 1 : 0;
            if (F[14] != 0) {
                (void)c181_load_str(g, ops, 0x7AF, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
                (void)call0(0x473988u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            0, 0, 0);
            } else {
                (void)c181_load_str(g, ops, 0x7B0, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
                (void)call0(0x47399Cu, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            0, 0, 0);
            }
            break;

        case 15u: /* BUZZ */
            if (sp_ok == 0)
                break;
            F[15] = (F[15] == 0) ? 1 : 0;
            (void)c181_load_str(g, ops, F[15] != 0 ? 0x7B1 : 0x7B2, buf1, 0x80);
            (void)call0(0x4740E4u, ops,
                        (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                        (int32_t)(uintptr_t)buf1, 0, 0);
            {
                uint8_t *w = (uint8_t *)(uintptr_t)(uint32_t)call0(
                    0x4843D4u, ops, 0, 0, 0, 0);
                w[0x30B4u] = F[15] != 0 ? 1u : 0u;
            }
            break;

        case 16u: /* SNIPSNIP */
            if (sp_ok == 0 && F[28] == 0)
                break;
            F[16] = (F[16] == 0) ? 1 : 0;
            {
                int8_t prev = (int8_t)(*g->players_ptr_647524 + soff)[0x46u];
                (void)c181_load_str(g, ops, 0x7B3, buf1, 0x80);
                (void)call0(0x4740E4u, ops,
                            (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                            (int32_t)(uintptr_t)buf1, 0, 0);
                (*g->players_ptr_647524 + soff)[0x46u] = (prev == 0) ? 1u : 0u;
                F[16] = 0;
            }
            break;

        case 18u: /* TIMEWARP */
            if (sp_ok == 0)
                break;
            F[18] = (F[18] == 0) ? 1 : 0;
            if (F[18] != 0) {
                (void)call0(0x484E8Cu, ops, 0, 0, 0, 0);
                (void)c181_load_str(g, ops, 0x7B4, buf1, 0x80);
            } else {
                (void)call0(0x484E94u, ops, 0, 0, 0, 0);
                (void)c181_load_str(g, ops, 0x7B5, buf1, 0x80);
            }
            (void)call0(0x4740E4u, ops,
                        (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                        (int32_t)(uintptr_t)buf1, 0, 0);
            break;

        case 19u: /* HAMLIN */
            if (sp_ok == 0)
                break;
            (void)call0(0x47AC6Cu, ops, 4, 0x168, 0, 0);
            (void)c181_load_str(g, ops, 0x7B7, buf1, 0x80);
            (void)call0(0x4740E4u, ops,
                        (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                        (int32_t)(uintptr_t)buf1, 0, 0);
            break;

        case 28u: /* DASBAK POWER */
            if (call0(0x4555D0u, ops, 0, 0, 0, 0) == 0)
                break;
            if (call0(0x4D94F8u, ops, 0, 0, 0, 0) != 0)
                break;
            if (*g->lobby_open_71f278 == 0)
                break;
            if (F[28] == 1) {
                uint32_t len;
                ow_cb_args a;
                for (i = 61; i < 66; i++)
                    F[i] = 0; /* 0x64750C..0x64751C */
                F[28] = 0;
                (void)c181_load_str(g, ops, 0xB8, buf1, 0x80);
                (void)c181_load_str(g, ops, 0x79F, buf2, 0x80);
                (void)call0(0x45CC78u, ops, (int32_t)(uintptr_t)buf1,
                            (int32_t)(uintptr_t)buf2, 2, 0);
                len = c181_strlen(buf2) + 1u;
                memset(pkt, 0, 0x20u);
                memcpy(pkt + 0x20u, buf2, len);
                pkt[1] = 2u;
                (void)call0(0x4DC1B0u, ops,
                            (int32_t)(uintptr_t)g->net_mgr_71bed4, 0x11,
                            (int32_t)(uintptr_t)pkt, (int32_t)(len + 0x20u));
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)g->net_mgr_71bed4;
                a.edx = 0x1C;
                a.ebx = 0;
                a.ecx = 0;
                a.stack[0] = 0;
                a.stack[1] = 0;
                (void)ops->call_regs(0x4DC328u, &a);
            } else if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u) {
                uint32_t len;
                ow_cb_args a;
                F[28] = 1;
                (void)c181_load_str(g, ops, 0xB8, buf1, 0x80);
                (void)c181_load_str(g, ops, 0x79E, buf2, 0x80);
                (void)call0(0x45CC78u, ops, (int32_t)(uintptr_t)buf1,
                            (int32_t)(uintptr_t)buf2, 2, 0);
                len = c181_strlen(buf2) + 1u;
                memset(pkt, 0, 0x20u);
                memcpy(pkt + 0x20u, buf2, len);
                pkt[1] = 2u;
                (void)call0(0x4DC1B0u, ops,
                            (int32_t)(uintptr_t)g->net_mgr_71bed4, 0x11,
                            (int32_t)(uintptr_t)pkt, (int32_t)(len + 0x20u));
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)g->net_mgr_71bed4;
                a.edx = 0x1C;
                a.ebx = 1;
                a.ecx = 0;
                a.stack[0] = 0;
                a.stack[1] = 0;
                (void)ops->call_regs(0x4DC328u, &a);
            }
            break;

        case 29u: /* PHANTOM */
            if (sp_ok == 0 && F[28] == 0)
                break;
            F[29] = (F[29] == 0) ? 1 : 0;
            break;

        case 30u: /* BIGBROTHER */
            if (F[28] == 0)
                break;
            F[30] = (F[30] == 0) ? 1 : 0;
            {
                const char *msg0 = F[30] != 0 ? g->str_gizmo_on_520a00
                                              : g->str_gizmo_off_520a79;
                const char *msg1 = F[30] != 0 ? g->str_lynden_on_520a1f
                                              : g->str_lynden_off_520a98;
                const char *msg2 = F[30] != 0 ? g->str_jon_on_520a4d
                                              : g->str_jon_off_520ac6;
                int32_t id;
                const char *nm;

                id = call0(0x4555F0u, ops, 0, 0, 0, 0);
                nm = (const char *)(uintptr_t)(uint32_t)call0(
                    0x4555DCu, ops, id, 0, 0, 0);
                if (c181_streq(nm, "Hangman")) {
                    (void)call0(0x4740E4u, ops,
                                (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                                (int32_t)(uintptr_t)msg0, 0, 0);
                }

                id = call0(0x4555F0u, ops, 0, 0, 0, 0);
                nm = (const char *)(uintptr_t)(uint32_t)call0(
                    0x4555DCu, ops, id, 0, 0, 0);
                if (c181_streq(nm, "Thrasher")) {
                    (void)call0(0x4740E4u, ops,
                                (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                                (int32_t)(uintptr_t)msg1, 0, 0);
                }

                id = call0(0x4555F0u, ops, 0, 0, 0, 0);
                nm = (const char *)(uintptr_t)(uint32_t)call0(
                    0x4555DCu, ops, id, 0, 0, 0);
                if (c181_streq(nm, "Kirk")) {
                    (void)call0(0x4740E4u, ops,
                                (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                                (int32_t)(uintptr_t)msg2, 0, 0);
                }
            }
            break;

        case 31u: /* WARPME */
            if (F[28] == 0)
                break;
            F[31] = (F[31] == 0) ? 1 : 0;
            break;

        case 32u: /* DEREK7 */
            if (F[28] == 0)
                break;
            F[32] = (F[32] == 0) ? 1 : 0;
            (void)c181_load_str(g, ops, 0x7BA, buf1, 0x80);
            (void)call0(0x4740E4u, ops,
                        (int32_t)(uintptr_t)(*g->players_ptr_647524 + soff),
                        (int32_t)(uintptr_t)buf1, 0, 0);
            break;

        case 7u:
        case 17u:
        case 25u:
        case 26u:
        case 27u:
        default:
            break;
        }
    }

    return call0(0x4D94F8u, ops, 0, 0, 0, 0);
}

/* Helper for 0x428980 action polling: polls dev 2, 4, 1 into scratch 0x6488C4/CC/C8
 * and stores source tag into scratch[0x38 + tag_idx] (0x6488D0 + tag_idx). */
static void c181_poll_action(uint8_t *scr, uint8_t *dst_byte, int32_t act,
                             int32_t slot, size_t tag_idx,
                             const ow_close181_ops *ops)
{
    uint32_t r2 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, act, slot, 2, 0);
    uint32_t r4, r1;
    m171_wr32(scr, 0x2Cu, r2); /* 0x6488C4 */
    r4 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, act, slot, 4, 0);
    m171_wr32(scr, 0x34u, r4); /* 0x6488CC */
    r1 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, act, slot, 1, 0);
    m171_wr32(scr, 0x30u, r1); /* 0x6488C8 */
    if (r2 != 0u) {
        scr[0x38u + tag_idx] = 2u;
        *dst_byte = (uint8_t)r2;
    } else if (r4 != 0u) {
        scr[0x38u + tag_idx] = 4u;
        *dst_byte = (uint8_t)r4;
    } else if (r1 != 0u) {
        scr[0x38u + tag_idx] = 1u;
        *dst_byte = (uint8_t)r1;
    }
}

static void c181_glider_flip_angles(uint8_t *body, int sub_roll_262)
{
    int16_t pitch = m177_rds16(body, 0x260u);
    m171_wr32(body, 0x7Cu, 0u);
    body[0x21u] = 1u;
    if (pitch < 0)
        m177_wr16(body, 0x260u, (int16_t)(-0x800 - (int32_t)pitch));
    else
        m177_wr16(body, 0x260u, (int16_t)(0x800 - (int32_t)pitch));

    if (sub_roll_262) {
        uint16_t r = m172_rd16(body, 0x262u);
        body[0x265u] = (uint8_t)(body[0x265u] + 8u);
        m177_wr16(body, 0x262u, (int16_t)(uint16_t)(r - 0x800u));
    } else {
        body[0x263u] = (uint8_t)(body[0x263u] + 8u);
        body[0x265u] = (uint8_t)(body[0x265u] + 8u);
    }

    if ((int8_t)body[0x03u] == 0x0B || (int8_t)body[0x03u] == 0x0C) {
        int16_t cp = m177_rds16(body, 0x35Cu);
        if (cp < 0)
            m177_wr16(body, 0x35Cu, (int16_t)(-0x800 - (int32_t)cp));
        else
            m177_wr16(body, 0x35Cu, (int16_t)(0x800 - (int32_t)cp));

        if (sub_roll_262) {
            body[0x361u] = (uint8_t)(body[0x361u] + 8u);
            body[0x35Fu] = (uint8_t)(body[0x35Fu] + 8u);
        } else {
            uint16_t cr = m172_rd16(body, 0x35Eu);
            body[0x361u] = (uint8_t)(body[0x361u] + 8u);
            m177_wr16(body, 0x35Eu, (int16_t)(uint16_t)(cr - 0x800u));
        }
    }
}

/* 0x428980: player_body_control_tick(body EAX, slot DX) */
void ow_player_body_control_tick(uint8_t *body, int16_t slot,
                                 const ow_close181_globals *g,
                                 const ow_close181_ops *ops)
{
    uint8_t *scr = g->kbd_scratch_648898;
    int32_t s32 = (int32_t)slot;

    memset(body + 0x41u, 0, 12u);

    /* Key 0x48: toggle HUD flag 0x4371EC(1 - 0x4371F4()) */
    if ((uint8_t)call0(0x4CDC84u, ops, 0x48, s32, 0, 0) != 0u) {
        if (*g->hud_toggle_latch_527b40 != 0) {
            uint8_t cur;
            *g->hud_toggle_latch_527b40 = 0;
            cur = (uint8_t)call0(0x4371F4u, ops, 0, 0, 0, 0);
            (void)call0(0x4371ECu, ops, (int32_t)(int8_t)(1 - (int32_t)cur),
                        0, 0, 0);
        }
    } else {
        *g->hud_toggle_latch_527b40 = 1;
    }

    body[0x3Au] = (uint8_t)call0(0x4CDC84u, ops, 0x2F, s32, 0, 0);
    body[0x3Bu] = (uint8_t)call0(0x4CDC84u, ops, 0x2E, s32, 0, 0);
    body[0x3Cu] = (uint8_t)call0(0x4CDC84u, ops, 0x47, s32, 0, 0);

    if ((uint8_t)call0(0x4371F4u, ops, 0, 0, 0, 0) != 0u || body[0x3Cu] != 0u) {
        body[0x3Du] = (uint8_t)call0(0x4CDCF8u, ops, 0x42, s32, 2, 0);
        body[0x3Eu] = (uint8_t)call0(0x4CDCF8u, ops, 0x43, s32, 2, 0);
        body[0x3Fu] = (uint8_t)call0(0x4CDCF8u, ops, 0x44, s32, 2, 0);
        body[0x40u] = (uint8_t)call0(0x4CDCF8u, ops, 0x45, s32, 2, 0);
    }

    if (body[0x05u] == 0u) {
        c181_poll_action(scr, &body[0x41u], 0x22, s32, 0u, ops);
        c181_poll_action(scr, &body[0x42u], 0x23, s32, 1u, ops);
        c181_poll_action(scr, &body[0x43u], 0x24, s32, 2u, ops);
        c181_poll_action(scr, &body[0x44u], 0x25, s32, 3u, ops);
        c181_poll_action(scr, &body[0x46u], 0x26, s32, 4u, ops);
        c181_poll_action(scr, &body[0x45u], 0x27, s32, 5u, ops);
    } else {
        c181_poll_action(scr, &body[0x47u], 0x29, s32, 6u, ops);
        c181_poll_action(scr, &body[0x48u], 0x28, s32, 7u, ops);
        c181_poll_action(scr, &body[0x49u], 0x2A, s32, 8u, ops);
        c181_poll_action(scr, &body[0x4Au], 0x2B, s32, 9u, ops);
        c181_poll_action(scr, &body[0x4Bu], 0x2C, s32, 10u, ops);
        c181_poll_action(scr, &body[0x4Cu], 0x2D, s32, 11u, ops);
    }

    /* Movement control: glider (body[5] != 0) vs walking (body[5] == 0) */
    if (body[0x05u] != 0u) {
        if (body[0x32u] != 0u) {
            (void)call0(0x42F568u, ops, (int32_t)(uintptr_t)body, 0, 0, 0);
        } else if (s32 == 0) {
            /* Local glider control */
            scr[0x01u] = c181_abs8((int8_t)body[0x49u]);
            scr[0x02u] = c181_abs8((int8_t)body[0x4Au]);
            scr[0x00u] = (uint8_t)(scr[0x02u] - scr[0x01u]);

            if (scr[0x01u] != 0u && body[0x20u] == 0u) {
                body[0x28u] = 1u;
                if ((int8_t)scr[0x01u] > 1) {
                    if ((int8_t)scr[0x40u] == 2)
                        (void)call0(0x42BF94u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                    else if ((int8_t)scr[0x40u] == 4)
                        (void)call0(0x42C108u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                } else {
                    if ((int8_t)scr[0x40u] == 1)
                        (void)call0(0x42C314u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                    if ((int8_t)scr[0x40u] == 4 && call0(0x4E5A64u, ops, 0, 0, 0, 0) != 0)
                        (void)call0(0x42C314u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                }
            } else {
                body[0x28u] = 0u;
            }

            if (scr[0x02u] != 0u && body[0x20u] == 0u) {
                body[0x29u] = 1u;
                if ((int8_t)scr[0x02u] > 1) {
                    if ((int8_t)scr[0x41u] == 2)
                        (void)call0(0x42BF94u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                    else if ((int8_t)scr[0x41u] == 4)
                        (void)call0(0x42C108u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                } else {
                    if ((int8_t)scr[0x41u] == 1)
                        (void)call0(0x42C314u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                    if ((int8_t)scr[0x41u] == 4 && call0(0x4E5A64u, ops, 0, 0, 0, 0) != 0)
                        (void)call0(0x42C314u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                }
            } else {
                body[0x29u] = 0u;
            }

            if (body[0x49u] == 0u && body[0x4Au] == 0u) {
                int32_t yaw_v = m177_rds32(body, 0x84u);
                if (yaw_v != 0)
                    m171_wr32(body, 0x84u, (uint32_t)c181_approach(ops, yaw_v, 0, 0x1A));
                if (body[0x4Bu] == 0u && body[0x4Cu] == 0u) {
                    int32_t r = c181_approach(ops, (int32_t)m177_rds16(body, 0x262u), 0, 0x0A);
                    m177_wr16(body, 0x262u, (int16_t)r);
                }
            }

            /* Glider pitch */
            scr[0x03u] = c181_abs8((int8_t)body[0x47u]);
            scr[0x04u] = c181_abs8((int8_t)body[0x48u]);
            scr[0x00u] = (uint8_t)(scr[0x03u] - scr[0x04u]);

            if (body[0x20u] == 0u) {
                if (scr[0x03u] != 0u && body[0x3Au] == 0u) {
                    body[0x2Du] = 1u;
                    if ((int8_t)scr[0x03u] > 1) {
                        if ((int8_t)scr[0x3Eu] == 2) {
                            scr[0x03u] = c181_abs8((int8_t)body[0x47u]);
                            scr[0x04u] = c181_abs8((int8_t)body[0x48u]);
                            scr[0x00u] = (uint8_t)(scr[0x04u] - scr[0x03u]);
                            if (body[0x20u] == 0u) {
                                int16_t p260 = (int16_t)(m177_rds16(body, 0x260u) +
                                                         (int16_t)(int8_t)scr[0x00u]);
                                m177_wr16(body, 0x260u, p260);
                                m171_wr32(body, 0x7Cu,
                                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x7Cu), 0, 0x0A));
                            }
                        } else if ((int8_t)scr[0x3Eu] == 4) {
                            (void)call0(0x42CA2Cu, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                        }
                    } else {
                        if ((int8_t)scr[0x3Eu] == 1)
                            (void)call0(0x42CAE4u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                        if ((int8_t)scr[0x3Eu] == 4 && call0(0x4E5A64u, ops, 0, 0, 0, 0) != 0)
                            (void)call0(0x42CAE4u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                    }
                } else {
                    body[0x2Du] = 0u;
                }

                if (scr[0x04u] != 0u) {
                    body[0x2Eu] = 1u;
                    if ((int8_t)scr[0x04u] > 1) {
                        if ((int8_t)scr[0x3Fu] == 2) {
                            scr[0x03u] = c181_abs8((int8_t)body[0x47u]);
                            scr[0x04u] = c181_abs8((int8_t)body[0x48u]);
                            scr[0x00u] = (uint8_t)(scr[0x04u] - scr[0x03u]);
                            if (body[0x20u] == 0u) {
                                int16_t p260 = (int16_t)(m177_rds16(body, 0x260u) +
                                                         (int16_t)(int8_t)scr[0x00u]);
                                m177_wr16(body, 0x260u, p260);
                                m171_wr32(body, 0x7Cu,
                                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x7Cu), 0, 0x0A));
                            }
                        } else if ((int8_t)scr[0x3Fu] == 4) {
                            (void)call0(0x42CA2Cu, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                        }
                    } else {
                        if ((int8_t)scr[0x3Fu] == 1)
                            (void)call0(0x42CAE4u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                        if ((int8_t)scr[0x3Fu] == 4 && call0(0x4E5A64u, ops, 0, 0, 0, 0) != 0)
                            (void)call0(0x42CAE4u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                    }
                } else {
                    body[0x2Eu] = 0u;
                }

                if (body[0x49u] == 0u && body[0x4Au] == 0u &&
                    m177_rds32(body, 0x7Cu) != 0 &&
                    body[0x22u] == 0u && body[0x20u] == 0u) {
                    m171_wr32(body, 0x7Cu,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x7Cu), 0, 0x1A));
                }
            } else {
                int16_t allow_flip = 0;
                int8_t tag3f;
                m171_wr32(body, 0x7Cu,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x7Cu),
                                                  -m177_rds32(body, 0xECu), 2));
                tag3f = (int8_t)scr[0x3Fu];
                if ((tag3f != 2 && tag3f != 4) ||
                    (int8_t)body[0x48u] > 50 ||
                    (int8_t)body[0x4Bu] > 50 ||
                    (int8_t)body[0x4Cu] > 50) {
                    allow_flip = 1;
                }
                if ((body[0x4Bu] != 0u || body[0x48u] != 0u) && allow_flip != 0) {
                    c181_glider_flip_angles(body, 0);
                } else if (body[0x4Cu] != 0u && allow_flip != 0) {
                    c181_glider_flip_angles(body, 1);
                }
            }

            /* Glider roll */
            scr[0x01u] = c181_abs8((int8_t)body[0x4Bu]);
            scr[0x02u] = c181_abs8((int8_t)body[0x4Cu]);
            scr[0x00u] = (uint8_t)(scr[0x02u] - scr[0x01u]);

            if (body[0x20u] == 0u && body[0x21u] == 0u && body[0x22u] == 0u &&
                body[0x49u] == 0u && body[0x4Au] == 0u) {
                if (scr[0x01u] != 0u) {
                    body[0x2Bu] = 1u;
                    if ((int8_t)scr[0x01u] > 1) {
                        if ((int8_t)scr[0x42u] == 2) {
                            int16_t r262;
                            scr[0x01u] = c181_abs8((int8_t)body[0x4Bu]);
                            scr[0x02u] = c181_abs8((int8_t)body[0x4Cu]);
                            scr[0x00u] = (uint8_t)(scr[0x02u] - scr[0x01u]);
                            r262 = (int16_t)(m177_rds16(body, 0x262u) +
                                             (int16_t)(int8_t)scr[0x00u]);
                            m177_wr16(body, 0x262u, r262);
                            m171_wr32(body, 0x80u,
                                      (uint32_t)c181_approach(ops, m177_rds32(body, 0x80u), 0, 0x0A));
                        } else if ((int8_t)scr[0x42u] == 4) {
                            (void)call0(0x42CFE4u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                        }
                    } else {
                        if ((int8_t)scr[0x42u] == 1)
                            (void)call0(0x42D094u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                        if ((int8_t)scr[0x42u] == 4 && call0(0x4E5A64u, ops, 0, 0, 0, 0) != 0)
                            (void)call0(0x42D094u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                    }
                } else {
                    body[0x2Bu] = 0u;
                }

                if (scr[0x02u] != 0u) {
                    body[0x2Cu] = 1u;
                    if ((int8_t)scr[0x02u] > 1) {
                        if ((int8_t)scr[0x43u] == 2) {
                            int16_t r262;
                            scr[0x01u] = c181_abs8((int8_t)body[0x4Bu]);
                            scr[0x02u] = c181_abs8((int8_t)body[0x4Cu]);
                            scr[0x00u] = (uint8_t)(scr[0x02u] - scr[0x01u]);
                            r262 = (int16_t)(m177_rds16(body, 0x262u) +
                                             (int16_t)(int8_t)scr[0x00u]);
                            m177_wr16(body, 0x262u, r262);
                            m171_wr32(body, 0x80u,
                                      (uint32_t)c181_approach(ops, m177_rds32(body, 0x80u), 0, 0x0A));
                        } else if ((int8_t)scr[0x43u] == 4) {
                            (void)call0(0x42CFE4u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                        }
                    } else {
                        if ((int8_t)scr[0x43u] == 1)
                            (void)call0(0x42D094u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                        if ((int8_t)scr[0x43u] == 4 && call0(0x4E5A64u, ops, 0, 0, 0, 0) != 0)
                            (void)call0(0x42D094u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                    }
                } else {
                    body[0x2Cu] = 0u;
                }
            }

            if ((body[0x49u] == 0u && body[0x4Au] == 0u &&
                 body[0x4Bu] == 0u && body[0x4Cu] == 0u &&
                 body[0x22u] == 0u) || body[0x21u] != 0u) {
                m171_wr32(body, 0x80u,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x80u), 0, 0x0A));
                m177_wr16(body, 0x262u,
                          (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u), 0, 0x0A));
            }
            if (c181_abs32((int32_t)m177_rds16(body, 0x262u)) < 0xAA && body[0x22u] == 0u) {
                body[0x21u] = 0u;
                body[0x1Fu] = 0u;
            }

            /* Glider thrust / stall / energy */
            if (body[0x3Bu] != 0u && (m177_rds16(body, 0x58u) > 0 || body[0x17u] != 0u)) {
                int32_t dt = (int32_t)(int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
                int16_t fuel = (int16_t)(m177_rds16(body, 0x58u) - (dt >> 1));
                m177_wr16(body, 0x58u, fuel < 0 ? 0 : fuel);
                m171_wr32(g->snd_req_fa265c, 0x00u, 0x52u);
                m171_wr32(g->snd_req_fa265c, 0x04u, 1u);
                c181_snd_pos_copy(g->snd_req_fa265c, body + 0x254u);
                (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
                body[0x18u] = 1u;
                m171_wr32(body, 0x74u,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                  m177_rds32(body, body[0x19u] != 0u ? 0xCCu : 0xC0u), 2));
            } else if (body[0x47u] != 0u && body[0x3Au] != 0u) {
                m171_wr32(body, 0x74u,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u), 0, 2));
            } else {
                int16_t pitch;
                if (body[0x18u] != 0u) {
                    m171_wr32(g->snd_req_fa265c, 0x00u, 0x52u);
                    m171_wr32(g->snd_req_fa265c, 0x04u, 1u);
                    (void)call0(0x4AE940u, ops, (int32_t)(*g->sound_obj_a045a4), 0, 0, 0);
                }
                body[0x18u] = 0u;
                pitch = m177_rds16(body, 0x260u);
                if (pitch > 0x71) {
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      m177_rds32(body, 0xCCu), 6));
                } else if (pitch <= 0 && body[0x20u] == 0u) {
                    int32_t step = (pitch < -0x71) ? 2 : 1;
                    int32_t spd = c181_approach(ops, m177_rds32(body, 0x74u), 0, step);
                    m171_wr32(body, 0x74u, (uint32_t)spd);
                    if (spd <= 0xB0) {
                        int32_t yv = m177_rds32(body, 0x84u);
                        body[0x22u] = 1u;
                        m171_wr32(body, 0x74u, 0xB0u);
                        if (yv > 0x64) {
                            m171_wr32(body, 0x7Cu, 0x580u);
                            m171_wr32(body, 0x80u, (uint32_t)-0x1100);
                            m171_wr32(body, 0x84u, 0x580u);
                            body[0x1Fu] = 1u;
                        } else if (yv < -0x64) {
                            m171_wr32(body, 0x7Cu, 0x580u);
                            m171_wr32(body, 0x80u, 0x1100u);
                            m171_wr32(body, 0x84u, (uint32_t)-0x580);
                            body[0x1Fu] = 1u;
                        } else {
                            m171_wr32(body, 0x74u, 0x120u);
                            m171_wr32(body, 0x7Cu, 0x580u);
                            m171_wr32(body, 0x80u,
                                      (call0(0x4C65D9u, ops, 0, 0, 0, 0) & 1) != 0
                                      ? 0x1100u : (uint32_t)-0x1100);
                        }
                    }
                }
                if (body[0x22u] != 0u && m177_rds32(body, 0x74u) > 0x230)
                    body[0x22u] = 0u;
            }

            m171_wr32(body, 0x70u,
                      (uint32_t)c181_approach(ops, m177_rds32(body, 0x70u), 0, 0x0A));
            if (body[0x2Fu] == 0u) {
                m171_wr32(body, 0x78u,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x78u), 0, 0x0A));
            }
            m171_wr32(body, 0x23Cu,
                      (uint32_t)c181_approach(ops, m177_rds32(body, 0x23Cu), 0, 1));
            if ((call0(0x4CC55Cu, ops, 0, 0, 0, 0) & 7) == 0) {
                int16_t dt = (int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
                int16_t f = (int16_t)(m177_rds16(body, 0x58u) + dt);
                int16_t fmax = m177_rds16(body, 0x56u);
                m177_wr16(body, 0x58u, f > fmax ? fmax : f);
            }
            {
                uint8_t is_mp = (uint8_t)call0(0x455578u, ops, 0, 0, 0, 0);
                int32_t do_warn = 0;
                if (is_mp != 0u) {
                    if (call0(0x4555F0u, ops, 0, 0, 0, 0) == (int32_t)(int8_t)body[0x00u])
                        do_warn = 1;
                }
                if (!do_warn) {
                    if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) == 0u)
                        do_warn = 1;
                }
                if (do_warn) {
                    if (m177_rds32(body, 0x74u) <= 0x170 &&
                        m177_rds16(body, 0x5Eu) == 8) {
                        m171_wr32(g->snd_req_fa265c, 0x00u, 0x80u);
                        m171_wr32(g->snd_req_fa265c, 0x04u,
                                  (uint32_t)(int32_t)(int8_t)body[0x00u]);
                        c181_snd_pos_copy(g->snd_req_fa265c, body + 0x254u);
                        (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
                    } else {
                        m171_wr32(g->snd_req_fa265c, 0x04u,
                                  (uint32_t)(int32_t)(int8_t)body[0x00u]);
                        m171_wr32(g->snd_req_fa265c, 0x00u, 0x80u);
                        (void)call0(0x4AE940u, ops, (int32_t)(*g->sound_obj_a045a4),
                                    0, 0, 0);
                    }
                }
            }
        } else {
            /* Remote glider control (slot != 0) */
            int32_t f4 = m177_rds32(body, 0xF4u);
            int32_t turn_rate = f4 - ((f4 * m177_rds32(body, 0x74u)) / m177_rds32(body, 0xCCu)) / 3;
            int16_t tr16 = (int16_t)turn_rate;

            if (body[0x28u] != 0u && body[0x20u] == 0u) {
                m171_wr32(body, 0x84u,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x84u),
                                                  -(int32_t)tr16, 0x0A));
                if (body[0x21u] == 0u && body[0x1Fu] == 0u) {
                    m171_wr32(body, 0x80u, 0u);
                    m177_wr16(body, 0x262u,
                              (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u),
                                                     0x31C, 0x0A));
                }
            } else {
                body[0x28u] = 0u;
            }

            if (body[0x29u] != 0u && body[0x20u] == 0u) {
                m171_wr32(body, 0x84u,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x84u),
                                                  (int32_t)tr16, 0x0A));
                if (body[0x21u] == 0u && body[0x1Fu] == 0u) {
                    m171_wr32(body, 0x80u, 0u);
                    m177_wr16(body, 0x262u,
                              (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u),
                                                     -0x31C, 0x0A));
                }
            } else {
                body[0x29u] = 0u;
            }

            if (body[0x28u] == 0u && body[0x29u] == 0u) {
                int32_t yv = m177_rds32(body, 0x84u);
                if (yv != 0)
                    m171_wr32(body, 0x84u, (uint32_t)c181_approach(ops, yv, 0, 0x1A));
                if (body[0x2Bu] == 0u && body[0x2Cu] == 0u) {
                    m177_wr16(body, 0x262u,
                              (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u),
                                                     0, 0x0A));
                }
            }

            if (body[0x20u] == 0u) {
                if (body[0x2Du] != 0u && body[0x3Au] == 0u) {
                    m171_wr32(body, 0x7Cu,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x7Cu),
                                                      -m177_rds32(body, 0xECu), 0x0A));
                }
                if (body[0x2Eu] != 0u) {
                    m171_wr32(body, 0x7Cu,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x7Cu),
                                                      m177_rds32(body, 0xECu), 0x0A));
                }
                if (body[0x28u] == 0u && body[0x29u] == 0u &&
                    m177_rds32(body, 0x7Cu) != 0 &&
                    body[0x22u] == 0u && body[0x20u] == 0u) {
                    m171_wr32(body, 0x7Cu,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x7Cu), 0, 0x1A));
                }
            } else {
                m171_wr32(body, 0x7Cu,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x7Cu),
                                                  -m177_rds32(body, 0xECu), 2));
                /* Note: 0x429FD1 sets ax=0 before test ax,ax, so flip is unreachable here */
            }

            if (body[0x20u] == 0u && body[0x21u] == 0u && body[0x22u] == 0u &&
                body[0x28u] == 0u && body[0x29u] == 0u) {
                if (body[0x2Bu] != 0u) {
                    int32_t r = m177_rds32(body, 0x80u) + m177_rds32(body, 0xD8u);
                    int32_t lim = m177_rds32(body, 0xF0u);
                    m171_wr32(body, 0x80u, (uint32_t)(r > lim ? lim : r));
                }
                if (body[0x2Cu] != 0u) {
                    int32_t r = m177_rds32(body, 0x80u) - m177_rds32(body, 0xD8u);
                    int32_t lim = -m177_rds32(body, 0xF0u);
                    m171_wr32(body, 0x80u, (uint32_t)(r < lim ? lim : r));
                }
            }

            if ((body[0x28u] == 0u && body[0x29u] == 0u &&
                 body[0x2Bu] == 0u && body[0x2Cu] == 0u &&
                 body[0x22u] == 0u) || body[0x21u] != 0u) {
                m171_wr32(body, 0x80u,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x80u), 0, 0x0A));
                m177_wr16(body, 0x262u,
                          (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u), 0, 0x0A));
            }
            if (c181_abs32((int32_t)m177_rds16(body, 0x262u)) < 0xAA && body[0x22u] == 0u) {
                body[0x21u] = 0u;
                body[0x1Fu] = 0u;
            }

            if (body[0x18u] != 0u) {
                m171_wr32(g->snd_req_fa265c, 0x00u, 0x52u);
                m171_wr32(g->snd_req_fa265c, 0x04u,
                          (uint32_t)((int32_t)(int8_t)body[0x00u] + 0x0A));
                c181_snd_pos_copy(g->snd_req_fa265c, body + 0x254u);
                (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
                m171_wr32(body, 0x74u,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                  m177_rds32(body, body[0x19u] != 0u ? 0xCCu : 0xC0u), 2));
            } else {
                int16_t pitch;
                m171_wr32(g->snd_req_fa265c, 0x00u, 0x52u);
                m171_wr32(g->snd_req_fa265c, 0x04u,
                          (uint32_t)((int32_t)(int8_t)body[0x00u] + 0x0A));
                (void)call0(0x4AE940u, ops, (int32_t)(*g->sound_obj_a045a4), 0, 0, 0);
                pitch = m177_rds16(body, 0x260u);
                if (pitch > 0x71) {
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      m177_rds32(body, 0xCCu), 6));
                } else if (pitch <= 0 && body[0x20u] == 0u) {
                    int32_t step = (pitch < -0x71) ? 2 : 1;
                    int32_t spd = c181_approach(ops, m177_rds32(body, 0x74u), 0, step);
                    m171_wr32(body, 0x74u, (uint32_t)spd);
                    if (spd <= 0xB0) {
                        int32_t yv = m177_rds32(body, 0x84u);
                        body[0x22u] = 1u;
                        m171_wr32(body, 0x74u, 0xB0u);
                        if (yv > 0x64) {
                            m171_wr32(body, 0x7Cu, 0x580u);
                            m171_wr32(body, 0x80u, (uint32_t)-0x1100);
                            m171_wr32(body, 0x84u, 0x580u);
                            body[0x1Fu] = 1u;
                        } else if (yv < -0x64) {
                            m171_wr32(body, 0x7Cu, 0x580u);
                            m171_wr32(body, 0x80u, 0x1100u);
                            m171_wr32(body, 0x84u, (uint32_t)-0x580);
                            body[0x1Fu] = 1u;
                        } else {
                            m171_wr32(body, 0x74u, 0x120u);
                            m171_wr32(body, 0x7Cu, 0x580u);
                            m171_wr32(body, 0x80u,
                                      (call0(0x4C65D9u, ops, 0, 0, 0, 0) & 1) != 0
                                      ? 0x1100u : (uint32_t)-0x1100);
                        }
                    }
                }
                if (body[0x22u] != 0u && m177_rds32(body, 0x74u) > 0x230)
                    body[0x22u] = 0u;
            }

            m171_wr32(body, 0x70u,
                      (uint32_t)c181_approach(ops, m177_rds32(body, 0x70u), 0, 0x0A));
            if (body[0x2Fu] == 0u) {
                m171_wr32(body, 0x78u,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x78u), 0, 0x0A));
            }
            m171_wr32(body, 0x23Cu,
                      (uint32_t)c181_approach(ops, m177_rds32(body, 0x23Cu), 0, 1));
        }
    } else {
        /* Walking / jumpjet control (body[5] == 0) */
        if (body[0x32u] != 0u) {
            (void)call0(0x42F568u, ops, (int32_t)(uintptr_t)body, 0, 0, 0);
        } else if (s32 == 0) {
            /* Local walking control */
            m171_wr32(body, 0x7Cu,
                      (uint32_t)(int32_t)(int16_t)c181_approach(ops, m177_rds32(body, 0x7Cu), 0, 0x1A));
            m177_wr16(body, 0x260u,
                      (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x260u), 0, 6));

            scr[0x01u] = c181_abs8((int8_t)body[0x43u]);
            scr[0x02u] = c181_abs8((int8_t)body[0x44u]);
            scr[0x00u] = (uint8_t)(scr[0x02u] - scr[0x01u]);

            if (scr[0x01u] != 0u) {
                if ((int8_t)scr[0x01u] > 1) {
                    if ((int8_t)scr[0x3Au] == 2)
                        (void)call0(0x42D930u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                    else if ((int8_t)scr[0x3Au] == 4)
                        (void)call0(0x42DAD4u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                } else {
                    if ((int8_t)scr[0x3Au] == 1)
                        (void)call0(0x42DD84u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                    if ((int8_t)scr[0x3Au] == 4 && call0(0x4E5A64u, ops, 0, 0, 0, 0) != 0)
                        (void)call0(0x42DD84u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                }
            } else {
                body[0x28u] = 0u;
            }

            if (scr[0x02u] != 0u) {
                if ((int8_t)scr[0x02u] > 1) {
                    if ((int8_t)scr[0x3Bu] == 2)
                        (void)call0(0x42D930u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                    else if ((int8_t)scr[0x3Bu] == 4)
                        (void)call0(0x42DAD4u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                } else {
                    if ((int8_t)scr[0x3Bu] == 1)
                        (void)call0(0x42DD84u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                    if ((int8_t)scr[0x3Bu] == 4 && call0(0x4E5A64u, ops, 0, 0, 0, 0) != 0)
                        (void)call0(0x42DD84u, ops, (int32_t)(uintptr_t)body, s32, 0, 0);
                }
            } else {
                body[0x29u] = 0u;
            }

            if ((body[0x43u] == 0u && body[0x44u] == 0u) ||
                (body[0x26u] != 0u && body[0x44u] == 0u) ||
                (body[0x27u] != 0u && body[0x43u] == 0u)) {
                int32_t yv = m177_rds32(body, 0x84u);
                if (yv != 0) {
                    m171_wr32(body, 0x84u,
                              (uint32_t)c181_approach(ops, yv, 0,
                                                      body[0x19u] != 0u ? 0x1A : 0x28));
                }
                if (body[0x4Bu] == 0u) {
                    m177_wr16(body, 0x262u,
                              (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u),
                                                     0, body[0x19u] != 0u ? 2 : 0x0A));
                }
            }
            if (body[0x19u] == 0u &&
                m177_rds32(body, 0xBCu) > m177_rds32(body, 0x74u) &&
                body[0x4Bu] == 0u) {
                m177_wr16(body, 0x262u,
                          (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u), 0, 0x1A));
            }

            /* Strafe left / right */
            if (body[0x45u] != 0u && body[0x26u] == 0u) {
                if (body[0x24u] == 0u)
                    m177_wr16(body, 0x5Cu, (int16_t)(m177_rds16(body, 0x5Cu) + 1));
                if (body[0x19u] != 0u) {
                    m171_wr32(body, 0x70u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x70u),
                                                      m177_rds32(body, 0xC8u), 6));
                    m177_wr16(body, 0x262u,
                              (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u),
                                                     -0x1DD, 6));
                } else {
                    m171_wr32(body, 0x70u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x70u),
                                                      m177_rds32(body, 0xC4u), 0x0A));
                }
            } else {
                m177_wr16(body, 0x5Cu, 0);
            }

            if (body[0x46u] != 0u && body[0x27u] == 0u) {
                if (body[0x24u] == 0u)
                    m177_wr16(body, 0x5Au, (int16_t)(m177_rds16(body, 0x5Au) + 1));
                if (body[0x19u] != 0u) {
                    m171_wr32(body, 0x70u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x70u),
                                                      -m177_rds32(body, 0xC8u), 6));
                    m177_wr16(body, 0x262u,
                              (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u),
                                                     0x1DD, 6));
                } else {
                    m171_wr32(body, 0x70u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x70u),
                                                      -m177_rds32(body, 0xC4u), 0x0A));
                }
            } else {
                m177_wr16(body, 0x5Au, 0);
            }

            body[0x26u] = (m177_rds16(body, 0x5Au) > m177_rds16(body, 0x5Cu)) ? 1u : 0u;
            body[0x27u] = (m177_rds16(body, 0x5Cu) > m177_rds16(body, 0x5Au)) ? 1u : 0u;

            if (body[0x45u] == 0u && body[0x46u] == 0u) {
                int32_t vx = m177_rds32(body, 0x70u);
                if (vx != 0) {
                    if (body[0x19u] != 0u) {
                        int32_t nv = c181_approach(ops, vx, 0, 2);
                        m171_wr32(body, 0x70u, (uint32_t)(c181_abs32(nv) < 3 ? 0 : nv));
                    } else {
                        m171_wr32(body, 0x70u, (uint32_t)c181_approach(ops, vx, 0, 0x28));
                    }
                }
                if (m177_rds16(body, 0x262u) != 0) {
                    m177_wr16(body, 0x262u,
                              (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u), 0, 6));
                    m171_wr32(body, 0x80u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x80u), 0, 0x0A));
                }
            }

            /* Forward / backward */
            if (body[0x41u] != 0u) {
                body[0x25u] = 0u;
                body[0x1Eu] = 0u;
                if (body[0x19u] != 0u && m177_rds32(body, 0x2ECu) > 0x140) {
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      m177_rds32(body, 0xC8u), 6));
                    if (body[0x30u] == 0u) {
                        m171_wr32(body, 0x23Cu,
                                  (uint32_t)(int32_t)(int16_t)c181_approach(
                                      ops, m177_rds32(body, 0x23Cu), -0x155, 6));
                    }
                } else if (body[0x3Au] != 0u) {
                    body[0x23u] = 1u;
                    body[0x24u] = 0u;
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      m177_rds32(body, 0xBCu), 0x1A));
                } else {
                    body[0x23u] = 0u;
                    body[0x24u] = 1u;
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      m177_rds32(body, 0xC0u), 0x1A));
                }
            } else if (body[0x42u] != 0u) {
                body[0x25u] = 1u;
                body[0x1Eu] = 0u;
                if (body[0x19u] != 0u && m177_rds32(body, 0x2ECu) > 0x140) {
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      -m177_rds32(body, 0xC8u), 6));
                    if (body[0x30u] == 0u) {
                        m171_wr32(body, 0x23Cu,
                                  (uint32_t)(int32_t)(int16_t)c181_approach(
                                      ops, m177_rds32(body, 0x23Cu), 0x155, 6));
                    }
                } else if (body[0x3Au] != 0u) {
                    body[0x23u] = 1u;
                    body[0x24u] = 0u;
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      -m177_rds32(body, 0xBCu), 0x1A));
                } else {
                    body[0x23u] = 0u;
                    body[0x24u] = 1u;
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      (-m177_rds32(body, 0xC0u)) >> 1, 0x1A));
                }
            } else {
                if (body[0x24u] != 0u)
                    body[0x1Eu] = 1u;
                body[0x23u] = 0u;
                body[0x25u] = 0u;
                body[0x24u] = 0u;
                if (body[0x19u] != 0u) {
                    int32_t nv = c181_approach(ops, m177_rds32(body, 0x74u), 0, 6);
                    m171_wr32(body, 0x74u, (uint32_t)(c181_abs32(nv) < 3 ? 0 : nv));
                } else {
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u), 0, 0x12));
                }
            }

            if (body[0x19u] != 0u && m177_rds32(body, 0x2ECu) > 0x140) {
                m177_wr16(body, 0x260u,
                          (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x260u), 0, 1));
                if (body[0x41u] == 0u && body[0x42u] == 0u) {
                    m171_wr32(body, 0x23Cu,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x23Cu), 0, 1));
                } else if (body[0x30u] != 0u) {
                    m171_wr32(body, 0x23Cu,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x23Cu), 0, 0x0A));
                }
            } else {
                m177_wr16(body, 0x260u,
                          (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x260u), 0, 1));
                m171_wr32(body, 0x23Cu,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x23Cu), 0, 2));
            }

            /* Key 0x61: 180-degree quick turn */
            if ((uint8_t)call0(0x4CDC84u, ops, 0x61, s32, 0, 0) != 0u &&
                body[0x2Au] == 0u) {
                body[0x2Au] = 1u;
                m177_wr16(body, 0x68u, 0);
                body[0x265u] = (uint8_t)(body[0x265u] + 8u);
            }
            if (body[0x2Au] != 0u) {
                int16_t dt = (int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
                int16_t qt = (int16_t)(m177_rds16(body, 0x68u) + dt);
                m177_wr16(body, 0x68u, qt);
                m171_wr32(body, 0x388u, 6u);
                m171_wr32(body, 0x38Cu, 2u);
                if (qt > 0x64)
                    body[0x2Au] = 0u;
            }

            /* Jumpjet thrust / gravity */
            if (body[0x3Bu] != 0u && body[0x32u] == 0u &&
                (m177_rds16(body, 0x58u) > 0 || body[0x17u] != 0u)) {
                int16_t dt = (int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
                int16_t fuel;
                body[0x23u] = 0u;
                body[0x24u] = 0u;
                fuel = (int16_t)(m177_rds16(body, 0x58u) - dt);
                m177_wr16(body, 0x58u, fuel);
                m171_wr32(g->snd_req_fa265c, 0x04u, 1u);
                c181_snd_pos_copy(g->snd_req_fa265c, body + 0x254u);
                m171_wr32(g->snd_req_fa265c, 0x00u, 0x52u);
                (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
                body[0x18u] = 1u;
                if (m177_rds16(body, 0x58u) < 0)
                    m177_wr16(body, 0x58u, 0);
                m171_wr32(body, 0x78u,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x78u),
                                                  m177_rds32(body, 0xC8u), 6));
                if (body[0x41u] != 0u || body[0x42u] != 0u ||
                    body[0x43u] != 0u || body[0x44u] != 0u) {
                    int32_t ny = call0(0x4C6404u, ops,
                                       (int32_t)m177_rds16(body, 0x274u),
                                       (int32_t)m177_rds16(body, 0x264u), 0x12, 0);
                    m177_wr16(body, 0x274u, (int16_t)ny);
                }
            } else {
                if (body[0x18u] != 0u) {
                    m171_wr32(g->snd_req_fa265c, 0x00u, 0x52u);
                    m171_wr32(g->snd_req_fa265c, 0x04u, 1u);
                    (void)call0(0x4AE940u, ops, (int32_t)(*g->sound_obj_a045a4), 0, 0, 0);
                }
                body[0x18u] = 0u;
                if (m177_rds32(body, 0x2ECu) <= 5) {
                    if ((call0(0x4CC55Cu, ops, 0, 0, 0, 0) & 1) != 0) {
                        int16_t dt = (int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
                        int16_t f = (int16_t)(m177_rds16(body, 0x58u) + dt);
                        int16_t fmax = m177_rds16(body, 0x56u);
                        m177_wr16(body, 0x58u, f > fmax ? fmax : f);
                    }
                } else {
                    if ((call0(0x4CC55Cu, ops, 0, 0, 0, 0) & 7) == 0) {
                        int16_t dt = (int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
                        int16_t f = (int16_t)(m177_rds16(body, 0x58u) + dt);
                        int16_t fmax = m177_rds16(body, 0x56u);
                        m177_wr16(body, 0x58u, f > fmax ? fmax : f);
                    }
                }
                if (body[0x19u] != 0u &&
                    m177_rds32(body, 0x25Cu) - 0x60 > m177_rds32(body, 0x2F0u)) {
                    int32_t vz = m177_rds32(body, 0x78u) - 0x40;
                    int32_t vmin = -m177_rds32(body, 0xD0u);
                    m171_wr32(body, 0x78u, (uint32_t)(vz < vmin ? vmin : vz));
                }
            }
        } else {
            /* Remote walking control (slot != 0) */
            m171_wr32(body, 0x7Cu,
                      (uint32_t)(int32_t)(int16_t)c181_approach(ops, m177_rds32(body, 0x7Cu), 0, 0x1A));
            m177_wr16(body, 0x260u,
                      (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x260u), 0, 6));

            if (body[0x28u] != 0u) {
                body[0x29u] = 0u;
                body[0x28u] = 1u;
                if (body[0x19u] != 0u) {
                    m171_wr32(body, 0x84u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x84u),
                                                      -m177_rds32(body, 0xF4u), 0x0A));
                    m177_wr16(body, 0x262u,
                              (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u),
                                                     0x1DD, 0x0A));
                } else {
                    m171_wr32(body, 0x84u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x84u),
                                                      -m177_rds32(body, 0xE8u), 6));
                    if (m177_rds32(body, 0xBCu) < m177_rds32(body, 0x74u)) {
                        m177_wr16(body, 0x262u,
                                  (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u),
                                                         0x1DD, 0x0A));
                    }
                }
            }

            if (body[0x29u] != 0u) {
                body[0x28u] = 0u;
                body[0x29u] = 1u;
                if (body[0x19u] != 0u) {
                    m171_wr32(body, 0x84u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x84u),
                                                      m177_rds32(body, 0xF4u), 0x0A));
                    m177_wr16(body, 0x262u,
                              (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u),
                                                     -0x1DD, 6));
                } else {
                    m171_wr32(body, 0x84u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x84u),
                                                      m177_rds32(body, 0xE8u), 6));
                    if (m177_rds32(body, 0xBCu) < m177_rds32(body, 0x74u)) {
                        m177_wr16(body, 0x262u,
                                  (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u),
                                                         -0x1DD, 0x0A));
                    }
                }
            }

            if ((body[0x28u] == 0u && body[0x29u] == 0u) ||
                (body[0x26u] != 0u && body[0x29u] == 0u) ||
                (body[0x27u] != 0u && body[0x28u] == 0u)) {
                int32_t yv = m177_rds32(body, 0x84u);
                if (yv != 0) {
                    m171_wr32(body, 0x84u,
                              (uint32_t)c181_approach(ops, yv, 0,
                                                      body[0x19u] != 0u ? 0x1A : 0x28));
                }
                if (body[0x2Cu] == 0u && body[0x2Bu] == 0u) {
                    m177_wr16(body, 0x262u,
                              (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u),
                                                     0, body[0x19u] != 0u ? 2 : 0x0A));
                }
            }
            if (body[0x19u] == 0u &&
                m177_rds32(body, 0xBCu) > m177_rds32(body, 0x74u) &&
                body[0x4Bu] == 0u) {
                m177_wr16(body, 0x262u,
                          (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u), 0, 0x1A));
            }

            if (body[0x27u] != 0u && body[0x26u] == 0u) {
                if (body[0x24u] == 0u)
                    m177_wr16(body, 0x5Cu, (int16_t)(m177_rds16(body, 0x5Cu) + 1));
                if (body[0x19u] != 0u) {
                    m171_wr32(body, 0x70u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x70u),
                                                      m177_rds32(body, 0xC8u), 6));
                    m177_wr16(body, 0x262u,
                              (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u),
                                                     -0x1DD, 6));
                } else {
                    m171_wr32(body, 0x70u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x70u),
                                                      m177_rds32(body, 0xC4u), 0x0A));
                }
            } else {
                m177_wr16(body, 0x5Cu, 0);
            }

            if (body[0x26u] != 0u && body[0x27u] == 0u) {
                if (body[0x24u] == 0u)
                    m177_wr16(body, 0x5Au, (int16_t)(m177_rds16(body, 0x5Au) + 1));
                if (body[0x19u] != 0u) {
                    m171_wr32(body, 0x70u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x70u),
                                                      -m177_rds32(body, 0xC8u), 6));
                    m177_wr16(body, 0x262u,
                              (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u),
                                                     0x1DD, 6));
                } else {
                    m171_wr32(body, 0x70u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x70u),
                                                      -m177_rds32(body, 0xC4u), 0x0A));
                }
            } else {
                m177_wr16(body, 0x5Au, 0);
            }

            body[0x26u] = (m177_rds16(body, 0x5Au) > m177_rds16(body, 0x5Cu)) ? 1u : 0u;
            body[0x27u] = (m177_rds16(body, 0x5Cu) > m177_rds16(body, 0x5Au)) ? 1u : 0u;

            if (body[0x26u] == 0u && body[0x27u] == 0u) {
                int32_t vx = m177_rds32(body, 0x70u);
                if (vx != 0) {
                    if (body[0x19u] != 0u) {
                        int32_t nv = c181_approach(ops, vx, 0, 2);
                        m171_wr32(body, 0x70u, (uint32_t)(c181_abs32(nv) < 3 ? 0 : nv));
                    } else {
                        m171_wr32(body, 0x70u, (uint32_t)c181_approach(ops, vx, 0, 0x28));
                    }
                }
                if (m177_rds16(body, 0x262u) != 0) {
                    m177_wr16(body, 0x262u,
                              (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x262u), 0, 6));
                    m171_wr32(body, 0x80u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x80u), 0, 0x0A));
                }
            }

            if ((body[0x23u] != 0u || body[0x24u] != 0u) && body[0x25u] == 0u) {
                body[0x1Eu] = 0u;
                if (body[0x19u] != 0u && m177_rds32(body, 0x2ECu) > 0x140) {
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      m177_rds32(body, 0xC8u), 6));
                } else if (body[0x23u] != 0u) {
                    body[0x23u] = 1u;
                    body[0x24u] = 0u;
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      m177_rds32(body, 0xBCu), 0x1A));
                } else {
                    body[0x24u] = 1u;
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      m177_rds32(body, 0xC0u), 0x1A));
                }
            } else if (body[0x25u] != 0u) {
                body[0x25u] = 1u;
                body[0x1Eu] = 0u;
                if (body[0x19u] != 0u && m177_rds32(body, 0x2ECu) > 0x140) {
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      -m177_rds32(body, 0xC8u), 6));
                } else if (body[0x23u] != 0u) {
                    body[0x23u] = 1u;
                    body[0x24u] = 0u;
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      -m177_rds32(body, 0xBCu), 0x1A));
                } else {
                    body[0x24u] = 1u;
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u),
                                                      (-m177_rds32(body, 0xC0u)) >> 1, 0x1A));
                }
            } else {
                if (body[0x24u] != 0u)
                    body[0x1Eu] = 1u;
                body[0x23u] = 0u;
                body[0x25u] = 0u;
                body[0x24u] = 0u;
                if (body[0x19u] != 0u) {
                    int32_t nv = c181_approach(ops, m177_rds32(body, 0x74u), 0, 6);
                    m171_wr32(body, 0x74u, (uint32_t)(c181_abs32(nv) < 3 ? 0 : nv));
                } else {
                    m171_wr32(body, 0x74u,
                              (uint32_t)c181_approach(ops, m177_rds32(body, 0x74u), 0, 0x12));
                }
            }

            m177_wr16(body, 0x260u,
                      (int16_t)c181_approach(ops, (int32_t)m177_rds16(body, 0x260u), 0, 2));
            m171_wr32(body, 0x23Cu,
                      (uint32_t)c181_approach(ops, m177_rds32(body, 0x23Cu), 0, 2));

            if (body[0x18u] != 0u && body[0x32u] == 0u) {
                int32_t ny;
                body[0x23u] = 0u;
                body[0x24u] = 0u;
                m171_wr32(g->snd_req_fa265c, 0x00u, 0x52u);
                m171_wr32(g->snd_req_fa265c, 0x04u,
                          (uint32_t)((int32_t)(int8_t)body[0x00u] + 0x0A));
                c181_snd_pos_copy(g->snd_req_fa265c, body + 0x254u);
                (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
                m171_wr32(body, 0x78u,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x78u),
                                                  m177_rds32(body, 0xC8u), 6));
                ny = call0(0x4C6404u, ops,
                           (int32_t)m177_rds16(body, 0x274u),
                           (int32_t)m177_rds16(body, 0x264u), 0x12, 0);
                m177_wr16(body, 0x274u, (int16_t)ny);
            } else {
                m171_wr32(g->snd_req_fa265c, 0x04u,
                          (uint32_t)((int32_t)(int8_t)body[0x00u] + 0x0A));
                m171_wr32(g->snd_req_fa265c, 0x00u, 0x52u);
                (void)call0(0x4AE940u, ops, (int32_t)(*g->sound_obj_a045a4), 0, 0, 0);
                if (body[0x19u] != 0u &&
                    m177_rds32(body, 0x25Cu) - 0x60 > m177_rds32(body, 0x2F0u)) {
                    int32_t vz = m177_rds32(body, 0x78u) - 0x40;
                    int32_t vmin = -m177_rds32(body, 0xD0u);
                    m171_wr32(body, 0x78u, (uint32_t)(vz < vmin ? vmin : vz));
                }
            }
        }
    }

    /* Common physics integration & post-collision tail (0x42B162..) */
    if (body[0x19u] == 0u || body[0x05u] != 0u || body[0x32u] != 0u) {
        memcpy(body + 0x270u, body + 0x260u, 6u);
    }

    (void)call0(0x42B9D4u, ops, (int32_t)(uintptr_t)body, 0, 0, 0);
    (void)call0(0x42BBCCu, ops, (int32_t)(uintptr_t)body, 0, 0, 0);
    (void)call0(0x42F8E0u, ops, (int32_t)(uintptr_t)body, 0, 0, 0);

    memcpy(body + 0x278u, body + 0x254u, 12u);
    memcpy(body + 0x88u, body + 0x70u, 12u);
    memcpy(body + 0x284u, body + 0x260u, 6u);

    {
        uint32_t old_air = (uint32_t)m172_rd16(body, 0x60u);
        int32_t old_vz = m177_rds32(body, 0x78u);
        int16_t pitch = m177_rds16(body, 0x260u);

        if (pitch < -0x400)
            body[0x20u] = 1u;
        if (c181_abs32((int32_t)m177_rds16(body, 0x260u)) < 0x400 &&
            body[0x20u] != 0u) {
            body[0x20u] = 0u;
            if (body[0x47u] == 0u)
                m171_wr32(body, 0x7Cu, 0u);
        }
        if (m177_rds16(body, 0x260u) > 0x400 && body[0x20u] == 0u) {
            m171_wr32(body, 0x7Cu, 0u);
            m177_wr16(body, 0x260u, 0x400);
        }
        if (c181_abs32((int32_t)m177_rds16(body, 0x262u)) > 0x400)
            body[0x1Fu] = 1u;

        /* Ground contact & landing fall damage */
        if (m177_rds32(body, 0x25Cu) - 0x60 <= m177_rds32(body, 0x2F0u)) {
            if (body[0x19u] != 0u && (int32_t)m172_rd16(body, 0x60u) > 7 &&
                m177_rds32(body, 0x78u) < -0x140) {
                int32_t vz = m177_rds32(body, 0x78u);
                body[0x1Du] = 1u;
                if (vz < -0x5E0) {
                    int32_t dmg = -(((vz * 100) / 0xEB) / 16);
                    body[0x39u] = (uint8_t)dmg;
                }
            }
            if (m177_rds32(body, 0x2F0u) - m177_rds32(body, 0x25Cu) < 0x140) {
                m171_wr32(body, 0x25Cu,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x25Cu),
                                                  m177_rds32(body, 0x2F0u) + 0x60, 0x1A));
            }
            if (m177_rds32(body, 0x78u) < 0)
                m171_wr32(body, 0x78u, 0u);
            m177_wr16(body, 0x60u, 0);
            body[0x19u] = 0u;
        } else if (body[0x19u] == 0u && body[0x18u] == 0u &&
                   m177_rds32(body, 0x78u) <= 0 &&
                   m177_rds32(body, 0x2ECu) < 0xA0) {
            if (m177_rds32(body, 0x2F0u) - m177_rds32(body, 0x25Cu) < 0x140) {
                m171_wr32(body, 0x25Cu,
                          (uint32_t)c181_approach(ops, m177_rds32(body, 0x25Cu),
                                                  m177_rds32(body, 0x2F0u) + 0x60, 0x1A));
            }
        } else {
            body[0x19u] = 1u;
            m177_wr16(body, 0x60u, (int16_t)(m172_rd16(body, 0x60u) + 1u));
        }

        /* Landing thud sound 0x49 */
        if (body[0x1Au] != 0u && body[0x19u] == 0u && (int32_t)old_air > 3) {
            int32_t vol = (-old_vz) / 0x11;
            int32_t bslot = (int32_t)(int8_t)body[0x00u];
            m171_wr32(g->snd_req_fa265c, 0x00u, 0x49u);
            if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u &&
                call0(0x4555F0u, ops, 0, 0, 0, 0) != bslot) {
                vol = (vol * 2) / 3;
                if (vol <= 0x11) vol = 0x11;
                if (vol > 0x63) vol = 0x63;
                if (vol <= 0) vol = 0;
            } else {
                if (vol <= 0x23) vol = 0x23;
                if (vol > 0x63) vol = 0x63;
                if (vol <= 0) vol = 0;
            }
            m171_wr32(g->snd_req_fa265c, 0x0Cu, (uint32_t)vol);
            c181_snd_pos_copy(g->snd_req_fa265c, body + 0x254u);
            m171_wr32(g->snd_req_fa265c, 0x04u, (uint32_t)bslot);
            (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
        }
        body[0x1Au] = body[0x19u];
    }

    /* Fall damage application (body[0x39]) */
    if (body[0x39u] != 0u) {
        int32_t max_d = ((m177_rds32(body, 0xD0u) * 100) / 0xEB) / 16;
        int32_t raw_d = (int32_t)(int8_t)body[0x39u];
        int16_t d_hi = (int16_t)((raw_d * 10) / max_d);
        int16_t d_lo = (int16_t)((raw_d * 8) / max_d);
        int32_t bslot = (int32_t)(int8_t)body[0x00u];
        uint8_t *rec;

        if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u) {
            if (call0(0x4555F0u, ops, 0, 0, 0, 0) == bslot) {
                ow_cb_args a;
                rec = (uint8_t *)(uintptr_t)(uint32_t)call0(
                    0x47271Cu, ops, bslot, 0, 0, 0);
                memset(&a, 0, sizeof a);
                a.eax = bslot;
                a.edx = 0x64;
                a.ebx = (int32_t)d_hi;
                a.ecx = (int32_t)d_lo;
                a.stack[0] = 0;
                a.stack[1] = 0x64;
                a.stack[2] = (int32_t)m177_rds16(rec, 0x38u);
                (void)ops->call_regs(0x472728u, &a);
            } else {
                rec = (uint8_t *)(uintptr_t)(uint32_t)call0(
                    0x47271Cu, ops, bslot, 0, 0, 0);
                ops->vcall08(rec, 0x64, (int32_t)d_hi, (int32_t)d_lo, NULL);
            }
        } else {
            rec = (uint8_t *)(uintptr_t)(uint32_t)call0(
                0x47271Cu, ops, bslot, 0, 0, 0);
            ops->vcall08(rec, 0x64, (int32_t)d_hi, (int32_t)d_lo, NULL);
        }

        rec = (uint8_t *)(uintptr_t)(uint32_t)call0(
            0x47271Cu, ops, bslot, 0, 0, 0);
        if (rec[0x76u] == 0u) {
            uint32_t sid;
            rec = (uint8_t *)(uintptr_t)(uint32_t)call0(
                0x47271Cu, ops, bslot, 0, 0, 0);
            sid = 0x30u + ((int8_t)rec[0x46u] == 0 ? 1u : 0u);
            m171_wr32(g->snd_req_fa265c, 0x00u, sid);
            if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u &&
                call0(0x4555F0u, ops, 0, 0, 0, 0) != bslot) {
                m171_wr32(g->snd_req_fa265c, 0x0Cu, 0x41u);
            }
            c181_snd_pos_copy(g->snd_req_fa265c, body + 0x254u);
            (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
        }
        body[0x39u] = 0u;
    }

    /* Crouch / idle timer / posture */
    if ((uint8_t)call0(0x4CDC84u, ops, 0x31, s32, 0, 0) != 0u ||
        (uint8_t)call0(0x4CDC84u, ops, 0x6E, s32, 0, 0) != 0u) {
        body[0x30u] = 1u;
    } else {
        body[0x30u] = 0u;
    }

    if ((uint8_t)call0(0x4CDC6Cu, ops, s32, 0, 0, 0) != 0u ||
        body[0x3Du] != 0u || body[0x3Eu] != 0u ||
        body[0x3Fu] != 0u || body[0x40u] != 0u) {
        m177_wr16(body, 0x66u, 0x258);
        m177_wr16(body, 0x64u, 0);
    } else {
        int16_t dt = (int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
        m177_wr16(body, 0x64u, (int16_t)(m177_rds16(body, 0x64u) + dt));
    }

    if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) == 0u ||
        (int32_t)(int8_t)body[0x00u] == call0(0x4555F0u, ops, 0, 0, 0, 0)) {
        (void)call0(0x416434u, ops, (int32_t)(uintptr_t)body, 0, 0, 0);
    }

    /* Shadow object */
    {
        uint8_t *shd = (uint8_t *)(uintptr_t)m171_rd32(body, 0xFCu);
        if (shd != NULL) {
            uint8_t *obj = (uint8_t *)(uintptr_t)m171_rd32(body, 0xF8u);
            if (m171_rd32(obj, 0x0Cu) != 0u) {
                (void)call0(0x4C5DB0u, ops, (int32_t)(uintptr_t)(body + 0x260u),
                            (int32_t)(uintptr_t)(shd + 0xB4u), 0, 0);
                m171_wr32(shd, 0xECu, m171_rd32(body, 0x254u));
                m171_wr32(shd, 0xF0u, m171_rd32(body, 0x258u));
                m171_wr32(shd, 0xF4u, m171_rd32(body, 0x2F0u));
                m171_wr32(shd, 0x0Cu, 1u);
            } else {
                m171_wr32(shd, 0x0Cu, 0u);
            }
        }
    }

    /* Key 0x56: flashlight */
    if ((uint8_t)call0(0x4CDC84u, ops, 0x56, s32, 0, 0) != 0u &&
        m171_rd32(body, 0x6Cu) != 0u) {
        if (*g->light_latch_527b38 != 0) {
            int32_t lgt = (int32_t)m171_rd32(body, 0x6Cu);
            *g->light_latch_527b38 = 0;
            if (body[0x06u] != 0u) {
                body[0x06u] = 0u;
                (void)call0(0x4E723Cu, ops, lgt, 0, 0, 0);
            } else {
                uint8_t *w;
                body[0x06u] = 1u;
                w = (uint8_t *)(uintptr_t)(uint32_t)call0(0x4843D4u, ops, 0, 0, 0, 0);
                (void)call0(0x4E723Cu, ops, lgt, (int32_t)m171_rd32(w, 0x3BD0u), 0, 0);
            }
        }
    } else {
        *g->light_latch_527b38 = 1;
    }
    if (body[0x06u] != 0u) {
        (void)call0(0x4E71DCu, ops, (int32_t)m171_rd32(body, 0x6Cu),
                    (int32_t)(uintptr_t)(body + 0x254u), 0, 0);
    }

    /* Key 0x65: sex-change easter egg */
    if ((uint8_t)call0(0x4CDC84u, ops, 0x65, s32, 0, 0) != 0u) {
        if (*g->sex_latch_527b3c != 0) {
            int32_t rec;
            *g->sex_latch_527b3c = 0;
            rec = call0(0x47271Cu, ops, (int32_t)(int8_t)body[0x00u], 0, 0, 0);
            (void)call0(0x4740E4u, ops, rec, (int32_t)(uintptr_t)g->str_sex_520c20, 0, 0);
            body[0x02u] = (body[0x02u] == 0u) ? 1u : 0u;
        }
    } else {
        *g->sex_latch_527b3c = 1;
    }

    /* Underwater bubbles (0x42B7AF: test eax, edx with bit0!) */
    {
        int32_t r = call0(0x4C65D9u, ops, 0, 0, 0, 0);
        int32_t hit = ((r & 7) == 0) ? 1 : 0;
        if (((int32_t)(int8_t)body[0x07u] & hit) != 0) {
            int32_t bpos[3], bvel[3];
            bpos[0] = (call0(0x4C65D9u, ops, 0, 0, 0, 0) & 0x1F) + m177_rds32(body, 0x254u) - 0x10;
            bpos[1] = (call0(0x4C65D9u, ops, 0, 0, 0, 0) & 0x1F) + m177_rds32(body, 0x258u) - 0x10;
            bpos[2] = (call0(0x4C65D9u, ops, 0, 0, 0, 0) & 0x1F) + m177_rds32(body, 0x25Cu) - 0x10;
            bvel[0] = 0;
            bvel[1] = 0;
            bvel[2] = 4;
            (void)call0(0x431E0Cu, ops, (int32_t)(uintptr_t)bpos,
                        (int32_t)(uintptr_t)bvel, 0x20, 0x16);
        }
    }

    /* CTF flag carrier / thruster visual attachments (body[0x34..0x36]) */
    if (body[0x34u] != 0u) {
        if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u) {
            int32_t src[3] = { 0x20, 0x60, 0 };
            int32_t dst[3];
            (void)call0(0x4C6684u, ops, (int32_t)(uintptr_t)(body + 0x28Cu),
                        (int32_t)(uintptr_t)src, (int32_t)(uintptr_t)dst, 0);
            dst[0] += m177_rds32(body, 0x254u);
            dst[1] += m177_rds32(body, 0x258u);
            dst[2] += m177_rds32(body, 0x25Cu);
            (void)call0(0x422FE4u, ops, (int32_t)(uintptr_t)dst, 0, 0, 0);
            (void)call0(0x423148u, ops, 1, 0, 0, 0);
        }
    } else if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u &&
               call0(0x4556F8u, ops, 0, 0, 0, 0) == 2) {
        (void)call0(0x423148u, ops, 0, 0, 0, 0);
    }

    if (body[0x35u] != 0u) {
        int32_t src[3] = { -0x19, -0x18, 0 };
        int32_t dst[3];
        (void)call0(0x4C6684u, ops, (int32_t)(uintptr_t)(body + 0x28Cu),
                    (int32_t)(uintptr_t)src, (int32_t)(uintptr_t)dst, 0);
        dst[0] += m177_rds32(body, 0x254u);
        dst[1] += m177_rds32(body, 0x258u);
        dst[2] += m177_rds32(body, 0x25Cu);
        (void)call0(0x422B50u, ops, 0, (int32_t)(uintptr_t)dst, 0, 0);
        (void)call0(0x422BA0u, ops, 0, (int32_t)(uintptr_t)(body + 0x260u), 0, 0);
    }

    if (body[0x36u] != 0u) {
        int32_t src[3] = { 0x19, -0x18, 0 };
        int32_t dst[3];
        (void)call0(0x4C6684u, ops, (int32_t)(uintptr_t)(body + 0x28Cu),
                    (int32_t)(uintptr_t)src, (int32_t)(uintptr_t)dst, 0);
        dst[0] += m177_rds32(body, 0x254u);
        dst[1] += m177_rds32(body, 0x258u);
        dst[2] += m177_rds32(body, 0x25Cu);
        (void)call0(0x422B50u, ops, 1, (int32_t)(uintptr_t)dst, 0, 0);
        (void)call0(0x422BA0u, ops, 1, (int32_t)(uintptr_t)(body + 0x260u), 0, 0);
    }

    body[0x1Cu] = body[0x1Bu];
    body[0x1Bu] = 0u;
}

static float c181_target_scale(const uint8_t *p, const ow_close181_globals *g)
{
    double bonus = (m177_rds32(p, 0x4624u) > 0 ? 1.0 : 0.0) * (*g->dbl_50_522074);
    double base = (double)(*g->sig_scale_748508) * (*g->dbl_001_52207c);
    return (float)(bonus + base);
}

static void c181_target_lock_pass(uint8_t *p, uint8_t *obj,
                                  const ow_close181_globals *g,
                                  const ow_close181_ops *ops,
                                  int check_id_change)
{
    if (p[0x45F4u] != 0u) {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)(p + 0x45ECu);
        a.edx = (int32_t)(uintptr_t)(p + 0x298u);
        a.stack[0] = c181_f32_bits(c181_target_scale(p, g));
        (void)ops->call_regs(0x44F21Cu, &a);
    }
    if (p[0x45F4u] == 0u) {
        if ((int8_t)p[0x460Bu] == 1) {
            m171_wr32(g->snd_req_fa265c, 0x00u, 0x66u);
            (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
        }
        p[0x460Bu] = 0u;
    }
    if (m172_rd16(p, 0x4610u) == 0u) {
        if ((uint8_t)call0(0x4CDC84u, ops, 0x40, 0, 0, 0) != 0u) {
            int16_t old_id = m177_rds16(p, 0x45F6u);
            ow_cb_args a;
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)(obj + 0xB4u);
            a.edx = (int32_t)(uintptr_t)(p + 0x298u);
            a.ebx = (int32_t)(uintptr_t)(p + 0x45ECu);
            a.stack[0] = c181_f32_bits(c181_target_scale(p, g));
            (void)ops->call_regs(0x436390u, &a);
            if (p[0x45F4u] != 0u) {
                if ((int8_t)p[0x460Bu] == 0 ||
                    (check_id_change && m177_rds16(p, 0x45F6u) != old_id)) {
                    m171_wr32(g->snd_req_fa265c, 0x00u, 0x47u);
                    (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
                }
                p[0x460Bu] = 1u;
            }
        } else if (p[0x460Bu] == 0u) {
            ow_cb_args a;
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)(obj + 0xB4u);
            a.edx = (int32_t)(uintptr_t)(p + 0x298u);
            a.ebx = (int32_t)(uintptr_t)(p + 0x45ECu);
            a.stack[0] = c181_f32_bits(c181_target_scale(p, g));
            (void)ops->call_regs(0x436554u, &a);
        } else if ((uint8_t)call0(0x4CDC84u, ops, 0x41, 0, 0, 0) != 0u) {
            p[0x45F4u] = 0u;
            p[0x460Bu] = 0u;
            m171_wr32(g->snd_req_fa265c, 0x00u, 0x66u);
            (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
        }
    }
    if (p[0x45F4u] != 0u && p[0x460Bu] != 0u) {
        uint8_t marker[0x74];
        const uint8_t *tpos = (const uint8_t *)(uintptr_t)m171_rd32(p, 0x45FCu);
        (void)call0(0x43E598u, ops, (int32_t)(uintptr_t)marker, 0, 0, 0);
        memcpy(marker + 0x04u, tpos, 12u);
        marker[0x10u] = (p[0x460Bu] == 0u) ? 1u : 0u;
        m177_wr16(marker, 0x02u, 2);
        (void)call0(0x441340u, ops, (int32_t)(uintptr_t)(p + 0x56Cu),
                    (int32_t)(uintptr_t)marker, 0, 0);
    }
}

/* 0x46E974: player_local_actions_tick(slot EAX, dt_ticks EDX) */
void ow_player_local_actions_tick(int32_t slot, int32_t dt_ticks,
                                  const ow_close181_globals *g,
                                  const ow_close181_ops *ops)
{
    uint8_t *p = g->players_72365c + (size_t)slot * 0x48E4u;
    int32_t *cam_pos = (int32_t *)(uintptr_t)(uint32_t)call0(
        0x4E1D00u, ops, 0, 0, 0, 0);
    void *cam_mat = (void *)(uintptr_t)(uint32_t)call0(
        0x4E1D20u, ops, 0, slot, 0, 0);
    uint8_t *obj;
    int32_t dx = 0, dz = 0;
    int32_t mat36[12];
    int32_t fire_slot;
    int32_t i;

    /* 1. Powerup timers */
    if (m177_rds32(p, 0x1Cu) > 0)
        m171_wr32(p, 0x1Cu, (uint32_t)(m177_rds32(p, 0x1Cu) - dt_ticks));

    if (m177_rds32(p, 0x4624u) > 0) {
        int32_t t = m177_rds32(p, 0x4624u);
        if (t > 0x12C && t - dt_ticks <= 0x12C) {
            (void)call0(0x4740E4u, ops, (int32_t)(uintptr_t)p,
                        (int32_t)(uintptr_t)g->msg_shield_747dfc, 0, 0);
        }
        t = m177_rds32(p, 0x4624u) - dt_ticks;
        m171_wr32(p, 0x4624u, (uint32_t)(t < 0 ? 0 : t));
    }

    if (m177_rds32(p, 0x4620u) > 0) {
        int32_t t = m177_rds32(p, 0x4620u);
        if (t > 0x12C && t - dt_ticks <= 0x12C) {
            (void)call0(0x4740E4u, ops, (int32_t)(uintptr_t)p,
                        (int32_t)(uintptr_t)g->msg_cloak_747d7c, 0, 0);
        }
        t = m177_rds32(p, 0x4620u) - dt_ticks;
        m171_wr32(p, 0x4620u, (uint32_t)(t < 0 ? 0 : t));
    }

    obj = (uint8_t *)(uintptr_t)m171_rd32(p, 0x04u);

    /* 2. Weapon cycling keys (0x32 next, 0x33 prev, 0x34..0x39 & 0x6F direct) */
    if (m172_rd16(p, 0x4610u) == 0u &&
        (uint8_t)call0(0x4CDC84u, ops, 0x32, 0, 0, 0) != 0u) {
        if ((int8_t)p[0x55Eu] == 0) {
            m171_wr32(g->snd_req_fa265c, 0x00u, 0x5Fu);
            c181_snd_pos_copy(g->snd_req_fa265c, p + 0x298u);
            (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
            p[0x55Cu] = (uint8_t)(p[0x55Cu] + 1u);
            if ((int8_t)p[0x55Cu] > 5)
                p[0x55Cu] = 0u;
            while ((int8_t)p[0x55Cu] > 0) {
                uint8_t *w = p + 0x40Cu + (size_t)(int8_t)p[0x55Cu] * 0x38u;
                if (call0(0x4753F0u, ops, (int32_t)(uintptr_t)w, 0, 0, 0) == 0)
                    break;
                p[0x55Cu] = (uint8_t)(p[0x55Cu] + 1u);
                if ((int8_t)p[0x55Cu] > 5)
                    p[0x55Cu] = 0u;
            }
        }
        if ((int8_t)p[0x55Cu] >= (int8_t)p[0x55Du])
            p[0x55Cu] = 0u;
        p[0x55Eu] = 1u;
    } else if (m172_rd16(p, 0x4610u) == 0u &&
               (uint8_t)call0(0x4CDC84u, ops, 0x33, 0, 0, 0) != 0u) {
        if ((int8_t)p[0x55Eu] == 0) {
            m171_wr32(g->snd_req_fa265c, 0x00u, 0x5Fu);
            c181_snd_pos_copy(g->snd_req_fa265c, p + 0x298u);
            (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
            p[0x55Cu] = (uint8_t)(p[0x55Cu] - 1u);
            if ((int8_t)p[0x55Cu] < 0)
                p[0x55Cu] = 5u;
            while ((int8_t)p[0x55Cu] > 0) {
                uint8_t *w = p + 0x40Cu + (size_t)(int8_t)p[0x55Cu] * 0x38u;
                if (call0(0x4753F0u, ops, (int32_t)(uintptr_t)w, 0, 0, 0) == 0)
                    break;
                p[0x55Cu] = (uint8_t)(p[0x55Cu] - 1u);
                if ((int8_t)p[0x55Cu] < 0)
                    p[0x55Cu] = 5u;
            }
        }
        if ((int8_t)p[0x55Cu] < 0)
            p[0x55Cu] = (uint8_t)(p[0x55Du] - 1u);
        p[0x55Eu] = 1u;
    } else {
        p[0x55Eu] = 0u;
        if (m172_rd16(p, 0x4610u) == 0u) {
            static const int32_t wkeys[6] = { 0x34, 0x35, 0x36, 0x37, 0x38, 0x39 };
            int handled = 0;
            for (i = 0; i < 6; i++) {
                if (i > 0 && (int8_t)p[0x55Du] <= i)
                    continue;
                if ((uint8_t)call0(0x4CDC84u, ops, wkeys[i], 0, 0, 0) != 0u) {
                    handled = 1;
                    if (m177_rds32(p, 0x40Cu + (size_t)i * 0x38u) == -1) {
                        m171_wr32(g->snd_req_fa265c, 0x00u, 0x7Au);
                        m171_wr32(g->snd_req_fa265c, 0x0Cu, 0x3Cu);
                        c181_snd_pos_copy(g->snd_req_fa265c, p + 0x298u);
                        (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
                    } else {
                        if ((int8_t)p[0x55Cu] != i) {
                            m171_wr32(g->snd_req_fa265c, 0x00u, 0x5Fu);
                            c181_snd_pos_copy(g->snd_req_fa265c, p + 0x298u);
                            (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
                        }
                        p[0x55Cu] = (uint8_t)i;
                    }
                    break;
                }
            }
            if (!handled && (int8_t)p[0x55Du] > 6 &&
                (uint8_t)call0(0x4CDC84u, ops, 0x6F, 0, 0, 0) != 0u) {
                if ((int8_t)p[0x55Cu] != 6) {
                    m171_wr32(g->snd_req_fa265c, 0x00u, 0x5Fu);
                    c181_snd_pos_copy(g->snd_req_fa265c, p + 0x298u);
                    (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
                }
                p[0x55Cu] = 6u;
            }
        }
    }

    /* 3. Squad order menu (key 0x5B) */
    if (p[0x462Fu] != 0u) {
        if ((uint8_t)call0(0x4CDC84u, ops, 0x5B, 0, 0, 0) != 0u) {
            if (*g->order_latch_5292c0 != 0) {
                p[0x462Fu] = 0u;
                *g->order_latch_5292c0 = 0;
                (void)call0(0x437230u, ops, 0, 0, 0, 0);
            }
        } else {
            int32_t sel = *g->order_sel_748518;
            if (sel == 1) {
                p[0x462Fu] = 0u;
                *g->order_latch_5292c0 = 0;
                (void)call0(0x437230u, ops, 0, 0, 0, 0);
                *g->order_ack_748514 = 1;
                if (p[0x45F4u] == 1u) {
                    uint8_t *rec = (uint8_t *)(uintptr_t)(uint32_t)call0(
                        0x436740u, ops, (int32_t)m177_rds16(p, 0x45F6u), 0, 0, 0);
                    (void)call0(0x486394u, ops, 3,
                                (int32_t)m177_rds16(rec, 0x38u), 0, 0);
                } else {
                    (void)call0(0x486394u, ops, 0x0B, 0, 0, 0);
                }
            } else if (sel == 2 || sel == 3 || sel == 4 || sel == 5 || sel == 6) {
                static const int32_t omap[7] = { 0, 0, 0x0B, 5, 0x0C, 9, 8 };
                p[0x462Fu] = 0u;
                *g->order_latch_5292c0 = 0;
                (void)call0(0x437230u, ops, 0, 0, 0, 0);
                (void)call0(0x486394u, ops, omap[sel], 0, 0, 0);
                *g->order_ack_748514 = 1;
            } else {
                *g->order_latch_5292c0 = 1;
            }
        }
    } else if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) == 0u) {
        if ((uint8_t)call0(0x4CDC84u, ops, 0x5B, 0, 0, 0) != 0u) {
            if (*g->order_latch_5292c0 != 0) {
                uint8_t *w;
                (void)call0(0x4375ACu, ops, 0, 0, 0, 0);
                *g->order_latch_5292c0 = 0;
                p[0x462Fu] = 1u;
                w = (uint8_t *)(uintptr_t)(uint32_t)call0(0x4843D4u, ops, 0, 0, 0, 0);
                (void)call0(0x437230u, ops, (int32_t)(int8_t)w[0x30C8u] + 1, 0, 0, 0);
            }
        } else {
            *g->order_latch_5292c0 = 1;
        }
        if (*g->order_ack_748514 != 0 && *g->order_sel_748518 == 0)
            *g->order_ack_748514 = 0;
    }

    /* 4. Aim crosshair offsets (key 0x46 reset, else body[0x3C]/HUD or 0x42..0x45) */
    if (m172_rd16(p, 0x4610u) == 0u &&
        (uint8_t)call0(0x4CDC84u, ops, 0x46, 0, 0, 0) != 0u) {
        dx = 0;
        dz = 0;
        m171_wr32(p, 0x564u, 0u);
        m171_wr32(p, 0x568u, 0u);
        m171_wr32(p, 0x560u, 0u);
    } else if (p[0x80u] != 0u ||
               (uint8_t)call0(0x4371F4u, ops, 0, 0, 0, 0) != 0u) {
        int32_t a83 = c181_abs32((int32_t)(int8_t)p[0x83u]);
        int32_t a84 = c181_abs32((int32_t)(int8_t)p[0x84u]);
        int32_t a81 = c181_abs32((int32_t)(int8_t)p[0x81u]);
        int32_t a82 = c181_abs32((int32_t)(int8_t)p[0x82u]);
        dz = a84 - a83;
        dx = a82 - a81;
    } else {
        int32_t v44 = 0, v45 = 0, v42 = 0, v43 = 0;
        if (p[0x48u] == 0u) {
            uint32_t r2, r4, r1;
            r2 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, 0x44, 0, 2, 0);
            r4 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, 0x44, 0, 4, 0);
            r1 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, 0x44, 0, 1, 0);
            if (r2 != 0u) v44 = (int32_t)r2;
            if (r4 != 0u) v44 += dt_ticks << 3;
            if (r1 != 0u) v44 += dt_ticks << 3;

            r2 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, 0x45, 0, 2, 0);
            r4 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, 0x45, 0, 4, 0);
            r1 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, 0x45, 0, 1, 0);
            if (r2 != 0u) v45 = (int32_t)r2;
            if (r4 != 0u) v45 += dt_ticks << 3;
            if (r1 != 0u) v45 += dt_ticks << 3;

            r2 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, 0x42, 0, 2, 0);
            r4 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, 0x42, 0, 4, 0);
            r1 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, 0x42, 0, 1, 0);
            if (r2 != 0u) v42 = (int32_t)r2;
            if (r4 != 0u) v42 += dt_ticks << 3;
            if (r1 != 0u) v42 += dt_ticks << 3;

            r2 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, 0x43, 0, 2, 0);
            r4 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, 0x43, 0, 4, 0);
            r1 = (uint32_t)(uint8_t)call0(0x4CDCF8u, ops, 0x43, 0, 1, 0);
            if (r2 != 0u) v43 = (int32_t)r2;
            if (r4 != 0u) v43 += dt_ticks << 3;
            if (r1 != 0u) v43 += dt_ticks << 3;
        }
        dz = v45 - v44;
        dx = v43 - v42;
    }

    if (m172_rd16(p, 0x4610u) == 0u) {
        m171_wr32(p, 0x560u, (uint32_t)(m177_rds32(p, 0x560u) + dx));
        m171_wr32(p, 0x568u, (uint32_t)(m177_rds32(p, 0x568u) + dz));
    }
    if (m177_rds32(p, 0x560u) < -1000) m171_wr32(p, 0x560u, (uint32_t)-1000);
    if (m177_rds32(p, 0x560u) > 1000) m171_wr32(p, 0x560u, 1000u);
    if (m177_rds32(p, 0x568u) < -1000) m171_wr32(p, 0x568u, (uint32_t)-1000);
    if (m177_rds32(p, 0x568u) > 1000) m171_wr32(p, 0x568u, 1000u);

    m177_wr16(p, 0x2ACu, (int16_t)(uint16_t)(m172_rd16(p, 0x2A4u) + (uint16_t)m171_rd32(p, 0x560u)));
    m177_wr16(p, 0x2AEu, (int16_t)(uint16_t)(m172_rd16(p, 0x2A6u) + (uint16_t)m171_rd32(p, 0x564u)));
    m177_wr16(p, 0x2B0u, (int16_t)(uint16_t)(m172_rd16(p, 0x2A8u) + (uint16_t)m171_rd32(p, 0x568u)));

    {
        int32_t fwd[3] = { 0, 0x7D00, 0 };
        int32_t aim[3];
        (void)call0(0x4C6684u, ops, (int32_t)(uintptr_t)(obj + 0xB4u),
                    (int32_t)(uintptr_t)fwd, (int32_t)(uintptr_t)aim, 0);
        /* 0x48257C inlined: player pos vector at p + 0x24 */
        aim[0] += m177_rds32(p, 0x24u);
        aim[1] += m177_rds32(p, 0x28u);
        aim[2] += m177_rds32(p, 0x2Cu);
        (void)call0(0x4392D0u, ops, (int32_t)(uintptr_t)aim, 0, 0, 0);
    }

    /* 5. Target lock pass 1, 0x474CC0, target lock pass 2 */
    c181_target_lock_pass(p, obj, g, ops, 1);
    {
        int32_t tmp_v[3];
        (void)call0(0x474CC0u, ops, slot, (int32_t)(uintptr_t)tmp_v, 0, 0);
    }
    c181_target_lock_pass(p, obj, g, ops, 0);

    /* 6. Target box projection & reticle range check */
    (void)call0(0x4C5DB0u, ops, (int32_t)(uintptr_t)(p + 0x3A0u),
                (int32_t)(uintptr_t)mat36, 0, 0);

    if (p[0x45F4u] != 0u && m171_rd32(p, 0x45FCu) != 0u) {
        const uint8_t *tpos = (const uint8_t *)(uintptr_t)m171_rd32(p, 0x45FCu);
        int32_t cur_w = (int32_t)(int8_t)p[0x55Cu];
        double wrange = (double)m177_rds32(p, 0x40Cu + (size_t)cur_w * 0x38u + 0x14u)
                        * (*g->dbl_095_522084);
        int32_t dist = call0(0x4C68B8u, ops, (int32_t)(uintptr_t)(p + 0x298u),
                             (int32_t)(uintptr_t)tpos, 0, 0);
        (void)call0(0x4ADD90u, ops, 0, ((double)dist < wrange) ? 1 : 0, 0, 0);

        if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) == 0u ||
            call0(0x4557FCu, ops, 0, 0, 0, 0) != 0) {
            int32_t rel[3], proj[3];
            rel[0] = m177_rds32(tpos, 0x00u) + cam_pos[0];
            rel[1] = m177_rds32(tpos, 0x04u) + cam_pos[1];
            rel[2] = m177_rds32(tpos, 0x08u) - 0x60 + cam_pos[2];
            (void)call0(0x4C6610u, ops, (int32_t)(uintptr_t)cam_mat,
                        (int32_t)(uintptr_t)rel, (int32_t)(uintptr_t)proj, 0);
            if (proj[2] > 0 && c181_abs32(proj[0]) < proj[2] &&
                c181_abs32(proj[1]) < proj[2]) {
                int32_t cx = 0, cy = 0;
                uint8_t *rec;
                const char *name;
                int32_t friendly = 0;
                proj[1] = (proj[1] * call0(0x4E0630u, ops, 0, 0, 0, 0)) / proj[2];
                proj[0] = (proj[0] * call0(0x4E0610u, ops, 0, 0, 0, 0)) / proj[2];
                (void)call0(0x4E1C8Cu, ops, 0, (int32_t)(uintptr_t)&cx,
                            (int32_t)(uintptr_t)&cy, 0);
                rec = (uint8_t *)(uintptr_t)(uint32_t)call0(
                    0x436740u, ops, (int32_t)m177_rds16(p, 0x45F6u), 0, 0, 0);
                if (m171_rd32(rec, 0x00u) == 2u) {
                    name = NULL;
                } else {
                    int32_t loc;
                    name = (const char *)(uintptr_t)m171_rd32(rec, 0x40u);
                    loc = call0(0x435AF0u, ops, 0, 0, 0, 0);
                    friendly = (m171_rd32(rec, 0x18u) ==
                                m171_rd32(g->players_72365c + (size_t)loc * 0x48E4u, 0x18u))
                               ? 1 : 0;
                }
                if (name != NULL) {
                    proj[0] += cx;
                    proj[1] += cy;
                    (void)call0(0x4373B0u, ops, (int32_t)(uintptr_t)name,
                                (int32_t)(int16_t)proj[0],
                                (int32_t)(int16_t)proj[1], friendly);
                } else {
                    (void)call0(0x4373F4u, ops, 0, 0, 0, 0);
                }
            } else {
                (void)call0(0x4373F4u, ops, 0, 0, 0, 0);
            }
        }
    } else {
        (void)call0(0x4373F4u, ops, 0, 0, 0, 0);
        (void)call0(0x4ADD90u, ops, 0, 0, 0, 0);
    }

    /* 7. Weapon HUD icons & cooldown / ammo formatting */
    for (i = 0; i < (int32_t)(int8_t)p[0x55Du]; i++) {
        if (i == (int32_t)(int8_t)p[0x55Cu])
            continue;
        (void)call0(0x441754u, ops, (int32_t)(uintptr_t)(p + 0x56Cu),
                    (int32_t)(int16_t)(i + 3),
                    (int32_t)(int16_t)m171_rd32(p, 0x40Cu + (size_t)i * 0x38u), 0);
    }
    {
        int32_t cw = (int32_t)(int8_t)p[0x55Cu];
        (void)call0(0x441754u, ops, (int32_t)(uintptr_t)(p + 0x56Cu),
                    (int32_t)(int16_t)(cw + 3),
                    (int32_t)(int16_t)m171_rd32(p, 0x40Cu + (size_t)cw * 0x38u), 1);
    }

    for (i = 0; i < (int32_t)(int8_t)p[0x55Du]; i++) {
        uint8_t *w = p + 0x40Cu + (size_t)i * 0x38u;
        int16_t dt, ammo_val;
        if (p[0x462Cu] != 0u)
            m177_wr16(w, 0x0Eu, m177_rds16(w, 0x0Cu));
        dt = (int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
        (void)call0(0x475808u, ops, (int32_t)(uintptr_t)w, (int32_t)dt, 0, 0);

        if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u &&
            call0(0x4556F8u, ops, 0, 0, 0, 0) == 2) {
            int32_t lid = call0(0x4555F0u, ops, 0, 0, 0, 0);
            if (call0(0x456FD8u, ops, lid, 0, 0, 0) == 0) {
                ammo_val = (i == 0) ? m177_rds16(w, 0x0Eu) : 0;
            } else {
                ammo_val = (m177_rds32(w, 0x00u) == 0x0D)
                           ? (int16_t)(m177_rds16(w, 0x0Eu) / 5)
                           : m177_rds16(w, 0x0Eu);
            }
        } else {
            ammo_val = (m177_rds32(w, 0x00u) == 0x0D)
                       ? (int16_t)(m177_rds16(w, 0x0Eu) / 5)
                       : m177_rds16(w, 0x0Eu);
        }
        (void)call0(0x441664u, ops, (int32_t)(uintptr_t)(p + 0x56Cu),
                    (int32_t)(int16_t)(i + 3), (int32_t)ammo_val, 0);
    }

    /* 8. Quick-fire keys 0x3A..0x3F & weapon firing */
    fire_slot = (int32_t)(int8_t)p[0x55Cu];
    {
        static const int32_t fkeys[6] = { 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F };
        for (i = 0; i < 6; i++) {
            if ((uint8_t)call0(0x4CDC84u, ops, fkeys[i], 0, 0, 0) != 0u) {
                fire_slot = i;
                p[0x74u] = 1u;
                break;
            }
        }
    }
    if (fire_slot < (int32_t)(int8_t)p[0x55Du] &&
        m177_rds32(p, 0x40Cu + (size_t)fire_slot * 0x38u) == -1) {
        m171_wr32(g->snd_req_fa265c, 0x00u, 0x7Au);
        m171_wr32(g->snd_req_fa265c, 0x0Cu, 0x3Cu);
        c181_snd_pos_copy(g->snd_req_fa265c, p + 0x298u);
        (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
    }

    if ((p[0x74u] != 0u && m172_rd16(p, 0x4610u) == 0u) ||
        (int8_t)p[0x460Au] > 0) {
        uint8_t *w = p + 0x40Cu + (size_t)fire_slot * 0x38u;
        int32_t wid;
        int32_t res = 0;
        int send_fire = 0;

        if (m177_rds16(w, 0x0Eu) == 0 && m177_rds16(w, 0x08u) == 0 &&
            m177_rds16(w, 0x10u) == 0) {
            m171_wr32(g->snd_req_fa265c, 0x00u, 0x7Au);
            m171_wr32(g->snd_req_fa265c, 0x0Cu, 0x3Cu);
            c181_snd_pos_copy(g->snd_req_fa265c, p + 0x298u);
            (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
        }

        if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u &&
            call0(0x4556F8u, ops, 0, 0, 0, 0) == 2 && p[0x78u] == 0u) {
            p[0x460Au] = 0u;
            if (fire_slot == 0) {
                ow_cb_args a;
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)w;
                a.edx = (int32_t)(uintptr_t)(p + 0x298u);
                a.ebx = (int32_t)(uintptr_t)mat36;
                a.ecx = (int32_t)(uintptr_t)(p + 0x2ACu);
                a.stack[0] = (int32_t)(uintptr_t)(p + 0xB4u);
                res = ops->call_regs(0x475628u, &a);
                if (res != 0) {
                    m177_wr16(p, 0x278u, fire_slot <= 1 ? 0x80 : 0x200);
                    if (fire_slot == 0)
                        p[0x4609u] = 1u;
                    p[0x4608u] = 1u;
                    if (p[0x462Du] != 0u && m177_rds32(p, 0x460Cu) < 0)
                        m171_wr32(p, 0x460Cu, (uint32_t)(res - 1));
                    send_fire = 1;
                }
            }
        } else {
            wid = m177_rds32(w, 0x00u);
            if (wid == 0x0E) {
                uint8_t *m = (uint8_t *)(uintptr_t)(uint32_t)call0(
                    0x4843D4u, ops, 0, 0, 0, 0);
                if (slot >= 0 && slot <= 8 && m171_rd32(p, 0x00u) == 0u) {
                    p[0x4608u] = 1u;
                    (void)call0(0x4143E0u, ops, (int32_t)(int8_t)m[0x41E4u], 0, 0, 0);
                }
            }
            wid = m177_rds32(w, 0x00u);
            if (wid == 3 || wid == 0x0D || wid == 0x0C) {
                ow_cb_args a;
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)w;
                a.edx = (int32_t)(uintptr_t)(p + 0x298u);
                a.ebx = (int32_t)(uintptr_t)(obj + 0xB4u);
                a.ecx = (int32_t)(uintptr_t)(p + 0x2ACu);
                a.stack[0] = (int32_t)(uintptr_t)(p + 0xB4u);
                a.stack[1] = (int32_t)(uintptr_t)(p + 0x45ECu);
                res = ops->call_regs(0x475418u, &a);
                if (res > 0)
                    m177_wr16(p, 0x278u, 0x200);
                if (res != 0 && p[0x462Du] != 0u && m177_rds32(p, 0x460Cu) < 0)
                    m171_wr32(p, 0x460Cu, (uint32_t)(res - 1));
                if (m177_rds32(w, 0x00u) == 0x0D &&
                    call0(0x4753BCu, ops, (int32_t)(uintptr_t)w, 0, 0, 0) != 0) {
                    p[0x460Au] = (m171_rd32(p, 0x00u) == 0u && p[0x462Cu] != 0u) ? 0u : 1u;
                } else {
                    p[0x460Au] = 0u;
                }
                if (res >= 0) {
                    if (res != 0 && (uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u) {
                        ow_cb_args na;
                        memset(&na, 0, sizeof na);
                        na.eax = 0x0B;
                        na.edx = (int32_t)(uint8_t)fire_slot;
                        na.ebx = (int32_t)p[0x45F4u];
                        na.ecx = (int32_t)(uint16_t)m171_rd32(w, 0x00u);
                        na.stack[0] = (int32_t)m172_rd16(p, 0x45F6u);
                        (void)ops->call_regs(0x46720Cu, &na);
                    }
                    p[0x4608u] = 1u;
                }
            } else {
                p[0x460Au] = 0u;
                if (fire_slot < 4) {
                    ow_cb_args a;
                    memset(&a, 0, sizeof a);
                    a.eax = (int32_t)(uintptr_t)w;
                    a.edx = (int32_t)(uintptr_t)(p + 0x298u);
                    a.ebx = (int32_t)(uintptr_t)mat36;
                    a.ecx = (int32_t)(uintptr_t)(p + 0x2ACu);
                    a.stack[0] = (int32_t)(uintptr_t)(p + 0xB4u);
                    res = ops->call_regs(0x475628u, &a);
                    if (m177_rds32(w, 0x00u) == 0x13) {
                        (void)call0(0x456F9Cu, ops, (int32_t)(int8_t)p[0x44u], 0, 0, 0);
                    }
                    if (res != 0) {
                        m177_wr16(p, 0x278u, fire_slot <= 1 ? 0x80 : 0x200);
                        if (fire_slot == 0)
                            p[0x4609u] = 1u;
                        p[0x4608u] = 1u;
                        if (p[0x462Du] != 0u && m177_rds32(p, 0x460Cu) < 0)
                            m171_wr32(p, 0x460Cu, (uint32_t)(res - 1));
                        send_fire = 1;
                    }
                } else {
                    int16_t zang[3] = { 0, 0, 0 };
                    p[0x460Au] = 0u;
                    if (wid == 9) {
                        if ((int8_t)p[0x4616u] != 0) {
                            if (m177_rds16(w, 0x10u) < 1) {
                                uint8_t *o = (uint8_t *)(uintptr_t)m171_rd32(p, 0x04u);
                                uint8_t *o160 = (uint8_t *)(uintptr_t)m171_rd32(o, 0x160u);
                                (void)call0(0x4AD4C0u, ops, (int32_t)m172_rd16(o160, 0x02u),
                                            (int32_t)m177_rds16(p, 0x38u), 0, 0);
                                p[0x4616u] = 0u;
                                m177_wr16(w, 0x10u, (int16_t)(uint16_t)w[0x0Au]);
                                res = 1;
                            }
                        } else {
                            ow_cb_args a;
                            memset(&a, 0, sizeof a);
                            a.eax = (int32_t)(uintptr_t)w;
                            a.edx = (int32_t)(uintptr_t)(p + 0x298u);
                            a.ebx = (int32_t)(uintptr_t)(obj + 0xB4u);
                            a.ecx = (int32_t)(uintptr_t)zang;
                            a.stack[0] = (int32_t)(uintptr_t)(p + 0xB4u);
                            res = ops->call_regs(0x475628u, &a);
                            if (res != 0 && p[0x462Du] != 0u && m177_rds32(p, 0x460Cu) < 0)
                                m171_wr32(p, 0x460Cu, (uint32_t)(res - 1));
                            if (res != 0)
                                p[0x4616u] = 1u;
                        }
                    } else {
                        ow_cb_args a;
                        memset(&a, 0, sizeof a);
                        a.eax = (int32_t)(uintptr_t)w;
                        a.edx = (int32_t)(uintptr_t)(p + 0x298u);
                        a.ebx = (int32_t)(uintptr_t)(obj + 0xB4u);
                        a.ecx = (int32_t)(uintptr_t)zang;
                        a.stack[0] = (int32_t)(uintptr_t)(p + 0xB4u);
                        res = ops->call_regs(0x475628u, &a);
                        if (res != 0 && p[0x462Du] != 0u && m177_rds32(p, 0x460Cu) < 0)
                            m171_wr32(p, 0x460Cu, (uint32_t)(res - 1));
                    }
                    if (res != 0)
                        send_fire = 1;
                }
            }
        }

        if (send_fire) {
            uint8_t wid8 = (uint8_t)m171_rd32(p, 0x40Cu + (size_t)fire_slot * 0x38u);
            (void)call0(0x467040u, ops, 0x0C, (int32_t)(uint8_t)fire_slot,
                        (int32_t)wid8, 0);
        }
    }

    /* 9. HUD pos/health, visibility, CTF flag, burn hazard */
    (void)call0(0x441520u, ops, (int32_t)(uintptr_t)(p + 0x56Cu),
                m177_rds32(p, 0x298u), m177_rds32(p, 0x29Cu), m177_rds32(p, 0x2A0u));
    (void)call0(0x441754u, ops, (int32_t)(uintptr_t)(p + 0x56Cu),
                10, (int32_t)m177_rds16(p, 0x9Cu), -1);

    if (p[0x76u] == 0u)
        m171_wr32(obj, 0x0Cu, 1u);
    if ((int8_t)p[0x47u] == 0x0A && m171_rd32(p, 0x00u) == 0u)
        m171_wr32(obj, 0x0Cu, 0u);

    if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u &&
        call0(0x4556F8u, ops, 0, 0, 0, 0) == 2) {
        (void)call0(0x474460u, ops, slot, 0, 0, 0);
    }

    {
        int32_t haz = call0(0x433A14u, ops, (int32_t)(uintptr_t)(p + 0x298u), 0, 0, 0);
        if (haz != 0) {
            if ((call0(0x4C65D9u, ops, 0, 0, 0, 0) & 1) != 0) {
                int32_t hp[3], hv[3];
                hp[0] = (call0(0x4C65D9u, ops, 0, 0, 0, 0) & 0x3F) + m177_rds32(p, 0x298u) - 0x20;
                hp[1] = (call0(0x4C65D9u, ops, 0, 0, 0, 0) & 0x3F) + m177_rds32(p, 0x29Cu) - 0x20;
                hp[2] = (call0(0x4C65D9u, ops, 0, 0, 0, 0) & 0x3F) + m177_rds32(p, 0x2A0u) - 0x20;
                hv[0] = 0; hv[1] = 0; hv[2] = 8;
                (void)call0(0x431E0Cu, ops, (int32_t)(uintptr_t)hp,
                            (int32_t)(uintptr_t)hv, 0x60, 0x0D);
            }
            if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) == 0u) {
                ops->vcall08(p, 0, 1, 1, NULL);
            } else {
                ow_cb_args a;
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)m177_rds16(p, 0x0Cu);
                a.edx = 0;
                a.ebx = 1;
                a.ecx = 1;
                a.stack[0] = 0;
                a.stack[1] = 0x64;
                a.stack[2] = (int32_t)(int16_t)(haz - 1);
                (void)ops->call_regs(0x472728u, &a);
            }
        }
    }

    /* 10. Death timers (0x4612, 0x4614, 0x4610) */
    if (m177_rds16(p, 0x4612u) > 0) {
        int16_t d1 = m177_rds16(p, 0x4612u);
        int16_t dt;
        int32_t lim;
        p[0x75u] = 1u;
        p[0x76u] = 1u;
        p[0x292u] = 0x0Eu;
        if (d1 == 1) {
            *g->saved_suit_748510 = (int32_t)(int8_t)p[0x47u];
            (void)call0(0x4D34F0u, ops, (int32_t)(*g->voice_obj_135638c), 0, 0, 0);
            if ((call0(0x4C65D9u, ops, 0, 0, 0, 0) & 1) == 0) {
                uint32_t sid = 0x2Eu + ((int8_t)p[0x46u] == 0 ? 1u : 0u);
                m171_wr32(g->snd_req_fa265c, 0x04u, (uint32_t)slot);
                c181_snd_pos_copy(g->snd_req_fa265c, p + 0x298u);
                m171_wr32(g->snd_req_fa265c, 0x00u, sid);
                (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
            } else {
                int32_t r = call0(0x4C65D9u, ops, 0, 0, 0, 0) & 0xF;
                int32_t vid = (r == 0) ? 0x1B : (r < 8 ? 0x1C : 0x1D);
                (void)call0(0x487A10u, ops, vid, -1, 0, 0);
            }
        } else {
            uint32_t sid = 0x2Eu + ((int8_t)p[0x46u] == 0 ? 1u : 0u);
            m171_wr32(g->snd_req_fa265c, 0x04u, (uint32_t)slot);
            c181_snd_pos_copy(g->snd_req_fa265c, p + 0x298u);
            m171_wr32(g->snd_req_fa265c, 0x00u, sid);
            (void)call0(0x4AE6B4u, ops, 1, 0, 0, 0);
        }
        dt = (int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
        m177_wr16(p, 0x4612u, (int16_t)(m177_rds16(p, 0x4612u) + dt));
        lim = ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u) ? 0x0A : 0xB4;
        if ((int32_t)m177_rds16(p, 0x4612u) >= lim) {
            m177_wr16(p, 0x4612u, 0);
            if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u) {
                (void)call0(0x455BC4u, ops, slot, 0, 0, 0);
                (void)call0(0x43678Cu, ops, slot, slot, 1, 0);
                if (call0(0x4557B0u, ops, 0, 0, 0, 0) != 0) {
                    p[0x4630u] = 1u;
                    *g->respawn_t0_748500 = ops->time_get_ms();
                } else if (call0(0x4843C4u, ops, 0, 0, 0, 0) == 0) {
                    (void)call0(0x47AC6Cu, ops, 1, 0, 0, 0);
                }
            } else if (call0(0x4843C4u, ops, 0, 0, 0, 0) == 0) {
                (void)call0(0x47AC6Cu, ops, 1, 0, 0, 0);
            }
        }
    }

    if (m177_rds16(p, 0x4614u) > 0) {
        int16_t dt = (int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
        m177_wr16(p, 0x4614u, (int16_t)(m177_rds16(p, 0x4614u) + dt));
        if (m177_rds16(p, 0x4614u) > 0x258) {
            m177_wr16(p, 0x4614u, 0);
            if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u) {
                if (m177_rds16(p, 0x4610u) == 0) {
                    m177_wr16(p, 0x4610u, 0x0A);
                    *g->saved_suit_748510 = (int32_t)(int8_t)p[0x47u];
                    (void)call0(0x455BC4u, ops, slot, 0, 0, 0);
                    (void)call0(0x43678Cu, ops, slot, slot, 1, 0);
                }
                p[0x76u] = 1u;
                p[0x75u] = 1u;
                m177_wr16(p, 0x20u, 0);
                if (p[0x49u] != 0u) {
                    (void)call0(0x42F494u, ops, (int32_t)(uintptr_t)(p + 0x44u), 0, 0, 0);
                } else if (p[0x5Du] != 0u) {
                    p[0x292u] = 0x0Eu;
                } else {
                    int32_t r = call0(0x4C65D9u, ops, 0, 0, 0, 0);
                    p[0x292u] = (uint8_t)((r % 6) + 0x0F);
                }
            } else if (call0(0x4843C4u, ops, 0, 0, 0, 0) == 0) {
                (void)call0(0x47AC6Cu, ops, 5, 0, 0, 0);
            }
        }
    }

    if (m172_rd16(p, 0x4610u) != 0u) {
        int16_t d0 = m177_rds16(p, 0x4610u);
        int16_t dt;
        if (d0 == 0x1F4) {
            if ((call0(0x4C65D9u, ops, 0, 0, 0, 0) & 1) == 1) {
                uint32_t sid;
                (void)call0(0x4D34F0u, ops, (int32_t)(*g->voice_obj_135638c), 0, 0, 0);
                if (m177_rds32(p, 0x330u) > 0x60)
                    sid = ((int8_t)p[0x46u] == 0) ? 0x2Fu : 0x2Eu;
                else
                    sid = ((int8_t)p[0x46u] == 0) ? 0x33u : 0x32u;
                m171_wr32(g->snd_req_fa265c, 0x00u, sid);
                m171_wr32(g->snd_req_fa265c, 0x04u, (uint32_t)slot);
                c181_snd_pos_copy(g->snd_req_fa265c, p + 0x298u);
                (void)call0(0x4AE6B4u, ops, 0, 0, 0, 0);
            } else {
                *g->death_flag_723658 = 1u;
            }
        } else if (d0 == 0x1EA && *g->death_flag_723658 != 0u) {
            uint8_t post = p[0x292u];
            (void)call0(0x4D34F0u, ops, (int32_t)(*g->voice_obj_135638c), 0, 0, 0);
            if (post == 0x11u) {
                int32_t r;
                (void)call0(0x4C65D9u, ops, 0, 0, 0, 0);
                r = call0(0x4C65D9u, ops, 0, 0, 0, 0) & 3;
                (void)call0(0x487A10u, ops, r + 0x1B, -1, 0, 0);
            } else if (post == 0x12u || post == 0x13u) {
                int32_t r = call0(0x4C65D9u, ops, 0, 0, 0, 0) & 1;
                if ((int8_t)p[0x46u] == 0)
                    (void)call0(0x487A10u, ops, r * 2 + 0x1B, -1, 0, 0);
                else
                    (void)call0(0x487A10u, ops, r + 0x1C, -1, 0, 0);
            } else {
                int32_t r = call0(0x4C65D9u, ops, 0, 0, 0, 0) & 3;
                if (r == 3)
                    r -= (call0(0x4C65D9u, ops, 0, 0, 0, 0) & 1) + 1;
                (void)call0(0x487A10u, ops, r + 0x1B, -1, 0, 0);
            }
            *g->death_flag_723658 = 0u;
        } else {
            if (m177_rds32(p, 0x330u) > 0x60) {
                uint32_t sid = 0x2Eu + ((int8_t)p[0x46u] == 0 ? 1u : 0u);
                m171_wr32(g->snd_req_fa265c, 0x04u, (uint32_t)slot);
                m171_wr32(g->snd_req_fa265c, 0x00u, sid);
                c181_snd_pos_copy(g->snd_req_fa265c, p + 0x298u);
                (void)call0(0x4AE6B4u, ops, 1, 0, 0, 0);
                *g->fall_snd_723659 = 1u;
            } else if (*g->fall_snd_723659 != 0u) {
                uint32_t sid = 0x2Eu + ((int8_t)p[0x46u] == 0 ? 1u : 0u);
                m171_wr32(g->snd_req_fa265c, 0x00u, sid);
                (void)call0(0x4AE940u, ops, (int32_t)(*g->sound_obj_a045a4), 0, 0, 0);
                *g->fall_snd_723659 = 0u;
            }
        }

        dt = (int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
        m177_wr16(p, 0x4610u, (int16_t)(m177_rds16(p, 0x4610u) - dt));
        if (m177_rds16(p, 0x4610u) <= 1) {
            *g->fall_snd_723659 = 0u;
            m177_wr16(p, 0x4610u, 1);
            if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u) {
                (void)call0(0x4556F8u, ops, 0, 0, 0, 0);
                if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 4 &&
                    (p[0x79u] != 0u || p[0x7Au] != 0u)) {
                    (void)call0(0x45680Cu, ops, (int32_t)(uintptr_t)(p + 0x44u), 0, 0, 0);
                }
                if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 2 && p[0x78u] != 0u) {
                    (void)call0(0x456DE8u, ops, (int32_t)(uintptr_t)(p + 0x44u), 0, 0, 0);
                }
                if (call0(0x4557B0u, ops, 0, 0, 0, 0) != 0) {
                    p[0x4630u] = 1u;
                    *g->respawn_t0_748500 = ops->time_get_ms();
                } else if (call0(0x4843C4u, ops, 0, 0, 0, 0) == 0) {
                    (void)call0(0x47AC6Cu, ops, 1, 0, 0, 0);
                }
            } else if (call0(0x4843C4u, ops, 0, 0, 0, 0) == 0) {
                (void)call0(0x47AC6Cu, ops, 1, 0, 0, 0);
            }
        }
    }

    /* 11. Looping player sound position updates: 0x2E..0x33, 0x63, 0x65, 0x5E */
    {
        static const uint32_t tail_snds[9] = {
            0x2Eu, 0x2Fu, 0x30u, 0x31u, 0x32u, 0x33u, 0x63u, 0x65u, 0x5Eu
        };
        for (i = 0; i < 9; i++) {
            m171_wr32(g->snd_req_fa265c, 0x00u, tail_snds[i]);
            m171_wr32(g->snd_req_fa265c, 0x04u, (uint32_t)slot);
            c181_snd_pos_copy(g->snd_req_fa265c, p + 0x298u);
            (void)call0(0x4AE6B4u, ops, 1, 0, 0, 0);
        }
    }
}

/* 0x47117C: player_sim_tick(void) */
void ow_player_sim_tick(const ow_close181_globals *g,
                        const ow_close181_ops *ops)
{
    int32_t fps = call0(0x4CC544u, ops, 0, 0, 0, 0);
    int32_t dt_ticks = 60 / fps;
    int32_t burn_dmg;
    int32_t slot;

    if (dt_ticks < 1)
        dt_ticks = 1;
    burn_dmg = dt_ticks << 2;

    for (slot = 0; slot < 8; slot++) {
        uint8_t *p = g->players_72365c + (size_t)slot * 0x48E4u;
        uint8_t *obj;
        int16_t sig;
        int32_t spd_sum, dt_cur, spd_rate, max_spd;

        if (p[0x10u] == 0u)
            continue;

        p[0x4609u] = 0u;
        switch ((int8_t)p[0x4600u]) {
        case 0: sig = 0x64; break;
        case 1: sig = 0xC8; break;
        case 3: sig = 0x12C; break;
        default: sig = 0x190; break;
        }
        if (p[0x49u] != 0u)
            sig = (int16_t)(sig + 0x15E);

        /* MP respawn */
        if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u &&
            p[0x4630u] != 0u) {
            if (m171_rd32(p, 0x00u) == 0u) {
                uint32_t now = ops->time_get_ms();
                uint32_t elapsed = now - *g->respawn_t0_748500;
                *g->respawn_now_748504 = now;
                *g->respawn_dt_7484fc = elapsed;
                if (elapsed > 0x7D0u &&
                    (uint8_t)call0(0x4CDC6Cu, ops, 0, 0, 0, 0) != 0u) {
                    ow_cb_args a;
                    memset(&a, 0, sizeof a);
                    a.eax = (int32_t)(uintptr_t)p;
                    a.edx = (int32_t)m171_rd32(p, 0x04u);
                    a.ebx = (int32_t)(int16_t)slot;
                    a.ecx = (int32_t)(int8_t)p[0x00u];
                    a.stack[0] = (int32_t)m177_rds16(p, 0x38u);
                    (void)ops->call_regs(0x4732C0u, &a);
                    p[0x47u] = (uint8_t)(*g->saved_suit_748510);
                    (void)call0(0x47AC64u, ops, 4, 0, 0, 0);
                }
            } else {
                ow_cb_args a;
                uint8_t *o;
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)p;
                a.edx = (int32_t)m171_rd32(p, 0x04u);
                a.ebx = (int32_t)(int16_t)slot;
                a.ecx = (int32_t)(int8_t)p[0x00u];
                a.stack[0] = (int32_t)m177_rds16(p, 0x38u);
                (void)ops->call_regs(0x4732C0u, &a);
                o = (uint8_t *)(uintptr_t)m171_rd32(p, 0x04u);
                m171_wr32(o, 0x0Cu, 1u);
            }
        }

        /* Body control tick */
        if (m171_rd32(p, 0x00u) == 0u && (int8_t)p[0x48u] == 0) {
            (void)call0(0x428980u, ops, (int32_t)(uintptr_t)(p + 0x44u), 0, 0, 0);
            if (p[0x290u] == 0x18u) {
                int32_t gnd = (int32_t)(int8_t)p[0x46u];
                int32_t frm = m177_rds32(p, 0x288u);
                int play_new = 0;
                m171_wr32(g->snd_req_fa265c, 0x04u, 1u);
                c181_snd_pos_copy(g->snd_req_fa265c, p + 0x298u);
                m171_wr32(g->snd_req_fa265c, 0x00u, 0x64u);
                if (gnd == 0 && frm >= 0x93 && frm <= 0x9D)
                    play_new = 1;
                else if (gnd == 1 && frm >= 0x3C && frm <= 0x46)
                    play_new = 1;
                (void)call0(0x4AE6B4u, ops, play_new ? 0 : 1, 0, 0, 0);
            }
        } else {
            (void)call0(0x428980u, ops, (int32_t)(uintptr_t)(p + 0x44u), 1, 0, 0);
        }

        /* Skeleton init & anim step */
        if (m171_rd32(p, 0x150u) == 0u) {
            uint8_t *o = (uint8_t *)(uintptr_t)m171_rd32(p, 0x04u);
            (void)call0(0x414D68u, ops, (int32_t)(uintptr_t)(p + 0x150u),
                        (int32_t)m177_rds16(o, 0x16Cu), 0, 0);
        }
        {
            int16_t dt = (int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
            (void)call0(0x41580Cu, ops, (int32_t)(uintptr_t)(p + 0x150u),
                        (int32_t)dt, 0, 0);
        }

        /* Glider wing fold anim */
        if (p[0x49u] != 0u) {
            if (m177_rds16(p, 0xA2u) < 8)
                m177_wr16(p, 0xA2u, (int16_t)(m177_rds16(p, 0xA2u) + 1));
        } else {
            if (m177_rds16(p, 0xA2u) > 0)
                m177_wr16(p, 0xA2u, (int16_t)(m177_rds16(p, 0xA2u) - 1));
        }

        /* Sensor signature */
        spd_sum = c181_abs32(m177_rds32(p, 0xB4u)) +
                  c181_abs32(m177_rds32(p, 0xB8u)) +
                  c181_abs32(m177_rds32(p, 0xBCu));
        dt_cur = (int32_t)(int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
        spd_rate = spd_sum / dt_cur;
        if (sig < 0x0C)
            sig = 0x0C;
        if (spd_rate > 2)
            sig = (int16_t)(sig + 0x64);
        max_spd = m177_rds32(p, 0x104u);
        if (spd_rate >= max_spd / 2)
            sig = (int16_t)(sig + 0x32);
        if (spd_rate >= max_spd)
            sig = (int16_t)(sig + 0x32);
        if (spd_rate >= (max_spd * 3) / 2)
            sig = (int16_t)(sig + 0x32);
        if (spd_rate >= max_spd * 2)
            sig = (int16_t)(sig + 0x64);

        /* Sync visual object transform */
        obj = (uint8_t *)(uintptr_t)m171_rd32(p, 0x04u);
        memcpy(obj + 0xE4u, p + 0x2A4u, 6u);
        if (m171_rd32(p, 0x00u) == 0u)
            (void)call0(0x470EA4u, ops, (int32_t)(uintptr_t)p, 0, 0, 0);
        memcpy(obj + 0xECu, p + 0x298u, 12u);
        memcpy(obj + 0xB4u, p + 0x2D0u, 48u);
        (void)call0(0x4824F8u, ops, (int32_t)(uintptr_t)p,
                    (int32_t)(uintptr_t)(obj + 0xECu), 0, 0);
        (void)call0(0x48250Cu, ops, (int32_t)(uintptr_t)p,
                    (int32_t)(uintptr_t)(obj + 0xE4u), 0, 0);

        /* Pickup collection */
        {
            uint8_t *pk = (uint8_t *)(uintptr_t)(uint32_t)call0(
                0x46E2B0u, ops, (int32_t)(uintptr_t)(p + 0x298u), 0x60, 0, 0);
            if (pk != NULL) {
                uint8_t ok = (uint8_t)call0(
                    0x473B9Cu, ops, (int32_t)(uintptr_t)p,
                    (int32_t)m177_rds16(pk, 0x14u), (int32_t)pk[0x92u], 0);
                if (ok != 0u) {
                    (void)call0(0x46E13Cu, ops, m177_rds32(pk, 0x14u),
                                (int32_t)pk[0x92u], 0, 0);
                } else {
                    (void)call0(0x4740E4u, ops, (int32_t)(uintptr_t)p,
                                (int32_t)(uintptr_t)g->msg_full_747f7c, 0, 0);
                }
            }
        }

        /* Trigger area & HUD nav markers & local actions */
        (void)call0(0x485EB8u, ops, (int32_t)(uintptr_t)(obj + 0xECu), 0, 0, 0);
        if (m171_rd32(p, 0x00u) == 0u)
            (void)call0(0x46E4D0u, ops, (int32_t)(uintptr_t)p, 0, 0, 0);

        if (m171_rd32(p, 0x00u) == 0u) {
            if (p[0x4630u] == 0u) {
                (void)call0(0x46E974u, ops, slot, dt_ticks, 0, 0);
            } else {
                int32_t wi;
                for (wi = 0; wi < (int32_t)(int8_t)p[0x55Du]; wi++) {
                    int16_t dt = (int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
                    (void)call0(0x475808u, ops,
                                (int32_t)(uintptr_t)(p + 0x40Cu + (size_t)wi * 0x38u),
                                (int32_t)dt, 0, 0);
                }
            }
        } else if (m177_rds16(p, 0x20u) > 0) {
            m171_wr32(obj, 0x0Cu, 1u);
        }

        if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u &&
            call0(0x4556F8u, ops, 0, 0, 0, 0) == 1) {
            (void)call0(0x4744C8u, ops, (int32_t)(uintptr_t)p, 0, 0, 0);
        }

        /* Signature decay + radar trail */
        if (p[0x4608u] != 0u)
            sig = (int16_t)(sig + 0x12C);
        if (m177_rds16(p, 0x12u) < sig) {
            m177_wr16(p, 0x12u, sig);
        } else {
            int32_t d1 = (int32_t)(int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
            int32_t decayed = (int32_t)m177_rds16(p, 0x12u) - d1;
            if ((int32_t)sig <= decayed) {
                int32_t d2 = (int32_t)(int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
                m177_wr16(p, 0x12u, (int16_t)((int32_t)m177_rds16(p, 0x12u) - d2));
            } else {
                m177_wr16(p, 0x12u, sig);
            }
        }
        if (m177_rds32(p, 0x4620u) > 0)
            m177_wr16(p, 0x12u, 0);

        if (m171_rd32(p, 0x00u) != 0u) {
            int32_t s12 = (int32_t)m177_rds16(p, 0x12u);
            int32_t team = (int32_t)(int8_t)p[0x18u];
            int32_t nm;
            ow_cb_args a;
            (void)call0(0x4722FCu, ops, (int32_t)(uintptr_t)(obj + 0xECu),
                        s12, team, 0);
            nm = call0(0x4555DCu, ops, (int32_t)(int8_t)p[0x44u], 0, 0, 0);
            memset(&a, 0, sizeof a);
            a.eax = (int32_t)(uintptr_t)(obj + 0xECu);
            a.edx = (int32_t)m177_rds16(p, 0x12u);
            a.ebx = (int32_t)(int8_t)p[0x18u];
            a.ecx = nm;
            a.stack[0] = slot;
            (void)ops->call_regs(0x47247Cu, &a);
        } else {
            int32_t trail = ((int32_t)m177_rds16(p, 0x12u) * (*g->sig_scale_748508)) / 100;
            (void)call0(0x4412D0u, ops, (int32_t)(uintptr_t)(p + 0x56Cu),
                        trail, 0, 0);
        }

        p[0x4608u] = 0u;

        /* Burn timer & burn damage */
        if ((int8_t)p[0x461Au] > 0) {
            int32_t bpos[3];
            int16_t hp;
            p[0x461Au] = (uint8_t)(p[0x461Au] - (uint8_t)dt_ticks);
            if ((int8_t)p[0x461Au] < 0)
                p[0x461Au] = 0u;
            bpos[0] = (call0(0x4C65D9u, ops, 0, 0, 0, 0) & 0x3F) + m177_rds32(obj, 0xECu) - 0x20;
            bpos[1] = (call0(0x4C65D9u, ops, 0, 0, 0, 0) & 0x3F) + m177_rds32(obj, 0xF0u) - 0x20;
            bpos[2] = (call0(0x4C65D9u, ops, 0, 0, 0, 0) & 0x3F) + m177_rds32(obj, 0xF4u) - 0x20;
            (void)call0(0x431EC8u, ops, (int32_t)(uintptr_t)bpos, 0x20, 7, 0);
            hp = (int16_t)(m172_rd16(p, 0x9Cu) - (uint16_t)burn_dmg);
            m177_wr16(p, 0x9Cu, hp < 0 ? 0 : hp);
        }
    }
}

static int32_t c181_mp_team_score_a(int32_t team, const ow_close181_globals *g,
                                    const ow_close181_ops *ops)
{
    uint8_t *base = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
    int32_t total = 0;
    int32_t i;

    for (i = 0; i < 8; i++) {
        uint8_t *rec = base + (size_t)i * 0x48E4u;
        if (m177_rds32(rec, 0x18u) != team)
            continue;
        if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 3)
            total += g->mp_score_656d6c[i];
        if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 4)
            total += g->mp_score_656d6c[i];
        if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 5)
            total += g->mp_score_656d6c[i];
    }

    if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 3) {
        int32_t s = 0;
        base = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
        for (i = 0; i < 8; i++) {
            if (m177_rds32(base + (size_t)i * 0x48E4u, 0x18u) == team)
                s += call0(0x436D84u, ops, i, 0, 0, 0);
        }
        total += s * 25;
    }
    if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 4) {
        int32_t s = 0;
        base = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
        for (i = 0; i < 8; i++) {
            if (m177_rds32(base + (size_t)i * 0x48E4u, 0x18u) == team)
                s += call0(0x436D84u, ops, i, 0, 0, 0);
        }
        total += s * 10;
    }
    if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 5) {
        int32_t s = 0;
        base = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
        for (i = 0; i < 8; i++) {
            if (m177_rds32(base + (size_t)i * 0x48E4u, 0x18u) == team)
                s += call0(0x436D84u, ops, i, 0, 0, 0);
        }
        total += s * 10;
    }

    base = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
    for (i = 0; i < 8; i++) {
        if (m177_rds32(base + (size_t)i * 0x48E4u, 0x18u) != team)
            continue;
        if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 3)
            total += call0(0x436E08u, ops, i, 0, 0, 0);
        if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 4)
            (void)call0(0x436E08u, ops, i, 0, 0, 0); /* original discards return */
        if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 5)
            total += call0(0x436E08u, ops, i, 0, 0, 0);
    }
    return total;
}

static int32_t c181_mp_team_score_b(int32_t team, const ow_close181_ops *ops)
{
    uint8_t *base = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
    int32_t total = 0;
    int32_t i;

    for (i = 0; i < 8; i++) {
        if (m177_rds32(base + (size_t)i * 0x48E4u, 0x18u) != team)
            continue;
        if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 3)
            total += call0(0x436D70u, ops, i, 0, 0, 0);
        if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 4)
            total += call0(0x436D70u, ops, i, 0, 0, 0);
        if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 5)
            total += call0(0x436D70u, ops, i, 0, 0, 0);
    }

    if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 3) {
        int32_t s = 0;
        base = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
        for (i = 0; i < 8; i++) {
            if (m177_rds32(base + (size_t)i * 0x48E4u, 0x18u) == team)
                s += call0(0x436D84u, ops, i, 0, 0, 0);
        }
        total += s * 25;
    }
    if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 4) {
        int32_t s = 0;
        base = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
        for (i = 0; i < 8; i++) {
            if (m177_rds32(base + (size_t)i * 0x48E4u, 0x18u) == team)
                s += call0(0x436D84u, ops, i, 0, 0, 0);
        }
        total += s * 10;
    }
    if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 5) {
        int32_t s = 0;
        base = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
        for (i = 0; i < 8; i++) {
            if (m177_rds32(base + (size_t)i * 0x48E4u, 0x18u) == team)
                s += call0(0x436D84u, ops, i, 0, 0, 0);
        }
        total += s * 10;
    }

    base = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
    for (i = 0; i < 8; i++) {
        if (m177_rds32(base + (size_t)i * 0x48E4u, 0x18u) != team)
            continue;
        if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 3)
            total += call0(0x436E08u, ops, i, 0, 0, 0);
        if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 4)
            (void)call0(0x436E08u, ops, i, 0, 0, 0);
        if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 5)
            total += call0(0x436E08u, ops, i, 0, 0, 0);
    }
    return total;
}

static int32_t c181_mp_done_get(const ow_close181_globals *g,
                                const ow_close181_ops *ops)
{
    int32_t id = call0(0x4555F0u, ops, 0, 0, 0, 0);
    return (id >= 0 && id < 8) ? g->mp_done_656d4c[id] : 0;
}

static void c181_mp_done_inc(const ow_close181_globals *g,
                             const ow_close181_ops *ops)
{
    int32_t id = call0(0x4555F0u, ops, 0, 0, 0, 0);
    if (id >= 0 && id < 8)
        g->mp_done_656d4c[id]++;
}

static void c181_mp_score_add(const ow_close181_globals *g,
                              const ow_close181_ops *ops, int32_t delta)
{
    int32_t id = call0(0x4555F0u, ops, 0, 0, 0, 0);
    if (id >= 0 && id < 8)
        g->mp_score_656d6c[id] += delta;
}

/* 0x433F70: mission_sim_tick(void) */
void ow_mission_sim_tick(const ow_close181_globals *g,
                         const ow_close181_ops *ops)
{
    uint8_t *players = (uint8_t *)(uintptr_t)(uint32_t)call0(
        0x472714u, ops, 0, 0, 0, 0);
    int16_t dt16 = (int16_t)call0(0x4CC53Cu, ops, 0, 0, 0, 0);
    int32_t slot = 0;
    int32_t i;
    uint8_t *body;
    char msg[0x80];

    /* 1. Pickups, projectiles, triggers, switches, explosions */
    (void)call0(0x46E01Cu, ops, (int32_t)dt16, 0, 0, 0);
    {
        float dt_sec = ops->frame_dt_sec();
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.stack[0] = c181_f32_bits(dt_sec);
        (void)ops->call_regs(0x4A9888u, &a);
    }
    (void)call0(0x438B88u, ops, 0, 0, 0, 0);
    (void)call0(0x4235A0u, ops, 0, 0, 0, 0);
    (void)call0(0x427D84u, ops, 0, 0, 0, 0);

    for (i = 0; i < 8; i++) {
        uint8_t *rec = players + (size_t)i * 0x48E4u;
        if (rec[0x10u] != 0u && m171_rd32(rec, 0x00u) == 0u) {
            slot = i;
            break;
        }
    }

    body = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);

    /* 2. Camera mode keys (0x49..0x4F, 0x63, 0x64) */
    if (body[0x32u] != 0u) {
        uint8_t *obj;
        *g->cam_mode_64af40 = 0;
        if ((int8_t)body[0x03u] == 0x0A)
            body[0x03u] = 0x0Bu;
        obj = (uint8_t *)(uintptr_t)m171_rd32(body, 0xF8u);
        m171_wr32(obj, 0x0Cu, 1u);
    } else if ((uint8_t)call0(0x4CDC84u, ops, 0x49, 0, 0, 0) != 0u) {
        if (*g->cam_latch_527c3c != 0u) {
            *g->cam_latch_527c3c = 0u;
            if (*g->cam_mode_64af40 == 0) {
                body[0x03u] = (uint8_t)(body[0x03u] - 1u);
            } else {
                body[0x03u] = 0x0Bu;
                m177_wr16(body, 0x350u, 0);
                m177_wr16(body, 0x352u, 0);
                m177_wr16(body, 0x354u, 0);
            }
            *g->cam_mode_64af40 = 0;
            if ((int8_t)body[0x03u] < 0x0A)
                body[0x03u] = 0x0Au;
        }
    } else if ((uint8_t)call0(0x4CDC84u, ops, 0x4A, 0, 0, 0) != 0u) {
        if (*g->cam_latch_527c3c != 0u) {
            *g->cam_latch_527c3c = 0u;
            if (*g->cam_mode_64af40 == 0) {
                body[0x03u] = (uint8_t)(body[0x03u] + 1u);
            } else {
                body[0x03u] = 0x0Bu;
                m177_wr16(body, 0x350u, 0);
                m177_wr16(body, 0x352u, 0);
                m177_wr16(body, 0x354u, 0);
            }
            *g->cam_mode_64af40 = 0;
            if ((int8_t)body[0x03u] > 0x0E)
                body[0x03u] = 0x0Eu;
        }
    } else if ((uint8_t)call0(0x4CDC84u, ops, 0x4B, 0, 0, 0) != 0u) {
        if (*g->cam_latch_527c3c != 0u) {
            *g->cam_latch_527c3c = 0u;
            if (*g->cam_mode_64af40 == 0) {
                body[0x03u] = 0x0Au;
            } else {
                body[0x03u] = 0x0Bu;
                m177_wr16(body, 0x350u, 0);
                m177_wr16(body, 0x352u, 0);
                m177_wr16(body, 0x354u, 0);
            }
            *g->cam_mode_64af40 = 0;
        }
    } else if ((uint8_t)call0(0x4CDC84u, ops, 0x4C, 0, 0, 0) != 0u) {
        if (*g->cam_latch_527c3c != 0u) {
            *g->cam_latch_527c3c = 0u;
            if (*g->cam_mode_64af40 == 0) {
                body[0x03u] = 0x0Bu;
            } else {
                body[0x03u] = 0x0Bu;
                m177_wr16(body, 0x350u, 0);
                m177_wr16(body, 0x352u, 0);
                m177_wr16(body, 0x354u, 0);
            }
            *g->cam_mode_64af40 = 0;
        }
    } else if ((uint8_t)call0(0x4CDC84u, ops, 0x4D, 0, 0, 0) != 0u) {
        if (*g->cam_latch_527c3c != 0u) {
            *g->cam_latch_527c3c = 0u;
            if (*g->cam_mode_64af40 == 0) {
                body[0x03u] = 0x0Cu;
            } else {
                body[0x03u] = 0x0Bu;
                m177_wr16(body, 0x350u, 0);
                m177_wr16(body, 0x352u, 0);
                m177_wr16(body, 0x354u, 0);
            }
            *g->cam_mode_64af40 = 0;
        }
    } else if ((uint8_t)call0(0x4CDC84u, ops, 0x4E, 0, 0, 0) != 0u) {
        if (*g->cam_latch_527c3c != 0u) {
            *g->cam_latch_527c3c = 0u;
            if (*g->cam_mode_64af40 == 0) {
                body[0x03u] = 0x0Du;
            } else {
                body[0x03u] = 0x0Bu;
                m177_wr16(body, 0x350u, 0);
                m177_wr16(body, 0x352u, 0);
                m177_wr16(body, 0x354u, 0);
            }
            *g->cam_mode_64af40 = 0;
        }
    } else if ((uint8_t)call0(0x4CDC84u, ops, 0x4F, 0, 0, 0) != 0u) {
        if (*g->cam_latch_527c3c != 0u) {
            *g->cam_latch_527c3c = 0u;
            if (*g->cam_mode_64af40 == 0) {
                body[0x03u] = 0x0Eu;
            } else {
                body[0x03u] = 0x0Bu;
                m177_wr16(body, 0x350u, 0);
                m177_wr16(body, 0x352u, 0);
                m177_wr16(body, 0x354u, 0);
            }
            *g->cam_mode_64af40 = 0;
        }
    } else if ((uint8_t)call0(0x4CDC84u, ops, 0x63, 0, 0, 0) != 0u) {
        if (call0(0x420254u, ops, 0x1D, 0, 0, 0) != 0) {
            uint8_t is_mp = (uint8_t)call0(0x455578u, ops, 0, 0, 0, 0);
            int32_t nxt = *g->cam_idx_64af3c + 1;
            if (*g->cam_latch_527c3c != 0u) {
                int32_t cnt;
                *g->cam_latch_527c3c = 0u;
                *g->cam_idx_64af3c = nxt;
                *g->cam_mode_64af40 = 1;
                body[0x03u] = 0x10u;
                cnt = is_mp != 0u ? call0(0x4555C4u, ops, 0, 0, 0, 0)
                                  : call0(0x4117E8u, ops, 0, 0, 0, 0);
                if (cnt <= *g->cam_idx_64af3c)
                    *g->cam_idx_64af3c = 0;
            }
        }
    } else if ((uint8_t)call0(0x4CDC84u, ops, 0x64, 0, 0, 0) != 0u) {
        if (call0(0x420254u, ops, 0x1D, 0, 0, 0) != 0) {
            uint8_t is_mp = (uint8_t)call0(0x455578u, ops, 0, 0, 0, 0);
            int32_t prv = *g->cam_idx_64af3c - 1;
            if (*g->cam_latch_527c3c != 0u) {
                *g->cam_latch_527c3c = 0u;
                *g->cam_idx_64af3c = prv;
                *g->cam_mode_64af40 = 1;
                body[0x03u] = 0x10u;
                if (prv < 0) {
                    int32_t cnt = is_mp != 0u ? call0(0x4555C4u, ops, 0, 0, 0, 0)
                                              : call0(0x4117E8u, ops, 0, 0, 0, 0);
                    *g->cam_idx_64af3c = cnt - 1;
                }
            }
        }
    } else {
        *g->cam_latch_527c3c = 1u;
    }

    /* 3. Key 0x58: HUD visibility toggle */
    if ((uint8_t)call0(0x4CDC84u, ops, 0x58, 0, 0, 0) != 0u) {
        if (*g->hud_latch_527c38 != 0) {
            *g->hud_latch_527c38 = 0;
            *g->hud_vis_64b1d8 ^= 1u;
        }
    } else {
        *g->hud_latch_527c38 = 1;
    }

    /* 4. Key 0x30: Glider deploy / retract */
    if ((uint8_t)call0(0x4CDC84u, ops, 0x30, 0, 0, 0) != 0u) {
        if (*g->glider_latch_527c34 != 0u) {
            uint8_t *b;
            *g->glider_latch_527c34 = 0u;
            b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
            if (b[0x05u] != 0u) {
                uint8_t *b1 = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                if (b1[0x20u] == 0u) {
                    uint8_t *b2 = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                    if (b2[0x21u] == 0u) {
                        uint8_t *b3 = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                        if (b3[0x1Fu] == 0u) {
                            uint8_t *b4 = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                            if (c181_abs32((int32_t)m177_rds16(b4, 0x260u)) < 0x320) {
                                int allow = 0;
                                if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u) {
                                    b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                    b[0x05u] = 0u;
                                    allow = call0(0x457000u, ops, 0, 0, 0, 0) != 0;
                                } else {
                                    uint8_t *w;
                                    b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                    b[0x05u] = 0u;
                                    w = (uint8_t *)(uintptr_t)(uint32_t)call0(0x4843D4u, ops, 0, 0, 0, 0);
                                    allow = w[0x30B4u] != 0u;
                                }
                                if (allow) {
                                    b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                    m171_wr32(b, 0x314u, (uint32_t)(m177_rds32(b, 0x314u) - 0x20));
                                    b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                    m171_wr32(b, 0x320u, (uint32_t)(m177_rds32(b, 0x320u) - 0x40));
                                }
                                b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                (void)call0(0x431A60u, ops, (int32_t)(uintptr_t)b, 0, 0, 0);
                                b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                b[0x2Bu] = 0u;
                                b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                b[0x2Cu] = 0u;
                                b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                b[0x49u] = 0u;
                                b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                b[0x19u] = 1u;
                                b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                m177_wr16(b, 0x60u, 0);
                                {
                                    uint8_t *bs, *bd;
                                    bs = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                    bd = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                    m177_wr16(bd, 0x270u, m177_rds16(bs, 0x260u));
                                    bs = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                    bd = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                    m177_wr16(bd, 0x272u, m177_rds16(bs, 0x262u));
                                    bs = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                    bd = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                                    m177_wr16(bd, 0x274u, m177_rds16(bs, 0x264u));
                                }
                            }
                        }
                    }
                }
            } else {
                int allow = 0;
                if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u) {
                    int32_t fl = call0(0x457000u, ops, 0, 0, 0, 0);
                    b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                    b[0x05u] = (uint8_t)fl;
                    allow = call0(0x457000u, ops, 0, 0, 0, 0) != 0;
                } else {
                    uint8_t *w = (uint8_t *)(uintptr_t)(uint32_t)call0(0x4843D4u, ops, 0, 0, 0, 0);
                    b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                    b[0x05u] = w[0x30B4u];
                    w = (uint8_t *)(uintptr_t)(uint32_t)call0(0x4843D4u, ops, 0, 0, 0, 0);
                    allow = w[0x30B4u] != 0u;
                }
                if (allow) {
                    b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                    m171_wr32(b, 0x314u, (uint32_t)(m177_rds32(b, 0x314u) + 0x20));
                    b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                    m171_wr32(b, 0x320u, (uint32_t)(m177_rds32(b, 0x320u) + 0x40));
                }
                b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                m177_wr16(b, 0x5Eu, 0);
                b = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
                (void)call0(0x431A60u, ops, (int32_t)(uintptr_t)b, 0, 0, 0);
            }
        }
    } else {
        *g->glider_latch_527c34 = 1u;
    }

    /* 5. Multiplayer networking & match victory rules */
    if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u) {
        (void)call0(0x466D50u, ops,
                    (int32_t)(uintptr_t)(players + (size_t)slot * 0x48E4u),
                    slot, 0, 0);
        (void)call0(0x4DC56Cu, ops, (int32_t)(uintptr_t)g->net_mgr_71bed4, 0, 0, 0);
        (void)call0(0x4673E0u, ops, 0, 0, 0, 0);
        (void)call0(0x466E94u, ops, 1, 0, 0, 0);
        (void)call0(0x42323Cu, ops, 0, 0, 0, 0);

        if (call0(0x420254u, ops, 0x1F, 0, 0, 0) != 0) {
            if (*g->cheat31_latch_527c40 != 0) {
                if ((uint8_t)call0(0x4CDC84u, ops, 0x73, 0, 0, 0) != 0u) {
                    *g->cheat31_latch_527c40 = 0;
                    (void)call0(0x47486Cu, ops, 0, 0, 0, 0);
                }
            } else if ((uint8_t)call0(0x4CDC84u, ops, 0x73, 0, 0, 0) == 0u) {
                *g->cheat31_latch_527c40 = 1;
            }
        }

        if (*g->mp_timer_on_64b5f8 != 0) {
            int32_t rem = call0(0x486F34u, ops, 0, 0, 0, 0);
            *g->mp_timer_val_64b5f4 = rem;
            if (rem <= 0 && c181_mp_done_get(g, ops) == 0) {
                (void)call0(0x47AC6Cu, ops, 4, 0x1B0, 0, 0);
                (void)call0(0x4B631Cu, ops, (int32_t)(*g->sound_obj_a045a4),
                            (int32_t)(uintptr_t)g->wav_520d44, 0x32, 0);
                (void)call0(0x4B631Cu, ops, (int32_t)(*g->sound_obj_a045a4),
                            (int32_t)(uintptr_t)g->wav_520d60, 0x34, 0);
                (void)c181_load_str(g, ops, 0x724, msg, 0x80);
                (void)call0(0x471C2Cu, ops, (int32_t)(uintptr_t)msg, 0, 0, 0);
                c181_mp_done_inc(g, ops);
            }
        }

        if (call0(0x455790u, ops, 0, 0, 0, 0) > 0) {
            int32_t m0 = call0(0x4556F8u, ops, 0, 0, 0, 0);
            if (m0 == 3 || call0(0x4556F8u, ops, 0, 0, 0, 0) == 4) {
                if (c181_mp_done_get(g, ops) == 0) {
                    int32_t tm;
                    for (tm = 0; tm < 2; tm++) {
                        int32_t lim = call0(0x455790u, ops, 0, 0, 0, 0);
                        int32_t sc = c181_mp_team_score_a(tm, g, ops);
                        if (sc >= lim) {
                            (void)call0(0x47AC6Cu, ops, 4, 0x1B0, 0, 0);
                            (void)call0(0x4B631Cu, ops, (int32_t)(*g->sound_obj_a045a4),
                                        (int32_t)(uintptr_t)g->wav_520d7c, 0x32, 0);
                            (void)call0(0x4B631Cu, ops, (int32_t)(*g->sound_obj_a045a4),
                                        (int32_t)(uintptr_t)g->wav_520d98, 0x33, 0);
                            (void)c181_load_str(g, ops, 0x71E, msg, 0x80);
                            (void)call0(0x471C2Cu, ops, (int32_t)(uintptr_t)msg, 0, 0, 0);
                            (void)c181_load_str_arg(g, ops, 0x71F, msg, 0x80, lim);
                            (void)call0(0x471C2Cu, ops, (int32_t)(uintptr_t)msg, 0, 0, 0);
                            c181_mp_done_inc(g, ops);
                            break;
                        }
                    }
                }
            } else if (c181_mp_done_get(g, ops) == 0) {
                for (i = 0; i < 8; i++) {
                    int32_t lim = call0(0x455790u, ops, 0, 0, 0, 0);
                    int32_t sc = call0(0x436BECu, ops, i, 0, 0, 0);
                    if (sc >= lim) {
                        (void)call0(0x47AC6Cu, ops, 4, 0x1B0, 0, 0);
                        (void)call0(0x4B631Cu, ops, (int32_t)(*g->sound_obj_a045a4),
                                    (int32_t)(uintptr_t)g->wav_520db4, 0x32, 0);
                        (void)call0(0x4B631Cu, ops, (int32_t)(*g->sound_obj_a045a4),
                                    (int32_t)(uintptr_t)g->wav_520dd0, 0x33, 0);
                        (void)c181_load_str(g, ops, 0x71E, msg, 0x80);
                        (void)call0(0x471C2Cu, ops, (int32_t)(uintptr_t)msg, 0, 0, 0);
                        (void)c181_load_str_arg(g, ops, 0x71F, msg, 0x80, lim);
                        (void)call0(0x471C2Cu, ops, (int32_t)(uintptr_t)msg, 0, 0, 0);
                        c181_mp_done_inc(g, ops);
                        break;
                    }
                }
            }
        }

        if ((uint8_t)call0(0x455454u, ops, 0, 0, 0, 0) != 0u) {
            if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 3 &&
                call0(0x4557B0u, ops, 0, 0, 0, 0) == 0 &&
                c181_mp_done_get(g, ops) == 0) {
                int32_t loc;
                (void)call0(0x4B631Cu, ops, (int32_t)(*g->sound_obj_a045a4),
                            (int32_t)(uintptr_t)g->wav_520dec, 0x32, 0);
                (void)call0(0x4B631Cu, ops, (int32_t)(*g->sound_obj_a045a4),
                            (int32_t)(uintptr_t)g->wav_520e08, 0x3D, 0);
                (void)c181_load_str(g, ops, 0x71E, msg, 0x80);
                (void)call0(0x471C2Cu, ops, (int32_t)(uintptr_t)msg, 0, 0, 0);
                (void)c181_load_str(g, ops, 0x72A, msg, 0x80);
                (void)call0(0x471C2Cu, ops, (int32_t)(uintptr_t)msg, 0, 0, 0);
                c181_mp_score_add(g, ops, 0x32);
                c181_mp_done_inc(g, ops);
                loc = call0(0x4555F0u, ops, 0, 0, 0, 0);
                (void)call0(0x455C84u, ops, loc, 0x32, 4, 0);
                (void)call0(0x47AC6Cu, ops, 4, 0x1B0, 0, 0);
            }
            if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 0 &&
                call0(0x4557B0u, ops, 0, 0, 0, 0) == 0 &&
                c181_mp_done_get(g, ops) == 0) {
                int32_t loc;
                (void)call0(0x4B631Cu, ops, (int32_t)(*g->sound_obj_a045a4),
                            (int32_t)(uintptr_t)g->wav_520e24, 0x32, 0);
                (void)call0(0x4B631Cu, ops, (int32_t)(*g->sound_obj_a045a4),
                            (int32_t)(uintptr_t)g->wav_520e40, 0x3D, 0);
                (void)c181_load_str(g, ops, 0x71E, msg, 0x80);
                (void)call0(0x471C2Cu, ops, (int32_t)(uintptr_t)msg, 0, 0, 0);
                (void)c181_load_str(g, ops, 0x72A, msg, 0x80);
                (void)call0(0x471C2Cu, ops, (int32_t)(uintptr_t)msg, 0, 0, 0);
                c181_mp_score_add(g, ops, 0x32);
                c181_mp_done_inc(g, ops);
                loc = call0(0x4555F0u, ops, 0, 0, 0, 0);
                (void)call0(0x455C84u, ops, loc, 0x32, 0, 0);
                (void)call0(0x47AC6Cu, ops, 4, 0x1B0, 0, 0);
            }
            if (call0(0x4556F8u, ops, 0, 0, 0, 0) == 1 &&
                call0(0x4557B0u, ops, 0, 0, 0, 0) == 0 &&
                c181_mp_done_get(g, ops) == 0) {
                int32_t loc;
                (void)call0(0x4B631Cu, ops, (int32_t)(*g->sound_obj_a045a4),
                            (int32_t)(uintptr_t)g->wav_520e5c, 0x32, 0);
                (void)call0(0x4B631Cu, ops, (int32_t)(*g->sound_obj_a045a4),
                            (int32_t)(uintptr_t)g->wav_520e78, 0x3D, 0);
                (void)c181_load_str(g, ops, 0x71E, msg, 0x80);
                (void)call0(0x471C2Cu, ops, (int32_t)(uintptr_t)msg, 0, 0, 0);
                (void)c181_load_str(g, ops, 0x72A, msg, 0x80);
                (void)call0(0x471C2Cu, ops, (int32_t)(uintptr_t)msg, 0, 0, 0);
                c181_mp_score_add(g, ops, 0x14);
                c181_mp_done_inc(g, ops);
                loc = call0(0x4555F0u, ops, 0, 0, 0, 0);
                (void)call0(0x455C84u, ops, loc, 0x14, 1, 0);
                (void)call0(0x47AC6Cu, ops, 4, 0x1B0, 0, 0);
            }
        }

        if ((uint8_t)call0(0x4554BCu, ops, 0, 0, 0, 0) != 0u) {
            int32_t m0 = call0(0x4556F8u, ops, 0, 0, 0, 0);
            if ((m0 == 3 || call0(0x4556F8u, ops, 0, 0, 0, 0) == 4) &&
                call0(0x4557B0u, ops, 0, 0, 0, 0) == 0 &&
                c181_mp_done_get(g, ops) == 0) {
                int32_t loc, my_team, opp_team, my_sc, opp_sc, win_state;
                c181_mp_score_add(g, ops, 0x32);
                c181_mp_done_inc(g, ops);
                loc = call0(0x4555F0u, ops, 0, 0, 0, 0);
                (void)call0(0x455C84u, ops, loc, 0x32, 4, 1);
                loc = call0(0x4555F0u, ops, 0, 0, 0, 0);
                my_team = call0(0x455630u, ops, loc, 0, 0, 0) - 1;
                opp_team = (my_team == 0) ? 1 : 0;
                win_state = 1;
                my_sc = c181_mp_team_score_b(my_team, ops);
                opp_sc = c181_mp_team_score_b(opp_team, ops);
                if (opp_sc > my_sc)
                    win_state = 0;
                if (opp_sc == my_sc)
                    win_state = 2;
                if (win_state == 1) {
                    (void)call0(0x4B631Cu, ops, (int32_t)(*g->sound_obj_a045a4),
                                (int32_t)(uintptr_t)g->wav_520e94, 0x32, 0);
                    (void)c181_load_str(g, ops, 0x71E, msg, 0x80);
                    (void)call0(0x471C2Cu, ops, (int32_t)(uintptr_t)msg, 0, 0, 0);
                }
                (void)call0(0x47AC6Cu, ops, 4, 0x1B0, 0, 0);
            }
        }
    }

    /* 6. Player sim, world tick, units, debris, particles */
    (void)call0(0x47117Cu, ops, 0, 0, 0, 0);
    (void)call0(0x4843FCu, ops, 0, 0, 0, 0);
    {
        uint8_t *p0 = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
        /* 0x48257C inlined: p0 + 0x24 */
        (void)call0(0x411E78u, ops, (int32_t)(uintptr_t)(p0 + 0x24u), 1, 0, 0);
    }
    (void)call0(0x426C94u, ops, 0, 0, 0, 0);
    (void)call0(0x427324u, ops, 0, 0, 0, 0);

    /* 7. Camera target / spectator / weaponcam / audio listener tail */
    body = (uint8_t *)(uintptr_t)(uint32_t)call0(0x46E4C0u, ops, slot, 0, 0, 0);
    {
        int32_t look[3];
        look[0] = m177_rds32(body, 0x364u);
        look[1] = m177_rds32(body, 0x368u);
        look[2] = 0;
        (void)call0(0x4E1AF8u, ops, (int32_t)(uintptr_t)look, 0, 0, 0);
    }

    if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) != 0u)
        (void)call0(0x46E4C0u, ops, (slot == 0) ? 1 : 0, 0, 0, 0);

    if (*g->cam_mode_64af40 == 1) {
        if ((uint8_t)call0(0x455578u, ops, 0, 0, 0, 0) == 0u) {
            (void)call0(0x4117F0u, ops, *g->cam_idx_64af3c,
                        (int32_t)(uintptr_t)(body + 0x37Cu), 0, 0);
            body[0x03u] = 0x10u;
            (void)call0(0x414208u, ops, *g->cam_idx_64af3c,
                        (int32_t)(uintptr_t)(body + 0x37Cu),
                        (int32_t)(uintptr_t)(body + 0x370u), 0);
        } else {
            uint8_t *rec = (uint8_t *)(uintptr_t)(uint32_t)call0(
                0x47271Cu, ops, *g->cam_idx_64af3c, 0, 0, 0);
            uint8_t *robj = (uint8_t *)(uintptr_t)m171_rd32(rec, 0x04u);
            memcpy(body + 0x370u, rec + 0x24u, 12u);
            if (robj != NULL) {
                int32_t off[3] = { 0, -0x280, 0x180 };
                (void)call0(0x4C6684u, ops, (int32_t)(uintptr_t)(robj + 0xB4u),
                            (int32_t)(uintptr_t)off,
                            (int32_t)(uintptr_t)(body + 0x37Cu), 0);
                m171_wr32(body, 0x37Cu,
                          (uint32_t)(m177_rds32(body, 0x37Cu) + m177_rds32(rec, 0x24u)));
                m171_wr32(body, 0x380u,
                          (uint32_t)(m177_rds32(body, 0x380u) + m177_rds32(rec, 0x28u)));
                m171_wr32(body, 0x384u,
                          (uint32_t)(m177_rds32(body, 0x384u) + m177_rds32(rec, 0x2Cu)));
            } else {
                m171_wr32(body, 0x37Cu, m171_rd32(rec, 0x24u));
                m171_wr32(body, 0x380u, (uint32_t)(m177_rds32(rec, 0x28u) - 0x280));
                m171_wr32(body, 0x384u, (uint32_t)(m177_rds32(rec, 0x2Cu) + 0x280));
            }
        }
    } else {
        uint8_t *p0 = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
        if (p0[0x462Du] != 0u) {
            p0 = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
            if (m177_rds32(p0, 0x460Cu) >= 0) {
                int32_t pidx;
                uint8_t *pr;
                p0 = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
                pidx = m177_rds32(p0, 0x460Cu);
                pr = (uint8_t *)(uintptr_t)(uint32_t)call0(0x4A8B10u, ops, pidx, 0, 0, 0);
                if (pr[0x40u] != 0u && m177_rds16(pr, 0x30u) > 0) {
                    m171_wr32(body, 0x37Cu, m171_rd32(pr, 0x0Cu));
                    m171_wr32(body, 0x380u, m171_rd32(pr, 0x10u));
                    m171_wr32(body, 0x384u, (uint32_t)(m177_rds32(pr, 0x14u) + 0x60));
                    memcpy(body + 0x370u, pr, 12u);
                } else {
                    p0 = (uint8_t *)(uintptr_t)(uint32_t)call0(0x472714u, ops, 0, 0, 0, 0);
                    m171_wr32(p0, 0x460Cu, 0xFFFFFFFFu);
                }
                body[0x03u] = 0x10u;
                goto audio_tail;
            }
        }
        if ((int8_t)body[0x03u] == 0x10) {
            m177_wr16(body, 0x350u, 0);
            m177_wr16(body, 0x352u, 0);
            m177_wr16(body, 0x354u, 0);
            body[0x03u] = 0x0Bu;
        }
    }

audio_tail:
    {
        int32_t snd = (int32_t)(*g->sound_obj_a045a4);
        int32_t prec, spd;
        (void)call0(0x4B5F08u, ops, snd, (int32_t)(uintptr_t)(body + 0x254u), 0, 0);
        prec = call0(0x47271Cu, ops, slot, 0, 0, 0);
        spd = call0(0x473B50u, ops, prec, 0, 0, 0);
        (void)call0(0x4B5F18u, ops, (int32_t)(*g->sound_obj_a045a4), spd, 0, 0);
        (void)call0(0x4B5F20u, ops, (int32_t)(*g->sound_obj_a045a4),
                    (int32_t)(int8_t)body[0x07u], 0, 0);
        (void)call0(0x4B5F28u, ops, (int32_t)(*g->sound_obj_a045a4),
                    (int32_t)(int8_t)body[0x05u], 0, 0);
        (void)call0(0x4A690Cu, ops, (int32_t)(uintptr_t)body, 0, 0, 0);
        (void)call0(0x4A2AECu, ops, 0, 0, 0, 0);
    }
}

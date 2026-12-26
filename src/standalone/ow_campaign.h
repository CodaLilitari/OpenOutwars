#ifndef OW_CAMPAIGN_H
#define OW_CAMPAIGN_H

/* OpenOutwars Stage 2 Frozen Contract: Campaign (.CMP), Briefings & Save Profiles.
 *
 * Owner of implementation: `parity-ai-campaign` worker
 *   - src/standalone/ow_campaign.c
 *   - cmake/Stage2_AiCampaign.cmake (defines OW_STAGE2_HAVE_AI_CAMPAIGN=1)
 *
 * Verified binary layout of retail GOG `outwars.cmp` (10,816 B = 26 x 416 B):
 *   +0x000  char    mission_name[64]   ("mik01", "oasis1".."dead04")
 *   +0x040  int32_t disc_number        (1 = CD1 mik01..anub05, 2 = CD2 rag01..dead04)
 *   +0x044  char    world_pcx[64]      ("tso.pcx", "tsa.pcx", "tsr.pcx", "tsj.pcx", "tsd.pcx")
 *   +0x084  char    mission_pcx[64]    ("tsm1.pcx", "tso1.pcx".."tsd4.pcx")
 *   +0x0C4  int32_t params[6]          ([0]=brief, [1]=debrief, [2]=loadout, [4]=tech, [5]=wingmen)
 *   +0x0DC  char    movies[3][65]      (each is a 64-byte name followed by its playback stage)
 *   +0x19F  uint8_t pad_byte           (total = 416 = 0x1A0 bytes)
 */

#include "phase3/ow_phase3_abi.h"
#include "vfs/ow_vfs.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_CMP_RECORD_BYTES   416u
#define OW_CMP_MAX_MISSIONS   32u
#define OW_CMP_MOVIE_SLOTS    3u
#define OW_CMP_MOVIE_NAME_CAP 64u
#define OW_CMP_MOVIE_BYTES    65u
#define OW_CMP_PARAM_COUNT    6u
#define OW_CMP_SAVE_SLOTS     8u

typedef enum ow_briefing_kind {
    OW_BRIEF_MISSION = 0, /* pre-mission briefing .txt */
    OW_BRIEF_ACCEPT  = 1, /* mission accept / orders .txt */
    OW_BRIEF_DEBRIEF = 2, /* victory debrief .txt */
    OW_BRIEF_FAIL    = 3, /* mission failure debrief .txt */
    OW_BRIEF_WON_OBJECTIVES  = 4, /* .da text */
    OW_BRIEF_LOST_OBJECTIVES = 5  /* .fa text */
} ow_briefing_kind;

typedef struct ow_cmp_record {
    char    mission_name[64];
    int32_t disc_number;
    char    world_pcx[64];
    char    mission_pcx[64];
    int32_t params[OW_CMP_PARAM_COUNT];
    char    movies[OW_CMP_MOVIE_SLOTS][OW_CMP_MOVIE_BYTES];
    uint8_t pad_byte;
} ow_cmp_record;

#if defined(__cplusplus)
static_assert(sizeof(ow_cmp_record) == OW_CMP_RECORD_BYTES,
              "ow_cmp_record must match exact 416-byte outwars.cmp record layout");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(ow_cmp_record) == OW_CMP_RECORD_BYTES,
               "ow_cmp_record must match exact 416-byte outwars.cmp record layout");
#endif

/* 0x4B6DA8 compares the byte after the name against the current stage.
 * Keep the stage at its retail offset in the fixed-size record. */
typedef enum ow_cmp_stage {
    OW_CMP_NO_MOVIE       = 0,
    OW_CMP_BEFORE_WORLD   = 1,
    OW_CMP_BEFORE_MISSION = 2,
    OW_CMP_BEFORE_BRIEF   = 3,
    OW_CMP_AFTER_BRIEF    = 4,
    OW_CMP_BEFORE_PLAY    = 5,
    OW_CMP_WIN            = 6,
    OW_CMP_AFTER_WIN      = 7,
    OW_CMP_LOSS           = 8,
    OW_CMP_AFTER_LOSS     = 9
} ow_cmp_stage;

static inline ow_cmp_stage ow_cmp_movie_stage(const ow_cmp_record *record, uint32_t slot)
{
    if (!record || slot >= OW_CMP_MOVIE_SLOTS || !record->movies[slot][0])
        return OW_CMP_NO_MOVIE;
    uint8_t stage = (uint8_t)record->movies[slot][OW_CMP_MOVIE_NAME_CAP];
    return stage <= OW_CMP_AFTER_LOSS ? (ow_cmp_stage)stage : OW_CMP_NO_MOVIE;
}

/* Resource ranges used by the armor and weapon lists in the GOG shell.
 * The campaign's technology field is separate from the .MIS default kit.
 * An assignment in the mission file can lie outside the choices offered. */
typedef struct ow_cmp_armory {
    int32_t top_suit, shoulders, mines, rifles, wingmen;
} ow_cmp_armory;

static inline ow_cmp_armory ow_cmp_armory_limits(const ow_cmp_record *record)
{
    /* 0x4C2EA7, 0x4C3C1E, 0x4C3CB3, 0x4C3D54 and 0x4BFB78.
     * Single Mission offers the full catalog. IA01 starts with two mates. */
    static const ow_cmp_armory levels[] = {
        {2, 3, 2, 1, 0}, {2, 4, 2, 2, 0}, {3, 6, 3, 3, 0}, {4, 7, 3, 4, 0}
    };
    int tier = record ? record->params[4] : 4;
    int mates = record ? record->params[5] : 2;
    ow_cmp_armory result = levels[tier >= 1 && tier <= 4 ? tier - 1 : 3];
    result.wingmen = mates < 0 ? 0 : mates > 2 ? 2 : mates;
    return result;
}

typedef struct ow_cmp_campaign {
    uint32_t      count;
    ow_cmp_record records[OW_CMP_MAX_MISSIONS];
} ow_cmp_campaign;

typedef struct ow_campaign_save {
    char     profile_name[64];
    uint32_t current_mission;                  /* 0..25 */
    uint32_t unlocked_tech;                    /* 0..4 */
    int32_t  suit_class;                       /* 0..4 */
    int32_t  gender;                           /* 0=male, 1=female */
    int32_t  weapons[5];                       /* .MIS 5-slot loadout indices */
    int32_t  squadmates[3];                    /* chosen wingmen (-1 = none) */
    int32_t  difficulty;                       /* 0=easy, 1=normal, 2=hard */
    uint32_t completed_mask;                   /* bit i = mission i completed */
    int32_t  mission_scores[OW_CMP_MAX_MISSIONS];
    uint32_t total_kills;
    uint32_t total_playtime_s;
    int32_t  custom_loadout;                   /* edited for current_mission */
} ow_campaign_save;

/* Parse binary outwars.cmp buffer into ow_cmp_campaign. Returns 0 on success. */
int ow_cmp_parse(const uint8_t *data, size_t size, ow_cmp_campaign *out);

/* Load outwars.cmp (default "outwars.cmp" if rel_path is NULL) via ow_vfs. */
int ow_cmp_load_vfs(const ow_vfs *vfs, const char *rel_path, ow_cmp_campaign *out);

/* Case-insensitive mission lookup in a parsed campaign. Returns pointer or NULL. */
const ow_cmp_record *ow_cmp_find(const ow_cmp_campaign *cmp, const char *mission_name,
                                 uint32_t *out_index);

/* Initialize a fresh campaign profile with retail defaults. */
void ow_campaign_save_defaults(ow_campaign_save *save, const char *profile_name);

/* Load/save JSON or INI campaign progression profile on disk. Returns 0 on success. */
int ow_campaign_save_load(const char *path, ow_campaign_save *out_save);
int ow_campaign_save_write(const char *path, const ow_campaign_save *save);

/* Compute platform-specific default save file path inside user config dir. */
int ow_campaign_default_save_path(const char *profile_name, char *out_path, size_t out_cap);

/* Record victory for mission_idx, unlock next mission & tech level. Returns next mission idx. */
int ow_campaign_advance_on_victory(ow_campaign_save *save, const ow_cmp_campaign *cmp,
                                   uint32_t mission_idx, int32_t score);

/* Load mission text from VFS. See OW_BRIEF_* above.
 * Returns 0 on success, -1 if not found. */
int ow_campaign_load_briefing(const ow_vfs *vfs, const char *mis_stem, int kind,
                              char *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_CAMPAIGN_H */

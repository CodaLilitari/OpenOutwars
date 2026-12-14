#include "ow_test.h"
#include "phase3/ow_phase3_abi.h"
#include "renderer/ow_sha256.h"

#include <stdlib.h>

typedef struct mock_env_kv {
    const char *key;
    const char *val;
} mock_env_kv;

typedef struct mock_env_table {
    const mock_env_kv *items;
    size_t             count;
} mock_env_table;

static const char *OW_P3_CALL mock_getenv(const char *name, void *ctx)
{
    const mock_env_table *tbl = (const mock_env_table *)ctx;
    size_t i;
    if (tbl == NULL || name == NULL) {
        return NULL;
    }
    for (i = 0; i < tbl->count; i++) {
        if (strcmp(tbl->items[i].key, name) == 0) {
            return tbl->items[i].val;
        }
    }
    return NULL;
}

static void test_sha256_fips180_4_vectors(void)
{
    char hex[OW_SHA256_HEX_SIZE];
    char hex_stream[OW_SHA256_HEX_SIZE];
    uint8_t digest[OW_SHA256_DIGEST_SIZE];
    ow_sha256_ctx ctx;
    uint8_t block_a[1000];
    uint8_t pattern[1024];
    const size_t chunk_sizes[] = { 1u, 3u, 7u, 55u, 56u, 63u, 64u, 65u, 137u };
    size_t i;

    /* Vector 1: empty string */
    ow_sha256_hex("", 0u, hex);
    OW_ASSERT_STREQ(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    /* Vector 2: "abc" */
    ow_sha256_hex("abc", 3u, hex);
    OW_ASSERT_STREQ(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    /* Vector 3: 448-bit (2-block) NIST vector */
    {
        const char *msg = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
        ow_sha256_hex(msg, strlen(msg), hex);
        OW_ASSERT_STREQ(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    }

    /* Vector 4: 896-bit NIST vector */
    {
        const char *msg =
            "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmno"
            "ijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
        ow_sha256_hex(msg, strlen(msg), hex);
        OW_ASSERT_STREQ(hex, "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1");
    }

    /* Vector 5: 1,000,000 repetitions of 'a' */
    memset(block_a, 'a', sizeof(block_a));
    ow_sha256_init(&ctx);
    for (i = 0; i < 1000u; i++) {
        ow_sha256_update(&ctx, block_a, sizeof(block_a));
    }
    ow_sha256_final(&ctx, digest);
    ow_sha256_to_hex(digest, hex);
    OW_ASSERT_STREQ(hex, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

    /* Streaming equivalence across varied chunk boundaries. */
    for (i = 0; i < sizeof(pattern); i++) {
        pattern[i] = (uint8_t)((i * 73u + 19u) & 0xFFu);
    }
    ow_sha256_hex(pattern, sizeof(pattern), hex);
    for (i = 0; i < sizeof(chunk_sizes) / sizeof(chunk_sizes[0]); i++) {
        size_t step = chunk_sizes[i];
        size_t pos = 0u;
        ow_sha256_init(&ctx);
        while (pos < sizeof(pattern)) {
            size_t n = sizeof(pattern) - pos;
            if (n > step) {
                n = step;
            }
            ow_sha256_update(&ctx, pattern + pos, n);
            pos += n;
        }
        ow_sha256_final(&ctx, digest);
        ow_sha256_to_hex(digest, hex_stream);
        OW_ASSERT_STREQ(hex_stream, hex);
    }
}

static void test_abi_layout_invariants(void)
{
    OW_ASSERT_EQ_U32(OW_PHASE3_ABI_VERSION, 1u);
    OW_ASSERT_EQ_U32(OW_PHASE3_PATH_CAP, 512u);
    OW_ASSERT_EQ_U32(OW_PHASE3_MAX_CHANNELS, 20u);

    /* Pointer-free POD ABI structs must have identical fixed sizes on 32-bit and 64-bit. */
    OW_ASSERT_EQ_SIZE(sizeof(ow_visual_switches),      52u);
    OW_ASSERT_EQ_SIZE(sizeof(ow_p3_atmosphere),        52u);
    OW_ASSERT_EQ_SIZE(sizeof(ow_p3_dik_event),         12u);
    OW_ASSERT_EQ_SIZE(sizeof(ow_p3_pointer_state),     16u);
    OW_ASSERT_EQ_SIZE(sizeof(ow_p3_gamepad_state),     24u);
    OW_ASSERT_EQ_SIZE(sizeof(ow_p3_listener),          52u);
    OW_ASSERT_EQ_SIZE(sizeof(ow_p3_sound_packet),      60u);
    OW_ASSERT_EQ_SIZE(sizeof(ow_p3_net_session_desc), 272u);

    /* Legacy enum values must all be 0 so zero-initialized configs stay Phase-2 safe. */
    OW_ASSERT_EQ_INT(OW_REN_LEGACY,   0);
    OW_ASSERT_EQ_INT(OW_INPUT_LEGACY, 0);
    OW_ASSERT_EQ_INT(OW_AUDIO_LEGACY, 0);
    OW_ASSERT_EQ_INT(OW_NET_LEGACY,   0);
    OW_ASSERT_EQ_INT(OW_VFS_LEGACY,   0);
}

static void test_config_defaults_and_presets(void)
{
    ow_phase3_config cfg;
    ow_visual_switches sw;
    mock_env_table empty = { NULL, 0u };

    ow_phase3_config_from_env(&cfg, mock_getenv, &empty);
    OW_ASSERT_EQ_U32(cfg.struct_size, (uint32_t)sizeof(cfg));
    OW_ASSERT_EQ_INT(ow_phase3_any_enabled(&cfg), 0);
    OW_ASSERT_EQ_INT(cfg.renderer, OW_REN_LEGACY);
    OW_ASSERT_EQ_INT(cfg.input,    OW_INPUT_LEGACY);
    OW_ASSERT_EQ_INT(cfg.audio,    OW_AUDIO_LEGACY);
    OW_ASSERT_EQ_INT(cfg.net,      OW_NET_LEGACY);
    OW_ASSERT_EQ_INT(cfg.vfs,      OW_VFS_LEGACY);
    OW_ASSERT_EQ_INT(cfg.visual_mode, OW_VMODE_CLASSIC_D3D);

    /* Classic: Direct3D preset */
    ow_phase3_resolve_visual_switches(&cfg, &sw);
    OW_ASSERT_EQ_U32(sw.struct_size, (uint32_t)sizeof(sw));
    OW_ASSERT_EQ_INT(sw.preset, OW_VMODE_CLASSIC_D3D);
    OW_ASSERT_EQ_INT(sw.fog_mode, OW_FOG_SCALAR);
    OW_ASSERT_EQ_INT(sw.filter_mode, OW_FILTER_D3D_FLAG80);
    OW_ASSERT_EQ_INT(sw.dither_16bit, 0);
    OW_ASSERT_EQ_INT(sw.width, 640);
    OW_ASSERT_EQ_INT(sw.height, 480);
    OW_ASSERT_EQ_INT(sw.fps_cap, 30);
    OW_ASSERT_EQ_INT(sw.msaa_samples, 0);
    OW_ASSERT_EQ_INT(sw.wide_fov, 0);
    OW_ASSERT_EQ_INT(sw.hd_textures, 0);
    OW_ASSERT_EQ_INT(sw.depth_bits, 16);
    OW_ASSERT_EQ_INT(sw.half_texel_uv, 1);

    /* Classic: Software preset */
    cfg.visual_mode = OW_VMODE_CLASSIC_SW;
    ow_phase3_resolve_visual_switches(&cfg, &sw);
    OW_ASSERT_EQ_INT(sw.preset, OW_VMODE_CLASSIC_SW);
    OW_ASSERT_EQ_INT(sw.fog_mode, OW_FOG_PER_CHANNEL);
    OW_ASSERT_EQ_INT(sw.filter_mode, OW_FILTER_NEAREST);
    OW_ASSERT_EQ_INT(sw.dither_16bit, 1);
    OW_ASSERT_EQ_INT(sw.width, 640);
    OW_ASSERT_EQ_INT(sw.height, 480);
    OW_ASSERT_EQ_INT(sw.fps_cap, 30);
    OW_ASSERT_EQ_INT(sw.depth_bits, 16);
    OW_ASSERT_EQ_INT(sw.half_texel_uv, 0);

    /* Enhanced preset */
    cfg.visual_mode = OW_VMODE_ENHANCED;
    ow_phase3_resolve_visual_switches(&cfg, &sw);
    OW_ASSERT_EQ_INT(sw.preset, OW_VMODE_ENHANCED);
    OW_ASSERT_EQ_INT(sw.fog_mode, OW_FOG_SCALAR);
    OW_ASSERT_EQ_INT(sw.filter_mode, OW_FILTER_ANISO);
    OW_ASSERT_EQ_INT(sw.dither_16bit, 0);
    OW_ASSERT_EQ_INT(sw.width, 1280);
    OW_ASSERT_EQ_INT(sw.height, 720);
    OW_ASSERT_EQ_INT(sw.fps_cap, 0);
    OW_ASSERT_EQ_INT(sw.msaa_samples, 4);
    OW_ASSERT_EQ_INT(sw.wide_fov, 1);
    OW_ASSERT_EQ_INT(sw.hd_textures, 1);
    OW_ASSERT_EQ_INT(sw.depth_bits, 24);
    OW_ASSERT_EQ_INT(sw.half_texel_uv, 0);
}

static void test_config_env_parsing_and_overrides(void)
{
    ow_phase3_config cfg;
    ow_visual_switches sw;

    /* Full Phase 3 stack + composable Enhanced + per-channel SW fog override. */
    {
        const mock_env_kv kvs[] = {
            { "OW_RENDERER",        "GL3" },
            { "OW_VISUAL_MODE",     "Enhanced" },
            { "OW_FOG_MODE",        "per_channel" },
            { "OW_FILTER_MODE",     "d3d_flag80" },
            { "OW_DITHER",          "on" },
            { "OW_RES",             "3840x2160" },
            { "OW_FPS_CAP",         "144" },
            { "OW_MSAA",            "8" },
            { "OW_WIDE_FOV",        "true" },
            { "OW_HD_TEX",          "0" },
            { "OW_INPUT",           "SDL3" },
            { "OW_AUDIO",           "sdl3" },
            { "OW_NET",             "WebRTC" },
            { "OW_VFS",             "CaseFold" },
            { "OW_TEX_DUMP_DIR",    "/tmp/tex_dump" },
            { "OW_TEX_PACK_DIR",    "/tmp/tex_pack" },
            { "OW_CAPTURE_DIR",     "/tmp/cap" },
            { "OW_INPUT_CONFIG",    "/tmp/input.ini" },
            { "OW_SFX_DUMP_DIR",    "/tmp/sfx_dump" },
            { "OW_SFX_PACK_DIR",    "/tmp/sfx_pack" },
            { "OW_MUSIC_DIR",       "/tmp/music" },
            { "OW_NET_SIGNAL",      "lan" },
            { "OW_ICE_SERVERS",     "stun:stun.l.google.com:19302" },
            { "OW_GAME_DIR",        "/data/outwars-gog" },
            { "OW_CUSTOM_MISN_DIR", "/data/custom_missions" }
        };
        mock_env_table tbl = { kvs, sizeof(kvs) / sizeof(kvs[0]) };

        ow_phase3_config_from_env(&cfg, mock_getenv, &tbl);
        OW_ASSERT_EQ_INT(ow_phase3_any_enabled(&cfg), 1);
        OW_ASSERT_EQ_INT(cfg.renderer, OW_REN_GL3);
        OW_ASSERT_EQ_INT(cfg.input, OW_INPUT_SDL3);
        OW_ASSERT_EQ_INT(cfg.audio, OW_AUDIO_SDL3);
        OW_ASSERT_EQ_INT(cfg.net, OW_NET_WEBRTC);
        OW_ASSERT_EQ_INT(cfg.vfs, OW_VFS_CASEFOLD);

        OW_ASSERT_STREQ(cfg.tex_dump_dir,    "/tmp/tex_dump");
        OW_ASSERT_STREQ(cfg.tex_pack_dir,    "/tmp/tex_pack");
        OW_ASSERT_STREQ(cfg.capture_dir,     "/tmp/cap");
        OW_ASSERT_STREQ(cfg.input_config,    "/tmp/input.ini");
        OW_ASSERT_STREQ(cfg.sfx_dump_dir,    "/tmp/sfx_dump");
        OW_ASSERT_STREQ(cfg.sfx_pack_dir,    "/tmp/sfx_pack");
        OW_ASSERT_STREQ(cfg.music_dir,       "/tmp/music");
        OW_ASSERT_STREQ(cfg.net_signal,      "lan");
        OW_ASSERT_STREQ(cfg.ice_servers,     "stun:stun.l.google.com:19302");
        OW_ASSERT_STREQ(cfg.game_dir,        "/data/outwars-gog");
        OW_ASSERT_STREQ(cfg.custom_misn_dir, "/data/custom_missions");

        ow_phase3_resolve_visual_switches(&cfg, &sw);
        OW_ASSERT_EQ_INT(sw.preset, OW_VMODE_ENHANCED);
        OW_ASSERT_EQ_INT(sw.fog_mode, OW_FOG_PER_CHANNEL);
        OW_ASSERT_EQ_INT(sw.filter_mode, OW_FILTER_D3D_FLAG80);
        OW_ASSERT_EQ_INT(sw.half_texel_uv, 1);
        OW_ASSERT_EQ_INT(sw.dither_16bit, 1);
        OW_ASSERT_EQ_INT(sw.width, 3840);
        OW_ASSERT_EQ_INT(sw.height, 2160);
        OW_ASSERT_EQ_INT(sw.fps_cap, 144);
        OW_ASSERT_EQ_INT(sw.msaa_samples, 8);
        OW_ASSERT_EQ_INT(sw.wide_fov, 1);
        OW_ASSERT_EQ_INT(sw.hd_textures, 0);
        OW_ASSERT_EQ_INT(sw.depth_bits, 24);
    }

    /* Alternate aliases: sdl3gpu + classic_sw + net backends. */
    {
        const mock_env_kv kvs[] = {
            { "OW_RENDERER",    "sdl3gpu" },
            { "OW_VISUAL_MODE", "classic_software" },
            { "OW_NET",         "loopback" }
        };
        mock_env_table tbl = { kvs, sizeof(kvs) / sizeof(kvs[0]) };
        ow_phase3_config_from_env(&cfg, mock_getenv, &tbl);
        OW_ASSERT_EQ_INT(ow_phase3_any_enabled(&cfg), 1);
        OW_ASSERT_EQ_INT(cfg.renderer, OW_REN_SDL3GPU);
        OW_ASSERT_EQ_INT(cfg.visual_mode, OW_VMODE_CLASSIC_SW);
        OW_ASSERT_EQ_INT(cfg.net, OW_NET_LOOPBACK);
        OW_ASSERT_EQ_INT(cfg.audio, OW_AUDIO_LEGACY);
    }

    {
        const mock_env_kv kvs[] = { { "OW_NET", "directplay" } };
        mock_env_table tbl = { kvs, 1u };
        ow_phase3_config_from_env(&cfg, mock_getenv, &tbl);
        OW_ASSERT_EQ_INT(cfg.net, OW_NET_DPLAY);
        OW_ASSERT_EQ_INT(ow_phase3_any_enabled(&cfg), 1);
    }

    {
        const mock_env_kv kvs[] = { { "OW_NET", "none" } };
        mock_env_table tbl = { kvs, 1u };
        ow_phase3_config_from_env(&cfg, mock_getenv, &tbl);
        OW_ASSERT_EQ_INT(cfg.net, OW_NET_NONE);
        OW_ASSERT_EQ_INT(ow_phase3_any_enabled(&cfg), 1);
    }

    /* Garbage/out-of-range values fall back safely without enabling Phase 3. */
    {
        const mock_env_kv kvs[] = {
            { "OW_RENDERER", "bogus" },
            { "OW_INPUT",    "bogus" },
            { "OW_AUDIO",    "bogus" },
            { "OW_NET",      "bogus" },
            { "OW_VFS",      "bogus" },
            { "OW_RES",      "10x10" },
            { "OW_MSAA",     "3" },
            { "OW_FPS_CAP",  "99999" },
            { "OW_DITHER",   "maybe" }
        };
        mock_env_table tbl = { kvs, sizeof(kvs) / sizeof(kvs[0]) };
        ow_phase3_config_from_env(&cfg, mock_getenv, &tbl);
        OW_ASSERT_EQ_INT(ow_phase3_any_enabled(&cfg), 0);
        OW_ASSERT_EQ_INT(cfg.width, 0);
        OW_ASSERT_EQ_INT(cfg.height, 0);
        OW_ASSERT_EQ_INT(cfg.msaa_samples, -1);
        OW_ASSERT_EQ_INT(cfg.fps_cap, -1);
        OW_ASSERT_EQ_INT(cfg.dither_16bit, -1);
    }

    /* Long path truncation safety (>= OW_PHASE3_PATH_CAP). */
    {
        char huge[700];
        mock_env_kv kvs[1];
        mock_env_table tbl;

        memset(huge, 'x', sizeof(huge) - 1u);
        huge[sizeof(huge) - 1u] = '\0';
        kvs[0].key = "OW_GAME_DIR";
        kvs[0].val = huge;
        tbl.items = kvs;
        tbl.count = 1u;

        ow_phase3_config_from_env(&cfg, mock_getenv, &tbl);
        OW_ASSERT_EQ_SIZE(strlen(cfg.game_dir), OW_PHASE3_PATH_CAP - 1u);
    }
}

int main(void)
{
    OW_RUN_TEST(test_sha256_fips180_4_vectors);
    OW_RUN_TEST(test_abi_layout_invariants);
    OW_RUN_TEST(test_config_defaults_and_presets);
    OW_RUN_TEST(test_config_env_parsing_and_overrides);
    OW_TEST_FINISH("test_bridge_abi");
}

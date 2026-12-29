/* test_network_games.c - network games of the original, played again by all who were in them
 *
 * traces/emulated/network.txt has whole games: tools/emulate_network.py runs the
 * original's own program several times, each in an emulator of its own, and they
 * play with one another. For each machine there are the keys and the times, and for
 * each update 16 bits of a hash of what the recorder would have written down: the
 * player who sits there, the squads, the end of the random numbers and the view,
 * the others as this machine has them, the points, the flags and the ball, and
 * every byte that it sends. The sounds have a hash for every 30 updates.
 *
 * Here as many engines play the same game. Each gets its own player's keys, and of the
 * others only what their engines have sent, as much later as it took there. The random
 * numbers begin where its own player's body has been made, and go on by themselves. So any
 * difference stays, and goes on to the others.
 *
 * That needs the game's files (OW_TEST_GAME_DIR). Without them only the file itself is
 * looked at. OW_RECORDINGS=TEXT[,TEXT...] takes only the games with one of the texts in
 * the name of their first machine. When one fails, make its recordings again with the
 * arguments that it begins with, write its changed mission out of the first of them, and
 * compare machine by machine:
 *   python3 tools/emulate_network.py GAME_DIR DIR ARGUMENTS --mission-file CHANGED.mis --name NAME
 *   python3 tools/emulate_game.py compare GAME_DIR BUILD/openoutwars DIR/NAME_0.owtr ... */
#include "standalone/ow_ai.h"
#include "standalone/ow_game.h"
#include "standalone/ow_music.h"
#include "standalone/ow_peers.h"
#include "standalone/ow_sounds.h"
#include "standalone/ow_trace_replay.h"

#include "recordings.h"

enum { TEXT = 65536, POST = 4096 };

/* Something that one of them has sent. All go through one turn after another, and what somebody has
 * sent by then comes in with the last of the DELAY turns from there. A picture takes a turn, those before
 * the first update as well: the host has fewer of them, for only when he begins the others hear of it. */
typedef struct letter {
    uint32_t        turn;
    int32_t         from;
    ow_peer_message what;
} letter;

typedef struct machine {
    recording     r;
    ow_trace_file trace;
    ow_game      *game;
    uint32_t      fired[OW_MIS_MAX_TRIGGERS];
    int           other, unheard;       /* an update was not the same, or something else was to be heard, */
    uint32_t      first, silent;        /* and that was here */
    uint32_t      sum;
    size_t        sent;                 /* so much of text[3] is what it has sent in this update */
    char          line[TEXT], ours[TEXT], text[4][TEXT];
} machine;

static machine all[OW_PEERS];
static letter  post[POST];
static uint32_t posted;

static int load(const char *game_dir, machine *m, const char *file)
{
    ow_game_config cfg;
    uint32_t begin = 0u, end = 0u, draws = 0u;
    ow_sim *sim;
    memset(&m->trace, 0, sizeof m->trace);
    m->trace.driver_id = m->r.driver;
    m->trace.whole[0] = m->r.whole[0];
    m->trace.whole[1] = m->r.whole[1];
    ow_game_config_defaults(&cfg);
    cfg.game_dir      = game_dir;
    cfg.headless      = 1;
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = "none";
    cfg.detail_level  = OW_DETAIL_HIGH;
    if (!recording_frames(&m->r, &m->trace) || ow_trace_parse_net(m->r.net, &m->trace) != 0 ||
        ow_game_create(&cfg, &m->game) != 0 || ow_game_load_mission(m->game, m->r.mission, file, 1u) != 0)
        return 0;
    sim = ow_game_sim(m->game);
    ow_ai_load_actors(sim, m->r.at_load);
    CHECK(ow_ai_actor_load_stats(sim, &begin, &end, &draws) == 0 && end == m->r.after_load,
          "%s: other random numbers as it loads", m->r.name);
    if (ow_trace_net_begin(sim, &m->trace) != 0) return 0;
    CHECK(sim->rng_state == m->r.first, "%s: the pictures before the first update take other random numbers", m->r.name);
    sim->rng_state = m->r.first;
    return 1;
}

static void let_go(machine *m)
{
    free(m->trace.frames);
    m->trace.frames = NULL;
    ow_game_destroy(m->game);
    m->game = NULL;
}

/* What has to go out, to come in with that turn */
static void collect(machine *m, uint32_t turn)
{
    ow_peer_message out;
    while (ow_peers_take(ow_game_sim(m->game), &out)) {
        m->sent = ow_trace_put_message(&out, m->text[3], m->sent, TEXT);
        CHECK(posted < POST, "%s: too many messages in turn %u", m->r.name, (unsigned)turn);
        if (posted == POST) return;
        post[posted].turn   = turn;
        post[posted].from   = m->trace.net.own;
        post[posted++].what = out;
    }
}

/* What a machine sends before an update is still in time for the turn. In the update there is then nothing left to say.
 * The recorder stops a machine only here, when its last update is over. */
static void before(machine *m, uint32_t i)
{
    ow_sim *sim = ow_game_sim(m->game);
    const uint32_t us = m->trace.frames[i < m->r.count ? i : i - 1u].dt_us;
    m->sent       = 0u;
    m->text[3][0] = '\0';
    memcpy(m->fired, sim->trigger_fire_count, sizeof m->fired);
    sim->audio_event_count = 0u;
    if (i < m->r.count) ow_trace_give_input(sim, &m->trace, i);
    sim->sim_time_us += us;
    ow_peers_before(sim);
    sim->sim_time_us -= us;
    collect(m, m->trace.net_pictures + i + (uint32_t)m->trace.net_delay - 1u);
}

/* An update of one machine, from the messages that have come to those that it sends */
static void update(machine *m, uint32_t i)
{
    ow_sim *sim = ow_game_sim(m->game);
    const ow_trace_frame *given = &m->trace.frames[i];
    const int own = m->trace.net.own;
    const uint32_t turn = m->trace.net_pictures + i;
    ow_trace_frame fr;
    uint32_t k;
    size_t n;
    int from;

    for (from = 0; from < OW_PEERS; from++)
        for (k = 0u; k < posted; k++) {
            const letter *l = &post[k];
            if (l->turn != turn || l->from != from) continue;
            if (l->what.size == 1u) {
                if (from != own || l->what.bytes[0] == OW_PEER_HOST) (void)ow_peers_hear(sim, from, l->what.bytes[0]);
            } else if (from != own && (l->what.slot < 0 || l->what.slot == own)) {
                (void)ow_peers_receive(sim, from, l->what.bytes, l->what.size);
            }
        }
    ow_sim_step_exact(sim, given->dt_ticks, given->dt_us);
    collect(m, turn + (uint32_t)m->trace.net_delay);

    ow_trace_capture_sim_frame(sim, i, given->dt_ticks, given->dt_us, given->actions, given->mouse_dx, given->mouse_dy,
                               m->fired, &fr);
    fr.has_rng_end = fr.has_view = 1;
    fr.rng_end = sim->rng_updated;
    for (k = 0u; k < 3u; k++) {
        fr.view[k] = sim->player.combat.body.view[k];
        fr.eye[k]  = sim->camera.pos[k];
    }
    for (k = 0u; k < 3u; k++) {
        (void)ow_peers_text(sim, "qbg"[k], m->text[k], TEXT);
        fr.net[k] = m->text[k];
    }
    fr.net[OW_TRACE_NET_SENT] = m->text[3];

    n = ow_trace_format_frame(m->line, sizeof m->line, &fr);
    if (n > 0u) m->line[n - 1u] = '\0'; /* the end of the line */
    k = fnv(0x811C9DC5u, m->line);
    if ((uint16_t)(k ^ k >> 16) != m->r.lines[i]) {
        m->other = 1;
        m->first = i;
        memcpy(m->ours, m->line, sizeof m->ours);
    }
    if (i % HEARD == 0u) m->sum = 0x811C9DC5u;
    for (k = 0u; k < 3u; k++) {
        m->text[k][0] = '\0';
        (void)(k < 2u ? ow_sound_text(sim, (int)k, m->text[k], TEXT) : ow_music_text(sim, m->text[k], TEXT));
    }
    snprintf(m->line, sizeof m->line, "%u ", (unsigned)i);
    m->sum = fnv(fnv(fnv(fnv(m->sum, m->line), m->text[0]), " "), m->text[1]);
    m->sum = fnv(fnv(fnv(m->sum, " "), m->text[2]), "\n");
    if (((i + 1u) % HEARD == 0u || i + 1u == m->r.count) &&
        (uint16_t)(m->sum ^ m->sum >> 16) != m->r.heard[i / HEARD]) {
        m->unheard = 1;
        m->silent  = i / HEARD * HEARD;
    }
}

/* After his last update somebody leaves, or the next one is the host then: a letter with one byte. */
static void leaves(uint32_t turn, int from, uint8_t what)
{
    letter *l = &post[posted];
    if (posted == POST) return;
    memset(l, 0, sizeof *l);
    l->turn          = turn;
    l->from          = from;
    l->what.slot     = -1;
    l->what.size     = 1u;
    l->what.bytes[0] = what;
    posted++;
}

/* Until all are through, or somebody does something else, for then so do the others. Returns the updates of all
 * machines. */
static unsigned play(const char *game_dir, int count)
{
    char changed[64]; /* of this run alone, for several may go on in the same folder */
    const int change = all[0].r.change[0] != '\0';
    uint32_t turn, k, left, last = 0u;
    unsigned played = 0u;
    int m, part, good = 1, same = 1, host = 0;
    snprintf(changed, sizeof changed, "test_network_%ld.mis", own_number());
    if (change && !write_changed(game_dir, &all[0].r, changed)) {
        CHECK(0, "%s: the mission's file cannot be changed", all[0].r.name);
        return 0u;
    }
    for (m = 0; m < count; m++) {
        if (good && !load(game_dir, &all[m], change ? changed : NULL)) {
            CHECK(0, "%s: the mission does not load", all[m].r.name);
            good = 0;
        }
        if (all[m].trace.net_pictures + all[m].r.count > last) last = all[m].trace.net_pictures + all[m].r.count;
    }
    posted = 0u;
    for (turn = 0u; good && same && turn < last; turn++) {
        for (k = left = 0u; k < posted; k++) /* what has come in is not needed any more */
            if (post[k].turn >= turn) post[left++] = post[k];
        posted = left;
        for (part = 0; part < 2; part++)
            for (m = 0; m < count; m++) {
                const uint32_t i = turn - all[m].trace.net_pictures;
                if (turn < all[m].trace.net_pictures) continue; /* he waits, */
                if (part == 0 && (i < all[m].r.count || (i == all[m].r.count && ow_game_sim(all[m].game)->ended == OW_MISSION_RUNNING)))
                    before(&all[m], i);
                if (part == 0 || i >= all[m].r.count) continue; /* or it is over for him */
                update(&all[m], i);
                played++;
                same = same && !all[m].other && !all[m].unheard;
                if (i + 1u == all[m].r.count && all[m].trace.net_leaves) {
                    const uint32_t then = turn + 1u + (uint32_t)all[m].trace.net_delay; /* when that turn is over */
                    int next = m + 1;
                    leaves(then, m, OW_PEER_GONE);
                    if (m != host) continue;
                    while (next < count && all[next].r.count <= i + 1u) next++;
                    host = next;
                    if (host < count) leaves(then, host, OW_PEER_HOST);
                }
            }
    }
    for (m = 0; m < count; m++) {
        const machine *x = &all[m];
        CHECK(!x->other, "%s: update %u is not the same, here it is\n%s", x->r.name, (unsigned)x->first, x->ours);
        CHECK(!x->unheard, "%s: something else is heard in the 30 updates from %u on", x->r.name, (unsigned)x->silent);
        let_go(&all[m]);
    }
    if (change) remove(changed);
    return played;
}

/* The next game: the machines come in the order of their slots. Returns how many, or 0 at the end */
static int next_game(char **p, int *good)
{
    int count = 0, players = 1;
    while (count < players && count < OW_PEERS) {
        machine *m = &all[count];
        const char *names = NULL;
        char *text = next_recording(*p, &m->r, good);
        m->other = m->unheard = 0;
        if (text == NULL) {
            *good = *good && count == 0;
            return 0;
        }
        *p = text;
        *good = *good && m->r.keys_n == m->r.count && m->r.times_n == m->r.count && m->r.clock_n == m->r.count &&
                m->r.lines_n == m->r.count && m->r.heard_n == (m->r.count + HEARD - 1u) / HEARD &&
                m->r.net[0] == '0' + count && m->r.net[1] == ',' && (names = strstr(m->r.net, " players=")) != NULL;
        CHECK(*good, "%s makes no sense", m->r.name);
        if (!*good) return 0;
        if (count == 0)
            for (names += 9; *names != '\0' && *names != ' '; names++) players += *names == ';';
        count++;
    }
    return count;
}

int main(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR"), *only = getenv("OW_RECORDINGS");
    unsigned played = 0u, machines = 0u, updates = 0u;
    size_t size = 0u;
    int good = 1, count;
    char *text = read_file(OW_TEST_RECORDINGS_DIR "/network.txt", &size), *p = text;
    CHECK(text != NULL, "%s is not there", OW_TEST_RECORDINGS_DIR "/network.txt");
    if (game_dir != NULL && game_dir[0] == '\0') game_dir = NULL;
    while (text != NULL && (count = next_game(&p, &good)) > 0) {
        if (game_dir == NULL || !is_wanted(all[0].r.name, only)) continue;
        updates += play(game_dir, count);
        machines += (unsigned)count;
        played++;
    }
    free(text);
    if (game_dir == NULL) printf("SKIP the games themselves (OW_TEST_GAME_DIR unset)\n");
    printf("network games: %u games, %u machines, %u updates played, %d checks, %d failed\n", played, machines, updates,
           g_checks, g_bad);
    return g_bad != 0;
}

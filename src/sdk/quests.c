/* The journal's read-only queries and the explicit conditional track and clear actions. The game's quests (its
   challenges, RSDB Challenge) come from <data>/zonai/quests.txt: each one's category, whether the journal lists it, its
   steps from Ready on and which of them show a text of their own. A quest's progress is game data's Step_<quest>: an
   enum whose members are NotReady, its steps and Complete (a member's murmur3). The journal's selected quest is game
   data's SelectChallengeHash: a UInt holding the selected quest's murmur3, 0 for none, which the game writes as the
   selection changes (data/names.txt quest_save_selected). The texts are the game's messages: ChallengeMsg/Info_<quest>
   (Name, a label for each step with a text of its own) and the journal's tabs, LayoutMsg/ChallengeLog_00 0000..0003 in
   its categories' order. A quest is in the journal while it is listed, its step is one of its own (not NotReady, not
   Complete) and that step or an earlier one shows a text; the journal shows the latest such text (a step without one
   keeps the one before). Only the explicit conditional track and clear actions change the marker. Journal queries use
   getters and message lookup. */
#include "sdk_int.h"

#include <stdlib.h>
#include <string.h>

enum {
    QUESTS = 512, /* quests.txt's quests at most (1.4.3: 285) */
    STEPS = 4096, /* their steps in all (1.4.3: 1077) */
    TABS = 4,     /* the categories: the journal's tabs, in the game's order */
    FILE_NAME = SDK_NAME + 32,
    UTF8_TAIL = 0xc0, /* a UTF-8 continuation byte: 10xxxxxx */
    UTF8_CONT = 0x80,
};

typedef struct {
    const char *name; /* into the file's text */
    uint32_t hash;    /* murmur3(name): the member Step_<quest> holds at this step */
    int own;          /* 1: the journal shows a text of its own at this step */
} Step;

typedef struct {
    const char *id, *category; /* into the file's text */
    int listed;                /* 1: the journal lists it */
    int first, steps;          /* its steps: step[first] (Ready) to step[first + steps - 1] */
    uint32_t id_hash;          /* murmur3(id): SelectChallengeHash while it is the selected one */
    uint32_t progress;         /* murmur3("Step_<id>"): its progress in game data */
} Quest;

static const char *const CATEGORIES[TABS] = {"Main", "ImportantMini", "Sub", "Mini"};
static const char STATE_PREFIX[] = "Step_";
static const char SELECTED[] = "SelectChallengeHash";
static const char TEXTS[] = "ChallengeMsg/Info_";
static const char TAB_TEXTS[] = "LayoutMsg/ChallengeLog_00";

static char *text; /* the file: the names point into it */
static Quest quest[QUESTS];
static Step step[STEPS];
static int nquests, nsteps;
static uint32_t selected_name; /* murmur3(SELECTED) */

/* "<step>:t" or "<step>:-" into s (the word cut at its colon): 1, or 0 when it is not one */
static int add_step(char *word, Step *s) {
    char *colon = strrchr(word, ':');
    if (!colon || colon == word || (colon[1] != 't' && colon[1] != '-') || colon[2]) {
        return 0;
    }
    *colon = 0;
    s->name = word;
    s->hash = sdk_murmur3(word);
    s->own = colon[1] == 't';
    return 1;
}

/* a line "<id> <category> <0|1> <step>:<t|-> ..." into q and its steps: 1, or 0 when it is not one (or they are full)
 */
static int add_quest(char *line, Quest *q) {
    char *save = NULL;
    char *id = strtok_r(line, " ", &save);
    char *category = strtok_r(NULL, " ", &save);
    const char *listed = strtok_r(NULL, " ", &save);
    char name[SDK_NAME];
    if (!id || !category || !listed || (strcmp(listed, "0") != 0 && strcmp(listed, "1") != 0)
        || strlen(id) + sizeof STATE_PREFIX > SDK_NAME) {
        return 0;
    }
    q->first = nsteps;
    q->steps = 0;
    for (char *w = strtok_r(NULL, " ", &save); w; w = strtok_r(NULL, " ", &save)) {
        if (nsteps == STEPS || !add_step(w, &step[nsteps])) {
            nsteps = q->first; /* the line left out whole */
            return 0;
        }
        nsteps++;
        q->steps++;
    }
    snprintf(name, sizeof name, "%s%s", STATE_PREFIX, id);
    q->id = id;
    q->category = category;
    q->listed = listed[0] == '1';
    q->id_hash = sdk_murmur3(id);
    q->progress = sdk_murmur3(name);
    return q->steps > 0;
}

int quests_load(const char *path) {
    char *t = zn_file_text(path, 0);
    if (!t) {
        return -1;
    }
    nquests = 0;
    nsteps = 0;
    for (char *save = NULL, *line = strtok_r(t, "\n", &save); line && nquests < QUESTS;
         line = strtok_r(NULL, "\n", &save)) {
        nquests += add_quest(line, &quest[nquests]);
    }
    if (nquests != 285) {
        free(t);
        nquests = nsteps = 0;
        return -1;
    }
    free(text); /* an earlier load's (once per install: before other threads read them) */
    text = t;
    selected_name = sdk_murmur3(SELECTED);
    return nquests;
}

/* q's step now into *now and the step whose text the journal shows: that step's index (of q's steps), or -1 when the
   journal does not have q (not listed, not begun, complete, no text shown yet, or game data does not answer) */
static int journal_step(const Quest *q, int *now) {
    uint32_t value = 0;
    int shown = -1;
    *now = -1;
    if (!q->listed || !gd_enum_top(q->progress, &value)) {
        return -1;
    }
    for (int i = 0; i < q->steps; i++) {
        const Step *s = &step[q->first + i];
        shown = s->own ? i : shown;
        if (s->hash == value) {
            *now = i;
            return shown;
        }
    }
    return -1; /* NotReady, Complete, or not one of its members */
}

/* 1: q is the journal's selected quest, 0: it is not, -1: unknown (game data does not answer, or no
   game_data_uint_top in names.txt) */
static int selected_of(const Quest *q) {
    uint32_t h = 0;
    return gd_uint_top(selected_name, &h) ? h == q->id_hash : -1;
}

static const Quest *quest_named(const char *id) {
    for (int i = 0; id && i < nquests; i++) {
        if (strcmp(quest[i].id, id) == 0) {
            return &quest[i];
        }
    }
    return NULL;
}

/* the quest whose ID has this hash: NULL for none, or when two have it */
static const Quest *quest_hashed(uint32_t hash) {
    const Quest *match = NULL;
    for (int i = 0; i < nquests; i++) {
        if (quest[i].id_hash == hash) {
            if (match) {
                return NULL;
            }
            match = &quest[i];
        }
    }
    return match;
}

int sdk_quest_count(void) {
    return nquests;
}

int sdk_quest_item(int index, char *id, char *category, char *now_step, int *selected) {
    int now = -1;
    id[0] = 0;
    category[0] = 0;
    now_step[0] = 0;
    *selected = 0;
    if (index < 0 || index >= nquests || journal_step(&quest[index], &now) < 0) {
        return 0;
    }
    const Quest *q = &quest[index];
    snprintf(id, SDK_NAME, "%s", q->id);
    snprintf(category, SDK_NAME, "%s", q->category);
    snprintf(now_step, SDK_NAME, "%s", step[q->first + now].name);
    *selected = selected_of(q);
    return 1;
}

/* s into out (n bytes), cut where a character starts */
static void copy_cut(char *out, size_t n, const char *s) {
    size_t len = strlen(s);
    if (len >= n) {
        len = n - 1;
        while (len > 0 && ((unsigned char)s[len] & UTF8_TAIL) == UTF8_CONT) {
            len--;
        }
    }
    memcpy(out, s, len);
    out[len] = 0;
}

/* a message's text into out (n bytes): 1 when the game has it ("" when not) */
static int message(const char *file, const char *label, char *out, size_t n) {
    static char t[SDK_TEXT]; /* the game's main thread only (msg.text's) */
    if (!sdk_msg_text(file, label, t)) {
        out[0] = 0;
        return 0;
    }
    copy_cut(out, n, t);
    return 1;
}

static int category_index(const char *category) {
    for (int i = 0; i < TABS; i++) {
        if (strcmp(CATEGORIES[i], category) == 0) {
            return i;
        }
    }
    return -1;
}

int sdk_quest_text(const char *id, char *shown, char *tab, char *title, char *objective) {
    const Quest *q = quest_named(id);
    int now = -1;
    const int at = q ? journal_step(q, &now) : -1;
    shown[0] = 0;
    tab[0] = 0;
    title[0] = 0;
    objective[0] = 0;
    if (at < 0) {
        return 0;
    }
    char file[FILE_NAME];
    char label[8];
    snprintf(file, sizeof file, "%s%s", TEXTS, q->id);
    snprintf(shown, SDK_NAME, "%s", step[q->first + at].name);
    (void)message(file, step[q->first + at].name, objective, SDK_TEXT);
    const int t = category_index(q->category);
    if (t >= 0) {
        snprintf(label, sizeof label, "%04d", t);
        (void)message(TAB_TEXTS, label, tab, SDK_LINE);
    }
    return message(file, "Name", title, SDK_LINE);
}

/* s appended to out at used (n bytes in all, used < n; kept NUL-terminated), each line after its first indented: the
   new used */
static size_t append(char *out, size_t n, size_t used, const char *s) {
    for (; *s && used + 1 < n; s++) {
        out[used++] = *s;
        for (const char *p = *s == '\n' ? "  " : ""; *p && used + 1 < n; p++) {
            out[used++] = *p;
        }
    }
    out[used] = 0;
    return used;
}

static const char *selection_mark(int selected) {
    if (selected < 0) {
        return " (selection unknown)";
    }
    return selected ? " selected" : "";
}

/* quest i's block when the journal has it: "<id> <category> <step>[ selected]", "  <tab>: <title>", "  (<shown step>)
   <its text>", its lines indented; its length */
static size_t journal_block(int i, char *out, size_t n) {
    char id[SDK_NAME];
    char category[SDK_NAME];
    char now[SDK_NAME];
    char shown[SDK_NAME];
    char tab[SDK_LINE];
    char title[SDK_LINE];
    char head[(SDK_NAME * 4) + (SDK_LINE * 2) + 32];
    static char objective[SDK_TEXT]; /* the game's main thread only */
    int selected = 0;
    if (n < 2 || !sdk_quest_item(i, id, category, now, &selected)) {
        return 0;
    }
    (void)sdk_quest_text(id, shown, tab, title, objective);
    snprintf(
        head,
        sizeof head,
        "%s %s %s%s\n%s: %s\n(%s) ",
        id,
        category,
        now,
        selection_mark(selected),
        tab,
        title,
        shown
    );
    size_t used = append(out, n, 0, head);
    used = append(out, n, used, objective);
    if (used + 1 < n) {
        out[used++] = '\n';
        out[used] = 0;
    }
    return used;
}

int quests_journal(char *out, size_t n) {
    out[0] = 0;
    if (!nquests) {
        snprintf(out, n, "no quests.txt (data/game/quests.txt: zn.py install writes it into <data>/zonai)");
        return -1;
    }
    int shown = 0;
    size_t used = 0;
    for (int i = 0; i < nquests && used + 1 < n; i++) {
        const size_t b = journal_block(i, out + used, n - used);
        shown += b > 0;
        used += b;
    }
    if (!shown) {
        snprintf(out, n, "the journal has no quest now (or game data does not answer: no save loaded)");
    }
    return shown;
}

/* SelectChallengeHash belongs to the tracked quest even when the journal is closed.
   A stale hash is not proof that the player cleared the marker. */
int sdk_quest_tracked(char *id, char *shown, char *title, char *objective) {
    uint32_t hash = 0;
    id[0] = shown[0] = title[0] = objective[0] = 0;
    if (!nquests || sdk_loading() || !gd_uint_top(selected_name, &hash)) {
        return -1;
    }
    if (!hash) {
        return 0;
    }
    const Quest *match = quest_hashed(hash);
    char tab[SDK_LINE];
    uint32_t verify = 0;
    if (!match || !sdk_quest_text(match->id, shown, tab, title, objective) || !title[0] || !objective[0]
        || sdk_loading() || !gd_uint_top(selected_name, &verify) || hash != verify) {
        shown[0] = title[0] = objective[0] = 0;
        return -1;
    }
    snprintf(id, SDK_NAME, "%s", match->id);
    return 1;
}

/* 1.4.3. The journal toggles a row. Use the game's dedicated ChallengeMgr clear
   instead so a repeated request can never reselect a row. No direct writes.
   A failed pointer read must not be interpreted as an empty selection. */
enum { QM_SELECTED = 0x28, QM_RESTORE = 0x484, QM_ID_HASH = 8 };

static int stable_selection(uint64_t mgr, uint64_t *selected) {
    uint8_t restore = 0;
    return zn_host->read(mgr + QM_RESTORE, &restore, sizeof restore) && !restore
        && zn_host->read(mgr + QM_SELECTED, selected, sizeof *selected);
}

int sdk_quest_clear(const char *expected) {
    const Quest *q = expected && *expected ? quest_named(expected) : NULL;
    if (!q || !q->id_hash || sdk_loading() || !zn_host->sym || !zn_host->read) {
        return 0;
    }
    const uint64_t global = zn_host->sym("g_challenge_mgr");
    const uint64_t clear = zn_host->sym("quest_clear_selected");
    if (!global || !clear || !sdk_player_actor()) {
        return 0;
    }
    char id[SDK_NAME], shown[SDK_NAME], title[SDK_LINE], objective[SDK_TEXT];
    if (sdk_quest_tracked(id, shown, title, objective) != 1 || strcmp(id, q->id)) {
        return 0;
    }
    const uint64_t mgr = game_global(global);
    uint64_t selected = 0, again = 0;
    uint32_t active = 0, hash = 0, step_before = 0;
    int now = -1;
    if (!mgr || !stable_selection(mgr, &selected) || !selected
        || !game_read32(selected + QM_ID_HASH, &active) || active != q->id_hash
        || journal_step(q, &now) < 0 || !gd_enum_top(q->progress, &step_before)
        || step_before != step[q->first + now].hash || !gd_uint_top(selected_name, &hash)
        || hash != active || sdk_loading() || game_global(global) != mgr
        || !stable_selection(mgr, &again) || again != selected
        || !game_read32(again + QM_ID_HASH, &active) || active != hash) {
        return 0;
    }

    typedef void (*ClearSelected)(void *);
    ZN_FN(ClearSelected, clear)((void *)(uintptr_t)mgr);

    uint32_t after = 0, step_after = 0;
    if (sdk_loading() || game_global(global) != mgr || !stable_selection(mgr, &again) || again
        || !gd_enum_top(q->progress, &step_after) || step_after != step_before
        || !gd_uint_top(selected_name, &after)) {
        return -1;
    }
    if (!after) {
        return 1;
    }
    return after == hash ? 2 : -1;
}

/* ---- track: the game's own select node, between two looks at the manager ---- */

/* a quest the marker can go to: the journal has it with a title and an objective to show, and no other shares its
   hash; its step's hash into *progress */
static int trackable(const Quest *q, uint32_t *progress) {
    char shown[SDK_NAME];
    char tab[SDK_LINE];
    char title[SDK_LINE];
    char objective[SDK_TEXT];
    int now = -1;
    if (!q || !q->id_hash || quest_hashed(q->id_hash) != q || !sdk_quest_text(q->id, shown, tab, title, objective)
        || !title[0] || !objective[0] || journal_step(q, &now) < 0) {
        return 0;
    }
    *progress = step[q->first + now].hash;
    return 1;
}

/* 1 while the marker is where the caller saw it (a quest's ID, "none": nowhere), its hash into *hash (0: none) */
static int marker_is(const char *expected, uint32_t *hash) {
    char id[SDK_NAME];
    char shown[SDK_NAME];
    char title[SDK_LINE];
    char objective[SDK_TEXT];
    const int tracked = sdk_quest_tracked(id, shown, title, objective);
    if (tracked < 0 || strcmp(tracked ? id : "none", expected) != 0) {
        return 0;
    }
    *hash = tracked ? sdk_murmur3(id) : 0;
    return 1;
}

/* 1 while the manager has the quest of this hash selected (0: none), no load going on, no event to restore another; a
   read that fails is not "none" */
static int manager_selects(uint64_t global, uint64_t mgr, uint32_t hash) {
    uint64_t selected = 0;
    uint32_t active = 0;
    if (sdk_loading() || game_global(global) != mgr || !stable_selection(mgr, &selected)) {
        return 0;
    }
    if (!selected || !hash) {
        return !selected && !hash;
    }
    return game_read32(selected + QM_ID_HASH, &active) && active == hash;
}

/* the marker's hash as game data has it, while q's progress is this: 1, or 0 */
static int marker_hash(const Quest *q, uint32_t progress, uint32_t *hash) {
    uint32_t now = 0;
    return gd_enum_top(q->progress, &now) && now == progress && gd_uint_top(selected_name, hash);
}

/* what the select node left: 1 q selected and its hash committed, 2 selected and the hash still the one before, -1
   anything else. The node says nothing of a quest the game does not have: only the manager's selection does */
static int track_result(uint64_t global, uint64_t mgr, const Quest *q, uint32_t progress, uint32_t before) {
    uint32_t marker = 0;
    if (!manager_selects(global, mgr, q->id_hash) || !marker_hash(q, progress, &marker)) {
        return -1;
    }
    if (marker == q->id_hash) {
        return 1;
    }
    return marker == before ? 2 : -1;
}

int sdk_quest_track(const char *id, const char *expected) {
    const Quest *q = quest_named(id);
    uint32_t progress = 0;
    uint32_t before = 0;
    uint32_t marker = 0;
    if (!expected || !zn_host->sym || !zn_host->read || !trackable(q, &progress) || !marker_is(expected, &before)) {
        return 0;
    }
    const uint64_t global = zn_host->sym("g_challenge_mgr");
    const uint64_t mgr = game_global(global);
    const uint64_t player = sdk_player_actor();
    if (!mgr || !player || !manager_selects(global, mgr, before) || !marker_hash(q, progress, &marker)
        || marker != before) {
        return 0;
    }
    if (before == q->id_hash) {
        return 1; /* there already */
    }
    const int ran = node_select_quest(q->id, player);
    return ran > 0 ? track_result(global, mgr, q, progress, before) : ran;
}

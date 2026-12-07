// tssm_cheattest: the Cheats tab's tables and state (iCheats.h) and its
// settings, without the game.
//
//   tssm_cheattest <scratch folder> [path of src/SB/Game/zGameExtras.cpp]
//
// What it checks:
//   - the button codes' table: ids, eight presses each, one bit each, which
//     ones toggle, and that only "all health upgrades" is within the bits a
//     save keeps;
//   - with the game's source given: every row against zGameExtras.cpp's
//     cheatList and key arrays, read from the source text (the running game
//     checks the same against its own table, iCheatsGame.cpp);
//   - the Extras screen's costumes and functions: four and seven, by type and
//     id and by word;
//   - the port's cheats through the real config.ini layer: off in a new file,
//     in force only after iCheatsApply, all off again by iCheatsAllPortOff,
//     and saved;
//   - the tab's requests: first in, first out, sixteen at most;
//   - the co-op state: its 36 bytes on the wire (version 4), a wrong version or
//     a short buffer refused, a joiner following the host's whatever its own
//     settings say, its requests dropped, and its own back after the release;
//   - the 0.9.9 cheats: their kinds, choices and numbers through config.ini,
//     the record's switches and values words (packed, unpacked, checked), a
//     joiner following them but keeping its own character switch, and the two
//     button choices with and without D-pad movement off.
//
// The pad table is a stand-in here (below); the config layer is the game's own,
// over a config.ini in the scratch folder.

#include "iCheats.h"
#include "iConfig.h"
#include "iConfigTable.h"
#include "iPadBind.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

// --- stand-ins ---------------------------------------------------------------------

// One binding row: iConfig.cpp writes and reads the binding sections from the
// pad table, which brings the pad backend with it.
const iPadBindButton kPadBindButtons[] = { { "a", 0, "a", "space", NULL, 0 } };
const S32 kPadBindButtonCount = 1;

const iPadBindButton* iPadBindFind(const char* name)
{
    return strcmp(name, "a") == 0 ? &kPadBindButtons[0] : NULL;
}

const char* iPadBindDescribe(const iPadBindButton*)
{
    return NULL;
}

const char* iPadBindPadDefault(const iPadBindButton* button)
{
    return button->pad;
}

// --- checks ------------------------------------------------------------------------

static int sFailures;
static int sChecks;

#define CHECK(cond)                                                                                \
    do                                                                                             \
    {                                                                                              \
        sChecks++;                                                                                 \
        if (!(cond))                                                                               \
        {                                                                                          \
            sFailures++;                                                                           \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                 \
        }                                                                                          \
    } while (0)

static bool ReadFile(const char* path, char* out, size_t outSize)
{
    FILE* f = fopen(path, "rb");
    if (f == NULL)
    {
        return false;
    }
    size_t n = fread(out, 1, outSize - 1, f);
    out[n] = '\0';
    fclose(f);
    return true;
}

static void TestCodes()
{
    CHECK(iCheatCodeCount() == 9);
    CHECK(iCheatCodeAt(-1) == NULL);
    CHECK(iCheatCodeAt(iCheatCodeCount()) == NULL);

    U32 all = 0;
    S32 toggles = 0;
    S32 saved = 0;
    for (S32 i = 0; i < iCheatCodeCount(); i++)
    {
        const iCheatCode* c = iCheatCodeAt(i);
        CHECK(c != NULL && c->id != NULL && c->name != NULL && c->what != NULL &&
              c->lasts != NULL);
        CHECK(iCheatCodeFind(c->id) == i);
        CHECK(strlen(c->code) == 8 && strspn(c->code, "XY") == 8);
        // One bit, and nobody else's.
        CHECK(c->flag != 0 && (c->flag & (c->flag - 1)) == 0);
        CHECK((all & c->flag) == 0);
        all |= c->flag;
        toggles += c->toggles ? 1 : 0;
        saved += (c->flag & ICHEATS_SAVED_FLAGS) != 0 ? 1 : 0;
        for (S32 j = 0; j < i; j++)
        {
            CHECK(strcmp(iCheatCodeAt(j)->code, c->code) != 0);
        }
    }
    CHECK(all == 0x1EC60100u);
    CHECK(toggles == 5);
    CHECK(saved == 1);
    CHECK(iCheatCodeFind("max_health") >= 0 &&
          iCheatCodeAt(iCheatCodeFind("max_health"))->flag == 0x100);
    CHECK(iCheatCodeFind("nothing") == -1);
}

// "U32 <name>[16] = { 0, ..., Y, X, ... };" in the source: the last eight
// entries as a code, or FALSE.
static bool SourceCode(const char* source, const char* name, char* out)
{
    char decl[96];
    snprintf(decl, sizeof(decl), "U32 %s[16] = {", name);
    const char* at = strstr(source, decl);
    if (at == NULL)
    {
        return false;
    }
    at += strlen(decl);
    char entries[16];
    S32 n = 0;
    for (; *at != '\0' && *at != '}' && n < 16; at++)
    {
        if (*at == '0' || *at == 'X' || *at == 'Y')
        {
            entries[n++] = *at;
        }
    }
    if (n != 16)
    {
        return false;
    }
    memcpy(out, entries + 8, 8);
    out[8] = '\0';
    return true;
}

static void TestSource(const char* path)
{
    static char source[131072];
    CHECK(ReadFile(path, source, sizeof(source)));

    // The source spells the GameCube's buttons as this table does.
    CHECK(strstr(source, "#define Y XPAD_BUTTON_SQUARE") != NULL);
    CHECK(strstr(source, "#define X XPAD_BUTTON_O") != NULL);

    const char* list = strstr(source, "static GECheat cheatList[");
    CHECK(list != NULL);
    if (list == NULL)
    {
        return;
    }

    S32 row = 0;
    const char* at = strchr(list, '{');
    while (at != NULL)
    {
        at = strchr(at + 1, '{');
        if (at == NULL)
        {
            break;
        }
        char name[64], callback[64];
        unsigned flag;
        int mode;
        if (sscanf(at, "{ %63[A-Za-z0-9_], %63[A-Za-z0-9_], %x, %d }", name, callback, &flag,
                   &mode) != 4)
        {
            break; // the empty row that ends the list
        }

        const iCheatCode* c = iCheatCodeAt(row);
        CHECK(c != NULL);
        if (c != NULL)
        {
            char code[9];
            CHECK(SourceCode(source, name, code));
            CHECK(strcmp(code, c->code) == 0);
            CHECK(flag == c->flag);
            CHECK(((mode & 1) != 0) == c->toggles);
        }
        row++;
    }
    CHECK(row == iCheatCodeCount());

    // What a save keeps of the cheat word.
    CHECK(strstr(source, "xser->Write(g_flg_chEnabled & 0xFFFF);") != NULL);
}

static void TestExtras()
{
    CHECK(iCheatExtraCount() == 11);
    S32 costumes = 0;
    S32 functions = 0;
    for (S32 i = 0; i < iCheatExtraCount(); i++)
    {
        const iCheatExtra* e = iCheatExtraAt(i);
        CHECK(e != NULL && e->name != NULL && e->what != NULL);
        CHECK(iCheatExtraFind(e->type, e->id) == e);
        CHECK(iCheatExtraFindWord(e->word) == e);
        costumes += e->type == 4 ? 1 : 0;
        functions += e->type == 5 ? 1 : 0;
        // A costume is put on when a level loads.
        CHECK(e->type != 4 || e->nextLevel);
    }
    CHECK(costumes == 4 && functions == 7);
    for (S32 id = 1; id <= 4; id++)
    {
        CHECK(iCheatExtraFind(4, id) != NULL);
    }
    for (S32 id = 1; id <= 7; id++)
    {
        CHECK(iCheatExtraFind(5, id) != NULL);
    }
    CHECK(iCheatExtraFind(4, 5) == NULL && iCheatExtraFind(1, 1) == NULL);
    CHECK(iCheatExtraFindWord("nothing") == NULL);
}

static void TestConfig(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/config.ini", scratch);
    remove(path);

    static char env[1100];
    snprintf(env, sizeof(env), "TSSM_CONFIG=%s", path);
    putenv(env);
    iConfigLoad();

    // A new file has the section, every key off.
    static char text[131072];
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "[cheats]") != NULL);
    for (S32 i = 0; i < iCHEAT_PORT_COUNT; i++)
    {
        const iCheatPortInfo* info = iCheatPortAt((iCheatPort)i);
        CHECK(info != NULL && strncmp(info->key, "cheats.", 7) == 0);
        CHECK(strcmp(info->key + 7, info->word) == 0);
        CHECK(iCheatPortFind(info->word) == i);
        const iConfigSetting* row = iConfigTableFind(info->key);
        const char* off = info->kind == iCHEAT_KIND_NUMBER ? "0" : "off";
        CHECK(row != NULL && strcmp(row->value, off) == 0);
        CHECK(row != NULL && row->kind == (info->kind == iCHEAT_KIND_SWITCH ? ICONFIG_BOOL :
                                           info->kind == iCHEAT_KIND_CHOICE ? ICONFIG_ENUM :
                                                                               ICONFIG_INT));
        // A choice's words are the table's, off first; a number's top is the table's.
        CHECK(info->kind != iCHEAT_KIND_CHOICE ||
              (row != NULL && row->choices != NULL && strcmp(row->choices, info->choices) == 0 &&
               strncmp(info->choices, "off|", 4) == 0));
        CHECK(info->kind != iCHEAT_KIND_NUMBER || (row != NULL && row->max == (F32)info->max));
        if (info->kind == iCHEAT_KIND_CHOICE)
        {
            S32 words = 1, labels = 1;
            for (const char* c = info->choices; *c != '\0'; c++)
            {
                words += *c == '|' ? 1 : 0;
            }
            for (const char* c = info->choiceLabels; *c != '\0'; c++)
            {
                labels += *c == '|' ? 1 : 0;
            }
            CHECK(words == labels && words == info->max + 1);
        }
        // Buttons are named as {row} for the glyphs, never by a fixed name in the text.
        CHECK(strstr(info->name, "LB") == NULL && strstr(info->name, "LT") == NULL &&
              (info->what == NULL || (strstr(info->what, " LB") == NULL && strstr(info->what, " RT") == NULL &&
                                      strstr(info->what, " LT") == NULL)));
        // 0.9.9's have a heading and a short label for the small screens.
        CHECK(i < ICHEATS_PORT_WORD_CHEATS ||
              (info->group > iCHEAT_GROUP_FIRST && info->group < iCHEAT_GROUP_COUNT &&
               info->shortName != NULL && strlen(info->shortName) <= 18 && info->what != NULL));
        char line[96];
        snprintf(line, sizeof(line), "%s = %s", info->word, off);
        CHECK(strstr(text, line) != NULL);
        CHECK(!iCheatsInForce((iCheatPort)i));
    }
    CHECK(iCheatPortAt(iCHEAT_PORT_COUNT) == NULL);
    CHECK(iCheatPortFind("nothing") == -1);

    iCheatsApply();
    CHECK(!iCheatsInForce(iCHEAT_NO_DAMAGE) && !iCheatsInForce(iCHEAT_FLY) &&
          !iCheatsInForce(iCHEAT_UNLOCK_EXTRAS));

    // A changed key is in force once applied, and only that key.
    iConfigSet("cheats.no_damage", "on");
    CHECK(!iCheatsInForce(iCHEAT_NO_DAMAGE));
    iCheatsApply();
    CHECK(iCheatsInForce(iCHEAT_NO_DAMAGE));
    CHECK(!iCheatsInForce(iCHEAT_FLY) && !iCheatsInForce(iCHEAT_UNLOCK_EXTRAS));
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "no_damage = on") != NULL);
    CHECK(strstr(text, "fly = off") != NULL);

    iConfigSet("cheats.fly", "on");
    iConfigSet("cheats.unlock_extras", "on");
    iCheatsApply();
    CHECK(iCheatsInForce(iCHEAT_FLY) && iCheatsInForce(iCHEAT_UNLOCK_EXTRAS));

    // The tab's button.
    iCheatsAllPortOff();
    for (S32 i = 0; i < iCHEAT_PORT_COUNT; i++)
    {
        CHECK(!iCheatsInForce((iCheatPort)i));
        CHECK(iCheatPortAt((iCheatPort)i)->kind == iCHEAT_KIND_NUMBER ?
                  iConfigGetInt(iCheatPortAt((iCheatPort)i)->key, 5) == 0 :
                  iConfigGetBool(iCheatPortAt((iCheatPort)i)->key, TRUE) == FALSE);
    }
    CHECK(iConfigSave());
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(strstr(text, "no_damage = off") != NULL && strstr(text, "no_damage = on") == NULL);
    CHECK(strstr(text, "fly = off") != NULL && strstr(text, "fly = on") == NULL);
    CHECK(strstr(text, "unlock_extras = off") != NULL &&
          strstr(text, "unlock_extras = on") == NULL);
    CHECK(!iCheatsInForce((iCheatPort)-1) && !iCheatsInForce(iCHEAT_PORT_COUNT));
}

static void TestRequests()
{
    iCheatRequest r;
    CHECK(!iCheatsNextRequest(&r));
    CHECK(iCheatsRequest(iCHEAT_REQUEST_CODE, 3));
    CHECK(iCheatsRequest(iCHEAT_REQUEST_EXTRA, 7));
    CHECK(iCheatsRequest(iCHEAT_REQUEST_REFILL, 0));
    CHECK(iCheatsNextRequest(&r) && r.kind == iCHEAT_REQUEST_CODE && r.value == 3);
    CHECK(iCheatsNextRequest(&r) && r.kind == iCHEAT_REQUEST_EXTRA && r.value == 7);
    CHECK(iCheatsNextRequest(&r) && r.kind == iCHEAT_REQUEST_REFILL);
    CHECK(!iCheatsNextRequest(&r));

    // The Points button's Give points: queued, also while following a host (each player's own
    // points); the other requests are refused then.
    iCheatsShared host;
    memset(&host, 0, sizeof(host));
    host.version = ICHEATS_SHARED_VERSION;
    host.pointsMultiplier = 1;
    iCheatsSharedSet(&host);
    CHECK(!iCheatsRequest(iCHEAT_REQUEST_CODE, 1) && !iCheatsRequest(iCHEAT_REQUEST_REFILL, 0));
    CHECK(iCheatsRequest(iCHEAT_REQUEST_POINTS, ICHEATS_GIVE_POINTS));
    CHECK(iCheatsNextRequest(&r) && r.kind == iCHEAT_REQUEST_POINTS && r.value == 1000);
    CHECK(!iCheatsNextRequest(&r));
    iCheatsSharedRelease();

    S32 taken = 0;
    for (S32 i = 0; i < 40; i++)
    {
        taken += iCheatsRequest(iCHEAT_REQUEST_CODE, i) ? 1 : 0;
    }
    CHECK(taken == 16);
    S32 n = 0;
    while (iCheatsNextRequest(&r))
    {
        CHECK(r.value == n);
        n++;
    }
    CHECK(n == 16);
}

static void TestShared()
{
    iCheatsShared a;
    memset(&a, 0, sizeof(a));
    a.version = ICHEATS_SHARED_VERSION;
    a.port = 0x00000005;
    a.gameFlags = 0x12345678;
    a.extrasOn[0] = 0x80000001;
    a.extrasOn[1] = 0x00000100;
    a.pointsMultiplier = 2;
    a.challenges = ICHEATS_SHARED_CH_BOTH_TOKENS | 4u;
    // Infinite health, move while talking, teleport box mode and SpongeBall swap.
    a.switches = 0x000E0001;
    a.values = (2u << ICHEATS_SHARED_VAL_NO_HANS_SHIFT) | (1u << ICHEATS_SHARED_VAL_SPIN_SHIFT) |
               (20u << ICHEATS_SHARED_VAL_NITRO_SHIFT);

    U8 wire[ICHEATS_SHARED_BYTES + 4];
    memset(wire, 0xEE, sizeof(wire));
    iCheatsSharedPack(&a, wire);
    const U8 expect[ICHEATS_SHARED_BYTES] = { 4,    0,    0,    0,    5, 0, 0, 0, 0x78, 0x56,
                                              0x34, 0x12, 0x01, 0x00, 0x00, 0x80, 0, 1, 0, 0,
                                              2,    0,    0,    0,    0x44, 0, 0, 0,
                                              0x01, 0,    0x0E, 0,    0x12, 20, 0, 0 };
    CHECK(memcmp(wire, expect, ICHEATS_SHARED_BYTES) == 0);
    CHECK(wire[ICHEATS_SHARED_BYTES] == 0xEE);

    iCheatsShared b;
    memset(&b, 0x55, sizeof(b));
    CHECK(iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &b));
    CHECK(b.version == a.version && b.port == a.port && b.gameFlags == a.gameFlags &&
          b.extrasOn[0] == a.extrasOn[0] && b.extrasOn[1] == a.extrasOn[1] &&
          b.pointsMultiplier == a.pointsMultiplier && b.challenges == a.challenges &&
          b.switches == a.switches && b.values == a.values);

    iCheatsShared c;
    memset(&c, 0x55, sizeof(c));
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES - 1, &c));
    // Another version: version 1 had no challenges word, version 2 not the 0.9.9 words.
    wire[0] = 1;
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[0] = 2;
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[0] = 3;
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[0] = 4;
    // A version 2 record's length is too short now.
    CHECK(!iCheatsSharedUnpack(wire, 28, &c));
    // Switches and values no host may send: a bit past the twenty switches,
    // a choice of 3, player speed 2 (it has off and double only),
    // a nitro limit of 100, a bit between the fields.
    wire[30] = 0x10;
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[30] = 0x0E;
    CHECK(iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[32] = 0x13;
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[32] = 0x1A;
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[32] = 0x16;
    CHECK(iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c) &&
          ((c.values >> ICHEATS_SHARED_VAL_SPEED_SHIFT) & 3u) == 1u);
    wire[32] = 0x52;
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[32] = 0x12;
    wire[33] = 100;
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[33] = 99;
    CHECK(iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c) &&
          ((c.values >> ICHEATS_SHARED_VAL_NITRO_SHIFT) & 0x7Fu) == 99u);
    wire[33] = 20;
    // A challenges word no host may send: six rings, or a bit past the switches.
    wire[24] = 0x05;
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[24] = 0x80;
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[24] = 0x7C;
    CHECK(iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c) && c.challenges == 0x7Cu);
    wire[24] = 0x44;
    memset(&c, 0x55, sizeof(c));
    // A port no host may send: a springboard percent of 3, or a bit outside the shared ones
    // (bit 31; bit 30 is the air bash's).
    wire[7] = 3;
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[7] = 0x80;
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    CHECK(c.port == 0x55555555u);
    // The air bash's bit is one a host may send.
    wire[7] = 0x40;
    CHECK(iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c) &&
          (c.port & ICHEATS_SHARED_GP_AIR_BASH) != 0u);
    // So are the SpongeBowl's two (bits 13 and 14, byte 5), and no bit beside them.
    const U8 byte5 = wire[5];
    wire[5] = (U8)(byte5 | 0x60);
    CHECK(iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c) &&
          (c.port & (ICHEATS_SHARED_GP_BOWL_INSTANT | ICHEATS_SHARED_GP_BOWL_MULTIPLE)) ==
              (ICHEATS_SHARED_GP_BOWL_INSTANT | ICHEATS_SHARED_GP_BOWL_MULTIPLE));
    wire[5] = (U8)(byte5 | 0x80);
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[5] = (U8)(byte5 | 0x10);
    CHECK(!iCheatsSharedUnpack(wire, ICHEATS_SHARED_BYTES, &c));
    wire[5] = byte5;

    // A joiner: its own settings say fly, the host says no damage and extras.
    iConfigSet("cheats.fly", "on");
    iCheatsApply();
    CHECK(iCheatsInForce(iCHEAT_FLY) && !iCheatsFollowing() && iCheatsSharedFollowed() == NULL);
    CHECK(iCheatsRequest(iCHEAT_REQUEST_CODE, 1));

    iCheatsSharedSet(&b);
    CHECK(iCheatsFollowing());
    CHECK(iCheatsInForce(iCHEAT_NO_DAMAGE) && !iCheatsInForce(iCHEAT_FLY) &&
          iCheatsInForce(iCHEAT_UNLOCK_EXTRAS));
    iCheatRequest r;
    CHECK(!iCheatsNextRequest(&r));                    // dropped with the switch-over
    CHECK(!iCheatsRequest(iCHEAT_REQUEST_CODE, 1));    // and none taken while following
    CHECK(!iCheatsRequest(iCHEAT_REQUEST_REFILL, 0));
    const iCheatsShared* followed = iCheatsSharedFollowed();
    CHECK(followed != NULL && followed->gameFlags == 0x12345678 &&
          followed->pointsMultiplier == 2);

    // The joiner's own settings can change meanwhile; they wait.
    iConfigSet("cheats.fly", "off");
    iConfigSet("cheats.unlock_extras", "off");
    iCheatsApply();
    CHECK(iCheatsInForce(iCHEAT_NO_DAMAGE) && iCheatsInForce(iCHEAT_UNLOCK_EXTRAS));

    // The host changes its mind.
    b.port = 0;
    iCheatsSharedSet(&b);
    CHECK(!iCheatsInForce(iCHEAT_NO_DAMAGE) && !iCheatsInForce(iCHEAT_UNLOCK_EXTRAS));

    iConfigSet("cheats.no_damage", "on");
    iCheatsApply();
    CHECK(!iCheatsInForce(iCHEAT_NO_DAMAGE));
    iCheatsSharedRelease();
    CHECK(!iCheatsFollowing() && iCheatsSharedFollowed() == NULL);
    CHECK(iCheatsInForce(iCHEAT_NO_DAMAGE) && !iCheatsInForce(iCHEAT_FLY));
    CHECK(iCheatsRequest(iCHEAT_REQUEST_REFILL, 0) && iCheatsNextRequest(&r));
    iCheatsAllPortOff();
}

// The 0.9.9 cheats (iCheats.h): choices and numbers read from config.ini, the record's
// version 4 words both ways, a joiner following them (its own character switch kept), and
// the button choices.
static void TestNewCheats()
{
    iCheatsAllPortOff();
    CHECK(!iCheatsInForce(iCHEAT_SPONGEBALL_SWAP));
    // Every 0.9.9 cheat has its own place: a host with all of them on gives a record with
    // all twenty switches and the top values, and nothing else.
    for (S32 i = ICHEATS_FIRST_SWITCH; i < iCHEAT_PORT_COUNT; i++)
    {
        const iCheatPortInfo* info = iCheatPortAt((iCheatPort)i);
        char word[32];
        if (info->kind == iCHEAT_KIND_SWITCH)
        {
            iConfigSet(info->key, "on");
        }
        else if (info->kind == iCHEAT_KIND_CHOICE)
        {
            const char* last = strrchr(info->choices, '|');
            snprintf(word, sizeof(word), "%s", last + 1);
            iConfigSet(info->key, word);
        }
        else
        {
            snprintf(word, sizeof(word), "%d", (int)info->max);
            iConfigSet(info->key, word);
        }
    }
    iCheatsApply();
    iCheatsShared rec;
    memset(&rec, 0, sizeof(rec));
    iCheatsSharedPutCheats(&rec);
    CHECK(rec.port == 0 && rec.switches == ICHEATS_SHARED_SW_BITS &&
          rec.values == ((2u << 0) | (1u << 2) | (2u << 4) | (99u << 8)));
    CHECK(ICHEATS_SWITCH_COUNT == 20 && ICHEATS_SHARED_SW_BITS == 0xFFFFFu);
    CHECK(iCheatsSharedValuesValid(rec.switches, rec.values));
    CHECK(iCheatsValue(iCHEAT_NO_HANS) == 2 && iCheatsValue(iCHEAT_PLAYER_SPEED) == 1 &&
          iCheatsValue(iCHEAT_SPIN_STALL) == 2 && iCheatsValue(iCHEAT_NITRO_LIMIT) == 99 &&
          iCheatsInForce(iCHEAT_CHARACTER_SWITCH) && !iCheatsIsShared(iCHEAT_CHARACTER_SWITCH) &&
          iCheatsIsShared(iCHEAT_TELEPORT_BOX) && iCheatsIsShared(iCHEAT_NITRO_LIMIT));
    // Player speed is off or double (the owner's answer 6): "hold" is an unknown word, so off,
    // and a record with speed 2 or a twenty-first switch is refused.
    iConfigSet("cheats.player_speed", "hold");
    iCheatsApply();
    CHECK(iCheatsValue(iCHEAT_PLAYER_SPEED) == 0);
    CHECK(!iCheatsSharedValuesValid(0, 2u << ICHEATS_SHARED_VAL_SPEED_SHIFT) &&
          iCheatsSharedValuesValid(0, 1u << ICHEATS_SHARED_VAL_SPEED_SHIFT) &&
          !iCheatsSharedValuesValid(1u << 20, 0) && iCheatsSharedValuesValid(1u << 19, 0));
    {
        const iConfigSetting* speed = iConfigTableFind("cheats.player_speed");
        CHECK(speed != NULL && strcmp(speed->choices, "off|double") == 0);
        const iConfigSetting* ball = iConfigTableFind("cheats.spongeball_swap");
        CHECK(ball != NULL && strcmp(ball->value, "off") == 0 &&
              iCheatPortFind("spongeball_swap") == iCHEAT_SPONGEBALL_SWAP);
    }

    // Words and numbers: a choice by its word, an unknown word or a bad number is off or held.
    iConfigSet("cheats.no_hans", "world_edge");
    iConfigSet("cheats.player_speed", "sideways");
    iConfigSet("cheats.spin_stall", "infinite");
    iConfigSet("cheats.nitro_limit", "250");
    iCheatsApply();
    CHECK(iCheatsValue(iCHEAT_NO_HANS) == 1 && iCheatsValue(iCHEAT_PLAYER_SPEED) == 0 &&
          !iCheatsInForce(iCHEAT_PLAYER_SPEED) && iCheatsValue(iCHEAT_SPIN_STALL) == 1 &&
          iCheatsValue(iCHEAT_NITRO_LIMIT) == 99);
    iConfigSet("cheats.nitro_limit", "-4");
    iCheatsApply();
    CHECK(iCheatsValue(iCHEAT_NITRO_LIMIT) == 0);

    // Over the wire: a host with infinite health, teleport box mode, Hans off everywhere,
    // floaty spins and 15 nitros; the joiner's own say otherwise.
    iCheatsShared host;
    memset(&host, 0, sizeof(host));
    host.version = ICHEATS_SHARED_VERSION;
    host.pointsMultiplier = 1;
    host.switches = (1u << (iCHEAT_INFINITE_HEALTH - ICHEATS_FIRST_SWITCH)) |
                    (1u << (iCHEAT_TELEPORT_BOX - ICHEATS_FIRST_SWITCH));
    host.values = (2u << ICHEATS_SHARED_VAL_NO_HANS_SHIFT) | (2u << ICHEATS_SHARED_VAL_SPIN_SHIFT) |
                  (15u << ICHEATS_SHARED_VAL_NITRO_SHIFT);
    U8 wire[ICHEATS_SHARED_BYTES];
    iCheatsSharedPack(&host, wire);
    iCheatsShared got;
    CHECK(iCheatsSharedUnpack(wire, sizeof(wire), &got) && got.switches == host.switches &&
          got.values == host.values);
    iCheatsSharedSet(&got);
    CHECK(iCheatsInForce(iCHEAT_INFINITE_HEALTH) && iCheatsInForce(iCHEAT_TELEPORT_BOX) &&
          !iCheatsInForce(iCHEAT_SPONGEBALL_SWAP) && iCheatsOwnValue(iCHEAT_SPONGEBALL_SWAP) == 1 &&
          !iCheatsInForce(iCHEAT_MOON_JUMP) && !iCheatsInForce(iCHEAT_SLIPPERY) &&
          iCheatsValue(iCHEAT_NO_HANS) == 2 && iCheatsValue(iCHEAT_PLAYER_SPEED) == 0 &&
          iCheatsValue(iCHEAT_SPIN_STALL) == 2 && iCheatsValue(iCHEAT_NITRO_LIMIT) == 15);
    // Its own character switch stays its own; its own values wait.
    CHECK(iCheatsInForce(iCHEAT_CHARACTER_SWITCH) && iCheatsOwnValue(iCHEAT_MOON_JUMP) == 1 &&
          iCheatsOwnValue(iCHEAT_NO_HANS) == 1);
    // What it would send on (the record as followed) is the host's.
    iCheatsShared again;
    memset(&again, 0, sizeof(again));
    iCheatsSharedPutCheats(&again);
    CHECK(again.switches == host.switches && again.values == host.values);
    // The session ends: its own are back.
    iCheatsSharedRelease();
    CHECK(iCheatsInForce(iCHEAT_MOON_JUMP) && iCheatsValue(iCHEAT_NO_HANS) == 1 &&
          iCheatsValue(iCHEAT_NITRO_LIMIT) == 0 && iCheatsInForce(iCHEAT_SLIPPERY));

    // The buttons: the D-pad's only while D-pad movement is off.
    iConfigSet("input.dpad_move_off", "off");
    iConfigSet("cheats.quick_death_button", "dpad_down");
    iConfigSet("cheats.character_switch_button", "dpad_up");
    iConfigSet("cheats.spongeball_swap_button", "dpad_right");
    CHECK(!iCheatsDpadFree() && !iCheatsQuickDeathOnDpad() && !iCheatsCharSwitchOnDpad() &&
          !iCheatsSpongeBallOnDpad());
    iConfigSet("input.dpad_move_off", "on");
    CHECK(iCheatsDpadFree() && iCheatsQuickDeathOnDpad() && iCheatsCharSwitchOnDpad() &&
          iCheatsSpongeBallOnDpad());
    iConfigSet("cheats.quick_death_button", "lrz");
    iConfigSet("cheats.character_switch_button", "lb");
    iConfigSet("cheats.spongeball_swap_button", "rs");
    CHECK(!iCheatsQuickDeathOnDpad() && !iCheatsCharSwitchOnDpad() && !iCheatsSpongeBallOnDpad());
    iConfigSet("input.dpad_move_off", "off");
    const iConfigSetting* row = iConfigTableFind("cheats.quick_death_button");
    CHECK(row != NULL && row->kind == ICONFIG_ENUM && strcmp(row->value, "lrz") == 0 &&
          strcmp(row->choices, "lrz|dpad_down") == 0);
    row = iConfigTableFind("cheats.character_switch_button");
    CHECK(row != NULL && row->kind == ICONFIG_ENUM && strcmp(row->value, "lb") == 0 &&
          strcmp(row->choices, "lb|dpad_up") == 0);

    // All off: nothing in the record.
    iCheatsAllPortOff();
    memset(&rec, 0, sizeof(rec));
    iCheatsSharedPutCheats(&rec);
    CHECK(rec.port == 0 && rec.switches == 0 && rec.values == 0);
    for (S32 i = 0; i < iCHEAT_PORT_COUNT; i++)
    {
        CHECK(iCheatsValue((iCheatPort)i) == 0);
    }
    CHECK(iCheatGroupName(iCHEAT_GROUP_HEALTH)[0] != '\0' && iCheatGroupName(99)[0] == '\0');
}

// The button names: {row} by the namer, else this platform's own; anything else as written.
static const char* PlayStationNames(const char* row)
{
    return strcmp(row, "x") == 0 ? "Square" : strcmp(row, "lt") == 0 ? "L2" : NULL;
}

static void TestButtonText()
{
    char out[128];
    iCheatsButtonText("Hold {lt} and {a}; {x}!", out, sizeof(out), NULL);
    CHECK(strcmp(out, "Hold LT and A; X!") == 0);
    iCheatsButtonText("Hold {lt} and {a}; {x}!", out, sizeof(out), PlayStationNames);
    CHECK(strcmp(out, "Hold L2 and A; Square!") == 0);
    iCheatsButtonText("{white}+{black}, {back}, {rt}, {b}, {y}", out, sizeof(out), NULL);
    CHECK(strcmp(out, "LB+RB, Back, RT, B, Y") == 0);
    // Not a button: kept as written, braces and all; a cut-off buffer ends cleanly.
    iCheatsButtonText("{nothing} {x", out, sizeof(out), NULL);
    CHECK(strcmp(out, "{nothing} {x") == 0);
    iCheatsButtonText("Hold {lt} now", out, 7, NULL);
    CHECK(strcmp(out, "Hold L") == 0);
    // Every cheat's text names only known buttons.
    for (S32 i = 0; i < iCHEAT_PORT_COUNT; i++)
    {
        const iCheatPortInfo* info = iCheatPortAt((iCheatPort)i);
        const char* texts[3] = { info->name, info->what, info->caution };
        for (S32 t = 0; t < 3; t++)
        {
            char big[1024];
            iCheatsButtonText(texts[t], big, sizeof(big), NULL);
            CHECK(strchr(big, '{') == NULL && strchr(big, '}') == NULL);
        }
    }
    iCheatsButtonText(iCheatPortAt(iCHEAT_POINTS_BUTTON)->name, out, sizeof(out), NULL);
    CHECK(strcmp(out, "Points button (hold Y)") == 0);
}

// Every port cheat at its top value and every button on the D-pad, then whether all of it
// reads back: the tab's switches show what config.ini holds, so a key the config layer has
// no room for springs back off.
static void SetEveryCheat()
{
    for (S32 i = 0; i < iCHEAT_PORT_COUNT; i++)
    {
        const iCheatPortInfo* info = iCheatPortAt((iCheatPort)i);
        char word[32];
        if (info->kind == iCHEAT_KIND_CHOICE)
        {
            snprintf(word, sizeof(word), "%s", strrchr(info->choices, '|') + 1);
        }
        else if (info->kind == iCHEAT_KIND_NUMBER)
        {
            snprintf(word, sizeof(word), "%d", (int)info->max);
        }
        else
        {
            snprintf(word, sizeof(word), "on");
        }
        iConfigSet(info->key, word);
    }
    iConfigSet("cheats.enemy_health", "on");
    iConfigSet("input.dpad_move_off", "on");
    iConfigSet("cheats.quick_death_button", "dpad_down");
    iConfigSet("cheats.character_switch_button", "dpad_up");
    iConfigSet("cheats.spongeball_swap_button", "dpad_right");
    iCheatsApply();
}

static S32 EveryCheatHeld()
{
    S32 off = 0;
    for (S32 i = 0; i < iCHEAT_PORT_COUNT; i++)
    {
        const iCheatPortInfo* info = iCheatPortAt((iCheatPort)i);
        const S32 want = info->kind == iCHEAT_KIND_SWITCH ? 1 : info->max;
        if (iCheatsOwnValue((iCheatPort)i) != want)
        {
            printf("  %s reads %d, not %d\n", info->key, (int)iCheatsOwnValue((iCheatPort)i),
                   (int)want);
            off++;
        }
    }
    if (iConfigGetBool("cheats.enemy_health", FALSE) == FALSE)
    {
        printf("  cheats.enemy_health reads off\n");
        off++;
    }
    if (!iCheatsDpadFree() || !iCheatsQuickDeathOnDpad() || !iCheatsCharSwitchOnDpad() ||
        !iCheatsSpongeBallOnDpad())
    {
        printf("  the D-pad choices do not hold (input.dpad_move_off reads %s)\n",
               iConfigGetString("input.dpad_move_off", "?"));
        off++;
    }
    return off;
}

static S32 Count(const char* text, const char* what)
{
    S32 n = 0;
    for (const char* p = strstr(text, what); p != NULL; p = strstr(p + 1, what))
    {
        n++;
    }
    return n;
}

// config.ini as the player has it: written whole by this build, or by an older build and
// then given this build's new settings at the end (the owner's phone, 2026-12-06: 111
// settings from 0.9.8, then 0.9.9's); and saved and read again.
static void TestWholeFile(const char* scratch)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/whole.ini", scratch);
    static char env[1100];
    snprintf(env, sizeof(env), "TSSM_CONFIG=%s", path);
    putenv(env);
    static char text[262144];

    // 1. A new file, every setting this build has.
    remove(path);
    iConfigTestReset();
    iConfigLoad();
    iConfigTestReset();
    iConfigLoad();
    SetEveryCheat();
    printf("whole file, new:\n");
    CHECK(EveryCheatHeld() == 0);
    // Every setting takes a value, not only the cheats'.
    S32 refused = 0;
    for (S32 i = 0; i < kConfigSettingCount; i++)
    {
        char key[128];
        snprintf(key, sizeof(key), "%s.%s", kConfigSettings[i].section, kConfigSettings[i].name);
        iConfigSet(key, "cheattest");
        if (strcmp(iConfigGetString(key, ""), "cheattest") != 0)
        {
            refused++;
        }
    }
    printf("  %d of %d settings refused a value\n", (int)refused, (int)kConfigSettingCount);
    CHECK(refused == 0);

    // 2. An older build's file: every setting but 0.9.9's cheats and D-pad movement off.
    FILE* f = fopen(path, "wb");
    CHECK(f != NULL);
    if (f == NULL)
    {
        return;
    }
    const char* section = "";
    S32 written = 0;
    for (S32 i = 0; i < kConfigSettingCount; i++)
    {
        const iConfigSetting& s = kConfigSettings[i];
        char key[128];
        snprintf(key, sizeof(key), "%s.%s", s.section, s.name);
        const bool old = strcmp(s.section, "cheats") != 0 || strcmp(s.name, "no_damage") == 0 ||
                         strcmp(s.name, "fly") == 0 || strcmp(s.name, "unlock_extras") == 0 ||
                         strcmp(s.name, "enemy_health") == 0;
        if (!old || strcmp(key, "input.dpad_move_off") == 0)
        {
            continue;
        }
        if (strcmp(section, s.section) != 0)
        {
            section = s.section;
            fprintf(f, "\n[%s]\n", section);
        }
        fprintf(f, "\n; %s\n%s = %s\n", s.name, s.name, s.value);
        written++;
    }
    fclose(f);

    iConfigTestReset();
    iConfigLoad();
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(Count(text, "Settings added by a newer build") == 1);
    SetEveryCheat();
    printf("older file (%d settings), new ones added:\n", (int)written);
    CHECK(EveryCheatHeld() == 0);
    CHECK(iConfigSave());

    // 3. Read again: all of it kept, and nothing added a second time.
    iConfigTestReset();
    iConfigLoad();
    iCheatsApply();
    printf("older file, saved and read again:\n");
    CHECK(EveryCheatHeld() == 0);
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(Count(text, "Settings added by a newer build") == 1);

    // 4. The same file with the new block repeated, as the game left it at each start while
    // it could not hold the file: the first of each setting is the one in force, and every
    // one can still be changed.
    f = fopen(path, "ab");
    CHECK(f != NULL);
    if (f != NULL)
    {
        for (S32 copy = 0; copy < 4; copy++)
        {
            fprintf(f, "\n[cheats]\n");
            for (S32 i = 0; i < iCHEAT_PORT_COUNT; i++)
            {
                const iCheatPortInfo* info = iCheatPortAt((iCheatPort)i);
                fprintf(f, "%s = %s\n", info->word,
                        info->kind == iCHEAT_KIND_NUMBER ? "0" : "off");
            }
            fprintf(f, "quick_death_button = lrz\n\n[input]\ndpad_move_off = off\n");
        }
        fclose(f);
    }
    iConfigTestReset();
    iConfigLoad();
    iCheatsApply();
    printf("older file with the new block repeated:\n");
    CHECK(EveryCheatHeld() == 0);
    iCheatsAllPortOff();
    CHECK(!iCheatsInForce(iCHEAT_INFINITE_HEALTH) && !iCheatsInForce(iCHEAT_CHARACTER_SWITCH));
    SetEveryCheat();
    CHECK(EveryCheatHeld() == 0);
    CHECK(iConfigSave());
    iConfigTestReset();
    iConfigLoad();
    iCheatsApply();
    CHECK(EveryCheatHeld() == 0);
    CHECK(ReadFile(path, text, sizeof(text)));
    CHECK(Count(text, "Settings added by a newer build") == 1);

    // 5. A new file the old build grew at every start, past the 2048 lines a save can open:
    // the last 53 settings appended again each time, banner and comments as the old build
    // wrote them. The repeats are taken out on the first start, so a save works again and
    // the file is the one the player had before the old build grew it.
    remove(path);
    iConfigTestReset();
    iConfigLoad();
    static char fresh[262144];
    CHECK(ReadFile(path, fresh, sizeof(fresh)));
    f = fopen(path, "ab");
    CHECK(f != NULL);
    if (f == NULL)
    {
        return;
    }
    for (S32 copy = 0; copy < 12; copy++)
    {
        fprintf(f, "\n; ------------------------------------------------------------------\n");
        fprintf(f, "; Settings added by a newer build of the port. Every value below is\n");
        fprintf(f, "; its default (or what this file had for the setting it came from),\n");
        fprintf(f, "; so this block changes nothing.\n");
        section = "";
        for (S32 i = kConfigSettingCount - 53; i < kConfigSettingCount; i++)
        {
            const iConfigSetting& s = kConfigSettings[i];
            if (strcmp(section, s.section) != 0)
            {
                section = s.section;
                fprintf(f, "\n[%s]\n", section);
            }
            fprintf(f, "\n; %s\n%s = %s\n", s.comment, s.name, s.value);
        }
        fprintf(f, "\n[keyboard]\na            = space\n");
    }
    fclose(f);
    CHECK(ReadFile(path, text, sizeof(text)));
    const S32 grownLines = Count(text, "\n");
    printf("new file grown by the old build: %d lines\n", (int)grownLines);
    CHECK(grownLines > 2048);

    iConfigTestReset();
    iConfigLoad();
    CHECK(ReadFile(path, text, sizeof(text)));
    printf("  read once: %d lines, %s the file it grew from\n", (int)Count(text, "\n"),
           strcmp(text, fresh) == 0 ? "the same as" : "NOT the same as");
    CHECK(strcmp(text, fresh) == 0);
    SetEveryCheat();
    CHECK(EveryCheatHeld() == 0);
    CHECK(iConfigSave());
    iConfigTestReset();
    iConfigLoad();
    iCheatsApply();
    printf("  saved and read again:\n");
    CHECK(EveryCheatHeld() == 0);
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        printf("usage: tssm_cheattest <scratch folder> [zGameExtras.cpp]\n");
        return 2;
    }

#ifdef _WIN32
    _mkdir(argv[1]);
#else
    mkdir(argv[1], 0777);
#endif

    TestCodes();
    if (argc > 2)
    {
        TestSource(argv[2]);
    }
    TestExtras();
    TestConfig(argv[1]);
    TestRequests();
    TestShared();
    TestNewCheats();
    TestButtonText();
    TestWholeFile(argv[1]);

    if (sFailures != 0)
    {
        printf("tssm_cheattest: %d of %d checks failed\n", sFailures, sChecks);
        return 1;
    }
    printf("tssm_cheattest: all %d checks passed\n", sChecks);
    return 0;
}

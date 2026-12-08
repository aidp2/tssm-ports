// config.ini. The argument for a second parser is in iConfig.h.

#include "iConfig.h"

#include "iConfigEdit.h"
#include "iConfigTable.h"
#include "iHost.h"
#include "iPadBind.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace
{
    // Fixed storage, because this runs before xMemMgr has a heap and before
    // RenderWare has an allocator -- that is the whole point of the file. A
    // settings file is a few dozen lines; a file that exceeds these is
    // truncated with a message rather than silently losing its tail.
    // 64 was enough when every setting was a feature switch. The two binding
    // sections are one line per game button each, so a file that spells out
    // every binding is already 45 lines before anyone adds a comment. 128 was
    // outgrown by 0.9.9 (157 settings and 24 key bindings): the settings past
    // it could not be read or changed, so the Cheats tab's new switches sprang
    // back off. A file with every setting and both binding sections uncommented
    // is about 205; this leaves room for the versions to come.
    const S32 kMaxEntries = 384;
    const S32 kMaxKey = 64;
    const S32 kMaxValue = 512;
    const S32 kMaxLine = 512;
    const S32 kMaxPath = 512;

    struct Entry
    {
        char key[kMaxKey];
        char value[kMaxValue];
    };

    Entry sEntries[kMaxEntries];
    S32 sCount;
    // The file being read had more settings than kMaxEntries, or a setting
    // more than once; see readFile.
    bool sTruncated;
    S32 sRepeated;
    S32 sLoaded;
    char sPath[kMaxPath];
    S32 sHavePath;

    // Local co-op's Player 2 (TSSM_CONFIG_READONLY names its overlay): the
    // main file is read and never written or created; Player 2's own keys
    // come from the overlay alone, and only they are saved, there.
    bool sReadOnly;
    bool sParsingOverlay;
    char sOverlay[kMaxPath];

    const char* const kPlayer2Keys[] = {
        "coop.name",
        "coop.character",
        "coop.costume_spongebob",
        "coop.costume_patrick",
        "coop.nametag",
        "cheats.spongeball_swap_button",
        "input.camera_invert_x",
        "input.camera_invert_y",
        "input.camera_sensitivity",
        "input.stick_curve",
        "input.deadzone",
        "input.rumble",
    };

    bool isPlayer2Key(const char* key)
    {
        for (size_t i = 0; i < sizeof(kPlayer2Keys) / sizeof(kPlayer2Keys[0]); i++)
        {
            if (iHostStrCaseCmp(kPlayer2Keys[i], key) == 0)
            {
                return true;
            }
        }
        return false;
    }

    void lowerInPlace(char* s)
    {
        for (; *s != '\0'; s++)
        {
            if (*s >= 'A' && *s <= 'Z')
            {
                *s = (char)(*s + ('a' - 'A'));
            }
        }
    }

    char* trim(char* s)
    {
        while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n')
        {
            s++;
        }

        if (*s == '\0')
        {
            return s;
        }

        char* end = s + strlen(s) - 1;
        while (end > s && (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n'))
        {
            end--;
        }
        end[1] = '\0';

        return s;
    }

    // The two binding sections are not in kConfigSettings, because their contents
    // are one row per game button and that list already exists in
    // iPadBind.cpp. Splitting it in two so the table could stay a literal
    // would be the one thing the table exists to prevent.
    //
    // Everything the table does for a normal setting, these two functions do
    // for a binding: name a key as known, and answer it with the default the
    // generated file was written with.
    const char* kPadSection = "pad";
    const char* kKeyboardSection = "keyboard";

    // "pad.a" -> the row for "a", when `key` is in `section`. NULL otherwise.
    const iPadBindButton* findBinding(const char* key, const char* section)
    {
        size_t n = strlen(section);
        if (strncmp(key, section, n) != 0 || key[n] != '.')
        {
            return NULL;
        }
        return iPadBindFind(key + n + 1);
    }

    // The default binding for "pad.a" or "keyboard.a", or NULL for a key that
    // is neither.
    const char* bindingDefault(const char* key)
    {
        const iPadBindButton* b = findBinding(key, kPadSection);
        if (b != NULL)
        {
            return iPadBindPadDefault(b);
        }

        b = findBinding(key, kKeyboardSection);
        if (b != NULL)
        {
            return b->key;
        }

        return NULL;
    }

    // Settings that moved to a new name. A file's line under the old name is
    // read as the new one, so an older config.ini keeps working; when a file
    // has both, the new name wins. The first change made to it in the game's
    // settings writes the new name and takes the old line out (iConfigSet).
    //
    // [video] water is the name the Xbox water had in the first builds that
    // had it. It is [extras] water now, beside the other features of the Xbox
    // release (iExtras.h).
    struct MovedKey
    {
        const char* from;
        const char* to;
    };

    // The mouse's two settings from when it turned the camera through the
    // right stick's value. They are mouse look's now (iMouseLook.h).
    const MovedKey kMovedKeys[] = {
        { "video.water", "extras.water" },
        { "input.mouse_camera", "input.mouse_look" },
        { "input.mouse_sensitivity", "input.mouse_sensitivity_x" },
    };

    // The new name of an old key, or NULL.
    const char* movedTo(const char* key)
    {
        for (size_t i = 0; i < sizeof(kMovedKeys) / sizeof(kMovedKeys[0]); i++)
        {
            if (iHostStrCaseCmp(kMovedKeys[i].from, key) == 0)
            {
                return kMovedKeys[i].to;
            }
        }
        return NULL;
    }

    // The old name of a key that moved, or NULL.
    const char* movedFrom(const char* key)
    {
        for (size_t i = 0; i < sizeof(kMovedKeys) / sizeof(kMovedKeys[0]); i++)
        {
            if (iHostStrCaseCmp(kMovedKeys[i].to, key) == 0)
            {
                return kMovedKeys[i].from;
            }
        }
        return NULL;
    }

    // [pad] and [keyboard]. One line per game button, and the grammar spelled
    // out once at the top of each -- a comment per binding would be thirty
    // paragraphs all saying the same thing.
    void writeBindingSection(FILE* f, const char* section, const char* inputs, const char* extra)
    {
        fprintf(f, "\n[%s]\n", section);
        fprintf(f, "; What presses each game button. Left of the '=' is the button, right\n");
        fprintf(f, "; of it is what presses it:\n");
        fprintf(f, ";\n");
        fprintf(f, ";   %s\n", inputs);
        fprintf(f, ";\n");
        fprintf(f, "; ',' is either one, '+' is both at once, '!' is NOT held, and nothing\n");
        fprintf(f, "; at all leaves the button unpressable.\n");
        fprintf(f, ";\n");
        fprintf(f, "%s", extra);

        // The [pad] lines are written COMMENTED OUT, and that is not tidiness.
        // A line here beats input.preset, so a generated file that spelled all
        // fifteen out would pin the pad to whichever preset was current when
        // the file was made and leave the setting doing nothing ever after.
        // Commented, they are what they should be: a listing of every button
        // and what is on it now, with uncommenting one the way to take it over.
        //
        // [keyboard] has no preset behind it, so its lines are the values and
        // are written as values.
        bool pad = (section == kPadSection);

        if (pad)
        {
            fprintf(f, "; These are what input.preset gives you. Uncomment a line to take that\n");
            fprintf(f, "; one button over; the rest keep following the preset.\n");
            fprintf(f, ";\n");
        }

        for (S32 i = 0; i < kPadBindButtonCount; i++)
        {
            const iPadBindButton* b = &kPadBindButtons[i];
            const char* value = pad ? iPadBindPadDefault(b) : b->key;
            const char* lead = pad ? "; " : "";

            const char* does = iPadBindDescribe(b);
            if (does != NULL)
            {
                fprintf(f, "%s%-12s = %-17s ; %s\n", lead, b->name, value, does);
            }
            else
            {
                fprintf(f, "%s%-12s = %s\n", lead, b->name, value);
            }
        }
    }

    void writeBindings(FILE* f)
    {
        // TSSM-ADAPTED: TSSM's rows (iPadBindTable.cpp) and inputs.
        writeBindingSection(
            f, kPadSection,
            "a b x y lb rb lt rt ls rs back start dpup dpdown dpleft dpright\n"
            ";   misc1 (share/capture) paddle1-paddle4 touchpad ltclick rtclick\n"
            ";   (positions: a is the bottom face button on every controller)",
            "; Left of the '=' is the button the game's prompts show (the Xbox's).\n"
            "; The '!' is for the gamecube preset, where Z turns L and R into white\n"
            "; and black. The sticks move and turn the camera; move_* and camera_*\n"
            "; rows can add buttons to them.\n"
            ";\n");

        writeBindingSection(
            f, kKeyboardSection,
            "any key by name -- letters, digits, space, enter, tab, escape,\n"
            ";   backspace, shift, ctrl, alt, up, down, left, right, f1 to f12,\n"
            ";   numpad0 to numpad9 -- and mouse1 to mouse5, wheelup, wheeldown",
            "; Keys play alongside a controller (input.keyboard). The mouse turns the\n"
            "; camera (input.mouse_look).\n"
            ";\n");
    }

    const Entry* findEntry(const char* key)
    {
        for (S32 i = 0; i < sCount; i++)
        {
            if (iHostStrCaseCmp(sEntries[i].key, key) == 0)
            {
                return &sEntries[i];
            }
        }
        return NULL;
    }

    // The file's line for `key`, or for the old name of a key that moved.
    const Entry* findEntryOrMoved(const char* key)
    {
        const Entry* e = findEntry(key);
        if (e == NULL)
        {
            const char* from = movedFrom(key);
            if (from != NULL)
            {
                e = findEntry(from);
            }
        }
        return e;
    }

    // What a query should read, in order: the file, then the table's default,
    // then the caller's fallback for a key that is in neither. The middle step
    // is what keeps the written defaults and the running defaults the same.
    const char* valueOf(const char* key)
    {
        const Entry* e = findEntryOrMoved(key);
        if (e != NULL)
        {
            return e->value;
        }

        const iConfigSetting* s = iConfigTableFind(key);
        if (s != NULL)
        {
            return iConfigTableStartValue(s);
        }

        return bindingDefault(key);
    }

    // One line of the file. `section` is updated by a [header] and is what a
    // bare key is qualified with.
    void parseLine(char* line, char* section, size_t sectionSize, const char* path, S32 lineNo)
    {
        // Comments. Both spellings, because both are what people type into a
        // file called config.ini.
        char* comment = strchr(line, ';');
        if (comment != NULL)
        {
            *comment = '\0';
        }
        comment = strchr(line, '#');
        if (comment != NULL)
        {
            *comment = '\0';
        }

        char* s = trim(line);
        if (*s == '\0')
        {
            return;
        }

        if (*s == '[')
        {
            char* close = strchr(s, ']');
            if (close == NULL)
            {
                printf("tssm: %s:%d: section header with no ']', ignored\n", path, (int)lineNo);
                return;
            }
            *close = '\0';
            snprintf(section, sectionSize, "%s", trim(s + 1));
            lowerInPlace(section);
            return;
        }

        char* eq = strchr(s, '=');
        if (eq == NULL)
        {
            printf("tssm: %s:%d: no '=', ignored: %s\n", path, (int)lineNo, s);
            return;
        }

        *eq = '\0';
        char* name = trim(s);
        char* value = trim(eq + 1);

        if (*name == '\0')
        {
            printf("tssm: %s:%d: no key before '=', ignored\n", path, (int)lineNo);
            return;
        }

        if (sCount == kMaxEntries)
        {
            printf("tssm: %s:%d: more than %d settings, the rest are ignored\n", path, (int)lineNo,
                   (int)kMaxEntries);
            sTruncated = true;
            return;
        }

        Entry* e = &sEntries[sCount];
        if (section[0] != '\0')
        {
            snprintf(e->key, sizeof(e->key), "%s.%s", section, name);
        }
        else
        {
            snprintf(e->key, sizeof(e->key), "%s", name);
        }
        lowerInPlace(e->key);
        snprintf(e->value, sizeof(e->value), "%s", value);

        if (iConfigTableFind(e->key) == NULL && bindingDefault(e->key) == NULL)
        {
            const char* to = movedTo(e->key);
            if (to == NULL)
            {
                printf("tssm: %s:%d: unknown setting '%s', ignored\n", path, (int)lineNo, e->key);
                return;
            }
            // Kept under its old name, so the new name's own line still wins.
            printf("tssm: %s:%d: '%s' is now '%s'; read as that\n", path, (int)lineNo, e->key,
                   to);
        }

        // Read-only: Player 2's own keys from its overlay only (the main
        // file's are Player 1's), and nothing else from the overlay.
        if (sReadOnly && isPlayer2Key(e->key) != sParsingOverlay)
        {
            if (sParsingOverlay)
            {
                printf("tssm: %s:%d: '%s' is not one of Player 2's own settings, ignored\n", path,
                       (int)lineNo, e->key);
            }
            return;
        }

        // A setting the file has already given: the first line is the one read,
        // and the one a save rewrites (iConfigEditSet), so a repeat takes no room.
        // Builds before this one appended the settings they could not hold again
        // at every start.
        if (findEntry(e->key) != NULL)
        {
            sRepeated++;
            return;
        }

        // Typed in the system's code page (a folder with an accent, saved as
        // ANSI by hand) while the program's own is UTF-8 (iHost.h): read as
        // what it was typed in, so it still names the same folder.
        if (iHostFromSystemCodePage(e->value, sizeof(e->value)))
        {
            printf("tssm: %s:%d: '%s' is not UTF-8; read in the system's code page as \"%s\"\n",
                   path, (int)lineNo, e->key, e->value);
        }

        sCount++;
    }

    // Defined below, next to the writer it shares its layout with.
    void appendMissingSettings(const char* path);

    // The banner appendMissingSettings opens its block with, line by line.
    const char* const kAddedBanner[] = {
        "; ------------------------------------------------------------------",
        "; Settings added by a newer build of the port. Every value below is",
        "; its default (or what this file had for the setting it came from),",
        "; so this block changes nothing.",
    };
    const S32 kAddedBannerLines = 4;

    enum RepeatLineKind
    {
        kRepeatBlank,
        kRepeatComment,
        kRepeatHeader,
        kRepeatKey,
        kRepeatOther // kept whatever happens: a broken line, part of an overlong one
    };

    struct RepeatLine
    {
        unsigned char kind;
        unsigned char banner; // 1 to 4: that line of kAddedBanner; 0: none
        bool bannerStart; // the first of the four, all there and in order
        bool drop;
    };

    // Whether `text` (a line as fgets gave it) is `want` and its line ending.
    bool lineIs(const char* text, const char* want)
    {
        size_t n = strlen(want);
        if (strncmp(text, want, n) != 0)
        {
            return false;
        }
        return strcmp(text + n, "\n") == 0 || strcmp(text + n, "\r\n") == 0;
    }

    // Drops the blank lines and lines of `kind` in [from, to) when every other line
    // there is dropped and at least one is, so a section header or a banner with
    // nothing left under it goes too. True if it did.
    bool dropIfEmptied(RepeatLine* lines, S32 from, S32 to)
    {
        bool any = false;
        for (S32 i = from; i < to; i++)
        {
            if (lines[i].drop)
            {
                any = true;
            }
            else if (lines[i].kind != kRepeatBlank)
            {
                return false;
            }
        }
        if (!any)
        {
            return false;
        }
        for (S32 i = from; i < to; i++)
        {
            lines[i].drop = true;
        }
        return true;
    }

    // Drops `at` if it is a blank line: the one a block, a header or a setting's
    // comment was written after.
    void dropBlankBefore(RepeatLine* lines, S32 at)
    {
        if (at >= 0 && lines[at].kind == kRepeatBlank)
        {
            lines[at].drop = true;
        }
    }

    // Builds before this one could not hold the whole file and appended the settings past
    // their limit again at every start, until the file was longer than iConfigEditOpen
    // reads and no setting could be saved at all. The first line of each setting is the
    // one read and the one a save rewrites, so the later ones change nothing: they are
    // taken out, each with the comment above it, and so are the section headers and the
    // "added by a newer build" banners left with nothing under them. Every other line is
    // copied as it was. Line by line rather than through iConfigEdit, which cannot open
    // the files this is for.
    void dropRepeats(const char* path)
    {
        FILE* f = fopen(path, "rb");
        if (f == NULL)
        {
            return;
        }

        RepeatLine* lines = NULL;
        S32 count = 0;
        S32 room = 0;
        char (*seen)[kMaxKey] = NULL;
        S32 seenCount = 0;
        S32 seenRoom = 0;
        bool failed = false;

        char section[kMaxKey];
        section[0] = '\0';
        char line[kMaxLine];
        bool continued = false; // the line before had no line ending: this is its rest
        while (fgets(line, sizeof(line), f) != NULL)
        {
            if (count == room)
            {
                room = room == 0 ? 1024 : room * 2;
                RepeatLine* more = (RepeatLine*)realloc(lines, (size_t)room * sizeof(*lines));
                if (more == NULL)
                {
                    failed = true;
                    break;
                }
                lines = more;
            }
            RepeatLine* l = &lines[count++];
            l->drop = false;
            l->bannerStart = false;
            l->banner = 0;
            l->kind = kRepeatOther;

            const bool whole = strchr(line, '\n') != NULL;
            const bool part = continued || !whole;
            continued = !whole;
            if (part)
            {
                continue;
            }

            for (S32 k = 0; k < kAddedBannerLines; k++)
            {
                if (lineIs(line, kAddedBanner[k]))
                {
                    l->banner = (unsigned char)(k + 1);
                }
            }

            // As parseLine reads it.
            char* s = trim(line);
            if (*s == ';' || *s == '#')
            {
                l->kind = kRepeatComment;
                continue;
            }
            char* comment = strchr(s, ';');
            if (comment != NULL)
            {
                *comment = '\0';
            }
            comment = strchr(s, '#');
            if (comment != NULL)
            {
                *comment = '\0';
            }
            s = trim(s);
            if (*s == '\0')
            {
                l->kind = kRepeatBlank;
                continue;
            }
            if (*s == '[')
            {
                char* close = strchr(s, ']');
                if (close != NULL)
                {
                    *close = '\0';
                    snprintf(section, sizeof(section), "%s", trim(s + 1));
                    lowerInPlace(section);
                    l->kind = kRepeatHeader;
                }
                continue;
            }
            char* eq = strchr(s, '=');
            if (eq == NULL)
            {
                continue;
            }
            *eq = '\0';
            char* name = trim(s);
            if (*name == '\0')
            {
                continue;
            }
            char key[kMaxKey];
            if (section[0] != '\0')
            {
                snprintf(key, sizeof(key), "%s.%s", section, name);
            }
            else
            {
                snprintf(key, sizeof(key), "%s", name);
            }
            lowerInPlace(key);

            l->kind = kRepeatKey;
            for (S32 i = 0; i < seenCount; i++)
            {
                if (strcmp(seen[i], key) == 0)
                {
                    l->drop = true;
                    break;
                }
            }
            if (l->drop)
            {
                continue;
            }
            if (seenCount == seenRoom)
            {
                seenRoom = seenRoom == 0 ? 256 : seenRoom * 2;
                char (*more)[kMaxKey] =
                    (char (*)[kMaxKey])realloc(seen, (size_t)seenRoom * sizeof(*seen));
                if (more == NULL)
                {
                    failed = true;
                    break;
                }
                seen = more;
            }
            snprintf(seen[seenCount++], kMaxKey, "%s", key);
        }
        free(seen);

        for (S32 i = 0; !failed && i + kAddedBannerLines <= count; i++)
        {
            bool all = true;
            for (S32 k = 0; k < kAddedBannerLines; k++)
            {
                all = all && lines[i + k].banner == k + 1;
            }
            lines[i].bannerStart = all;
        }

        // A dropped setting's comment, and the blank line it was written after.
        S32 dropped = 0;
        for (S32 i = 0; !failed && i < count; i++)
        {
            if (lines[i].kind != kRepeatKey || !lines[i].drop)
            {
                continue;
            }
            dropped++;
            S32 j = i - 1;
            while (j >= 0 && lines[j].kind == kRepeatComment && !lines[j].drop)
            {
                lines[j--].drop = true;
            }
            if (j < i - 1)
            {
                dropBlankBefore(lines, j);
            }
        }

        // Section headers, then the banners, left with nothing under them. A section ends
        // at the next header or banner; a banner's block at the next banner.
        for (S32 i = 0; !failed && dropped > 0 && i < count; i++)
        {
            if (lines[i].kind != kRepeatHeader)
            {
                continue;
            }
            S32 end = i + 1;
            while (end < count && lines[end].kind != kRepeatHeader && !lines[end].bannerStart)
            {
                end++;
            }
            if (dropIfEmptied(lines, i + 1, end))
            {
                lines[i].drop = true;
                dropBlankBefore(lines, i - 1);
            }
        }
        for (S32 i = 0; !failed && dropped > 0 && i < count; i++)
        {
            if (!lines[i].bannerStart)
            {
                continue;
            }
            S32 end = i + kAddedBannerLines;
            while (end < count && !lines[end].bannerStart)
            {
                end++;
            }
            if (dropIfEmptied(lines, i + kAddedBannerLines, end))
            {
                for (S32 k = i; k < i + kAddedBannerLines; k++)
                {
                    lines[k].drop = true;
                }
                dropBlankBefore(lines, i - 1);
            }
        }

        if (failed || dropped == 0)
        {
            fclose(f);
            free(lines);
            return;
        }

        char temp[kMaxPath + 8];
        snprintf(temp, sizeof(temp), "%s.new", path);
        FILE* out = fopen(temp, "wb");
        bool ok = out != NULL && fseek(f, 0, SEEK_SET) == 0;
        S32 at = 0;
        S32 removed = 0;
        while (ok && fgets(line, sizeof(line), f) != NULL)
        {
            if (at >= count)
            {
                ok = false; // the file changed under us
                break;
            }
            if (lines[at].drop)
            {
                removed++;
            }
            else if (fputs(line, out) == EOF)
            {
                ok = false;
            }
            at++;
        }
        ok = ok && at == count;
        fclose(f);
        free(lines);
        if (out != NULL)
        {
            ok = iHostFlushFile(out) && ok;
            ok = fclose(out) == 0 && ok;
        }
        if (!ok || !iHostRenameReplace(temp, path))
        {
            remove(temp);
            printf("tssm: %s: the %d repeated settings could not be taken out\n", path,
                   (int)dropped);
            fflush(stdout);
            return;
        }
        printf("tssm: %s: took out %d repeated setting%s that older builds added at each "
               "start (%d lines)\n",
               path, (int)dropped, dropped == 1 ? "" : "s", (int)removed);
        fflush(stdout);
    }

    bool readFile(const char* path)
    {
        FILE* f = fopen(path, "rb");
        if (f == NULL)
        {
            return false;
        }

        snprintf(sPath, sizeof(sPath), "%s", path);
        sHavePath = 1;

        char section[kMaxKey];
        section[0] = '\0';

        char line[kMaxLine];
        S32 lineNo = 0;
        sTruncated = false;
        sRepeated = 0;
        while (fgets(line, sizeof(line), f) != NULL)
        {
            lineNo++;
            parseLine(line, section, sizeof(section), path, lineNo);
        }

        fclose(f);

        if (sRepeated > 0)
        {
            printf("tssm: %s: %d line%s a setting given above; the first of each is read\n", path,
                   (int)sRepeated, sRepeated == 1 ? " repeats" : "s repeat");
            if (!sReadOnly)
            {
                dropRepeats(path);
            }
        }

        // Only now, with the whole file parsed: whether a key is missing is a
        // question about the file as a whole, not about any one line. Not when
        // its tail went unread: what is there would be added again at every
        // start.
        if (!sReadOnly && !sTruncated)
        {
            appendMissingSettings(path);
        }
        return true;
    }

    // Player 2's overlay, after the main file. Missing is fine: no own
    // settings yet.
    void readOverlay()
    {
        FILE* f = fopen(sOverlay, "rb");
        if (f == NULL)
        {
            return;
        }
        sParsingOverlay = true;
        char section[kMaxKey];
        section[0] = '\0';
        char line[kMaxLine];
        S32 lineNo = 0;
        while (fgets(line, sizeof(line), f) != NULL)
        {
            lineNo++;
            parseLine(line, section, sizeof(section), sOverlay, lineNo);
        }
        sParsingOverlay = false;
        fclose(f);
    }

    // Whether the file that was just read mentions a key at all. Distinct from
    // valueOf, which answers from the settings table when the file is silent --
    // which is exactly the case being looked for here.
    bool fileHas(const char* section, const char* name)
    {
        char key[kMaxKey];
        snprintf(key, sizeof(key), "%s.%s", section, name);
        lowerInPlace(key);
        // A line under a setting's old name counts: appending the new name at
        // its default would override what that line says.
        return findEntryOrMoved(key) != NULL;
    }

    // Settings this build has that the file does not.
    //
    // A config.ini written by an older build is missing every setting added
    // since, and iConfigWriteDefaults refuses to touch a file that already
    // exists -- so those settings stayed invisible, sitting at their defaults
    // with nothing anywhere naming them. That defeats the reason the file is
    // written at all: nobody should have to learn from documentation that a
    // setting exists.
    //
    // APPENDED, never rewritten. The existing bytes are not read back,
    // reordered or reformatted, so comments, ordering and hand edits survive
    // exactly, and the worst a failed write can do is leave a partial line at
    // the end -- which the parser reports by name rather than misreading.
    //
    // The section headers therefore repeat. The parser tracks the current
    // section as it goes and does not care, and one block under one banner is
    // easier to find than the same keys threaded back into place would be.
    //
    // A setting split off from another starts from what the file says for
    // that one, so the player keeps what they had: the mouse's two invert
    // settings were camera_invert_x and _y's ("stick and mouse") before the
    // mouse had its own.
    const char* startValue(const iConfigSetting& s)
    {
        static const char* const kFrom[][2] = {
            { "input.mouse_invert_x", "input.camera_invert_x" },
            { "input.mouse_invert_y", "input.camera_invert_y" },
        };

        char key[kMaxKey];
        snprintf(key, sizeof(key), "%s.%s", s.section, s.name);
        for (size_t i = 0; i < sizeof(kFrom) / sizeof(kFrom[0]); i++)
        {
            if (strcmp(key, kFrom[i][0]) == 0)
            {
                const Entry* e = findEntry(kFrom[i][1]);
                if (e != NULL)
                {
                    return e->value;
                }
            }
        }
        return iConfigTableStartValue(&s);
    }

    void appendMissingSettings(const char* path)
    {
        S32 missing = 0;
        for (size_t i = 0; i < (size_t)kConfigSettingCount; i++)
        {
            if (!fileHas(kConfigSettings[i].section, kConfigSettings[i].name))
            {
                missing++;
            }
        }
        // Only [keyboard]. [pad] is neither counted here nor written below: a
        // generated file lists the pad bindings COMMENTED, so input.preset
        // stays in charge of them, and a comment is not an entry -- fileHas
        // would call all fifteen missing on every run and append fifteen more
        // commented lines each time. Nothing is lost by leaving them out, since
        // a pad binding the file does not mention is answered by the preset,
        // which is what the setting is for.
        for (S32 i = 0; i < kPadBindButtonCount; i++)
        {
            if (!fileHas(kKeyboardSection, kPadBindButtons[i].name))
            {
                missing++;
            }
        }

        if (missing == 0)
        {
            return;
        }

        FILE* f = fopen(path, "ab");
        if (f == NULL)
        {
            printf("tssm: %s is missing %d setting%s this build has, and could not be "
                   "added to; they are at their defaults\n",
                   path, (int)missing, missing == 1 ? "" : "s");
            fflush(stdout);
            return;
        }

        fprintf(f, "\n");
        fprintf(f, "; ------------------------------------------------------------------\n");
        fprintf(f, "; Settings added by a newer build of the port. Every value below is\n");
        fprintf(f, "; its default (or what this file had for the setting it came from),\n");
        fprintf(f, "; so this block changes nothing.\n");

        const char* section = NULL;
        for (size_t i = 0; i < (size_t)kConfigSettingCount; i++)
        {
            if (fileHas(kConfigSettings[i].section, kConfigSettings[i].name))
            {
                continue;
            }
            if (section == NULL || strcmp(section, kConfigSettings[i].section) != 0)
            {
                section = kConfigSettings[i].section;
                fprintf(f, "\n[%s]\n", section);
            }
            const char* value = startValue(kConfigSettings[i]);
            fprintf(f, "\n; %s\n", kConfigSettings[i].comment);
            fprintf(f, "%s = %s\n", kConfigSettings[i].name, value);

            // This run reads what the file now says.
            if (strcmp(value, kConfigSettings[i].value) != 0 && sCount < kMaxEntries)
            {
                Entry* e = &sEntries[sCount++];
                snprintf(e->key, sizeof(e->key), "%s.%s", kConfigSettings[i].section,
                         kConfigSettings[i].name);
                lowerInPlace(e->key);
                // `value` is another entry's: copied before anything moves.
                char copy[kMaxValue];
                snprintf(copy, sizeof(copy), "%s", value);
                snprintf(e->value, sizeof(e->value), "%s", copy);
                printf("tssm: %s: %s starts as %s, the setting it was part of\n", path, e->key,
                       e->value);
            }
        }

        // The keyboard bindings, one line each, carrying their grammar in the
        // header the file already has further up. [pad] is left alone, for the
        // reason given where the count is taken.
        bool wroteHeader = false;
        for (S32 i = 0; i < kPadBindButtonCount; i++)
        {
            const iPadBindButton* b = &kPadBindButtons[i];
            if (fileHas(kKeyboardSection, b->name))
            {
                continue;
            }
            if (!wroteHeader)
            {
                fprintf(f, "\n[%s]\n", kKeyboardSection);
                wroteHeader = true;
            }

            const char* does = iPadBindDescribe(b);
            if (does != NULL)
            {
                fprintf(f, "%-12s = %-17s ; %s\n", b->name, b->key, does);
            }
            else
            {
                fprintf(f, "%-12s = %s\n", b->name, b->key);
            }
        }

        fclose(f);
        printf("tssm: %s did not have %d setting%s this build has; appended at the "
               "defaults\n",
               path, (int)missing, missing == 1 ? "" : "s");
        fflush(stdout);
    }

#ifdef __APPLE__
    // macOS: ~/Library/Application Support/TSSM Dehydrated/config.ini, made on
    // the way. The executable is inside the app bundle, which is signed and may
    // be read-only (a disk image, App Translocation), so nothing is written
    // beside it.
    bool userConfigPath(char* out, size_t outsize)
    {
        char base[kMaxPath];
        if (!iHostUserDataDir(base, sizeof(base)))
        {
            return false;
        }
        char dir[kMaxPath];
        snprintf(dir, sizeof(dir), "%s/%s", base, TSSM_USER_DATA_NAME);
        if (!iHostMakeDir(dir))
        {
            return false;
        }
        snprintf(out, outsize, "%s/config.ini", dir);
        return true;
    }
#endif

    // Where to write one when none was found. Beside the executable, because
    // that is where it will still be next time -- the working directory is
    // searched first but is wherever the game happened to be started from, and
    // writing there would leave a file that stops being found the moment
    // someone starts it from somewhere else. On macOS, the user's folder.
    void createDefaultFile()
    {
        char dir[kMaxPath];
        char path[kMaxPath];

#ifdef __APPLE__
        const bool inUserFolder = userConfigPath(path, sizeof(path));
#else
        const bool inUserFolder = false;
#endif
        if (inUserFolder)
        {
            // path is set
        }
        else if (iHostExeDir(dir, sizeof(dir)))
        {
            snprintf(path, sizeof(path), "%s/config.ini", dir);
        }
        else
        {
            snprintf(path, sizeof(path), "config.ini");
        }

        if (iConfigWriteDefaults(path))
        {
            snprintf(sPath, sizeof(sPath), "%s", path);
            sHavePath = 1;
            printf("tssm: no config.ini, so one was written with the defaults: %s\n", path);
        }
        else
        {
            printf("tssm: no config.ini, and one could not be written to %s; using defaults\n",
                   path);
        }
        fflush(stdout);
    }
} // namespace

bool iConfigWriteDefaults(const char* path)
{
    // Exclusive, so this can never overwrite a file -- including one that
    // appeared between the load's read and here. The argument for writing one
    // at all is in iConfig.h; why it is not fopen's "wx" is in iHost.h.
    FILE* f = iHostCreateNewFile(path);
    if (f == NULL)
    {
        return false;
    }

    // TSSM-ADAPTED: the program this file belongs to.
#if defined(__SWITCH__) || defined(__3DS__)
    fprintf(f, "; The SpongeBob SquarePants Movie (port) -- settings.\n");
#else
    fprintf(f, "; %s, PC port -- settings.\n", TSSM_GAME_TITLE);
#endif
    fprintf(f, "; Every value here is the default, so deleting this file changes nothing.\n");
    fprintf(f, "; Booleans take on/off, true/false, yes/no or 1/0.\n");

    iConfigTableWriteDefaults(f);
    writeBindings(f);

    fclose(f);
    return true;
}

void iConfigLoad()
{
    if (sLoaded)
    {
        return;
    }

    // Set before the search, not after. Every accessor calls this function, so
    // a report printed during parsing that ever grows a getter behind it would
    // otherwise recurse.
    sLoaded = 1;

    const char* overlay = getenv("TSSM_CONFIG_READONLY");
    if (overlay != NULL && overlay[0] != '\0')
    {
        sReadOnly = true;
        snprintf(sOverlay, sizeof(sOverlay), "%s", overlay);
        const char* main = getenv("TSSM_CONFIG");
        char beside[kMaxPath];
        char path[kMaxPath];
        if (main != NULL && main[0] != '\0')
        {
            readFile(main);
        }
        else if (!readFile("config.ini") && iHostExeDir(beside, sizeof(beside)))
        {
            snprintf(path, sizeof(path), "%s/config.ini", beside);
            readFile(path);
        }
        readOverlay();
        printf("tssm: config: %s%s; this game's own settings are in %s\n",
               sHavePath ? sPath : "no config.ini",
               sHavePath ? " is read and never written by this game" :
                           " found, the defaults are used",
               sOverlay);
        fflush(stdout);
        return;
    }

    const char* explicitPath = getenv("TSSM_CONFIG");
    if (explicitPath != NULL && explicitPath[0] != '\0')
    {
        if (!readFile(explicitPath))
        {
            // Named explicitly and not there: create it where it was asked
            // for. A path someone typed is a stronger statement about where
            // the file belongs than the search order is.
            if (iConfigWriteDefaults(explicitPath))
            {
                snprintf(sPath, sizeof(sPath), "%s", explicitPath);
                sHavePath = 1;
                printf("tssm: TSSM_CONFIG names '%s', which did not exist; wrote the defaults "
                       "there\n",
                       explicitPath);
            }
            else
            {
                printf("tssm: TSSM_CONFIG names '%s', which could not be opened or created; "
                       "using defaults\n",
                       explicitPath);
            }
            fflush(stdout);
        }
        return;
    }

    if (readFile("config.ini"))
    {
        return;
    }

    char beside[kMaxPath];
    if (iHostExeDir(beside, sizeof(beside)))
    {
        char path[kMaxPath];
        snprintf(path, sizeof(path), "%s/config.ini", beside);
        if (readFile(path))
        {
            return;
        }
    }

#ifdef __APPLE__
    char user[kMaxPath];
    if (userConfigPath(user, sizeof(user)) && readFile(user))
    {
        return;
    }
#endif

    createDefaultFile();
}

const char* iConfigPath()
{
    iConfigLoad();
    return sHavePath ? sPath : NULL;
}

namespace
{
    // Settings changed with iConfigSet since the last iConfigSave.
    bool sChanged[kMaxEntries];

    // Settings taken out with iConfigUnset since the last iConfigSave, whose
    // lines the save removes.
    const S32 kMaxRemoved = 64;
    char sRemoved[kMaxRemoved][kMaxKey];
    S32 sRemovedCount;

    void forgetRemoved(const char* key)
    {
        for (S32 i = 0; i < sRemovedCount; i++)
        {
            if (strcmp(sRemoved[i], key) == 0)
            {
                memmove(sRemoved[i], sRemoved[i + 1], (size_t)(sRemovedCount - i - 1) * kMaxKey);
                sRemovedCount--;
                return;
            }
        }
    }

    bool splitKey(const char* key, char* section, char** name)
    {
        snprintf(section, kMaxKey, "%s", key);
        char* dot = strchr(section, '.');
        if (dot == NULL)
        {
            return false;
        }
        *dot = '\0';
        *name = dot + 1;
        return true;
    }

    // Takes `lower` out, and has the next save remove its line.
    void removeEntry(const char* lower)
    {
        for (S32 i = 0; i < sCount; i++)
        {
            if (strcmp(sEntries[i].key, lower) == 0)
            {
                memmove(&sEntries[i], &sEntries[i + 1], (size_t)(sCount - i - 1) * sizeof(Entry));
                memmove(&sChanged[i], &sChanged[i + 1], (size_t)(sCount - i - 1) * sizeof(bool));
                sCount--;
                break;
            }
        }

        forgetRemoved(lower);
        if (sRemovedCount < kMaxRemoved)
        {
            snprintf(sRemoved[sRemovedCount++], kMaxKey, "%s", lower);
        }
    }

    // A setting set or unset under its new name: the line under its old name
    // goes, so the file says it once.
    void removeMovedLine(const char* lower)
    {
        const char* from = movedFrom(lower);
        if (from != NULL && findEntry(from) != NULL)
        {
            removeEntry(from);
        }
    }
} // namespace

void iConfigUnset(const char* key)
{
    iConfigLoad();

    char lower[kMaxKey];
    snprintf(lower, sizeof(lower), "%s", key);
    lowerInPlace(lower);
    removeMovedLine(lower);
    removeEntry(lower);
}

void iConfigSet(const char* key, const char* value)
{
    iConfigLoad();

    char lower[kMaxKey];
    snprintf(lower, sizeof(lower), "%s", key);
    lowerInPlace(lower);
    forgetRemoved(lower);
    removeMovedLine(lower);

    for (S32 i = 0; i < sCount; i++)
    {
        if (strcmp(sEntries[i].key, lower) == 0)
        {
            if (strcmp(sEntries[i].value, value) != 0)
            {
                snprintf(sEntries[i].value, sizeof(sEntries[i].value), "%s", value);
                sChanged[i] = true;
            }
            return;
        }
    }

    if (sCount == kMaxEntries)
    {
        printf("tssm: config: no room to set '%s'\n", lower);
        return;
    }

    Entry* e = &sEntries[sCount];
    snprintf(e->key, sizeof(e->key), "%s", lower);
    snprintf(e->value, sizeof(e->value), "%s", value);
    sChanged[sCount] = true;
    sCount++;
}

namespace
{
    // Read-only: Player 2's own keys go to its overlay; any other change
    // lasts until the game closes.
    bool saveOverlay()
    {
        bool own = false;
        for (S32 i = 0; i < sCount; i++)
        {
            own = own || (sChanged[i] && isPlayer2Key(sEntries[i].key));
        }
        for (S32 i = 0; i < sRemovedCount; i++)
        {
            own = own || isPlayer2Key(sRemoved[i]);
        }
        bool ok = true;
        if (own)
        {
            iConfigEditFile* file = iConfigEditOpen(sOverlay);
            if (file == NULL)
            {
                file = iConfigEditNew();
            }
            ok = file != NULL;
            for (S32 i = 0; i < sCount && ok; i++)
            {
                char section[kMaxKey];
                char* name;
                if (sChanged[i] && isPlayer2Key(sEntries[i].key) &&
                    splitKey(sEntries[i].key, section, &name))
                {
                    ok = iConfigEditSet(file, section, name, sEntries[i].value);
                }
            }
            for (S32 i = 0; i < sRemovedCount && ok; i++)
            {
                char section[kMaxKey];
                char* name;
                if (isPlayer2Key(sRemoved[i]) && splitKey(sRemoved[i], section, &name))
                {
                    iConfigEditUnset(file, section, name);
                }
            }
            ok = ok && iConfigEditSave(file, sOverlay);
            if (file != NULL)
            {
                iConfigEditClose(file);
            }
            if (!ok)
            {
                printf("tssm: config: Player 2's settings could not be saved to %s\n", sOverlay);
            }
        }
        if (ok)
        {
            memset(sChanged, 0, sizeof(sChanged));
            sRemovedCount = 0;
        }
        return ok;
    }
} // namespace

bool iConfigReadOnly()
{
    iConfigLoad();
    return sReadOnly;
}

void iConfigTestReset()
{
    sLoaded = 0;
    sCount = 0;
    sTruncated = false;
    sRepeated = 0;
    sHavePath = 0;
    sPath[0] = '\0';
    sReadOnly = false;
    sOverlay[0] = '\0';
    memset(sChanged, 0, sizeof(sChanged));
    sRemovedCount = 0;
}

bool iConfigSave()
{
    iConfigLoad();

    if (sReadOnly)
    {
        return saveOverlay();
    }

    bool any = sRemovedCount > 0;
    for (S32 i = 0; i < sCount; i++)
    {
        any = any || sChanged[i];
    }
    if (!any)
    {
        return true;
    }
    if (!sHavePath)
    {
        return false;
    }

    iConfigEditFile* file = iConfigEditOpen(sPath);
    if (file == NULL)
    {
        printf("tssm: config: %s could not be read to save settings\n", sPath);
        return false;
    }

    bool ok = true;
    for (S32 i = 0; i < sCount && ok; i++)
    {
        if (!sChanged[i])
        {
            continue;
        }

        char section[kMaxKey];
        char* name;
        if (!splitKey(sEntries[i].key, section, &name))
        {
            continue;
        }

        ok = iConfigEditSet(file, section, name, sEntries[i].value);
    }

    for (S32 i = 0; i < sRemovedCount && ok; i++)
    {
        char section[kMaxKey];
        char* name;
        if (splitKey(sRemoved[i], section, &name))
        {
            iConfigEditUnset(file, section, name);
        }
    }

    ok = ok && iConfigEditSave(file, sPath);
    iConfigEditClose(file);

    if (ok)
    {
        memset(sChanged, 0, sizeof(sChanged));
        sRemovedCount = 0;
    }
    else
    {
        printf("tssm: config: settings could not be saved to %s\n", sPath);
    }
    return ok;
}

namespace
{
    // A value that cannot be read is reported once, not on every read: the
    // settings window reads its keys each frame it is drawn.
    bool firstReport(const char* key, const char* value)
    {
        static char sReported[16][kMaxKey + kMaxValue];
        static S32 sNext;

        char what[kMaxKey + kMaxValue];
        snprintf(what, sizeof(what), "%s=%s", key, value);
        for (S32 i = 0; i < 16; i++)
        {
            if (strcmp(sReported[i], what) == 0)
            {
                return false;
            }
        }
        snprintf(sReported[sNext], sizeof(sReported[sNext]), "%s", what);
        sNext = (sNext + 1) % 16;
        return true;
    }
} // namespace

S32 iConfigGetBool(const char* key, S32 def)
{
    iConfigLoad();

    const char* v = valueOf(key);
    if (v == NULL)
    {
        return def;
    }

    static const char* const kTrue[] = { "1", "true", "yes", "on" };
    static const char* const kFalse[] = { "0", "false", "no", "off" };

    for (size_t i = 0; i < sizeof(kTrue) / sizeof(kTrue[0]); i++)
    {
        if (iHostStrCaseCmp(v, kTrue[i]) == 0)
        {
            return TRUE;
        }
    }

    for (size_t i = 0; i < sizeof(kFalse) / sizeof(kFalse[0]); i++)
    {
        if (iHostStrCaseCmp(v, kFalse[i]) == 0)
        {
            return FALSE;
        }
    }

    if (firstReport(key, v))
    {
        printf("tssm: config: %s is '%s', not on or off; using the default\n", key, v);
    }
    return def;
}

S32 iConfigGetInt(const char* key, S32 def)
{
    iConfigLoad();

    const char* v = valueOf(key);
    if (v == NULL)
    {
        return def;
    }

    char* end = NULL;
    long parsed = strtol(v, &end, 10);
    if (end == v || (end != NULL && *end != '\0'))
    {
        if (firstReport(key, v))
        {
            printf("tssm: config: %s is '%s', not a whole number; using the default\n", key, v);
        }
        return def;
    }

    return (S32)parsed;
}

F32 iConfigGetFloat(const char* key, F32 def)
{
    iConfigLoad();

    const char* v = valueOf(key);
    if (v == NULL)
    {
        return def;
    }

    char* end = NULL;
    double parsed = strtod(v, &end);
    if (end == v || (end != NULL && *end != '\0'))
    {
        if (firstReport(key, v))
        {
            printf("tssm: config: %s is '%s', not a number; using the default\n", key, v);
        }
        return def;
    }

    return (F32)parsed;
}

const char* iConfigGetString(const char* key, const char* def)
{
    iConfigLoad();

    const char* v = valueOf(key);
    return v != NULL ? v : def;
}

bool iConfigRetireDefault(const char* section, const char* name, const char* oldComment,
                          const char* oldValue)
{
    iConfigLoad();
    char key[kMaxKey];
    snprintf(key, sizeof(key), "%s.%s", section, name);
    lowerInPlace(key);
    const iConfigSetting* setting = iConfigTableFind(key);
    if (!sHavePath || setting == NULL)
    {
        return false;
    }

    FILE* f = fopen(sPath, "rb");
    if (f == NULL)
    {
        return false;
    }
    static char text[65536];
    const size_t n = fread(text, 1, sizeof(text) - 1, f);
    const bool whole = feof(f) != 0;
    fclose(f);
    if (!whole)
    {
        return false;
    }
    text[n] = '\0';

    // The old comment's first line, then comment lines, then the setting at
    // the old value: what the older build wrote, untouched since.
    char* start = strstr(text, oldComment);
    if (start == NULL || (start != text && start[-1] != '\n'))
    {
        return false;
    }
    char* line = start;
    while (*line == ';')
    {
        char* nl = strchr(line, '\n');
        if (nl == NULL)
        {
            return false;
        }
        line = nl + 1;
    }
    char* end = strchr(line, '\n');
    end = end != NULL ? end + 1 : line + strlen(line);
    char want[kMaxKey + kMaxValue];
    char have[kMaxKey + kMaxValue];
    snprintf(want, sizeof(want), "%s=%s", name, oldValue);
    size_t h = 0;
    for (const char* p = line; p < end && h < sizeof(have) - 1; p++)
    {
        if (*p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
        {
            have[h++] = *p;
        }
    }
    have[h] = '\0';
    if (iHostStrCaseCmp(have, want) != 0)
    {
        return false;
    }

    char temp[sizeof(sPath) + 8];
    snprintf(temp, sizeof(temp), "%s.new", sPath);
    FILE* out = fopen(temp, "wb");
    if (out == NULL)
    {
        return false;
    }
    fwrite(text, 1, (size_t)(start - text), out);
    fprintf(out, "; %s\n%s = %s\n", setting->comment, setting->name, setting->value);
    fwrite(end, 1, strlen(end), out);
    const bool wrote = fflush(out) == 0;
    fclose(out);
    if (!wrote || !iHostRenameReplace(temp, sPath))
    {
        remove(temp);
        return false;
    }

    for (S32 i = 0; i < sCount; i++)
    {
        if (strcmp(sEntries[i].key, key) == 0)
        {
            snprintf(sEntries[i].value, sizeof(sEntries[i].value), "%s", setting->value);
        }
    }
    printf("tssm: config: %s's %s = %s was an older build's default; it is now %s, the default "
           "(written to the file with the new comment; set it back by hand to keep %s)\n",
           sPath, key, oldValue, setting->value, oldValue);
    fflush(stdout);
    return true;
}

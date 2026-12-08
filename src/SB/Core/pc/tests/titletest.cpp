// tssm_titletest: the program's name on screen (iHost.h, iHostDisplayTitle),
// on its own: no game, no window.
//
//     tssm_titletest
//
// The program is "TSSM Dehydrated" until the player's game files are accepted
// and then "The SpongeBob SquarePants Movie: Dehydrated"; a builder's own name
// (TSSM_PC_TITLE) is shown as given, before and after. This build's own name
// is the one CMake passes, so a build with a name of its own checks that path
// through the stateful calls too. Exit code 0 when every check passed.

#include "iHost.h"

#include <stdio.h>
#include <string.h>

static int sChecks;
static int sFailures;

static void Check(bool ok, const char* what, const char* got)
{
    sChecks++;
    if (!ok)
    {
        sFailures++;
        printf("FAIL: %s (got \"%s\")\n", what, got != NULL ? got : "(null)");
    }
}

static void Is(const char* got, const char* want, const char* what)
{
    Check(got != NULL && strcmp(got, want) == 0, what, got);
}

int main()
{
    // The names themselves: the build-time one without the game's title.
    Is(TSSM_DEFAULT_TITLE, "TSSM Dehydrated", "the default build-time name");
    Is(TSSM_LONG_TITLE, "The SpongeBob SquarePants Movie: Dehydrated", "the long name");

    // The default name, before and after.
    Is(iHostTitleFor("TSSM Dehydrated", false), "TSSM Dehydrated", "default name, files not accepted");
    Is(iHostTitleFor("TSSM Dehydrated", true), TSSM_LONG_TITLE, "default name, files accepted");
    Is(iHostTitleFor(NULL, false), "TSSM Dehydrated", "no name: the default, not accepted");
    Is(iHostTitleFor("", true), TSSM_LONG_TITLE, "empty name: the default, accepted");

    // A builder's own name: as given, always.
    Is(iHostTitleFor("My Build", false), "My Build", "own name, files not accepted");
    Is(iHostTitleFor("My Build", true), "My Build", "own name, files accepted");
    Is(iHostTitleFor("TSSM Dehydrated (my copy)", true), "TSSM Dehydrated (my copy)",
       "own name starting with the default, accepted");

    // The stateful calls, with this build's name (TSSM_GAME_TITLE).
    const bool ownName = strcmp(TSSM_GAME_TITLE, TSSM_DEFAULT_TITLE) != 0;
    Check(!iHostGameFilesAccepted(), "the files start not accepted", iHostDisplayTitle());
    Is(iHostDisplayTitle(), TSSM_GAME_TITLE, "before the files are accepted: the build-time name");

    const bool changed = iHostSetGameFilesAccepted(true);
    Check(changed == !ownName, "accepting the files changes the name (default name only)",
          iHostDisplayTitle());
    Check(iHostGameFilesAccepted(), "the files are accepted", iHostDisplayTitle());
    Is(iHostDisplayTitle(), ownName ? TSSM_GAME_TITLE : TSSM_LONG_TITLE,
       "after the files are accepted: the long name (default name only)");
    Check(!iHostSetGameFilesAccepted(true), "accepting again changes nothing", iHostDisplayTitle());

    // The launcher's folder no longer good: back to the build-time name.
    const bool back = iHostSetGameFilesAccepted(false);
    Check(back == !ownName, "the files no longer accepted changes the name back (default name only)",
          iHostDisplayTitle());
    Is(iHostDisplayTitle(), TSSM_GAME_TITLE, "files no longer accepted: the build-time name");

    // The About tab's notice names the game only once the files are accepted.
    Check(strstr(iHostDisclaimerFor(false), "SpongeBob") == NULL,
          "the About tab's notice before the files are accepted: no game title", iHostDisclaimerFor(false));
    Check(strstr(iHostDisclaimerFor(true), "The SpongeBob SquarePants Movie") != NULL,
          "the About tab's notice after the files are accepted: the game's title", iHostDisclaimerFor(true));
    Is(iHostDisclaimer(), iHostDisclaimerFor(false), "the About tab's notice now (files no longer accepted)");

    printf("tssm_titletest (build name \"%s\"): %d checks, %d failed\n", TSSM_GAME_TITLE, sChecks,
           sFailures);
    return sFailures == 0 ? 0 : 1;
}

#include "demo_lrc.h"

#include <string.h>

/* Original Sorane text for the fictional Last Train, Slowly demo track. */
static const char last_train_lrc[] =
    "[ti:Last Train, Slowly]\n"
    "[00:02.00]The platform hums\n"
    "[00:06.00]Lamps drift past\n"
    "[00:12.50]Night folds into dawn\n";

static const char invalid_lrc[] = "[00:68.00]Invalid fixture\n";

sorane_lrc_status sorane_demo_lrc_open(const char *track_id,
                                      sorane_lrc_document **out_document)
{
    if (track_id != NULL) {
        if (strcmp(track_id, "track_last_train") == 0)
            return sorane_lrc_parse(last_train_lrc, sizeof(last_train_lrc) - 1u,
                                    out_document);
        if (strcmp(track_id, "track_blue_distance") == 0)
            return sorane_lrc_parse("", 0u, out_document);
        if (strcmp(track_id, "track_paper_satellites") == 0)
            return sorane_lrc_parse(invalid_lrc, sizeof(invalid_lrc) - 1u,
                                    out_document);
    }
    return sorane_lrc_parse(NULL, 0u, out_document);
}

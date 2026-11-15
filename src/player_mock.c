#include "player_mock.h"

#include <stdlib.h>
#include <string.h>

#include "demo_library.h"

typedef struct {
    size_t current_index;
    uint32_t position_ms;
    uint32_t duration_ms;
    uint32_t revision;
    uint8_t volume_percent;
    bool playing;
} mock_player_t;

static const sorane_demo_track_t *track_at(size_t index)
{
    return sorane_demo_track_at(index);
}

static size_t queue_count(void)
{
    return sorane_demo_count(SORANE_DEMO_TRACKS);
}

static uint32_t track_duration(const sorane_demo_track_t *track)
{
    /* Keep the model usable if an incomplete fixture omits a duration. */
    return track != NULL && track->duration_ms != 0 ? track->duration_ms : 180000u;
}

static void copy_text(char *out, size_t capacity, const char *text)
{
    if(capacity == 0) return;
    size_t copied = 0;
    const unsigned char *input = (const unsigned char *)text;
    while(input != NULL && input[copied] != '\0') {
        const unsigned char lead = input[copied];
        size_t length;
        if(lead <= 0x7fu) length = 1u;
        else if(lead >= 0xc2u && lead <= 0xdfu) length = 2u;
        else if(lead >= 0xe0u && lead <= 0xefu) length = 3u;
        else if(lead >= 0xf0u && lead <= 0xf4u) length = 4u;
        else break;

        bool valid = true;
        for(size_t j = 1u; j < length; ++j) {
            const unsigned char byte = input[copied + j];
            if(byte == '\0' || byte < 0x80u || byte > 0xbfu) {
                valid = false;
                break;
            }
        }
        if(!valid) break;

        const unsigned char second = input[copied + 1u];
        if((lead == 0xe0u && second < 0xa0u) ||
           (lead == 0xedu && second > 0x9fu) ||
           (lead == 0xf0u && second < 0x90u) ||
           (lead == 0xf4u && second > 0x8fu)) break;
        if(length > capacity - copied - 1u) break;

        memcpy(out + copied, input + copied, length);
        copied += length;
    }
    out[copied] = '\0';
}

static bool make_track_info(const sorane_demo_track_t *track,
                            sorane_player_track_info_t *out)
{
    if(track == NULL || track->id == NULL || out == NULL ||
       strlen(track->id) >= sizeof(out->id)) return false;
    memset(out, 0, sizeof(*out));
    copy_text(out->id, sizeof(out->id), track->id);
    copy_text(out->title, sizeof(out->title), track->title);
    copy_text(out->artist, sizeof(out->artist), track->artist);
    copy_text(out->album, sizeof(out->album), track->album);
    out->duration_ms = track_duration(track);
    out->artwork_seed = track->artwork_seed;
    return true;
}

static void select_index(mock_player_t *mock, size_t index, bool reset_position)
{
    mock->current_index = index;
    const sorane_demo_track_t *track = track_at(index);
    mock->duration_ms = track_duration(track);
    if(reset_position) mock->position_ms = 0;
}

static bool mock_snapshot(void *context, sorane_player_snapshot_t *out)
{
    mock_player_t *mock = context;
    if(mock == NULL || out == NULL) return false;
    const size_t count = queue_count();
    const sorane_demo_track_t *track = mock->current_index < count
        ? track_at(mock->current_index) : NULL;
    if(track == NULL || track->id == NULL) return false;

    memset(out, 0, sizeof(*out));
    sorane_player_track_info_t info;
    if(!make_track_info(track, &info)) return false;
    memcpy(out->current_track_id, info.id, sizeof(out->current_track_id));
    memcpy(out->current_title, info.title, sizeof(out->current_title));
    memcpy(out->current_artist, info.artist, sizeof(out->current_artist));
    memcpy(out->current_album, info.album, sizeof(out->current_album));
    out->current_artwork_seed = info.artwork_seed;
    out->position_ms = mock->position_ms;
    out->duration_ms = mock->duration_ms;
    out->capabilities = SORANE_PLAYER_CAP_PROGRESS |
                        SORANE_PLAYER_CAP_SEEK |
                        SORANE_PLAYER_CAP_VOLUME |
                        SORANE_PLAYER_CAP_READ_ONLY_QUEUE;
    out->revision = mock->revision;
    out->current_index = mock->current_index;
    out->queue_count = count;
    out->volume_percent = mock->volume_percent;
    out->playing = mock->playing;
    return true;
}

static bool mock_play(void *context)
{
    mock_player_t *mock = context;
    if(mock == NULL || mock->playing) return mock != NULL;
    mock->playing = true;
    mock->revision++;
    return true;
}

static bool mock_pause(void *context)
{
    mock_player_t *mock = context;
    if(mock == NULL || !mock->playing) return mock != NULL;
    mock->playing = false;
    mock->revision++;
    return true;
}

static bool mock_previous(void *context)
{
    mock_player_t *mock = context;
    if(mock == NULL) return false;
    if(mock->position_ms > 3000u || mock->current_index == 0) {
        mock->position_ms = 0;
    }
    else {
        select_index(mock, mock->current_index - 1, true);
    }
    mock->revision++;
    return true;
}

static bool mock_next(void *context)
{
    mock_player_t *mock = context;
    if(mock == NULL) return false;
    const size_t count = queue_count();
    if(mock->current_index + 1 < count) {
        select_index(mock, mock->current_index + 1, true);
        mock->playing = true;
        mock->revision++;
    }
    return true;
}

static bool mock_seek(void *context, uint32_t position_ms)
{
    mock_player_t *mock = context;
    if(mock == NULL) return false;
    if(position_ms > mock->duration_ms) position_ms = mock->duration_ms;
    if(position_ms != mock->position_ms) {
        mock->position_ms = position_ms;
        mock->revision++;
    }
    return true;
}

static bool mock_set_volume(void *context, uint8_t volume_percent)
{
    mock_player_t *mock = context;
    if(mock == NULL) return false;
    if(volume_percent > 100) volume_percent = 100;
    if(mock->volume_percent != volume_percent) {
        mock->volume_percent = volume_percent;
        mock->revision++;
    }
    return true;
}

static bool mock_select_track(void *context, const char *track_id)
{
    mock_player_t *mock = context;
    if(mock == NULL || track_id == NULL) return false;
    const size_t count = queue_count();
    for(size_t i = 0; i < count; ++i) {
        const sorane_demo_track_t *track = track_at(i);
        if(track != NULL && track->id != NULL && strcmp(track->id, track_id) == 0) {
            if(mock->current_index != i || mock->position_ms != 0 || !mock->playing) {
                select_index(mock, i, true);
                mock->playing = true;
                mock->revision++;
            }
            return true;
        }
    }
    return false;
}

static bool mock_queue_track(void *context, size_t index,
                             sorane_player_track_info_t *out)
{
    if(context == NULL || out == NULL) return false;
    return make_track_info(track_at(index), out);
}

static void mock_advance_time(void *context, uint32_t elapsed_ms)
{
    mock_player_t *mock = context;
    if(mock == NULL || !mock->playing || elapsed_ms == 0) return;

    uint32_t remaining = elapsed_ms;
    const size_t count = queue_count();
    while(remaining > 0 && mock->playing) {
        uint32_t time_left = mock->duration_ms - mock->position_ms;
        if(remaining < time_left) {
            mock->position_ms += remaining;
            remaining = 0;
        }
        else {
            remaining -= time_left;
            if(mock->current_index + 1 < count) {
                select_index(mock, mock->current_index + 1, true);
            }
            else {
                mock->position_ms = mock->duration_ms;
                mock->playing = false;
            }
        }
    }
    mock->revision++;
}

static void mock_destroy(void *context)
{
    free(context);
}

static const sorane_player_ops_t mock_ops = {
    .snapshot = mock_snapshot,
    .play = mock_play,
    .pause = mock_pause,
    .previous = mock_previous,
    .next = mock_next,
    .seek = mock_seek,
    .set_volume = mock_set_volume,
    .select_track = mock_select_track,
    .queue_track = mock_queue_track,
    .advance_mock_time = mock_advance_time,
    .destroy = mock_destroy
};

bool sorane_mock_player_init(sorane_player_t *player)
{
    if(player == NULL || queue_count() == 0) return false;
    mock_player_t *mock = calloc(1, sizeof(*mock));
    if(mock == NULL) return false;
    mock->volume_percent = 65;
    mock->playing = true;
    mock->revision = 1;
    select_index(mock, 0, true);
    if(track_at(0) == NULL) {
        free(mock);
        return false;
    }
    player->ops = &mock_ops;
    player->context = mock;
    return true;
}

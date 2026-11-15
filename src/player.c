#include "player.h"

#include <string.h>

static bool valid(const sorane_player_t *player)
{
    return player != NULL && player->ops != NULL && player->context != NULL;
}

bool sorane_player_snapshot(const sorane_player_t *player,
                            sorane_player_snapshot_t *out)
{
    return valid(player) && out != NULL && player->ops->snapshot != NULL &&
           player->ops->snapshot(player->context, out);
}

bool sorane_player_play(sorane_player_t *player)
{
    return valid(player) && player->ops->play != NULL &&
           player->ops->play(player->context);
}

bool sorane_player_pause(sorane_player_t *player)
{
    return valid(player) && player->ops->pause != NULL &&
           player->ops->pause(player->context);
}

bool sorane_player_toggle(sorane_player_t *player)
{
    sorane_player_snapshot_t state;
    if(!sorane_player_snapshot(player, &state)) return false;
    return state.playing ? sorane_player_pause(player) : sorane_player_play(player);
}

bool sorane_player_previous(sorane_player_t *player)
{
    return valid(player) && player->ops->previous != NULL &&
           player->ops->previous(player->context);
}

bool sorane_player_next(sorane_player_t *player)
{
    return valid(player) && player->ops->next != NULL &&
           player->ops->next(player->context);
}

bool sorane_player_seek(sorane_player_t *player, uint32_t position_ms)
{
    return valid(player) && player->ops->seek != NULL &&
           player->ops->seek(player->context, position_ms);
}

bool sorane_player_set_volume(sorane_player_t *player, uint8_t volume_percent)
{
    if(volume_percent > 100) volume_percent = 100;
    return valid(player) && player->ops->set_volume != NULL &&
           player->ops->set_volume(player->context, volume_percent);
}

bool sorane_player_select_track(sorane_player_t *player, const char *track_id)
{
    return valid(player) && player->ops->select_track != NULL && track_id != NULL &&
           player->ops->select_track(player->context, track_id);
}

bool sorane_player_queue_track(const sorane_player_t *player, size_t index,
                               sorane_player_track_info_t *out)
{
    if(out != NULL) memset(out, 0, sizeof(*out));
    return valid(player) && player->ops->queue_track != NULL && out != NULL &&
           player->ops->queue_track(player->context, index, out);
}

void sorane_player_advance_mock_time(sorane_player_t *player, uint32_t elapsed_ms)
{
    if(valid(player) && player->ops->advance_mock_time != NULL) {
        player->ops->advance_mock_time(player->context, elapsed_ms);
    }
}

void sorane_player_deinit(sorane_player_t *player)
{
    if(player == NULL) return;
    if(valid(player) && player->ops->destroy != NULL) {
        player->ops->destroy(player->context);
    }
    memset(player, 0, sizeof(*player));
}

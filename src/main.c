#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "player.h"
#include "player_mock.h"
#include "platform/platform.h"
#include "ui.h"

int main(int argc, char **argv)
{
    bool smoke = argc == 2 && strcmp(argv[1], "--smoke") == 0;
    if(argc > 1 && !smoke) {
        fprintf(stderr, "Usage: %s [--smoke]\n", argv[0]);
        return 2;
    }

    sorane_platform_t platform = { 0 };
    if(!sorane_platform_init(&platform)) {
        fprintf(stderr, "Failed to initialize host platform\n");
        return 1;
    }

    sorane_player_t player = { 0 };
    if(!sorane_mock_player_init(&player)) {
        fprintf(stderr, "Failed to initialize demo player\n");
        sorane_platform_deinit(&platform);
        return 1;
    }
    sorane_ui_init(&player);

    if(smoke) {
        for(int i = 0; i < 5; ++i) {
            if(!sorane_platform_pump(&platform)) break;
        }
        sorane_platform_deinit(&platform);
        sorane_player_deinit(&player);
        return 0;
    }

    while(sorane_platform_pump(&platform)) { }

    sorane_platform_deinit(&platform);
    sorane_player_deinit(&player);
    return 0;
}

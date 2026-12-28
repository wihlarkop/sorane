/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "messages.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
	char b[CM_JSON];
	cm_status s;
	cm_command c = { .kind = CM_LOAD, .request_id = 7, .time = 12.5, .content_id = "http://h/m/x", .content_type = "audio/flac",
			 .stream_type = "BUFFERED", .title = "A \"quoted\" title\n", .artist = "", .album = "" };

	assert(cm_encode(b, sizeof(b), &c));
	assert(strstr(b, "\"autoplay\":false") && strstr(b, "A \\\"quoted\\\" title\\u000a"));
	assert(!strcmp(cm_namespace(&c), "urn:x-cast:com.google.cast.media"));

	const char *ok = "{\"type\":\"MEDIA_STATUS\",\"requestId\":7,\"status\":[{\"mediaSessionId\":3,\"playerState\":\"PLAYING\","
			 "\"currentTime\":1.5,\"media\":{\"contentId\":\"http://h/m/x\"}}]}";
	assert(cm_parse(ok, strlen(ok), 7, &s) && s.media_count == 1 && s.media[0].media_session_id == 3);
	assert(!cm_parse(ok, strlen(ok), 8, &s)); /* not our request */
	const char *bad[] = { "", "{", "[]", "{\"type\":\"MEDIA_STATUS\",\"status\":{}}", "{\"type\":\"MEDIA_STATUS\",\"type\":\"x\"}",
			      "{\"type\":\"MEDIA_STATUS\",\"status\":[{\"mediaSessionId\":-1}]}",
			      "{\"type\":\"RECEIVER_STATUS\",\"status\":{\"applications\":[1,2,3,4,5]}}" };
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
		assert(!cm_parse(bad[i], strlen(bad[i]), 0, &s));
	static char deep[CM_JSON];
	strcpy(deep, "{\"type\":\"x\",\"a\":");
	for (int i = 0; i < 100; i++)
		strcat(deep, "[");
	for (int i = 0; i < 100; i++)
		strcat(deep, "]");
	strcat(deep, "}");
	assert(!cm_parse(deep, strlen(deep), 0, &s));
	assert(cm_encode_stop(b, sizeof(b), 2, "sess") && strstr(b, "\"sessionId\":\"sess\""));
	puts("test_messages: ok");
	return 0;
}

#ifndef SORANE_DEMO_LRC_H
#define SORANE_DEMO_LRC_H

#include "lrc.h"

/* Host fixture only. The caller owns the returned parser document. A track
 * without LRC data returns UNAVAILABLE so it can use the existing demo lyrics. */
sorane_lrc_status sorane_demo_lrc_open(const char *track_id,
                                      sorane_lrc_document **out_document);

#define SORANE_DEMO_LRC_LINE_CAP 48u

#endif

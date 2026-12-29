/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sorane/theme.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define THEME_FILE_MAX 4096

struct field { const char *name; size_t offset; int kind; };
#define COLOR(name) { #name, offsetof(struct sor_theme_tokens, name), 0 }
#define NUMBER(name) { #name, offsetof(struct sor_theme_tokens, name), 1 }
#define BOOLEAN(name) { #name, offsetof(struct sor_theme_tokens, name), 2 }
static const struct field fields[] = {
 COLOR(bg), COLOR(bg_grad_top), COLOR(surface), COLOR(surface_alt), COLOR(border),
 COLOR(text_primary), COLOR(text_muted), COLOR(text_faint), COLOR(accent),
 COLOR(accent_soft), COLOR(on_accent), COLOR(danger), COLOR(warning), COLOR(ok),
 BOOLEAN(is_dark), BOOLEAN(allow_accent_override),
 NUMBER(radius_compact), NUMBER(radius_card), NUMBER(radius_pill), NUMBER(space_xs),
 NUMBER(space_sm), NUMBER(space_md), NUMBER(space_lg), NUMBER(space_xl),
 NUMBER(font_xs), NUMBER(font_sm), NUMBER(font_md), NUMBER(font_lg),
 NUMBER(font_title), NUMBER(font_clock), NUMBER(screen_w), NUMBER(screen_h),
 NUMBER(screen_cx), NUMBER(screen_cy), NUMBER(screen_radius), NUMBER(safe_margin),
 NUMBER(min_touch_px), NUMBER(ring_radius), NUMBER(ring_stroke),
 NUMBER(ring_start_deg), NUMBER(ring_end_deg)
};

static bool fail(char *err, size_t len, const char *reason)
{
 if (err && len) snprintf(err, len, "%s", reason);
 return false;
}

static char *trim(char *s)
{
 char *end;
 while (isspace((unsigned char)*s)) s++;
 end = s + strlen(s);
 while (end > s && isspace((unsigned char)end[-1])) *--end = '\0';
 return s;
}

bool sor_theme_file_load(const char *path, struct sor_theme_tokens *out,
                         char *err, size_t errlen)
{
 char data[THEME_FILE_MAX + 2], *line, *next;
 const struct sor_theme_tokens *preset;
 struct sor_theme_tokens result;
 FILE *file;
 size_t n;
 if (err && errlen) err[0] = '\0';
 if (!path || !out) return fail(err, errlen, "invalid argument");
 preset = sor_theme_preset_find("discfw-dark");
 if (!preset) return fail(err, errlen, "default preset unavailable");
 file = fopen(path, "rb");
 if (!file) return fail(err, errlen, "cannot open theme file");
 n = fread(data, 1, sizeof(data), file);
 if (ferror(file)) { fclose(file); return fail(err, errlen, "cannot read theme file"); }
 fclose(file);
 if (n > THEME_FILE_MAX) return fail(err, errlen, "theme file exceeds 4 KB");
 if (memchr(data, '\0', n)) return fail(err, errlen, "theme file contains NUL");
 data[n] = '\0';
 result = *preset;
 for (line = data; line; line = next) {
  char *eq, *key, *value, *end;
  size_t i;
  next = strchr(line, '\n');
  if (next) *next++ = '\0';
  key = trim(line);
  if (!*key || *key == '#') continue;
  eq = strchr(key, '=');
  if (!eq) return fail(err, errlen, "expected key=value");
  *eq = '\0'; value = trim(eq + 1); key = trim(key);
  for (i = 0; i < sizeof(fields)/sizeof(fields[0]); i++)
   if (!strcmp(key, fields[i].name)) break;
  if (i == sizeof(fields)/sizeof(fields[0])) return fail(err, errlen, "unknown theme key");
  if (fields[i].kind == 0) {
   unsigned long color;
   size_t j;
   if (strlen(value) != 7 || value[0] != '#') return fail(err, errlen, "invalid color");
   for (j = 1; j < 7; j++) if (!isxdigit((unsigned char)value[j])) return fail(err, errlen, "invalid color");
   color = strtoul(value + 1, NULL, 16);
   *(uint32_t *)((char *)&result + fields[i].offset) = (uint32_t)color;
  } else if (fields[i].kind == 1) {
   long number;
   errno = 0; number = strtol(value, &end, 10);
   if (!*value || *end || errno == ERANGE || number < INT_MIN || number > INT_MAX)
    return fail(err, errlen, "invalid integer");
   *(int *)((char *)&result + fields[i].offset) = (int)number;
  } else {
   bool value_bool;
   if (!strcmp(value, "true")) value_bool = true;
   else if (!strcmp(value, "false")) value_bool = false;
   else return fail(err, errlen, "invalid boolean");
   *(bool *)((char *)&result + fields[i].offset) = value_bool;
  }
 }
 {
  uint32_t texts[] = { result.text_primary, result.text_muted, result.text_faint };
  uint32_t backgrounds[] = { result.bg, result.bg_grad_top, result.surface, result.surface_alt };
  for (size_t i = 0; i < sizeof(texts)/sizeof(texts[0]); i++)
   for (size_t j = 0; j < sizeof(backgrounds)/sizeof(backgrounds[0]); j++)
    if (sor_color_contrast(texts[i], backgrounds[j]) < 4.5)
     return fail(err, errlen, "text/background contrast below 4.5:1");
  if (sor_color_contrast(result.on_accent, result.accent) < 4.5)
   return fail(err, errlen, "on_accent/accent contrast below 4.5:1");
 }
 *out = result;
 return true;
}

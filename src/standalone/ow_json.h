#ifndef OW_JSON_H
#define OW_JSON_H

/* OpenOutwars: just enough JSON for the session's state and for what goes through the lobby. */

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Writing into a buffer. What does not fit any more is left out, and .overflow says so. */
typedef struct ow_json_out {
    char  *buf;
    size_t cap, pos;
    int    overflow;
} ow_json_out;

void ow_json_begin(ow_json_out *w, char *buf, size_t cap);
void ow_json_raw(ow_json_out *w, const char *text);
void ow_json_int(ow_json_out *w, long value);
void ow_json_str(ow_json_out *w, const char *text); /* with its quotes */

/* Reading. All of these take a text that ends with a zero. */
const char *ow_json_space(const char *p); /* the first thing that is not white */
const char *ow_json_skip(const char *p);  /* behind a value */
int         ow_json_text(const char *p, char *out, size_t cap); /* what a string says */
const char *ow_json_find(const char *object, const char *key);  /* the value, or NULL */
/* The value as it is written, with its quotes or brackets. Returns 0 if it is not there or too long. */
int         ow_json_copy(const char *object, const char *key, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_JSON_H */

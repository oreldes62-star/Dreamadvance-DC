#ifndef _UTILS_H_
#define _UTILS_H_

/* Case-insensitive compares (newlib only has strcasecmp/strncasecmp).
   Implemented in C, so give them C linkage for the C++ callers. */
#ifdef __cplusplus
extern "C" {
#endif

int stricmp(const char *a, const char *b);
int strnicmp(const char *s1, const char *s2, unsigned int len);

#ifdef __cplusplus
}
#endif

#endif

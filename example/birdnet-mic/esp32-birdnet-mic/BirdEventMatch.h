#pragma once
#include <string.h>

inline bool birdDetectionEvent(const char* event,const char* type,bool hasId) {
    return !strcmp(event,"detection") || !strcmp(type,"detection") ||
           !strcmp(type,"new_detection") || (!*event && !*type && hasId);
}
inline bool birdSourceMatches(const char* actual,const char* url,const char* sourceId) {
    return !strcmp(actual,url)||!strcmp(actual,sourceId);
}

#pragma once
#include <stddef.h>
#include <string.h>

// Incremental SSE framing, independent of network read boundaries. Oversized
// events are dropped in full, never interpreted as partial detection JSON.
class BirdEventStream {
public:
    char event[40]={}, data[4096]={};
    void reset() { used=length=0;discard=false;event[0]=data[0]=0; }
    bool feed(char c) {
        if(c=='\r')return false;
        if(c!='\n') {
            if(used+1<sizeof(line))line[used++]=c;
            else discard=true;
            return false;
        }
        line[used]=0;
        if(!used) { const bool ready=!discard&&length>0;if(!ready)reset();return ready; }
        if(!discard && !strncmp(line,"event:",6)) {
            const char* p=line+6;if(*p==' ')++p;
            if(strlen(p)>=sizeof(event))discard=true;
            else strcpy(event,p);
        } else if(!discard && !strncmp(line,"data:",5)) {
            const char* p=line+5;if(*p==' ')++p;
            const size_t n=strlen(p);
            if(length+n+2>sizeof(data))discard=true;
            else {if(length)data[length++]='\n';memcpy(data+length,p,n+1);length+=n;}
        }
        used=0;
        // A blank line after comments/discard must reset the frame too.
        return false;
    }
private:
    char line[4096]={};
    size_t used=0,length=0;
    bool discard=false;
};

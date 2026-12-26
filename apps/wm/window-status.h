#ifndef MOTHERSHIP_WINDOW_STATUS_H
#define MOTHERSHIP_WINDOW_STATUS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// What a window frame says after the app name.

// Terminal programs prefix their title with an animated Braille spinner or a
// dingbat. The frame is ambient, so it shows the words only.
static inline const char *window_status_words(const char *title) {
	const unsigned char *p=(const unsigned char *)(title?title:"");
	for(;;) {
		if(*p==' ') p++;
		else if(p[0]==0xe2 && ((p[1]>=0xa0 && p[1]<=0xa3) || (p[1]>=0x9c && p[1]<=0x9e)) && p[2]) p+=3;
		else return (const char *)p;
	}
}

static const char *const window_status_joints[]={" - "," \xe2\x80\x93 "," \xe2\x80\x94 "," \xc2\xb7 "," | "};

// Where a title ends in " - Brave" for an app named "Brave Web Browser": the
// start of its joint, with the short name in *tail; or NULL.
static inline const char *window_status_short_name(const char *name,const char *words,const char **tail) {
	const char *joint=NULL;
	for(size_t i=0;i<sizeof window_status_joints/sizeof *window_status_joints;i++)
		for(const char *at=words;(at=strstr(at,window_status_joints[i]));at++)
			if(!joint || at>joint) {joint=at;*tail=at+strlen(window_status_joints[i]);}
	if(!joint || !name || !**tail) return NULL;
	const size_t n=strlen(*tail);
	return strncmp(name,*tail,n)==0 && (!name[n] || name[n]==' ')?joint:NULL;
}

// The title that follows name, copied to out without a trailing " - name".
// False when it would repeat the name or the frame already shows the title.
static inline bool window_status_title(const char *name,const char *title,char *out,size_t size) {
	if(!name || !*name || !size) return false;
	const char *words=window_status_words(title);
	size_t length=strlen(words);
	const size_t tail=strlen(name);
	if(length>tail && strcmp(words+length-tail,name)==0) {
		for(size_t i=0;i<sizeof window_status_joints/sizeof *window_status_joints;i++) {
			const size_t j=strlen(window_status_joints[i]);
			if(length<=tail+j || memcmp(words+length-tail-j,window_status_joints[i],j)!=0) continue;
			length-=tail+j;
			break;
		}
	}
	const char *brief,*joint=length==strlen(words)?window_status_short_name(name,words,&brief):NULL;
	if(joint) length=(size_t)(joint-words);
	if(!length || (length==tail && memcmp(words,name,tail)==0)) return false;
	if(length>=size) {
		// Cut on a character boundary; the frame ellipsizes far earlier.
		length=size-1;
		while(length && ((unsigned char)words[length]&0xc0)==0x80) length--;
	}
	memcpy(out,words,length);
	out[length]='\0';
	return length>0;
}

static inline void window_status_hung(int64_t ms,char *out,size_t size) {
	const long long s=ms/1000;
	if(s<60) snprintf(out,size,"Not responding %lld s",s);
	else snprintf(out,size,"Not responding %lld min",s/60);
}

#endif

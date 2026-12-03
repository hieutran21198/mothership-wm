#ifndef MOTHERSHIP_NIGHT_WATCH_H
#define MOTHERSHIP_NIGHT_WATCH_H
#include <math.h>
#include <stddef.h>
#include <stdint.h>

// Night watch: a whitepoint for a colour temperature, applied as each
// output's gamma table. 6500 K is the identity; warmer temperatures keep
// red and lower green, then blue.
enum { NIGHT_WATCH_MIN_K=3400, NIGHT_WATCH_MAX_K=6500 };

static inline double night_watch_channel(double kelvin,int channel) {
	double t=kelvin/100.,v;
	if(channel==0) v=t<=66?255:329.698727446*pow(t-60,-0.1332047592);
	else if(channel==1) v=t<=66?99.4708025861*log(t)-161.1195681661:288.1221695283*pow(t-60,-0.0755148492);
	else v=t>=66?255:t<=19?0:138.5177312231*log(t-10)-305.0447927307;
	return v<0?0:v>255?255:v;
}

// Channel multipliers in [0,1], normalised so that 6500 K is exactly 1.
static inline void night_watch_white(double kelvin,double rgb[3]) {
	if(kelvin<NIGHT_WATCH_MIN_K) kelvin=NIGHT_WATCH_MIN_K;
	if(kelvin>=NIGHT_WATCH_MAX_K) {rgb[0]=rgb[1]=rgb[2]=1;return;}
	for(int c=0;c<3;c++) {
		double v=night_watch_channel(kelvin,c)/night_watch_channel(NIGHT_WATCH_MAX_K,c);
		rgb[c]=v>1?1:v;
	}
}

// Fill three ramps of n entries (n >= 2).
static inline void night_watch_fill(double kelvin,size_t n,uint16_t *r,uint16_t *g,uint16_t *b) {
	double w[3];
	night_watch_white(kelvin,w);
	uint16_t *ramp[3]={r,g,b};
	for(size_t i=0;i<n;i++) for(int c=0;c<3;c++)
		ramp[c][i]=(uint16_t)lround(65535.*w[c]*(double)i/(double)(n-1));
}

// Temperature at time t of a ramp from `from` to `to` over ms (0: at once).
static inline double night_watch_ramp(double from,double to,double elapsed_ms,double ms) {
	if(ms<=0 || elapsed_ms>=ms) return to;
	if(elapsed_ms<=0) return from;
	double u=elapsed_ms/ms;
	u=u<.5?2*u*u:1-pow(-2*u+2,2)/2;
	return from+(to-from)*u;
}
#endif

#include "../night-watch.h"
#include <stdio.h>
#include <stdlib.h>

static int failures;
static void expect(int ok,const char *what) {
	if(!ok) {fprintf(stderr,"FAIL: %s\n",what);failures++;}
}

int main(void) {
	double w[3];
	night_watch_white(6500,w);
	expect(w[0]==1 && w[1]==1 && w[2]==1,"6500 K is the identity");
	night_watch_white(9000,w);
	expect(w[0]==1 && w[1]==1 && w[2]==1,"temperatures above 6500 K clamp to the identity");
	night_watch_white(4200,w);
	expect(w[0]>.99,"4200 K keeps red");
	expect(w[1]<.95 && w[1]>.6,"4200 K lowers green");
	expect(w[2]<w[1],"4200 K lowers blue more than green");
	double prev[3]={1,1,1};
	for(int k=6400;k>=NIGHT_WATCH_MIN_K;k-=100) {
		night_watch_white(k,w);
		expect(w[1]<=prev[1]+1e-9 && w[2]<=prev[2]+1e-9,"warmer never raises green or blue");
		prev[0]=w[0];prev[1]=w[1];prev[2]=w[2];
	}
	night_watch_white(1000,w);
	double floor[3];night_watch_white(NIGHT_WATCH_MIN_K,floor);
	expect(w[2]==floor[2],"temperatures below 3400 K clamp to 3400 K");

	uint16_t r[256],g[256],b[256];
	night_watch_fill(6500,256,r,g,b);
	expect(r[0]==0 && r[255]==65535 && g[128]==(uint16_t)lround(65535.*128/255) && b[255]==65535,"identity ramps");
	night_watch_fill(3400,256,r,g,b);
	expect(r[255]==65535 && g[255]<65535 && b[255]<g[255],"warm ramps scale green and blue");
	for(int i=1;i<256;i++) expect(r[i]>=r[i-1] && g[i]>=g[i-1] && b[i]>=b[i-1],"ramps are monotonic");

	expect(night_watch_ramp(6500,4200,0,3000)==6500,"a ramp starts at its origin");
	expect(night_watch_ramp(6500,4200,3000,3000)==4200,"a ramp ends at its target");
	expect(night_watch_ramp(6500,4200,10,0)==4200,"zero ms applies at once");
	double mid=night_watch_ramp(6500,4200,1500,3000);
	expect(mid<6500 && mid>4200 && fabs(mid-5350)<1,"the ramp eases through its midpoint");
	if(failures) return EXIT_FAILURE;
	puts("night watch ok");
	return 0;
}

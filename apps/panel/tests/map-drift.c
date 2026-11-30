#include "../map-drift.h"
#include "../map-frame-pacing.h"
#include <math.h>

static const struct map_drift_area area={50,50,1000,600};

static struct map_drift_pose pose(const char *name) {
	struct map_drift_pose result;
	g_assert_true(map_drift_pose(name,&result));
	return result;
}

static void step(gboolean grabbed,unsigned frames) {
	for(unsigned frame=0;frame<frames;frame++)
		map_drift_step(area,.01,1,NULL,grabbed,NULL,0);
}

static double distance(struct map_drift_pose a,struct map_drift_pose b) {
	return hypot(a.x-b.x,a.y-b.y);
}

static void grab_brakes_the_fleet(void) {
	map_drift_clear();
	map_drift_place("",300,250);
	map_drift_place("Dev",660,390);
	step(FALSE,50);
	struct map_drift_pose flag=pose(""),dev=pose("Dev");
	g_assert_cmpfloat(flag.speed,>,0);
	g_assert_cmpfloat(dev.speed,>,0);

	step(TRUE,16);
	struct map_drift_pose held_flag=pose(""),held_dev=pose("Dev");
	g_assert_cmpfloat(held_flag.speed,==,0);
	g_assert_cmpfloat(held_dev.speed,==,0);
	g_assert_cmpfloat(distance(flag,held_flag),>,0);
	g_assert_cmpfloat(distance(dev,held_dev),>,0);
	step(TRUE,50);
	g_assert_cmpfloat(distance(held_flag,pose("")),==,0);
	g_assert_cmpfloat(distance(held_dev,pose("Dev")),==,0);

	step(FALSE,20);
	g_assert_cmpfloat(distance(held_flag,pose("")),>,0);
	g_assert_cmpfloat(distance(held_dev,pose("Dev")),>,0);
}

static void grab_preserves_local_effects(void) {
	map_drift_clear();
	map_drift_place("",300,250);
	map_drift_release("Dev");
	step(FALSE,10);
	struct map_drift_pose summoned=pose("Dev");
	g_assert_cmpfloat(summoned.streak,>=,0);
	g_assert_cmpfloat(summoned.pulse,>=,0);

	step(TRUE,15);
	struct map_drift_pose held=pose("Dev");
	g_assert_cmpfloat(distance(summoned,held),==,0);
	g_assert_cmpfloat(held.streak,>,summoned.streak);
	g_assert_cmpfloat(held.pulse,>,summoned.pulse);
	step(TRUE,80);
	g_assert_cmpfloat(pose("Dev").pulse,==,-1);
	g_assert_cmpfloat(pose("Dev").streak,==,-1);

	step(FALSE,10);
	g_assert_cmpfloat(distance(held,pose("Dev")),>,0);
	g_assert_cmpfloat(pose("Dev").pulse,==,-1);
}

static void dock_and_depart_at_same_position(void) {
	map_drift_clear();
	map_drift_place("",300,250);
	map_drift_place("Dev",660,390);
	step(FALSE,50);
	struct map_drift_pose flag=pose(""),dev=pose("Dev");

	map_drift_set_docked(TRUE,TRUE);
	g_assert_cmpfloat(pose("Dev").heading,==,dev.heading);
	g_assert_cmpfloat(pose("Dev").speed,==,dev.speed);
	step(FALSE,22);
	g_assert_true(map_drift_settling());
	g_assert_cmpfloat(pose("Dev").speed,>,0);
	g_assert_cmpfloat(pose("Dev").speed,<,dev.speed);
	g_assert_cmpfloat(distance(dev,pose("Dev")),==,0);

	step(FALSE,100);
	g_assert_false(map_drift_settling());
	g_assert_cmpfloat(pose("Dev").speed,==,0);
	g_assert_cmpfloat(pose("Dev").heading,==,0);
	g_assert_cmpfloat(distance(flag,pose("")),==,0);
	g_assert_cmpfloat(distance(dev,pose("Dev")),==,0);

	map_drift_set_docked(FALSE,TRUE);
	g_assert_cmpfloat(distance(dev,pose("Dev")),==,0);
	g_assert_cmpfloat(pose("Dev").speed,==,0);
	step(FALSE,50);
	g_assert_cmpfloat(distance(dev,pose("Dev")),>,0);
	g_assert_cmpfloat(distance(flag,pose("")),>,0);
}

static void dock_without_motion(void) {
	map_drift_clear();
	map_drift_place("Dev",660,390);
	step(FALSE,30);
	struct map_drift_pose dev=pose("Dev");
	map_drift_set_docked(TRUE,FALSE);
	g_assert_false(map_drift_settling());
	g_assert_cmpfloat(pose("Dev").speed,==,0);
	g_assert_cmpfloat(distance(dev,pose("Dev")),==,0);
}

static void frame_cap_shares_samples(void) {
	const gint64 start=1000000;
	struct map_frame_pacer p={0};
	g_assert_true(map_frame_due(&p,start,30));
	unsigned frames=0;
	for(unsigned i=1;i<=288;i++) {
		gint64 now=start+i*1000000ll/144;
		gboolean draw=map_frame_due(&p,now,30);
		g_assert_cmpint(map_frame_due(&p,now,30),==,draw);
		frames+=draw;
	}
	g_assert_cmpuint(frames,==,60);
	g_assert_true(map_frame_due(&p,start+3000000,30));
	g_assert_true(map_frame_due(&p,start+3000000,60));
	g_assert_false(map_frame_due(&p,start+3000001,60));
	g_assert_true(map_frame_due(&p,start+3000001,0));
}

int main(int argc,char **argv) {
	g_test_init(&argc,&argv,NULL);
	g_test_add_func("/map-drift/grab/brake",grab_brakes_the_fleet);
	g_test_add_func("/map-drift/grab/local-effects",grab_preserves_local_effects);
	g_test_add_func("/map-drift/dock/last-position",dock_and_depart_at_same_position);
	g_test_add_func("/map-drift/dock/motion-off",dock_without_motion);
	g_test_add_func("/map-frame-pacing/shared-cap",frame_cap_shares_samples);
	return g_test_run();
}

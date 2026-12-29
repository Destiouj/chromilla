/* JSCProbe resources: 96 MB preferred / 48 MB minimum app partition
 * (icudt74b.dat (30 MB) and JSC GC/LLInt arenas additionally use TempMem). */
#include "Processes.r"

resource 'SIZE' (-1) {
	reserved,
	acceptSuspendResumeEvents,
	reserved,
	canBackground,
	doesActivateOnFGSwitch,
	backgroundAndForeground,
	dontGetFrontClicks,
	ignoreChildDiedEvents,
	is32BitCompatible,
	notHighLevelEventAware,
	onlyLocalHLEvents,
	notStationeryAware,
	dontUseTextEditServices,
	reserved,
	reserved,
	reserved,
	96 * 1024 * 1024,
	48 * 1024 * 1024
};

/* Chromilla Classic Mac OS 9 application resources (Stage 4).
 * 112 MB preferred / 48 MB minimum app partition (icudt74b.dat + JSC MarkedBlocks use TempMem). */
#include "Processes.r"
#include "Dialogs.r"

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
	112 * 1024 * 1024,
	48 * 1024 * 1024
};

resource 'ALRT' (128) {
	{0, 0, 148, 380}, 128,
	{
		OK, visible, silent;
		OK, visible, silent;
		OK, visible, silent;
		OK, visible, silent
	},
	alertPositionMainScreen
};

resource 'DITL' (128) {
	{
		{114, 296, 134, 366}, Button { enabled, "OK" };
		{14, 20, 102, 360}, StaticText { disabled,
			"Chromilla 0.6 — WebKit 2.44.4 for Classic Mac OS 9\r\r"
			"Engine: WebCore + JavaScriptCore (CLoop ES2023) + Cairo + HarfBuzz\r"
			"Network: Open Transport + Mbed TLS 3.6 + AuBL Ad Blocker" }
	}
};

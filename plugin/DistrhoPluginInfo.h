#ifndef DUCKER_DISTRHO_PLUGIN_INFO_H
#define DUCKER_DISTRHO_PLUGIN_INFO_H

#define DISTRHO_PLUGIN_BRAND "Helge Sverre"
#define DISTRHO_PLUGIN_NAME "Ducker"
#define DISTRHO_PLUGIN_URI "https://helgesver.re/plugins/ducker"
#define DISTRHO_PLUGIN_CLAP_ID "no.helgesverre.ducker"
#define DISTRHO_PLUGIN_CLAP_FEATURES "audio-effect", "tremolo", "utility", "stereo"

#define DISTRHO_PLUGIN_BRAND_ID Hlgs
#define DISTRHO_PLUGIN_UNIQUE_ID Dckr
// An effect with a MIDI input is a music effect for an Audio Unit host.
#define DISTRHO_PLUGIN_AU_TYPE aumf
#define DISTRHO_PLUGIN_VST3_CATEGORIES "Fx|Dynamics|Stereo"
#define DISTRHO_PLUGIN_LV2_CATEGORY "lv2:DynamicsPlugin"

#define DISTRHO_PLUGIN_HAS_UI 1
#define DISTRHO_PLUGIN_IS_RT_SAFE 1
// The stereo input and a stereo sidechain input for the Audio trigger. A
// build with DUCKER_NO_SIDECHAIN (the Audio Unit and the preview programs)
// has the stereo input only, and the Audio trigger listens to that input.
#ifdef DUCKER_NO_SIDECHAIN
#define DISTRHO_PLUGIN_NUM_INPUTS 2
#else
#define DISTRHO_PLUGIN_NUM_INPUTS 4
#endif
#define DISTRHO_PLUGIN_NUM_OUTPUTS 2
#define DISTRHO_PLUGIN_WANT_LATENCY 1
// A note starts the curve when Trigger is MIDI.
#define DISTRHO_PLUGIN_WANT_MIDI_INPUT 1
#define DISTRHO_PLUGIN_WANT_PROGRAMS 1
#define DISTRHO_PLUGIN_WANT_STATE 1
#define DISTRHO_PLUGIN_WANT_FULL_STATE 1
// The curve follows the tempo and the position of the host.
#define DISTRHO_PLUGIN_WANT_TIMEPOS 1
// The editor reads the playhead and the levels from the plugin instance.
#define DISTRHO_PLUGIN_WANT_DIRECT_ACCESS 1

#define DISTRHO_UI_DEFAULT_WIDTH 980
#define DISTRHO_UI_DEFAULT_HEIGHT 704
#define DISTRHO_UI_FILE_BROWSER 1
#define DISTRHO_UI_USER_RESIZABLE 0
#define DISTRHO_UI_USE_NANOVG 1

#endif

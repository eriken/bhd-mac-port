#ifndef DFBHD_NATIVE_H
#define DFBHD_NATIVE_H
#include "x86.h"
#ifdef __cplusplus
extern "C" {
#endif
void dfbhd_mix_block(X86 *c);
void dfbhd_sound_timer(X86 *c);
void dfbhd_parse_menu(X86 *c);
void dfbhd_clamp_video_settings(X86 *c);
void dfbhd_set_resolution(X86 *c);
void dfbhd_create_display(X86 *c);
void dfbhd_offer_resolutions(X86 *c);
void dfbhd_resolution_label(X86 *c);
void dfbhd_gamma_slider(X86 *c);
void dfbhd_gamma_arrow(X86 *c);
void dfbhd_controls_list(X86 *c);
void dfbhd_controls_relabel(X86 *c);
void dfbhd_controls_start(X86 *c);
void dfbhd_controls_pump(X86 *c);
void dfbhd_controls_apply(X86 *c);
void dfbhd_lookup_name(X86 *c);
void dfbhd_load_profiles(X86 *c);
void dfbhd_mission_screen(X86 *c);
void dfbhd_disc_check(X86 *c);
void dfbhd_play_movie(X86 *c);
#ifdef __cplusplus
}
#endif
#define FN_0060c380 dfbhd_mix_block
#define FN_00568f60 dfbhd_sound_timer
#define FN_00577fe0 dfbhd_parse_menu
#define FN_004d8830 dfbhd_clamp_video_settings
#define FN_0046aa10 dfbhd_set_resolution
#define FN_005a8a70 dfbhd_create_display
#define FN_004dbc10 dfbhd_offer_resolutions
#define FN_00577760 dfbhd_resolution_label
#define FN_004e6e40 dfbhd_gamma_slider
#define FN_004e6ee0 dfbhd_gamma_arrow
#define FN_004e34e0 dfbhd_controls_list
#define FN_004e37e0 dfbhd_controls_relabel
#define FN_004e4a70 dfbhd_controls_start
#define FN_004e2a40 dfbhd_controls_pump
#define FN_004e29c0 dfbhd_controls_apply
#define FN_00577840 dfbhd_lookup_name
#define FN_004da560 dfbhd_load_profiles
#define FN_004e1220 dfbhd_mission_screen
#define FN_004699d0 dfbhd_disc_check
#define FN_004e6890 dfbhd_play_movie
#endif

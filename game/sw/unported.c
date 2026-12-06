/* SPDX-License-Identifier: GPL-2.0-only */
/* Derived from Shadow Warrior src at befcdd0 (the port's own glue); see game/sw/LICENSE. */
/* The functions of b64/game.h the engine calls that Shadow Warrior does not
 * have yet. Each stops the run, naming itself; PORT.md section 3.16 names
 * the spec that replaces each group. The engine declares them weak, so
 * without this file a call would jump to address 0. */
#include "b64/eng.h"
#include "b64/game.h"

#define UNPORTED(name) sys_error("sw: " name " not ported")

/* A match's statistics, online play (S15). */
void game_match_stats(game_match_stats_t *out) { (void)out; UNPORTED("game_match_stats"); }
void game_set_mode(int32_t mode) { (void)mode; UNPORTED("game_set_mode"); }
void game_net_layout(game_net_layout_t *out) { (void)out; UNPORTED("game_net_layout"); }
uint32_t game_net_move_record(int32_t player, uint8_t *out) { (void)player; (void)out; UNPORTED("game_net_move_record"); }
uint32_t game_net_hud_record(int32_t player, uint8_t *out) { (void)player; (void)out; UNPORTED("game_net_hud_record"); }
uint32_t game_net_global_record(uint8_t *out) { (void)out; UNPORTED("game_net_global_record"); }
void game_net_sprite_extra(int32_t sprite, uint8_t *out) { (void)sprite; (void)out; UNPORTED("game_net_sprite_extra"); }
void game_net_sector_extra(int32_t sector, uint8_t *out) { (void)sector; (void)out; UNPORTED("game_net_sector_extra"); }
void game_net_wall_extra(int32_t wall, uint8_t *out) { (void)wall; (void)out; UNPORTED("game_net_wall_extra"); }
int32_t game_net_player_sprite(int32_t player) { (void)player; UNPORTED("game_net_player_sprite"); }
int32_t game_net_player_angle(int32_t player) { (void)player; UNPORTED("game_net_player_angle"); }
int32_t game_net_player_alive(int32_t player) { (void)player; UNPORTED("game_net_player_alive"); }
void game_net_thin_map_start(const game_map_t *map, const game_match_t *match, int32_t player)
{ (void)map; (void)match; (void)player; UNPORTED("game_net_thin_map_start"); }
void game_net_set_move_record(int32_t player, const uint8_t *bytes)
{ (void)player; (void)bytes; UNPORTED("game_net_set_move_record"); }
void game_net_set_hud_record(int32_t player, const uint8_t *bytes)
{ (void)player; (void)bytes; UNPORTED("game_net_set_hud_record"); }
void game_net_set_global_record(const uint8_t *bytes) { (void)bytes; UNPORTED("game_net_set_global_record"); }
void game_net_set_sprite_extra(int32_t sprite, const uint8_t *bytes)
{ (void)sprite; (void)bytes; UNPORTED("game_net_set_sprite_extra"); }
void game_net_set_sector_extra(int32_t sector, const uint8_t *bytes)
{ (void)sector; (void)bytes; UNPORTED("game_net_set_sector_extra"); }
void game_net_set_wall_extra(int32_t wall, const uint8_t *bytes)
{ (void)wall; (void)bytes; UNPORTED("game_net_set_wall_extra"); }
void game_net_predict(int32_t player, const game_input_t *cmd, int32_t first)
{ (void)player; (void)cmd; (void)first; UNPORTED("game_net_predict"); }
void game_net_unview(void) { UNPORTED("game_net_unview"); }
void game_net_event(const void *bytes, uint32_t n) { (void)bytes; (void)n; UNPORTED("game_net_event"); }
void game_net_client_tick(uint32_t tick) { (void)tick; UNPORTED("game_net_client_tick"); }

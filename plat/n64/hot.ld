/* SPDX-License-Identifier: MIT
 *
 * Mechanism ported from MIT tr64 fee7054; the list is build64's.
 *
 * Hot code order for the cart link. Passed to the linker with
 * --section-ordering-file (Makefile), so each input section named here is
 * placed at the very start of the SDK script's .text (0xC0001000), in this
 * order, ahead of everything else; nothing outside this file moves it, and
 * test/run/hot-check.py fails the ROM build when the map differs.
 *
 * The VR4300 I-cache is 16 KiB, direct mapped by virtual address (32-byte
 * lines): code more than 16 KiB apart competes for the same lines. Once a
 * frame's hot set does not fit, the layout decides who competes with whom:
 * what runs in a loop inside the measured frame goes last in this list (the
 * render window; a comment holding the marker described in hot-check.py,
 * placed before its first entry, starts it) and what runs while the CPU is
 * otherwise idle goes first, so the window's tail falls on idle code and
 * not on itself. hot-check.py reports the window's extent against the
 * I-cache. This comment must not contain the marker itself.
 *
 * Every function is its own section (-ffunction-sections); one statement per
 * entry keeps the order exact; object patterns disambiguate static names.
 * M0 has no frame worth measuring (docs/architecture.md section 6): the list
 * holds what the frame bracket already runs every frame. The renderer's
 * entries are added from measurements, never from guesses.
 *
 * Same syntax as a linker script's SECTIONS body, without SECTIONS.
 */
.text : {
  /* Frame-wait loop: the I/O pump, its completion poll and the clock. */
  *engine/io/io.o(.text.b64_io_pump)
  /* The audio pump beside it (the frame wait and the renderer's loops). */
  *engine/snd/snd.o(.text.b64_snd_pump)
  *plat/n64/snd.o(.text.sys_snd_pump)
  *plat/n64/sys.o(.text.sys_read_poll)
  *plat/n64/sys.o(.text.sys_time_us)
  /* Interrupt entry and the MI dispatcher. */
  *libdragon.a:inthandler.o(.text)
  *libdragon.a:interrupt.o(.text.__MI_handler)
  /* Copies and fills. */
  *libc.a:libc_a-memcpy.o(.text)
  /* Frame-wait loops: display, RSP assert poll, VI wait, deferred poll. */
  *libdragon.a:display.o(.text.display_try_get)
  *libdragon.a:display.o(.text.display_get)
  *libdragon.a:rsp.o(.text.__rsp_check_assert)
  *libdragon.a:kirq.o(.text.kirq_wait)
  *libdragon.a:rspq.o(.text.__rspq_deferred_poll)
  /* @window Render window: what runs inside the measured frame. Ordered so that functions sampled within about 1 ms of each other (PC samples of E1M1 pose 0 on ares) share as few I-cache sets as possible: the window is twice the I-cache, so who overlays whom is chosen, not left to the list order. */
  *engine/res/filetable.o(.text.b64_be32)
  *engine/render/render.o(.text.sort)
  *engine/render/draw2d.o(.text.eng_rotatesprite)
  *engine/render/walls.o(.text.r_walls_frame)
  *engine/res/tilecache.o(.text.b64_tile_model)
  *engine/render/geom.o(.text.r_view_vertex)
  *engine/world/sector.o(.text.inside)
  *libdragon.a:rdpq_mode.o(.text.__rdpq_mode_change_som)
  *engine/render/draw2d.o(.text.flush)
  *engine/world/sector.o(.text.getflorzofslope)
  *engine/snd/snd.o(.text.prefetch_to)
  *engine/render/draw2d.o(.text.start_of)
  *libdragon.a:vi.o(.text.vi_set_origin)
  *libdragon.a:rdpq_attach.o(.text.attach)
  *plat/n64/gpu.o(.text.unlikely.point_poly)
  *engine/render/render.o(.text.unlikely.vp_scissor)
  *engine/code/code.o(.text.find)
  *plat/n64/gpu.o(.text.rgba32_of)
  *libdragon.a:rdpq.o(.text.__rdpq_set_scissor)
  *libdragon.a:display.o(.text.display_show)
  *libdragon.a:accounting.o(.text.acct_switch)
  *engine/render/draw2d.o(.text.b64_draw2d_end)
  *libdragon.a:rdpq_mode.o(.text.__rdpq_reset_render_mode)
  *libdragon.a:rdpq_rect.o(.text.__rdpq_fill_rectangle_offline)
  *engine/render/geom.o(.text.to_back_end_all)
  *engine/render/render.o(.text.b64_render_viewport)
  *libdragon.a:joybus.o(.text.joybus_exec_async)
  *libdragon.a:rdpq.o(.text.__rdpq_fixup_write8_syncchange)
  *libc.a:libc_a-strlen.o(.text)
  *engine/render/walls.o(.text.ends)
  *libdragon.a:rdpq_mode.o(.text.__rdpq_set_mode_fill)
  *plat/n64/gpu.o(.text.b64_gpu_poly)
  *engine/render/geom.o(.text.r_draw_v)
  *libdragon.a:joypad.o(.text.joypad_poll.part.0)
  *libdragon.a:rspq.o(.text.rspq_wait)
  *libdragon.a:rdpq_rect.o(.text.__rdpq_fill_rectangle)
  *libdragon.a:entropy.o(.text.__entropy_add)
  *engine/render/sky.o(.text.r_sky_draw)
  *engine/render/geom.o(.text.cut_v)
  *engine/render/sprites.o(.text.r_sprite_surface)
  *engine/render/flats.o(.text.describe.constprop.0)
  *engine/render/render.o(.text.flood)
  *engine/world/sector.o(.text.getzsofslope)
  *libdragon.a:n64sys.o(.text.data_cache_hit_writeback)
  *libdragon.a:rdpq_attach.o(.text.__rdpq_clear_z)
  *engine/render/geom.o(.text.r_draw_c)
  *engine/render/sprites.o(.text.cut_draw)
  *plat/n64/sys.o(.text.sys_profile_us)
  *engine/render/geom.o(.text.clipped)
  *engine/render/geom.o(.text.clip_n)
  *plat/n64/gpu.o(.text.b64_gpu_material)
  *libdragon.a:vi.o(.text.vi_write_begin)
  *libdragon.a:vi.o(.text.vi_write_end)
  *plat/n64/gpu.o(.text.b64_gpu_scissor)
  *libdragon.a:rdpq_mode.o(.text.__rdpq_fixup_mode)
  *engine/res/tilecache.o(.text.b64_tiles_base)
  *engine/render/draw2d.o(.text.screen_y)
  *engine/res/tilecache.o(.text.b64_tiles_shade)
  *libdragon.a:rdpq.o(.text.rdpq_set_color_image)
  *engine/res/tilecache.o(.text.b64_tile_use)
  *engine/res/tilecache.o(.text.lookup)
  *plat/n64/gpu.o(.text.b64_gpu_rects)
  *engine/render/walls.o(.text.describe)
  *engine/world/sector.o(.text.getceilzofslope)
  *engine/render/sprites.o(.text.r_sprites_begin)
  *libdragon.a:rdpq.o(.text.__rdpq_write8_syncchange)
  *engine/res/tilecache.o(.text.use_unlink)
  *libdragon.a:rdpq_mode.o(.text.rdpq_mode_alphacompare)
  *libdragon.a:rdpq_mode.o(.text.rdpq_mode_end)
  *libdragon.a:rdpq_mode.o(.text.rdpq_mode_pop)
  *engine/render/geom.o(.text.rows_cut.isra.0)
  *engine/render/render.o(.text.b64_render_frame)
  *libdragon.a:rdpq.o(.text.rdpq_exec)
  *engine/render/geom.o(.text.whole)
  *engine/render/geom.o(.text.columns)
  *libdragon.a:joypad.o(.text.joypad_read_async.part.0)
  *engine/render/walls.o(.text.r_wall_surface)
  *libdragon.a:rdpq.o(.text.rdpq_set_fog_color)
  *engine/render/sprites.o(.text.r_sprite_draw)
  *libdragon.a:joypad.o(.text.joypad_poll)
  *libdragon.a:joybus.o(.text.timer_callback)
  *libdragon.a:rspq.o(.text.rspq_flush)
  *engine/render/draw2d.o(.text.r_draw2d_palette)
  *libgcc.a:_clzsi2.o(.text)
  *engine/res/tilecache.o(.text.b64_tiles_frame)
  *libdragon.a:n64sys.o(.text.data_cache_hit_invalidate)
  *engine/render/draw2d.o(.text.b64_draw2d_begin)
  *engine/render/sky.o(.text.source)
  *libdragon.a:vi.o(.text.vi_write_masked)
  *engine/world/math.o(.text.ksqrt)
  *engine/render/geom.o(.text.r_draw_out)
  *engine/render/render.o(.text.add)
  *engine/render/render.o(.text.unlikely.drop)
  *plat/n64/gpu.o(.text.unlikely.set_mode)
  *engine/res/tilecache.o(.text.small_palette)
  *libdragon.a:rdpq_mode.o(.text.rdpq_mode_combiner)
  *engine/render/flats.o(.text.r_flat_draw)
  *libdragon.a:rdpq_mode.o(.text.rdpq_mode_tlut)
  *engine/render/geom.o(.text.whole.part.0)
  *engine/render/flats.o(.text.r_flat_surface)
  *engine/io/io.o(.text.b64_io_pump.part.0)
  *engine/render/walls.o(.text.r_sector_vis)
  *libdragon.a:dma.o(.text.dma_read_async)
  *engine/render/geom.o(.text.r_all_pieces)
  *libdragon.a:rdpq_attach.o(.text.rdpq_detach_cb)
  *libdragon.a:rdpq.o(.text.rdpq_sync_pipe)
  *engine/render/geom.o(.text.bind)
  *engine/res/tilecache.o(.text.find)
  *engine/render/geom.o(.text.bands_of)
  *libdragon.a:rdpq_mode.o(.text.rdpq_mode_push)
  *libdragon.a:rspq.o(.text.rspq_flush_internal)
  *libdragon.a:rdpq.o(.text.__rdpq_set_fill_color)
  *engine/render/render.o(.text.submit)
  *engine/io/io.o(.text.b64_io_submit)
  *engine/res/tilecache.o(.text.b64_tile_resident)
  *plat/n64/gpu.o(.text.unlikely.set_rect_mode)
  *engine/render/render.o(.text.collect)
  *engine/world/cache.o(.text.world_inside_cached)
  *libdragon.a:interrupt.o(.text.exception_reset_time)
  *libdragon.a:rspq.o(.text.rspq_syncpoint_new)
  *libdragon.a:rdpq.o(.text.__rdpq_set_color_image)
  *libdragon.a:rspq.o(.text.rspq_next_buffer)
  *libdragon.a:rspq.o(.text.rspq_sp_interrupt)
  *libdragon.a:vi.o(.text.vi_show)
  *engine/render/walls.o(.text.r_wall_open)
  *engine/render/walls.o(.text.r_wall_draw)
  *libdragon.a:interrupt.o(.text.enable_interrupts)
  *libdragon.a:interrupt.o(.text.get_interrupts_state)
  *engine/render/geom.o(.text.r_draw_end)
  *libdragon.a:rdpq_mode.o(.text.rdpq_set_mode_standard)
  *engine/world/sector.o(.text.slope_z.isra.0)
  *engine/render/geom.o(.text.r_clip_v)
  *engine/render/geom.o(.text.slab)
  *engine/render/geom.o(.text.r_piece_range)
  *engine/render/render.o(.text.b64_render_animate)
  *engine/code/code.o(.text.code_call)
  *libdragon.a:rdpq.o(.text.rdpq_set_z_image)
  *engine/io/io.o(.text.b64_io_submit_first)
  *plat/n64/sys.o(.text.pad_sample)
  *engine/render/geom.o(.text.put)
  *plat/n64/snd.o(.text.sys_snd_unlock)
  *plat/n64/sys.o(.text.sys_profile_ticks)
  *engine/res/tilecache.o(.text.b64_tile_info)
  *engine/render/walls.o(.text.r_wall_keep)
  *engine/render/render.o(.text.r_items_scratch)
  *game/blood/viewhud.o(.text.viewDrawText.part.0)
  *game/blood/db.o(.text.InsertFree)
  *engine/ui/msg.o(.text.b64_msg_draw)
  *game/blood/eventq.o(.text.evKill)
  *game/blood/blood.o(.text.ProcessFrame)
  *game/blood/player.o(.text.packAddItem)
  *game/blood/eventq.o(.text.evKillCauser)
  *game/blood/viewsprite.o(.text.viewAddEffect)
  *game/blood/actormove.o(.text.actBuildMissile)
  *game/blood/levels.o(.text.levelRestartRequested)
  *game/blood/view.o(.text.game_view)
  *engine/world/clip.o(.text.clipmove)
  *game/blood/gameutil.o(.text.Sin)
  *game/blood/triggers.o(.text.Sin)
  *game/blood/gamemem.o(.text.baseCeilAt)
  *game/blood/viewhud.o(.text.DrawStatMaskedSprite)
  *game/blood/view.o(.text.viewSelectDelirium)
  *game/blood/sound.o(.text.sndKillAllSounds)
  *game/blood/loadsave.o(.text.game_load)
}
/* Hot data. The D-cache is 8 KiB, direct mapped by virtual address (16-byte
 * lines). The stack is at the top of RAM, so the frame's stack lines are
 * always the same sets: measured on ares (diagnostic build with a D-cache
 * trace), the render's frames touch 0x803fe200-0x803ffc00, sets 0x200 to
 * 0x1c00, and take 62% of the frame's data accesses; sets 0x1c00 to 0x200
 * stay free of them. Wherever the rest of the image puts .sdata, .sbss (the
 * world's pointers and counts: sector, wall, tilesiz, numwalls, ...) and the
 * renderer's state, they ping-pong with those stack lines on some
 * placements (E1M1 pose 0 at m1-render: 4,300 extra fills a frame, 4 ms,
 * from a 600-byte shift of .data). So .sdata starts on a chosen set
 * whatever precedes it, .sbss follows it, and .bss starts, on its own
 * chosen set, with the structures every surface reads, in a chosen order.
 * The two sets and the order come from an offline model of the D-cache
 * over traced frames (every cached access; docs/design/render.md 8),
 * searched with the game build's .data end so that its two pads stay
 * small (each pad costs up to 8 KiB of the image row, which the game
 * build fills): re-choose them when the image layout moves. */
.sdata : {
  . = ALIGN(ABSOLUTE(.) + 0xfd8, 0x2000) - 0xfd8 - ABSOLUTE(.);
}
.bss : {
  . = ALIGN(ABSOLUTE(.) + 0x4b0, 0x2000) - 0x4b0 - ABSOLUTE(.);
  *engine/render/render.o(.bss.gov_hist)
  . = ALIGN(16);
  *engine/res/map.o(.bss.current)
  . = ALIGN(16);
  *plat/n64/gpu.o(.bss.gpu)
  . = ALIGN(16);
  *engine/render/flats.o(.bss.kept)
  . = ALIGN(16);
  *engine/render/geom.o(.bss.sent)
  . = ALIGN(16);
  *engine/render/render.o(.bss.gov_sprites)
  . = ALIGN(16);
  *engine/render/geom.o(.bss.again)
  . = ALIGN(16);
  *engine/res/tilecache.o(.bss.tc)
  . = ALIGN(16);
  *engine/render/render.o(.bss.rf)
  . = ALIGN(16);
  *engine/render/render.o(.bss.r_split)
  . = ALIGN(16);
  *engine/res/tilecache.o(.bss.memo)
  . = ALIGN(16);
  *engine/render/draw2d.o(.bss.d2)
  . = ALIGN(16);
  *libdragon.a:rspq.o(.bss.lowpri)
  . = ALIGN(16);
  *engine/render/geom.o(.bss.head)
  . = ALIGN(16);
  *engine/render/geom.o(.bss.tail)
  . = ALIGN(16);
  *engine/render/sprites.o(.bss.info)
  . = ALIGN(16);
  *engine/render/walls.o(.bss.cur)
  . = ALIGN(16);
  *engine/render/sprites.o(.bss.ahead)
  . = ALIGN(16);
  *engine/render/render.o(.bss.asked)
  . = ALIGN(16);
  *engine/render/render.o(.bss.plane)
}

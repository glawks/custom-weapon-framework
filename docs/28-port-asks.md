# Port and SDK asks for the OpenRAC team (20 Dec 2026)

Four things in the RaC2 port and Mod SDK limit custom weapon mods; each has a workaround today.
Checked against OpenRAC `main` at 77b36a7. Shared doc: https://claude.ai/artifact/4PK7YsLD3aEco4c1ZnLxyb

1. **collision_line and particle_spawn_ex on RaC2.** `port/game/rac1/host/play.c` sets both;
   `port/game/rac2/host/play.c` sets neither (only `collision_triangles`). Mod shots build their own
   hit test from triangles and use props for effects. Ask: wire both for RaC2 with RaC1's contract.
2. **on_moby_hit is one mod's** (`OPENRAC_HOOK_TAKEN` for a second). The framework credits kill XP
   from `Moby_RecordDeath` instead (up to ~156 ticks late). Ask: read-only hit listeners for any
   number of mods; take-back stays with one.
3. **Mod save data deleted on load.** `mods.cpp` save_written removes `<save>.moddata` when no mod
   has data. Loading a save in a fresh run rewrites it before follow_saves hands the read data to
   the mods, so the file is deleted. Framework workaround: own copy per save (0.17.0, docs/17).
   Ask: keep the read data for a rewrite of the same slot until it is taken.
4. **sharp_cells ignores 8x8 pages** (scale 16, inside the documented limits); 16x16 works.
   Question: minimum size or other cause? 8x8 would cut icon memory from 256 to 64 bytes each
   (Endako's HUD pool has ~9.6 KB free). See docs/23.

Not port issues: stock weapon code reads its own row by fixed id (no stat reskins); deaths are
recorded after the hit (XP window 300 ticks).

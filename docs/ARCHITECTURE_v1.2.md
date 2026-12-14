# ARCHITECTURE v1.2: Avalon-Hybrid (Mega-Avalon)

## 1. Overview & Design Goals

Clean-room C23 (`-std=c23 -Wall -Wextra -Werror -Werror=switch-enum`) + Ada 2022 (`-gnat2022`) port of *Siege of Avalon: Anthology* ("Mega-Avalon" v1.2): Tiers 1–3, up to `Max_Chapters = 28` chapters, 20-mod unification, 100% bilingual EN/DE (`Lang_EN` / `Lang_DE`, live switching via `SOA_IN_LANG_TOGGLE`), Zero-Heap simulation invariant, and `< 600 KB` stripped release binary budget (`build/release/avalon` compiled with `-O3 -ffunction-sections -fdata-sections -Wl,--gc-sections -s` + `build/release/lib/libsoa_core.a`).

Boundary ABI (`src/abi/soa_abi.h`, `src/abi/soa_pak_format.h` <-> `src/ada/soa-abi.ads`), verified by `_Static_assert` and Ada `pragma Compile_Time_Error`:
- `SoaEntityHandle` (`Entity_Handle`) = 4 B (`idx`, `gen`)
- `SoaInputState` (`SoA_Input_State`) = 20 B (`mouse_x`, `mouse_y`, `buttons_mask`, `pressed_edge_mask`, `tick_dt_ms`)
- `SoaDrawCmd` (`SoA_Draw_Cmd`) = 16 B (`pox_asset_id`, `frame_idx`, `light_rgb565`, `screen_x`, `screen_y`, `blend_mode`, `layer_z`, `reserved`)
- `SoaAudioCmd` (`SoA_Audio_Cmd`) = 8 B (`sfx_asset_id`, `volume`, `pan`, `flags`, `reserved`)
- `SoaBootConfig` (`SoA_Boot_Config`) = 16 B (`magic = 0x534F4142u` `"SOAB"`, `initial_lang`, `initial_chapter`, `flags` with `SOA_BOOT_RULESET_CLASSIC=0u`, `SOA_BOOT_RULESET_ARPG_D2=(1u<<0)`, `SOA_BOOT_DIFFICULTY_SHIFT=1u`, `SOA_BOOT_DIFFICULTY_MASK=(3u<<1)`, `start_map_hash`, `reserved`)
- `SoaSharedContext` (`SoA_Shared_Context`) = 128 B (1024 bits) passing `pak_base`/`pak_size`, arena pointers/capacities, `world_draw_queue`, `hud_draw_queue`, `audio_queue`, cursor, `hud_dirty_gen`, `prefetch_map_asset_id`, and `world_idle_can_sleep` between C23 and `soa_core_init` (`SoA.World.Core_Init`) / `soa_core_tick` (`SoA.World.Core_Tick`).
- `SoaInputFlags`: 28-bit mask (`SOA_IN_MOUSE_L` bit 0 through `SOA_IN_GAMBLE` bit 27).

## 2. 16 MB Contiguous Slab & .pak MMAP Architecture

Exact 16 MB (`16,777,216` B) contiguous slab partition (`SoA.Arenas` in `src/ada/soa-arenas.ads`):
- **Static Arena (`2.0 MB` / `2,097,152` B, `Static_Cap_Min`)**:
  - Offset `0`: `SoA_Boot_Config` (`16` B)
  - Offset `64` (`Vault_Static_Off`): `1,000`-slot Shared Citadel Vault (`Max_Vault_Items = 1_000`; `1,000 * 20 B = 20,000 B` (`~20 KB`) `Item_Instance` storage + `1,000 B` `Used_Flags` inside `[64..32,767]`, persists across characters)
  - Offset `32,768` (`World_Static_Off`): world static tables
  - Offset `65,536` (`Campaign_Static_Off`): cross-tier campaign metadata
- **Save Slab (`0.5 MB` / `524,288` B, `Save_Cap_Min`)**: holds `Save_World_Record` (`Campaign`, `Gear`, `Combat`, `Paused`, `Combat_On`, `Stealth_Sync`, `Doctrine`, `Quick_Skills (0..3)`, `Cur_Map_Idx`, `Tick_Counter`, `Hud_Dirty`, `Last_Buttons`, `Rng_Seed`), compile-time asserted `Save_World_Record'Size <= 524_288 * 8`.
- **O(1)-Reset Level Arena (`12.0 MB` / `12,582,912` B, `Level_Cap_Min`)**: O(1) wipe via `Reset_Level_Arena` (`Zero_Memory` + `Level_Generation` / `Reset_Count` bump):
  - Offset `0` (`Level_Entities_Off`): `512` (`Max_Entities`) `Entity_Record` slots (compile-time capped `<= 256` B each, max `128 KB`)
  - Offset `131,072` (`Level_Items_Off`): `2,048`-slot Level Item Pool (`Max_Level_Items = 2_048`; `2,048 * 20 B = 40,960 B` (`40 KB`) + 8 B header in `Level_Pool_Block`)
  - Offset `262,144` (`Level_Map_Off`): active `.lvl` topology/collision/LOS buffers (`~2.0 MB`)
  - Offset `2,359,296` (`Level_Path_Off`): bounded A* `Path_Workspace` (`SoA.Pathfinding`)
- **Frame Scratch (`1.5 MB` / `1,572,864` B)**: C23 `world_draw_queue`, `hud_draw_queue`, `audio_queue`, dirty-rect and audio mix scratch buffers (`2.0 + 0.5 + 12.0 + 1.5 = 16.0 MB`).

Exact `gnat.adc` Ada 2022 restrictions: `pragma Ada_2022;`, `pragma Restrictions (No_Allocators);`, `pragma Restrictions (No_Local_Allocators);`, `pragma Restrictions (No_Anonymous_Allocators);`, `pragma Restrictions (No_Exception_Propagation);`, `pragma Restrictions (No_Tasking);`, `pragma Restrictions (No_Protected_Types);`, `pragma Restrictions (No_Finalization);`, `pragma Restrictions (No_Secondary_Stack);`, `pragma Discard_Names;`, enforced by `nm -u build/release/obj/soa*.o` symbol gate (rejecting `malloc`, `free`, `secondary_stack`, `_Unwind_`, `__gnat_rcheck`) and `-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc` runtime allocation tracker.

`SOAPK001` archive layout (`src/abi/soa_pak_format.h`):
- Page 0 `SoaPakHeader` (`4096` B, `SOA_PAK_MAGIC "SOAPK001"`, `SOA_PAK_VERSION 1u`, `SOA_PAGE_SIZE 4096u`, `SOA_PAK_FLAG_BILINGUAL=(1u<<0)`, `SOA_PAK_FLAG_MEGA=(1u<<1)`, `payload_sha256[32]` over `[4096..total_size)`, 8B-aligned directory tables, `reserved[3840]`).
- Struct inventory & sizes: `SoaPakAssetEntry` (40 B; `SOA_ASSET_POX=1`, `LVL=2`, `SFX=3`, `MUSIC=4`, `CNV=5`, `FONT_BMP=6`), `SoaPakStringEntry` (16 B), `SoaPoxHeader` (256 B, `magic=0x31584F50u`, `SOA_POX_ACTION_COUNT=14`, `SOA_POX_DIR_COUNT=8`, `layer_equip_asset_ids[17]`, `back_layer_mask[128]`), `SoaPoxAnimSeq` (8 B), `SoaPoxFrameHeader` (20 B), `SoaScanlineEntry` (8 B, `SOA_EMPTY_SCANLINE=0xFFFFFFFFu`), `SoaItemRecord` (192 B), `SoaTitleRecord` (64 B), `SoaXrefEntry` (48 B), `SoaCnvInstr` (4 B), `SoaPakCnvNode` (20 B), `SoaPakCnvEntry` (32 B), `SoaPakMapCluster` (48 B), `SoaLvlHeader` (64 B, `magic=0x314C564Cu`), `SoaLvlTileRef` (8 B), `SoaLvlProp` (24 B), `SoaLvlSpawn` (80 B), `SoaLvlTrigger` (32 B), `SoaLvlLight` (20 B), `SoaAudioAssetHeader` (24 B, `magic=0x31445541u`), `SoaPakQuestEntry` (16 B), `SoaPakSymbolEntry` (16 B), `SoaPakModEntry` (24 B), `SoaPakBridgeEntry` (24 B).

Strict 4096B page alignment for `.pox` and `.lvl` clusters; `mmap(NULL, st.st_size, PROT_READ, MAP_SHARED, fd, 0)` in `src/c/pak_mmap.c` (`soa_pak_open`); doorway prefetch (`soa_pak_prefetch_range`, `soa_pak_prefetch_map`, `soa_pak_prefetch_asset`) issuing `posix_madvise(..., POSIX_MADV_WILLNEED)` + `liburing` `io_uring_prep_madvise(..., MADV_WILLNEED)` (`io_uring_queue_init(16, &m->ring, 0)`), verifying `0` major page faults (`soa_pak_get_major_faults` via `getrusage(RUSAGE_SELF)` `ru_majflt`).

## 3. Dual Rendering & Hardware Offload Pipeline

**Path A (CPU RGB565 Dirty-Rect Blitter & SoC 2D)**:
- `src/c/pox_blit.c` / `pox_blit.h`: `soa_pox_blit_frame`, `soa_pox_blit_cmds`, `soa_pox_blit_character_layered` (17 equipment slots in `layer_order[17] = {0,2,1,3,4,5,6,7,8,9,10,11,13,12,14,15,16}`, splitting back vs front layers via `back_layer_mask[128]` around `naked_asset_id` and `head_asset_id`), using `soa_rgb565_shade_blend` (`SOA_BLEND_OPAQUE=0`, `SOA_BLEND_SHADOW50=1`, `SOA_BLEND_ADDITIVE=2`, `SOA_BLEND_UI_RECT=3`, `SOA_BLEND_UI_GLYPH=4`).
- `src/c/platform_soc2d.c`: probes `/dev/ge2d`, `/dev/g2d`, `/dev/rga` with software fallback for `soa_soc2d_fill_rect_rgb565` and `soa_soc2d_blit_span_rgb565`.

**Path B (Vulkan Scanline-LUT RLE Decoder)**:
- `src/c/pox_gpu_init.c`, `src/c/pox_gpu_rle.c`, `src/c/pox_gpu_rle.h`, `src/c/pox_rle.vert`, `src/c/pox_rle.frag`:
- Zero-copy `.pak` import via `VK_EXT_external_memory_host` (`VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT`) -> `SOA_GPU_BACKEND_HOST_PTR` (`staging_memcpy_bytes = 0`), falling back to `SOA_GPU_BACKEND_STAGING_SSBO` (with `SOA_GPU_BACKEND_DMABUF` enum slot).
- 64 MB stride chunks (`SOA_GPU_CHUNK_SHIFT = 26u`, max `SOA_GPU_MAX_CHUNKS = 32u` descriptors in `pak_chunks[32]`, `+4 MB` overlap cap bounded by `maxStorageBufferRange`) to stay within `llvmpipe`'s `maxStorageBufferRange = 128 MB` limit.
- `VK_FORMAT_R32_UINT` render target (`fb_image`) + `prev_fb` SSBO (`binding = 1`) with `rp_clear` -> `rp_load` pipeline/image-buffer barriers for `SOA_BLEND_SHADOW50` and `SOA_BLEND_ADDITIVE`.
- `pox_rle.frag` executes identical scanline-LUT RLE decoding (opcodes `1`=span, `2`=signed `byte_skip/2`, `3`/else=stop) and integer `(r5*lr)/31`, `(g6*lg)/63`, `(b5*lb)/31` shading, yielding bit-identical RGB565 output to Path A.

**Display & Audio Runtime Modules** (wired in `Makefile` `RUNTIME_C_SRCS`):
- DRM/KMS (`src/c/platform_kms.c`): atomic KMS plane flips + `FB_DAMAGE_CLIPS` dirty-rect submission.
- SDL2 (`src/c/platform_sdl.c`): `SDL_WaitEventTimeout` idle-sleep controlled by `SoaSharedContext.world_idle_can_sleep` + `hud_dirty_gen` for `0.0%` idle CPU, plus UTF-8 umlaut (`äöüÄÖÜß`) glyph rendering.
- ALSA DMA & Audio (`src/c/audio_alsa_dma.c`, `src/c/audio_stream.c`): `SND_PCM_ACCESS_MMAP_INTERLEAVED` at `48 kHz` stereo with `4096`-frame periods (`48000 / 4096 = 11.72 < 12` IRQs/s), decoding `SoaAudioCmd` streams from `AUD1` (`codec=1` 48 kHz `S16_LE` SFX, `codec=2` 512B-block / 505-frame IMA ADPCM music).

## 4. v1.2 Combat & Companion Modernization

- True Tactical Pause (`SOA_IN_PAUSE`, `Save_World_Record.Paused`) + click order-queueing (`Queued_Order_Valid`, `Queued_Order_X`, `Queued_Order_Y`).
- 1-action stun/buckle input buffer (`Buffer_Action_During_Stun` / `Consume_Buffered_Action` via `Entity_Record.Buffered_Input`).
- `W` hot-swap weapon set (`SOA_IN_WEAPON_SWAP`, `Toggle_Weapon_Swap` swapping `Slot_Weapon`/`Slot_Shield` with `Alt_Weapon`/`Alt_Shield` and flipping `Using_Alt_Set`, triggering `Refresh_Hero_Stats`).
- 4-slot quick-cast bar (`SOA_IN_SKILL_1..4`, `Save_World_Record.Quick_Skills (0..3)`).
- Exact `Character.pas` derived math (`SoA.Combat.Recalculate_Stats` in `src/ada/soa-combat.adb`) and 25 Hz breakpoint UI (`Breakpoint_Summary`):
  - `Max_Hp := Base_Stats(13) + Tot.Stat_Mods(13) + 20 + (Constitution / 2)`
  - `Max_Mana := Base_Stats(14) + Tot.Stat_Mods(14) + 10 + (Mysticism / 2) + (Constitution / 4)`
  - `Attack_Bonus := Base_Stats(15) + Tot.Stat_Mods(15) + (Strength / 5) + (Coordination / 2) + Combat - (Restriction / 10)`
  - `Defense := Base_Stats(16) + Tot.Stat_Mods(16) + 10 + (Coordination / 2) + Combat - (Restriction / 10)`
  - `Bow_Bonus := Attack_Bonus + Coordination + (Perception / 2) + (Combat / 4) - (Restriction / 5)`
  - `Attack_Recovery := clamp(12 + Tot.Stat_Mods(7) - ((Coordination + Strength) / 10) + (Restriction / 10), 4, 63)`
  - `Hit_Recovery := max(2, 15 + Tot.Stat_Mods(8) - (Constitution / 4))`
  - `Cast_Recovery := max(4, 10 - ((Recharge_Rate - 10) / 5) + (Restriction / 25))`
  - `Threshold_Of_Pain := max(1, Max_Hp / 5)`
  - `Compute_Breakpoints`: `Attack_Speed_Next := 10 - ((Coordination + Strength) mod 10)`, `Hit_Recovery_Next := 4 - (Constitution mod 4)`, `Cast_Speed_Next := (if Recharge_Rate >= 20 then 0 else 20 - Recharge_Rate)`, `IAS_Tier := max(0, 12 - Attack_Recovery)`, `FHR_Tier := max(0, 15 - Hit_Recovery)`, `FCR_Tier := max(0, 10 - Cast_Recovery)`.
- 4 Companion Tactical Doctrines (`Companion_Doctrine`: `Hold_And_Ambush`, `Kite_Max_Range`, `Peel_For_Player`, `Cast_Threshold`, cycled via `SOA_IN_DOCTRINE` / `Cycle_Companion_Doctrine`) + Stealth Sync (`SOA_IN_STEALTH_SYNC`, `Stealth_Sync_Hold`).
- Anti-cheese balance (`SoA.Combat.Apply_Hit`):
  - Shadow close-range melee alert decay cone: `if Is_Melee and then Defender.Hp > 0 then Defender.Alert_Cone_Ticks := 75` (3.0 s at 25 Hz).
  - Champion/Boss diminishing CC returns (`Is_Champion` or `Is_Unique_Boss`): `CC_Count = 0 -> 100%`, `1 -> 50%`, `2 -> 25%`, `>= 3 -> 0 (immune)` (`CC / (2 ** CC_Count)`).

## 5. Six Diablo II Gameplay Loops & 20-Byte Procedural `Item_Instance`

Exact Ada `Item_Instance` layout (`SoA.Items`, `Convention => C, Size => 160` = 20 B):
- `Base_Id` (`U16`, 2B), `Affix_Prefix` (`U16`, 2B), `Affix_Suffix` (`U16`, 2B), `Affix_Extra1` (`U16`, 2B), `Affix_Extra2` (`U16`, 2B), `Roll_Seed` (`U16`, 2B), `Sockets : Socket_Ids_4` (`array (0..3) of U8`, `Pack, Size => 32`, 4B), `Durability` (`U16`, 2B), `Rarity_Flags` (`U16`, 2B):
  - bits `0..2`: `Rarity_Kind` (`0..6`: `Rarity_Normal`, `Rarity_Magic`, `Rarity_Rare`, `Rarity_Set`, `Rarity_Unique`, `Rarity_Crafted`, `Rarity_Oathword`)
  - bit `3`: `Flag_Identified` (`8`)
  - bit `4`: `Flag_Ethereal` (`16`, Battle-Worn `+35%` dmg/res, unrepairable — `Repair_Item` returns `Ok := False`)
  - bit `5`: `Flag_Is_Charm` (`32`)
  - bits `6..8`: `Socket_Count` (`0..4`, `* 64`)
  - bits `9..12`: `Oathword_Id` (`0..15`, `* 512`)
  - bits `13..15`: Reserved / `Set_Id`

Hardware `light_rgb565` tinting (`SoA.Affixes.Rarity_Tint_Rgb565`) with 0 extra `.pox` assets: Cold `16#5E5F#`, Flame `16#FA42#`, Ethereal `16#BDF7#`, Normal `16#FFFF#`, Magic `16#6B5F#`, Rare `16#FFE4#`, Set `16#3F88#`, Unique `16#FD20#`, Crafted `16#FBE0#`, Oathword `16#791F#`.

- Loop 1: Procedural Prefixes (`Max_Prefixes = 16`) & Suffixes (`Max_Suffixes = 16`).
- Loop 2: 16 Ancient Thance Runes (`1..16`: `Thal`, `Ral`, `Tir`, `El`, `Nef`, `Sol`, `Ort`, `Eth`, `Shael`, `Dol`, `Hel`, `Io`, `Lum`, `Ko`, `Fal`, `Jah`) + 8 Eurale Gems (`17..24`) -> 8 Cross-Class Oathwords (`Max_Oathwords = 8`, matched by `Match_Oathword`): `Shroud of Mithras-Bane` (`Jah+El+Sol`), `Emberwall` (`Ral+Tir`), `Voice of Frost` (`Thal+Ort+Dol`), `Keeper's Rhyme Ward` (`Shael+Eth`), `Bloodsteel` (`Fal+Sol+Dol`), `Starlight Edge` (`Lum+Ko+Hel`), `Citadel Bastion` (`El+Nef+Io+Hel`), `Voidpiercer` (`Eth+Tir+Shael`).
- Loop 3: Elerath's Alchemical Crucible (`Crucible_Recipe` in `Crucible_Transmute`, 5 recipes): `Recipe_Upgrade_3_Runes`, `Recipe_Punch_Socket_Rare` (500 Crowns, up to 4 sockets), `Recipe_Reroll_Magic`, `Recipe_Blood_Craft` (1 Monster Trophy + 250 Crowns), `Recipe_Mystic_Craft` (1 Monster Trophy + 250 Crowns).
- Loop 4: 6x4 Reliquary Charm Pouch (`Reliquary_W = 6`, `Reliquary_H = 4`, `Max_Reliquary = 24`, 12 `Charm_Def` types: 1x1 Signets, 1x2 Relics, 1x3 War-Standards) isolating passive charm bonuses from the `12x14` (`Max_Backpack_Items = 168`) main backpack.
- Loop 5: Champion Packs & Unique Warleaders (`Champion_Mod`: `Champ_Extra_Fast`, `Champ_Mana_Burn`, `Champ_Cursed_Hex`, `Champ_Totem_Shielded`, `Champ_Sniper`) + Quartermaster gambling (`SOA_IN_GAMBLE`, `Quartermaster_Gamble`, 500 Crowns).
- Loop 6: Overrun Sectors (rotating outer maps `3, 7, 11, 15, 19, 23` via `Rotate_Overrun_Sector` / `Is_Overrun_Map`) + 3 Ward-Sigil Uber Raids (`Collect_Ward_Sigil`, `Open_Uber_Raid`: `Uber_Astral_Mithras`, `Uber_Thance_Lich_Council`) + 3 Difficulty Tiers (`Siege` 100% -> `Blood_Siege` 175% -> `Doom_Of_Avalon` 280% via `Advance_Difficulty` & `Dynamic_TP_Scaling`) + 1,000-slot Shared Citadel Vault (`Vault_Deposit` / `Vault_Withdraw`) + toggleable `Ruleset_Mode` (`Classic_Purist` vs `ARPG_D2`).

## 6. 20-Mod Bilingual Mega-Avalon Merger & Campaign Tiers

- Bilingual `EN + DE` live switching (`SOA_IN_LANG_TOGGLE`, `SoaPakStringEntry` UTF-8 pool with cross-locale fallback, CP1252->UTF-8 + umlaut checks in `soa-pack`, `SoA.Cnv_VM` 4-byte bytecode interpreter over `CNV_OP_*` 0..38, `Dump_HUD_Text_EN_DE`).
- 20-mod overlay merger (`SoaPakModEntry`, `SoaPakBridgeEntry`, `--mods-dir` / `--mods-config mods.toml`, `SOA_PAK_FLAG_MEGA`, `tools/soa_pack_mods.c`).
- Tier 1 (Chapters 1–6 + Expansion Base / Content Mod / Kundschafter Mod / Tunnels of Avalon, `Switch_Class` Fighter/Scout/Battlemage, `Dynamic_TP_Scaling`), Tier 2 (`Bridge_Imprisonment_Transition` -> `Recovery_Vault` 64 slots + `Imprisonment_Trauma` -> `Recover_From_Imprisonment_Vault`, advances to Ch 7), Tier 3 (`Enter_Library_Chronicle` -> `Parent_Hero_Snapshot` + `Exit_Library_Chronicle`, `Rig_Kind`: `Rig_Human`, `Rig_Elf`, `Rig_ShaAhoul`, `Rig_Dwarf`).

## 7. Observed Verification Gates Table

| Gate | Phase | Status | Payload / Metrics |
| :--- | :--- | :--- | :--- |
| Gate 0 | Phase 0 (`142456b`) | `PASS` | `7,411` assets, `22,969` strings (`21,523` DE umlaut bytes), `850` items, `659` titles, `110` maps, `363` cnvs, payload SHA-256 `999f17f69870eea420e8c8b8e2fddfc60d12d360d7aa937a5d6713e1e3e5ff0d` |
| Gate 1 | Phase 1 (`e174279`) | `PASS` | `PHASE1_GATE_OK` (ASan/UBSan + `-O3 --wrap=malloc`), Path A == Path B bit-identical PPM SHA-256 `de79a9a01a77a67f432adbbd6b33e70897ae466f074b36232930c6db298fa4f7`, `HOST_PTR`, `staging_memcpy_bytes=0`, `0` hot-loop allocations |
| Gate 2 | Phase 2 (`bb489db`) | `PASS` | `PHASE2_CORE_OK` (`-O3 --wrap=malloc` + ASan/UBSan), `gprbuild` debug/release `0` warnings, `nm -u build/release/obj/soa*.o` `0` forbidden symbols, `20 B` `Item_Instance`, Oathwords/Crucible/Reliquary/Vault, EN/DE `.cnv` VM, A*, `50` arena resets (`0` post-init allocs) |
| Gate 3 | Phase 3 (`0a4abfd`) | `PASS` | `PHASE3_GATE_OK` (ASan/UBSan + `-O3 --wrap=malloc`), Ch 1 EN PPM `c216fe15df9470d90d4ac7c756b9a2ece2b6eb15795ee4b87ba9d1f6605f769a`, Ch 1 DE PPM `e3f590ac1766a9127e958c47772d266eb6ee4e111f4d7466fcba96a363229eda`, `avalon_maxrss=20,944 kB`, `VmHWM=19,876 kB` (`< 24 MB`), `ru_majflt=0`, `0` cursor HUD/world redraws, ALSA MMAP `4096` frames (`write_calls=0`) |
| Gate 4 | Phase 4 (`20e4bd9`) | `PASS` | `make test-phase4` (`ASan+UBSan+LSan` x2 deterministic `cmp`), `20` mods, `28` chapters, `6` bridges, 3-way `.lvl` merge `6ikeep01` (`props 3610->3612`, `spawns 33->35`, `triggers 20->22`, `lights 28->30`), `7,417` assets, `23,175` strings (`22,133` DE umlaut bytes), `890` items, `679` titles, `116` maps, `383` cnvs, SHA-256 `2938ebb40d1aa792856a2507ee718f7868aefcd4bbd6a8ef751fb3e35398a9df`, `--verify` exit `0` |
| Gate 5 | Phase 5 (`test-phase5`) | `PASS` | `PHASE5_MEGA_CAMPAIGN_OK` on `avalon_mega_1.pak` (`-O3 --wrap=malloc` `0` post-init allocs + ASan/UBSan), Tiers 1–3, Imprisonment Recovery Vault, Library Chronicle inheritance, Overrun Sectors, 3-Sigil Uber Raids, 3 Difficulty Tiers, Shared Vault cross-char transfer |
| Release Binary | `build/release/avalon` | `PASS` | `404,568` bytes (`< 600 KB`), `VmHWM=19,876 kB`, idle CPU `0.867 ms / 2002.5 ms` (`< 2 ms`), ALSA `11.72 < 12` IRQs/s, major faults `0`, `nm -u` clean |

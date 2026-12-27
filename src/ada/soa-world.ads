with System;
with SoA.Types;    use SoA.Types;
with SoA.Items;    use SoA.Items;
with SoA.Combat;   use SoA.Combat;
with SoA.Cnv_VM;   use SoA.Cnv_VM;
with SoA.Campaign; use SoA.Campaign;

package SoA.World is

   function Core_Init (Ctx_Ptr : System.Address) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_init";

   procedure Core_Tick (Ctx_Ptr : System.Address; Input_Ptr : System.Address)
     with Export => True, Convention => C, External_Name => "soa_core_tick";

   --  Ada runtime helpers exposed for clean Ada/C test harnesses & platform UI
   function Current_Lang return Lang_Kind;
   function Current_Ruleset return Ruleset_Mode;
   function Current_Hud_Dirty_Gen return U16;
   function Current_Paused return Boolean;
   function Player_Handle return Entity_Handle;
   procedure Load_Map_By_Id (Pak_Base : System.Address; Pak_Size : U64; Map_Idx : U32);
   procedure Quartermaster_Gamble (Seed : U16; Out_Item : out Item_Instance; Ok : out Boolean);
   procedure Cycle_Companion_Doctrine;
   function Current_Doctrine return Companion_Doctrine;
   function Active_Cnv_VM return Cnv_VM_State;
   function Hero_Combat_Stats return Combat_State;
   function Hero_Campaign return Campaign_State;
   procedure Get_Active_Gear (Out_Gear : out Hero_Gear_State);
   procedure Set_Active_Gear (G : Hero_Gear_State);
   procedure Dump_HUD_Text_EN_DE
     (Lang    : Lang_Kind;
      Out_Buf : out String;
      Out_Len : out Natural);

   function C_Get_Lang return U8
     with Export => True, Convention => C, External_Name => "soa_core_get_lang";

   function C_Get_Ruleset return U8
     with Export => True, Convention => C, External_Name => "soa_core_get_ruleset";

   function C_Get_Hud_Dirty_Gen return U16
     with Export => True, Convention => C, External_Name => "soa_core_get_hud_dirty_gen";

   function C_Is_Paused return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_is_paused";

   procedure C_Set_Paused (Paused : C_Bool)
     with Export => True, Convention => C, External_Name => "soa_core_set_paused";

   function C_Get_Doctrine return U8
     with Export => True, Convention => C, External_Name => "soa_core_get_doctrine";

   procedure C_Load_Map (Map_Idx : U32)
     with Export => True, Convention => C, External_Name => "soa_core_load_map";

   function C_Get_Hud_Banner
     (Lang    : U8;
      Out_Buf : System.Address;
      Cap     : U32) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_hud_banner";

   procedure C_Get_Breakpoints
     (Out_Atk_Rec  : System.Address;
      Out_Hit_Rec  : System.Address;
      Out_Cast_Rec : System.Address;
      Out_Restr    : System.Address)
     with Export => True, Convention => C, External_Name => "soa_core_get_breakpoints";

   function C_Run_Phase2_Selftest return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_run_phase2_selftest";

   function C_Run_Phase3_Selftest return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_run_phase3_selftest";

   function C_Run_Phase5_Selftest return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_run_phase5_selftest";

   procedure C_Get_State (Out_Ptr : System.Address)
     with Export => True, Convention => C, External_Name => "soa_core_get_state";

   function C_Get_Entities (Out_Arr : System.Address; Cap : U32) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_entities";

   function C_Get_Entities_With_Ids
     (Out_Arr : System.Address;
      Out_Ids : System.Address;
      Cap     : U32) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_entities_with_ids";

   function C_Get_Entity_Name_Id (Entity_Id : U32) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_entity_name_id";

   function C_Get_Cnv_Texts
     (Lang        : U8;
      Say_Buf     : System.Address;
      Say_Cap     : U32;
      Choices_Buf : System.Address;
      C_Stride    : U32;
      Max_Choices : U32;
      Out_Cnt     : System.Address) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_cnv_texts";

   procedure C_Set_Screen (Screen : U8)
     with Export => True, Convention => C, External_Name => "soa_core_set_screen";

   function C_Toggle_Combat return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_toggle_combat";

   procedure C_Start_New_Game
     (Hero_Class : U8;
      Ruleset    : U8;
      Difficulty : U8;
      Lang       : U8)
     with Export => True, Convention => C, External_Name => "soa_core_start_new_game";

   procedure C_Set_Hero_Appearance
     (Shirt_Color, Pants_Color, Hair_Color, Hair_Style, Beard : U8;
      Name_Ptr : System.Address)
     with Export => True, Convention => C, External_Name => "soa_core_set_hero_appearance";

   procedure C_Get_Hero_Appearance
     (Out_Shirt, Out_Pants, Out_Hair_Color, Out_Hair_Style, Out_Beard, Out_Name : System.Address;
      Name_Cap : U32)
     with Export => True, Convention => C, External_Name => "soa_core_get_hero_appearance";

   procedure C_Set_Active_Spell (Spell_Idx : U8)
     with Export => True, Convention => C, External_Name => "soa_core_set_active_spell";

   function C_Get_Active_Spell return U8
     with Export => True, Convention => C, External_Name => "soa_core_get_active_spell";

   procedure C_Set_Lang (Lang : U8)
     with Export => True, Convention => C, External_Name => "soa_core_set_lang";

   procedure C_Set_Ruleset (Ruleset : U8)
     with Export => True, Convention => C, External_Name => "soa_core_set_ruleset";

   procedure C_Set_Difficulty (Diff : U8)
     with Export => True, Convention => C, External_Name => "soa_core_set_difficulty";

   procedure C_Move_To (World_X : I32; World_Y : I32)
     with Export => True, Convention => C, External_Name => "soa_core_move_to";

   procedure C_Move_Dir (DX : I8; DY : I8)
     with Export => True, Convention => C, External_Name => "soa_core_move_dir";

   procedure C_Set_Auto_Pickup (Enabled : C_Bool)
     with Export => True, Convention => C, External_Name => "soa_core_set_auto_pickup";

   function C_Get_Auto_Pickup return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_get_auto_pickup";

   function C_Pop_Fx (Out_Arr : System.Address; Cap : U32) return U32
     with Export => True, Convention => C, External_Name => "soa_core_pop_fx";

   function C_Interact_Nearest return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_interact_nearest";

   function C_Attack_Nearest return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_attack_nearest";

   function C_Quick_Heal return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_quick_heal";

   function C_Cnv_Choose (Idx : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_cnv_choose";

   procedure C_Cnv_Close
     with Export => True, Convention => C, External_Name => "soa_core_cnv_close";

   function C_Get_Journal (Lang : U8; Out_Buf : System.Address; Cap : U32) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_journal";
   function C_Get_Merchant_Text (Lang : U8; Out_Buf : System.Address; Cap : U32) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_merchant_text";
   function C_Buy_Merchant_Item (Slot_Idx : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_buy_merchant_item";
   function C_Is_Merchant_Open return U8
     with Export => True, Convention => C, External_Name => "soa_core_is_merchant_open";
   procedure C_Close_Merchant
     with Export => True, Convention => C, External_Name => "soa_core_close_merchant";
   function C_Get_Door_Mask return U64
     with Export => True, Convention => C, External_Name => "soa_core_get_door_mask";

   function C_Spend_TP (Stat_Idx : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_spend_tp";

   function C_Refund_TP (Stat_Idx : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_refund_tp";

   procedure C_Weapon_Swap;
   pragma Export (C, C_Weapon_Swap, "soa_core_weapon_swap");

   function C_Socket_Oathword (Which_Oath : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_socket_oathword";

   function C_Crucible_Craft (Recipe_Id : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_crucible_craft";

   function C_Toggle_Reliquary_Charm (Charm_Idx : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_toggle_reliquary_charm";

   function C_Vault_Deposit_First return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_vault_deposit_first";

   function C_Vault_Withdraw_Last return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_vault_withdraw_last";

   function C_Gamble_Once
     (Out_Base_Id : System.Address;
      Out_Rarity  : System.Address;
      Out_Tint    : System.Address) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_gamble_once";

   function C_Trigger_Campaign_Action
     (Act_Id : U8;
      Arg    : U32) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_trigger_campaign_action";

   function C_Get_Status_Msg
     (Lang    : U8;
      Out_Buf : System.Address;
      Cap     : U32) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_status_msg";

   procedure C_Get_Fog_Grid
     (Out_Ptr : System.Address;
      Out_W   : System.Address;
      Out_H   : System.Address)
     with Export => True, Convention => C, External_Name => "soa_core_get_fog_grid";

   function C_Get_Hero_Rig_Layers (Out_17 : System.Address) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_hero_rig_layers";

   function C_Get_Equip_Items (Out_17 : System.Address) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_equip_items";

   function C_Get_Backpack_Items (Out_Arr : System.Address; Cap : U32) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_backpack_items";

   function C_Get_Ground_Items (Out_Arr : System.Address; Cap : U32) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_ground_items";

   function C_Get_Item_Effective_Stats
     (Zone, Idx : U8; Out_Min, Out_Max, Out_Def, Out_Res_Pct, Out_Charm : System.Address) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_get_item_effective_stats";

   function C_Is_Container_Open return U8
     with Export => True, Convention => C, External_Name => "soa_core_is_container_open";

   procedure C_Close_Container
     with Export => True, Convention => C, External_Name => "soa_core_close_container";

   function C_Get_Container_Items (Out_Arr : System.Address; Cap : U32) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_container_items";

   function C_Container_Take (Slot_Idx : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_container_take";

   function C_Container_Take_All return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_container_take_all";

   procedure C_Get_Container_Grid (Out_W : System.Address; Out_H : System.Address)
     with Export => True, Convention => C, External_Name => "soa_core_get_container_grid";

   function C_Container_Put_Backpack (Bp_Idx : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_container_put_backpack";

   function C_Container_Put_All return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_container_put_all";

   function C_Inv_Equip_Backpack (Bp_Idx : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_inv_equip_backpack";

   function C_Inv_Unequip_Slot (Equip_Slot : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_inv_unequip_slot";

   function C_Inv_Drop_Backpack (Bp_Idx : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_inv_drop_backpack";

   function C_Inv_Move_Backpack (Bp_Idx : U8; GX : U8; GY : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_inv_move_backpack";

   function C_Pickup_Ground_Idx (Idx : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_pickup_ground_idx";

   function C_Interact_At (World_X : I32; World_Y : I32) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_interact_at";

   procedure C_Get_Vault_Span (Out_Ptr : System.Address; Out_Bytes : System.Address)
     with Export => True, Convention => C, External_Name => "soa_core_get_vault_span";

   procedure C_Get_Save_Span (Out_Ptr : System.Address; Out_Bytes : System.Address)
     with Export => True, Convention => C, External_Name => "soa_core_get_save_span";

   function C_Validate_Save_Buffer (Buf : System.Address; Byte_Len : U32) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_validate_save_buffer";

   function C_Validate_Vault_Buffer (Buf : System.Address; Byte_Len : U32) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_validate_vault_buffer";

   function C_Get_Legacy_Save_Bytes return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_legacy_save_bytes";

   procedure C_Post_Load_Refresh
     with Export => True, Convention => C, External_Name => "soa_core_post_load_refresh";

   procedure C_Get_Combat_Details (Out_Det : System.Address)
     with Export => True, Convention => C, External_Name => "soa_core_get_combat_details";

   function C_Get_Spellbook
     (Lang : U8; Out_30, Out_Learned_Mask, Out_Quick_4, Out_Buff_Ticks_10 : System.Address) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_spellbook";

   function C_Learn_Spell (Spell_Id : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_learn_spell";

   function C_Bind_Quick_Spell (Slot_0_3, Spell_Id : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_bind_quick_spell";

   function C_Get_Merchant_Items (Out_Arr, Out_Prices : System.Address; Cap : U32) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_merchant_items";

   function C_Get_Backpack_Sell_Price (Bp_Idx : U8) return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_backpack_sell_price";

   function C_Merchant_Buy_Idx (Merch_Idx : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_merchant_buy_idx";

   function C_Merchant_Sell_Backpack (Bp_Idx : U8) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_merchant_sell_backpack";

   procedure C_Take_Script_Events (Out_Ev : System.Address)
     with Export => True, Convention => C, External_Name => "soa_core_take_script_events";

   procedure C_Peek_Script_Events (Out_Ev : System.Address)
     with Export => True, Convention => C, External_Name => "soa_core_peek_script_events";

   function C_Is_Trainer_Open return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_is_trainer_open";

   procedure C_Close_Trainer
     with Export => True, Convention => C, External_Name => "soa_core_close_trainer";

   function C_Get_Legacy_Save_Bytes_V109 return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_legacy_save_bytes_v109";

   function C_Get_Legacy_Save_Bytes_V130 return U32
     with Export => True, Convention => C, External_Name => "soa_core_get_legacy_save_bytes_v130";

   function C_Apply_Imported_Sav (Sav_Ptr : System.Address; Sav_Bytes : U32) return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_apply_imported_sav";

   function C_Respawn_Hero return C_Bool
     with Export => True, Convention => C, External_Name => "soa_core_respawn_hero";

end SoA.World;

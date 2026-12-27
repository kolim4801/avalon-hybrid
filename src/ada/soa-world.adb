with Interfaces; use Interfaces;
with System.Storage_Elements;
with SoA.ABI; use SoA.ABI;
with SoA.Entities; use SoA.Entities;
with SoA.Arenas;
with SoA.Animation;
with SoA.Affixes;
with SoA.Pathfinding;
with SoA.Spells;

package body SoA.World is
   use System;
   use System.Storage_Elements;

   function To_Lower_Latin1 (C : Character) return Character is
      P : constant Natural := Character'Pos (C);
   begin
      return (if C in 'A' .. 'Z' or else P in 16#C0# .. 16#D6# | 16#D8# .. 16#DE#
              then Character'Val (P + 32) else C);
   end To_Lower_Latin1;

   function Find_Substr (Haystack, Needle : String) return Natural is
   begin
      if Needle'Length = 0 or else Needle'Length > Haystack'Length then
         return 0;
      end if;
      for I in Haystack'First .. Haystack'Last - (Needle'Length - 1) loop
         if Haystack (I .. I + (Needle'Length - 1)) = Needle then
            return I;
         end if;
      end loop;
      return 0;
   end Find_Substr;

   type Quick_Skills_Arr is array (0 .. 3) of U16;
   type Waypoint_Arr is array (0 .. 31) of I32;
   type Quest_Arr is array (0 .. 31) of U32;
   type Spell_Cd_Arr is array (1 .. 4) of U16;
   Tile_W : constant := 64;
   Tile_H : constant := 32;

   Max_Containers      : constant := 64;
   Max_Container_Items : constant := 24;
   Max_Saved_Containers : constant := 64;
   type Container_Loot_Arr is array (0 .. Max_Container_Items - 1) of SoA.Items.Item_Instance;
   type Container_Coord_Arr is array (0 .. Max_Container_Items - 1) of U8;
   type Container_Grid_Mat is array (0 .. 13, 0 .. 13) of U8;
   type Container_Slot_Rec is record
      Used         : Boolean := False;
      Ent_Slot     : U16     := Invalid_Idx_U16;
      Spawn_Ordinal : U16    := 0;
      Asset_Id     : U32     := Invalid_Asset_Id;
      Closed_Frame : U16     := 0;
      Open_Frame   : U16     := 0;
      Opened       : Boolean := False;
      Modified     : Boolean := False;
      Item_Count   : U8      := 0;
      Grid_W       : U8      := 14;
      Grid_H       : U8      := 14;
      Radius       : I32     := 24;
      Items        : Container_Loot_Arr := (others => <>);
      Item_X       : Container_Coord_Arr := (others => 0);
      Item_Y       : Container_Coord_Arr := (others => 0);
      Item_W       : Container_Coord_Arr := (others => 0);
      Item_H       : Container_Coord_Arr := (others => 0);
      Grid_Cells   : Container_Grid_Mat := (others => (others => 255));
   end record;

   Containers : array (0 .. Max_Containers - 1) of Container_Slot_Rec;
   Live_Blockers : SoA.Pathfinding.Blocker_Arr;
   Door_Auto_Cd : array (0 .. 63) of U8 := (others => 0);
   Door_Triggers : array (0 .. 63) of U16 := (others => Invalid_Idx_U16);
   Last_Fog_Bytes : U64 := 0;
   Fog_Gen : U32 := 0;
   Direct_Move_Accum : I32 := 0;
   Blockers_Dirty : Boolean := True;
   Hero_Stop_Grace : U8 := 0;
   Hp_Regen_Acc : I32 := 0;
   Mana_Regen_Acc : I32 := 0;
   Pending_Quick_Heal : Boolean := False;
   Summon_Ticks : array (0 .. 3) of U16 := (others => 0);
   Summon_Slots : array (0 .. 3) of U16 := (others => Invalid_Idx_U16);
   Summon_Gens : array (0 .. 3) of U16 := (others => 0);
   Pending_Autosave : Boolean := False;
   Pending_Closing_Movie : Boolean := False;
   type Adventure_Log_Arr is array (0 .. 63) of U32;
   Trainer_Open : Boolean := False;
   Active_Merchant_Slot : U16 := Invalid_Idx_U16;
   Active_Cnv_Npc_Slot : U16 := Invalid_Idx_U16;
   Max_Merchant_Stock : constant := 32;
   type Merchant_Items_Arr is array (0 .. Max_Merchant_Stock - 1) of Item_Instance;
   Max_Merchant_Caches : constant := 32;
   type Merchant_Cache_Rec is record
      Used : Boolean := False;
      Map_Idx : U32 := Invalid_Asset_Id;
      Npc_Slot : U16 := Invalid_Idx_U16;
      Count : U8 := 0;
      Items : Merchant_Items_Arr := (others => <>);
   end record;
   type Merchant_Cache_Arr is array (0 .. Max_Merchant_Caches - 1) of Merchant_Cache_Rec;
   type Spell_Cd_30_Arr is array (1 .. 30) of U16;
   Active_Cache_Idx : Natural := Max_Merchant_Caches;
   Merchant_Stock : Merchant_Items_Arr := (others => <>);
   Merchant_Count : U8 := 0;
   Npc_Spawn_Ordinals : array (0 .. Max_Entities - 1) of U16 := (others => Invalid_Idx_U16);
   Forget_Ticks : array (0 .. Max_Entities - 1) of U16 := (others => 0);

   type Saved_Container is record
      Map_Idx       : U32 := 0;
      Spawn_Ordinal : U16 := 0;
      Opened        : Boolean := False;
      Item_Count    : U8 := 0;
      Items         : Container_Loot_Arr := (others => <>);
      Item_X, Item_Y, Item_W, Item_H : Container_Coord_Arr := (others => 0);
   end record;
   type Saved_Container_Array is array (0 .. Max_Saved_Containers - 1) of Saved_Container;

   procedure Door_Center_Px (Tr : Lvl_Trigger; CX, CY : out I32) is
      Lo, Hi : U16;
   begin
      if Tr.Pad = 0 then
         CX := I32(Tr.Tile_X0) * 64 + 32;
         CY := I32(Tr.Tile_Y0) * 32 + 16;
      else
         Lo := U16(Tr.Pad and 16#FFFF#);
         Hi := U16(Shift_Right(Tr.Pad, 16));
         CX := (if Lo >= 16#8000# then I32(Lo) - 65536 else I32(Lo));
         CY := (if Hi >= 16#8000# then I32(Hi) - 65536 else I32(Hi));
      end if;
   end Door_Center_Px;

   Spell_Fireball_Id, Spell_Frost_Id, Spell_Lightning_Id, Spell_Heal_Id, Spell_Hold_Id, Small_Sack_Id : U32 := Invalid_Asset_Id;
   Summon_Rat_Id, Summon_Wolf_Id, Summon_Great_Wolf_Id : U32 := Invalid_Asset_Id;

   type SoA_Combat_Fx_C is record
      X, Y  : I32 := 0;
      Value : I16 := 0;
      Kind  : U8 := 0;
      Pad   : U8 := 0;
   end record with Convention => C, Size => 96;
   pragma Compile_Time_Error (SoA_Combat_Fx_C'Size /= 12 * 8, "SoA_Combat_Fx_C must be 12B");
   type Combat_Fx_Arr is array (0 .. 31) of SoA_Combat_Fx_C;

   type Save_World_Record is record
      Campaign          : Campaign_State;
      Gear              : Hero_Gear_State;
      Combat            : Combat_State;
      Paused            : Boolean := False;
      Combat_On         : Boolean := False;
      Stealth_Sync      : Boolean := False;
      Doctrine          : Companion_Doctrine := Hold_And_Ambush;
      Quick_Skills      : Quick_Skills_Arr := (1, 2, 5, 6);
      Cur_Map_Idx       : U32 := 0;
      Tick_Counter      : U32 := 0;
      Hud_Dirty         : U16 := 1;
      Last_Buttons      : U32 := 0;
      Rng_Seed          : U16 := 1337;
      Screen_Mode       : U8 := 2;
      Cur_Lvl_Asset     : U32 := Invalid_Asset_Id;
      Cur_Map_W         : U16 := 0;
      Cur_Map_H         : U16 := 0;
      Cur_Lvl_Off       : U64 := 0;
      Cur_Lvl_Sz        : U32 := 0;
      Cur_Col_Off       : U32 := 0;
      Cur_Map_Flags    : U16 := 0;
      Cur_Los_Off      : U32 := 0;
      Fog_Last_X       : I32 := -9999;
      Fog_Last_Y       : I32 := -9999;
      Active_Container : U8  := 255;
      Cur_Map_Name_Str  : U32 := 0;
      Player_Pox_Id     : U32 := Invalid_Asset_Id;
      Oathword_Item     : Item_Instance;
      Has_Oathword      : Boolean := False;
      Active_Charm_Mask : U8 := 0;
      Status_EN         : String (1 .. 128) := (others => ' ');
      Status_EN_Len     : Natural := 0;
      Status_DE         : String (1 .. 128) := (others => ' ');
      Status_DE_Len     : Natural := 0;
      Hero_Base         : Stat_Mod_Array := (others => 0);
      Has_Hero_Base     : Boolean := False;
      Party_Joined      : Boolean := False;
      Path_X, Path_Y    : Waypoint_Arr := (others => 0);
      Path_Len          : U8 := 0;
      Path_Idx          : U8 := 0;
      Target_Enemy_Slot : U16 := Invalid_Idx_U16;
      Target_Door_Idx   : U16 := Invalid_Idx_U16;
      Target_Npc_Slot   : U16 := Invalid_Idx_U16;
      Target_Chest_Slot : U16 := Invalid_Idx_U16;
      Door_Open_Mask    : U64 := 0;
      Title_Bits        : SoA.Cnv_VM.Title_Bitset := (others => 0);
      Active_Quests     : Quest_Arr := (others => 0);
      Active_Quest_Count : U8 := 0;
      Merchant_Open     : Boolean := False;
      Spell_Cd          : Spell_Cd_Arr := (others => 0);
      Proj_Cd           : U16 := 0;
      Shadow_Ticks      : U16 := 0;
      Fx                : Combat_Fx_Arr := (others => (others => <>));
      Fx_Head, Fx_Count : U8 := 0;
      Direct_Move_X, Direct_Move_Y : I8 := 0;
      Auto_Pickup       : Boolean := True;
      Saved_Container_Count : U8 := 0;
      Arpg_Starter_Granted : Boolean := False;
      Saved_Containers      : Saved_Container_Array;
      Hero_Shirt_Color  : U8 := 0; --  0 .. 5
      Hero_Pants_Color  : U8 := 0; --  0 .. 5
      Hero_Hair_Color   : U8 := 0; --  0 .. 3
      Hero_Hair_Style   : U8 := 0; --  0 .. 3
      Hero_Beard        : U8 := 0; --  0 .. 1
      Active_Spell      : U8 := 1; --  1 .. 4
      Hero_Name         : String (1 .. 24) := "Hero                    ";
      Hero_Name_Len     : U8 := 0; --  Use the localized default ("Hero"/"Held").
      Learned_Spells_Mask : U32 := SoA.Spells.Starter_Spells_Mask;
      Buff_Ticks          : Buff_Ticks_Array_10 := (others => 0);
      Death_Screen_Id     : U8 := 0;
      Max_Party_Size      : U8 := 3;
      Hero_Frozen         : Boolean := False;
      Fade_Ticks          : U8 := 0;
      Spell_Cd_30         : Spell_Cd_30_Arr := (others => 0);
      Merchant_Caches     : Merchant_Cache_Arr := (others => <>);
      Adventure_Log       : Adventure_Log_Arr := (others => 0);
      Adventure_Count     : U8 := 0;
   end record;
   Import_Rollback_Save : Save_World_Record;
   pragma Suppress_Initialization (Import_Rollback_Save);

   pragma Compile_Time_Error
     (Save_World_Record'Size > 524_288 * 8, "Save_World_Record exceeds 512 KB Save_Slab");

   type Lvl_Diag_Header is record
      Start_X        : I32;
      Start_Y        : I32;
      Diag_Count     : U32;
      Diag_Tile_Base : U32;
   end record with Convention => C, Size => 128;

   type SoA_Core_State_C is record
      Player_X          : I32 := 0;
      Player_Y          : I32 := 0;
      Target_X          : I32 := 0;
      Target_Y          : I32 := 0;
      Hp                : I32 := 24;
      Max_Hp            : I32 := 24;
      Mana              : I32 := 13;
      Max_Mana          : I32 := 13;
      Crowns            : U32 := 0;
      Training_Pts      : U32 := 0;
      Atk_Rec           : I32 := 10;
      Hit_Rec           : I32 := 12;
      Cast_Rec          : I32 := 10;
      Restr             : I32 := 0;
      Atk_Next          : I32 := 0;
      Hit_Next          : I32 := 0;
      Cast_Next         : I32 := 0;
      Attack_Bonus      : I32 := 0;
      Defense           : I32 := 0;
      Str_Val           : I32 := 11;
      Coord_Val         : I32 := 9;
      Const_Val         : I32 := 9;
      Perc_Val          : I32 := 7;
      Charm_Val         : I32 := 9;
      Myst_Val          : I32 := 2;
      Combat_Val        : I32 := 15;
      Stealth_Val       : I32 := 5;
      Cur_Map_Idx       : U32 := 0;
      Lvl_Asset_Id      : U32 := Invalid_Asset_Id;
      Cur_Map_Name_Str  : U32 := 0;
      Map_Width         : U16 := 0;
      Map_Height        : U16 := 0;
      Chapter_Id        : U16 := 1;
      Queued_Order_X    : U16 := 0;
      Queued_Order_Y    : U16 := 0;
      Player_Frame      : U16 := 0;
      Player_Tint       : U16 := 16#FFFF#;
      Overrun_Map_Idx   : U16 := 0;
      Recovery_Count    : U16 := 0;
      Backpack_Count    : U16 := 0;
      Reliquary_Count   : U16 := 0;
      Vault_Used_Count  : U16 := 0;
      Screen_Mode       : U8 := 2;
      Lang              : U8 := 0;
      Ruleset           : U8 := 0;
      Difficulty        : U8 := 0;
      Hero_Class        : U8 := 0;
      Rig_Kind_Val      : U8 := 0;
      Paused            : U8 := 0;
      Queued_Order_Valid: U8 := 0;
      Weapon_Swapped    : U8 := 0;
      Doctrine          : U8 := 0;
      Stealth_Sync      : U8 := 0;
      Combat_On         : U8 := 0;
      Stun_Ticks        : U8 := 0;
      Buffered_Action   : U8 := 0;
      Player_Facing     : U8 := 5;
      Cnv_Active        : U8 := 0;
      Cnv_Choices       : U8 := 0;
      Ward_Sigils       : U8 := 0;
      Active_Uber       : U8 := 0;
      In_Chronicle      : U8 := 0;
      Imprison_Trauma   : U8 := 0;
      Oathword_Id       : U8 := 0;
      Oath_Sockets      : U8 := 0;
      Trophies          : U8 := 0;
      Runes_Total       : U8 := 0;
      Shadow_Active     : U8 := 0;
      Flame_Thorns      : U8 := 0;
      Pad0              : U8 := 0;
   end record with Convention => C, Size => 1376;
   pragma Compile_Time_Error (SoA_Core_State_C'Size /= 172 * 8, "SoA_Core_State_C must be 172B");

   type SoA_Entity_Snap_C is record
      X           : I32 := 0;
      Y           : I32 := 0;
      Hp          : I32 := 0;
      Max_Hp      : I32 := 0;
      Asset_Id    : U32 := Invalid_Asset_Id;
      Frame_Idx   : U16 := 0;
      Tint_Rgb565 : U16 := 16#FFFF#;
      Cnv_Id      : U16 := Invalid_Idx_U16;
      Kind        : U8 := 0;
      Facing      : U8 := 5;
      Is_Champion : U8 := 0;
      Champ_Trait : U8 := 0;
      Doctrine    : U8 := 0;
      Alert_Ticks : U8 := 0;
   end record with Convention => C, Size => 256;
   pragma Compile_Time_Error (SoA_Entity_Snap_C'Size /= 32 * 8, "SoA_Entity_Snap_C must be 32B");

   Pak_Header_Cache : Pak_Header;
   Has_Pak_Cache    : Boolean := False;
   Last_Ctx_Addr    : System.Address := System.Null_Address;
   Player_Ent       : Entity_Handle := (Idx => 0, Gen => 0);
   Companion_Ent    : Entity_Handle := (Idx => 0, Gen => 0);
   Cnv_State        : Cnv_VM_State;
   Cnv_Speaker_Name_Id : U32 := 0;
   Sfx_Sword_Id, Sfx_Arrow_Id, Sfx_Grunt_Id, Sfx_Kill_Id,
     Sfx_Heal_Id, Sfx_Freeze_Id, Sfx_Fire_Id, Sfx_Shadow_Id,
     Sfx_Door_Id : U32 := Invalid_Asset_Id;
   Sfx_Bow_Id, Sfx_Fire_Hit_Id, Sfx_Charge_Id, Sfx_Aura_Id,
     Sfx_Death_Id, Sfx_Push_Id, Sfx_Shrapnel_Id, Sfx_Chest_Id : U32 := Invalid_Asset_Id;

   function Fallback_Sfx (Primary, Backup : U32) return U32 is
     (if Primary /= Invalid_Asset_Id then Primary else Backup);

   procedure Find_Container_Space (CI : Natural; W, H : U8; Out_X, Out_Y : out U8; Found : out Boolean) is
      Ok : Boolean;
   begin
      Out_X := 0;
      Out_Y := 0;
      Found := False;
      if W = 0 or else H = 0 or else W > Containers (CI).Grid_W
        or else H > Containers (CI).Grid_H then return; end if;
      for GY in 0 .. Natural (Containers (CI).Grid_H) - Natural (H) loop
         for GX in 0 .. Natural (Containers (CI).Grid_W) - Natural (W) loop
            Ok := True;
            for DY in 0 .. Natural (H) - 1 loop
               for DX in 0 .. Natural (W) - 1 loop
                  if Containers (CI).Grid_Cells (GX + DX, GY + DY) /= 255 then
                     Ok := False;
                  end if;
               end loop;
            end loop;
            if Ok then
               Out_X := U8 (GX);
               Out_Y := U8 (GY);
               Found := True;
               return;
            end if;
         end loop;
      end loop;
   end Find_Container_Space;

   procedure Mark_Container_Item (C : in out Container_Slot_Rec; I : Natural) is
      X : constant Natural := Natural (C.Item_X (I));
      Y : constant Natural := Natural (C.Item_Y (I));
      W : constant Natural := Natural (C.Item_W (I));
      H : constant Natural := Natural (C.Item_H (I));
   begin
      for GY in Y .. Y + H - 1 loop
         for GX in X .. X + W - 1 loop
            C.Grid_Cells (GX, GY) := U8 (I);
         end loop;
      end loop;
   end Mark_Container_Item;

   procedure Spawn_Ground_Item (Item : Item_Instance; E : Entity_Record; Ok : out Boolean);
   procedure Spawn_Ground_Item (Item : Item_Instance; E : Entity_Record);

   procedure Item_Box
     (Ctx : SoA_Shared_Context; Base_Id : U16; W, H : out U16; Fallback : U16 := 1);

   procedure Rebuild_Container_Grid (Ctx : SoA_Shared_Context; CI : Natural) is
      IW, IH   : U8;
      GX, GY   : U8;
      Found    : Boolean;
      Kept     : Natural := 0;
      Ent_Slot : constant U16 := Containers (CI).Ent_Slot;
      Prev_W, Prev_H : array (0 .. Max_Container_Items - 1) of U8;
   begin
      for I in Prev_W'Range loop
         Prev_W (I) := Containers (CI).Item_W (I);
         Prev_H (I) := Containers (CI).Item_H (I);
      end loop;
      Containers (CI).Grid_Cells := (others => (others => 255));
      Containers (CI).Item_X := (others => 0);
      Containers (CI).Item_Y := (others => 0);
      Containers (CI).Item_W := (others => 0);
      Containers (CI).Item_H := (others => 0);
      for I in 0 .. Natural (Containers (CI).Item_Count) - 1 loop
         if Is_Charm (Containers (CI).Items (I)) then
            declare
               IW_Def, IH_Def : U8 := 1;
               IR : Item_Record;
               IR_Ok : Boolean;
               Legacy_Match : Boolean := False;
            begin
               if Containers (CI).Items (I).Affix_Prefix <= SoA.Affixes.Max_Charms then
                  declare
                     Def : constant SoA.Affixes.Charm_Def :=
                       SoA.Affixes.Get_Charm (U8 (Containers (CI).Items (I).Affix_Prefix));
                  begin
                     IW_Def := U8'Max (1, U8'Min (Containers (CI).Grid_W, Def.Width));
                     IH_Def := U8'Max (1, U8'Min (Containers (CI).Grid_H, Def.Height));
                  end;
               end if;
               if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address then
                  Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
                                    U32 (Containers (CI).Items (I).Base_Id), IR, IR_Ok);
                  Legacy_Match := IR_Ok and then
                    ((Natural (Prev_W (I)) = Natural'Max (1, Natural'Min (Natural (Containers (CI).Grid_W),
                       Natural'Min (Natural (Backpack_W), Natural (IR.Inv_W))))
                      and then Natural (Prev_H (I)) = Natural'Max (1, Natural'Min (Natural (Containers (CI).Grid_H),
                       Natural'Min (Natural (Backpack_H), Natural (IR.Inv_H)))))
                     or else
                     (Natural (Prev_W (I)) = Natural'Max (1, Natural'Min (Natural (Containers (CI).Grid_W), Natural (IR.Inv_W)))
                      and then Natural (Prev_H (I)) = Natural'Max (1, Natural'Min (Natural (Containers (CI).Grid_H), Natural (IR.Inv_H)))));
               end if;
               if (Prev_W (I) = 1 and then Prev_H (I) = 1)
                 or else (Prev_W (I) = IW_Def and then Prev_H (I) = IH_Def)
                 or else Legacy_Match
               then
                  IW := Prev_W (I);
                  IH := Prev_H (I);
               else
                  IW := IW_Def;
                  IH := IH_Def;
               end if;
            end;
         else
            declare
               BW, BH : U16;
            begin
               Item_Box (Ctx, Containers (CI).Items (I).Base_Id, BW, BH, Fallback => 1);
               IW := U8 (U16'Min (U16 (Containers (CI).Grid_W), BW));
               IH := U8 (U16'Min (U16 (Containers (CI).Grid_H), BH));
            end;
         end if;
         Find_Container_Space (CI, IW, IH, GX, GY, Found);
         if Found then
            Containers (CI).Items (Kept) := Containers (CI).Items (I);
            Containers (CI).Item_X (Kept) := GX;
            Containers (CI).Item_Y (Kept) := GY;
            Containers (CI).Item_W (Kept) := IW;
            Containers (CI).Item_H (Kept) := IH;
            Mark_Container_Item (Containers (CI), Kept);
            Kept := Kept + 1;
         else
            declare
               Drop_Pos : Entity_Record;
               Pos_Ok   : Boolean := False;
               Drop_Ok  : Boolean;
            begin
               if Slot_Is_Valid (Ent_Slot) then
                  Get_Entity (Slot_Handle (Ent_Slot), Drop_Pos, Pos_Ok);
               end if;
               if not Pos_Ok or else Drop_Pos.Kind /= Kind_Chest then
                  Get_Entity (Player_Ent, Drop_Pos, Pos_Ok);
               end if;
               Spawn_Ground_Item
                 (Containers (CI).Items (I),
                  (X_Px => (if Pos_Ok then Drop_Pos.X_Px else 0),
                   Y_Px => (if Pos_Ok then Drop_Pos.Y_Px else 0),
                   Target_X => (if Pos_Ok then Drop_Pos.X_Px else 0),
                   Target_Y => (if Pos_Ok then Drop_Pos.Y_Px else 0),
                   Pox_Asset_Id => Small_Sack_Id, others => <>), Drop_Ok);
               if Drop_Ok then
                  Containers (CI).Modified := True;
               else
                  Containers (CI).Items (Kept) := Containers (CI).Items (I);
                  Containers (CI).Item_X (Kept) := 255; Containers (CI).Item_Y (Kept) := 255;
                  Containers (CI).Item_W (Kept) := IW; Containers (CI).Item_H (Kept) := IH;
                  Kept := Kept + 1;
               end if;
            end;
         end if;
      end loop;
      for I in Kept .. Max_Container_Items - 1 loop
         Containers (CI).Items (I) := (others => <>);
      end loop;
      Containers (CI).Item_Count := U8 (Kept);
   end Rebuild_Container_Grid;

   function Find_Saved_Container
     (S : Save_World_Record; Map_Idx : U32; Spawn_Ordinal : U16) return Natural
   is
   begin
      for I in 0 .. Natural (U8'Min (S.Saved_Container_Count, Max_Saved_Containers)) - 1 loop
         if S.Saved_Containers (I).Map_Idx = Map_Idx
           and then S.Saved_Containers (I).Spawn_Ordinal = Spawn_Ordinal
         then
            return I;
         end if;
      end loop;
      return Max_Saved_Containers;
   end Find_Saved_Container;

   procedure Snapshot_Containers (S : in out Save_World_Record) is
      Idx : Natural;
   begin
      if S.Cur_Lvl_Asset = Invalid_Asset_Id then return; end if;
      for C of Containers loop
         if C.Used and then (C.Opened or else C.Modified) then
            Idx := Find_Saved_Container (S, S.Cur_Map_Idx, C.Spawn_Ordinal);
            if Idx = Max_Saved_Containers and then S.Saved_Container_Count < Max_Saved_Containers then
               Idx := Natural (S.Saved_Container_Count);
               S.Saved_Container_Count := S.Saved_Container_Count + 1;
            end if;
            if Idx < Max_Saved_Containers then
               S.Saved_Containers (Idx) :=
                 (Map_Idx => S.Cur_Map_Idx, Spawn_Ordinal => C.Spawn_Ordinal,
                  Opened => C.Opened, Item_Count => C.Item_Count, Items => C.Items,
                  Item_X => C.Item_X, Item_Y => C.Item_Y, Item_W => C.Item_W, Item_H => C.Item_H);
            end if;
         end if;
      end loop;
   end Snapshot_Containers;

   type Cont_Occ_Grid is array (0 .. 13, 0 .. 13) of Boolean;

   function Has_Free_Rect (Occ : Cont_Occ_Grid; GW, GH, W, H : Natural) return Boolean is
      Free : Boolean;
   begin
      if W = 0 or else H = 0 or else W > GW or else H > GH then
         return False;
      end if;
      for GY in 0 .. GH - H loop
         for GX in 0 .. GW - W loop
            Free := True;
            for Y in GY .. GY + H - 1 loop
               for X in GX .. GX + W - 1 loop
                  if Occ (X, Y) then Free := False; exit; end if;
               end loop;
               exit when not Free;
            end loop;
            if Free then return True; end if;
         end loop;
      end loop;
      return False;
   end Has_Free_Rect;

   function Restore_Container (S : Save_World_Record; C : in out Container_Slot_Rec; Needs_Rebuild : out Boolean)
      return Boolean
   is
      Idx : constant Natural := Find_Saved_Container (S, S.Cur_Map_Idx, C.Spawn_Ordinal);
   begin
      Needs_Rebuild := False;
      if Idx = Max_Saved_Containers then return False; end if;
      declare
         Saved : Saved_Container renames S.Saved_Containers (Idx);
         Occ : Cont_Occ_Grid := (others => (others => False));
         GW : constant Natural := Natural (C.Grid_W);
         GH : constant Natural := Natural (C.Grid_H);
         Placed_Count : Natural := 0;
         Overflow_Count : Natural := 0;
      begin
         if not Saved.Opened'Valid or else Saved.Item_Count > Max_Container_Items then
            return False;
         end if;
         for I in 0 .. Natural (Saved.Item_Count) - 1 loop
            if Saved.Item_X (I) = 255 and then Saved.Item_Y (I) = 255 then
               if Natural (Saved.Item_W (I)) not in 1 .. GW or else Natural (Saved.Item_H (I)) not in 1 .. GH then
                  return False;
               end if;
               Overflow_Count := Overflow_Count + 1;
            elsif Saved.Item_W (I) = 0 and then Saved.Item_H (I) = 0 then
               -- Legacy 0x0 entries pass validation after Valid_Item and trigger a
               -- rebuild on load, ensuring they have selectable grid cells.
               Needs_Rebuild := True;
               if Natural (Saved.Item_X (I)) > GW or else Natural (Saved.Item_Y (I)) > GH then
                  return False;
               end if;
            else
               if Natural (Saved.Item_W (I)) not in 1 .. GW or else Natural (Saved.Item_H (I)) not in 1 .. GH
                 or else Natural (Saved.Item_X (I)) + Natural (Saved.Item_W (I)) > GW
                 or else Natural (Saved.Item_Y (I)) + Natural (Saved.Item_H (I)) > GH
               then
                  return False;
               end if;
               for X in Natural (Saved.Item_X (I)) .. Natural (Saved.Item_X (I)) + Natural (Saved.Item_W (I)) - 1 loop
                  for Y in Natural (Saved.Item_Y (I)) .. Natural (Saved.Item_Y (I)) + Natural (Saved.Item_H (I)) - 1 loop
                     if Occ (X, Y) then return False; end if;
                     Occ (X, Y) := True;
                  end loop;
               end loop;
               Placed_Count := Placed_Count + 1;
            end if;
         end loop;
         if Overflow_Count > 0 then
            -- (255, 255) is Rebuild_Container_Grid's off-grid overflow sentinel when Spawn_Ground_Item fails; valid only when no free WxH space remains in Occ.
            if Placed_Count = 0 then return False; end if;
            for I in 0 .. Natural (Saved.Item_Count) - 1 loop
               if Saved.Item_X (I) = 255 and then Saved.Item_Y (I) = 255
                 and then Has_Free_Rect (Occ, GW, GH, Natural (Saved.Item_W (I)), Natural (Saved.Item_H (I)))
               then
                  return False;
               end if;
            end loop;
         end if;
         C.Opened := Saved.Opened;
         C.Modified := True;
         C.Item_Count := Saved.Item_Count;
         C.Items := Saved.Items;
         C.Item_X := Saved.Item_X; C.Item_Y := Saved.Item_Y;
         C.Item_W := Saved.Item_W; C.Item_H := Saved.Item_H;
         for I in 0 .. Natural (C.Item_Count) - 1 loop
            if C.Item_W (I) > 0 and then C.Item_X (I) /= 255 then Mark_Container_Item (C, I); end if;
         end loop;
      end;
      return True;
   end Restore_Container;

   function Build_Cnv_Conditions (S : Save_World_Record) return Condition_State is
      Conditions : Condition_State;
      Hero, Companion : Entity_Record;
      Ok : Boolean;
   begin
      for I in S.Gear.Backpack'Range loop
         Conditions.Backpack (I) :=
           (if S.Gear.Backpack_Used (I) then S.Gear.Backpack (I).Base_Id else Invalid_Idx_U16);
      end loop;
      for Slot in Equip_Slot loop
         Conditions.Worn (Slot) :=
           (if S.Gear.Equip_Present (Slot) then S.Gear.Equip (Slot).Base_Id else Invalid_Idx_U16);
      end loop;

      Get_Entity (Player_Ent, Hero, Ok);
      Conditions.Stats :=
        (0  => S.Combat.Strength,
         1  => S.Combat.Coordination,
         2  => S.Combat.Constitution,
         3  => S.Combat.Mysticism,
         4  => S.Combat.Combat,
         5  => S.Combat.Stealth,
         6  => S.Combat.Restriction,
         7  => S.Combat.Attack_Recovery,
         8  => S.Combat.Hit_Recovery,
         9  => S.Combat.Perception,
         10 => S.Combat.Charm,
         11 => S.Combat.Healing_Rate,
         12 => S.Combat.Recharge_Rate,
         13 => (if Ok then Hero.Hp else S.Combat.Max_Hp),
         14 => (if Ok then Hero.Mana else S.Combat.Max_Mana),
         15 => S.Combat.Attack_Bonus,
         16 => S.Combat.Defense,
         17 => I32 (U32'Min (S.Campaign.Training_Pts, U32 (I32'Last))),
         18 => (if Ok then I32'Max (0, Hero.Max_Hp - Hero.Hp) else 0));

      Conditions.In_Party := S.Party_Joined;
      if not Conditions.In_Party then
         for Slot in 0 .. Max_Entities - 1 loop
            if Slot_Is_Valid (U16 (Slot)) then
               declare
                  H : constant Entity_Handle := Slot_Handle (U16 (Slot));
               begin
                  --  Map loading allocates the story companion before recruitment.
                  if H /= Companion_Ent or else S.Campaign.Ruleset = ARPG_D2 then
                     Get_Entity (H, Companion, Ok);
                     if Ok and then Companion.Kind = Kind_Companion and then Companion.Hp > 0 then
                        Conditions.In_Party := True;
                        exit;
                     end if;
                  end if;
               end;
            end if;
         end loop;
      end if;
      return Conditions;
   end Build_Cnv_Conditions;

   procedure Apply_Cnv_Effects (Ctx : in out SoA_Shared_Context; S : in out Save_World_Record);

   procedure Enqueue_Audio
     (Ctx : in out SoA_Shared_Context; Aid : U32; Vol : U8; Pan : I8; Flags : U8)
   is
   begin
      if Aid /= Invalid_Asset_Id and then Ctx.Audio_Queue /= Null_Address
        and then Ctx.Audio_Count < Ctx.Audio_Cap
      then
         declare
            Cmd : SoA_Audio_Cmd with Address =>
              Ctx.Audio_Queue + Storage_Offset (U64 (Ctx.Audio_Count) * 8), Import => True;
         begin
            Cmd := (Aid, Vol, Pan, Flags, 0);
         end;
         Ctx.Audio_Count := Ctx.Audio_Count + 1;
      end if;
   end Enqueue_Audio;

   function Save_Ptr return System.Address is
   begin
      return SoA.Arenas.Save_Addr;
   end Save_Ptr;

   procedure Push_Fx
     (S : in out Save_World_Record; X, Y, Val : I32; Kind : U8)
   is
      Slot : constant Natural := (Natural (S.Fx_Head) + Natural (S.Fx_Count)) mod 32;
   begin
      S.Fx (Slot) := (X, Y, I16 (I32'Max (I32 (I16'First),
        I32'Min (I32 (I16'Last), Val))), Kind, 0);
      if S.Fx_Count = 32 then
         S.Fx_Head := (S.Fx_Head + 1) mod 32;
      else
         S.Fx_Count := S.Fx_Count + 1;
      end if;
   end Push_Fx;

   function Stereo_Pan (Hero_X, Ent_X : I32) return I8 is
      Pan : constant Integer_64 := (Integer_64 (Ent_X) - Integer_64 (Hero_X)) / 4;
   begin
      return I8 (Integer_64'Max (-100, Integer_64'Min (100, Pan)));
   end Stereo_Pan;

   function Isqrt (V : Integer_64) return I32 is
      Low : Integer_64 := 0;
      High : Integer_64 := Integer_64 (I32'Last);
      Mid : Integer_64;
   begin
      if V <= 0 then return 0; end if;
      while Low < High loop
         Mid := Low + (High - Low + 1) / 2;
         if Mid <= V / Mid then Low := Mid;
         else High := Mid - 1;
         end if;
      end loop;
      return I32 (Low);
   end Isqrt;

   procedure Set_Status (S : in out Save_World_Record; EN, DE : String) is
      N1 : constant Natural := (if EN'Length <= 128 then EN'Length else 128);
      N2 : constant Natural := (if DE'Length <= 128 then DE'Length else 128);
   begin
      S.Status_EN := (others => ' ');
      S.Status_DE := (others => ' ');
      for I in 1 .. N1 loop
         S.Status_EN (I) := EN (EN'First + I - 1);
      end loop;
      S.Status_EN_Len := N1;
      for I in 1 .. N2 loop
         S.Status_DE (I) := DE (DE'First + I - 1);
      end loop;
      S.Status_DE_Len := N2;
   end Set_Status;

   procedure Spawn_Ground_Item (Item : Item_Instance; E : Entity_Record; Ok : out Boolean) is
      H : Entity_Handle;
      Idx : U16;
      Rec : Entity_Record := E;
   begin
      Spawn_Level_Item (Item, Idx, Ok);
      if not Ok then return; end if;
      Alloc_Entity (Kind_Item, H, Ok);
      if Ok then
         Rec.Kind := Kind_Item;
         Rec.Hp := 1; Rec.Max_Hp := 1;
         Rec.Cnv_Id := Invalid_Idx_U16;
         Rec.Equip_Items (Slot_Weapon) := Idx;
         Set_Entity (H, Rec, Ok);
         if Ok then return; end if;
         Free_Entity (H);
      end if;

      --  SoA.Items stores its append-only pool count at the start of this slice.
      declare
         Count : U16 with Address => SoA.Arenas.Arena_Subptr
           (SoA.Arenas.Level_Addr, SoA.Arenas.Level_Items_Off), Import => True;
      begin
         Count := Idx;
      end;
   end Spawn_Ground_Item;

   procedure Spawn_Ground_Item (Item : Item_Instance; E : Entity_Record) is
      Ok : Boolean;
      pragma Warnings (Off, Ok);
   begin
      Spawn_Ground_Item (Item, E, Ok);
   end Spawn_Ground_Item;

   procedure Collect_Loot
     (S : in out Save_World_Record; H : Entity_Handle; E : Entity_Record;
      Collected : out Boolean)
   is
      Item : Item_Instance;
      Value : constant U32 := 10 + U32 (S.Rng_Seed mod 25);
      IW, IH : U16 := 1;
   begin
      Collected := False;
      if E.Kind /= Kind_Item or else E.Equip_Items (Slot_Weapon) >= Level_Item_Count then return; end if;
      Get_Level_Item (E.Equip_Items (Slot_Weapon), Item, Collected);
      if not Collected then return; end if;
      if Has_Pak_Cache and then Last_Ctx_Addr /= Null_Address then
         declare
            Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
            IR : Item_Record; IR_Ok : Boolean;
         begin
            Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (Item.Base_Id), IR, IR_Ok);
            if IR_Ok then
               IW := U16'Max (1, U16'Min (Backpack_W, IR.Inv_W));
               IH := U16'Max (1, U16'Min (Backpack_H, IR.Inv_H));
            end if;
         end;
      end if;
      Add_To_Backpack (S.Gear, Item, IW, IH, Collected);
      if not Collected then Set_Status (S, "Backpack full", "Rucksack voll"); return; end if;
      Free_Entity (H);
      S.Gear.Crowns := S.Gear.Crowns + Value;
      if E.Is_Champion and then S.Campaign.Ruleset = ARPG_D2 then
         declare
            Rune : constant Natural := 1 + Natural (S.Rng_Seed mod 24);
         begin
            if S.Gear.Runes_Count (Rune) < U16'Last then
               S.Gear.Runes_Count (Rune) := S.Gear.Runes_Count (Rune) + 1;
            end if;
         end;
      end if;
      Push_Fx (S, E.X_Px, E.Y_Px, I32 (Value), Kind => 4);
      Set_Status (S, "Loot collected", "Beute eingesammelt");
   end Collect_Loot;

   function Has_Title_Bit (S : Save_World_Record; Tid : U32) return Boolean is
   begin
      return Tid < 4096 and then
        (S.Title_Bits (Natural (Tid / 8)) and Shift_Left (U8'(1), Natural (Tid mod 8))) /= 0;
   end Has_Title_Bit;

   procedure Grant_Title_Bit (S : in out Save_World_Record; Tid : U32) is
   begin
      if Tid < 4096 then
         S.Title_Bits (Natural (Tid / 8)) :=
           S.Title_Bits (Natural (Tid / 8)) or Shift_Left (U8'(1), Natural (Tid mod 8));
      end if;
   end Grant_Title_Bit;

   procedure Apply_Class_Base_Stats (Stats : out Stat_Mod_Array; Class_Id : U8) is
   begin
      Stats := (others => 0);
      case Class_Id is
         when 1 => -- Scout
            Stats (0) := 0; Stats (1) := 5; Stats (2) := 0; Stats (3) := -1;
            Stats (4) := 4; Stats (5) := 10; Stats (9) := 2; Stats (10) := -2;
         when 2 => -- Magician
            Stats (0) := -1; Stats (1) := 0; Stats (2) := 0; Stats (3) := 9;
            Stats (4) := 0; Stats (5) := 0; Stats (9) := -1; Stats (10) := 0;
         when others => -- Fighter
            Stats (0) := 4; Stats (1) := 2; Stats (2) := 2; Stats (3) := -3;
            Stats (4) := 10; Stats (5) := 0; Stats (9) := -3; Stats (10) := -1;
      end case;
   end Apply_Class_Base_Stats;

   procedure Get_Map_Masks (Ctx : SoA_Shared_Context; S : Save_World_Record; Col_Addr : out System.Address; Col_Bytes : out U64; Los_Addr : out System.Address; Los_Bytes : out U64; Is_Mask16 : out Boolean);
   procedure Rebuild_Blockers (Ctx : SoA_Shared_Context; S : Save_World_Record);
   procedure Refresh_Fog (Ctx : SoA_Shared_Context; S : in out Save_World_Record);

   function Is_Walkable_Px (Ctx : SoA_Shared_Context; S : Save_World_Record; X, Y : I32; Cur_X : I32 := -1; Cur_Y : I32 := -1) return Boolean is
      Col_Addr, Los_Addr : System.Address;
      Col_Bytes, Los_Bytes : U64;
      Is_Mask16 : Boolean;
   begin
      if S.Cur_Map_W = 0 or else S.Cur_Map_H = 0 then
         return True;
      end if;
      Get_Map_Masks (Ctx, S, Col_Addr, Col_Bytes, Los_Addr, Los_Bytes, Is_Mask16);
      return SoA.Pathfinding.Can_Stand_At (X, Y, 10, S.Cur_Map_W, S.Cur_Map_H, Col_Addr, Col_Bytes, Is_Mask16, Live_Blockers, Cur_X, Cur_Y);
   end Is_Walkable_Px;

   procedure Snap_To_Walkable (Ctx : SoA_Shared_Context; S : Save_World_Record; X, Y : in out I32) is
      Best_D2 : Natural := Natural'Last;
      Best_X : I32 := X;
      Best_Y : I32 := Y;
   begin
      if Is_Walkable_Px (Ctx, S, X, Y) then
         return;
      end if;
      for DY in -8 .. 8 loop
         for DX in -8 .. 8 loop
            declare
               D2 : constant Natural := DX * DX + DY * DY;
               TX : constant Integer_64 := Integer_64 (X) + Integer_64 (DX) * 8;
               TY : constant Integer_64 := Integer_64 (Y) + Integer_64 (DY) * 8;
            begin
               if D2 < Best_D2 and then TX in 0 .. Integer_64 (S.Cur_Map_W) * Tile_W - 1
                 and then TY in 0 .. Integer_64 (S.Cur_Map_H) * Tile_H - 1
                 and then Is_Walkable_Px (Ctx, S, I32 (TX), I32 (TY))
               then
                  Best_D2 := D2;
                  Best_X := I32 (TX); Best_Y := I32 (TY);
               end if;
            end;
         end loop;
      end loop;
      X := Best_X; Y := Best_Y;
   end Snap_To_Walkable;

   function Near (X, Y, TX, TY, Radius : I32) return Boolean is
      DX : constant Integer_64 := abs (Integer_64 (TX) - Integer_64 (X));
      DY : constant Integer_64 := abs (Integer_64 (TY) - Integer_64 (Y));
   begin
      return DX <= Integer_64 (Radius) and then DY <= Integer_64 (Radius)
        and then DX * DX + DY * DY <= Integer_64 (Radius) ** 2;
   end Near;

   procedure Step_Toward
     (Ctx : SoA_Shared_Context; S : Save_World_Record;
      E : in out Entity_Record; X, Y, Speed : I32; Collide : Boolean := True;
      Allow_Nudge : Boolean := False; Sticky_Facing : Boolean := False)
   is
      RDX : constant Integer_64 := Integer_64 (X) - Integer_64 (E.X_Px);
      RDY : constant Integer_64 := Integer_64 (Y) - Integer_64 (E.Y_Px);
      --  Scale only extreme deltas so squaring and the I32 square root fit.
      Limit : constant Integer_64 := 1_000_000_000;
      Scale : constant Integer_64 := (Integer_64'Max (abs RDX, abs RDY) + Limit - 1) / Limit;
      DX64 : constant Integer_64 := RDX / Integer_64'Max (1, Scale);
      DY64 : constant Integer_64 := RDY / Integer_64'Max (1, Scale);
      AX : constant Integer_64 := abs DX64;
      AY : constant Integer_64 := abs DY64;
      Diagonal_Cone : constant Boolean := AX * 1000 >= AY * 240 and then AY * 1000 >= AX * 240;

      procedure Nudge_Around_Blocker (SX, SY : I32) is
         PX, PY : I32;

         function Try_Move (CX, CY : I32) return Boolean is
         begin
            if not Is_Walkable_Px (Ctx, S, E.X_Px + CX, E.Y_Px + CY, E.X_Px, E.Y_Px) then
               return False;
            end if;
            E.X_Px := E.X_Px + CX;
            E.Y_Px := E.Y_Px + CY;
            return True;
         end Try_Move;
      begin
         if (abs Integer_64 (SX) >= 2 or else abs Integer_64 (SY) >= 2)
           and then Try_Move (SX / 2, SY / 2)
         then
            return;
         end if;
         if SX = 0 then
            if Try_Move (2, SY) or else Try_Move (-2, SY)
              or else Try_Move (1, SY) or else Try_Move (-1, SY)
            then
               return;
            end if;
         elsif SY = 0 then
            if Try_Move (SX, 1) or else Try_Move (SX, -1)
              or else Try_Move (SX, 2) or else Try_Move (SX, -2)
            then
               return;
            end if;
         end if;

         if abs Integer_64 (SX) * 2 < abs Integer_64 (SY) then
            PX := 2; PY := 0;
         elsif abs Integer_64 (SY) * 2 < abs Integer_64 (SX) then
            PX := 0; PY := 1;
         else
            PX := (if SY > 0 then -2 else 2);
            PY := (if SX > 0 then 1 else -1);
         end if;
         for D in 1 .. 3 loop
            declare
               Offset_X : constant I32 := I32 (D) * PX * 3;
               Offset_Y : constant I32 := I32 (D) * PY * 3;
               Plus_Open : constant Boolean := Is_Walkable_Px
                 (Ctx, S, E.X_Px + Offset_X + SX, E.Y_Px + Offset_Y + SY, E.X_Px, E.Y_Px);
               Minus_Open : constant Boolean := Is_Walkable_Px
                 (Ctx, S, E.X_Px - Offset_X + SX, E.Y_Px - Offset_Y + SY, E.X_Px, E.Y_Px);
            begin
               if Plus_Open xor Minus_Open then
                  exit when Try_Move ((if Plus_Open then PX else -PX),
                                      (if Plus_Open then PY else -PY));
               end if;
            end;
         end loop;
      end Nudge_Around_Blocker;

   begin
      if (RDX /= 0 or else RDY /= 0)
        and then not (Sticky_Facing and then
          (case E.Facing is
             when 0 => RDX < 0 and then RDY < 0 and then Diagonal_Cone,
             when 1 => RDY < 0 and then AX * 1000 <= AY * 613,
             when 2 => RDX > 0 and then RDY < 0 and then Diagonal_Cone,
             when 3 => RDX > 0 and then AY * 1000 <= AX * 613,
             when 4 => RDX > 0 and then RDY > 0 and then Diagonal_Cone,
             when 5 => RDY > 0 and then AX * 1000 <= AY * 613,
             when 6 => RDX < 0 and then RDY > 0 and then Diagonal_Cone,
             when 7 => RDX < 0 and then AY * 1000 <= AX * 613,
             when others => False))
      then
         if AX * 1000 < AY * 414 then
            E.Facing := (if RDY < 0 then 1 else 5);
         elsif AY * 1000 < AX * 414 then
            E.Facing := (if RDX > 0 then 3 else 7);
         elsif RDY < 0 then
            E.Facing := (if RDX < 0 then 0 else 2);
         else
            E.Facing := (if RDX > 0 then 4 else 6);
         end if;
      end if;
      if Speed <= 0 then return; end if;
      if (E.Sub_X > 0 and then RDX <= 0) or else (E.Sub_X < 0 and then RDX >= 0) then
         E.Sub_X := 0;
      end if;
      if (E.Sub_Y > 0 and then RDY <= 0) or else (E.Sub_Y < 0 and then RDY >= 0) then
         E.Sub_Y := 0;
      end if;
      declare
         D2 : constant Integer_64 := DX64 * DX64 + DY64 * DY64;
         Dist : constant I32 := Isqrt (D2);
         SX, SY : I32;
         Rem_X, Rem_Y : I16;
      begin
         if Dist = 0 then
            E.Sub_X := 0; E.Sub_Y := 0; return;
         end if;
         if Scale = 1 and then Dist <= Speed then
            SX := I32 (RDX); SY := I32 (RDY);
            Rem_X := 0; Rem_Y := 0;
         else
            declare
               Sub_Scale : constant Integer_64 := 256;
               Use_Q8 : constant Boolean := D2 <= 1_000_000_000_000;
               Denom  : constant Integer_64 :=
                 (if Use_Q8 then Integer_64 (Isqrt (D2 * 65_536)) else Integer_64 (Dist));
               Mul    : constant Integer_64 :=
                 (if Use_Q8 then Integer_64 (Speed) * 65_536 else Integer_64 (Speed) * Sub_Scale);
               Tot_X  : constant Integer_64 :=
                 Integer_64 (E.Sub_X) + (DX64 * Mul) / Integer_64'Max (1, Denom);
               Tot_Y  : constant Integer_64 :=
                 Integer_64 (E.Sub_Y) + (DY64 * Mul) / Integer_64'Max (1, Denom);
            begin
               SX := I32 (Integer_64'Max (Integer_64 (I32'First),
                          Integer_64'Min (Integer_64 (I32'Last), Tot_X / Sub_Scale)));
               SY := I32 (Integer_64'Max (Integer_64 (I32'First),
                          Integer_64'Min (Integer_64 (I32'Last), Tot_Y / Sub_Scale)));
               Rem_X := I16 (Tot_X - Integer_64 (SX) * Sub_Scale);
               Rem_Y := I16 (Tot_Y - Integer_64 (SY) * Sub_Scale);
            end;
         end if;
         if SX = 0 and then SY = 0 then
            E.Sub_X := Rem_X; E.Sub_Y := Rem_Y;
         elsif not Collide or else Is_Walkable_Px (Ctx, S, E.X_Px + SX, E.Y_Px + SY, E.X_Px, E.Y_Px) then
            E.X_Px := E.X_Px + SX;
            E.Y_Px := E.Y_Px + SY;
            E.Sub_X := Rem_X; E.Sub_Y := Rem_Y;
         elsif SX /= 0 and then Is_Walkable_Px (Ctx, S, E.X_Px + SX, E.Y_Px, E.X_Px, E.Y_Px) then
            declare
               Slide_X : constant I32 := (if SX > 0 then I32'Min (Speed, I32 (abs RDX)) else -I32'Min (Speed, I32 (abs RDX)));
               Use_Slide : constant Boolean := Allow_Nudge and then abs Slide_X > abs SX
                 and then Is_Walkable_Px (Ctx, S, E.X_Px + Slide_X, E.Y_Px, E.X_Px, E.Y_Px);
            begin
            E.X_Px := E.X_Px + (if Use_Slide then Slide_X else SX);
            E.Sub_X := (if Use_Slide then 0 else Rem_X); E.Sub_Y := 0;
            end;
         elsif SY /= 0 and then Is_Walkable_Px (Ctx, S, E.X_Px, E.Y_Px + SY, E.X_Px, E.Y_Px) then
            declare
               Slide_Y : constant I32 := (if SY > 0 then I32'Min (Speed, I32 (abs RDY)) else -I32'Min (Speed, I32 (abs RDY)));
               Use_Slide : constant Boolean := Allow_Nudge and then abs Slide_Y > abs SY
                 and then Is_Walkable_Px (Ctx, S, E.X_Px, E.Y_Px + Slide_Y, E.X_Px, E.Y_Px);
            begin
            E.Y_Px := E.Y_Px + (if Use_Slide then Slide_Y else SY);
            E.Sub_X := 0; E.Sub_Y := (if Use_Slide then 0 else Rem_Y);
            end;
         else
            E.Sub_X := 0; E.Sub_Y := 0;
            if Collide and then Allow_Nudge then
               Nudge_Around_Blocker (SX, SY);
            end if;
         end if;
      end;
   end Step_Toward;

   procedure Plan_Path
     (Ctx : SoA_Shared_Context; S : in out Save_World_Record;
      E : in out Entity_Record; X, Y : I32)
   is
      Col_Addr, Los_Addr : System.Address;
      Col_Bytes, Los_Bytes : U64;
      Is_Mask16 : Boolean;
      Path : SoA.Pathfinding.Path_Result;
      RDX : constant Integer_64 := Integer_64 (X) - Integer_64 (E.X_Px);
      RDY : constant Integer_64 := Integer_64 (Y) - Integer_64 (E.Y_Px);
   begin
      Get_Map_Masks (Ctx, S, Col_Addr, Col_Bytes, Los_Addr, Los_Bytes, Is_Mask16);
      E.Target_X := X; E.Target_Y := Y; S.Path_Len := 0; S.Path_Idx := 0;
      if S.Cur_Map_W = 0 or else S.Cur_Map_H = 0 or else Col_Addr = Null_Address or else Col_Bytes = 0 or else (E.X_Px = X and then E.Y_Px = Y) then
         return;
      end if;
      if Blockers_Dirty then Rebuild_Blockers (Ctx, S); end if;
      if abs RDX <= 640 and then abs RDY <= 640 and then RDX * RDX + RDY * RDY <= 640 * 640 then
         declare
            Dist : constant I32 := Isqrt (RDX * RDX + RDY * RDY);
            Steps : constant I32 := (Dist + 7) / 8;
            Prev_X : I32 := E.X_Px;
            Prev_Y : I32 := E.Y_Px;
            Clear : Boolean := True;
         begin
            for K in 1 .. Steps loop
               declare
                  NX : constant I32 := E.X_Px + I32 ((RDX * Integer_64 (K)) / Integer_64 (Steps));
                  NY : constant I32 := E.Y_Px + I32 ((RDY * Integer_64 (K)) / Integer_64 (Steps));
               begin
                  if not Is_Walkable_Px (Ctx, S, NX, NY, Prev_X, Prev_Y) then
                     Clear := False;
                     exit;
                  end if;
                  Prev_X := NX;
                  Prev_Y := NY;
               end;
            end loop;
            if Clear and then Dist > 0 then
               S.Path_Len := 1;
               S.Path_X (0) := X;
               S.Path_Y (0) := Y;
               return;
            end if;
         end;
      end if;
      SoA.Pathfinding.Find_Path_Px (E.X_Px, E.Y_Px, X, Y, 10, S.Cur_Map_W, S.Cur_Map_H, Col_Addr, Col_Bytes, Is_Mask16, Live_Blockers, Path);
      if Path.Found and then Path.Count > 0 then
         S.Path_Len := U8 (U16'Min (32, Path.Count));
         for I in 0 .. Natural (S.Path_Len) - 1 loop
            S.Path_X (I) := I32 (Path.X (I)) * 32 + 16;
            S.Path_Y (I) := I32 (Path.Y (I)) * 16 + 8;
         end loop;
         if S.Path_Len >= 2
           and then Path.X (0) = I16 (E.X_Px / 32)
           and then Path.Y (0) = I16 (E.Y_Px / 16)
           and then ((E.X_Px = S.Path_X (0) and then E.Y_Px = S.Path_Y (0))
             or else Is_Walkable_Px
               (Ctx, S, (E.X_Px + S.Path_X (1)) / 2,
                (E.Y_Px + S.Path_Y (1)) / 2, E.X_Px, E.Y_Px))
         then
            S.Path_Idx := 1;
         end if;
         if abs (S.Path_X (Natural (S.Path_Len) - 1) - X) <= 32 and then abs (S.Path_Y (Natural (S.Path_Len) - 1) - Y) <= 16 and then Is_Walkable_Px (Ctx, S, X, Y) then
            S.Path_X (Natural (S.Path_Len) - 1) := X;
            S.Path_Y (Natural (S.Path_Len) - 1) := Y;
         end if;
      end if;
   end Plan_Path;

   function Read_Map_Trigger
     (Ctx : SoA_Shared_Context; S : Save_World_Record; Idx : U16;
      Trig : out Lvl_Trigger) return Boolean
   is
      Off : U64;
   begin
      Trig := (Tile_X0 => 0, Tile_Y0 => 0, Tile_X1 => 0, Tile_Y1 => 0,
               Kind => 0, Target_Map_Id => 0, Dest_Tile_X => 0, Dest_Tile_Y => 0,
               Req_Title_Id => 0, Set_Title_Id => 0, Script_Off => 0,
               Script_Count => 0, Flags => 0, Pad => 0);
      if Ctx.Pak_Base = Null_Address or else S.Cur_Lvl_Sz < 64
        or else not Span_In_Bounds (S.Cur_Lvl_Off, 64, Ctx.Pak_Size)
      then return False;
      end if;
      declare
         LH : Lvl_Header with Address => Ctx.Pak_Base + Storage_Offset (S.Cur_Lvl_Off), Import => True;
      begin
         if LH.Magic /= Lvl_Magic or else Idx >= LH.Trigger_Count or else LH.Triggers_Off < 64 then
            return False;
         end if;
         Off := U64 (LH.Triggers_Off) + U64 (Idx) * 32;
      end;
      if not Span_In_Bounds (Off, 32, U64 (S.Cur_Lvl_Sz))
        or else not Span_In_Bounds (S.Cur_Lvl_Off + Off, 32, Ctx.Pak_Size)
      then return False;
      end if;
      declare
         T : Lvl_Trigger with Address => Ctx.Pak_Base + Storage_Offset (S.Cur_Lvl_Off + Off), Import => True;
      begin
         Trig := T;
      end;
      return True;
   end Read_Map_Trigger;

   function Read_Trigger
     (Ctx : SoA_Shared_Context; S : Save_World_Record; Idx : U16;
      Trig : out Lvl_Trigger) return Boolean
   is
   begin
      return Idx < Door_Triggers'Length
        and then Door_Triggers (Natural (Idx)) /= Invalid_Idx_U16
        and then Read_Map_Trigger (Ctx, S, Door_Triggers (Natural (Idx)), Trig);
   end Read_Trigger;

   procedure Get_Map_Masks
     (Ctx : SoA_Shared_Context; S : Save_World_Record;
      Col_Addr : out System.Address; Col_Bytes : out U64;
      Los_Addr : out System.Address; Los_Bytes : out U64;
      Is_Mask16 : out Boolean)
   is
      Los_Off   : U32;
      Cell_Sz   : U64;
      Raw_Bytes : U64;
   begin
      Is_Mask16 := (S.Cur_Map_Flags and Lvl_Flag_Mask16) /= 0;
      Cell_Sz := (if Is_Mask16 then 2 else 1);
      Raw_Bytes := U64 (S.Cur_Map_W) * U64 (S.Cur_Map_H) * Cell_Sz;
      if S.Cur_Col_Off >= 64 and then Ctx.Pak_Base /= Null_Address
        and then Span_In_Bounds (U64 (S.Cur_Col_Off), Raw_Bytes, U64 (S.Cur_Lvl_Sz))
        and then Span_In_Bounds (S.Cur_Lvl_Off + U64 (S.Cur_Col_Off), Raw_Bytes, Ctx.Pak_Size)
      then
         Col_Addr := Ctx.Pak_Base + Storage_Offset (S.Cur_Lvl_Off + U64 (S.Cur_Col_Off));
         Col_Bytes := Raw_Bytes;
      else
         Col_Addr := Null_Address; Col_Bytes := 0;
      end if;
      Los_Off := (if S.Cur_Los_Off /= 0 then S.Cur_Los_Off else S.Cur_Col_Off);
      if Los_Off >= 64 and then Ctx.Pak_Base /= Null_Address
        and then Span_In_Bounds (U64 (Los_Off), Raw_Bytes, U64 (S.Cur_Lvl_Sz))
        and then Span_In_Bounds (S.Cur_Lvl_Off + U64 (Los_Off), Raw_Bytes, Ctx.Pak_Size)
      then
         Los_Addr := Ctx.Pak_Base + Storage_Offset (S.Cur_Lvl_Off + U64 (Los_Off));
         Los_Bytes := Raw_Bytes;
      else
         Los_Addr := Null_Address; Los_Bytes := 0;
      end if;
   end Get_Map_Masks;

   procedure Rebuild_Blockers (Ctx : SoA_Shared_Context; S : Save_World_Record) is
      Count : Natural := 0;
      Tr : Lvl_Trigger;
      CX, CY : I32;
      Rec : Entity_Record;
      Ok : Boolean;
   begin
      Live_Blockers := SoA.Pathfinding.Empty_Blockers;
      for I in 0 .. 63 loop
         exit when not Read_Trigger (Ctx, S, U16 (I), Tr);
         if Tr.Kind = 2 and then (S.Door_Open_Mask and Shift_Left (U64'(1), I)) = 0 and then Count < 128 then
            Door_Center_Px (Tr, CX, CY);
            Live_Blockers (Count) := (X => CX, Y => CY, Radius => I32'Max (16, I32 (Tr.Script_Count)), Blocks_Los => True, Active => True);
            Count := Count + 1;
         end if;
      end loop;
      for I in 0 .. Max_Containers - 1 loop
         if Containers (I).Used and then Containers (I).Ent_Slot /= Invalid_Idx_U16
           and then Slot_Is_Valid (Containers (I).Ent_Slot) and then Count < 128
         then
            Get_Entity (Slot_Handle (Containers (I).Ent_Slot), Rec, Ok);
            if Ok and then Rec.Active then
               Live_Blockers (Count) := (X => Rec.X_Px, Y => Rec.Y_Px, Radius => I32'Max (16, Containers (I).Radius), Blocks_Los => False, Active => True);
               Count := Count + 1;
            end if;
         end if;
      end loop;
      Blockers_Dirty := False;
   end Rebuild_Blockers;

   procedure Refresh_Fog (Ctx : SoA_Shared_Context; S : in out Save_World_Record) is
      Col_Addr, Los_Addr : System.Address;
      Col_Bytes, Los_Bytes : U64;
      Is_Mask16 : Boolean;
      P : Entity_Record;
      Ok : Boolean;
   begin
      Fog_Gen := Fog_Gen + 1;
      Rebuild_Blockers (Ctx, S);
      Get_Map_Masks (Ctx, S, Col_Addr, Col_Bytes, Los_Addr, Los_Bytes, Is_Mask16);
      Get_Entity (Player_Ent, P, Ok);
      if Ok and then SoA.Arenas.Level_Addr /= System.Null_Address then
         SoA.Pathfinding.Update_Fog_Of_War
           (P.X_Px, P.Y_Px, S.Cur_Map_W, S.Cur_Map_H, Los_Addr, Los_Bytes, Is_Mask16, Live_Blockers,
            SoA.Arenas.Arena_Subptr (SoA.Arenas.Level_Addr, SoA.Arenas.Level_Fog_Off),
            SoA.Arenas.Level_Fog_Cap);
         S.Fog_Last_X := P.X_Px; S.Fog_Last_Y := P.Y_Px;
      end if;
   end Refresh_Fog;

   procedure Spawn_Projectile
     (Hero : Entity_Record; X, Y : I32; Tag : I16; Spawned : out Boolean)
   is
      H : Entity_Handle;
      E : Entity_Record;
      Aid : U32;
   begin
      Alloc_Entity (Kind_Projectile, H, Spawned);
      if not Spawned then return; end if;
      Get_Entity (H, E, Spawned);
      E.X_Px := Hero.X_Px;
      E.Y_Px := Hero.Y_Px;
      E.Target_X := X;
      E.Target_Y := Y;
if Tag in 11 .. 40 then
   declare
      Def : constant SoA.Spells.Spell_Def := SoA.Spells.Get_Spell (U8 (Tag - 10));
   begin
      Aid := (case Def.Dmg_Ch is
        when 3 => Spell_Fireball_Id, when 4 => Spell_Frost_Id,
        when 5 => Spell_Lightning_Id, when 9 => Spell_Hold_Id,
        when others => Spell_Heal_Id);
   end;
else
   Aid := (if Tag = 3 then Spell_Fireball_Id elsif Tag = 2 or Tag = 1 then Spell_Frost_Id elsif Tag = 4 then Spell_Lightning_Id elsif Tag = 5 then Spell_Hold_Id else Spell_Fireball_Id);
end if;
      if Aid = Invalid_Asset_Id then
         Aid := (if Tag = 3 then Spell_Fireball_Id elsif Tag = 2 or Tag = 1 then Spell_Frost_Id elsif Tag = 4 then Spell_Lightning_Id else Spell_Heal_Id);
      end if;
      E.Pox_Asset_Id := Aid;
      E.Base_Stats (0) := Tag;
      E.Base_Stats (1) := 0;
      E.Facing := Hero.Facing;
      E.Tint_Rgb565 := (if Tag = 2 then 16#7FFF# elsif Tag = 3 then 16#FA42# else 16#FFFF#);
      Set_Entity (H, E, Spawned);
   end Spawn_Projectile;

   function Resolve_Hero_Pox (Ctx : SoA_Shared_Context) return U32 is
      H1 : constant U64 := Fnv1a64_CI ("artlib/resources/players/player.pox");
      H2 : constant U64 := Fnv1a64_CI ("artlib/resources/engine/layeredimages/humanmalelayers/basehumanmale.pox");
      H3 : constant U64 := Fnv1a64_CI ("artlib/resources/spriteobject/character/layered/siege/corvus.pox");
      Ent : Pak_Asset_Entry;
      Ok  : Boolean;
      R1, R2, R3 : U32 := Invalid_Asset_Id;
   begin
      if Ctx.Pak_Base = System.Null_Address or else not Has_Pak_Cache or else Pak_Header_Cache.Asset_Dir_Count = 0 then
         return Invalid_Asset_Id;
      end if;
      for I in 0 .. Pak_Header_Cache.Asset_Dir_Count - 1 loop
         Read_Asset_Entry (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, I, Ent, Ok);
         exit when not Ok;
         if Ent.Name_Hash = H1 then
            R1 := (if Ent.Asset_Id /= Invalid_Asset_Id then Ent.Asset_Id else I);
         elsif Ent.Name_Hash = H2 then
            R2 := (if Ent.Asset_Id /= Invalid_Asset_Id then Ent.Asset_Id else I);
         elsif Ent.Name_Hash = H3 then
            R3 := (if Ent.Asset_Id /= Invalid_Asset_Id then Ent.Asset_Id else I);
         end if;
      end loop;
      if R1 /= Invalid_Asset_Id then return R1; end if;
      if R2 /= Invalid_Asset_Id then return R2; end if;
      return R3;
   end Resolve_Hero_Pox;

   procedure Refresh_Hero_Stats (Ctx : SoA_Shared_Context; S : in out Save_World_Record) is
      P : Entity_Record;
      Ok : Boolean;
   begin
      Get_Entity (Player_Ent, P, Ok);
      if not Ok then
         P := (others => <>);
      end if;
      Recalculate_Stats
        (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, P, S.Gear, S.Combat_On, S.Combat,
         Timed_Shadow => S.Shadow_Ticks > 0);
   end Refresh_Hero_Stats;

   function Idle_Frame_For
     (Ctx : SoA_Shared_Context; Asset_Id : U32; Facing : U8) return U16
   is
      Seq : Pox_Anim_Seq;
      Ok  : Boolean;
      Dir : constant U32 := U32 (Facing mod 8);
   begin
      if Has_Pak_Cache and then Ctx.Pak_Base /= System.Null_Address
        and then Asset_Id /= Invalid_Asset_Id
      then
         Read_Pox_Anim_Seq (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Asset_Id, 0, Dir, Seq, Ok);
         if Ok and then Seq.Frame_Count > 0 then
            return Seq.Start_Idx;
         end if;
      end if;
      return U16 (Dir) * 4;
   end Idle_Frame_For;

   function Map_Index_For_Id (Ctx : SoA_Shared_Context; Id : U32) return U32 is
      Map_Rec : Pak_Map_Cluster;
      Ok : Boolean;
   begin
      if Has_Pak_Cache and then Pak_Header_Cache.Maps_Count > 0 then
         for I in 0 .. Pak_Header_Cache.Maps_Count - 1 loop
            Read_Map_Cluster (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, I, Map_Rec, Ok);
            exit when not Ok;
            if Map_Rec.Map_Id = Id then return I; end if;
         end loop;
      end if;
      return Invalid_Asset_Id;
   end Map_Index_For_Id;

   procedure Read_Level_Header
     (Ctx : SoA_Shared_Context; Asset_Id : U32; Asset_Ent : out Pak_Asset_Entry;
      Hdr : out Lvl_Header; Ok : out Boolean)
   is
   begin
      Read_Asset_Entry (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Asset_Id, Asset_Ent, Ok);
      if not Ok or else Asset_Ent.Size < 64
        or else not Span_In_Bounds (Asset_Ent.Offset, 64, Ctx.Pak_Size)
      then
         Ok := False;
         return;
      end if;
      declare
         LH : Lvl_Header with Address => Ctx.Pak_Base + Storage_Offset (Asset_Ent.Offset), Import => True;
      begin
         Hdr := LH;
      end;
      Ok := Hdr.Magic = Lvl_Magic and then Hdr.Width > 0 and then Hdr.Height > 0;
   end Read_Level_Header;

   procedure Load_Map_Internal
     (Ctx     : in out SoA_Shared_Context;
      S       : in out Save_World_Record;
      Map_Idx : U32;
      Dest_X, Dest_Y : I32 := 0;
      Has_Dest : Boolean := False;
      Save_Containers : Boolean := True;
      By_Id : Boolean := False)
   is
      Cur_Cluster   : Pak_Map_Cluster;
      Next_Cluster  : Pak_Map_Cluster;
      Cl_Ok         : Boolean;
      H_Player      : Entity_Handle;
      H_Comp        : Entity_Handle;
      H_Spawn       : Entity_Handle;
      Ent_Ok        : Boolean;
      Rec           : Entity_Record;
      Asset_Ent     : Pak_Asset_Entry;
      Lvl_Hdr       : Lvl_Header;
      Next_Pre      : U32 := 0;
      Is_Overrun    : Boolean;
      Start_X       : I32 := 320;
      Start_Y       : I32 := 240;
      Has_Lvl_Hdr   : Boolean := False;
      Lvl_Base_Off  : U64 := 0;
      Lvl_Byte_Sz   : U32 := 0;
      Enemies_Seen  : Natural := 0;
      Spawn_Cap     : Natural;
      Map_Index     : U32 := Map_Idx;
      Tr            : Lvl_Trigger;
      Door_Count    : Natural := 0;
   begin
      Hp_Regen_Acc := 0;
      Mana_Regen_Acc := 0;
      if By_Id then
         Map_Index := Map_Index_For_Id (Ctx, Map_Idx);
         if Map_Index = Invalid_Asset_Id then Map_Index := Map_Idx; end if;
      end if;
      if Save_Containers then Snapshot_Containers (S); end if;
      SoA.Arenas.Reset_Level_Arena;
      Reset_Entities;
      Forget_Ticks := (others => 0);
      Summon_Ticks := (others => 0);
      Summon_Slots := (others => Invalid_Idx_U16);
      Summon_Gens := (others => 0);
      Npc_Spawn_Ordinals := (others => Invalid_Idx_U16);
      Reset_Level_Items;
      Direct_Move_Accum := 0;
      Hero_Stop_Grace := 0;
      Pending_Quick_Heal := False;
      Cnv_State := (others => <>);
      Cnv_Speaker_Name_Id := 0;
      Active_Cnv_Npc_Slot := Invalid_Idx_U16;
      Active_Merchant_Slot := Invalid_Idx_U16;

      S.Cur_Map_Idx := Map_Idx;
      S.Cur_Lvl_Asset := Invalid_Asset_Id;
      S.Cur_Map_W := 0;
      S.Cur_Map_H := 0;
      S.Cur_Lvl_Off := 0;
      S.Cur_Lvl_Sz := 0;
      S.Cur_Col_Off := 0;
      S.Cur_Map_Flags := 0;
      S.Cur_Los_Off := 0;
      S.Active_Container := 255;
      S.Fog_Last_X := -9999;
      S.Fog_Last_Y := -9999;

      for CI in Containers'Range loop
         Containers (CI) := (others => <>);
      end loop;
      Blockers_Dirty := True;

      S.Cur_Map_Name_Str := 0;
      S.Door_Open_Mask := 0;
      Door_Auto_Cd := (others => 0);
      Hero_Stop_Grace := 0;
      Door_Triggers := (others => Invalid_Idx_U16);
      S.Path_Len := 0;
      S.Path_Idx := 0;
      S.Target_Enemy_Slot := Invalid_Idx_U16;
      S.Target_Door_Idx := Invalid_Idx_U16;
      S.Target_Npc_Slot := Invalid_Idx_U16;
      S.Target_Chest_Slot := Invalid_Idx_U16;
      S.Merchant_Open := False;
      S.Shadow_Ticks := 0;
      S.Proj_Cd := 0;
      S.Spell_Cd := (others => 0);

      if Ctx.Pak_Base /= System.Null_Address and then Has_Pak_Cache and then Pak_Header_Cache.Maps_Count > 0 then
         Read_Map_Cluster (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Map_Index mod Pak_Header_Cache.Maps_Count, Cur_Cluster, Cl_Ok);
         if Cl_Ok then
            S.Cur_Map_Idx := Cur_Cluster.Map_Id;
            S.Cur_Map_Name_Str := Cur_Cluster.Name_Str_Id;
            if Cur_Cluster.Chapter_Id > 0 then
               if Cur_Cluster.Chapter_Id > 7 or else S.Campaign.Chapter_Id > 7
                 or else Cur_Cluster.Chapter_Id > S.Campaign.Chapter_Id
               then
                  S.Campaign.Chapter_Id := Cur_Cluster.Chapter_Id;
               end if;
            end if;
            Read_Level_Header (Ctx, Cur_Cluster.Asset_Id, Asset_Ent, Lvl_Hdr, Has_Lvl_Hdr);
            if Has_Lvl_Hdr then
               Lvl_Base_Off := Asset_Ent.Offset;
               Lvl_Byte_Sz := Asset_Ent.Size;
               S.Cur_Lvl_Asset := Cur_Cluster.Asset_Id;
               S.Cur_Map_W := Lvl_Hdr.Width;
               S.Cur_Map_H := Lvl_Hdr.Height;
               S.Cur_Lvl_Off := Lvl_Base_Off;
               S.Cur_Lvl_Sz := Lvl_Byte_Sz;
               S.Cur_Col_Off := Lvl_Hdr.Collision_Off;
               S.Cur_Map_Flags := Lvl_Hdr.Map_Flags;
               S.Cur_Los_Off := Lvl_Hdr.Los_Off;
               if (Lvl_Hdr.Map_Flags and 1) /= 0
                 and then Lvl_Hdr.Layer1_Off >= 64
                 and then Span_In_Bounds (U64 (Lvl_Hdr.Layer1_Off), 16, U64 (Lvl_Byte_Sz))
               then
                  declare
                     DH : Lvl_Diag_Header
                       with Address => Ctx.Pak_Base + Storage_Offset (Lvl_Base_Off + U64 (Lvl_Hdr.Layer1_Off)), Import => True;
                  begin
                     Start_X := I32 (Lvl_Hdr.Width) * 32;
                     Start_Y := I32 (Lvl_Hdr.Height) * 16;
                     if DH.Start_X >= 0 and then DH.Start_Y >= 0
                       and then DH.Start_X < I32 (Lvl_Hdr.Width) * Tile_W
                       and then DH.Start_Y < I32 (Lvl_Hdr.Height) * Tile_H
                     then
                        Start_X := DH.Start_X;
                        Start_Y := DH.Start_Y;
                     end if;
                  end;
               else
                  Start_X := I32 (Lvl_Hdr.Width) * 32;
                  Start_Y := I32 (Lvl_Hdr.Height) * 16;
               end if;
               for I in 0 .. Natural (Lvl_Hdr.Trigger_Count) - 1 loop
                  exit when Door_Count = Door_Triggers'Length
                    or else not Read_Map_Trigger (Ctx, S, U16 (I), Tr);
                  if Tr.Kind = 2 then
                     Door_Triggers (Door_Count) := U16 (I);
                     Door_Count := Door_Count + 1;
                  end if;
               end loop;
            end if;
         end if;
         Next_Pre := (Map_Index mod Pak_Header_Cache.Maps_Count + 1) mod Pak_Header_Cache.Maps_Count;
         Read_Map_Cluster (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Next_Pre, Next_Cluster, Ent_Ok);
         if Ent_Ok then
            Ctx.Prefetch_Map_Asset_Id := Next_Cluster.Asset_Id;
         end if;
      end if;

      if Has_Lvl_Hdr and then Lvl_Hdr.Theme_Audio_Id /= 0
        and then Lvl_Hdr.Theme_Audio_Id /= 16#FFFF#
      then
         Enqueue_Audio (Ctx, U32 (Lvl_Hdr.Theme_Audio_Id), 160, 0, 1);
      end if;

      Rebuild_Blockers (Ctx, S);
      Snap_To_Walkable (Ctx, S, Start_X, Start_Y);

      Alloc_Entity (Kind_Player, H_Player, Ent_Ok);
      if Ent_Ok then
         Player_Ent := H_Player;
         Get_Entity (H_Player, Rec, Ent_Ok);
         if S.Has_Hero_Base then
            Rec.Base_Stats := S.Hero_Base;
         else
            Apply_Class_Base_Stats (Rec.Base_Stats, S.Campaign.Hero_Class);
            S.Hero_Base := Rec.Base_Stats;
            S.Has_Hero_Base := True;
         end if;
         Rec.X_Px := Start_X;
         Rec.Y_Px := Start_Y;
         Rec.Target_X := Start_X;
         Rec.Target_Y := Start_Y;
         Rec.Pox_Asset_Id := S.Player_Pox_Id;
         Rec.Facing := 5;
         Rec.Frame_Idx := Idle_Frame_For (Ctx, Rec.Pox_Asset_Id, Rec.Facing);
         Rec.Hp := S.Combat.Max_Hp;
         Rec.Max_Hp := S.Combat.Max_Hp;
         Rec.Mana := S.Combat.Max_Mana;
         Rec.Max_Mana := S.Combat.Max_Mana;
         Rec.Tint_Rgb565 := 16#FFFF#;
         Set_Entity (H_Player, Rec, Ent_Ok);
         Recalculate_Stats
           (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Rec, S.Gear, S.Combat_On, S.Combat,
            Timed_Shadow => S.Shadow_Ticks > 0);
      end if;

      Alloc_Entity (Kind_Companion, H_Comp, Ent_Ok);
      if Ent_Ok then
         Companion_Ent := H_Comp;
         Get_Entity (H_Comp, Rec, Ent_Ok);
         Rec.X_Px := Start_X - 36;
         Rec.Y_Px := Start_Y + 24;
         Snap_To_Walkable (Ctx, S, Rec.X_Px, Rec.Y_Px);
         Rec.Target_X := Rec.X_Px;
         Rec.Target_Y := Rec.Y_Px;
         Rec.Pox_Asset_Id := S.Player_Pox_Id;
         Rec.Facing := 5;
         Rec.Frame_Idx := Idle_Frame_For (Ctx, Rec.Pox_Asset_Id, Rec.Facing);
         Rec.Doctrine := S.Doctrine;
         Rec.Stealth_Sync_Hold := S.Stealth_Sync;
         Set_Entity (H_Comp, Rec, Ent_Ok);
      end if;

      Is_Overrun := Is_Overrun_Map (S.Campaign, U16 (S.Cur_Map_Idx));

      if Has_Lvl_Hdr and then Lvl_Hdr.Spawn_Count > 0 and then Lvl_Hdr.Spawns_Off >= 64 then
         Spawn_Cap := Natural'Min (Natural (Lvl_Hdr.Spawn_Count), 200);
         for K in 0 .. Spawn_Cap - 1 loop
            declare
               Off : constant U64 := U64 (Lvl_Hdr.Spawns_Off) + U64 (K) * 80;
            begin
               exit when not Span_In_Bounds (Off, 80, U64 (S.Cur_Lvl_Sz));
               declare
                  LS : Lvl_Spawn
                    with Address => Ctx.Pak_Base + Storage_Offset (Lvl_Base_Off + Off), Import => True;
               begin
                  if LS.Kind = 4 then
                     for CI in Containers'Range loop
                        if not Containers (CI).Used then
                           declare
                              C : Container_Slot_Rec renames Containers (CI);
                              GW_Raw : constant U16 := LS.Pad0 and 16#FF#;
                              GH_Raw : constant U16 := Shift_Right (LS.Pad0, 8) and 16#FF#;
                              Restored : Boolean;
                              Needs_Rebuild : Boolean := False;
                           begin
                              C.Used := True;
                              Alloc_Entity (Kind_Chest, H_Spawn, Ent_Ok);
                              if not Ent_Ok then
                                 C := (others => <>);
                                 exit;
                              end if;
                              C.Ent_Slot := H_Spawn.Idx;
                              C.Spawn_Ordinal := U16 (K);
                              C.Asset_Id := LS.Asset_Id;
                              C.Closed_Frame := U16 (LS.Facing mod 8) * 8;
                              C.Open_Frame := C.Closed_Frame + 7;
                              C.Grid_W := U8 ((if GW_Raw = 0 then 7 else U16'Min (GW_Raw, 7)) * 2);
                              C.Grid_H := U8 ((if GH_Raw = 0 then 7 else U16'Min (GH_Raw, 7)) * 2);
                              C.Radius := I32'Max (16, I32 (LS.Combat));
                              Rec := (X_Px => LS.X, Y_Px => LS.Y, Target_X => LS.X, Target_Y => LS.Y,
                                      Kind => Kind_Chest, Pox_Asset_Id => LS.Asset_Id,
                                      Name_Str_Id => LS.Name_Str_Id, Cnv_Id => Invalid_Idx_U16,
                                      Hp => 1, Max_Hp => 1, others => <>);
                              Restored := Restore_Container (S, C, Needs_Rebuild);
                              if not Restored then
                                 for J in 0 .. 7 loop
                                    if LS.Loot_Item_Ids (J) /= 16#FFFF# and then C.Item_Count < Max_Container_Items then
                                       C.Items (Natural (C.Item_Count)) :=
                                         Roll_Item (LS.Loot_Item_Ids (J), S.Rng_Seed + U16 ((K * 17 + J) mod 65535), S.Campaign.Ruleset);
                                       S.Rng_Seed := S.Rng_Seed + 1;
                                       C.Item_Count := C.Item_Count + 1;
                                    end if;
                                 end loop;
                                 if C.Item_Count = 0 and then S.Campaign.Ruleset = ARPG_D2 and then Pak_Header_Cache.Items_Count > 0 then
                                    declare
                                       Base_Id : U32;
                                       IR : Item_Record; IR_Ok : Boolean;
                                    begin
                                       for L in 0 .. 23 loop
                                          Base_Id := (U32 (K * 7) + U32 (L)) mod Pak_Header_Cache.Items_Count;
                                          Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Base_Id, IR, IR_Ok);
                                          if IR_Ok and then IR.Inv_Pox_Asset_Id /= Invalid_Asset_Id then
                                             for R in 0 .. (if (U32 (S.Rng_Seed) + U32 (K + L)) mod 100 < 20 then 1 else 0) loop
                                                if C.Item_Count < Max_Container_Items then
                                                   C.Items (Natural (C.Item_Count)) := (Base_Id => U16 (Base_Id), others => <>);
                                                   C.Item_Count := C.Item_Count + 1;
                                                end if;
                                             end loop;
                                             exit;
                                          end if;
                                       end loop;
                                    end;
                                 end if;
                              end if;
                              Rec.Frame_Idx := (if C.Opened then C.Open_Frame else C.Closed_Frame);
                              Set_Entity (H_Spawn, Rec, Ent_Ok);
                              if not Ent_Ok then
                                 Free_Entity (H_Spawn);
                                 C := (others => <>);
                              elsif not Restored or else Needs_Rebuild then
                                 Rebuild_Container_Grid (Ctx, CI);
                              end if;
                           end;
                           exit;
                        end if;
                     end loop;
                  elsif LS.Kind = 5 then
                     Spawn_Ground_Item
                       (Roll_Item ((if LS.Loot_Item_Ids (0) /= 16#FFFF# then LS.Loot_Item_Ids (0) else 0),
                                   S.Rng_Seed + U16 (K mod 65535), S.Campaign.Ruleset),
                        (X_Px => LS.X, Y_Px => LS.Y, Target_X => LS.X, Target_Y => LS.Y,
                         Pox_Asset_Id => (if LS.Asset_Id /= Invalid_Asset_Id then LS.Asset_Id else Small_Sack_Id),
                         Name_Str_Id => LS.Name_Str_Id, others => <>));
                  else
                     declare
                        Sp_Kind : constant Entity_Kind := (if LS.Alliance = 2 then Kind_Enemy else Kind_Npc);
                     begin
                        Alloc_Entity (Sp_Kind, H_Spawn, Ent_Ok);
                        if Ent_Ok then
                           if Sp_Kind = Kind_Npc then Npc_Spawn_Ordinals (Natural (H_Spawn.Idx)) := U16 (K); end if;
                           Get_Entity (H_Spawn, Rec, Ent_Ok);
                           Rec.X_Px := LS.X; Rec.Y_Px := LS.Y;
                           Snap_To_Walkable (Ctx, S, Rec.X_Px, Rec.Y_Px);
                           Rec.Target_X := Rec.X_Px; Rec.Target_Y := Rec.Y_Px;
                           Rec.Pox_Asset_Id := LS.Asset_Id;
                           Rec.Facing := U8 (LS.Facing mod 8);
                           Rec.Frame_Idx := Idle_Frame_For (Ctx, Rec.Pox_Asset_Id, Rec.Facing);
                           Rec.Cnv_Id := LS.Cnv_Id;
                           Rec.Name_Str_Id := LS.Name_Str_Id;
                           Rec.Alliance := LS.Alliance;
                           if Sp_Kind = Kind_Enemy then
                              for J in LS.Equip_Item_Ids'Range loop
                                 Rec.Equip_Items (Equip_Slot (J)) := LS.Equip_Item_Ids (J);
                              end loop;
                              Enemies_Seen := Enemies_Seen + 1;
                              Rec.Hp := Dynamic_TP_Scaling (S.Campaign, I32'Max (20, I32 (LS.Hp)));
                              Rec.Max_Hp := Rec.Hp;
                              Rec.Mana := I32 (LS.Mana);
                              Rec.Max_Mana := Rec.Mana;
                              if (S.Campaign.Ruleset = ARPG_D2 or else Is_Overrun) and then (K mod 6 = 0 or else Is_Overrun) then
                                 Rec.Is_Champion := True;
                                 Rec.Champ_Trait := Champion_Mod'Val (1 + (K mod 5));
                                 Rec.Tint_Rgb565 := SoA.Affixes.Rarity_Tint_Rgb565 (Rarity_Unique, False, True, False);
                              end if;
                           else
                              Rec.Hp := I32'Max (20, I32 (LS.Hp));
                              Rec.Max_Hp := Rec.Hp;
                           end if;
                           Set_Entity (H_Spawn, Rec, Ent_Ok);
                        end if;
                     end;
                  end if;
               end;
            end;
         end loop;
      end if;

      --  Ensure ARPG_D2 / Overrun / Phase3 test Champion patrol exists even on peaceful interiors
      if Enemies_Seen = 0 and then (Is_Overrun or else not Has_Lvl_Hdr) then
         declare
            type Off_Pair is record
               DX, DY : I32;
            end record;
            type Off_Arr is array (0 .. 15) of Off_Pair;
            Cands : constant Off_Arr :=
              ((160, 80), (192, 64), (128, 96), (96, 128),
               (-160, 80), (-192, 64), (-140, 96), (224, 32),
               (-224, 32), (0, 160), (0, -160), (180, -96),
               (-180, -96), (240, 80), (-240, 80), (180, -32));
            Used : array (Cands'Range) of Boolean := (others => False);
            SX   : I32;
            SY   : I32;
         begin
            for K in 0 .. (if Is_Overrun then 3 else 1) loop
               Alloc_Entity (Kind_Enemy, H_Spawn, Ent_Ok);
               if Ent_Ok then
                  Get_Entity (H_Spawn, Rec, Ent_Ok);
                  SX := Start_X + 180 + I32 (K) * 32;
                  SY := Start_Y - 32 + I32 (K) * 16;
                  if Has_Lvl_Hdr then
                     for CI in Cands'Range loop
                        if not Used (CI)
                          and then Is_Walkable_Px (Ctx, S, Start_X + Cands (CI).DX, Start_Y + Cands (CI).DY)
                        then
                           SX := Start_X + Cands (CI).DX;
                           SY := Start_Y + Cands (CI).DY;
                           Used (CI) := True;
                           exit;
                        end if;
                     end loop;
                  end if;
                  Rec.X_Px := SX;
                  Rec.Y_Px := SY;
                  Rec.Target_X := Rec.X_Px;
                  Rec.Target_Y := Rec.Y_Px;
                  Rec.Pox_Asset_Id := S.Player_Pox_Id;
                  Rec.Facing := 5;
                  Rec.Frame_Idx := Idle_Frame_For (Ctx, Rec.Pox_Asset_Id, Rec.Facing);
                  Rec.Hp := Dynamic_TP_Scaling (S.Campaign, 35);
                  Rec.Max_Hp := Rec.Hp;
                  if S.Campaign.Ruleset = ARPG_D2 and then (K = 0 or else Is_Overrun) then
                     Rec.Is_Champion := True;
                     Rec.Champ_Trait := Champ_Extra_Fast;
                     Rec.Tint_Rgb565 := SoA.Affixes.Rarity_Tint_Rgb565 (Rarity_Unique, False, True, False);
                  end if;
                  Set_Entity (H_Spawn, Rec, Ent_Ok);
               end if;
            end loop;
         end;
      end if;
      Rebuild_Blockers (Ctx, S);
      Get_Entity (Player_Ent, Rec, Ent_Ok);
      if Ent_Ok then
         declare
            Old_PX : constant I32 := Rec.X_Px;
            Old_PY : constant I32 := Rec.Y_Px;
            X : I32 := Dest_X;
            Y : I32 := Dest_Y;
         begin
            Snap_To_Walkable (Ctx, S, Rec.X_Px, Rec.Y_Px);
            if Has_Dest and then X >= 0 and then Y >= 0
              and then X < I32 (S.Cur_Map_W) * Tile_W
              and then Y < I32 (S.Cur_Map_H) * Tile_H then
               Snap_To_Walkable (Ctx, S, X, Y);
               if Is_Walkable_Px (Ctx, S, X, Y) then
                  Rec.X_Px := X; Rec.Y_Px := Y;
               end if;
            end if;
            if Rec.X_Px /= Old_PX or else Rec.Y_Px /= Old_PY then
               Rec.Target_X := Rec.X_Px; Rec.Target_Y := Rec.Y_Px;
               Set_Entity (Player_Ent, Rec, Ent_Ok);
            end if;
         end;
      end if;
      if Has_Dest then
         Get_Entity (Player_Ent, Rec, Ent_Ok);
         if Ent_Ok then
            Start_X := Rec.X_Px; Start_Y := Rec.Y_Px;
            Get_Entity (Companion_Ent, Rec, Ent_Ok);
            if Ent_Ok then
               Rec.X_Px := Start_X; Rec.Y_Px := Start_Y;
               Rec.Target_X := Start_X; Rec.Target_Y := Start_Y;
               Set_Entity (Companion_Ent, Rec, Ent_Ok);
            end if;
         end if;
      end if;
      declare
         Cur_Fog_Bytes : constant U64 := U64'Min
           (SoA.Arenas.Level_Fog_Cap, U64 (S.Cur_Map_W) * U64 (S.Cur_Map_H) * 4);
      begin
         if SoA.Arenas.Level_Addr /= System.Null_Address then
            SoA.Arenas.Zero_Memory
              (SoA.Arenas.Arena_Subptr (SoA.Arenas.Level_Addr, SoA.Arenas.Level_Fog_Off),
               U64'Min (SoA.Arenas.Level_Fog_Cap, U64'Max (Last_Fog_Bytes, Cur_Fog_Bytes)));
         end if;
         Last_Fog_Bytes := Cur_Fog_Bytes;
      end;
      Refresh_Fog (Ctx, S);
   end Load_Map_Internal;

   procedure Equip_Starter_Gear (Ctx : SoA_Shared_Context; S : in out Save_World_Record) is
      function Find_By_Mask (Mask : U32; Req_Type : I32 := -1; Skip : Natural := 0) return U32 is
         Count : Natural := 0;
         IR    : Item_Record;
         IR_Ok : Boolean;
      begin
         if not Has_Pak_Cache or else Pak_Header_Cache.Items_Count = 0 then
            return Invalid_Asset_Id;
         end if;
         for I in 0 .. Pak_Header_Cache.Items_Count - 1 loop
            Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (I), IR, IR_Ok);
            if IR_Ok and then (IR.Slots_Mask and Mask) /= 0 and then IR.Inv_Pox_Asset_Id /= Invalid_Asset_Id and then IR.Part_Xref_Id /= 16#FFFF# and then (Req_Type < 0 or else I32 (IR.Item_Type) = Req_Type) then
               if Count = Skip then return U32 (I); end if;
               Count := Count + 1;
            end if;
         end loop;
         return 16#FFFF_FFFF#;
      end Find_By_Mask;

      I_Idx  : U32;
      IR     : Item_Record;
      IR_Ok  : Boolean;
      Added_Ok : Boolean;
      procedure Equip (Slot : Equip_Slot; Mask : U32; Req_Type : I32 := -1; Skip : Natural := 0) is
      begin
         I_Idx := Find_By_Mask (Mask, Req_Type, Skip);
         if I_Idx /= 16#FFFF_FFFF# then
            Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, I_Idx, IR, IR_Ok);
            if IR_Ok then
               S.Gear.Equip (Slot) := (Base_Id => U16 (I_Idx), others => <>);
               S.Gear.Equip_Present (Slot) := True;
            end if;
         end if;
      end Equip;
   begin
      Equip (Slot_Chest1, 16#0001#);
      Equip (Slot_Leg1, 16#0040#);
      Equip (Slot_Boot, 16#0100#);
      if S.Campaign.Hero_Class = 1 then
         Equip (Slot_Weapon, 16#8000#, 0);
         I_Idx := Find_By_Mask (16#8000#, 1, 0);
         if I_Idx /= 16#FFFF_FFFF# then
            Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, I_Idx, IR, IR_Ok);
            if IR_Ok then
               S.Gear.Alt_Weapon := (Base_Id => U16 (I_Idx), others => <>);
               S.Gear.Alt_Weapon_Present := True;
            end if;
         end if;
      else
         Equip (Slot_Weapon, 16#8000#, 1);
         I_Idx := Find_By_Mask (16#8000#, 0, 0);
         if I_Idx /= 16#FFFF_FFFF# then
            Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, I_Idx, IR, IR_Ok);
            if IR_Ok then
               S.Gear.Alt_Weapon := (Base_Id => U16 (I_Idx), others => <>);
               S.Gear.Alt_Weapon_Present := True;
            end if;
         end if;
         Equip (Slot_Shield, 16#10000#);
      end if;
      I_Idx := Find_By_Mask (16#0004#);
      if I_Idx /= 16#FFFF_FFFF# then
         Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, I_Idx, IR, IR_Ok);
         if IR_Ok then
            Add_To_Backpack (S.Gear, (Base_Id => U16 (I_Idx), others => <>), U16'Max (1, U16'Min (Backpack_W, IR.Inv_W)), U16'Max (1, U16'Min (Backpack_H, IR.Inv_H)), Added_Ok);
         end if;
      end if;
      I_Idx := Find_By_Mask (16#8000#, -1, 1);
      if I_Idx /= 16#FFFF_FFFF# then
         Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, I_Idx, IR, IR_Ok);
         if IR_Ok then
            Add_To_Backpack (S.Gear, (Base_Id => U16 (I_Idx), others => <>), U16'Max (1, U16'Min (Backpack_W, IR.Inv_W)), U16'Max (1, U16'Min (Backpack_H, IR.Inv_H)), Added_Ok);
         end if;
      end if;
   end Equip_Starter_Gear;

   function Core_Init (Ctx_Ptr : System.Address) return C_Bool is
      Cfg      : SoA_Boot_Config;
      Has_Cfg  : Boolean;
      Lang     : Lang_Kind := Lang_EN;
      Chap     : U16 := 1;
      Rules    : Ruleset_Mode := Classic_Purist;
      Diff     : Difficulty_Tier := Siege;
      Ok       : Boolean;
      Start_M  : U32 := 0;
      Found_M  : Boolean;
   begin
      if Ctx_Ptr = System.Null_Address then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Ctx_Ptr, Import => True;
      begin
         SoA.Arenas.Configure_Arenas
           (Ctx.Static_Arena, Ctx.Static_Cap,
            Ctx.Save_Slab, Ctx.Save_Cap,
            Ctx.Level_Arena, Ctx.Level_Cap, Ok);
         if not Ok then
            return C_Bool'(False);
         end if;
         Last_Fog_Bytes := 0;

         Read_Boot_Config (Ctx.Static_Arena, Ctx.Static_Cap, Cfg, Has_Cfg);
         if Has_Cfg then
            if Cfg.Initial_Lang = 1 then
               Lang := Lang_DE;
            end if;
            if Cfg.Initial_Chapter > 0 then
               Chap := U16 (Cfg.Initial_Chapter);
            end if;
            if (Cfg.Flags and Boot_Ruleset_ARPG_D2) /= 0 then
               Rules := ARPG_D2;
            end if;
            case (Cfg.Flags and Boot_Difficulty_Mask) / 2 is
               when 1      => Diff := Blood_Siege;
               when 2      => Diff := Doom_Of_Avalon;
               when others => Diff := Siege;
            end case;
         end if;

         Reset_Shared_Vault;
         Has_Pak_Cache := False;
         if Ctx.Pak_Base /= System.Null_Address and then Ctx.Pak_Size >= 4096 then
            Read_Pak_Header (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Has_Pak_Cache);
         end if;
         Last_Ctx_Addr := Ctx_Ptr;
         Cnv_State := (others => <>);
         Cnv_Speaker_Name_Id := 0;

         Sfx_Sword_Id := Invalid_Asset_Id; Sfx_Arrow_Id := Invalid_Asset_Id;
         Sfx_Grunt_Id := Invalid_Asset_Id; Sfx_Kill_Id := Invalid_Asset_Id;
         Sfx_Heal_Id := Invalid_Asset_Id; Sfx_Freeze_Id := Invalid_Asset_Id;
         Sfx_Fire_Id := Invalid_Asset_Id; Sfx_Shadow_Id := Invalid_Asset_Id;
         Sfx_Door_Id := Invalid_Asset_Id;
         Sfx_Bow_Id := Invalid_Asset_Id; Sfx_Fire_Hit_Id := Invalid_Asset_Id;
         Sfx_Charge_Id := Invalid_Asset_Id; Sfx_Aura_Id := Invalid_Asset_Id;
         Sfx_Death_Id := Invalid_Asset_Id; Sfx_Push_Id := Invalid_Asset_Id;
         Sfx_Shrapnel_Id := Invalid_Asset_Id; Sfx_Chest_Id := Invalid_Asset_Id;
         Spell_Fireball_Id := Invalid_Asset_Id; Spell_Frost_Id := Invalid_Asset_Id;
         Spell_Lightning_Id := Invalid_Asset_Id; Spell_Heal_Id := Invalid_Asset_Id;
         Spell_Hold_Id := Invalid_Asset_Id; Small_Sack_Id := Invalid_Asset_Id;
         Summon_Rat_Id := Invalid_Asset_Id; Summon_Wolf_Id := Invalid_Asset_Id; Summon_Great_Wolf_Id := Invalid_Asset_Id;

         if Has_Pak_Cache and then Pak_Header_Cache.Asset_Dir_Count > 0 then
            declare
               H_Sword : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/swordwme.wav");
               H_Arrow : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/arrowflesh.wav");
               H_Grunt : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/malegrunt5.wav");
               H_Kill : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/malekill.wav");
               H_Heal : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/healspell.wav");
               H_Freeze : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/freezespell2.wav");
               H_Fire : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/firecast.wav");
               H_Shadow : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/shadow.wav");
               H_Door : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/bigcastledoor.wav");
               H_Bow : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/shortbow.wav");
               H_Fire_Hit : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/wzrdfrballhit3.wav");
               H_Charge : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/chargecast.wav");
               H_Aura : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/auraspel.wav");
               H_Death : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/deathvortex.wav");
               H_Push : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/pushcast.wav");
               H_Shrapnel : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/shrapnellspell.wav");
               H_Chest : constant U64 := Fnv1a64_CI ("artlib/resources/audio/sfx/woodches.wav");
               H_Fireball : constant U64 := Fnv1a64_CI ("artlib/resources/engine/weaponprojectiles/fireball1(lvl2).pox");
               H_Fire_Spell : constant U64 := Fnv1a64_CI ("artlib/resources/engine/spells/firespell.pox");
               H_Frost : constant U64 := Fnv1a64_CI ("artlib/resources/engine/weaponprojectiles/frostball.pox");
               H_Frost_Spell : constant U64 := Fnv1a64_CI ("artlib/resources/engine/spells/frost.pox");
               H_Lightning : constant U64 := Fnv1a64_CI ("artlib/resources/engine/weaponprojectiles/lightningball3.pox");
               H_Lightning_Spell : constant U64 := Fnv1a64_CI ("artlib/resources/engine/spells/magebluespellcast1.pox");
               H_Heal_Spell : constant U64 := Fnv1a64_CI ("artlib/resources/engine/spells/healcast.pox");
               H_Glow : constant U64 := Fnv1a64_CI ("artlib/resources/engine/spells/glow.pox");
               H_Hold : constant U64 := Fnv1a64_CI ("artlib/resources/engine/spells/holdcast.pox");
               H_Rat : constant U64 := Fnv1a64_CI ("artlib/resources/spriteobject/character/animals/rat.pox");
               H_Wolf : constant U64 := Fnv1a64_CI ("artlib/resources/spriteobject/character/animals/wolf1.pox");
               H_Great_Wolf : constant U64 := Fnv1a64_CI ("artlib/resources/spriteobject/character/animals/direwolf.pox");
               H_Small_Sack : constant U64 := Fnv1a64_CI ("artlib/resources/spriteobject/items/smallsack.pox");
            begin
            for I in 0 .. Pak_Header_Cache.Asset_Dir_Count - 1 loop
               declare
                  E : Pak_Asset_Entry;
                  Valid : Boolean;
                  Aid : U32;
               begin
                  Read_Asset_Entry (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, I, E, Valid);
                  exit when not Valid;
                  Aid := (if E.Asset_Id = Invalid_Asset_Id then I else E.Asset_Id);
                  
                  if E.Name_Hash = H_Sword then Sfx_Sword_Id := Aid;
                  elsif E.Name_Hash = H_Arrow then Sfx_Arrow_Id := Aid;
                  elsif E.Name_Hash = H_Grunt then Sfx_Grunt_Id := Aid;
                  elsif E.Name_Hash = H_Kill then Sfx_Kill_Id := Aid;
                  elsif E.Name_Hash = H_Heal then Sfx_Heal_Id := Aid;
                  elsif E.Name_Hash = H_Freeze then Sfx_Freeze_Id := Aid;
                  elsif E.Name_Hash = H_Fire then Sfx_Fire_Id := Aid;
                  elsif E.Name_Hash = H_Shadow then Sfx_Shadow_Id := Aid;
                  elsif E.Name_Hash = H_Door then Sfx_Door_Id := Aid;
                  elsif E.Name_Hash = H_Bow then Sfx_Bow_Id := Aid;
                  elsif E.Name_Hash = H_Fire_Hit then Sfx_Fire_Hit_Id := Aid;
                  elsif E.Name_Hash = H_Charge then Sfx_Charge_Id := Aid;
                  elsif E.Name_Hash = H_Aura then Sfx_Aura_Id := Aid;
                  elsif E.Name_Hash = H_Death then Sfx_Death_Id := Aid;
                  elsif E.Name_Hash = H_Push then Sfx_Push_Id := Aid;
                  elsif E.Name_Hash = H_Shrapnel then Sfx_Shrapnel_Id := Aid;
                  elsif E.Name_Hash = H_Chest then Sfx_Chest_Id := Aid;
                  -- Pox cache
                  elsif E.Name_Hash = H_Fireball then Spell_Fireball_Id := Aid;
                  elsif E.Name_Hash = H_Fire_Spell and Spell_Fireball_Id = Invalid_Asset_Id then Spell_Fireball_Id := Aid;
                  elsif E.Name_Hash = H_Frost then Spell_Frost_Id := Aid;
                  elsif E.Name_Hash = H_Frost_Spell and Spell_Frost_Id = Invalid_Asset_Id then Spell_Frost_Id := Aid;
                  elsif E.Name_Hash = H_Lightning then Spell_Lightning_Id := Aid;
                  elsif E.Name_Hash = H_Lightning_Spell and Spell_Lightning_Id = Invalid_Asset_Id then Spell_Lightning_Id := Aid;
                  elsif E.Name_Hash = H_Heal_Spell then Spell_Heal_Id := Aid;
                  elsif E.Name_Hash = H_Glow and Spell_Heal_Id = Invalid_Asset_Id then Spell_Heal_Id := Aid;
                  elsif E.Name_Hash = H_Hold then Spell_Hold_Id := Aid;
                  elsif E.Name_Hash = H_Rat then Summon_Rat_Id := Aid;
                  elsif E.Name_Hash = H_Wolf then Summon_Wolf_Id := Aid;
                  elsif E.Name_Hash = H_Great_Wolf then Summon_Great_Wolf_Id := Aid;
                  elsif E.Name_Hash = H_Small_Sack then Small_Sack_Id := Aid;
                  end if;
               end;
            end loop;
            end;
         end if;

         declare
            S  : Save_World_Record with Address => Save_Ptr, Import => True;
            P0 : Entity_Record;
         begin
            S := (others => <>);
            Door_Auto_Cd := (others => 0);
            S.Auto_Pickup := True;
            Init_Campaign (S.Campaign, Lang, Chap, Rules, Diff);
            S.Campaign.Training_Pts := 10;
            Init_Hero_Gear (S.Gear);
            S.Gear.Crowns := 5;
            S.Arpg_Starter_Granted := (Rules = ARPG_D2);
            if Rules = ARPG_D2 then
               S.Gear.Crowns := 150;
               S.Gear.Runes_Count (1) := 3;
               S.Gear.Runes_Count (16) := 1;
               S.Gear.Runes_Count (4) := 1;
               S.Gear.Runes_Count (6) := 1;
               S.Gear.Monster_Trophies := 2;
            end if;
            Equip_Starter_Gear (Ctx, S);
            S.Paused       := False;
            S.Active_Quest_Count := 0;
            S.Active_Quests := (others => 0);
            S.Title_Bits := (others => 0);
   S.Spell_Cd := (others => 0);
S.Spell_Cd_30 := (others => 0);
S.Learned_Spells_Mask := SoA.Spells.Starter_Spells_Mask;
S.Buff_Ticks := (others => 0);
S.Death_Screen_Id := 0;
S.Max_Party_Size := 3;
S.Hero_Frozen := False;
S.Fade_Ticks := 0;
            S.Proj_Cd := 0;
            S.Shadow_Ticks := 0;
            S.Combat_On    := False;
            S.Party_Joined := False;
            S.Stealth_Sync := False;
            S.Doctrine     := Hold_And_Ambush;
            S.Tick_Counter := 0;
            S.Hud_Dirty    := 1;
            S.Rng_Seed     := 1337;
            S.Screen_Mode  := 2;
            S.Has_Oathword := False;
            S.Active_Charm_Mask := 0;
            S.Player_Pox_Id := Resolve_Hero_Pox (Ctx);
            Set_Status (S, "Siege of Avalon v1.3.1 Ready", "Belagerung von Avalon v1.3.1 Bereit");

            if Has_Cfg and then Cfg.Start_Map_Hash /= 0 and then Ctx.Pak_Base /= System.Null_Address and then Has_Pak_Cache then
               Find_Map_By_Hash32 (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Cfg.Start_Map_Hash, Start_M, Found_M);
               if not Found_M then
                  Start_M := 0;
               end if;
            elsif Has_Pak_Cache and then Ctx.Pak_Base /= System.Null_Address then
               Find_Map_By_Hash (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Fnv1a64_CI ("okeepl2"), Start_M, Found_M);
               if not Found_M then
                  Start_M := 0;
               end if;
            end if;

            P0 := (others => <>);
            Apply_Class_Base_Stats (P0.Base_Stats, S.Campaign.Hero_Class);
            S.Hero_Base := P0.Base_Stats; S.Has_Hero_Base := True;
            Recalculate_Stats (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, P0, S.Gear, S.Combat_On, S.Combat);
            Load_Map_Internal (Ctx, S, Start_M);
            Ctx.Hud_Dirty_Gen := S.Hud_Dirty;
            Ctx.World_Idle_Can_Sleep := C_Bool'(True);
         end;
         return C_Bool'(True);
      end;
   end Core_Init;

   Facing_X : constant array (0 .. 7) of I32 := (-1, 0, 1, 1, 1, 0, -1, -1);
   Facing_Y : constant array (0 .. 7) of I32 := (-1, -1, -1, 0, 1, 1, 1, 0);

   function In_Forward_Cone (DX, DY, Aim_X, Aim_Y : Integer_64) return Boolean is
      Dot : constant Integer_64 := DX * Aim_X + DY * Aim_Y;
      D2 : constant Integer_64 := DX * DX + DY * DY;
      Aim_Len2 : constant Integer_64 := Aim_X * Aim_X + Aim_Y * Aim_Y;
   begin
      return D2 <= 96 * 96 and then Dot > 0 and then Aim_Len2 > 0
        and then Dot * Dot * 2 >= D2 * Aim_Len2;
   end In_Forward_Cone;

   function Enemy_Target_Has_Los
     (S : Save_World_Record; Hero, Enemy : Entity_Record;
      Los_Addr : System.Address; Los_Bytes : U64; Is_Mask16 : Boolean)
      return Boolean
   is
   begin
      return Los_Addr = Null_Address or else Los_Bytes = 0
        or else SoA.Pathfinding.Has_Line_Of_Sight
          (Hero.X_Px, Hero.Y_Px, Enemy.X_Px, Enemy.Y_Px, S.Cur_Map_W, S.Cur_Map_H,
           Los_Addr, Los_Bytes, Is_Mask16, Live_Blockers);
   end Enemy_Target_Has_Los;

function Clamp_Active_Spell (Spell_Idx : U8) return U8;

procedure Get_Enemy_Defense
  (Ctx : SoA_Shared_Context; Enemy : Entity_Record;
   Res_Inv, Res_Pct : out Res_I32_Array_10)
is
   Item : Item_Record;
   Ok : Boolean;
begin
   Res_Inv := (others => 0);
   Res_Pct := (others => 0);
   if Ctx.Pak_Base = Null_Address or else not Has_Pak_Cache then return; end if;
   for Slot in Enemy.Equip_Items'Range loop
      if Enemy.Equip_Items (Slot) /= Invalid_Idx_U16 then
         Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
           U32 (Enemy.Equip_Items (Slot)), Item, Ok);
         if Ok then
            for R in Res_Inv'Range loop
               Res_Inv (R) := Res_Inv (R) + I32 (Item.Res_Inv (R));
               Res_Pct (R) := Res_Pct (R) + I32 (Item.Res_Pct (R));
            end loop;
         end if;
      end if;
   end loop;
   for R in Res_Pct'Range loop
      Res_Pct (R) := I32'Max (-100, I32'Min (95, Res_Pct (R)));
   end loop;
end Get_Enemy_Defense;

procedure Spell_Hit
  (Ctx : SoA_Shared_Context; S : Save_World_Record; Hero : in out Entity_Record;
   Enemy : in out Entity_Record; Channel : U8; Power, Stun : I32;
   Damage, CC : out I32; Sec_Channel : U8 := 255; Sec_Power : I32 := -1)
is
   Amount : Dmg_I32_Array_11 := (others => 0);
   Res_Inv, Res_Pct : Res_I32_Array_10;
begin
   if Channel <= 10 then Amount (Natural (Channel)) := I32'Max (0, Power); end if;
   if Sec_Channel <= 10 then
      Amount (Natural (Sec_Channel)) := Amount (Natural (Sec_Channel)) +
        I32'Max (1, (if Sec_Power < 0 then Power else Sec_Power) / 2);
   end if;
   Get_Enemy_Defense (Ctx, Enemy, Res_Inv, Res_Pct);
   Apply_Typed_Hit (S.Campaign.Ruleset, S.Combat, S.Rng_Seed, Hero, Enemy,
     Amount, Amount, Res_Inv, Res_Pct, 0, Stun, False, Damage, CC);
end Spell_Hit;

procedure Melee_Hit
  (Ctx : SoA_Shared_Context; S : Save_World_Record;
   Hero, Enemy : in out Entity_Record; Damage, CC : out I32)
is
   Det : Combat_Details_Record;
   Res_Inv, Res_Pct : Res_I32_Array_10;
   Ch : Natural := 0;
   Bonus : constant I32 := I32'Max (0, S.Combat.Attack_Bonus);
begin
   Recalculate_Combat_Details (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
     Hero, S.Gear, S.Combat_On, S.Buff_Ticks, S.Combat, Det);
   if Det.Dmg_Max (2) > 0 then
      Ch := 2;
   elsif Det.Dmg_Max (1) > 0 then
      Ch := 1;
   end if;
   Det.Dmg_Min (Ch) := I32 (Long_Long_Integer'Min
     (Long_Long_Integer (I32'Last), Long_Long_Integer (Det.Dmg_Min (Ch)) + Long_Long_Integer (Bonus)));
   Det.Dmg_Max (Ch) := I32 (Long_Long_Integer'Min
     (Long_Long_Integer (I32'Last), Long_Long_Integer (Det.Dmg_Max (Ch)) + Long_Long_Integer (Bonus)));
   Get_Enemy_Defense (Ctx, Enemy, Res_Inv, Res_Pct);
   Apply_Typed_Hit (S.Campaign.Ruleset, S.Combat, S.Rng_Seed, Hero, Enemy,
     Det.Dmg_Min, Det.Dmg_Max, Res_Inv, Res_Pct, 0, 6, True, Damage, CC);
end Melee_Hit;

procedure Cast_Action
  (Ctx : in out SoA_Shared_Context; S : in out Save_World_Record;
   Hero : in out Entity_Record; Bits : U32; Mouse_X, Mouse_Y : I32;
   Dirty : in out Boolean)
is
   use type SoA.Spells.Spell_Kind;
   Slot : Natural := 0;
   Spell_Id : U8;
   TX : I32 := Mouse_X;
   TY : I32 := Mouse_Y;
   E : Entity_Record;
   H : Entity_Handle;
   Ok, Spawned : Boolean;
   Damage, CC : I32;
   Best : U16 := Invalid_Idx_U16;
   Best_D2 : Integer_64 := Integer_64'Last;
   Aid : U32 := Sfx_Fire_Id;
   Cooldown : constant I32 := (if (Bits and In_Cast) /= 0 then 25 else 12);
   Col_Addr, Los_Addr : System.Address;
   Col_Bytes, Los_Bytes : U64;
   Is_Mask16 : Boolean;
begin
   if S.Hero_Frozen then return; end if;
   if Hero.Cast_Cooldown_Ticks > 0
     or else (Bits and (In_Cast or In_Skill_1 or In_Skill_2 or In_Skill_3 or In_Skill_4)) = 0
   then return; end if;
   if (Bits and In_Skill_1) /= 0 then Slot := 1;
   elsif (Bits and In_Skill_2) /= 0 then Slot := 2;
   elsif (Bits and In_Skill_3) /= 0 then Slot := 3;
   elsif (Bits and In_Skill_4) /= 0 then Slot := 4;
   end if;
   if S.Screen_Mode /= 2 then
      Hero.Cast_Cooldown_Ticks := Cooldown; Dirty := True; return;
   end if;
   if Slot = 0 then Spell_Id := Clamp_Active_Spell (S.Active_Spell);
   elsif S.Quick_Skills (Slot - 1) in 1 .. 30 then
      Spell_Id := U8 (S.Quick_Skills (Slot - 1));
   else
      Spell_Id := (case Slot is when 1 => 1, when 2 => 2, when 3 => 5, when others => 6);
   end if;
   declare
      Def : constant SoA.Spells.Spell_Def := SoA.Spells.Get_Spell (Spell_Id);
      Rank_Bonus : constant I32 :=
        (if S.Campaign.Ruleset = ARPG_D2 then I32'Max (0, S.Combat.Spell_Ranks) * 3 else 0);
      Power : constant I32 := I32 (Def.Base_Power) +
        (if Def.Base_Power > 0 or else Spell_Id in 7 | 28 then Rank_Bonus else 0);
   begin
      if not SoA.Spells.Is_Learned (S.Learned_Spells_Mask, Spell_Id)
        or else Hero.Mana < I32 (Def.Mana_Cost)
        or else S.Spell_Cd_30 (Natural (Spell_Id)) /= 0 or else Hero.Hp <= 0
      then return; end if;
      if S.Target_Enemy_Slot < Max_Entities and then Slot_Is_Valid (S.Target_Enemy_Slot) then
         Get_Entity (Slot_Handle (S.Target_Enemy_Slot), E, Ok);
         if Ok and then E.Kind = Kind_Enemy and then E.Hp > 0 then TX := E.X_Px; TY := E.Y_Px; end if;
      end if;
      if TX = 0 and then TY = 0 then TX := Hero.X_Px; TY := Hero.Y_Px; end if;
      case Def.Kind is
         when SoA.Spells.Spell_Projectile | SoA.Spells.Spell_Multi_Projectile =>
            declare
               DX : I32 := TX - Hero.X_Px;
               DY : I32 := TY - Hero.Y_Px;
               Len : I32;
               Count : constant Natural := (if Def.Kind = SoA.Spells.Spell_Projectile then 1 else Natural (U8'Min (Def.Projectile_Count, 5)));
               Offset : I32;
               Any : Boolean := False;
            begin
               if DX = 0 and then DY = 0 then
                  DX := Facing_X (Natural (Hero.Facing mod 8)) * 240;
                  DY := Facing_Y (Natural (Hero.Facing mod 8)) * 240;
                  TX := Hero.X_Px + DX; TY := Hero.Y_Px + DY;
               end if;
               Len := I32'Max (1, Isqrt (Integer_64 (DX) * Integer_64 (DX) + Integer_64 (DY) * Integer_64 (DY)));
               for I in 1 .. Count loop
                  Offset := (case I is when 1 => 0, when 2 => 12, when 3 => -12, when 4 => 24, when others => -24);
                  Spawn_Projectile (Hero, TX - DY * Offset / Len, TY + DX * Offset / Len, I16 (Spell_Id) + 10, Spawned);
                  Any := Any or Spawned;
               end loop;
               if not Any then return; end if;
            end;
         when SoA.Spells.Spell_Self_Heal | SoA.Spells.Spell_Party_Heal =>
            declare
               Amount : constant I32 := I32'Max (0, Power + S.Combat.Mysticism * 2);
            begin
               Damage := I32'Min (Amount, I32'Max (0, Hero.Max_Hp - Hero.Hp));
               Hero.Hp := Hero.Hp + Damage; Push_Fx (S, Hero.X_Px, Hero.Y_Px, Damage, Kind => 3);
               if Def.Kind = SoA.Spells.Spell_Party_Heal then
                  for I in 0 .. Max_Entities - 1 loop
                     if Slot_Is_Valid (U16 (I)) then
                        H := Slot_Handle (U16 (I)); Get_Entity (H, E, Ok);
                        if Ok and then E.Kind = Kind_Companion and then E.Hp > 0 then
                           Damage := I32'Min (Amount, I32'Max (0, E.Max_Hp - E.Hp));
                           E.Hp := E.Hp + Damage; Push_Fx (S, E.X_Px, E.Y_Px, Damage, Kind => 3);
                           Set_Entity (H, E, Ok);
                        end if;
                     end if;
                  end loop;
               end if;
            end;
            Aid := Sfx_Heal_Id;
         when SoA.Spells.Spell_Buff_Resist =>
            if Def.Buff_Slot <= 8 then S.Buff_Ticks (Natural (Def.Buff_Slot)) := Def.Duration_Ticks; end if;
            S.Hud_Dirty := S.Hud_Dirty + 1; Aid := Sfx_Heal_Id;
         when SoA.Spells.Spell_Buff_Stealth =>
            S.Shadow_Ticks := U16'Max (S.Shadow_Ticks, Def.Duration_Ticks); Aid := Sfx_Shadow_Id;
            S.Combat.Shadow_Active := True;
            S.Hud_Dirty := S.Hud_Dirty + 1;
         when SoA.Spells.Spell_Buff_Deflect =>
            S.Buff_Ticks (8) := Def.Duration_Ticks; S.Hud_Dirty := S.Hud_Dirty + 1; Aid := Sfx_Shadow_Id;
         when SoA.Spells.Spell_Summon =>
            declare
               Spawned_Count : Natural := 0;
               type Offset_Array is array (Positive range <>) of I32;
               DX : constant Offset_Array := (32, -32, 0, 0, 24, -24);
               DY : constant Offset_Array := (0, 0, 24, -24, 24, -24);
               Used : array (DX'Range) of Boolean := (others => False);
            begin
            for N in 1 .. (if Spell_Id = 28 then 3 else 1) loop
               for J in DX'Range loop
                  declare
                     X : constant I32 := Hero.X_Px + DX (J);
                     Y : constant I32 := Hero.Y_Px + DY (J);
                  begin
                  if not Used (J) and then X >= 0 and then Y >= 0
                    and then X < I32 (S.Cur_Map_W) * Tile_W and then Y < I32 (S.Cur_Map_H) * Tile_H
                    and then Is_Walkable_Px (Ctx, S, X, Y)
                  then
               for I in Summon_Ticks'Range loop
                  if Summon_Ticks (I) = 0 or else not Is_Valid ((Summon_Slots (I), Summon_Gens (I))) then
                     Alloc_Entity (Kind_Companion, H, Spawned);
                     if Spawned then
                        Spawned_Count := Spawned_Count + 1;
                        Get_Entity (H, E, Ok);
                        Used (J) := True;
                        E.X_Px := X; E.Y_Px := Y;
                        E.Target_X := E.X_Px; E.Target_Y := E.Y_Px;
                        E.Hp := I32'Max (1, Power + S.Combat.Mysticism * 3); E.Max_Hp := E.Hp;
                        E.Pox_Asset_Id :=
                          (if Spell_Id = 7 and then Summon_Rat_Id /= Invalid_Asset_Id then Summon_Rat_Id
                           elsif Spell_Id = 22 and then Summon_Great_Wolf_Id /= Invalid_Asset_Id then Summon_Great_Wolf_Id
                           elsif (Spell_Id = 8 or else Spell_Id = 22) and then Summon_Wolf_Id /= Invalid_Asset_Id then Summon_Wolf_Id
                           else S.Player_Pox_Id);
                        E.Tint_Rgb565 := 16#7EFF#;
                        Set_Entity (H, E, Ok); Push_Fx (S, E.X_Px, E.Y_Px, E.Hp, Kind => 3);
                        Summon_Slots (I) := H.Idx; Summon_Gens (I) := H.Gen;
                        Summon_Ticks (I) := (if Def.Duration_Ticks = 0 then 600 else Def.Duration_Ticks);
                     end if;
                     exit;
                  end if;
               end loop;
                     exit;
                  end if;
                  end;
               end loop;
            end loop;
            if Spawned_Count = 0 then return; end if;
            Aid := Sfx_Shadow_Id;
            end;
         when others =>
            Get_Map_Masks (Ctx, S, Col_Addr, Col_Bytes, Los_Addr, Los_Bytes, Is_Mask16);
            if Def.Kind = SoA.Spells.Spell_CC_Hold or else Def.Kind = SoA.Spells.Spell_Death then
               for I in 0 .. Max_Entities - 1 loop
                  if Slot_Is_Valid (U16 (I)) then
                     Get_Entity (Slot_Handle (U16 (I)), E, Ok);
                     if Ok and then E.Kind = Kind_Enemy and then E.Hp > 0
                       and then Near (TX, TY, E.X_Px, E.Y_Px, 280)
                       and then Near (Hero.X_Px, Hero.Y_Px, E.X_Px, E.Y_Px, 320)
                       and then Enemy_Target_Has_Los (S, Hero, E, Los_Addr, Los_Bytes, Is_Mask16)
                     then
                        declare
                           DX : constant Integer_64 := Integer_64 (E.X_Px) - Integer_64 (TX);
                           DY : constant Integer_64 := Integer_64 (E.Y_Px) - Integer_64 (TY);
                           D2 : constant Integer_64 := DX * DX + DY * DY;
                        begin
                           if D2 < Best_D2 then Best_D2 := D2; Best := U16 (I); end if;
                        end;
                     end if;
                  end if;
               end loop;
               if Best = Invalid_Idx_U16 then
                  Set_Status (S, "No valid target in range", "Kein Ziel in Reichweite");
                  Dirty := True;
                  return;
               end if;
            end if;
            for I in 0 .. Max_Entities - 1 loop
               if Slot_Is_Valid (U16 (I)) then
                  H := Slot_Handle (U16 (I)); Get_Entity (H, E, Ok);
                  if Ok and then E.Kind = Kind_Enemy and then E.Hp > 0
                    and then Near (Hero.X_Px, Hero.Y_Px, E.X_Px, E.Y_Px, 320)
                    and then Enemy_Target_Has_Los (S, Hero, E, Los_Addr, Los_Bytes, Is_Mask16)
                  then
                     if (Def.Kind = SoA.Spells.Spell_AoE and then Near (TX, TY, E.X_Px, E.Y_Px, 180))
                       or else (Def.Kind = SoA.Spells.Spell_Drain_Mana and then Near (TX, TY, E.X_Px, E.Y_Px, 240))
                       or else (Def.Kind = SoA.Spells.Spell_Knockback and then Near (Hero.X_Px, Hero.Y_Px, E.X_Px, E.Y_Px, 220))
                       or else ((Def.Kind = SoA.Spells.Spell_CC_Hold or else Def.Kind = SoA.Spells.Spell_Death) and then U16 (I) = Best)
                     then
                        if Def.Kind = SoA.Spells.Spell_Knockback then
                           declare
                              DX : constant I32 := E.X_Px - Hero.X_Px;
                              DY : constant I32 := E.Y_Px - Hero.Y_Px;
                              Len : constant I32 := I32'Max (1, Isqrt (Integer_64 (DX) * Integer_64 (DX) + Integer_64 (DY) * Integer_64 (DY)));
                              NX : constant I32 := E.X_Px + DX * 64 / Len;
                              NY : constant I32 := E.Y_Px + DY * 64 / Len;
                           begin
                              if Is_Walkable_Px (Ctx, S, NX, NY) then E.X_Px := NX; E.Y_Px := NY; end if;
                           end;
                        end if;
                        if Def.Kind = SoA.Spells.Spell_Drain_Mana then
                           declare
                              Stolen : constant I32 := I32'Min
                                (I32'Max (0, E.Mana), Power + S.Combat.Mysticism);
                           begin
                              if Stolen > 0 then
                                 E.Mana := E.Mana - Stolen;
                                 Hero.Mana := I32 (Long_Long_Integer'Min (Long_Long_Integer (Hero.Max_Mana), Long_Long_Integer (Hero.Mana) + Long_Long_Integer (Stolen)));
                                 Push_Fx (S, E.X_Px, E.Y_Px, Stolen, Kind => 0);
                                 Set_Entity (H, E, Ok);
                              end if;
                           end;
                        else
                           Spell_Hit (Ctx, S, Hero, E, Def.Dmg_Ch,
                             (if Def.Kind = SoA.Spells.Spell_Death and then not E.Is_Unique_Boss then I32'Max (E.Hp, 10_000)
                              else Power + (if Def.Kind = SoA.Spells.Spell_AoE then S.Combat.Mysticism * 2
                               elsif Def.Kind = SoA.Spells.Spell_Death then S.Combat.Mysticism * 4 else 0)),
                             (if Def.Kind = SoA.Spells.Spell_CC_Hold then I32 (Def.Duration_Ticks)
                               elsif Def.Kind = SoA.Spells.Spell_Knockback then Power else 0), Damage, CC);
                           Push_Fx (S, E.X_Px, E.Y_Px, Damage, Kind => (if CC /= 0 then 1 else 0));
                           Set_Entity (H, E, Ok);
                        end if;
                     elsif Def.Kind = SoA.Spells.Spell_CC_Forget and then Near (TX, TY, E.X_Px, E.Y_Px, 260) then
                        Forget_Ticks (I) := Def.Duration_Ticks;
                        E.Alert_Cone_Ticks := 0; E.Target_X := E.X_Px; E.Target_Y := E.Y_Px; Set_Entity (H, E, Ok);
                     end if;
                  end if;
               end if;
            end loop;
            if Def.Kind = SoA.Spells.Spell_CC_Hold then Aid := Sfx_Freeze_Id;
            elsif Def.Kind = SoA.Spells.Spell_CC_Forget or else Def.Kind = SoA.Spells.Spell_Death then Aid := Sfx_Shadow_Id; end if;
      end case;
      if Spell_Id in 2 | 26 then Aid := Sfx_Freeze_Id;
      elsif Spell_Id in 3 | 6 then Aid := Fallback_Sfx (Sfx_Charge_Id, Sfx_Fire_Id);
      elsif Spell_Id = 18 then Aid := Fallback_Sfx (Sfx_Shrapnel_Id, Sfx_Arrow_Id);
      elsif Def.Kind = SoA.Spells.Spell_Knockback then Aid := Fallback_Sfx (Sfx_Push_Id, Sfx_Fire_Id);
      elsif Def.Kind = SoA.Spells.Spell_Buff_Resist then Aid := Fallback_Sfx (Sfx_Aura_Id, Sfx_Heal_Id);
      elsif Def.Kind = SoA.Spells.Spell_Death then Aid := Fallback_Sfx (Sfx_Death_Id, Sfx_Shadow_Id);
      end if;
      Hero.Mana := I32'Max (0, Hero.Mana - I32 (Def.Mana_Cost));
      S.Spell_Cd_30 (Natural (Spell_Id)) := Def.Cooldown_Ticks;
      Hero.Cast_Cooldown_Ticks := I32'Max (4, S.Combat.Cast_Recovery);
      if Slot in 1 .. 4 then S.Spell_Cd (Slot) := Def.Cooldown_Ticks; end if;
      Enqueue_Audio (Ctx, Aid, 200, 0, 0); Dirty := True;
   end;
end Cast_Action;

   function Hero_Uses_Bow (Ctx : SoA_Shared_Context; S : Save_World_Record) return Boolean is
      IR : Item_Record;
      Ok : Boolean;
   begin
      if S.Gear.Using_Alt_Set then return True; end if;
      if not S.Gear.Equip_Present (Slot_Weapon) then return False; end if;
      Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
        U32 (S.Gear.Equip (Slot_Weapon).Base_Id), IR, Ok);
      return Ok and then IR.Item_Type = 4;
   end Hero_Uses_Bow;

   function Hero_Melee_Range (Ctx : SoA_Shared_Context; S : Save_World_Record) return I32 is
      IR : Item_Record;
      Ok : Boolean;
   begin
      if S.Gear.Equip_Present (Slot_Weapon) then
         Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
           U32 (S.Gear.Equip (Slot_Weapon).Base_Id), IR, Ok);
         if Ok and then IR.Item_Type = 1 and then IR.Range_Px > 0 then
            return I32'Max (68, I32'Min (104, I32 (IR.Range_Px) + 32));
         end if;
      end if;
      return 68;
   end Hero_Melee_Range;

   function Hero_Move_Speed (C : Combat_State) return I32 is
   begin
      return (if C.Restriction >= 60 then 3
              elsif C.Coordination >= 24 and then C.Restriction < 20 then 5
              else 4);
   end Hero_Move_Speed;

   procedure Live_Tick
     (Ctx : in out SoA_Shared_Context; S : in out Save_World_Record;
      Hero : in out Entity_Record; Dirty : in out Boolean)
   is
      E, P, Comp : Entity_Record;
      H : Entity_Handle;
      Ok, Spawned : Boolean;
      FDmg, TCC : I32;
      Old_X : constant I32 := Hero.X_Px;
      Old_Y : constant I32 := Hero.Y_Px;
      Old_Action : constant U8 := Hero.Action;
      X, Y, Radius : I32;
      Trig : Lvl_Trigger;
      Attacked : Boolean := False;
      Stop : Boolean := False;
      Direct_Move_Creep : Boolean := False;
      Wall_Hit : Boolean;
      Door_Opened : Boolean := False;
      Enemy_Stats : constant Combat_State := (others => <>);
      Item : Item_Instance;
      Best_Slot : U16 := Invalid_Idx_U16;
      Best_Dist : Integer_64 := Integer_64'Last;
      D : Integer_64;
      Old_Comp_Action : U8;
      Col_Addr, Los_Addr : System.Address;
      Col_Bytes, Los_Bytes : U64;
      Is_Mask16 : Boolean;

      procedure Advance_Entity_Anim
        (Ent : in out Entity_Record; Previous_Action : U8)
      is
         Trigger_Hit, Finished : Boolean;
      begin
         if Ent.Action /= Previous_Action then
            Ent.Anim_Tick := 0;
            Ent.Frame_Idx := (if Ent.Action = 0 then Idle_Frame_For (Ctx, Ent.Pox_Asset_Id, Ent.Facing) else U16'Last);
            Dirty := True;
         end if;
         if Ent.Action /= 0 and then Ent.Pox_Asset_Id /= Invalid_Asset_Id
           and then Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address
         then
            SoA.Animation.Advance_Anim
              (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
               Ent.Pox_Asset_Id, U32 (Ent.Action), U32 (Ent.Facing),
               Ent.Anim_Tick, Ent.Frame_Idx, Trigger_Hit, Finished);
            Dirty := True;
         end if;
      end Advance_Entity_Anim;

      procedure Try_Auto_Open_Door (Dir_X, Dir_Y : Integer_64; Opened : out Boolean) is
         Door_Bit : U64;
         DCX, DCY : I32;
      begin
         Opened := False;
         for I in Door_Auto_Cd'Range loop
            exit when not Read_Trigger (Ctx, S, U16 (I), Trig);
            Door_Bit := Shift_Left (U64'(1), I);
            if Trig.Kind = 2 and then (S.Door_Open_Mask and Door_Bit) = 0
              and then Door_Auto_Cd (I) = 0
            then
               Door_Center_Px (Trig, DCX, DCY);
               if Near (Hero.X_Px, Hero.Y_Px, DCX, DCY, 56)
                 and then (Integer_64 (DCX) - Integer_64 (Hero.X_Px)) * Dir_X
                   + (Integer_64 (DCY) - Integer_64 (Hero.Y_Px)) * Dir_Y > 0
               then
                  if Trig.Req_Title_Id /= 0 and then not Has_Title_Bit (S, U32 (Trig.Req_Title_Id)) then
                     Door_Auto_Cd (I) := 50;
                     Set_Status (S, "Locked: missing required title", "Verschlossen: benötigter Titel fehlt");
                  else
                     if Trig.Set_Title_Id /= 0 then Grant_Title_Bit (S, U32 (Trig.Set_Title_Id)); end if;
                     S.Door_Open_Mask := S.Door_Open_Mask or Door_Bit;
                     Blockers_Dirty := True;
                     Door_Auto_Cd (I) := 25;
                     Rebuild_Blockers (Ctx, S);
                     Set_Entity (Player_Ent, Hero, Ok);
                     Refresh_Fog (Ctx, S);
                     Enqueue_Audio (Ctx, Sfx_Door_Id, 200, Stereo_Pan (Hero.X_Px, DCX), 0);
                     Set_Status (S, "Door opened", "Tür geöffnet");
                     Opened := True;
                  end if;
                  Dirty := True;
                  exit;
               end if;
            end if;
         end loop;
      end Try_Auto_Open_Door;
   begin
      if S.Screen_Mode /= 2 or else Hero.Hp <= 0 then return; end if;
      Get_Map_Masks (Ctx, S, Col_Addr, Col_Bytes, Los_Addr, Los_Bytes, Is_Mask16);
      if S.Shadow_Ticks > 0 then S.Shadow_Ticks := S.Shadow_Ticks - 1; Dirty := True; end if;
      if S.Proj_Cd > 0 then S.Proj_Cd := S.Proj_Cd - 1; Dirty := True; end if;
      for I in S.Spell_Cd'Range loop
         if S.Spell_Cd (I) > 0 then S.Spell_Cd (I) := S.Spell_Cd (I) - 1; Dirty := True; end if;
      end loop;
      for I in Door_Auto_Cd'Range loop
         if Door_Auto_Cd (I) > 0 then Door_Auto_Cd (I) := Door_Auto_Cd (I) - 1; end if;
      end loop;

      declare
         Rest_Multiplier : constant Integer_64 :=
           (if not S.Combat_On and then Hero.Action = 0 then 2 else 1);
      begin
         if Hero.Hp < Hero.Max_Hp then
            Hp_Regen_Acc := I32 (Integer_64'Min (Integer_64 (I32'Last),
              Integer_64 (Hp_Regen_Acc) + Integer_64 (I32'Max (1, S.Combat.Healing_Rate)) * Rest_Multiplier));
            if Hp_Regen_Acc >= 250 then
               Hp_Regen_Acc := Hp_Regen_Acc - 250;
               Hero.Hp := I32'Min (Hero.Max_Hp, Hero.Hp + 1);
               Dirty := True;
            end if;
         else
            Hp_Regen_Acc := 0;
         end if;
         if Hero.Mana < Hero.Max_Mana then
            Mana_Regen_Acc := I32 (Integer_64'Min (Integer_64 (I32'Last),
              Integer_64 (Mana_Regen_Acc) + Integer_64 (I32'Max (1, S.Combat.Recharge_Rate)) * Rest_Multiplier));
            if Mana_Regen_Acc >= 200 then
               Mana_Regen_Acc := Mana_Regen_Acc - 200;
               Hero.Mana := I32'Min (Hero.Max_Mana, Hero.Mana + 1);
               Dirty := True;
            end if;
         else
            Mana_Regen_Acc := 0;
         end if;
      end;

      if not S.Hero_Frozen and then (S.Direct_Move_X /= 0 or else S.Direct_Move_Y /= 0)
        and then Hero.Recovery_Ticks = 0 and then Hero.CC_Ticks = 0
      then
         S.Path_Len := 0; S.Path_Idx := 0;
         S.Target_Enemy_Slot := Invalid_Idx_U16;
         S.Target_Door_Idx := Invalid_Idx_U16;
         S.Target_Npc_Slot := Invalid_Idx_U16;
         S.Target_Chest_Slot := Invalid_Idx_U16;
         declare
            DX_64  : constant Integer_64 := Integer_64 (S.Direct_Move_X);
            DY_64  : constant Integer_64 := Integer_64 (S.Direct_Move_Y);
            Mag    : constant I32 := Isqrt (DX_64 * DX_64 + DY_64 * DY_64);
            --  Carry the fractional speed in units of 1/127 pixel.
            Budget : constant I32 := Direct_Move_Accum + I32'Min (Mag, 127) * Hero_Move_Speed (S.Combat);
            Spd    : constant I32 := Budget / 127;
         begin
            Direct_Move_Accum := Budget mod 127;
            X := Hero.X_Px + I32 (DX_64) * 2;
            Y := Hero.Y_Px + I32 (DY_64) * 2;
            Hero.Target_X := X; Hero.Target_Y := Y;
            Step_Toward (Ctx, S, Hero, X, Y, Spd, Allow_Nudge => True, Sticky_Facing => True);
            if Spd > 0 then
               Try_Auto_Open_Door (DX_64, DY_64, Door_Opened);
               if Door_Opened and then Hero.X_Px = Old_X and then Hero.Y_Px = Old_Y
                 and then Hero.Sub_X = 0 and then Hero.Sub_Y = 0
               then
                  Step_Toward (Ctx, S, Hero, X, Y, Spd, Allow_Nudge => True, Sticky_Facing => True);
               end if;
            end if;
            Direct_Move_Creep := Spd = 0 or else Hero.Sub_X /= 0 or else Hero.Sub_Y /= 0;
         end;
         Stop := True;
         Dirty := True;
      elsif not S.Hero_Frozen and then Hero.Recovery_Ticks = 0 and then Hero.CC_Ticks = 0 then
         if S.Target_Enemy_Slot < Max_Entities and then Slot_Is_Valid (S.Target_Enemy_Slot) then
            H := Slot_Handle (S.Target_Enemy_Slot);
            Get_Entity (H, E, Ok);
            if Ok and then E.Kind = Kind_Enemy and then E.Hp > 0 then
               Radius := (if Hero_Uses_Bow (Ctx, S) then 280 else Hero_Melee_Range (Ctx, S));
               if Near (Hero.X_Px, Hero.Y_Px, E.X_Px, E.Y_Px, Radius)
                 and then (Los_Addr = Null_Address or else Los_Bytes = 0
                   or else SoA.Pathfinding.Has_Line_Of_Sight
                     (Hero.X_Px, Hero.Y_Px, E.X_Px, E.Y_Px, S.Cur_Map_W, S.Cur_Map_H,
                      Los_Addr, Los_Bytes, Is_Mask16, Live_Blockers))
               then
                  Stop := True;
                  Hero.Target_X := Hero.X_Px; Hero.Target_Y := Hero.Y_Px;
                  Hero.Sub_X := 0; Hero.Sub_Y := 0;
                  S.Path_Len := 0; S.Path_Idx := 0;
                  --  Face the target without taking a movement step.
                  Step_Toward (Ctx, S, Hero, E.X_Px, E.Y_Px, 0);
                  if Hero_Uses_Bow (Ctx, S) then
                     Spawn_Projectile (Hero, E.X_Px, E.Y_Px, 1, Spawned);
                     Enqueue_Audio (Ctx, Fallback_Sfx (Sfx_Bow_Id, Sfx_Arrow_Id), 190, Stereo_Pan (Hero.X_Px, E.X_Px), 0);
                  else
                     Melee_Hit (Ctx, S, Hero, E, FDmg, TCC);
                     Push_Fx (S, E.X_Px, E.Y_Px, FDmg,
                       Kind => (if TCC /= 0 or else FDmg >= 18 then 1 else 0));
                     Set_Entity (H, E, Ok);
                     Enqueue_Audio (Ctx, Sfx_Sword_Id, 200, 0, 0);
                  end if;
                  Hero.Recovery_Ticks := I32'Max (2, S.Combat.Attack_Recovery);
                  Hero.Action := 1;
                  Attacked := True; Dirty := True;
               elsif Hero.Target_X /= E.X_Px or else Hero.Target_Y /= E.Y_Px then
                  Plan_Path (Ctx, S, Hero, E.X_Px, E.Y_Px);
               end if;
            else S.Target_Enemy_Slot := Invalid_Idx_U16;
            end if;
         else S.Target_Enemy_Slot := Invalid_Idx_U16;
         end if;
      end if;

      if not S.Hero_Frozen and then not Stop and then Hero.Recovery_Ticks = 0 and then Hero.CC_Ticks = 0 then
         declare
            Budget : I32 := Hero_Move_Speed (S.Combat);
            Seg_X, Seg_Y, Moved : I32;
         begin
            for Seg in 1 .. 2 loop
               exit when Budget <= 0;
               while S.Path_Idx < S.Path_Len
                 and then Hero.X_Px = S.Path_X (Natural (S.Path_Idx))
                 and then Hero.Y_Px = S.Path_Y (Natural (S.Path_Idx))
               loop
                  S.Path_Idx := S.Path_Idx + 1;
               end loop;
               X := Hero.Target_X; Y := Hero.Target_Y;
               if S.Path_Idx < S.Path_Len then
                  X := S.Path_X (Natural (S.Path_Idx)); Y := S.Path_Y (Natural (S.Path_Idx));
               end if;
               exit when Hero.X_Px = X and then Hero.Y_Px = Y;
               Seg_X := Hero.X_Px; Seg_Y := Hero.Y_Px;
               Step_Toward (Ctx, S, Hero, X, Y, Budget);
               if Hero.X_Px = Seg_X and then Hero.Y_Px = Seg_Y and then Hero.Sub_X = 0 and then Hero.Sub_Y = 0 and then not Direct_Move_Creep then
                  S.Path_Len := 0; S.Path_Idx := 0;
                  Hero.Target_X := Hero.X_Px; Hero.Target_Y := Hero.Y_Px;
                  Dirty := True;
                  exit;
               end if;
               Dirty := True;
               Moved := Isqrt ((Integer_64 (Hero.X_Px) - Integer_64 (Seg_X)) ** 2 +
                               (Integer_64 (Hero.Y_Px) - Integer_64 (Seg_Y)) ** 2);
               if S.Path_Idx < S.Path_Len and then Hero.X_Px = X and then Hero.Y_Px = Y then
                  S.Path_Idx := S.Path_Idx + 1;
                  exit when S.Path_Idx >= S.Path_Len;
                  Budget := Budget - I32'Max (1, Moved);
               else
                  exit;
               end if;
            end loop;
         end;
      end if;
      if Hero.X_Px /= Old_X or else Hero.Y_Px /= Old_Y then
         Hero.Action := 6;
         Hero_Stop_Grace := 2;
         for I in 0 .. 65534 loop
            exit when not Read_Map_Trigger (Ctx, S, U16 (I), Trig);
            if Trig.Kind = 1 and then Hero.X_Px / Tile_W >= I32 (Trig.Tile_X0)
              and then Hero.X_Px / Tile_W <= I32 (Trig.Tile_X1)
              and then Hero.Y_Px / Tile_H >= I32 (Trig.Tile_Y0)
              and then Hero.Y_Px / Tile_H <= I32 (Trig.Tile_Y1)
            then
               if Trig.Req_Title_Id /= 0 and then not Has_Title_Bit (S, U32 (Trig.Req_Title_Id)) then
                  Hero.X_Px := Old_X; Hero.Y_Px := Old_Y;
                  Hero.Target_X := Old_X; Hero.Target_Y := Old_Y;
                  Hero.Sub_X := 0; Hero.Sub_Y := 0;
                  Hero.Action := 0;
                  S.Path_Len := 0; S.Path_Idx := 0; S.Target_Door_Idx := Invalid_Idx_U16;
                  Set_Status (S, "Locked: missing required title", "Verschlossen: benötigter Titel fehlt");
                  Dirty := True;
                  exit;
               end if;
               declare
                  Map_Idx : constant U32 := Map_Index_For_Id (Ctx, U32 (Trig.Target_Map_Id));
               begin
                  if Map_Idx = Invalid_Asset_Id then
                     Hero.X_Px := Old_X; Hero.Y_Px := Old_Y;
                     Hero.Target_X := Old_X; Hero.Target_Y := Old_Y;
                     Hero.Sub_X := 0; Hero.Sub_Y := 0;
                     Set_Status (S, "Portal destination not found", "Portalziel nicht gefunden");
                     Dirty := True;
                     exit;
                  end if;
                  if Trig.Set_Title_Id /= 0 then Grant_Title_Bit (S, U32 (Trig.Set_Title_Id)); end if;
                  Hero_Stop_Grace := 0;
                  Load_Map_Internal
                    (Ctx, S, Map_Idx,
                     Dest_X => I32 (Trig.Dest_Tile_X) * Tile_W + Tile_W / 2,
                     Dest_Y => I32 (Trig.Dest_Tile_Y) * Tile_H + Tile_H / 2,
                     Has_Dest => Trig.Dest_Tile_X /= 0 or else Trig.Dest_Tile_Y /= 0);
                  Get_Entity (Player_Ent, Hero, Ok);
               end;
               Dirty := True;
               return;
            elsif Trig.Kind = 1 then
               declare
                  PCX : constant I32 := ((I32 (Trig.Tile_X0) + I32 (Trig.Tile_X1)) * Tile_W) / 2 + Tile_W / 2;
                  PCY : constant I32 := ((I32 (Trig.Tile_Y0) + I32 (Trig.Tile_Y1)) * Tile_H) / 2 + Tile_H / 2;
               begin
                  if Near (Hero.X_Px, Hero.Y_Px, PCX, PCY, 256) then
                     declare
                        Map_Idx : constant U32 := Map_Index_For_Id (Ctx, U32 (Trig.Target_Map_Id));
                        Prefetch_Cluster : Pak_Map_Cluster;
                        Pref_Ok : Boolean;
                     begin
                        if Map_Idx /= Invalid_Asset_Id then
                           Read_Map_Cluster (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Map_Idx, Prefetch_Cluster, Pref_Ok);
                           if Pref_Ok then Ctx.Prefetch_Map_Asset_Id := Prefetch_Cluster.Asset_Id; end if;
                        end if;
                     end;
                  end if;
               end;
            end if;
         end loop;
         Set_Entity (Player_Ent, Hero, Ok);
         Refresh_Fog (Ctx, S);
      elsif Direct_Move_Creep then
         Hero.Action := 6;
      elsif not Attacked and then Hero.Recovery_Ticks = 0 then
         if Old_Action = 6 and then Hero_Stop_Grace > 0 then
            Hero_Stop_Grace := Hero_Stop_Grace - 1;
            Hero.Action := 6;
            Dirty := True;
         else
            Hero.Action := 0;
            Hero_Stop_Grace := 0;
         end if;
      end if;
      if Attacked then Hero_Stop_Grace := 0; end if;
      if Hero.Action /= Old_Action then
         if Hero.Action = 0 then
            Hero.Anim_Tick := 0;
            Hero.Frame_Idx := Idle_Frame_For (Ctx, Hero.Pox_Asset_Id, Hero.Facing);
         end if;
         Dirty := True;
      end if;

      if Hero.Recovery_Ticks = 0 and then Hero.CC_Ticks = 0
        and then S.Target_Door_Idx < 64 and then Read_Trigger (Ctx, S, S.Target_Door_Idx, Trig)
        and then Trig.Kind = 2
      then
         declare
            DCX, DCY : I32;
            Door_Idx : constant Natural := Natural (S.Target_Door_Idx);
            Door_Bit : constant U64 := Shift_Left (U64'(1), Door_Idx);
         begin
            Door_Center_Px (Trig, DCX, DCY);
            if Near (Hero.X_Px, Hero.Y_Px, DCX, DCY, 72) then
               if Trig.Req_Title_Id /= 0 and then not Has_Title_Bit (S, U32 (Trig.Req_Title_Id)) then
                  Set_Status (S, "Locked: missing required title", "Verschlossen: benötigter Titel fehlt");
               elsif (S.Door_Open_Mask and Door_Bit) /= 0
                 and then Near (Hero.X_Px, Hero.Y_Px, DCX, DCY, I32'Max (16, I32 (Trig.Script_Count)) + 10)
                 and then (Integer_64 (Hero.X_Px) - Integer_64 (DCX)) ** 2
                   + (2 * (Integer_64 (Hero.Y_Px) - Integer_64 (DCY))) ** 2
                   < Integer_64 (I32'Max (16, I32 (Trig.Script_Count)) + 10) ** 2
               then
                  Set_Status (S, "Step out of the doorway first", "Bitte zuerst aus dem Türrahmen treten");
               else
                  if Trig.Set_Title_Id /= 0 then Grant_Title_Bit (S, U32 (Trig.Set_Title_Id)); end if;
                  S.Door_Open_Mask := S.Door_Open_Mask xor Door_Bit;
                  Blockers_Dirty := True;
                  if (S.Door_Open_Mask and Door_Bit) = 0 then Door_Auto_Cd (Door_Idx) := 50; end if;
                  Set_Entity (Player_Ent, Hero, Ok);
                  Refresh_Fog (Ctx, S);
                  Enqueue_Audio (Ctx, Sfx_Door_Id, 200, Stereo_Pan (Hero.X_Px, DCX), 0);
                  Set_Status (S, "Door toggled", "Tür umgeschaltet");
               end if;
               S.Target_Door_Idx := Invalid_Idx_U16;
               Hero.Target_X := Hero.X_Px; Hero.Target_Y := Hero.Y_Px; S.Path_Len := 0; S.Path_Idx := 0;
               Dirty := True;
            end if;
         end;
      end if;
      if Hero.Recovery_Ticks = 0 and then Hero.CC_Ticks = 0
        and then S.Target_Chest_Slot < Max_Entities and then Slot_Is_Valid (S.Target_Chest_Slot)
      then
         H := Slot_Handle (S.Target_Chest_Slot); Get_Entity (H, E, Ok);
         if Ok and then ((E.Kind = Kind_Item and then Near (Hero.X_Px, Hero.Y_Px, E.X_Px, E.Y_Px, 56))
           or else (E.Kind = Kind_Chest and then Near (Hero.X_Px, Hero.Y_Px, E.X_Px, E.Y_Px, 72)))
         then
            if E.Kind = Kind_Item then
               Collect_Loot (S, H, E, Ok);
            else
               declare
                  Found : Boolean := False;
               begin
                  for CI in Containers'Range loop
                     if Containers (CI).Used and then Containers (CI).Ent_Slot = S.Target_Chest_Slot then
                        S.Active_Container := U8 (CI); Containers (CI).Opened := True; E.Frame_Idx := Containers (CI).Open_Frame;
                        Set_Entity (H, E, Ok);
                        Enqueue_Audio (Ctx, Fallback_Sfx (Sfx_Chest_Id, Sfx_Door_Id), 160, Stereo_Pan (Hero.X_Px, E.X_Px), 0);
                        Set_Status (S, "Container opened", "Behälter geöffnet");
                        Found := True; exit;
                     end if;
                  end loop;
                  if not Found then Collect_Loot (S, H, E, Ok); end if;
               end;
            end if;
            S.Target_Chest_Slot := Invalid_Idx_U16;
            Hero.Target_X := Hero.X_Px; Hero.Target_Y := Hero.Y_Px; S.Path_Len := 0; S.Path_Idx := 0;
            Dirty := True;
         end if;
      end if;
      if Hero.Recovery_Ticks = 0 and then Hero.CC_Ticks = 0
        and then S.Target_Npc_Slot < Max_Entities and then Slot_Is_Valid (S.Target_Npc_Slot)
      then
         Get_Entity (Slot_Handle (S.Target_Npc_Slot), E, Ok);
         if Ok and then E.Kind = Kind_Npc and then Near (Hero.X_Px, Hero.Y_Px, E.X_Px, E.Y_Px, 84) then
            Active_Cnv_Npc_Slot := S.Target_Npc_Slot;
            Cnv_Speaker_Name_Id := E.Name_Str_Id;
            Hero.Target_X := Hero.X_Px; Hero.Target_Y := Hero.Y_Px; S.Path_Len := 0; S.Path_Idx := 0;
            S.Target_Npc_Slot := Invalid_Idx_U16;
            Set_Entity (Player_Ent, Hero, Ok);
            if E.Cnv_Id /= Invalid_Idx_U16 then
               Open_Conversation_By_Id_With_Titles
                 (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (E.Cnv_Id), Cnv_State,
                  S.Campaign.Chapter_Id, 0, S.Title_Bits, Ok,
                  Conditions => Build_Cnv_Conditions (S));
            else
               Open_Conversation_With_Titles
                 (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, "corvus1.cnv", Cnv_State,
                  S.Campaign.Chapter_Id, 0, S.Title_Bits, Ok,
                  Conditions => Build_Cnv_Conditions (S));
            end if;
            Apply_Cnv_Effects (Ctx, S);
            Get_Entity (Player_Ent, Hero, Ok);
            Dirty := True;
         end if;
      end if;

      --  Projectiles use fixed entity slots and a bounded lifetime.
      for Slot in 0 .. Max_Entities - 1 loop
         if Slot_Is_Valid (U16 (Slot)) then
            H := Slot_Handle (U16 (Slot)); Get_Entity (H, P, Ok);
            if Ok and then P.Kind = Kind_Projectile then
               Dirty := True; Attacked := True;
               declare
                  Prev_PX : constant I32 := P.X_Px;
                  Prev_PY : constant I32 := P.Y_Px;
                  End_X, End_Y : I32;
               begin
                  Step_Toward (Ctx, S, P, P.Target_X, P.Target_Y, 16, False);
                  End_X := P.X_Px; End_Y := P.Y_Px;
                  P.Frame_Idx := (P.Frame_Idx + 1) mod 8;
                  P.Base_Stats (1) := P.Base_Stats (1) + 1;
                  Spawned := False; Wall_Hit := False;
                  for Step in 1 .. 16 loop
                     P.X_Px := Prev_PX + (End_X - Prev_PX) * I32 (Step) / 16;
                     P.Y_Px := Prev_PY + (End_Y - Prev_PY) * I32 (Step) / 16;
                     Wall_Hit := (if Los_Addr /= Null_Address and then Los_Bytes > 0
                       then not SoA.Pathfinding.Can_Stand_At
                         (P.X_Px, P.Y_Px, 2, S.Cur_Map_W, S.Cur_Map_H,
                          Los_Addr, Los_Bytes, Is_Mask16, Live_Blockers)
                       else not Is_Walkable_Px (Ctx, S, P.X_Px, P.Y_Px));
                     exit when Wall_Hit;
if P.Base_Stats (0) = 99 and then Hero.Hp > 0
  and then Near (P.X_Px, P.Y_Px, Hero.X_Px, Hero.Y_Px, 28)
then
   if S.Buff_Ticks (8) > 0 then
      Push_Fx (S, Hero.X_Px, Hero.Y_Px, 0, Kind => 3);
   else
      declare
         Det : Combat_Details_Record;
         Min_Dmg, Max_Dmg : Dmg_I32_Array_11 := (others => 0);
      begin
         Min_Dmg (7) := 3; Max_Dmg (7) := 7;
         Recalculate_Combat_Details (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
           Hero, S.Gear, S.Combat_On, S.Buff_Ticks, S.Combat, Det);
         Apply_Typed_Hit (S.Campaign.Ruleset, Enemy_Stats, S.Rng_Seed, P, Hero,
           Min_Dmg, Max_Dmg, Det.Res_Inv, Det.Res_Pct,
           S.Combat.Threshold_Of_Pain, 6, True, FDmg, TCC);
      end;
      Push_Fx (S, Hero.X_Px, Hero.Y_Px, FDmg, Kind => 2);
   end if;
   Spawned := True;
   exit;
end if;
for ES in 0 .. Max_Entities - 1 loop
                        if Slot_Is_Valid (U16 (ES)) then
                           Get_Entity (Slot_Handle (U16 (ES)), E, Ok);
                           if Ok and then P.Base_Stats (0) /= 99 and then E.Kind = Kind_Enemy and then E.Hp > 0
                             and then Near (P.X_Px, P.Y_Px, E.X_Px, E.Y_Px, 28)
                             and then (Los_Addr = Null_Address or else Los_Bytes = 0
                               or else SoA.Pathfinding.Has_Line_Of_Sight
                                 (P.X_Px, P.Y_Px, E.X_Px, E.Y_Px, S.Cur_Map_W, S.Cur_Map_H,
                                  Los_Addr, Los_Bytes, Is_Mask16, Live_Blockers))
                           then
                              if P.Base_Stats (0) in 11 .. 40 then
                                 declare
                                    Def : constant SoA.Spells.Spell_Def := SoA.Spells.Get_Spell (U8 (P.Base_Stats (0) - 10));
                                    Rank_Bonus : constant I32 :=
                                      (if S.Campaign.Ruleset = ARPG_D2 then I32'Max (0, S.Combat.Spell_Ranks) * 3 else 0);
                                 begin
                                    Spell_Hit (Ctx, S, Hero, E, Def.Dmg_Ch,
                                      I32 (Def.Base_Power) + S.Combat.Mysticism + Rank_Bonus,
                                      (if Def.Id = 2 then 15 else 0), FDmg, TCC,
                                      Def.Sec_Dmg_Ch, I32 (Def.Base_Power));
                                 end;
                              elsif P.Base_Stats (0) = 1 then
                                 declare
                                    Det : Combat_Details_Record;
                                    Res_Inv, Res_Pct : Res_I32_Array_10;
                                    Bonus : constant I32 := I32'Max (0, S.Combat.Bow_Bonus);
                                 begin
                                    Recalculate_Combat_Details (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
                                      Hero, S.Gear, S.Combat_On, S.Buff_Ticks, S.Combat, Det);
                                    if Det.Dmg_Min = Dmg_I32_Array_11'(others => 0)
                                      and then Det.Dmg_Max = Dmg_I32_Array_11'(others => 0)
                                    then Det.Dmg_Min (0) := 4; Det.Dmg_Max (0) := 8; end if;
                                    Det.Dmg_Min (0) := I32 (Long_Long_Integer'Min
                                      (Long_Long_Integer (I32'Last), Long_Long_Integer (Det.Dmg_Min (0)) + Long_Long_Integer (Bonus)));
                                    Det.Dmg_Max (0) := I32 (Long_Long_Integer'Min
                                      (Long_Long_Integer (I32'Last), Long_Long_Integer (Det.Dmg_Max (0)) + Long_Long_Integer (Bonus)));
                                    Get_Enemy_Defense (Ctx, E, Res_Inv, Res_Pct);
                                    Apply_Typed_Hit (S.Campaign.Ruleset, S.Combat, S.Rng_Seed, Hero, E,
                                      Det.Dmg_Min, Det.Dmg_Max, Res_Inv, Res_Pct, 0, 0, False, FDmg, TCC);
                                 end;
                              else
                                 Apply_Hit (S.Campaign.Ruleset, S.Combat, S.Rng_Seed, Hero, E,
                                   (if P.Base_Stats (0) = 1 then 8 + S.Combat.Bow_Bonus else 12 + S.Combat.Mysticism),
                                   (if P.Base_Stats (0) = 2 then 15 else 0), False, FDmg, TCC);
                              end if;
                              Push_Fx (S, E.X_Px, E.Y_Px, FDmg,
                                Kind => (if TCC /= 0 or else FDmg >= 18 then 1 else 0));
                              if S.Campaign.Ruleset = ARPG_D2 then
                                 E.Alert_Cone_Ticks := 75;
                              end if;
                              Set_Entity (Slot_Handle (U16 (ES)), E, Ok);
                              Spawned := True;
                              Enqueue_Audio (Ctx,
                                (if P.Base_Stats (0) in 12 | 36 then Sfx_Freeze_Id
                                 elsif P.Base_Stats (0) in 11 .. 40 then Fallback_Sfx (Sfx_Fire_Hit_Id, Sfx_Fire_Id)
                                 else Sfx_Arrow_Id),
                                170, Stereo_Pan (Hero.X_Px, E.X_Px), 0);
                              exit;
                           end if;
                        end if;
                     end loop;
                     exit when Spawned;
                  end loop;
               end;
               if Wall_Hit or else Spawned or else Near (P.X_Px, P.Y_Px, P.Target_X, P.Target_Y, 16)
                 or else P.Base_Stats (1) > 30
               then Free_Entity (H);
               else Set_Entity (H, P, Ok);
               end if;
            end if;
         end if;
      end loop;

      S.Combat.Shadow_Active := S.Shadow_Ticks > 0 or else S.Combat.Grants_Shadow;
      Radius := (if S.Combat.Shadow_Active then 50
                 else I32'Max (50, 140 - I32'Max (0, S.Combat.Stealth)));
      for Slot in 0 .. Max_Entities - 1 loop
         if Slot_Is_Valid (U16 (Slot)) then
            H := Slot_Handle (U16 (Slot)); Get_Entity (H, E, Ok);
            if Ok and then E.Kind = Kind_Enemy and then E.Hp > 0 then
               declare
                  Old_EX : constant I32 := E.X_Px;
                  Old_EY : constant I32 := E.Y_Px;
                  Old_Alert : constant U16 := E.Alert_Cone_Ticks;
                  Old_Action : constant U8 := E.Action;
               begin
                  if E.Alert_Cone_Ticks > 0 then E.Alert_Cone_Ticks := E.Alert_Cone_Ticks - 1; Dirty := True; end if;
                  if E.Recovery_Ticks > 0 then E.Recovery_Ticks := E.Recovery_Ticks - 1; Dirty := True; end if;
                  if E.CC_Ticks > 0 then E.CC_Ticks := E.CC_Ticks - 1; Dirty := True; end if;
                  if E.CC_Ticks = 0 and then Forget_Ticks (Slot) = 0 and then Hero.Hp > 0
                    and then (Los_Addr = Null_Address or else SoA.Pathfinding.Has_Line_Of_Sight (E.X_Px, E.Y_Px, Hero.X_Px, Hero.Y_Px, S.Cur_Map_W, S.Cur_Map_H, Los_Addr, Los_Bytes, Is_Mask16, Live_Blockers))
                    and then (Near (E.X_Px, E.Y_Px, Hero.X_Px, Hero.Y_Px, Radius)
                      or else (E.Alert_Cone_Ticks > 0 and then Near (E.X_Px, E.Y_Px, Hero.X_Px, Hero.Y_Px, 280))
                      or else (E.Is_Champion and then E.Champ_Trait = Champ_Sniper
                        and then Near (E.X_Px, E.Y_Px, Hero.X_Px, Hero.Y_Px, 220)))
                  then
                     E.Alert_Cone_Ticks := 75;
                     E.Target_X := Hero.X_Px; E.Target_Y := Hero.Y_Px;
                     if Near (E.X_Px, E.Y_Px, Hero.X_Px, Hero.Y_Px, 56) then
                        E.Action := (if E.Recovery_Ticks > 0 and then Old_Action = 1 then 1 else 0);
                        if E.Recovery_Ticks = 0 then
declare
   Det : Combat_Details_Record;
   Min_Dmg : Dmg_I32_Array_11 := (others => 0);
   Max_Dmg : Dmg_I32_Array_11 := (others => 0);
begin
   declare
      Scale : constant I32 := (case S.Campaign.Difficulty is
        when Siege => 100, when Blood_Siege => 150, when Doom_Of_Avalon => 220);
      Bonus : constant I32 := 100 + (if E.Is_Champion then 50 else 0)
        + (if E.Is_Unique_Boss then 100 else 0);
   begin
      Min_Dmg (1) := I32'Max (2, 2 * Scale * Bonus / 10_000);
      Max_Dmg (1) := I32'Max (2, 5 * Scale * Bonus / 10_000);
   end;
   Recalculate_Combat_Details (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
     Hero, S.Gear, S.Combat_On, S.Buff_Ticks, S.Combat, Det);
   Apply_Typed_Hit (S.Campaign.Ruleset, Enemy_Stats, S.Rng_Seed, E, Hero,
     Min_Dmg, Max_Dmg, Det.Res_Inv, Det.Res_Pct,
     S.Combat.Threshold_Of_Pain, 6, True, FDmg, TCC);
end;
                           Push_Fx (S, Hero.X_Px, Hero.Y_Px, FDmg, Kind => 2);
                           if FDmg > 0 then
                              if S.Combat.Grants_Flame_Thorns and then E.Hp > 0 then
                                 declare
                                    Thorns : constant I32 := I32'Max (4, 6 + S.Combat.Spell_Ranks * 2);
                                 begin
                                    E.Hp := I32'Max (0, E.Hp - Thorns);
                                    Push_Fx (S, E.X_Px, E.Y_Px, Thorns, Kind => 1);
                                 end;
                              end if;
                              if E.Is_Champion and then E.Champ_Trait = Champ_Mana_Burn and then Hero.Mana > 0 then
                                 Hero.Mana := Hero.Mana - I32'Min (Hero.Mana, I32'Max (2, FDmg));
                              end if;
                           end if;
                           Hero.Recovery_Ticks := I32' Max (Hero.Recovery_Ticks, S.Combat.Hit_Recovery);
                           E.Recovery_Ticks := 22; E.Action := 1;
                           E.Anim_Tick := 0; E.Frame_Idx := U16'Last;
                           Enqueue_Audio (Ctx, Sfx_Grunt_Id, 180, Stereo_Pan (Hero.X_Px, E.X_Px), 0);
                        end if;
                     elsif E.Is_Champion and then E.Champ_Trait = Champ_Sniper
                       and then E.Recovery_Ticks = 0
                       and then not Near (E.X_Px, E.Y_Px, Hero.X_Px, Hero.Y_Px, 75)
                       and then Near (E.X_Px, E.Y_Px, Hero.X_Px, Hero.Y_Px, 220)
                     then
                        Spawn_Projectile (E, Hero.X_Px, Hero.Y_Px, 99, Spawned);
                        E.Recovery_Ticks := 32; E.Action := 2;
                        Enqueue_Audio (Ctx, Fallback_Sfx (Sfx_Bow_Id, Sfx_Arrow_Id),
                          190, Stereo_Pan (Hero.X_Px, E.X_Px), 0);
                     else
                        Step_Toward (Ctx, S, E, Hero.X_Px, Hero.Y_Px,
                          (if E.Is_Champion and then E.Champ_Trait = Champ_Extra_Fast then 3 else 2));
                        E.Action := (if E.X_Px /= Old_EX or else E.Y_Px /= Old_EY then 6 else 0);
                     end if;
                  else E.Action := 0;
                  end if;
                  if E.X_Px /= Old_EX or else E.Y_Px /= Old_EY or else E.Action /= 0
                    or else E.Action /= Old_Action or else E.Alert_Cone_Ticks /= Old_Alert
                  then
                     Dirty := True;
                  end if;
                  Advance_Entity_Anim (E, Old_Action);
                  Set_Entity (H, E, Ok);
               end;
            end if;
         end if;
      end loop;

      for Slot in 0 .. Max_Entities - 1 when Slot_Is_Valid (U16 (Slot)) loop
         H := Slot_Handle (U16 (Slot));
         Get_Entity (H, Comp, Ok);
         if Ok and then Comp.Kind = Kind_Companion
           and then (H /= Companion_Ent or else S.Campaign.Ruleset = ARPG_D2 or else S.Party_Joined)
         then
            if Comp.Recovery_Ticks > 0 then Comp.Recovery_Ticks := Comp.Recovery_Ticks - 1; Dirty := True; end if;
            if Comp.CC_Ticks > 0 then Comp.CC_Ticks := Comp.CC_Ticks - 1; Dirty := True; end if;
            if Comp.Hp <= 0 or else Comp.CC_Ticks > 0 then
               Set_Entity (H, Comp, Ok);
            else
               Old_Comp_Action := Comp.Action;
               Best_Slot := Invalid_Idx_U16;
               Best_Dist := Integer_64'Last;
               for Enemy_Slot in 0 .. Max_Entities - 1 when Slot_Is_Valid (U16 (Enemy_Slot)) loop
                  Get_Entity (Slot_Handle (U16 (Enemy_Slot)), E, Ok);
                  if Ok and then E.Kind = Kind_Enemy and then E.Hp > 0
                    and then Near (Comp.X_Px, Comp.Y_Px, E.X_Px, E.Y_Px, 180)
                    and then (Los_Addr = Null_Address or else SoA.Pathfinding.Has_Line_Of_Sight (Comp.X_Px, Comp.Y_Px, E.X_Px, E.Y_Px, S.Cur_Map_W, S.Cur_Map_H, Los_Addr, Los_Bytes, Is_Mask16, Live_Blockers))
                    and then (not S.Stealth_Sync or else Attacked or else E.Alert_Cone_Ticks > 0)
                  then
                     D := (Integer_64 (E.X_Px) - Integer_64 (Comp.X_Px)) ** 2
                       + (Integer_64 (E.Y_Px) - Integer_64 (Comp.Y_Px)) ** 2;
                     if D < Best_Dist then Best_Dist := D; Best_Slot := U16 (Enemy_Slot); end if;
                  end if;
               end loop;
               X := Comp.X_Px; Y := Comp.Y_Px;
               Comp.Action := (if Comp.Recovery_Ticks > 0 and then Old_Comp_Action = 1 then 1 else 0);
               if S.Doctrine = Cast_Threshold and then H = Companion_Ent and then Hero.Hp > 0
                 and then Integer_64 (Hero.Hp) * 2 < Integer_64 (Hero.Max_Hp)
                 and then Comp.Recovery_Ticks = 0
               then
                  Push_Fx (S, Hero.X_Px, Hero.Y_Px, I32'Min (4, Hero.Max_Hp - Hero.Hp), Kind => 3);
                  Hero.Hp := I32'Min (Hero.Max_Hp, Hero.Hp + 4);
                  Comp.Recovery_Ticks := 30; Comp.Action := 1; Dirty := True;
                  Comp.Anim_Tick := 0; Comp.Frame_Idx := U16'Last;
               end if;
               if Best_Slot /= Invalid_Idx_U16 then
                  H := Slot_Handle (Best_Slot); Get_Entity (H, E, Ok);
                  if S.Doctrine = Peel_For_Player then
                     X := (Hero.X_Px + E.X_Px) / 2; Y := (Hero.Y_Px + E.Y_Px) / 2;
                  elsif S.Doctrine = Kite_Max_Range and then Near (Comp.X_Px, Comp.Y_Px, E.X_Px, E.Y_Px, 100) then
                     X := Comp.X_Px + (Comp.X_Px - E.X_Px); Y := Comp.Y_Px + (Comp.Y_Px - E.Y_Px);
                  end if;
                  if Comp.Recovery_Ticks = 0 then
                     declare
                        Ambush : constant Boolean := S.Doctrine = Hold_And_Ambush and then E.Alert_Cone_Ticks = 0;
                        Burst : constant Boolean := S.Doctrine = Cast_Threshold
                          and then (E.Is_Champion or else E.Is_Unique_Boss);
                        Damage : constant I32 :=
                          (if Burst then I32'Max (6, 6 + S.Combat.Mysticism / 2) elsif Ambush then 6 else 3);
                     begin
                        Apply_Hit (S.Campaign.Ruleset, Enemy_Stats, S.Rng_Seed, Comp, E, Damage, 0, False, FDmg, TCC);
                        Push_Fx (S, E.X_Px, E.Y_Px, FDmg,
                          Kind => (if Ambush or else Burst or else TCC /= 0 or else FDmg >= 18 then 1 else 0));
                        E.Alert_Cone_Ticks := 75;
                        Set_Entity (H, E, Ok);
                        Comp.Recovery_Ticks := (if Burst then 32 else 24);
                        Comp.Action := 1; Dirty := True;
                        Comp.Anim_Tick := 0; Comp.Frame_Idx := U16'Last;
                     end;
                  end if;
               end if;
               if (S.Doctrine = Hold_And_Ambush or else Best_Slot = Invalid_Idx_U16)
                 and then not Near (Comp.X_Px, Comp.Y_Px, Hero.X_Px, Hero.Y_Px,
                                    (if S.Doctrine = Hold_And_Ambush then 320 else 51))
               then
                  X := Hero.X_Px; Y := Hero.Y_Px;
               end if;
               if X /= Comp.X_Px or else Y /= Comp.Y_Px then
                  declare
                     Old_CX : constant I32 := Comp.X_Px;
                     Old_CY : constant I32 := Comp.Y_Px;
                  begin
                     Step_Toward (Ctx, S, Comp, X, Y, 3);
                     if Comp.X_Px /= Old_CX or else Comp.Y_Px /= Old_CY then
                        Comp.Action := 6; Dirty := True;
                     end if;
                  end;
               end if;
               Comp.Target_X := X; Comp.Target_Y := Y;
               Advance_Entity_Anim (Comp, Old_Comp_Action);
               Set_Entity (Slot_Handle (U16 (Slot)), Comp, Ok);
            end if;
         end if;
      end loop;

      --  Resolve deaths after every damage source, once per occupied enemy slot.
      for Slot in 0 .. Max_Entities - 1 loop
         if Slot_Is_Valid (U16 (Slot)) then
            H := Slot_Handle (U16 (Slot)); Get_Entity (H, E, Ok);
            if Ok and then E.Kind = Kind_Enemy and then E.Hp <= 0 then
               S.Campaign.Training_Pts := S.Campaign.Training_Pts +
                 (if E.Is_Unique_Boss then 25
                  elsif E.Is_Champion or else Is_Overrun_Map (S.Campaign, U16 (S.Cur_Map_Idx)) then 5 else 3);
               if E.Is_Champion then
                  S.Gear.Monster_Trophies := S.Gear.Monster_Trophies + 1;
                  if S.Campaign.Ruleset = ARPG_D2 and then S.Gear.Monster_Trophies mod 3 = 0 then
                     Collect_Ward_Sigil (S.Campaign);
                  end if;
               end if;
               Enqueue_Audio (Ctx, Sfx_Kill_Id, 210, Stereo_Pan (Hero.X_Px, E.X_Px), 0);
               Free_Entity (H);
               if S.Target_Enemy_Slot = U16 (Slot) then
                  S.Target_Enemy_Slot := Invalid_Idx_U16;
                  Hero.Target_X := Hero.X_Px; Hero.Target_Y := Hero.Y_Px; S.Path_Len := 0; S.Path_Idx := 0;
               end if;
               declare
               begin
                  P := (others => <>);
                  P.X_Px := E.X_Px; P.Y_Px := E.Y_Px;
                  P.Target_X := E.X_Px; P.Target_Y := E.Y_Px;
                  P.Is_Champion := E.Is_Champion;
                  declare
                     Drop_Base : U16 := 0;
                     Drop_Pox  : U32 := Invalid_Asset_Id;
                  begin
                     if Has_Pak_Cache and then Last_Ctx_Addr /= Null_Address and then Pak_Header_Cache.Items_Count > 0 then
                        declare
                           Ctx   : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
                           IR    : Item_Record;
                           IR_Ok : Boolean;
                           Idx   : U32 := U32 (S.Rng_Seed) mod Pak_Header_Cache.Items_Count;
                        begin
                           for I in 0 .. 31 loop
                              Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Idx, IR, IR_Ok);
                              if IR_Ok and then IR.Inv_Pox_Asset_Id /= Invalid_Asset_Id then
                                 Drop_Base := U16 (Idx);
                                 Drop_Pox := IR.Inv_Pox_Asset_Id;
                                 exit;
                              end if;
                              Idx := (Idx + 1) mod Pak_Header_Cache.Items_Count;
                           end loop;
                        end;
                     end if;
                     Item := Roll_Item (Drop_Base, S.Rng_Seed, S.Campaign.Ruleset,
                       Min_Rarity => (if E.Is_Unique_Boss then Rarity_Unique
                                      elsif E.Is_Champion then Rarity_Rare else Rarity_Normal));
                     P.Pox_Asset_Id := (if Drop_Pox /= Invalid_Asset_Id then Drop_Pox else Small_Sack_Id);
                     P.Tint_Rgb565 := SoA.Affixes.Rarity_Tint_Rgb565 (Get_Rarity (Item), Is_Ethereal (Item), E.Is_Champion, False);
                  end;
                  Spawn_Ground_Item (Item, P, Ok);
               end;
               if E.Is_Unique_Boss then
                  S.Campaign.Active_Uber := Uber_None;
                  Set_Status (S, "Uber Boss vanquished! Unique relic dropped!", "Über-Boss besiegt! Einzigartiges Relikt gedroppt!");
               else
                  Set_Status (S, "Enemy defeated: spoils and training earned", "Feind besiegt: Beute und Trainingspunkte");
               end if;
               Dirty := True;
            end if;
         end if;
      end loop;
      if S.Auto_Pickup and then S.Campaign.Ruleset = ARPG_D2 then
         for Slot in 0 .. Max_Entities - 1 loop
            if Slot_Is_Valid (U16 (Slot)) then
               H := Slot_Handle (U16 (Slot)); Get_Entity (H, E, Ok);
               if Ok and then E.Kind = Kind_Item
                 and then Near (Hero.X_Px, Hero.Y_Px, E.X_Px, E.Y_Px, 42)
               then
                  Collect_Loot (S, H, E, Ok);
                  if Ok then
                     if S.Target_Chest_Slot = U16 (Slot) then
                        S.Target_Chest_Slot := Invalid_Idx_U16;
                     end if;
                     Dirty := True;
                  end if;
               end if;
            end if;
         end loop;
      end if;
   end Live_Tick;

   procedure Core_Tick (Ctx_Ptr : System.Address; Input_Ptr : System.Address) is
      Stun_Action_Mask : constant U32 :=
        In_Cast or In_Skill_1 or In_Skill_2 or In_Skill_3 or In_Skill_4 or In_Combat or In_Interact;
      Edge  : U32;
      Act   : U32;
      Rec   : Entity_Record;
      Comp  : Entity_Record;
      Has_P : Boolean;
      Ok    : Boolean;
      Dirty : Boolean := False;
      Dummy_Trig, Dummy_Fin : Boolean;
      Tick_Old_X, Tick_Old_Y : I32;
   begin
      if Ctx_Ptr = System.Null_Address or else Input_Ptr = System.Null_Address or else Save_Ptr = System.Null_Address then
         return;
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Ctx_Ptr, Import => True;
         Inp : SoA_Input_State    with Address => Input_Ptr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
      begin
         Edge := Inp.Pressed_Edge_Mask;
         Dirty := Edge /= 0;
         S.Tick_Counter := S.Tick_Counter + 1;
         if not S.Paused then
            for I in Forget_Ticks'Range loop
               if Forget_Ticks (I) > 0 then Forget_Ticks (I) := Forget_Ticks (I) - 1; end if;
            end loop;
            for I in Summon_Ticks'Range loop
               if Summon_Ticks (I) > 0 then
                  Summon_Ticks (I) := Summon_Ticks (I) - 1;
                  if Summon_Ticks (I) = 0 then
                     Free_Entity ((Summon_Slots (I), Summon_Gens (I)));
                     Summon_Slots (I) := Invalid_Idx_U16;
                  end if;
               end if;
            end loop;
            for I in S.Spell_Cd_30'Range loop
               if S.Spell_Cd_30 (I) > 0 then
                  S.Spell_Cd_30 (I) := S.Spell_Cd_30 (I) - 1;
                  if S.Spell_Cd_30 (I) = 0 or else S.Spell_Cd_30 (I) mod 25 = 0 then
                     Dirty := True;
                  end if;
               end if;
            end loop;
            for I in S.Buff_Ticks'Range loop
               if S.Buff_Ticks (I) > 0 then
                  S.Buff_Ticks (I) := S.Buff_Ticks (I) - 1;
                  if S.Buff_Ticks (I) = 0 or else S.Buff_Ticks (I) mod 25 = 0 then
                     Dirty := True;
                  end if;
               end if;
            end loop;
            if S.Fade_Ticks > 0 then
               S.Fade_Ticks := S.Fade_Ticks - 1;
               Dirty := True;
            end if;
         end if;
         S.Rng_Seed := S.Rng_Seed + 17;

         Get_Entity (Player_Ent, Rec, Has_P);
         if S.Screen_Mode /= 2 or else not Has_P or else Rec.Hp <= 0 then
            Direct_Move_Accum := 0;
            Pending_Quick_Heal := False;
         end if;

         if (Edge and In_Lang_Toggle) /= 0 then
            S.Campaign.Language := (if S.Campaign.Language = Lang_EN then Lang_DE else Lang_EN);
            Dirty := True;
         end if;
         if (Edge and In_Pause) /= 0 then
            S.Paused := not S.Paused;
            Dirty := True;
         end if;
         if (Edge and In_Combat) /= 0 then
            if S.Paused or else (not Has_P)
              or else (Rec.Recovery_Ticks = 0 and then Rec.CC_Ticks = 0)
            then
               S.Combat_On := not S.Combat_On;
               Refresh_Hero_Stats (Ctx, S);
               Dirty := True;
            end if;
         end if;
         if (Edge and In_Weapon_Swap) /= 0 then
            Toggle_Weapon_Swap (S.Gear);
            if Has_P then
               Rec.Weapon_Swapped := S.Gear.Using_Alt_Set;
               Set_Entity (Player_Ent, Rec, Ok);
            end if;
            Refresh_Hero_Stats (Ctx, S);
            Dirty := True;
         end if;
         S.Combat.Shadow_Active := S.Shadow_Ticks > 0 or else S.Combat.Grants_Shadow;
         if (Edge and In_Doctrine) /= 0 then
            S.Party_Joined := True;
            S.Doctrine := (case S.Doctrine is
                             when Hold_And_Ambush => Kite_Max_Range,
                             when Kite_Max_Range  => Peel_For_Player,
                             when Peel_For_Player => Cast_Threshold,
                             when Cast_Threshold  => Hold_And_Ambush);
            Get_Entity (Companion_Ent, Comp, Ok);
            if Ok then
               Comp.Doctrine := S.Doctrine;
               Set_Entity (Companion_Ent, Comp, Ok);
            end if;
            Dirty := True;
         end if;
         if (Edge and In_Stealth_Sync) /= 0 then
            S.Party_Joined := True;
            S.Stealth_Sync := not S.Stealth_Sync;
            Get_Entity (Companion_Ent, Comp, Ok);
            if Ok then
               Comp.Stealth_Sync_Hold := S.Stealth_Sync;
               Set_Entity (Companion_Ent, Comp, Ok);
            end if;
            Dirty := True;
         end if;

         --  Order-queueing during True Tactical Pause OR 1-action stun input buffer
         if Has_P then
            if S.Paused and then (Edge and (In_Mouse_L or In_Mouse_R)) /= 0 then
               Rec.Queued_Order_Valid := True;
               Rec.Queued_Order_X := Inp.Mouse_X;
               Rec.Queued_Order_Y := Inp.Mouse_Y;
               Set_Entity (Player_Ent, Rec, Ok);
               Dirty := True;
            elsif not S.Paused then
               if Rec.Cast_Cooldown_Ticks > 0 then
                  Rec.Cast_Cooldown_Ticks := Rec.Cast_Cooldown_Ticks - 1;
                  Dirty := True;
               end if;
               if Rec.Recovery_Ticks > 0 or else Rec.CC_Ticks > 0 then
                  Buffer_Action_During_Stun (Rec, Edge and Stun_Action_Mask);
                  Edge := Edge and not Stun_Action_Mask;
               end if;
               if Rec.CC_Ticks > 0 then
                  Rec.CC_Ticks := Rec.CC_Ticks - 1;
                  Dirty := True;
               end if;
               if Rec.Recovery_Ticks > 0 then
                  Rec.Recovery_Ticks := Rec.Recovery_Ticks - 1;
                  Dirty := True;
               end if;
               if Rec.Recovery_Ticks = 0 and then Rec.CC_Ticks = 0 then
                  if Pending_Quick_Heal then
                     Set_Entity (Player_Ent, Rec, Ok);
                     Pending_Quick_Heal := False;
                     if C_Quick_Heal then
                        Dirty := True;
                     end if;
                     Get_Entity (Player_Ent, Rec, Ok);
                  end if;
                  Act := Consume_Buffered_Action (Rec);
                  if Act /= 0 then
                     Cast_Action (Ctx, S, Rec, Act, Inp.Mouse_X, Inp.Mouse_Y, Dirty);
                     if (Act and In_Combat) /= 0 then
                        S.Combat_On := not S.Combat_On;
                        Set_Entity (Player_Ent, Rec, Ok);
                        Refresh_Hero_Stats (Ctx, S);
                        Dirty := True;
                     end if;
                  end if;
                  if Rec.Queued_Order_Valid then
                     Set_Entity (Player_Ent, Rec, Ok);
                     C_Move_To (Rec.Queued_Order_X, Rec.Queued_Order_Y);
                     Get_Entity (Player_Ent, Rec, Ok);
                     Rec.Queued_Order_Valid := False;
                     Dirty := True;
                  end if;
                  Cast_Action (Ctx, S, Rec, Edge, Inp.Mouse_X, Inp.Mouse_Y, Dirty);
                  if ((Act or Edge) and In_Interact) /= 0 then
                     Set_Entity (Player_Ent, Rec, Ok);
                     if C_Interact_Nearest then
                        Dirty := True;
                     end if;
                     Get_Entity (Player_Ent, Rec, Ok);
                  end if;
               end if;
               Tick_Old_X := Rec.X_Px; Tick_Old_Y := Rec.Y_Px;
               Live_Tick (Ctx, S, Rec, Dirty);
               if Rec.Hp <= 0 then
                  Direct_Move_Accum := 0;
                  Pending_Quick_Heal := False;
               end if;
               --  Pause idle stance ticks so stationary frames sleep at ~0% CPU.
               if Dirty and then Has_Pak_Cache and then Ctx.Pak_Base /= System.Null_Address
                 and then Rec.Pox_Asset_Id /= Invalid_Asset_Id
                 and then not (Rec.Action = 6 and then Rec.X_Px = Tick_Old_X and then Rec.Y_Px = Tick_Old_Y
                   and then S.Direct_Move_X = 0 and then S.Direct_Move_Y = 0)
               then
                  SoA.Animation.Advance_Anim
                    (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
                     Rec.Pox_Asset_Id, U32 (Rec.Action), U32 (Rec.Facing),
                     Rec.Anim_Tick, Rec.Frame_Idx, Dummy_Trig, Dummy_Fin);
               end if;
               Set_Entity (Player_Ent, Rec, Ok);
            end if;
         end if;

         S.Last_Buttons := Inp.Buttons_Mask;
         if Dirty then
            S.Hud_Dirty := S.Hud_Dirty + 1;
         end if;
         Ctx.Hud_Dirty_Gen := S.Hud_Dirty;
         Ctx.World_Idle_Can_Sleep := C_Bool (not Dirty);
      end;
   end Core_Tick;

   function Current_Lang return Lang_Kind is
   begin
      if Save_Ptr = System.Null_Address then
         return Lang_EN;
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         return S.Campaign.Language;
      end;
   end Current_Lang;

   function Current_Ruleset return Ruleset_Mode is
   begin
      if Save_Ptr = System.Null_Address then
         return Classic_Purist;
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         return S.Campaign.Ruleset;
      end;
   end Current_Ruleset;

   function Current_Hud_Dirty_Gen return U16 is
   begin
      if Save_Ptr = System.Null_Address then
         return 0;
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         return S.Hud_Dirty;
      end;
   end Current_Hud_Dirty_Gen;

   function Current_Paused return Boolean is
   begin
      if Save_Ptr = System.Null_Address then
         return False;
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         return S.Paused;
      end;
   end Current_Paused;

   function Player_Handle return Entity_Handle is
   begin
      return Player_Ent;
   end Player_Handle;

   procedure Load_Map_By_Id (Pak_Base : System.Address; Pak_Size : U64; Map_Idx : U32) is
      pragma Unreferenced (Pak_Base, Pak_Size);
   begin
      if Last_Ctx_Addr /= System.Null_Address and then Save_Ptr /= System.Null_Address then
         declare
            Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
            S   : Save_World_Record  with Address => Save_Ptr, Import => True;
         begin
            Load_Map_Internal (Ctx, S, Map_Idx);
         end;
      end if;
   end Load_Map_By_Id;

   procedure Quartermaster_Gamble (Seed : U16; Out_Item : out Item_Instance; Ok : out Boolean) is
   begin
      Out_Item := (others => <>);
      Ok := False;
      if Save_Ptr = System.Null_Address then
         return;
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         if S.Gear.Crowns >= 25 then
            S.Gear.Crowns := S.Gear.Crowns - 25;
            Out_Item := Roll_Item (12, Seed, S.Campaign.Ruleset);
            Ok := True;
         end if;
      end;
   end Quartermaster_Gamble;

   procedure Cycle_Companion_Doctrine is
      Comp : Entity_Record;
      Ok   : Boolean;
   begin
      if Save_Ptr /= System.Null_Address then
         declare
            S : Save_World_Record with Address => Save_Ptr, Import => True;
         begin
            S.Party_Joined := True;
            S.Doctrine := (case S.Doctrine is
                             when Hold_And_Ambush => Kite_Max_Range,
                             when Kite_Max_Range  => Peel_For_Player,
                             when Peel_For_Player => Cast_Threshold,
                             when Cast_Threshold  => Hold_And_Ambush);
            Get_Entity (Companion_Ent, Comp, Ok);
            if Ok then
               Comp.Doctrine := S.Doctrine;
               Set_Entity (Companion_Ent, Comp, Ok);
            end if;
            S.Hud_Dirty := S.Hud_Dirty + 1;
            if Last_Ctx_Addr /= System.Null_Address then
               declare
                  Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
               begin
                  Ctx.Hud_Dirty_Gen := S.Hud_Dirty;
               end;
            end if;
         end;
      end if;
   end Cycle_Companion_Doctrine;

   function Current_Doctrine return Companion_Doctrine is
   begin
      if Save_Ptr = System.Null_Address then
         return Hold_And_Ambush;
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         return S.Doctrine;
      end;
   end Current_Doctrine;

   function Active_Cnv_VM return Cnv_VM_State is
   begin
      return Cnv_State;
   end Active_Cnv_VM;

   function Hero_Combat_Stats return Combat_State is
      Zero_C : Combat_State;
   begin
      if Save_Ptr = System.Null_Address then
         return Zero_C;
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         return S.Combat;
      end;
   end Hero_Combat_Stats;

   function Hero_Campaign return Campaign_State is
      Zero_M : Campaign_State;
   begin
      if Save_Ptr = System.Null_Address then
         return Zero_M;
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         return S.Campaign;
      end;
   end Hero_Campaign;

   procedure Get_Active_Gear (Out_Gear : out Hero_Gear_State) is
   begin
      if Save_Ptr = System.Null_Address then
         Init_Hero_Gear (Out_Gear);
         return;
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         Out_Gear := S.Gear;
      end;
   end Get_Active_Gear;

   procedure Set_Active_Gear (G : Hero_Gear_State) is
   begin
      if Save_Ptr /= System.Null_Address and then Last_Ctx_Addr /= System.Null_Address then
         declare
            S   : Save_World_Record  with Address => Save_Ptr, Import => True;
            Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         begin
            S.Gear := G;
            Refresh_Hero_Stats (Ctx, S);
            S.Hud_Dirty := S.Hud_Dirty + 1;
            Ctx.Hud_Dirty_Gen := S.Hud_Dirty;
         end;
      end if;
   end Set_Active_Gear;

   procedure Dump_HUD_Text_EN_DE
     (Lang    : Lang_Kind;
      Out_Buf : out String;
      Out_Len : out Natural)
   is
      Msg_EN : constant String := "Siege of Avalon - Char Sheet / Reliquary / Breakpoints";
      Msg_DE : constant String := "Belagerung von Avalon - Charakterbögen / Reliquiar / Schwellenwerte";
      N      : Natural;
   begin
      Out_Buf := (others => ' ');
      if Lang = Lang_DE then
         N := (if Msg_DE'Length <= Out_Buf'Length then Msg_DE'Length else Out_Buf'Length);
         for I in 1 .. N loop
            Out_Buf (Out_Buf'First + I - 1) := Msg_DE (Msg_DE'First + I - 1);
         end loop;
      else
         N := (if Msg_EN'Length <= Out_Buf'Length then Msg_EN'Length else Out_Buf'Length);
         for I in 1 .. N loop
            Out_Buf (Out_Buf'First + I - 1) := Msg_EN (Msg_EN'First + I - 1);
         end loop;
      end if;
      Out_Len := N;
   end Dump_HUD_Text_EN_DE;

   function Has_Non_Ascii (S : String; Len : Natural) return Boolean is
   begin
      for I in 1 .. Len loop
         if Character'Pos (S (S'First + I - 1)) >= 128 then
            return True;
         end if;
      end loop;
      return False;
   end Has_Non_Ascii;

   function Slices_Distinct
     (A     : String;
      A_Len : Natural;
      B     : String;
      B_Len : Natural) return Boolean
   is
   begin
      if A_Len /= B_Len then
         return True;
      end if;
      for I in 1 .. A_Len loop
         if A (A'First + I - 1) /= B (B'First + I - 1) then
            return True;
         end if;
      end loop;
      return False;
   end Slices_Distinct;

   function BStr_Distinct (A, B : BStr) return Boolean is
   begin
      if A.Len = 0 or else B.Len = 0 then
         return False;
      end if;
      return Slices_Distinct (A.Data, Natural (A.Len), B.Data, Natural (B.Len));
   end BStr_Distinct;

   function BStr_Has_Non_Ascii (B : BStr) return Boolean is
   begin
      return Has_Non_Ascii (B.Data, Natural (B.Len));
   end BStr_Has_Non_Ascii;

   procedure Find_Test_Gear_Ids
     (Pak_Base     : System.Address;
      Pak_Size     : U64;
      Header       : Pak_Header;
      Weap_Id      : out U16;
      Best_Dmg_Idx : out Dmg_Index;
      Armor_Id     : out U16;
      Best_Res_Idx : out Res_Index;
      Found        : out Boolean)
   is
      Rec     : Item_Record;
      Ok      : Boolean;
      Found_W : Boolean := False;
      Found_A : Boolean := False;
   begin
      Weap_Id := 0;
      Best_Dmg_Idx := 0;
      Armor_Id := 0;
      Best_Res_Idx := 0;
      Found := False;
      if Header.Items_Count = 0 then
         return;
      end if;
      for I in 0 .. Header.Items_Count - 1 loop
         Read_Item_Record (Pak_Base, Pak_Size, Header, I, Rec, Ok);
         exit when not Ok;
         if not Found_W and then Rec.Item_Type = 1 then
            for D in Dmg_Index loop
               if Rec.Dmg_Max (Integer (D)) >= 10 then
                  Weap_Id := U16 (I);
                  Best_Dmg_Idx := D;
                  Found_W := True;
                  exit;
               end if;
            end loop;
         end if;
         if not Found_A and then Rec.Item_Type = 2 then
            for R in Res_Index loop
               if Rec.Res_Inv (Integer (R)) >= 5 then
                  Armor_Id := U16 (I);
                  Best_Res_Idx := R;
                  Found_A := True;
                  exit;
               end if;
            end loop;
         end if;
         exit when Found_W and then Found_A;
      end loop;
      Found := Found_W and then Found_A;
   end Find_Test_Gear_Ids;

   function Try_Open_Bilingual_Cnv
     (Pak_Base : System.Address;
      Pak_Size : U64;
      Header   : Pak_Header;
      Name     : String) return Boolean
   is
      VM        : Cnv_VM_State;
      Ok        : Boolean;
      Say_EN    : String (1 .. 512);
      Say_DE    : String (1 .. 512);
      C0_EN     : String (1 .. 256);
      C0_DE     : String (1 .. 256);
      Len_EN    : Natural;
      Len_DE    : Natural;
      C0_Len_EN : Natural;
      C0_Len_DE : Natural;
   begin
      Open_Conversation (Pak_Base, Pak_Size, Header, Name, VM, 1, 0, Ok);
      if not Ok or else not VM.Active then
         return False;
      end if;
      Render_Node_Text (Pak_Base, Pak_Size, Header, VM, Lang_EN, Say_EN, Len_EN, C0_EN, C0_Len_EN);
      Render_Node_Text (Pak_Base, Pak_Size, Header, VM, Lang_DE, Say_DE, Len_DE, C0_DE, C0_Len_DE);
      return Len_EN > 0
        and then Len_DE > 0
        and then Slices_Distinct (Say_EN, Len_EN, Say_DE, Len_DE)
        and then Has_Non_Ascii (Say_DE, Len_DE)
        and then (if C0_Len_EN > 0 then C0_EN (1) /= ASCII.NUL else True)
        and then (if C0_Len_DE > 0 then C0_DE (1) /= ASCII.NUL else True);
   end Try_Open_Bilingual_Cnv;

   function C_Get_Lang return U8 is
   begin
      return U8 (Lang_Kind'Pos (Current_Lang));
   end C_Get_Lang;

   function C_Get_Ruleset return U8 is
   begin
      return U8 (Ruleset_Mode'Pos (Current_Ruleset));
   end C_Get_Ruleset;

   function C_Get_Hud_Dirty_Gen return U16 is
   begin
      return Current_Hud_Dirty_Gen;
   end C_Get_Hud_Dirty_Gen;

   function C_Is_Paused return C_Bool is
   begin
      return C_Bool (Current_Paused);
   end C_Is_Paused;

   function C_Get_Doctrine return U8 is
   begin
      return U8 (Companion_Doctrine'Pos (Current_Doctrine));
   end C_Get_Doctrine;

   procedure C_Load_Map (Map_Idx : U32) is
   begin
      Forget_Ticks := (others => 0);
      Load_Map_By_Id (System.Null_Address, 0, Map_Idx);
   end C_Load_Map;

   function C_Get_Hud_Banner
     (Lang    : U8;
      Out_Buf : System.Address;
      Cap     : U32) return U32
   is
      Buf : String (1 .. 256);
      Len : Natural;
      L   : constant Lang_Kind := (if Lang = 1 then Lang_DE else Lang_EN);
      N   : Natural;
   begin
      if Out_Buf = System.Null_Address or else Cap = 0 then
         return 0;
      end if;
      Dump_HUD_Text_EN_DE (L, Buf, Len);
      N := Natural (U32'Min (U32 (Len), Cap - 1));
      declare
         Dst : Storage_Array (0 .. Storage_Offset (N))
           with Address => Out_Buf, Import => True;
      begin
         if N > 0 then
            for I in 0 .. N - 1 loop
               Dst (Storage_Offset (I)) := Storage_Element (Character'Pos (Buf (1 + I)));
            end loop;
         end if;
         Dst (Storage_Offset (N)) := 0;
      end;
      return U32 (N);
   end C_Get_Hud_Banner;

   procedure C_Get_Breakpoints
     (Out_Atk_Rec  : System.Address;
      Out_Hit_Rec  : System.Address;
      Out_Cast_Rec : System.Address;
      Out_Restr    : System.Address)
   is
      CS : constant Combat_State := Hero_Combat_Stats;
   begin
      if Out_Atk_Rec /= System.Null_Address then
         declare
            V : I32 with Address => Out_Atk_Rec, Import => True;
         begin
            V := CS.Breakpoints.Attack_Recovery_Ticks;
         end;
      end if;
      if Out_Hit_Rec /= System.Null_Address then
         declare
            V : I32 with Address => Out_Hit_Rec, Import => True;
         begin
            V := CS.Breakpoints.Hit_Recovery_Ticks;
         end;
      end if;
      if Out_Cast_Rec /= System.Null_Address then
         declare
            V : I32 with Address => Out_Cast_Rec, Import => True;
         begin
            V := CS.Breakpoints.Cast_Recovery_Ticks;
         end;
      end if;
      if Out_Restr /= System.Null_Address then
         declare
            V : I32 with Address => Out_Restr, Import => True;
         begin
            V := CS.Breakpoints.Restriction_Total;
         end;
      end if;
   end C_Get_Breakpoints;

   function C_Run_Phase2_Selftest return C_Bool is
      Weap_Id      : U16;
      Best_D       : Dmg_Index;
      Armor_Id     : U16;
      Best_R       : Res_Index;
      Ok           : Boolean;
      Non_Ok       : Boolean;
      It_Classic   : Item_Instance;
      It_Magic     : Item_Instance;
      It_Rare      : Item_Instance;
      Pool_Idx     : U16;
      Pool_Out     : Item_Instance;
      Weap_Norm    : Item_Instance;
      Weap_Eth     : Item_Instance;
      Arm_Norm     : Item_Instance;
      Arm_Eth      : Item_Instance;
      G_Norm       : Hero_Gear_State;
      G_Eth        : Hero_Gear_State;
      Tot_Norm     : Gear_Totals;
      Tot_Eth      : Gear_Totals;
      Chest        : Item_Instance;
      Tot_Oath     : Gear_Totals;
      Old_Seed     : U16;
      Craft1       : Item_Instance;
      Craft2       : Item_Instance;
      Charm        : Item_Instance;
      Tot_Bp       : Gear_Totals;
      Tot_Rel      : Gear_Totals;
      Vault_Out    : Item_Instance;
      Cnv_Ok       : Boolean;
      Cnv_Ent      : Pak_Cnv_Entry;
      Name_Buf     : String (1 .. 128);
      Name_Len     : Natural;
      Col_Addr     : System.Address;
      Path_Res     : SoA.Pathfinding.Path_Result;
      Stale_H      : Entity_Handle;
      Fresh_H      : Entity_Handle;
      Gen0         : U16;
      Rst0         : U32;
   begin
      if Last_Ctx_Addr = System.Null_Address
        or else Save_Ptr = System.Null_Address
        or else not Has_Pak_Cache
        or else SoA.Arenas.Level_Addr = System.Null_Address
        or else SoA.Arenas.Vault_Addr = System.Null_Address
      then
         return C_Bool'(False);
      end if;
      if Item_Instance'Size /= 160 then
         return C_Bool'(False);
      end if;

      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
      begin
         if Ctx.Pak_Base = System.Null_Address then
            return C_Bool'(False);
         end if;

         Find_Test_Gear_Ids (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Weap_Id, Best_D, Armor_Id, Best_R, Ok);
         if not Ok then
            return C_Bool'(False);
         end if;

         Reset_Level_Items;
         if Level_Item_Count /= 0 then
            return C_Bool'(False);
         end if;

         It_Classic := Roll_Item (Weap_Id, 10, Classic_Purist);
         if Get_Rarity (It_Classic) /= Rarity_Normal
           or else Is_Ethereal (It_Classic)
           or else Get_Socket_Count (It_Classic) /= 0
           or else It_Classic.Affix_Prefix /= 0
           or else It_Classic.Affix_Suffix /= 0
         then
            return C_Bool'(False);
         end if;

         It_Magic := Roll_Item (Weap_Id, 10, ARPG_D2);
         if Get_Rarity (It_Magic) /= Rarity_Magic or else It_Magic.Affix_Prefix = 0 then
            return C_Bool'(False);
         end if;

         It_Rare := Roll_Item (Weap_Id, 40, ARPG_D2, Min_Rarity => Rarity_Rare);
         if Get_Rarity (It_Rare) /= Rarity_Rare or else It_Rare.Affix_Extra1 = 0 then
            return C_Bool'(False);
         end if;

         Spawn_Level_Item (It_Magic, Pool_Idx, Ok);
         if not Ok or else Level_Item_Count /= 1 then
            return C_Bool'(False);
         end if;
         Get_Level_Item (Pool_Idx, Pool_Out, Ok);
         if not Ok or else Pool_Out.Base_Id /= Weap_Id or else Pool_Out.Roll_Seed /= It_Magic.Roll_Seed then
            return C_Bool'(False);
         end if;

         Weap_Norm := Roll_Item (Weap_Id, 90, ARPG_D2, Min_Rarity => Rarity_Normal, Force_Ethereal => False);
         Weap_Eth  := Roll_Item (Weap_Id, 90, ARPG_D2, Min_Rarity => Rarity_Normal, Force_Ethereal => True);
         Arm_Norm  := Roll_Item (Armor_Id, 90, ARPG_D2, Min_Rarity => Rarity_Normal, Force_Ethereal => False);
         Arm_Eth   := Roll_Item (Armor_Id, 90, ARPG_D2, Min_Rarity => Rarity_Normal, Force_Ethereal => True);
         if Is_Ethereal (Weap_Norm) or else not Is_Ethereal (Weap_Eth) or else not Is_Ethereal (Arm_Eth) then
            return C_Bool'(False);
         end if;

         Repair_Item (Weap_Eth, Non_Ok);
         if Non_Ok then
            return C_Bool'(False);
         end if;
         Repair_Item (Weap_Norm, Ok);
         if not Ok then
            return C_Bool'(False);
         end if;

         Init_Hero_Gear (G_Norm);
         G_Norm.Equip (Slot_Weapon) := Weap_Norm;
         G_Norm.Equip_Present (Slot_Weapon) := True;
         G_Norm.Equip (Slot_Chest1) := Arm_Norm;
         G_Norm.Equip_Present (Slot_Chest1) := True;
         Compute_Gear_Totals (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, G_Norm, True, Tot_Norm);

         Init_Hero_Gear (G_Eth);
         G_Eth.Equip (Slot_Weapon) := Weap_Eth;
         G_Eth.Equip_Present (Slot_Weapon) := True;
         G_Eth.Equip (Slot_Chest1) := Arm_Eth;
         G_Eth.Equip_Present (Slot_Chest1) := True;
         Compute_Gear_Totals (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, G_Eth, True, Tot_Eth);

         if Tot_Eth.Dmg_Max (Best_D) <= Tot_Norm.Dmg_Max (Best_D)
           or else Tot_Eth.Res_Inv (Best_R) <= Tot_Norm.Res_Inv (Best_R)
         then
            return C_Bool'(False);
         end if;

         --  Thance Runes (16, 4, 6 = Jah+El+Sol) -> Oathword 1 (Grants_Shadow)
         Chest := Roll_Item (Armor_Id, 90, ARPG_D2, Min_Rarity => Rarity_Normal, Force_Sockets => 3);
         Insert_Socket (Chest, 16, 2, Ok);
         if not Ok then return C_Bool'(False); end if;
         Insert_Socket (Chest, 4, 2, Ok);
         if not Ok then return C_Bool'(False); end if;
         Insert_Socket (Chest, 6, 2, Ok);
         if not Ok then return C_Bool'(False); end if;
         if Get_Oathword_Id (Chest) /= 1 or else Get_Rarity (Chest) /= Rarity_Oathword then
            return C_Bool'(False);
         end if;
         Init_Hero_Gear (G_Norm);
         G_Norm.Equip (Slot_Chest1) := Chest;
         G_Norm.Equip_Present (Slot_Chest1) := True;
         Compute_Gear_Totals (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, G_Norm, True, Tot_Oath);
         if not Tot_Oath.Grants_Shadow then
            return C_Bool'(False);
         end if;

         --  All 5 Crucible_Recipe variants
         Init_Hero_Gear (G_Norm);
         G_Norm.Runes_Count (1) := 3;
         G_Norm.Runes_Count (2) := 0;
         Crucible_Transmute (G_Norm, Recipe_Upgrade_3_Runes, Weap_Norm, 1, 1, Ok);
         if not Ok or else G_Norm.Runes_Count (1) /= 0 or else G_Norm.Runes_Count (2) /= 1 then
            return C_Bool'(False);
         end if;

         G_Norm.Crowns := 1000;
         Crucible_Transmute (G_Norm, Recipe_Punch_Socket_Rare, It_Rare, 0, 1, Ok);
         if not Ok or else Get_Socket_Count (It_Rare) /= 1 or else G_Norm.Crowns /= 500 then
            return C_Bool'(False);
         end if;

         Old_Seed := It_Magic.Roll_Seed;
         Crucible_Transmute (G_Norm, Recipe_Reroll_Magic, It_Magic, 2, 1, Ok);
         if not Ok or else It_Magic.Roll_Seed = Old_Seed or else Get_Rarity (It_Magic) /= Rarity_Magic then
            return C_Bool'(False);
         end if;

         G_Norm.Monster_Trophies := 2;
         Craft1 := Roll_Item (Weap_Id, 90, ARPG_D2, Min_Rarity => Rarity_Normal);
         Crucible_Transmute (G_Norm, Recipe_Blood_Craft, Craft1, 0, 1, Ok);
         if not Ok or else Get_Rarity (Craft1) /= Rarity_Crafted or else Craft1.Affix_Prefix /= 11 then
            return C_Bool'(False);
         end if;

         Craft2 := Roll_Item (Armor_Id, 90, ARPG_D2, Min_Rarity => Rarity_Normal);
         Crucible_Transmute (G_Norm, Recipe_Mystic_Craft, Craft2, 0, 2, Ok);
         if not Ok or else Get_Rarity (Craft2) /= Rarity_Crafted or else Craft2.Affix_Prefix /= 15 then
            return C_Bool'(False);
         end if;

         --  Charm in Backpack vs Reliquary (6x4)
         Init_Hero_Gear (G_Norm);
         Charm := Roll_Item (0, 5, ARPG_D2, Is_Charm_Item => True);
         Add_To_Backpack (G_Norm, Charm, 1, 2, Ok);
         if not Ok then return C_Bool'(False); end if;
         Compute_Gear_Totals (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, G_Norm, True, Tot_Bp);
         if Tot_Bp.Stat_Mods (4) /= 0 then
            return C_Bool'(False);
         end if;
         Place_In_Reliquary (G_Norm, Weap_Norm, 1, 1, Non_Ok);
         if Non_Ok then
            return C_Bool'(False);
         end if;
         Place_In_Reliquary (G_Norm, Charm, 1, 2, Ok);
         if not Ok then return C_Bool'(False); end if;
         Compute_Gear_Totals (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, G_Norm, True, Tot_Rel);
         if Tot_Rel.Stat_Mods (4) <= 0 then
            return C_Bool'(False);
         end if;

         --  1,000-slot Shared Citadel Vault persists across Init_Hero_Gear
         declare
            subtype Vault_Bytes is Storage_Array
              (1 .. Max_Vault_Items * (1 + Item_Instance'Size / Storage_Unit));
            Vault : Vault_Bytes with Address => SoA.Arenas.Vault_Addr, Import => True;
            Saved_Vault : constant Vault_Bytes := Vault;
            Vault_Ok : Boolean;
         begin
            Reset_Shared_Vault;
            Vault_Deposit (999, Weap_Eth, Ok);
            Vault_Ok := Ok and then Vault_Slot_Used (999);
            Init_Hero_Gear (G_Norm);
            Vault_Ok := Vault_Ok and then Vault_Slot_Used (999);
            Vault_Withdraw (999, Vault_Out, Ok);
            Vault_Ok := Vault_Ok and then Ok
              and then Vault_Out.Base_Id = Weap_Eth.Base_Id
              and then Vault_Out.Roll_Seed = Weap_Eth.Roll_Seed;
            Vault := Saved_Vault;
            Ok := Vault_Ok;
         end;
         if not Ok then
            return C_Bool'(False);
         end if;

         --  Real Ch 1 bilingual .cnv check (EN + DE UTF-8 on same active node)
         Cnv_Ok := Try_Open_Bilingual_Cnv (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, "enthor.cnv");
         if not Cnv_Ok then
            Cnv_Ok := Try_Open_Bilingual_Cnv (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, "olwen.cnv");
         end if;
         if not Cnv_Ok and then Pak_Header_Cache.Cnv_Index_Count > 0 then
            for I in 0 .. Pak_Header_Cache.Cnv_Index_Count - 1 loop
               Read_Cnv_Entry (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, I, Cnv_Ent, Ok);
               exit when not Ok;
               Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Cnv_Ent.Name_Str_Id, Lang_EN, Name_Buf, Name_Len);
               if Name_Len > 0 then
                  Cnv_Ok := Try_Open_Bilingual_Cnv
                    (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Name_Buf (1 .. Name_Len));
                  exit when Cnv_Ok;
               end if;
            end loop;
         end if;
         if not Cnv_Ok then
            return C_Bool'(False);
         end if;

         --  Find_Path around obstacle grid (using Level_Map_Off for grid, Level_Path_Off for A* work)
         Col_Addr := SoA.Arenas.Arena_Subptr (SoA.Arenas.Level_Addr, SoA.Arenas.Level_Map_Off);
         SoA.Arenas.Zero_Memory (Col_Addr, 64);
         declare
            Col_Grid : Storage_Array (0 .. 63) with Address => Col_Addr, Import => True;
         begin
            for Y in 0 .. 5 loop
               Col_Grid (Storage_Offset (Y * 8 + 3)) := 1;
            end loop;
         end;
         SoA.Pathfinding.Find_Path (1, 2, 5, 2, 8, 8, Col_Addr, 64, Path_Res);
         if not Path_Res.Found
           or else Path_Res.Count < 3
           or else Path_Res.X (0) /= 1
           or else Path_Res.Y (0) /= 2
           or else Path_Res.X (Natural (Path_Res.Count) - 1) /= 5
           or else Path_Res.Y (Natural (Path_Res.Count) - 1) /= 2
         then
            return C_Bool'(False);
         end if;
         declare
            Went_Around : Boolean := False;
         begin
            for K in 0 .. Natural (Path_Res.Count) - 1 loop
               if Path_Res.X (K) = 3 and then Path_Res.Y (K) <= 5 then
                  return C_Bool'(False);
               end if;
               if Path_Res.Y (K) >= 6 then
                  Went_Around := True;
               end if;
            end loop;
            if not Went_Around then
               return C_Bool'(False);
            end if;
         end;

         --  50 Reset_Level_Arena resets invalidate stale Entity_Handle
         Alloc_Entity (Kind_Enemy, Stale_H, Ok);
         if not Ok or else not Is_Valid (Stale_H) then
            return C_Bool'(False);
         end if;
         Gen0 := SoA.Arenas.Current_Level_Gen;
         Rst0 := SoA.Arenas.Reset_Count;
         for K in 1 .. 50 loop
            pragma Unreferenced (K);
            SoA.Arenas.Reset_Level_Arena;
            Reset_Entities;
         end loop;
         if Is_Valid (Stale_H)
           or else SoA.Arenas.Current_Level_Gen = Gen0
           or else SoA.Arenas.Reset_Count /= Rst0 + 50
         then
            return C_Bool'(False);
         end if;
         Alloc_Entity (Kind_Player, Fresh_H, Ok);
         if not Ok or else not Is_Valid (Fresh_H) or else Is_Valid (Stale_H) then
            return C_Bool'(False);
         end if;

         Load_Map_Internal (Ctx, S, S.Cur_Map_Idx);
         return C_Bool'(True);
      end;
   end C_Run_Phase2_Selftest;

   function C_Run_Phase3_Selftest return C_Bool is
      Orig_Crowns  : U32;
      Orig_Doc     : Companion_Doctrine;
      Orig_Paused  : Boolean;
      Orig_Stealth : Boolean;
      Orig_Ruleset : Ruleset_Mode;
      Orig_Dirty   : U16;
      Orig_Map     : U32;
      Inp          : SoA_Input_State;
      P_Rec        : Entity_Record;
      Ok           : Boolean;
      Non_Ok       : Boolean;
      Weap_Id      : U16;
      Dummy_D      : Dmg_Index;
      Armor_Id     : U16;
      Dummy_R      : Res_Index;
      G3           : Hero_Gear_State;
      Base_Ent     : Entity_Record;
      CS0          : Combat_State;
      CS1          : Combat_State;
      BP0          : Breakpoint_Summary;
      BP1          : Breakpoint_Summary;
      Fast_Weap    : Item_Instance;
      Alt_Weap     : Item_Instance;
      Stun_Ent     : Entity_Record;
      Att          : Entity_Record;
      Def          : Entity_Record;
      Att_Stat     : Combat_State;
      FDmg         : I32;
      TCC          : I32;
      Found_Champ  : Boolean := False;
      Tmp_Ent      : Entity_Record;
      Gamb_It      : Item_Instance;
   begin
      if Last_Ctx_Addr = System.Null_Address
        or else Save_Ptr = System.Null_Address
        or else not Has_Pak_Cache
        or else SoA.Arenas.Level_Addr = System.Null_Address
      then
         return C_Bool'(False);
      end if;

      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
         Orig_Party_Joined : constant Boolean := S.Party_Joined;
         Orig_Overrun      : constant U16 := S.Campaign.Overrun_Sector_Map;

         procedure Restore_World is
         begin
            Forget_Ticks := (others => 0);
            S.Gear.Crowns := Orig_Crowns;
            S.Doctrine := Orig_Doc;
            S.Paused := Orig_Paused;
            S.Stealth_Sync := Orig_Stealth;
            S.Campaign.Ruleset := Orig_Ruleset;
            S.Campaign.Overrun_Sector_Map := Orig_Overrun;
            S.Party_Joined := Orig_Party_Joined;
            S.Shadow_Ticks := 0;
            S.Proj_Cd := 0;
            S.Spell_Cd := (others => 0);
            S.Spell_Cd_30 := (others => 0);
            Summon_Ticks := (others => 0);
            Summon_Slots := (others => Invalid_Idx_U16);
            Pending_Autosave := False;
            Pending_Closing_Movie := False;
            Trainer_Open := False;
            S.Buff_Ticks := (others => 0);
            S.Fade_Ticks := 0;
            S.Hud_Dirty := Orig_Dirty;
            Refresh_Hero_Stats (Ctx, S);
            Load_Map_Internal (Ctx, S, Orig_Map);
            Ctx.Hud_Dirty_Gen := S.Hud_Dirty;
         end Restore_World;
      begin
         if Ctx.Pak_Base = System.Null_Address then
            return C_Bool'(False);
         end if;

         Orig_Crowns  := S.Gear.Crowns;
         Orig_Doc     := S.Doctrine;
         Orig_Paused  := S.Paused;
         Orig_Stealth := S.Stealth_Sync;
         Orig_Ruleset := S.Campaign.Ruleset;
         Orig_Dirty   := S.Hud_Dirty;
         Orig_Map     := S.Cur_Map_Idx;

         S.Campaign.Ruleset := ARPG_D2;
         S.Campaign.Overrun_Sector_Map := U16 (Orig_Map);
         S.Paused := False;
         S.Stealth_Sync := False;
         S.Doctrine := Hold_And_Ambush;
         Load_Map_Internal (Ctx, S, Orig_Map);

         --  Tactical Pause order-queueing
         Inp := (Mouse_X => 512, Mouse_Y => 333, Buttons_Mask => 0, Pressed_Edge_Mask => In_Pause, Tick_Dt_Ms => 40);
         Core_Tick (Last_Ctx_Addr, Inp'Address);
         if not S.Paused then
            Restore_World;
            return C_Bool'(False);
         end if;

         Inp.Pressed_Edge_Mask := In_Mouse_R;
         Core_Tick (Last_Ctx_Addr, Inp'Address);
         Get_Entity (Player_Ent, P_Rec, Ok);
         if not Ok
           or else not P_Rec.Queued_Order_Valid
           or else P_Rec.Queued_Order_X /= 512
           or else P_Rec.Queued_Order_Y /= 333
         then
            Restore_World;
            return C_Bool'(False);
         end if;

         Inp.Pressed_Edge_Mask := In_Pause;
         Core_Tick (Last_Ctx_Addr, Inp'Address);
         if S.Paused then
            Restore_World;
            return C_Bool'(False);
         end if;

         Inp.Pressed_Edge_Mask := 0;
         Core_Tick (Last_Ctx_Addr, Inp'Address);
         Get_Entity (Player_Ent, P_Rec, Ok);
         if not Ok
           or else P_Rec.Queued_Order_Valid
           or else P_Rec.Target_X /= 512
           or else P_Rec.Target_Y /= 333
         then
            Restore_World;
            return C_Bool'(False);
         end if;

         --  25 Hz Breakpoint changes before/after -Attack_Recovery & -Restriction gear
         Find_Test_Gear_Ids (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Weap_Id, Dummy_D, Armor_Id, Dummy_R, Ok);
         if not Ok then
            Weap_Id := 0;
            Armor_Id := 4;
         elsif Dummy_D = Dmg_Index'Last and then Dummy_R = Res_Index'Last then
            null;
         end if;
         Init_Hero_Gear (G3);
         Base_Ent := (others => <>);
         Base_Ent.Base_Stats (6) := 20;
         Fast_Weap := Roll_Item (Weap_Id, 90, ARPG_D2, Min_Rarity => Rarity_Normal);
         G3.Equip (Slot_Weapon) := Fast_Weap;
         G3.Equip_Present (Slot_Weapon) := True;
         G3.Equip (Slot_Chest1) := Roll_Item (Armor_Id, 90, ARPG_D2, Min_Rarity => Rarity_Normal);
         G3.Equip_Present (Slot_Chest1) := True;
         Recalculate_Stats (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Base_Ent, G3, True, CS0);
         BP0 := Compute_Breakpoints (CS0);

         Fast_Weap.Affix_Prefix := 2;
         Fast_Weap.Affix_Suffix := 3;
         G3.Equip (Slot_Weapon) := Fast_Weap;
         G3.Equip (Slot_Chest1).Affix_Prefix := 5;
         Recalculate_Stats (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Base_Ent, G3, True, CS1);
         BP1 := Compute_Breakpoints (CS1);

         if BP1.Attack_Recovery_Ticks >= BP0.Attack_Recovery_Ticks
           or else BP1.Restriction_Total >= BP0.Restriction_Total
         then
            Restore_World;
            return C_Bool'(False);
         end if;

         --  1-action stun/buckle input buffer (unit + live Core_Tick decrement & execution)
         Stun_Ent := (others => <>);
         Stun_Ent.Recovery_Ticks := 5;
         Buffer_Action_During_Stun (Stun_Ent, In_Cast);
         if Consume_Buffered_Action (Stun_Ent) /= 0 then
            Restore_World;
            return C_Bool'(False);
         end if;
         Stun_Ent.Recovery_Ticks := 0;
         if Consume_Buffered_Action (Stun_Ent) /= In_Cast
           or else Consume_Buffered_Action (Stun_Ent) /= 0
         then
            Restore_World;
            return C_Bool'(False);
         end if;

         Get_Entity (Player_Ent, P_Rec, Ok);
         if not Ok then
            Restore_World;
            return C_Bool'(False);
         end if;
         P_Rec.Recovery_Ticks := 2;
         P_Rec.Cast_Cooldown_Ticks := 0;
         P_Rec.Buffered_Input := 0;
         Set_Entity (Player_Ent, P_Rec, Ok);
         Inp.Pressed_Edge_Mask := In_Cast;
         Core_Tick (Last_Ctx_Addr, Inp'Address);
         Get_Entity (Player_Ent, P_Rec, Ok);
         if not Ok or else P_Rec.Recovery_Ticks /= 1 or else P_Rec.Buffered_Input /= In_Cast then
            Restore_World;
            return C_Bool'(False);
         end if;
         Inp.Pressed_Edge_Mask := 0;
         Core_Tick (Last_Ctx_Addr, Inp'Address);
         Get_Entity (Player_Ent, P_Rec, Ok);
         if not Ok
           or else P_Rec.Recovery_Ticks /= 0
           or else P_Rec.Buffered_Input /= 0
           or else P_Rec.Cast_Cooldown_Ticks /= I32'Max (4, S.Combat.Cast_Recovery)
         then
            Restore_World;
            return C_Bool'(False);
         end if;

         --  W swap (Toggle_Weapon_Swap)
         Alt_Weap := Roll_Item (Weap_Id + 1, 90, ARPG_D2, Min_Rarity => Rarity_Normal);
         G3.Alt_Weapon := Alt_Weap;
         G3.Alt_Weapon_Present := True;
         G3.Using_Alt_Set := False;
         Toggle_Weapon_Swap (G3);
         if not G3.Using_Alt_Set
           or else G3.Equip (Slot_Weapon).Base_Id /= Alt_Weap.Base_Id
           or else G3.Alt_Weapon.Base_Id /= Fast_Weap.Base_Id
         then
            Restore_World;
            return C_Bool'(False);
         end if;
         Toggle_Weapon_Swap (G3);
         if G3.Using_Alt_Set or else G3.Equip (Slot_Weapon).Base_Id /= Fast_Weap.Base_Id then
            Restore_World;
            return C_Bool'(False);
         end if;

         --  4 Companion Doctrines cycling + Stealth Sync
         S.Doctrine := Hold_And_Ambush;
         Cycle_Companion_Doctrine;
         if Current_Doctrine /= Kite_Max_Range then
            Restore_World;
            return C_Bool'(False);
         end if;
         Cycle_Companion_Doctrine;
         if Current_Doctrine /= Peel_For_Player then
            Restore_World;
            return C_Bool'(False);
         end if;
         Cycle_Companion_Doctrine;
         if Current_Doctrine /= Cast_Threshold then
            Restore_World;
            return C_Bool'(False);
         end if;
         Cycle_Companion_Doctrine;
         if Current_Doctrine /= Hold_And_Ambush then
            Restore_World;
            return C_Bool'(False);
         end if;

         Inp.Pressed_Edge_Mask := In_Stealth_Sync;
         Core_Tick (Last_Ctx_Addr, Inp'Address);
         if not S.Stealth_Sync then
            Restore_World;
            return C_Bool'(False);
         end if;

         --  Shadow melee alert decay, Boss diminishing CC returns (20->10->5->0), Classic_Purist gating
         Att := (others => <>);
         Att.Hp := 10;
         Att.Max_Hp := 100;
         Def := (others => <>);
         Def.Hp := 500;
         Def.Max_Hp := 500;
         Def.Alert_Cone_Ticks := 0;
         Def.Is_Unique_Boss := True;
         Def.CC_Count := 0;
         Att_Stat := (others => <>);
         Att_Stat.Crushing_Blow_Pct := 100;
         Att_Stat.Life_Leech_Pct := 50;

         Apply_Hit (Classic_Purist, Att_Stat, 1, Att, Def, 10, 20, True, FDmg, TCC);
         if FDmg /= 10 or else Att.Hp /= 10 or else Def.Alert_Cone_Ticks = 0 or else TCC /= 20 then
            Restore_World;
            return C_Bool'(False);
         end if;

         Apply_Hit (ARPG_D2, Att_Stat, 1, Att, Def, 10, 20, False, FDmg, TCC);
         if FDmg <= 10 or else Att.Hp <= 10 or else TCC /= 10 then
            Restore_World;
            return C_Bool'(False);
         end if;

         Apply_Hit (ARPG_D2, Att_Stat, 1, Att, Def, 10, 20, False, FDmg, TCC);
         if TCC /= 5 then
            Restore_World;
            return C_Bool'(False);
         end if;

         Apply_Hit (ARPG_D2, Att_Stat, 1, Att, Def, 10, 20, False, FDmg, TCC);
         if TCC /= 0 then
            Restore_World;
            return C_Bool'(False);
         end if;

         --  Champion Pack hardware rarity tint
         if SoA.Affixes.Rarity_Tint_Rgb565 (Rarity_Unique, False, True, False) = 16#FFFF# then
            Restore_World;
            return C_Bool'(False);
         end if;
         for I in 0 .. Max_Entities - 1 loop
            if Slot_Is_Valid (U16 (I)) then
               Get_Entity (Slot_Handle (U16 (I)), Tmp_Ent, Ok);
               if Ok
                 and then Tmp_Ent.Kind = Kind_Enemy
                 and then Tmp_Ent.Is_Champion
                 and then Tmp_Ent.Tint_Rgb565 /= 16#FFFF#
               then
                  Found_Champ := True;
                  exit;
               end if;
            end if;
         end loop;
         if not Found_Champ then
            Restore_World;
            return C_Bool'(False);
         end if;

         --  Quartermaster Black-Market Spoils gamble
         S.Gear.Crowns := 35;
         Quartermaster_Gamble (42, Gamb_It, Ok);
         if not Ok or else Gamb_It.Base_Id /= 12 or else S.Gear.Crowns /= 10 then
            Restore_World;
            return C_Bool'(False);
         end if;
         Quartermaster_Gamble (43, Gamb_It, Non_Ok);
         if Non_Ok then
            Restore_World;
            return C_Bool'(False);
         end if;

         --  Regression checks: CC blocks buffered action, dead leech never revives, Jah->Gem & charm Crucible guards
         Stun_Ent := (others => <>);
         Stun_Ent.Recovery_Ticks := 0;
         Stun_Ent.CC_Ticks := 3;
         Buffer_Action_During_Stun (Stun_Ent, In_Cast);
         if Consume_Buffered_Action (Stun_Ent) /= 0 then
            Restore_World;
            return C_Bool'(False);
         end if;
         Stun_Ent.CC_Ticks := 0;
         if Consume_Buffered_Action (Stun_Ent) /= In_Cast then
            Restore_World;
            return C_Bool'(False);
         end if;

         Att := (others => <>);
         Att.Hp := 0;
         Att.Max_Hp := 50;
         Def := (others => <>);
         Def.Hp := 50;
         Def.Max_Hp := 50;
         Att_Stat := (others => <>);
         Att_Stat.Life_Leech_Pct := 50;
         Apply_Hit (ARPG_D2, Att_Stat, 1, Att, Def, 10, 0, False, FDmg, TCC);
         if Att.Hp /= 0 then
            Restore_World;
            return C_Bool'(False);
         end if;

         Init_Hero_Gear (G3);
         G3.Runes_Count (16) := 3;
         Gamb_It := Roll_Item (1, 1, ARPG_D2, Min_Rarity => Rarity_Magic);
         Crucible_Transmute (G3, Recipe_Upgrade_3_Runes, Gamb_It, 16, 1, Non_Ok);
         if Non_Ok or else G3.Runes_Count (16) /= 3 or else G3.Runes_Count (17) /= 0 then
            Restore_World;
            return C_Bool'(False);
         end if;
         Gamb_It.Rarity_Flags := Pack_Rarity_Flags (Rarity_Magic, True, False, True, 0, 1);
         Crucible_Transmute (G3, Recipe_Reroll_Magic, Gamb_It, 1, 1, Non_Ok);
         if Non_Ok then
            Restore_World;
            return C_Bool'(False);
         end if;

         Restore_World;
         return C_Bool'(True);
      end;
   end C_Run_Phase3_Selftest;

   function C_Run_Phase5_Selftest return C_Bool is
      C         : Campaign_State;
      G         : Hero_Gear_State;
      Weap_Id   : U16 := 19;
      Armor_Id  : U16 := 4;
      Dummy_D   : Dmg_Index;
      Dummy_R   : Res_Index;
      Ok        : Boolean;
      Non_Ok    : Boolean;
      HP0       : I32;
      HP1       : I32;
      P_Stats   : constant Stat_Mod_Array := (0 => 15, 3 => 12, others => 3);
      Out_Stats : Stat_Mod_Array;
      M1        : U16;
      M2        : U16;
      HP_Blood  : I32;
      HP_Doom   : I32;
      Bow_It    : Item_Instance;
      Bow_Out   : Item_Instance;
      EN_B      : BStr;
      DE_B      : BStr;
   begin
      if Last_Ctx_Addr = System.Null_Address
        or else Save_Ptr = System.Null_Address
        or else not Has_Pak_Cache
        or else SoA.Arenas.Vault_Addr = System.Null_Address
      then
         return C_Bool'(False);
      end if;

      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
      begin
         if Ctx.Pak_Base = System.Null_Address then
            return C_Bool'(False);
         end if;
         Find_Test_Gear_Ids (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Weap_Id, Dummy_D, Armor_Id, Dummy_R, Ok);
         if not Ok then
            Weap_Id := 19;
            Armor_Id := 4;
         elsif Dummy_D = Dmg_Index'Last and then Dummy_R = Res_Index'Last then
            null;
         end if;
      end;

      --  Tier 1 Switch_Class + Dynamic_TP_Scaling
      Init_Campaign (C, Lang_EN, 1, ARPG_D2, Siege);
      if C.Hero_Class /= 0 then
         return C_Bool'(False);
      end if;
      Switch_Class (C, 2);
      if C.Hero_Class /= 2 then
         return C_Bool'(False);
      end if;
      Switch_Class (C, 1);
      if C.Hero_Class /= 1 then
         return C_Bool'(False);
      end if;
      HP0 := Dynamic_TP_Scaling (C, 100);
      C.Training_Pts := 200;
      HP1 := Dynamic_TP_Scaling (C, 100);
      if HP1 <= HP0 then
         return C_Bool'(False);
      end if;

      --  Tier 2 Bridge_Imprisonment_Transition -> partial & full Recover_From_Imprisonment_Vault
      Init_Hero_Gear (G);
      G.Equip (Slot_Weapon) := Roll_Item (Weap_Id, 35, ARPG_D2, Min_Rarity => Rarity_Unique);
      G.Equip_Present (Slot_Weapon) := True;
      G.Equip (Slot_Chest1) := Roll_Item (Armor_Id, 20, ARPG_D2, Min_Rarity => Rarity_Rare);
      G.Equip_Present (Slot_Chest1) := True;
      Bridge_Imprisonment_Transition (C, G);
      if not C.Imprisonment_Trauma
        or else C.Recovery_Count /= 2
        or else G.Equip_Present (Slot_Weapon)
        or else C.Chapter_Id < 7
      then
         return C_Bool'(False);
      end if;
      for Fill in 1 .. Max_Backpack_Items - 1 loop
         pragma Unreferenced (Fill);
         Add_To_Backpack (G, Roll_Item (Weap_Id, 90, Classic_Purist), 1, 1, Ok);
         if not Ok then
            return C_Bool'(False);
         end if;
      end loop;
      Recover_From_Imprisonment_Vault (C, G);
      if not C.Imprisonment_Trauma or else C.Recovery_Count /= 1 then
         return C_Bool'(False);
      end if;
      Init_Hero_Gear (G);
      Recover_From_Imprisonment_Vault (C, G);
      if C.Imprisonment_Trauma or else C.Recovery_Count /= 0 or else not G.Backpack_Used (0) then
         return C_Bool'(False);
      end if;

      --  Tier 3 Enter_Library_Chronicle -> Parent_Hero + Rig_Dwarf/Rig_ShaAhoul -> Exit_Library_Chronicle
      Enter_Library_Chronicle (C, P_Stats, Rig_Dwarf);
      if not C.In_Chronicle or else not C.Parent_Hero.Valid or else C.Rig_Override /= Rig_Dwarf then
         return C_Bool'(False);
      end if;
      Exit_Library_Chronicle (C, Out_Stats);
      if C.In_Chronicle
        or else C.Parent_Hero.Valid
        or else C.Rig_Override /= Rig_Human
        or else Out_Stats (0) /= 15
        or else Out_Stats (3) /= 12
      then
         return C_Bool'(False);
      end if;
      Enter_Library_Chronicle (C, P_Stats, Rig_ShaAhoul);
      if C.Rig_Override /= Rig_ShaAhoul then
         return C_Bool'(False);
      end if;
      Exit_Library_Chronicle (C, Out_Stats);
      if C.Rig_Override /= Rig_Human then
         return C_Bool'(False);
      end if;

      --  v1.2 Rotate_Overrun_Sector + Is_Overrun_Map
      C.Ruleset := ARPG_D2;
      Rotate_Overrun_Sector (C, 1);
      M1 := C.Overrun_Sector_Map;
      if not Is_Overrun_Map (C, M1) then
         return C_Bool'(False);
      end if;
      Rotate_Overrun_Sector (C, 2);
      M2 := C.Overrun_Sector_Map;
      if M2 = M1 or else not Is_Overrun_Map (C, M2) or else Is_Overrun_Map (C, M1) then
         return C_Bool'(False);
      end if;
      C.Ruleset := Classic_Purist;
      if Is_Overrun_Map (C, M2) then
         return C_Bool'(False);
      end if;
      C.Ruleset := ARPG_D2;

      --  Collect_Ward_Sigil x3 -> Open_Uber_Raid (Uber_Astral_Mithras & Uber_Thance_Lich_Council)
      Open_Uber_Raid (C, Uber_Astral_Mithras, Non_Ok);
      if Non_Ok then
         return C_Bool'(False);
      end if;
      Collect_Ward_Sigil (C);
      Collect_Ward_Sigil (C);
      Collect_Ward_Sigil (C);
      if C.Ward_Sigils /= 3 then
         return C_Bool'(False);
      end if;
      Open_Uber_Raid (C, Uber_Astral_Mithras, Ok);
      if not Ok or else C.Active_Uber /= Uber_Astral_Mithras or else C.Ward_Sigils /= 0 then
         return C_Bool'(False);
      end if;
      Collect_Ward_Sigil (C);
      Collect_Ward_Sigil (C);
      Collect_Ward_Sigil (C);
      Open_Uber_Raid (C, Uber_Thance_Lich_Council, Ok);
      if not Ok or else C.Active_Uber /= Uber_Thance_Lich_Council or else C.Ward_Sigils /= 0 then
         return C_Bool'(False);
      end if;

      --  Advance_Difficulty (Siege -> Blood_Siege -> Doom_Of_Avalon)
      Advance_Difficulty (C, Ok);
      if not Ok or else C.Difficulty /= Blood_Siege then
         return C_Bool'(False);
      end if;
      HP_Blood := Dynamic_TP_Scaling (C, 100);
      Advance_Difficulty (C, Ok);
      if not Ok or else C.Difficulty /= Doom_Of_Avalon then
         return C_Bool'(False);
      end if;
      HP_Doom := Dynamic_TP_Scaling (C, 100);
      if HP_Doom <= HP_Blood then
         return C_Bool'(False);
      end if;
      Advance_Difficulty (C, Non_Ok);
      if Non_Ok then
         return C_Bool'(False);
      end if;

      --  Shared Vault cross-char transfer (Battlemage deposits, reset hero as Scout withdraws)
      Init_Hero_Gear (G);
      Switch_Class (C, 2);
      Bow_It := Roll_Item (Weap_Id, 35, ARPG_D2, Min_Rarity => Rarity_Unique);
      Add_To_Backpack (G, Bow_It, 1, 1, Ok);
      if not Ok then
         return C_Bool'(False);
      end if;
      declare
         --  The vault pool stores one used byte and one Item_Instance per slot.
         subtype Vault_Bytes is Storage_Array
           (1 .. Max_Vault_Items * (1 + Item_Instance'Size / Storage_Unit));
         Vault : Vault_Bytes with Address => SoA.Arenas.Vault_Addr, Import => True;
         Saved_Vault : constant Vault_Bytes := Vault;
      begin
         Reset_Shared_Vault;
         Vault_Deposit (42, G.Backpack (0), Ok);
         if Ok then
            Init_Hero_Gear (G);
            Switch_Class (C, 1);
            Vault_Withdraw (42, Bow_Out, Ok);
         end if;
         Vault := Saved_Vault;
      end;
      if not Ok
        or else Bow_Out.Base_Id /= Bow_It.Base_Id
        or else Bow_Out.Roll_Seed /= Bow_It.Roll_Seed
        or else Get_Rarity (Bow_Out) /= Rarity_Unique
      then
         return C_Bool'(False);
      end if;

      --  Bilingual EN & DE labels
      Get_Difficulty_Name (Doom_Of_Avalon, Lang_EN, EN_B);
      Get_Difficulty_Name (Doom_Of_Avalon, Lang_DE, DE_B);
      if not BStr_Distinct (EN_B, DE_B) then
         return C_Bool'(False);
      end if;

      Get_Overrun_Label (C, Lang_EN, EN_B);
      Get_Overrun_Label (C, Lang_DE, DE_B);
      if not BStr_Distinct (EN_B, DE_B) or else not BStr_Has_Non_Ascii (DE_B) then
         return C_Bool'(False);
      end if;

      Get_Uber_Name (Uber_Astral_Mithras, Lang_EN, EN_B);
      Get_Uber_Name (Uber_Astral_Mithras, Lang_DE, DE_B);
      if not BStr_Distinct (EN_B, DE_B) then
         return C_Bool'(False);
      end if;

      Get_Uber_Name (Uber_Thance_Lich_Council, Lang_EN, EN_B);
      Get_Uber_Name (Uber_Thance_Lich_Council, Lang_DE, DE_B);
      if not BStr_Distinct (EN_B, DE_B) then
         return C_Bool'(False);
      end if;

      Get_Rig_Name (Rig_Dwarf, Lang_EN, EN_B);
      Get_Rig_Name (Rig_Dwarf, Lang_DE, DE_B);
      if not BStr_Distinct (EN_B, DE_B) then
         return C_Bool'(False);
      end if;

      return C_Bool'(True);
   end C_Run_Phase5_Selftest;

   procedure Touch_Hud (S : in out Save_World_Record) is
   begin
      S.Hud_Dirty := S.Hud_Dirty + 1;
      if Last_Ctx_Addr /= System.Null_Address then
         declare
            Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         begin
            Ctx.Hud_Dirty_Gen := S.Hud_Dirty;
         end;
      end if;
   end Touch_Hud;

   procedure C_Set_Paused (Paused : C_Bool) is
   begin
      if Save_Ptr /= Null_Address then
         declare
            S : Save_World_Record with Address => Save_Ptr, Import => True;
         begin
            S.Paused := Boolean (Paused);
            Touch_Hud (S);
         end;
      end if;
   end C_Set_Paused;

   function Copy_Buf_To_C
     (Src      : String;
      Src_Len  : Natural;
      Dst_Addr : System.Address;
      Cap      : U32) return U32
   is
      Len : constant Natural := Natural'Min (Src_Len, Src'Length);
      N : Natural;
   begin
      if Dst_Addr = System.Null_Address or else Cap = 0 then
         return 0;
      end if;
      N := Natural (U32'Min (U32 (Len), Cap - 1));
      if N > 0 then
         declare
            Lead : Natural := N;
            Byte : Natural := Character'Pos (Src (Src'First + (Lead - 1)));
            Width : Natural;
         begin
            while Lead > 1 and then N - Lead < 3 and then Byte in 16#80# .. 16#BF# loop
               Lead := Lead - 1;
               Byte := Character'Pos (Src (Src'First + (Lead - 1)));
            end loop;
            Width := (case Byte is
               when 16#C2# .. 16#DF# => 2,
               when 16#E0# .. 16#EF# => 3,
               when 16#F0# .. 16#F4# => 4,
               when others => 1);
            if N - Lead + 1 < Width then
               N := Lead - 1;
            end if;
         end;
      end if;
      declare
         Dst : Storage_Array (0 .. Storage_Offset (N))
           with Address => Dst_Addr, Import => True;
      begin
         for I in 0 .. N - 1 loop
            Dst (Storage_Offset (I)) := Storage_Element (Character'Pos (Src (Src'First + I)));
         end loop;
         Dst (Storage_Offset (N)) := 0;
      end;
      return U32 (N);
   end Copy_Buf_To_C;

   procedure Item_Box
     (Ctx : SoA_Shared_Context; Base_Id : U16; W, H : out U16; Fallback : U16 := 1)
   is
      IR : Item_Record;
      Ok : Boolean;
   begin
      W := Fallback;
      H := Fallback;
      if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address and then Pak_Header_Cache.Items_Count > 0 then
         Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (Base_Id), IR, Ok);
         if Ok then
            W := U16'Max (1, U16'Min (Backpack_W, IR.Inv_W));
            H := U16'Max (1, U16'Min (Backpack_H, IR.Inv_H));
         end if;
      end if;
   end Item_Box;

   procedure Build_Merchant_Stock (Ctx : SoA_Shared_Context; S : in out Save_World_Record; Npc_Slot : U16) is
      IR : Item_Record;
      Ok : Boolean;
      procedure Add (Id : U32) is
      begin
         if Id >= Pak_Header_Cache.Items_Count or else Id > U32 (U16'Last) or else Merchant_Count >= 16 then return; end if;
         Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Id, IR, Ok);
         if not Ok or else IR.Value = 0 or else IR.Inv_W = 0 or else IR.Inv_H = 0 then return; end if;
         for I in 1 .. Natural (Merchant_Count) loop
            if Merchant_Stock (I - 1).Base_Id = U16 (Id) then return; end if;
         end loop;
         Merchant_Stock (Natural (Merchant_Count)) := (Base_Id => U16 (Id), Rarity_Flags => Flag_Identified, others => <>);
         Merchant_Count := Merchant_Count + 1;
      end Add;
   begin
      Active_Cache_Idx := Max_Merchant_Caches;
      for I in S.Merchant_Caches'Range loop
         if S.Merchant_Caches (I).Used and then S.Merchant_Caches (I).Map_Idx = S.Cur_Map_Idx
           and then S.Merchant_Caches (I).Npc_Slot = Npc_Slot
         then
            Active_Cache_Idx := I;
            Merchant_Count := U8'Min (S.Merchant_Caches (I).Count, Max_Merchant_Stock);
            Merchant_Stock := S.Merchant_Caches (I).Items;
            return;
         end if;
      end loop;
      Merchant_Count := 0;
      Merchant_Stock := (others => <>);
      for I in S.Merchant_Caches'Range loop
         if not S.Merchant_Caches (I).Used then Active_Cache_Idx := I; exit; end if;
      end loop;
      if Active_Cache_Idx = Max_Merchant_Caches then
         S.Merchant_Open := False;
         Set_Status (S, "Merchant cache full", "Händler-Speicher voll");
         return;
      end if;
      if not Has_Pak_Cache or else Ctx.Pak_Base = Null_Address or else Pak_Header_Cache.Items_Count = 0 then
         Active_Cache_Idx := Max_Merchant_Caches;
         S.Merchant_Open := False;
         return;
      end if;
      if Npc_Slot < Max_Entities and then Slot_Is_Valid (Npc_Slot)
        and then Npc_Spawn_Ordinals (Natural (Npc_Slot)) /= Invalid_Idx_U16
        and then S.Cur_Lvl_Sz >= 64 and then Span_In_Bounds (S.Cur_Lvl_Off, 64, Ctx.Pak_Size)
      then
         declare
            LH : Lvl_Header with Address => Ctx.Pak_Base + Storage_Offset (S.Cur_Lvl_Off), Import => True;
            Ord : constant U16 := Npc_Spawn_Ordinals (Natural (Npc_Slot));
            Off : constant U64 := U64 (LH.Spawns_Off) + U64 (Ord) * 80;
         begin
            if Ord < LH.Spawn_Count and then LH.Spawns_Off >= 64
              and then Span_In_Bounds (Off, 80, U64 (S.Cur_Lvl_Sz))
              and then Span_In_Bounds (S.Cur_Lvl_Off + Off, 80, Ctx.Pak_Size)
            then
               declare
                  LS : Lvl_Spawn with Address => Ctx.Pak_Base + Storage_Offset (S.Cur_Lvl_Off + Off), Import => True;
               begin
                  for J in LS.Loot_Item_Ids'Range loop
                     if LS.Loot_Item_Ids (J) /= Invalid_Idx_U16 then Add (U32 (LS.Loot_Item_Ids (J))); end if;
                  end loop;
               end;
            end if;
         end;
      end if;
      declare
         Count : constant U64 := U64 (Pak_Header_Cache.Items_Count);
         Start : constant U64 := (U64 (S.Cur_Map_Idx) * 17 + U64 (Npc_Slot) * 7) mod Count;
      begin
         for I in U64 range 0 .. Count - 1 loop
            exit when Merchant_Count >= 16;
            Add (U32 ((Start + I) mod Count));
         end loop;
      end;
      if Active_Cache_Idx < Max_Merchant_Caches then
         S.Merchant_Caches (Active_Cache_Idx) :=
           (Used => True, Map_Idx => S.Cur_Map_Idx, Npc_Slot => Npc_Slot,
            Count => Merchant_Count, Items => Merchant_Stock);
      end if;
   end Build_Merchant_Stock;

   procedure Sync_Merchant_Cache (S : in out Save_World_Record) is
   begin
      if Active_Cache_Idx < Max_Merchant_Caches then
         S.Merchant_Caches (Active_Cache_Idx).Count := Merchant_Count;
         S.Merchant_Caches (Active_Cache_Idx).Items := Merchant_Stock;
      end if;
   end Sync_Merchant_Cache;

   function Merchant_Price (Base_Val : I32; Rarity : Rarity_Kind; Charm : I32; Ruleset : Ruleset_Mode; Buying : Boolean) return U32 is
      Eff : constant I32 := I32'Max (5, I32'Min (60, Charm));
      Scale : constant U64 := (if Ruleset /= ARPG_D2 then 1 else
        (case Rarity is when Rarity_Magic => 2, when Rarity_Rare => 3, when Rarity_Set | Rarity_Unique => 5, when others => 1));
      Price : constant U64 := U64 (I32'Max (1, Base_Val)) * U64 (if Buying then 130 - Eff else 35 + Eff / 2) * Scale / 100;
   begin
      return U32 (U64'Min (U64 (U32'Last), U64'Max (1, Price)));
   end Merchant_Price;

   function Calc_Buy_Price (Base_Val : I32; Rarity : Rarity_Kind; Ruleset : Ruleset_Mode; Charm : I32) return U32 is
     (Merchant_Price (Base_Val, Rarity, Charm, Ruleset, True));

   function Calc_Sell_Price (Base_Val : I32; Rarity : Rarity_Kind; Ruleset : Ruleset_Mode; Charm : I32) return U32 is
     (Merchant_Price (Base_Val, Rarity, Charm, Ruleset, False));

   type Pak_Quest_Entry is record
      Quest_Id, Name_Str_Id, Desc_Str_Id, Flags : U32;
   end record with Convention => C, Size => 128;

   procedure Find_Journal_Quest
     (Ctx : SoA_Shared_Context; Id, Preferred_Flag : U32;
      By_Quest_Id : Boolean; Quest : out Pak_Quest_Entry; Found : out Boolean)
   is
   begin
      Quest := (others => 0);
      Found := False;
      if not Has_Pak_Cache or else Ctx.Pak_Base = Null_Address
        or else Pak_Header_Cache.Quests_Count = 0
      then
         return;
      end if;
      for Pass in 0 .. 1 loop
         for Q in 0 .. Pak_Header_Cache.Quests_Count - 1 loop
            declare
               Off : constant U64 := Pak_Header_Cache.Quests_Off + U64 (Q) * 16;
            begin
               exit when not Span_In_Bounds (Off, 16, Ctx.Pak_Size);
               declare
                  Entry_Data : Pak_Quest_Entry with Address => Ctx.Pak_Base + Storage_Offset (Off), Import => True;
               begin
                  if Entry_Data.Flags = (Preferred_Flag xor U32 (Pass))
                    and then Id = (if By_Quest_Id then Entry_Data.Quest_Id else Entry_Data.Name_Str_Id)
                  then
                     Quest := Entry_Data;
                     Found := True;
                     return;
                  end if;
               end;
            end;
         end loop;
      end loop;
   end Find_Journal_Quest;

   procedure Apply_Cnv_Effects (Ctx : in out SoA_Shared_Context; S : in out Save_World_Record) is
      --  Script opcodes from the CNV bytecode format.
      Op_Add_Title       : constant U8 := 12;
      Op_Remove_Title    : constant U8 := 13;
      Op_Give_Item       : constant U8 := 14;
      Op_Take_Item       : constant U8 := 15;
      Op_Remove_Item     : constant U8 := 16;
      Op_Load_Map        : constant U8 := 23;
      Op_Add_Quest       : constant U8 := 24;
      Op_Remove_Quest    : constant U8 := 25;
      Op_Adventure       : constant U8 := 26;
      Op_Merchant        : constant U8 := 27;
      Op_Train           : constant U8 := 28;
      Op_Add_Party       : constant U8 := 29;
      Op_Remove_Party    : constant U8 := 30;
      Op_Show_Msg        : constant U8 := 31;
      Op_Bridge_Imprison : constant U8 := 33;
      Op_Chronicle_Enter : constant U8 := 34;
      Op_Chronicle_Exit  : constant U8 := 35;
      Op_Class_Switch    : constant U8 := 36;

      --  Loading a map resets the VM, so retain the entire action batch locally.
      Actions : constant Action_Queue := Cnv_State.Queued_Actions;
      Count : constant Natural := Natural'Min (Natural (Cnv_State.Queued_Action_Count), Actions'Length);
      type Feedback_Kind is
        (No_Feedback, Quest_List_Full, Invalid_Reward, Reward_Dropped, Reward_Failed);
      Feedback : Feedback_Kind := No_Feedback;
      Npc : Entity_Handle := (Idx => Invalid_Idx_U16, Gen => 0);
      Found, Ok : Boolean;
      Map_Idx : U32;
      Name, DE : String (1 .. 256);
      Len, DE_Len : Natural;
      E : Entity_Record;
      Item : Item_Instance;
      IW, IH : U16;
      Stats : Stat_Mod_Array;
      procedure Parse_Signed_I32 (S : String; Out_V : out I32; Ok : out Boolean) is
         Pos : Integer := S'First;
         Negative : Boolean := False;
         Acc : Long_Long_Integer := 0;
      begin
         Out_V := 0;
         Ok := False;
         while Pos <= S'Last and then S (Pos) = ' ' loop
            Pos := Pos + 1;
         end loop;
         if Pos <= S'Last and then (S (Pos) = '+' or else S (Pos) = '-') then
            Negative := S (Pos) = '-';
            Pos := Pos + 1;
         end if;
         if Pos > S'Last then
            return;
         end if;
         while Pos <= S'Last loop
            if S (Pos) not in '0' .. '9' then
               return;
            end if;
            Acc := Long_Long_Integer'Min (2_147_483_648, Acc * 10 + Long_Long_Integer (Character'Pos (S (Pos)) - Character'Pos ('0')));
            Pos := Pos + 1;
         end loop;
         if Negative then
            Out_V := I32 (-Acc);
         else
            Out_V := I32 (Long_Long_Integer'Min (2_147_483_647, Acc));
         end if;
         Ok := True;
      end Parse_Signed_I32;

      function Find_Named_Npc (Target : String) return Entity_Handle is
         Target_First : Natural := Target'First;
         Target_Last : Natural := Target'Last;
      begin
         while Target_First <= Target_Last and then
           (Target (Target_First) = ' ' or else Target (Target_First) = ASCII.HT)
         loop Target_First := Target_First + 1; end loop;
         while Target_First <= Target_Last and then
           (Target (Target_Last) = ' ' or else Target (Target_Last) = ASCII.HT)
         loop Target_Last := Target_Last - 1; end loop;
         if Target_First <= Target_Last then
            for Slot in 0 .. Max_Entities - 1 loop
               if Slot_Is_Valid (U16 (Slot)) then
                  declare
                     Candidate_H : constant Entity_Handle := Slot_Handle (U16 (Slot));
                     Candidate : Entity_Record;
                     Candidate_Ok : Boolean;
                     Name_Buf : String (1 .. 128);
                     Name_First : Natural := 1;
                     Name_Last : Natural;
                  begin
                     Get_Entity (Candidate_H, Candidate, Candidate_Ok);
                     if Candidate_Ok and then Candidate.Kind in Kind_Npc | Kind_Enemy
                       and then Candidate.Name_Str_Id > 0
                     then
                        Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
                          Candidate.Name_Str_Id, Lang_EN, Name_Buf, Name_Last);
                        while Name_First <= Name_Last and then
                          (Name_Buf (Name_First) = ' ' or else Name_Buf (Name_First) = ASCII.HT)
                        loop Name_First := Name_First + 1; end loop;
                        while Name_First <= Name_Last and then
                          (Name_Buf (Name_Last) = ' ' or else Name_Buf (Name_Last) = ASCII.HT)
                        loop Name_Last := Name_Last - 1; end loop;
                        if Name_First <= Name_Last
                          and then Name_Last - Name_First = Target_Last - Target_First
                          and then (for all J in 0 .. Target_Last - Target_First =>
                            To_Lower_Latin1 (Name_Buf (Name_First + J)) =
                              To_Lower_Latin1 (Target (Target_First + J)))
                        then
                           return Candidate_H;
                        end if;
                     end if;
                  end;
               end if;
            end loop;
         end if;
         return (Idx => Invalid_Idx_U16, Gen => 0);
      end Find_Named_Npc;
   begin
      --  Copy the VM's complete title set; effects may add and remove titles at once.
      S.Title_Bits := Cnv_State.Owned_Titles;
      Cnv_State.Queued_Action_Count := 0;
      Cnv_State.Queued_Actions := (others => (0, 0, 0));
      Cnv_State.Quest_Added := 0; Cnv_State.Quest_Removed := 0;
      Cnv_State.Title_Added := 0; Cnv_State.Title_Removed := 0;
      Cnv_State.Open_Merchant := False; Cnv_State.Open_Train := False;
      Cnv_State.Party_Joined := False; Cnv_State.Party_Removed := False;
      Cnv_State.Gave_Item := 0; Cnv_State.Took_Item := 0;
      Cnv_State.Class_Switched := False; Cnv_State.Bridge_Imprisoned := False;
      Cnv_State.Chronicle_Enter := False; Cnv_State.Chronicle_Exit := False;
      Cnv_State.Show_Msg_Str_Id := 0; Cnv_State.Pending_Map_Str_Id := 0;
      if Active_Cnv_Npc_Slot < Max_Entities and then Active_Cnv_Npc_Slot /= Player_Ent.Idx
        and then Slot_Is_Valid (Active_Cnv_Npc_Slot)
      then
         Npc := Slot_Handle (Active_Cnv_Npc_Slot);
      end if;

      for K in 0 .. Count - 1 loop
         declare
            Ins : Cnv_Instr renames Actions (K);
            Id : constant U32 := U32 (Ins.Arg_Val) + U32 (Ins.Arg_Type) * 65536;
         begin
            case Ins.Op is
               when Op_Add_Title =>
                  declare
                     Title_Rec : Title_Record;
                     T_Ok : Boolean;
                  begin
                     Read_Title_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Id, Title_Rec, T_Ok);
                     Len := 0;
                     if T_Ok then
                        Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Title_Rec.Name_Str_Id, Lang_EN, Name, Len);
                     end if;
                  end;
                  if Len > 0 then
                     declare
                        Orig : constant String := Name (1 .. Len);
                     begin
                        for I in 1 .. Len loop Name (I) := To_Lower_Latin1 (Name (I)); end loop;
                        if Name (1 .. Len) = "02chapter2" and then S.Campaign.Chapter_Id < 2 then
                           S.Campaign.Chapter_Id := 2; Touch_Hud (S);
                        elsif Name (1 .. Len) = "03chapter3" and then S.Campaign.Chapter_Id < 3 then
                           S.Campaign.Chapter_Id := 3; Touch_Hud (S);
                        elsif Name (1 .. Len) = "04chapter4" and then S.Campaign.Chapter_Id < 4 then
                           S.Campaign.Chapter_Id := 4; Touch_Hud (S);
                        elsif Name (1 .. Len) = "05chapter5" and then S.Campaign.Chapter_Id < 5 then
                           S.Campaign.Chapter_Id := 5; Touch_Hud (S);
                        elsif Name (1 .. Len) = "06chapter6" and then S.Campaign.Chapter_Id < 6 then
                           S.Campaign.Chapter_Id := 6; Touch_Hud (S);
                        elsif Name (1 .. Len) = "07chapter7" and then S.Campaign.Chapter_Id < 7 then
                           S.Campaign.Chapter_Id := 7; Touch_Hud (S);
                        end if;
                        if Find_Substr (Name (1 .. Len), "endgame") /= 0
                          or else Find_Substr (Name (1 .. Len), "epiloge") /= 0
                          or else Find_Substr (Name (1 .. Len), "victory") /= 0
                          or else Find_Substr (Name (1 .. Len), "siegeended") /= 0
                        then Pending_Closing_Movie := True; end if;
                        declare
                           Spell_Id : constant U8 := SoA.Spells.Spell_Id_From_Title (Orig);
                        begin
                           if Spell_Id > 0 then
                              S.Learned_Spells_Mask := SoA.Spells.Learn_Spell (S.Learned_Spells_Mask, Spell_Id);
                           end if;
                        end;
                     end;
                  end if;
               when Op_Remove_Title =>
                  --  The VM has already applied removals to Owned_Titles.
                  null;
               when Op_Add_Quest =>
                  if Id /= 0 and then
                    (for all I in 0 .. Natural'Min (Natural (S.Active_Quest_Count), S.Active_Quests'Length) - 1 => S.Active_Quests (I) /= Id)
                  then
                     if S.Active_Quest_Count >= S.Active_Quests'Length then
                        Feedback := Quest_List_Full;
                     else
                        S.Active_Quests (Natural (S.Active_Quest_Count)) := Id;
                        S.Active_Quest_Count := S.Active_Quest_Count + 1;
                        Touch_Hud (S);
                     end if;
                  end if;
               when Op_Remove_Quest =>
                  if Id /= 0 then
                     for I in 0 .. Natural'Min (Natural (S.Active_Quest_Count), S.Active_Quests'Length) - 1 loop
                        if S.Active_Quests (I) = Id then
                           for J in I .. Natural'Min (Natural (S.Active_Quest_Count), S.Active_Quests'Length) - 2 loop
                              S.Active_Quests (J) := S.Active_Quests (J + 1);
                           end loop;
                           if S.Active_Quest_Count > S.Active_Quests'Length then
                              S.Active_Quest_Count := S.Active_Quests'Length;
                           end if;
                           S.Active_Quest_Count := S.Active_Quest_Count - 1;
                           S.Active_Quests (Natural (S.Active_Quest_Count)) := 0;
                           Touch_Hud (S);
                           exit;
                        end if;
                     end loop;
                  end if;
               when Op_Set_Prop =>
                  declare
                     Buf : String (1 .. 128);
                     N, Sep : Natural;
                     K_First : Natural := 1;
                     Is_Npc_Target : Boolean := False;
                     Is_Player_Target : Boolean := False;
                     Target_H : Entity_Handle := (Idx => Invalid_Idx_U16, Gen => 0);
                  begin
                     Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Id, Lang_EN, Buf, N);
                     if N > 0 then
                        for I in 1 .. N loop
                           Buf (I) := To_Lower_Latin1 (Buf (I));
                        end loop;
                        Is_Npc_Target := N > 4 and then Buf (1 .. 4) = "npc:";
                        Is_Player_Target := N > 7 and then Buf (1 .. 7) = "player:";
                        K_First := (if Is_Npc_Target then 5 elsif Is_Player_Target then 8 else 1);
                        Sep := Find_Substr (Buf (K_First .. N), "=");
                        if Is_Npc_Target and then Sep > 0 then
                           declare
                              Colon : constant Natural := Find_Substr (Buf (5 .. N), ":");
                           begin
                              if Colon > 5 and then Colon < Sep then
                                 K_First := Colon + 1;
                                 Target_H := Find_Named_Npc (Buf (5 .. Colon - 1));
                              end if;
                           end;
                        end if;
                        if Sep > 1 and then Sep < N then
                           declare
                              K_Last  : Natural := Sep - 1;
                              V_First : Natural := Sep + 1;
                              V_Last  : Natural := N;
                           begin
                              while K_First <= K_Last and then
                                (Buf (K_First) = ' ' or else Buf (K_First) = ASCII.HT)
                              loop
                                 K_First := K_First + 1;
                              end loop;
                              while K_First <= K_Last and then
                                (Buf (K_Last) = ' ' or else Buf (K_Last) = ASCII.HT)
                              loop
                                 K_Last := K_Last - 1;
                              end loop;
                              while V_First <= V_Last and then
                                (Buf (V_First) = ' ' or else Buf (V_First) = ASCII.HT)
                              loop
                                 V_First := V_First + 1;
                              end loop;
                              while V_First <= V_Last and then
                                (Buf (V_Last) = ' ' or else Buf (V_Last) = ASCII.HT)
                              loop
                                 V_Last := V_Last - 1;
                              end loop;
                              if K_First <= K_Last and then V_First <= V_Last then
                                 declare
                                    Key : constant String := Buf (K_First .. K_Last);
                                    Val : constant String := Buf (V_First .. V_Last);
                                 begin
                                    if (Key = "trainingpoints" or else Key = "wounds" or else Key = "drain")
                                      and then not Is_Npc_Target
                                    then
                                       declare
                                          Parsed : I32;
                                          Parsed_Ok : Boolean;
                                       begin
                                          Parse_Signed_I32 (Val, Parsed, Parsed_Ok);
                                          if Parsed_Ok then
                                             declare
                                                V : constant Long_Long_Integer := Long_Long_Integer (Parsed);
                                             begin
                                                if Key = "trainingpoints" then
                                                   declare
                                                      Total : constant Long_Long_Integer :=
                                                        Long_Long_Integer (S.Campaign.Training_Pts) + V;
                                                   begin
                                                      S.Campaign.Training_Pts :=
                                                        U32 (Long_Long_Integer'Max (0, Long_Long_Integer'Min (500, Total)));
                                                      Touch_Hud (S);
                                                   end;
                                                elsif Key = "wounds" then
                                                   Get_Entity (Player_Ent, E, Ok);
                                                   if Ok then
                                                      declare
                                                         Max_Hp : constant Long_Long_Integer := Long_Long_Integer (E.Max_Hp);
                                                      begin
                                                         E.Hp := I32 (Long_Long_Integer'Max (1, Long_Long_Integer'Min (Max_Hp, Max_Hp - V)));
                                                      end;
                                                      Set_Entity (Player_Ent, E, Ok);
                                                      if Ok then Touch_Hud (S); end if;
                                                   end if;
                                                else
                                                   Get_Entity (Player_Ent, E, Ok);
                                                   if Ok then
                                                      E.Mana := I32 (Long_Long_Integer'Max (0, Long_Long_Integer'Min
                                                        (Long_Long_Integer (E.Max_Mana),
                                                         Long_Long_Integer (E.Max_Mana) - V)));
                                                      Set_Entity (Player_Ent, E, Ok);
                                                      if Ok then Touch_Hud (S); end if;
                                                   end if;
                                                end if;
                                             end;
                                          end if;
                                       end;
                                    elsif (Key = "combatmode" or else Key = "frozen") and then not Is_Npc_Target then
                                       if Val = "true" or else Val = "1" or else Val = "false" or else Val = "0" then
                                          if Key = "combatmode" then S.Combat_On := Val = "true" or else Val = "1";
                                          else S.Hero_Frozen := Val = "true" or else Val = "1"; end if;
                                          Touch_Hud (S);
                                       end if;
                                    elsif (Key = "aimode" or else Key = "ai" or else Key = "myenemies")
                                      and then not Is_Player_Target
                                    then
                                       if ((Key = "aimode" or else Key = "ai") and then Val = "combatai")
                                         or else (Key = "myenemies" and then Val = "party")
                                       then
                                          if Is_Npc_Target then
                                             if Is_Valid (Target_H) then Get_Entity (Target_H, E, Ok);
                                             else Ok := False; end if;
                                          else Get_Entity (Npc, E, Ok); end if;
                                          if Ok and then (E.Hp > 0 or else E.Max_Hp <= 0) then
                                             E.Kind := Kind_Enemy; E.Alert_Cone_Ticks := 200;
                                             if E.Max_Hp <= 0 then
                                                E.Max_Hp := 10; E.Hp := 10;
                                             end if;
                                             Set_Entity ((if Is_Npc_Target then Target_H else Npc), E, Ok); Touch_Hud (S);
                                          end if;
                                       elsif (Key = "aimode" or else Key = "ai")
                                         and then (Val = "idleai" or else Val = "none")
                                       then
                                          if Is_Npc_Target then
                                             if Is_Valid (Target_H) then Get_Entity (Target_H, E, Ok);
                                             else Ok := False; end if;
                                          else Get_Entity (Npc, E, Ok); end if;
                                          if Ok then
                                             E.Kind := Kind_Npc; E.Alert_Cone_Ticks := 0;
                                             Set_Entity ((if Is_Npc_Target then Target_H else Npc), E, Ok); Touch_Hud (S);
                                          end if;
                                       end if;
                                    elsif Key = "currentspell" and then not Is_Npc_Target then
                                       declare
                                          Spell : constant U8 := SoA.Spells.Spell_Id_From_Title (Val);
                                       begin
                                          if Spell > 0 then
                                             S.Learned_Spells_Mask := SoA.Spells.Learn_Spell (S.Learned_Spells_Mask, Spell);
                                             S.Active_Spell := Spell;
                                             Touch_Hud (S);
                                          end if;
                                       end;
                                    end if;
                                 end;
                              end if;
                           end;
                        end if;
                     end if;
                  end;
               when Op_Set_Pos =>
                  declare
                     Buf : String (1 .. 128);
                     N, Sep : Natural;
                     X, Y : I32;
                     X_Ok, Y_Ok : Boolean := False;
                     H : Entity_Handle := Player_Ent;
                  begin
                     Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Id, Lang_EN, Buf, N);
                     Sep := (if N > 0 then Find_Substr (Buf (1 .. N), ",") else 0);
                     if Sep > 1 and then Sep < N then
                        Parse_Signed_I32 (Buf (1 .. Sep - 1), X, X_Ok);
                        Parse_Signed_I32 (Buf (Sep + 1 .. N), Y, Y_Ok);
                     end if;
                     if X_Ok and then Y_Ok then
                        if Is_Valid (Npc) then H := Npc; end if;
                        Get_Entity (H, E, Ok);
                        if Ok then
                           X := I32'Max (64, I32'Min (I32'Max (64, I32 (S.Cur_Map_W) * 64 - 64), X));
                           Y := I32'Max (64, I32'Min (I32'Max (64, I32 (S.Cur_Map_H) * 32 - 64), Y));
                           if Is_Walkable_Px (Ctx, S, X, Y, E.X_Px, E.Y_Px) then
                              E.X_Px := X; E.Y_Px := Y;
                              E.Target_X := E.X_Px; E.Target_Y := E.Y_Px;
                              Set_Entity (H, E, Ok);
                              if Ok then Touch_Hud (S); end if;
                           end if;
                        end if;
                     end if;
                  end;
               when Op_Make_Enemy =>
                  Get_Entity (Npc, E, Ok);
                  if Ok then
                     E.Kind := Kind_Enemy; E.Alert_Cone_Ticks := 200;
                     E.Hp := I32'Max (E.Hp, 10); E.Max_Hp := I32'Max (E.Max_Hp, 10);
                     Set_Entity (Npc, E, Ok);
                     if Ok then Touch_Hud (S); end if;
                  end if;
               when Op_Save_Game => Pending_Autosave := True;
               when Op_Do_Action =>
                  declare
                     Buf : String (1 .. 128);
                     N : Natural;
                  begin
                     Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Id, Lang_EN, Buf, N);
                     for I in 1 .. N loop
                        Buf (I) := To_Lower_Latin1 (Buf (I));
                     end loop;
                     if N > 7 and then Buf (1 .. 7) = "player:" then
                        if Find_Substr (Buf (8 .. N), "death") /= 0 then
                           Get_Entity (Player_Ent, E, Ok);
                           if Ok then
                              E.Hp := 0;
                              Set_Entity (Player_Ent, E, Ok);
                              Touch_Hud (S);
                           end if;
                        end if;
                     elsif N > 4 and then Buf (1 .. 4) = "npc:" then
                        declare
                           Colon : constant Natural := Find_Substr (Buf (5 .. N), ":");
                        begin
                           if Colon > 5 and then Colon < N
                             and then Find_Substr (Buf (Colon + 1 .. N), "death") /= 0
                           then
                              declare
                                 Target_H : constant Entity_Handle := Find_Named_Npc (Buf (5 .. Colon - 1));
                              begin
                                 if Is_Valid (Target_H) then
                                    Get_Entity (Target_H, E, Ok);
                                    if Ok then
                                       E.Hp := 0;
                                       Set_Entity (Target_H, E, Ok);
                                       if Ok then Touch_Hud (S); end if;
                                    end if;
                                 end if;
                              end;
                           end if;
                        end;
                     elsif N > 0 and then Find_Substr (Buf (1 .. N), "death") /= 0 then
                        Get_Entity (Npc, E, Ok);
                        if Ok then
                           E.Hp := 0;
                           Set_Entity (Npc, E, Ok);
                           if Ok then Touch_Hud (S); end if;
                        end if;
                     end if;
                  end;
               when Op_Set_Max_Party =>
                  S.Max_Party_Size := U8 (U16'Max (1, U16'Min (4, Ins.Arg_Val)));
                  Touch_Hud (S);
               when Op_Set_Death_Screen => S.Death_Screen_Id := U8 (U16'Min (4, Ins.Arg_Val));
               when Op_Fade_Black => S.Fade_Ticks := 24;
               when Op_Spawn =>
                  declare
                     Buf, Candidate : String (1 .. 128);
                     N, Candidate_Len : Natural;
                     Spawn_Count : Natural := 1;
                     Name_First : Natural := 1;
                     Marker_First, Marker_Last : Natural := 0;
                     Sep, Sep2 : Natural;
                     Cnt : I32;
                     Cnt_Ok : Boolean := False;
                     Spawned : Natural := 0;
                     Hero, Enemy : Entity_Record;
                     Anchor_X, Anchor_Y : I32 := 0;
                     Distinct_Anchor : Boolean := False;
                     H : Entity_Handle;
                     Ent : Pak_Asset_Entry;
                     Asset : U32 := Invalid_Asset_Id;
                     type Off_Pair is record
                        DX, DY : I32;
                     end record;
                     Cands : constant array (1 .. 17) of Off_Pair :=
                       ((0, 0), (96, 0), (-96, 0), (64, 32), (-64, 32), (64, -32),
                        (-64, -32), (0, 64), (0, -64), (32, 0), (-32, 0),
                        (32, 16), (-32, 16), (32, -16), (-32, -16), (0, 32), (0, -32));
                     SX, SY : I32 := 0;
                     function Same_Name (A, B : String) return Boolean is
                        A_First : Integer := A'First;
                        B_First : Integer := B'First;
                        A_Last : Integer := A'Last;
                        B_Last : Integer := B'Last;
                        Alias : Boolean := False;
                        Skel_Name : constant String := "skeleton1";
                        Base_Skel_Name : constant String := "baseskeleton";
                     begin
                        for I in A'Range loop
                           if A (I) = '/' or else A (I) = '\' then A_First := I + 1; end if;
                        end loop;
                        for I in B'Range loop
                           if B (I) = '/' or else B (I) = '\' then B_First := I + 1; end if;
                        end loop;
                        for I in reverse A_First .. A'Last loop
                           if A (I) = '.' then A_Last := I - 1; exit; end if;
                        end loop;
                        for I in reverse B_First .. B'Last loop
                           if B (I) = '.' then B_Last := I - 1; exit; end if;
                        end loop;
                        if A_Last - A_First = 4 then
                           if To_Lower_Latin1 (A (A_First)) = 's' and then To_Lower_Latin1 (A (A_First + 1)) = 'k'
                             and then To_Lower_Latin1 (A (A_First + 2)) = 'e' and then To_Lower_Latin1 (A (A_First + 3)) = 'l'
                             and then To_Lower_Latin1 (A (A_First + 4)) = '1'
                           then
                              if B_Last - B_First = 8 then
                                 Alias := True;
                                 for J in 0 .. 8 loop
                                    if To_Lower_Latin1 (B (B_First + J)) /= Skel_Name (J + 1) then Alias := False; end if;
                                 end loop;
                                 if Alias then return True; end if;
                              elsif B_Last - B_First = 11 then
                                 Alias := True;
                                 for J in 0 .. 11 loop
                                    if To_Lower_Latin1 (B (B_First + J)) /= Base_Skel_Name (J + 1) then Alias := False; end if;
                                 end loop;
                                 if Alias then return True; end if;
                              end if;
                           end if;
                        end if;
                        if A_Last < A_First or else A_Last - A_First /= B_Last - B_First then return False; end if;
                        for I in 0 .. A_Last - A_First loop
                           if To_Lower_Latin1 (A (A_First + I)) /=
                             To_Lower_Latin1 (B (B_First + I)) then return False; end if;
                        end loop;
                        return True;
                     end Same_Name;
                  begin
                     N := 0;
                     if Id /= 0 then
                        Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Id, Lang_EN, Buf, N);
                     end if;
                     if N > 0 then
                        Sep := Find_Substr (Buf (1 .. N), ",");
                        if Sep > 1 and then Sep < N then
                           Parse_Signed_I32 (Buf (1 .. Sep - 1), Cnt, Cnt_Ok);
                           if Cnt_Ok and then Cnt >= 1 then
                              Spawn_Count := Natural (I32'Min (16, Cnt));
                              Sep2 := Find_Substr (Buf (Sep + 1 .. N), ",");
                              if Sep2 >= Sep + 1 and then Sep2 < N then
                                 if Sep2 > Sep + 1 then
                                    Marker_First := Sep + 1; Marker_Last := Sep2 - 1;
                                 end if;
                                 Name_First := Sep2 + 1;
                              else
                                 Name_First := Sep + 1;
                              end if;
                           end if;
                        end if;
                     end if;
                     S.Hero_Frozen := False;
                     Get_Entity (Player_Ent, Hero, Ok);
                     if Ok then Anchor_X := Hero.X_Px; Anchor_Y := Hero.Y_Px; end if;
                     if Marker_First > 0 then
                        for Slot in 0 .. Max_Entities - 1 loop
                           if Slot_Is_Valid (U16 (Slot)) then
                              Get_Entity (Slot_Handle (U16 (Slot)), Enemy, Ok);
                              if Ok then
                                 Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
                                   Enemy.Name_Str_Id, Lang_EN, Candidate, Candidate_Len);
                                 if Candidate_Len > 0 and then Same_Name
                                   (Buf (Marker_First .. Marker_Last), Candidate (1 .. Candidate_Len))
                                 then
                                    Anchor_X := Enemy.X_Px; Anchor_Y := Enemy.Y_Px; Distinct_Anchor := True; exit;
                                 end if;
                              end if;
                           end if;
                        end loop;
                     end if;
                     if N > 0 then
                        for Slot in 0 .. Max_Entities - 1 loop
                           if Slot_Is_Valid (U16 (Slot)) then
                              Get_Entity (Slot_Handle (U16 (Slot)), Enemy, Ok);
                              if Ok and then Enemy.Kind = Kind_Enemy
                                and then Enemy.Pox_Asset_Id < Pak_Header_Cache.Asset_Dir_Count
                              then
                                 Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
                                   Enemy.Name_Str_Id, Lang_EN, Candidate, Candidate_Len);
                                 if Candidate_Len > 0 and then Same_Name (Buf (Name_First .. N), Candidate (1 .. Candidate_Len)) then
                                    Read_Asset_Entry (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Enemy.Pox_Asset_Id, Ent, Ok);
                                    if Ok and then Ent.Kind = 1 then Asset := Enemy.Pox_Asset_Id; exit; end if;
                                 end if;
                              end if;
                           end if;
                        end loop;
                        if Asset = Invalid_Asset_Id and then Pak_Header_Cache.Asset_Dir_Count > 0 then
                           for I in 0 .. Pak_Header_Cache.Asset_Dir_Count - 1 loop
                              Read_Asset_Entry (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, I, Ent, Ok);
                              exit when not Ok;
                              if Ent.Kind = 1 then
                                 Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
                                   Ent.Name_Str_Id, Lang_EN, Candidate, Candidate_Len);
                                 if Candidate_Len > 0 and then Same_Name (Buf (Name_First .. N), Candidate (1 .. Candidate_Len)) then
                                    Asset := I; exit;
                                 end if;
                              end if;
                           end loop;
                        end if;
                     end if;
                     Get_Entity (Player_Ent, Hero, Ok);
                     if Ok and then Asset /= Invalid_Asset_Id then
                        for CI in Cands'Range loop
                           if CI = Cands'First and then not Distinct_Anchor then null; else
                           exit when Spawned >= Spawn_Count;
                           declare
                              C : constant Off_Pair := Cands (CI);
                              X : constant Long_Long_Integer := Long_Long_Integer (Anchor_X) + Long_Long_Integer (C.DX);
                              Y : constant Long_Long_Integer := Long_Long_Integer (Anchor_Y) + Long_Long_Integer (C.DY);
                           begin
                              if X in 0 .. Long_Long_Integer (I32'Last)
                                and then Y in 0 .. Long_Long_Integer (I32'Last)
                                and then X < Long_Long_Integer (S.Cur_Map_W) * 64
                                and then Y < Long_Long_Integer (S.Cur_Map_H) * 32
                                and then Is_Walkable_Px (Ctx, S, I32 (X), I32 (Y))
                              then
                                 SX := I32 (X); SY := I32 (Y);
                                 Alloc_Entity (Kind_Enemy, H, Ok);
                                 if Ok then
                                    Get_Entity (H, Enemy, Ok);
                                    if Ok then
                                       Enemy.X_Px := SX; Enemy.Y_Px := SY;
                                       Enemy.Target_X := Enemy.X_Px; Enemy.Target_Y := Enemy.Y_Px;
                                       Enemy.Pox_Asset_Id := Asset; Enemy.Facing := 5;
                                       Enemy.Frame_Idx := Idle_Frame_For (Ctx, Asset, Enemy.Facing);
                                       Enemy.Hp := 20; Enemy.Max_Hp := 20;
                                       Set_Entity (H, Enemy, Ok);
                                    end if;
                                    if not Ok then Free_Entity (H); end if;
                                 end if;
                                 if Ok then Spawned := Spawned + 1; end if;
                              end if;
                           end;
                           end if;
                        end loop;
                        if Spawned < Spawn_Count then
                           Set_Status (S, "Could not spawn all enemies", "Nicht alle Gegner konnten erscheinen");
                        end if;
                     elsif Id /= 0 and then Asset = Invalid_Asset_Id then
                        Set_Status (S, "Spawn asset not found", "Spawn-Asset nicht gefunden");
                     end if;
                     Touch_Hud (S);
                  end;
               when Op_Merchant =>
                  if Is_Valid (Npc) then
                     Active_Merchant_Slot := Npc.Idx;
                     Active_Cache_Idx := Max_Merchant_Caches;
                     Build_Merchant_Stock (Ctx, S, Active_Merchant_Slot);
                     if Active_Cache_Idx < Max_Merchant_Caches then
                        S.Merchant_Open := True;
                        Set_Status (S, "Quartermaster: supplies available", "Quartiermeister: Vorräte verfügbar");
                        Touch_Hud (S);
                     end if;
                  end if;
               when Op_Train =>
                  Trainer_Open := True;
                  Set_Status (S, "Spend training points in Attributes", "Trainingspunkte unter Attribute ausgeben");
                  Touch_Hud (S);
               when Op_Add_Party | Op_Remove_Party =>
                  if Ins.Op = Op_Remove_Party then
                     S.Party_Joined := False;
                  elsif S.Max_Party_Size > 1 then
                     S.Party_Joined := True;
                  end if;
                  Touch_Hud (S);
               when Op_Give_Item =>
                  Item := Roll_Item (Ins.Arg_Val, S.Rng_Seed, S.Campaign.Ruleset);
                  if Ins.Arg_Val = Invalid_Idx_U16
                    or else not Valid_Item_With_Pak (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, True, Item)
                  then
                     Feedback := Invalid_Reward;
                  else
                     Item_Box (Ctx, Item.Base_Id, IW, IH);
                     Add_To_Backpack (S.Gear, Item, IW, IH, Ok);
                     if not Ok then
                        Get_Entity (Player_Ent, E, Ok);
                        if Ok then Spawn_Ground_Item (Item, E, Ok); end if;
                        Feedback := (if Ok then Reward_Dropped else Reward_Failed);
                     end if;
                     if Ok then Touch_Hud (S); end if;
                  end if;
               when Op_Take_Item | Op_Remove_Item =>
                  declare
                     Removed : Boolean := False;
                  begin
                     for I in S.Gear.Backpack'Range loop
                        if S.Gear.Backpack_Used (I) and then S.Gear.Backpack (I).Base_Id = Ins.Arg_Val then
                           Remove_From_Backpack (S.Gear, I);
                           Removed := True;
                           Touch_Hud (S);
                           exit;
                        end if;
                     end loop;
                     if not Removed then
                        for Slot in Equip_Slot loop
                           if S.Gear.Equip_Present (Slot) and then S.Gear.Equip (Slot).Base_Id = Ins.Arg_Val then
                              S.Gear.Equip_Present (Slot) := False;
                              S.Gear.Equip (Slot) := (others => <>);
                              Refresh_Hero_Stats (Ctx, S);
                              Touch_Hud (S);
                              exit;
                           end if;
                        end loop;
                     end if;
                  end;
               when Op_Class_Switch =>
                  Switch_Class (S.Campaign, (S.Campaign.Hero_Class mod 3 + 1) mod 3);
                  Apply_Class_Base_Stats (S.Hero_Base, S.Campaign.Hero_Class);
                  S.Has_Hero_Base := True;
                  Get_Entity (Player_Ent, E, Ok);
                  if Ok then E.Base_Stats := S.Hero_Base; Set_Entity (Player_Ent, E, Ok); end if;
                  Refresh_Hero_Stats (Ctx, S);
                  Touch_Hud (S);
               when Op_Bridge_Imprison =>
                  Bridge_Imprisonment_Transition (S.Campaign, S.Gear);
                  Refresh_Hero_Stats (Ctx, S);
               when Op_Chronicle_Enter =>
                  Get_Entity (Player_Ent, E, Ok);
                  if Ok then
                     Enter_Library_Chronicle (S.Campaign, E.Base_Stats, Rig_Elf);
                     Set_Entity (Player_Ent, E, Ok);
                  end if;
                  Refresh_Hero_Stats (Ctx, S);
               when Op_Chronicle_Exit =>
                  Exit_Library_Chronicle (S.Campaign, Stats);
                  S.Hero_Base := Stats; S.Has_Hero_Base := True;
                  Get_Entity (Player_Ent, E, Ok);
                  if Ok then E.Base_Stats := Stats; Set_Entity (Player_Ent, E, Ok); end if;
                  Refresh_Hero_Stats (Ctx, S);
               when Op_Show_Msg =>
                  if Id /= 0 then
                     Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Id, Lang_EN, Name, Len);
                     Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Id, Lang_DE, DE, DE_Len);
                     Set_Status (S, Name (1 .. Len), DE (1 .. DE_Len));
                  end if;
               when Op_Adventure =>
                  if Id /= 0 then
                     declare
                        Already_Present : Boolean := False;
                        Log_Full : Boolean := False;
                        Quest : Pak_Quest_Entry;
                        Found_Quest : Boolean;
                     begin
                        Already_Present :=
                          (for some I in 0 .. Natural'Min (Natural (S.Adventure_Count), S.Adventure_Log'Length) - 1 =>
                             S.Adventure_Log (I) = Id);
                        if not Already_Present then
                           if S.Adventure_Count >= S.Adventure_Log'Length then
                              Log_Full := True;
                              Set_Status (S, "Journal full - entry not recorded", "Tagebuch voll - Eintrag nicht gespeichert");
                           else
                              S.Adventure_Log (Natural (S.Adventure_Count)) := Id;
                              S.Adventure_Count := S.Adventure_Count + 1;
                              Touch_Hud (S);
                           end if;
                        end if;
                        if not Log_Full then
                           Find_Journal_Quest (Ctx, Id, 1, False, Quest, Found_Quest);
                           if Found_Quest then
                              Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Quest.Desc_Str_Id, Lang_EN, Name, Len);
                              Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Quest.Desc_Str_Id, Lang_DE, DE, DE_Len);
                              Set_Status (S, Name (1 .. Len), DE (1 .. DE_Len));
                           else
                              Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Id, Lang_EN, Name, Len);
                              Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Id, Lang_DE, DE, DE_Len);
                              if Len > 0 and then Find_Substr (Name (1 .. Len), " ") /= 0 then
                                 Set_Status (S, Name (1 .. Len), DE (1 .. DE_Len));
                              else
                                 Set_Status (S, "Your journal has been updated.", "Euer Tagebuch wurde aktualisiert.");
                              end if;
                           end if;
                        end if;
                     end;
                  end if;
               when Op_Load_Map =>
                  if Id /= 0 then
                     Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Id, Lang_EN, Name, Len);
                     if Len > 0 then
                        Find_Map_By_Hash
                          (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Fnv1a64_CI (Name (1 .. Len)), Map_Idx, Found);
                        if Found then
                           Load_Map_Internal (Ctx, S, Map_Idx);
                           Npc := (Idx => Invalid_Idx_U16, Gen => 0);
                        end if;
                     end if;
                  end if;
               when others =>
                  Set_Status (S, "Unsupported conversation action", "Nicht unterstützte Gesprächsaktion");
            end case;
         end;
      end loop;
      case Feedback is
         when Quest_List_Full =>
            Set_Status (S, "Quest log full - quest not added", "Questbuch voll - Quest nicht hinzugefügt");
         when Invalid_Reward =>
            Set_Status (S, "Invalid item reward", "Ungültige Gegenstandsbelohnung");
         when Reward_Dropped =>
            Set_Status (S, "Backpack full - reward dropped at your feet", "Rucksack voll - Belohnung liegt zu deinen Füßen");
         when Reward_Failed =>
            Set_Status (S, "Backpack full - could not drop reward", "Rucksack voll - Belohnung konnte nicht abgelegt werden");
         when No_Feedback => null;
      end case;
   end Apply_Cnv_Effects;

   function C_Get_Journal (Lang : U8; Out_Buf : System.Address; Cap : U32) return U32 is
      Buf : String (1 .. 8192) := (others => ' ');
      Limit : constant Natural :=
        Natural (U32'Min (U32 (Buf'Length), U32'Max (Cap, 1) - 1));
      Used : Natural := 0;
      Truncated : Boolean := False;
      Txt : String (1 .. 512);
      Len : Natural;
      L : constant Lang_Kind := (if Lang = 1 then Lang_DE else Lang_EN);
      procedure Append (Value : String) is
      begin
         if not Truncated then
            if Value'Length <= Limit - Used then
               Buf (Used + 1 .. Used + Value'Length) := Value;
               Used := Used + Value'Length;
            else
               Truncated := True;
            end if;
         end if;
      end Append;
   begin
      if Out_Buf = Null_Address or else Cap = 0 then
         return 0;
      end if;
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return Copy_Buf_To_C ("", 0, Out_Buf, Cap);
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
      begin
         Append ((if Lang = 1 then "Tagebuch" else "Journal") & ASCII.LF);
         if S.Active_Quest_Count = 0 and then S.Campaign.Chapter_Id = 1 then
            Append ((if Lang = 1 then
              "- Kapitel 1: Sprich mit deinem Bruder Corvus und melde dich bei General Roth in der Äußeren Burg."
              else "- Chapter 1: Speak with your brother Corvus and report to General Roth in the Outer Keep.")
              & ASCII.LF);
         elsif Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address then
            for I in 0 .. Natural'Min (32, Natural (S.Active_Quest_Count)) - 1 loop
               exit when Truncated;
               declare
                  Quest : Pak_Quest_Entry;
                  Matched : Boolean;
               begin
                  Find_Journal_Quest (Ctx, S.Active_Quests (I), 0, True, Quest, Matched);
                  if not Matched then
                     Find_Journal_Quest (Ctx, S.Active_Quests (I), 0, False, Quest, Matched);
                  end if;
                  if Matched then
                     Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Quest.Name_Str_Id, L, Txt, Len);
                     Append (Txt (1 .. Len) & ASCII.LF);
                     Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Quest.Desc_Str_Id, L, Txt, Len);
                     Append (Txt (1 .. Len) & ASCII.LF);
                  else
                     Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, S.Active_Quests (I), L, Txt, Len);
                     if Len > 0 then
                        Append (Txt (1 .. Len) & ASCII.LF);
                     end if;
                  end if;
               end;
            end loop;
         end if;
         if S.Adventure_Count > 0 then
            Append ((if Lang = 1 then "Tagebucheinträge" else "Journal Notes") & ASCII.LF);
            for I in 0 .. Natural'Min (S.Adventure_Log'Length, Natural (S.Adventure_Count)) - 1 loop
               exit when Truncated;
               declare
                  Quest : Pak_Quest_Entry;
                  Matched : Boolean;
               begin
                  Find_Journal_Quest (Ctx, S.Adventure_Log (I), 1, False, Quest, Matched);
                  if Matched then
                     Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Quest.Desc_Str_Id, L, Txt, Len);
                     Append (Txt (1 .. Len) & ASCII.LF);
                  else
                     Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, S.Adventure_Log (I), L, Txt, Len);
                     if Len > 0 then Append (Txt (1 .. Len) & ASCII.LF); end if;
                  end if;
               end;
            end loop;
         end if;
         Append (ASCII.LF & (if Lang = 1 then "Titel & Auszeichnungen" else "Awards & Titles") & ASCII.LF);
         if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address and then Pak_Header_Cache.Titles_Count > 0 then
            declare
               Title : Title_Record;
               Ok : Boolean;
            begin
               for I in 0 .. Pak_Header_Cache.Titles_Count - 1 loop
                  exit when Truncated;
                  Read_Title_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, I, Title, Ok);
                  exit when not Ok;
                  if Has_Title_Bit (S, U32 (Title.Title_Id)) then
                     Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Title.Name_Str_Id, L, Txt, Len);
                     if Len > 0 then
                        Append ("- " & Txt (1 .. Len) & ASCII.LF);
                     end if;
                  end if;
               end loop;
            end;
         end if;
      end;
      if Truncated then
         Truncated := False;
         Append ((if Lang = 1 then "... (weitere)" else "... (more)"));
      end if;
      return Copy_Buf_To_C (Buf, Used, Out_Buf, Cap);
   end C_Get_Journal;

   function C_Get_Merchant_Text (Lang : U8; Out_Buf : System.Address; Cap : U32) return U32 is
      EN : constant String := "Quartermaster" & ASCII.LF & "1. Heal: 10 Crowns" & ASCII.LF
        & "2. Restore mana: 10 Crowns" & ASCII.LF & "3. Rune: 25 Crowns (ARPG)" & ASCII.LF & "4. Equipment: 20 Crowns";
      DE : constant String := "Quartiermeister" & ASCII.LF & "1. Heilung: 10 Kronen" & ASCII.LF
        & "2. Mana auffüllen: 10 Kronen" & ASCII.LF & "3. Rune: 25 Kronen (ARPG)" & ASCII.LF & "4. Ausrüstung: 20 Kronen";
   begin
      if C_Is_Merchant_Open = 0 then return Copy_Buf_To_C ("", 0, Out_Buf, Cap); end if;
      if Lang = 1 then return Copy_Buf_To_C (DE, DE'Length, Out_Buf, Cap); end if;
      return Copy_Buf_To_C (EN, EN'Length, Out_Buf, Cap);
   end C_Get_Merchant_Text;

   function C_Buy_Merchant_Item (Slot_Idx : U8) return C_Bool is
      Cost : U32;
      E : Entity_Record;
      Ok : Boolean;
      Item : Item_Instance;
      IW, IH : U16;
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address or else Slot_Idx > 3 then
         return C_Bool'(False);
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
      begin
         Cost := (case Slot_Idx is when 0 | 1 => 10, when 2 => 25, when others => 20);
         if not S.Merchant_Open or else S.Gear.Crowns < Cost then return C_Bool'(False); end if;
         Get_Entity (Player_Ent, E, Ok);
         if not Ok then return C_Bool'(False); end if;
         case Slot_Idx is
            when 0 =>
               if E.Hp >= E.Max_Hp then return C_Bool'(False); end if;
               Push_Fx (S, E.X_Px, E.Y_Px, E.Max_Hp - E.Hp, Kind => 3);
               E.Hp := E.Max_Hp;
               Enqueue_Audio (Ctx, Sfx_Heal_Id, 200, 0, 0);
            when 1 =>
               if E.Mana >= E.Max_Mana then return C_Bool'(False); end if;
               E.Mana := E.Max_Mana;
            when 2 =>
               if S.Campaign.Ruleset /= ARPG_D2 or else S.Gear.Runes_Count (1) = U16'Last then
                  return C_Bool'(False);
               end if;
               S.Gear.Runes_Count (1) := S.Gear.Runes_Count (1) + 1;
            when others =>
               if not Has_Pak_Cache or else Pak_Header_Cache.Items_Count = 0 then
                  return C_Bool'(False);
               end if;
               Item := Roll_Item (0, S.Rng_Seed, S.Campaign.Ruleset);
               Item_Box (Ctx, Item.Base_Id, IW, IH);
               Add_To_Backpack (S.Gear, Item, IW, IH, Ok);
               if not Ok then return C_Bool'(False); end if;
         end case;
         S.Gear.Crowns := S.Gear.Crowns - Cost;
         S.Rng_Seed := S.Rng_Seed + 17;
         Set_Entity (Player_Ent, E, Ok);
         Set_Status (S, "Purchase complete", "Kauf abgeschlossen");
         Touch_Hud (S);
      end;
      return C_Bool'(True);
   end C_Buy_Merchant_Item;

   function C_Is_Merchant_Open return U8 is
   begin
      if Save_Ptr = Null_Address then return 0; end if;
      declare S : Save_World_Record with Address => Save_Ptr, Import => True; begin
         return (if S.Merchant_Open then 1 else 0);
      end;
   end C_Is_Merchant_Open;

   procedure C_Close_Merchant is
   begin
      Active_Merchant_Slot := Invalid_Idx_U16;
      if Save_Ptr = Null_Address then return; end if;
      declare S : Save_World_Record with Address => Save_Ptr, Import => True; begin
         if S.Merchant_Open then S.Merchant_Open := False; Touch_Hud (S); end if;
      end;
   end C_Close_Merchant;

   type Merchant_Item_Snap is record
      Base_Id, Inv_W, Inv_H, Tint_Rgb565 : U16 := 0;
      Inv_Pox_Asset_Id, Name_Str_Id : U32 := 0;
      Rarity, Slot_Or_X, Grid_Y, Flags : U8 := 0;
   end record with Convention => C, Size => 160;

   function C_Get_Merchant_Items (Out_Arr, Out_Prices : System.Address; Cap : U32) return U32 is
      Count : constant U32 := U32'Min (Cap, U32 (Merchant_Count));
      IR : Item_Record;
      Ok : Boolean;
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address or else Out_Arr = Null_Address then return 0; end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
      begin
         if not S.Merchant_Open then return 0; end if;
         for I in 1 .. Natural (Count) loop
            declare
               Idx : constant Natural := I - 1;
               It : constant Item_Instance := Merchant_Stock (Idx);
               R : constant Rarity_Kind := Get_Rarity (It);
               Snap : Merchant_Item_Snap with Address => Out_Arr + Storage_Offset (Idx * 20), Import => True;
               Val : I32 := 1;
            begin
               Ok := False;
               if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address then
                  Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (It.Base_Id), IR, Ok);
               end if;
               Snap := (Base_Id => It.Base_Id, Inv_W => (if Ok then U16'Max (1, IR.Inv_W) else 1),
                        Inv_H => (if Ok then U16'Max (1, IR.Inv_H) else 1),
                        Tint_Rgb565 => SoA.Affixes.Rarity_Tint_Rgb565 (R, Is_Ethereal (It), False, False),
                        Inv_Pox_Asset_Id => (if Ok then IR.Inv_Pox_Asset_Id else Invalid_Asset_Id),
                        Name_Str_Id => (if Ok then IR.Name_Str_Id else 0), Rarity => U8 (Rarity_Kind'Pos (R)),
                        Slot_Or_X => U8 (Idx mod 10), Grid_Y => U8 (Idx / 10),
                        Flags => (if Is_Ethereal (It) then 2 else 0) or (if Is_Charm (It) then 8 else 0));
               if Ok then Val := I32 (IR.Value); end if;
               if Out_Prices /= Null_Address then
                  declare Price : U32 with Address => Out_Prices + Storage_Offset (Idx * 4), Import => True; begin
                     Price := Calc_Buy_Price (Val, R, S.Campaign.Ruleset, S.Combat.Charm);
                  end;
               end if;
            end;
         end loop;
      end;
      return Count;
   end C_Get_Merchant_Items;

   function Resolve_Backpack_Slot (S : Save_World_Record; Active_Idx : U8) return Natural is
      Seen : Natural := 0;
   begin
      for I in S.Gear.Backpack'Range loop
         if S.Gear.Backpack_Used (I) then
            if Seen = Natural (Active_Idx) then return I; end if;
            Seen := Seen + 1;
         end if;
      end loop;
      return Max_Backpack_Items;
   end Resolve_Backpack_Slot;

   function C_Get_Backpack_Sell_Price (Bp_Idx : U8) return U32 is
      IR : Item_Record;
      Ok : Boolean := False;
      Val : I32 := 1;
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then return 0; end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         Idx : constant Natural := Resolve_Backpack_Slot (S, Bp_Idx);
      begin
         if not S.Merchant_Open or else Idx not in S.Gear.Backpack'Range or else not S.Gear.Backpack_Used (Idx) then return 0; end if;
         if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address then
            Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (S.Gear.Backpack (Idx).Base_Id), IR, Ok);
         end if;
         if Ok then Val := I32 (IR.Value); end if;
         return Calc_Sell_Price (Val, Get_Rarity (S.Gear.Backpack (Idx)), S.Campaign.Ruleset, S.Combat.Charm);
      end;
   end C_Get_Backpack_Sell_Price;

   function C_Merchant_Buy_Idx (Merch_Idx : U8) return C_Bool is
      IR : Item_Record;
      Ok : Boolean := False;
      Val : I32 := 1;
      W, H : U16;
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then return C_Bool'(False); end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         Idx : constant Natural := Natural (Merch_Idx);
      begin
         if not S.Merchant_Open or else Active_Cache_Idx >= Max_Merchant_Caches or else Merch_Idx >= Merchant_Count then return C_Bool'(False); end if;
         if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address then
            Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (Merchant_Stock (Idx).Base_Id), IR, Ok);
         end if;
         if Ok then Val := I32 (IR.Value); end if;
         declare
            Price : constant U32 := Calc_Buy_Price (Val, Get_Rarity (Merchant_Stock (Idx)), S.Campaign.Ruleset, S.Combat.Charm);
         begin
            if S.Gear.Crowns < Price then return C_Bool'(False); end if;
            Item_Box (Ctx, Merchant_Stock (Idx).Base_Id, W, H);
            Add_To_Backpack (S.Gear, Merchant_Stock (Idx), W, H, Ok);
            if not Ok then return C_Bool'(False); end if;
            S.Gear.Crowns := S.Gear.Crowns - Price;
         end;
         for I in Idx + 1 .. Natural (Merchant_Count) - 1 loop
            Merchant_Stock (I - 1) := Merchant_Stock (I);
         end loop;
         Merchant_Count := Merchant_Count - 1;
         Merchant_Stock (Natural (Merchant_Count)) := (others => <>);
         Sync_Merchant_Cache (S);
         Touch_Hud (S);
      end;
      return C_Bool'(True);
   end C_Merchant_Buy_Idx;

   function C_Merchant_Sell_Backpack (Bp_Idx : U8) return C_Bool is
      Price : U32;
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then return C_Bool'(False); end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         Idx : constant Natural := Resolve_Backpack_Slot (S, Bp_Idx);
      begin
         if not S.Merchant_Open or else Active_Cache_Idx >= Max_Merchant_Caches or else Idx not in S.Gear.Backpack'Range or else not S.Gear.Backpack_Used (Idx) then return C_Bool'(False); end if;
         if Merchant_Count >= Max_Merchant_Stock then
            Set_Status (S, "Merchant stock full (32/32)", "Händlerlager voll (32/32)");
            return C_Bool'(False);
         end if;
         Price := C_Get_Backpack_Sell_Price (Bp_Idx);
         Merchant_Stock (Natural (Merchant_Count)) := S.Gear.Backpack (Idx);
         Merchant_Count := Merchant_Count + 1;
         Sync_Merchant_Cache (S);
         Remove_From_Backpack (S.Gear, Idx);
         S.Gear.Crowns := (if Price > U32'Last - S.Gear.Crowns then U32'Last else S.Gear.Crowns + Price);
         Touch_Hud (S);
      end;
      return C_Bool'(True);
   end C_Merchant_Sell_Backpack;

   function C_Is_Trainer_Open return C_Bool is
     (C_Bool (Trainer_Open));

   procedure C_Close_Trainer is
   begin
      Trainer_Open := False;
   end C_Close_Trainer;

   function C_Get_Door_Mask return U64 is
   begin
      if Save_Ptr = Null_Address then return 0; end if;
      declare S : Save_World_Record with Address => Save_Ptr, Import => True; begin
         return S.Door_Open_Mask;
      end;
   end C_Get_Door_Mask;

   procedure C_Get_State (Out_Ptr : System.Address) is
      P_Rec : Entity_Record;
      Ok    : Boolean;
      Bp    : U16 := 0;
      Rel   : U16 := 0;
      Vlt   : U16 := 0;
      Rtot  : U32 := 0;
      ST    : SoA_Core_State_C;
   begin
      if Out_Ptr = System.Null_Address or else Save_Ptr = System.Null_Address then
         return;
      end if;
      declare
         S   : Save_World_Record with Address => Save_Ptr, Import => True;
         Dst : SoA_Core_State_C  with Address => Out_Ptr, Import => True;
      begin
         Get_Entity (Player_Ent, P_Rec, Ok);
         if not Ok then P_Rec := (others => <>); end if;
         for I in 0 .. Max_Backpack_Items - 1 loop
            if S.Gear.Backpack_Used (I) then Bp := Bp + 1; end if;
         end loop;
         for I in 0 .. Max_Reliquary - 1 loop
            if S.Gear.Reliquary_Used (I) then Rel := Rel + 1; end if;
         end loop;
         for I in 0 .. Max_Vault_Items - 1 loop
            if Vault_Slot_Used (U16 (I)) then Vlt := Vlt + 1; end if;
         end loop;
         for R in 1 .. 24 loop
            Rtot := Rtot + U32 (S.Gear.Runes_Count (R));
         end loop;

         ST.Player_X := P_Rec.X_Px;
         ST.Player_Y := P_Rec.Y_Px;
         ST.Target_X := P_Rec.Target_X;
         ST.Target_Y := P_Rec.Target_Y;
         ST.Hp := P_Rec.Hp;
         ST.Max_Hp := S.Combat.Max_Hp;
         ST.Mana := P_Rec.Mana;
         ST.Max_Mana := S.Combat.Max_Mana;
         ST.Crowns := S.Gear.Crowns;
         ST.Training_Pts := S.Campaign.Training_Pts;
         ST.Atk_Rec := S.Combat.Breakpoints.Attack_Recovery_Ticks;
         ST.Hit_Rec := S.Combat.Breakpoints.Hit_Recovery_Ticks;
         ST.Cast_Rec := S.Combat.Breakpoints.Cast_Recovery_Ticks;
         ST.Restr := S.Combat.Breakpoints.Restriction_Total;
         ST.Atk_Next := S.Combat.Breakpoints.Attack_Speed_Next;
         ST.Hit_Next := S.Combat.Breakpoints.Hit_Recovery_Next;
         ST.Cast_Next := S.Combat.Breakpoints.Cast_Speed_Next;
         ST.Attack_Bonus := S.Combat.Attack_Bonus;
         ST.Defense := S.Combat.Defense;
         ST.Str_Val := S.Combat.Strength;
         ST.Coord_Val := S.Combat.Coordination;
         ST.Const_Val := S.Combat.Constitution;
         ST.Perc_Val := S.Combat.Perception;
         ST.Charm_Val := S.Combat.Charm;
         ST.Myst_Val := S.Combat.Mysticism;
         ST.Combat_Val := S.Combat.Combat;
         ST.Stealth_Val := S.Combat.Stealth;
         ST.Cur_Map_Idx := S.Cur_Map_Idx;
         ST.Lvl_Asset_Id := S.Cur_Lvl_Asset;
         ST.Cur_Map_Name_Str := S.Cur_Map_Name_Str;
         ST.Map_Width := S.Cur_Map_W;
         ST.Map_Height := S.Cur_Map_H;
         ST.Chapter_Id := S.Campaign.Chapter_Id;
         ST.Queued_Order_X := U16 (I32'Max (0, I32'Min (65535, P_Rec.Queued_Order_X)));
         ST.Queued_Order_Y := U16 (I32'Max (0, I32'Min (65535, P_Rec.Queued_Order_Y)));
         ST.Player_Frame := P_Rec.Frame_Idx;
         ST.Player_Tint := P_Rec.Tint_Rgb565;
         ST.Overrun_Map_Idx := S.Campaign.Overrun_Sector_Map;
         ST.Recovery_Count := S.Campaign.Recovery_Count;
         ST.Backpack_Count := Bp;
         ST.Reliquary_Count := Rel;
         ST.Vault_Used_Count := Vlt;
         ST.Screen_Mode := S.Screen_Mode;
         ST.Lang := U8 (Lang_Kind'Pos (S.Campaign.Language));
         ST.Ruleset := U8 (Ruleset_Mode'Pos (S.Campaign.Ruleset));
         ST.Difficulty := U8 (Difficulty_Tier'Pos (S.Campaign.Difficulty));
         ST.Hero_Class := S.Campaign.Hero_Class;
         ST.Rig_Kind_Val := U8 (Rig_Kind'Pos (S.Campaign.Rig_Override));
         ST.Paused := (if S.Paused then 1 else 0);
         ST.Queued_Order_Valid := (if P_Rec.Queued_Order_Valid then 1 else 0);
         ST.Weapon_Swapped := (if S.Gear.Using_Alt_Set then 1 else 0);
         ST.Doctrine := U8 (Companion_Doctrine'Pos (S.Doctrine));
         ST.Stealth_Sync := (if S.Stealth_Sync then 1 else 0);
         ST.Combat_On := (if S.Combat_On then 1 else 0);
         ST.Stun_Ticks := U8 (I32'Min (255, P_Rec.Recovery_Ticks));
         ST.Buffered_Action := (if P_Rec.Buffered_Input /= 0 then 1 else 0);
         ST.Player_Facing := P_Rec.Facing;
         ST.Cnv_Active := (if Cnv_State.Active then 1 else 0);
         ST.Cnv_Choices := Cnv_State.Choice_Count;
         ST.Ward_Sigils := S.Campaign.Ward_Sigils;
         ST.Active_Uber := U8 (Uber_Kind'Pos (S.Campaign.Active_Uber));
         ST.In_Chronicle := (if S.Campaign.In_Chronicle then 1 else 0);
         ST.Imprison_Trauma := (if S.Campaign.Imprisonment_Trauma then 1 else 0);
         ST.Oathword_Id := (if S.Has_Oathword then Get_Oathword_Id (S.Oathword_Item) else 0);
         ST.Oath_Sockets := (if S.Has_Oathword then Get_Socket_Count (S.Oathword_Item) else 0);
         ST.Trophies := U8 (U16'Min (255, S.Gear.Monster_Trophies));
         ST.Runes_Total := U8 (U32'Min (Rtot, U32 (U8'Last)));
         ST.Shadow_Active := (if S.Shadow_Ticks > 0 or else S.Combat.Grants_Shadow then 1 else 0);
         ST.Flame_Thorns := (if S.Combat.Grants_Flame_Thorns then 1 else 0);
         ST.Pad0 := S.Active_Charm_Mask;
         Dst := ST;
      end;
   end C_Get_State;

   function C_Get_Entities (Out_Arr : System.Address; Cap : U32) return U32 is
   begin
      return C_Get_Entities_With_Ids (Out_Arr, System.Null_Address, Cap);
   end C_Get_Entities;

   function C_Get_Entities_With_Ids
     (Out_Arr : System.Address;
      Out_Ids : System.Address;
      Cap     : U32) return U32
   is
      Count     : U32 := 0;
      Cur_W, Cur_H : U16 := 0;
      H         : Entity_Handle;
      Rec       : Entity_Record;
      Ok        : Boolean;
      Show_Comp : Boolean := False;
   begin
      if Out_Arr = System.Null_Address or else Cap = 0 then return 0; end if;
      if Save_Ptr /= System.Null_Address then
         declare
            S : Save_World_Record with Address => Save_Ptr, Import => True;
         begin
            Show_Comp := S.Campaign.Ruleset = ARPG_D2 or else S.Party_Joined;
            Cur_W := S.Cur_Map_W;
            Cur_H := S.Cur_Map_H;
         end;
      end if;
      declare
         type Snap_Arr is array (0 .. 511) of SoA_Entity_Snap_C;
         type Ids_Arr is array (0 .. 511) of U32;
         Dst : Snap_Arr with Address => Out_Arr, Import => True;
      begin
         for Slot in 0 .. Max_Entities - 1 loop
            exit when Count >= Cap or else Count >= 512;
            if Slot_Is_Valid (U16 (Slot)) then
               H := Slot_Handle (U16 (Slot));
               if H.Idx /= Player_Ent.Idx then
                  Get_Entity (H, Rec, Ok);
                  if Ok and then Rec.Active and then (H /= Companion_Ent or else Show_Comp) then
                     declare
                        Vis_Ok : Boolean := True;
                     begin
                        if Cur_W > 0 and then Cur_H > 0 and then SoA.Arenas.Level_Addr /= System.Null_Address then
                           declare
                              Fog : constant U8 := SoA.Pathfinding.Get_Fog_Cell
                                (Rec.X_Px, Rec.Y_Px, Cur_W, Cur_H,
                                 SoA.Arenas.Arena_Subptr (SoA.Arenas.Level_Addr, SoA.Arenas.Level_Fog_Off),
                                 SoA.Arenas.Level_Fog_Cap);
                           begin
                              if Rec.Kind = Kind_Enemy or else Rec.Kind = Kind_Npc then
                                 Vis_Ok := (Rec.Hp > 0 and then Fog = 2) or else (Rec.Hp <= 0 and then Fog >= 1);
                              elsif Rec.Kind = Kind_Item then
                                 Vis_Ok := Fog = 2;
                              else
                                 Vis_Ok := Fog >= 1;
                              end if;
                           end;
                        end if;
                        if Vis_Ok then
                           Dst (Integer (Count)) :=
                             (X => Rec.X_Px, Y => Rec.Y_Px, Hp => Rec.Hp, Max_Hp => Rec.Max_Hp,
                              Asset_Id => Rec.Pox_Asset_Id, Frame_Idx => Rec.Frame_Idx,
                              Tint_Rgb565 => Rec.Tint_Rgb565, Cnv_Id => Rec.Cnv_Id,
                              Kind => U8 (Entity_Kind'Pos (Rec.Kind)), Facing => Rec.Facing,
                              Is_Champion => (if Rec.Is_Champion then 1 else 0),
                              Champ_Trait => U8 (Champion_Mod'Pos (Rec.Champ_Trait)),
                              Doctrine => U8 (Companion_Doctrine'Pos (Rec.Doctrine)),
                              Alert_Ticks => U8 (U16'Min (255, Rec.Alert_Cone_Ticks)));
                           if Out_Ids /= System.Null_Address then
                              declare
                                 Ids_Dst : Ids_Arr with Address => Out_Ids, Import => True;
                              begin
                                 Ids_Dst (Integer (Count)) := Shift_Left (U32 (H.Gen), 16) or U32 (H.Idx);
                              end;
                           end if;
                           Count := Count + 1;
                        end if;
                     end;
                  end if;
               end if;
            end if;
         end loop;
      end;
      return Count;
   end C_Get_Entities_With_Ids;

   function C_Get_Entity_Name_Id (Entity_Id : U32) return U32 is
      H : constant Entity_Handle :=
        (Idx => U16 (Entity_Id and 16#FFFF#), Gen => U16 (Shift_Right (Entity_Id, 16) and 16#FFFF#));
      Rec : Entity_Record;
      Ok : Boolean;
   begin
      Get_Entity (H, Rec, Ok);
      return (if Ok then Rec.Name_Str_Id else 0);
   end C_Get_Entity_Name_Id;

   function C_Get_Cnv_Texts
     (Lang        : U8;
      Say_Buf     : System.Address;
      Say_Cap     : U32;
      Choices_Buf : System.Address;
      C_Stride    : U32;
      Max_Choices : U32;
      Out_Cnt     : System.Address) return U32
   is
      L       : constant Lang_Kind := (if Lang = 1 then Lang_DE else Lang_EN);
      S_Buf   : String (1 .. 512) := (others => ' ');
      S_Len   : Natural := 0;
      C_Buf   : String (1 .. 256) := (others => ' ');
      C_Len   : Natural := 0;
      Dummy_U : U32 := 0;
      Cnt     : U32 := 0;
   begin
      if Out_Cnt /= System.Null_Address then
         declare OC : U32 with Address => Out_Cnt, Import => True; begin OC := 0; end;
      end if;
      if not Cnv_State.Active or else Last_Ctx_Addr = System.Null_Address or else not Has_Pak_Cache then
         return 0;
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
      begin
         Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Cnv_State.Say_Str_Id, L, S_Buf, S_Len);
         if Cnv_Speaker_Name_Id /= 0 then
            declare
               N_Buf : String (1 .. 64) := (others => ' ');
               N_Len : Natural := 0;
            begin
               Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache,
                            Cnv_Speaker_Name_Id, L, N_Buf, N_Len);
               if N_Len > 0 and then S_Len > 0 then
                  declare
                     Full_Buf : String (1 .. 580) := (others => ' ');
                     K : constant Natural := Natural'Min (N_Len, 64);
                     M : constant Natural := Natural'Min (S_Len, 512);
                  begin
                     Full_Buf (1 .. K) := N_Buf (1 .. K);
                     Full_Buf (K + 1 .. K + 3) := ":  ";
                     Full_Buf (K + 4 .. K + 3 + M) := S_Buf (1 .. M);
                     Dummy_U := Copy_Buf_To_C (Full_Buf, K + 3 + M, Say_Buf, Say_Cap);
                  end;
               else
                  Dummy_U := Copy_Buf_To_C (S_Buf, S_Len, Say_Buf, Say_Cap);
               end if;
            end;
         else
            Dummy_U := Copy_Buf_To_C (S_Buf, S_Len, Say_Buf, Say_Cap);
         end if;
         if Choices_Buf /= System.Null_Address and then C_Stride > 0 then
            Cnt := U32'Min (U32 (Cnv_State.Choice_Count), Max_Choices);
            Cnt := U32'Min (Cnt, U32 (SoA.Cnv_VM.Max_Choices));
            Cnt := U32'Min (Cnt, U32'Last / C_Stride);
         end if;
         if Out_Cnt /= System.Null_Address then
            declare OC : U32 with Address => Out_Cnt, Import => True; begin OC := Cnt; end;
         end if;
         if Cnt > 0 then
            for I in 0 .. Natural (Cnt) - 1 loop
               C_Buf := (others => ' ');
               C_Len := 0;
               Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Cnv_State.Choice_Text_Ids (I), L, C_Buf, C_Len);
               declare Tmp : U32; pragma Unreferenced (Tmp); begin
                  Tmp := Copy_Buf_To_C (C_Buf, C_Len, Choices_Buf + Storage_Offset (U32 (I) * C_Stride), C_Stride);
               end;
            end loop;
         end if;
         return Dummy_U;
      end;
   end C_Get_Cnv_Texts;

   procedure C_Set_Screen (Screen : U8) is
   begin
      if Save_Ptr /= System.Null_Address then
         declare
            S : Save_World_Record with Address => Save_Ptr, Import => True;
         begin
            S.Screen_Mode := Screen;
            if Screen /= 2 then
               Direct_Move_Accum := 0;
               Pending_Quick_Heal := False;
            end if;
            Touch_Hud (S);
         end;
      end if;
   end C_Set_Screen;

   function C_Toggle_Combat return C_Bool is
      Rec   : Entity_Record;
      Has_P : Boolean;
   begin
      if Save_Ptr /= Null_Address and then Last_Ctx_Addr /= Null_Address then
         declare
            Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
            S   : Save_World_Record  with Address => Save_Ptr, Import => True;
         begin
            if S.Screen_Mode = 2 then
               Get_Entity (Player_Ent, Rec, Has_P);
               if (not Has_P)
                 or else (Rec.Recovery_Ticks = 0 and then Rec.CC_Ticks = 0)
               then
                  S.Combat_On := not S.Combat_On;
                  Refresh_Hero_Stats (Ctx, S);
                  Touch_Hud (S);
                  return C_Bool'(True);
               end if;
            end if;
         end;
      end if;
      return C_Bool'(False);
   end C_Toggle_Combat;

   procedure C_Start_New_Game
     (Hero_Class : U8;
      Ruleset    : U8;
      Difficulty : U8;
      Lang       : U8)
   is
      L       : constant Lang_Kind := (if Lang = 1 then Lang_DE else Lang_EN);
      R       : constant Ruleset_Mode := (if Ruleset = 1 then ARPG_D2 else Classic_Purist);
      D       : constant Difficulty_Tier := (case Difficulty is when 1 => Blood_Siege, when 2 => Doom_Of_Avalon, when others => Siege);
      Start_M : U32 := 0;
      Found_M : Boolean;
      P0      : Entity_Record;
   begin
      Hp_Regen_Acc := 0;
      Mana_Regen_Acc := 0;
      if Save_Ptr = System.Null_Address or else Last_Ctx_Addr = System.Null_Address then return; end if;
      Forget_Ticks := (others => 0);
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
      begin
         Init_Campaign (S.Campaign, L, 1, R, D);
         S.Campaign.Hero_Class := (if Hero_Class <= 2 then Hero_Class else 0);
         S.Campaign.Training_Pts := 10;
         Init_Hero_Gear (S.Gear);
         S.Arpg_Starter_Granted := (R = ARPG_D2);
         if R = ARPG_D2 then
            S.Gear.Crowns := 150;
            S.Gear.Runes_Count (1) := 3;
            S.Gear.Runes_Count (16) := 1;
            S.Gear.Runes_Count (4) := 1;
            S.Gear.Runes_Count (6) := 1;
            S.Gear.Monster_Trophies := 2;
         else
            S.Gear.Crowns := 5;
         end if;
         Equip_Starter_Gear (Ctx, S);
         S.Paused := False;
         S.Combat_On := False;
         S.Party_Joined := False;
         S.Has_Oathword := False;
         S.Active_Charm_Mask := 0;
         S.Screen_Mode := 2;
         S.Active_Quest_Count := 0;
         S.Active_Quests := (others => 0);
         S.Adventure_Count := 0;
         S.Adventure_Log := (others => 0);
         S.Title_Bits := (others => 0);
         S.Spell_Cd := (others => 0);
         S.Spell_Cd_30 := (others => 0);
         S.Merchant_Caches := (others => <>);
         Active_Cache_Idx := Max_Merchant_Caches;
         Merchant_Count := 0;
         Merchant_Stock := (others => <>);
         S.Merchant_Open := False;
         for I in Summon_Ticks'Range loop
            if Summon_Slots (I) /= Invalid_Idx_U16 then
               Free_Entity ((Summon_Slots (I), Summon_Gens (I)));
            end if;
         end loop;
         Summon_Ticks := (others => 0);
         Summon_Slots := (others => Invalid_Idx_U16);
         Pending_Autosave := False;
         Pending_Closing_Movie := False;
         Trainer_Open := False;
         S.Learned_Spells_Mask := SoA.Spells.Starter_Spells_Mask;
         S.Buff_Ticks := (others => 0);
         S.Death_Screen_Id := 0;
         S.Max_Party_Size := 3;
         S.Hero_Frozen := False;
         S.Fade_Ticks := 0;
         S.Proj_Cd := 0;
         S.Shadow_Ticks := 0;
         S.Direct_Move_X := 0; S.Direct_Move_Y := 0;
         S.Fx_Head := 0; S.Fx_Count := 0;
         if Has_Pak_Cache and then Ctx.Pak_Base /= System.Null_Address then
            Find_Map_By_Hash (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Fnv1a64_CI ("okeepl2"), Start_M, Found_M);
            if not Found_M then Start_M := 0; end if;
         end if;
         P0 := (others => <>);
         Apply_Class_Base_Stats (P0.Base_Stats, S.Campaign.Hero_Class);
         S.Hero_Base := P0.Base_Stats; S.Has_Hero_Base := True;
         Recalculate_Stats (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, P0, S.Gear, S.Combat_On, S.Combat);
         Load_Map_Internal (Ctx, S, Start_M);
         Set_Status (S, "Chapter 1: Outer Keep Level 2", "Kapitel 1: Äußere Burg Ebene 2");
         Touch_Hud (S);
      end;
   end C_Start_New_Game;

   function Utf8_Char_Bytes (Buf : String; Pos, Limit : Natural) return Natural is
      Lead, Count : Natural;
   begin
      if Pos not in Buf'Range or else Pos > Limit then return 0; end if;
      Lead := Character'Pos (Buf (Pos));
      case Lead is
         when 1 .. 16#7F# => return 1;
         when 16#C2# .. 16#DF# => Count := 2;
         when 16#E0# .. 16#EF# => Count := 3;
         when 16#F0# .. 16#F4# => Count := 4;
         when others => return 0;
      end case;
      if Count - 1 > Natural'Min (Limit, Buf'Last) - Pos then return 0; end if;
      for I in 1 .. Count - 1 loop
         if Character'Pos (Buf (Pos + I)) not in 16#80# .. 16#BF# then return 0; end if;
      end loop;
      declare
         Second : constant Natural := Character'Pos (Buf (Pos + 1));
      begin
         if (Lead = 16#E0# and then Second < 16#A0#)
           or else (Lead = 16#ED# and then Second > 16#9F#)
           or else (Lead = 16#F0# and then Second < 16#90#)
           or else (Lead = 16#F4# and then Second > 16#8F#)
         then
            return 0;
         end if;
      end;
      return Count;
   end Utf8_Char_Bytes;

   function Valid_Utf8_Prefix_Len (Buf : String; Raw_Len : Natural) return U8 is
      Limit : constant Natural := Buf'First - 1 + Natural'Min (Buf'Length, Raw_Len);
      Pos : Natural := Buf'First;
      Count : Natural;
   begin
      while Pos <= Limit loop
         Count := Utf8_Char_Bytes (Buf, Pos, Limit);
         exit when Count = 0;
         Pos := Pos + Count;
      end loop;
      return U8 (Pos - Buf'First);
   end Valid_Utf8_Prefix_Len;

   procedure C_Set_Hero_Appearance
     (Shirt_Color, Pants_Color, Hair_Color, Hair_Style, Beard : U8;
      Name_Ptr : System.Address)
   is
   begin
      if Save_Ptr = Null_Address then return; end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         Name : String (1 .. 24) := (others => ' ');
         Raw_Len : Natural := 0;
         Len : U8;
         Has_Name : Boolean := False;
      begin
         S.Hero_Shirt_Color := U8'Min (Shirt_Color, 5);
         S.Hero_Pants_Color := U8'Min (Pants_Color, 5);
         S.Hero_Hair_Color := U8'Min (Hair_Color, 3);
         S.Hero_Hair_Style := U8'Min (Hair_Style, 3);
         S.Hero_Beard := U8'Min (Beard, 1);
         if Name_Ptr /= Null_Address then
            for I in 0 .. Name'Length - 1 loop
               declare
                  Byte : U8 with Address => Name_Ptr + Storage_Offset (I), Import => True;
               begin
                  exit when Byte = 0;
                  Name (I + 1) := Character'Val (Byte);
                  Raw_Len := I + 1;
               end;
            end loop;
            Len := Valid_Utf8_Prefix_Len (Name, Raw_Len);
            Name (Natural (Len) + 1 .. Name'Last) := (others => ' ');
            for I in 1 .. Natural (Len) loop
               Has_Name := Has_Name or else Name (I) /= ' ';
            end loop;
            S.Hero_Name := Name;
            S.Hero_Name_Len := (if Has_Name then Len else 0);
         end if;
         Touch_Hud (S);
      end;
   end C_Set_Hero_Appearance;

   procedure C_Get_Hero_Appearance
     (Out_Shirt, Out_Pants, Out_Hair_Color, Out_Hair_Style, Out_Beard, Out_Name : System.Address;
      Name_Cap : U32)
   is
      procedure Write_Byte (Dst : System.Address; Val : U8) is
      begin
         if Dst /= Null_Address then
            declare
               Byte : U8 with Address => Dst, Import => True;
            begin
               Byte := Val;
            end;
         end if;
      end Write_Byte;
   begin
      if Save_Ptr = Null_Address then return; end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         Write_Byte (Out_Shirt, U8'Min (S.Hero_Shirt_Color, 5));
         Write_Byte (Out_Pants, U8'Min (S.Hero_Pants_Color, 5));
         Write_Byte (Out_Hair_Color, U8'Min (S.Hero_Hair_Color, 3));
         Write_Byte (Out_Hair_Style, U8'Min (S.Hero_Hair_Style, 3));
         Write_Byte (Out_Beard, U8'Min (S.Hero_Beard, 1));
         if Out_Name /= Null_Address and then Name_Cap > 0 then
            declare
               Len : constant U32 := U32'Min (U32 (S.Hero_Name_Len), S.Hero_Name'Length);
               N : constant Natural :=
                 Natural (Valid_Utf8_Prefix_Len (S.Hero_Name, Natural (U32'Min (Len, Name_Cap - 1))));
               Dst : Storage_Array (0 .. Storage_Offset (N))
                 with Address => Out_Name, Import => True;
            begin
               for I in 0 .. N - 1 loop
                  Dst (Storage_Offset (I)) := Storage_Element (Character'Pos (S.Hero_Name (I + 1)));
               end loop;
               Dst (Storage_Offset (N)) := 0;
            end;
         end if;
      end;
   end C_Get_Hero_Appearance;

   function Clamp_Active_Spell (Spell_Idx : U8) return U8 is
     (U8'Max (1, U8'Min (Spell_Idx, 30)));

   procedure C_Set_Active_Spell (Spell_Idx : U8) is
   begin
      if Save_Ptr = Null_Address then return; end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         S.Active_Spell := Clamp_Active_Spell (Spell_Idx);
      end;
   end C_Set_Active_Spell;

   function C_Get_Active_Spell return U8 is
   begin
      if Save_Ptr = Null_Address then return 1; end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         return Clamp_Active_Spell (S.Active_Spell);
      end;
   end C_Get_Active_Spell;

   procedure C_Set_Lang (Lang : U8) is
   begin
      if Save_Ptr /= System.Null_Address then
         declare S : Save_World_Record with Address => Save_Ptr, Import => True; begin
            S.Campaign.Language := (if Lang = 1 then Lang_DE else Lang_EN);
            Touch_Hud (S);
         end;
      end if;
   end C_Set_Lang;

   procedure C_Set_Ruleset (Ruleset : U8) is
   begin
      if Save_Ptr /= System.Null_Address and then Last_Ctx_Addr /= System.Null_Address then
         declare
            Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
            S   : Save_World_Record  with Address => Save_Ptr, Import => True;
         begin
            if S.Campaign.Ruleset = (if Ruleset = 1 then ARPG_D2 else Classic_Purist)
              and then (S.Campaign.Ruleset /= ARPG_D2 or else S.Arpg_Starter_Granted)
            then
               return;
            end if;
            S.Campaign.Ruleset := (if Ruleset = 1 then ARPG_D2 else Classic_Purist);
            if S.Campaign.Ruleset = ARPG_D2 and then not S.Arpg_Starter_Granted then
               S.Gear.Crowns := U32'Max (S.Gear.Crowns, 150);
               S.Gear.Runes_Count (1) := U16'Max (S.Gear.Runes_Count (1), 3);
               S.Gear.Runes_Count (16) := U16'Max (S.Gear.Runes_Count (16), 1);
               S.Gear.Runes_Count (4) := U16'Max (S.Gear.Runes_Count (4), 1);
               S.Gear.Runes_Count (6) := U16'Max (S.Gear.Runes_Count (6), 1);
               S.Gear.Monster_Trophies := U16'Max (S.Gear.Monster_Trophies, 2);
               S.Arpg_Starter_Granted := True;
            end if;
            if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address then
               Load_Map_Internal (Ctx, S, S.Cur_Map_Idx);
            end if;
            Set_Status (S, "Ruleset Updated", "Regelwerk aktualisiert");
            Touch_Hud (S);
         end;
      end if;
   end C_Set_Ruleset;

   procedure C_Set_Difficulty (Diff : U8) is
   begin
      if Save_Ptr /= System.Null_Address then
         declare S : Save_World_Record with Address => Save_Ptr, Import => True; begin
            S.Campaign.Difficulty := (case Diff is when 1 => Blood_Siege, when 2 => Doom_Of_Avalon, when others => Siege);
            Touch_Hud (S);
         end;
      end if;
   end C_Set_Difficulty;

   procedure C_Move_Dir (DX : I8; DY : I8) is
      Hero : Entity_Record;
      Ok : Boolean;
   begin
      if Save_Ptr = Null_Address then return; end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         --  Releasing the stick stops at the current position immediately.
         if DX = 0 and then DY = 0
           and then (S.Direct_Move_X /= 0 or else S.Direct_Move_Y /= 0)
         then
            Direct_Move_Accum := 0;
            Get_Entity (Player_Ent, Hero, Ok);
            if Ok then
               Hero.Target_X := Hero.X_Px; Hero.Target_Y := Hero.Y_Px;
               Hero.Sub_X := 0; Hero.Sub_Y := 0;
               Set_Entity (Player_Ent, Hero, Ok);
            end if;
            S.Path_Len := 0; S.Path_Idx := 0;
         end if;
         S.Direct_Move_X := DX; S.Direct_Move_Y := DY;
      end;
   end C_Move_Dir;

   function C_Attack_Nearest return C_Bool is
      Search_Radius : constant := 360;
      Score_Penalty : constant := Search_Radius ** 2 + 1;
      Hero, E, Best_E : Entity_Record;
      H, Best_H : Entity_Handle;
      Ok, Spawned : Boolean;
      Best_Slot : U16 := Invalid_Idx_U16;
      Best_Score : Integer_64 := Integer_64'Last;
      Best_Has_Los : Boolean := False;
      Best_In_Cone : Boolean := False;
      Col_Addr, Los_Addr : System.Address;
      Col_Bytes, Los_Bytes : U64;
      Is_Mask16 : Boolean;
      Radius, FDmg, TCC : I32;
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
      begin
         if S.Screen_Mode /= 2 or else S.Paused or else S.Hero_Frozen then
            return C_Bool'(False);
         end if;
         Get_Entity (Player_Ent, Hero, Ok);
         if not Ok or else Hero.Hp <= 0 or else Hero.Recovery_Ticks > 0 or else Hero.CC_Ticks > 0 then
            return C_Bool'(False);
         end if;

         Get_Map_Masks (Ctx, S, Col_Addr, Col_Bytes, Los_Addr, Los_Bytes, Is_Mask16);
         Rebuild_Blockers (Ctx, S);
         Radius := (if Hero_Uses_Bow (Ctx, S) then 280 else Hero_Melee_Range (Ctx, S));
         for Slot in 0 .. Max_Entities - 1 loop
            if Slot_Is_Valid (U16 (Slot)) then
               H := Slot_Handle (U16 (Slot));
               Get_Entity (H, E, Ok);
               if Ok and then E.Kind = Kind_Enemy and then E.Hp > 0
                 and then Near (Hero.X_Px, Hero.Y_Px, E.X_Px, E.Y_Px, Search_Radius)
               then
                  declare
                     DX : constant Integer_64 := Integer_64 (E.X_Px) - Integer_64 (Hero.X_Px);
                     DY : constant Integer_64 := Integer_64 (E.Y_Px) - Integer_64 (Hero.Y_Px);
                     Aim_X : constant Integer_64 := (if S.Direct_Move_X /= 0 or else S.Direct_Move_Y /= 0
                       then Integer_64 (S.Direct_Move_X) else Integer_64 (Facing_X (Natural (Hero.Facing mod 8))));
                     Aim_Y : constant Integer_64 := (if S.Direct_Move_X /= 0 or else S.Direct_Move_Y /= 0
                       then Integer_64 (S.Direct_Move_Y) else Integer_64 (Facing_Y (Natural (Hero.Facing mod 8))));
                     In_Front : constant Boolean := DX * Aim_X + DY * Aim_Y > 0;
                     Has_Los : constant Boolean :=
                       Enemy_Target_Has_Los (S, Hero, E, Los_Addr, Los_Bytes, Is_Mask16);
                     In_Reach : constant Boolean :=
                       Near (Hero.X_Px, Hero.Y_Px, E.X_Px, E.Y_Px, Radius);
                     In_Cone : constant Boolean := Has_Los and then In_Forward_Cone (DX, DY, Aim_X, Aim_Y);
                     Tier : constant Integer_64 :=
                       (if not Has_Los then 4 elsif In_Cone then 0 elsif In_Reach then 1
                        elsif In_Front then 2 else 3);
                     Score : constant Integer_64 := Tier * 2 * Score_Penalty + DX * DX + DY * DY;
                  begin
                     if Score < Best_Score then
                        Best_Score := Score;
                        Best_Has_Los := Has_Los;
                        Best_In_Cone := In_Cone;
                        Best_Slot := U16 (Slot);
                        Best_H := H;
                        Best_E := E;
                     end if;
                  end;
               end if;
            end if;
         end loop;
         if Best_Slot = Invalid_Idx_U16 then
            return C_Bool'(False);
         end if;

         if not S.Combat_On then
            S.Combat_On := True;
            Refresh_Hero_Stats (Ctx, S);
            Get_Entity (Player_Ent, Hero, Ok);
            if not Ok then
               return C_Bool'(False);
            end if;
         end if;
         S.Target_Door_Idx := Invalid_Idx_U16;
         S.Target_Npc_Slot := Invalid_Idx_U16;
         S.Target_Chest_Slot := Invalid_Idx_U16;
         S.Target_Enemy_Slot := Best_Slot;
         S.Direct_Move_X := 0; S.Direct_Move_Y := 0;
         Direct_Move_Accum := 0;
         Pending_Quick_Heal := False;
         if Best_Has_Los and then
           (Near (Hero.X_Px, Hero.Y_Px, Best_E.X_Px, Best_E.Y_Px, Radius)
            or else (not Hero_Uses_Bow (Ctx, S) and then Best_In_Cone))
         then
            Hero.Target_X := Hero.X_Px; Hero.Target_Y := Hero.Y_Px;
            Hero.Sub_X := 0; Hero.Sub_Y := 0;
            S.Path_Len := 0; S.Path_Idx := 0;
            Step_Toward (Ctx, S, Hero, Best_E.X_Px, Best_E.Y_Px, 0);
            if Hero_Uses_Bow (Ctx, S) then
               Spawn_Projectile (Hero, Best_E.X_Px, Best_E.Y_Px, 1, Spawned);
               if Spawned then
                  Enqueue_Audio (Ctx, Fallback_Sfx (Sfx_Bow_Id, Sfx_Arrow_Id), 190, Stereo_Pan (Hero.X_Px, Best_E.X_Px), 0);
               end if;
            else
               Spawned := False;
               if not Near (Hero.X_Px, Hero.Y_Px, Best_E.X_Px, Best_E.Y_Px, Radius) then
                  Step_Toward (Ctx, S, Hero, Best_E.X_Px, Best_E.Y_Px, 20, Allow_Nudge => True);
               end if;
               if Near (Hero.X_Px, Hero.Y_Px, Best_E.X_Px, Best_E.Y_Px, Radius)
                 and then Enemy_Target_Has_Los (S, Hero, Best_E, Los_Addr, Los_Bytes, Is_Mask16)
               then
                  Spawned := True;
                  Melee_Hit (Ctx, S, Hero, Best_E, FDmg, TCC);
                  Push_Fx (S, Best_E.X_Px, Best_E.Y_Px, FDmg,
                    Kind => (if TCC /= 0 or else FDmg >= 18 then 1 else 0));
                  Set_Entity (Best_H, Best_E, Ok);
                  Enqueue_Audio (Ctx, Sfx_Sword_Id, 200, 0, 0);
               else
                  Plan_Path (Ctx, S, Hero, Best_E.X_Px, Best_E.Y_Px);
               end if;
            end if;
            if Spawned then
               Hero.Recovery_Ticks := I32'Max (2, S.Combat.Attack_Recovery);
               if Hero.Action /= 1 then
                  Hero.Action := 1;
                  Hero.Anim_Tick := 0;
                  Hero.Frame_Idx := U16'Last;
               end if;
            end if;
         else
            Plan_Path (Ctx, S, Hero, Best_E.X_Px, Best_E.Y_Px);
         end if;
         Set_Entity (Player_Ent, Hero, Ok);
         Ctx.World_Idle_Can_Sleep := C_Bool'(False);
         Touch_Hud (S);
         return C_Bool'(True);
      end;
   end C_Attack_Nearest;

   procedure C_Set_Auto_Pickup (Enabled : C_Bool) is
   begin
      if Save_Ptr = Null_Address then return; end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         S.Auto_Pickup := Boolean (Enabled);
      end;
   end C_Set_Auto_Pickup;

   function C_Get_Auto_Pickup return C_Bool is
   begin
      if Save_Ptr = Null_Address then return C_Bool'(True); end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         return C_Bool (S.Auto_Pickup);
      end;
   end C_Get_Auto_Pickup;

   function C_Pop_Fx (Out_Arr : System.Address; Cap : U32) return U32 is
      Count : U32;
   begin
      if Save_Ptr = Null_Address or else Out_Arr = Null_Address or else Cap = 0 then
         return 0;
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         Count := (if Cap < U32 (S.Fx_Count) then Cap else U32 (S.Fx_Count));
         for I in 1 .. Count loop
            declare
               Fx : SoA_Combat_Fx_C with Address =>
                 Out_Arr + Storage_Offset ((I - 1) * 12), Import => True;
            begin
               Fx := S.Fx (Natural (S.Fx_Head));
            end;
            S.Fx_Head := (S.Fx_Head + 1) mod 32;
            S.Fx_Count := S.Fx_Count - 1;
         end loop;
      end;
      return Count;
   end C_Pop_Fx;

   procedure C_Move_To (World_X : I32; World_Y : I32) is
      Rec : Entity_Record;
      Ok  : Boolean;
      E : Entity_Record;
      Trig : Lvl_Trigger;
      TX : I32 := World_X;
      TY : I32 := World_Y;
   begin
      if Save_Ptr = System.Null_Address then return; end if;
      declare S : Save_World_Record with Address => Save_Ptr, Import => True; begin
         S.Direct_Move_X := 0; S.Direct_Move_Y := 0;
         Direct_Move_Accum := 0;
         Get_Entity (Player_Ent, Rec, Ok);
         if not Ok then return; end if;
         if S.Paused then
            Rec.Queued_Order_Valid := True;
            Rec.Queued_Order_X := World_X;
            Rec.Queued_Order_Y := World_Y;
            Set_Status (S, "Queued Tactical Order", "Taktischer Befehl vorgemerkt");
         else
            S.Target_Enemy_Slot := Invalid_Idx_U16;
            S.Target_Door_Idx := Invalid_Idx_U16;
            S.Target_Npc_Slot := Invalid_Idx_U16;
            S.Target_Chest_Slot := Invalid_Idx_U16;
            --  Select by interaction priority, independent of entity slot order.
            for Priority in 1 .. 3 loop
               declare
                  Best_D2 : Integer_64 := 42 ** 2 + 1;
               begin
                  for Slot in 0 .. Max_Entities - 1 loop
                     if Slot_Is_Valid (U16 (Slot)) then
                        Get_Entity (Slot_Handle (U16 (Slot)), E, Ok);
                        if Ok and then ((Priority = 1 and then E.Kind = Kind_Enemy and then E.Hp > 0)
                          or else (Priority = 2 and then (E.Kind = Kind_Chest or else E.Kind = Kind_Item))
                          or else (Priority = 3 and then E.Kind = Kind_Npc))
                        then
                           declare
                              DX : constant Integer_64 := Integer_64 (E.X_Px) - Integer_64 (World_X);
                              DY : constant Integer_64 := Integer_64 (E.Y_Px) - Integer_64 (World_Y);
                              D2 : Integer_64;
                           begin
                              if abs DX <= 42 and then abs DY <= 42 then
                                 D2 := DX * DX + DY * DY;
                                 if D2 < Best_D2 then
                                    Best_D2 := D2;
                                    case Priority is
                                       when 1 => S.Target_Enemy_Slot := U16 (Slot);
                                       when 2 => S.Target_Chest_Slot := U16 (Slot);
                                       when 3 => S.Target_Npc_Slot := U16 (Slot);
                                    end case;
                                    TX := E.X_Px; TY := E.Y_Px;
                                 end if;
                              end if;
                           end;
                        end if;
                     end if;
                  end loop;
                  exit when Best_D2 <= 42 ** 2;
               end;
            end loop;
            if Last_Ctx_Addr /= Null_Address then
               declare
                  Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
               begin
                  if S.Target_Enemy_Slot = Invalid_Idx_U16 and then S.Target_Chest_Slot = Invalid_Idx_U16
                    and then S.Target_Npc_Slot = Invalid_Idx_U16
                  then
                     for I in 0 .. 63 loop
                        exit when not Read_Trigger (Ctx, S, U16 (I), Trig);
                        declare
                           DCX, DCY : I32;
                           Door_Radius : constant I32 :=
                             (if (S.Door_Open_Mask and Shift_Left (U64'(1), I)) /= 0 then 26 else 56);
                        begin
                           Door_Center_Px (Trig, DCX, DCY);
                           if Trig.Kind = 2 and then Near (World_X, World_Y, DCX, DCY, Door_Radius) then
                              S.Target_Door_Idx := U16 (I);
                              TX := DCX; TY := DCY;
                              exit;
                           end if;
                        end;
                     end loop;
                  end if;
                  Plan_Path (Ctx, S, Rec, TX, TY);
                  Ctx.World_Idle_Can_Sleep := C_Bool'(False);
               end;
            else
               Rec.Target_X := TX; Rec.Target_Y := TY;
               S.Path_Len := 0; S.Path_Idx := 0;
            end if;
         end if;
         Set_Entity (Player_Ent, Rec, Ok);
         Touch_Hud (S);
      end;
   end C_Move_To;

   package Parity_Api is
      function Try_Interact_Nearby
        (Ctx : in out SoA_Shared_Context; S : in out Save_World_Record; P_Rec : in out Entity_Record) return Boolean;
      procedure Fix_Gamble_Item
        (Ctx : SoA_Shared_Context; S : Save_World_Record; It : in out Item_Instance; Out_W, Out_H : out U16);
      procedure Get_Fog_Grid (Out_Ptr, Out_W, Out_H : System.Address);
      function Get_Hero_Rig_Layers (Out_17 : System.Address) return U32;
      function Get_Equip_Items (Out_17 : System.Address) return U32;
      function Get_Backpack_Items (Out_Arr : System.Address; Cap : U32) return U32;
      function Get_Ground_Items (Out_Arr : System.Address; Cap : U32) return U32;
      function Get_Item_Effective_Stats
        (Zone, Idx : U8; Out_Min, Out_Max, Out_Def, Out_Res_Pct, Out_Charm : System.Address) return C_Bool;
      function Is_Container_Open return U8;
      procedure Close_Container;
      function Get_Container_Items (Out_Arr : System.Address; Cap : U32) return U32;
      function Container_Take (Slot_Idx : U8) return C_Bool;
      function Container_Take_All return C_Bool;
      procedure Get_Container_Grid (Out_W, Out_H : System.Address);
      function Container_Put_Backpack (Bp_Idx : U8) return C_Bool;
      function Container_Put_All return C_Bool;
      function Inv_Equip_Backpack (Bp_Idx : U8) return C_Bool;
      function Inv_Unequip_Slot (Equip_Slot_U8 : U8) return C_Bool;
      function Inv_Drop_Backpack (Bp_Idx : U8) return C_Bool;
      function Inv_Move_Backpack (Bp_Idx, GX, GY : U8) return C_Bool;
      function Pickup_Ground_Idx (Idx : U8) return C_Bool;
      function Interact_At (World_X, World_Y : I32) return C_Bool;
   end Parity_Api;
   package body Parity_Api is separate;

   function C_Interact_Nearest return C_Bool is
      P_Rec    : Entity_Record;
      N_Rec    : Entity_Record;
      H        : Entity_Handle;
      Ok       : Boolean;
      Best_D2  : Integer_64 := Integer_64'Last;
      Best_Cnv : U16 := Invalid_Idx_U16;
      Best_Slot : U16 := Invalid_Idx_U16;
      Best_Name_Id : U32 := 0;
      Trig, Best_Trig : Lvl_Trigger;
      Best_Door : U16 := Invalid_Idx_U16;
      Best_Door_D2 : Integer_64 := Integer_64'Last;
      Best_Door_In_Cone, Best_Npc_In_Cone : Boolean := False;
      Best_DCX, Best_DCY : I32 := 0;
   begin
      if Save_Ptr = System.Null_Address or else Last_Ctx_Addr = System.Null_Address or else not Has_Pak_Cache then
         return C_Bool'(False);
      end if;
      Get_Entity (Player_Ent, P_Rec, Ok);
      if not Ok then return C_Bool'(False); end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
         Aim_X : constant Integer_64 := (if S.Direct_Move_X /= 0 or else S.Direct_Move_Y /= 0
           then Integer_64 (S.Direct_Move_X) else Integer_64 (Facing_X (Natural (P_Rec.Facing mod 8))));
         Aim_Y : constant Integer_64 := (if S.Direct_Move_X /= 0 or else S.Direct_Move_Y /= 0
           then Integer_64 (S.Direct_Move_Y) else Integer_64 (Facing_Y (Natural (P_Rec.Facing mod 8))));
      begin
         if S.Screen_Mode /= 2 or else P_Rec.Hp <= 0 then return C_Bool'(False); end if;
         if P_Rec.Recovery_Ticks > 0 or else P_Rec.CC_Ticks > 0 then
            Buffer_Action_During_Stun (P_Rec, In_Interact);
            Set_Entity (Player_Ent, P_Rec, Ok);
            return C_Bool'(False);
         end if;
         for I in 0 .. 63 loop
            exit when not Read_Trigger (Ctx, S, U16 (I), Trig);
            if Trig.Kind = 2 then
               declare
                  DCX, DCY : I32;
               begin
                  Door_Center_Px (Trig, DCX, DCY);
                  declare
                     DX : constant Integer_64 := Integer_64 (DCX) - Integer_64 (P_Rec.X_Px);
                     DY : constant Integer_64 := Integer_64 (DCY) - Integer_64 (P_Rec.Y_Px);
                  begin
                     if abs DX <= 96 and then abs DY <= 96 then
                        declare
                           D2 : constant Integer_64 := DX * DX + DY * DY;
                           Cone : constant Boolean := In_Forward_Cone (DX, DY, Aim_X, Aim_Y);
                        begin
                           if (Cone or else D2 <= 72 * 72) and then
                             (Best_Door = Invalid_Idx_U16 or else (Cone and then not Best_Door_In_Cone)
                              or else (Cone = Best_Door_In_Cone and then D2 < Best_Door_D2))
                           then
                              Best_Door := U16 (I); Best_Trig := Trig;
                              Best_DCX := DCX; Best_DCY := DCY;
                              Best_Door_D2 := D2; Best_Door_In_Cone := Cone;
                           end if;
                        end;
                     end if;
                  end;
               end;
            end if;
         end loop;
         if not Best_Door_In_Cone and then Parity_Api.Try_Interact_Nearby (Ctx, S, P_Rec) then
            return C_Bool'(True);
         end if;
         if Best_Door /= Invalid_Idx_U16 then
            Step_Toward (Ctx, S, P_Rec, Best_DCX, Best_DCY, 0);
            declare
               Door_Bit : constant U64 := Shift_Left (U64'(1), Natural (Best_Door));
            begin
               if Best_Trig.Req_Title_Id /= 0 and then not Has_Title_Bit (S, U32 (Best_Trig.Req_Title_Id)) then
                  Set_Status (S, "Locked: missing required title", "Verschlossen: benötigter Titel fehlt");
               elsif (S.Door_Open_Mask and Door_Bit) /= 0
                 and then Near (P_Rec.X_Px, P_Rec.Y_Px, Best_DCX, Best_DCY,
                   I32'Max (16, I32 (Best_Trig.Script_Count)) + 10)
                 and then (Integer_64 (P_Rec.X_Px) - Integer_64 (Best_DCX)) ** 2
                   + (2 * (Integer_64 (P_Rec.Y_Px) - Integer_64 (Best_DCY))) ** 2
                   < Integer_64 (I32'Max (16, I32 (Best_Trig.Script_Count)) + 10) ** 2
               then
                  Set_Status (S, "Step out of the doorway first", "Bitte zuerst aus dem Türrahmen treten");
               else
                  if Best_Trig.Set_Title_Id /= 0 then Grant_Title_Bit (S, U32 (Best_Trig.Set_Title_Id)); end if;
                  S.Door_Open_Mask := S.Door_Open_Mask xor Door_Bit;
                  Blockers_Dirty := True;
                  if (S.Door_Open_Mask and Door_Bit) = 0 then Door_Auto_Cd (Natural (Best_Door)) := 50; end if;
                  Refresh_Fog (Ctx, S);
                  Enqueue_Audio (Ctx, Sfx_Door_Id, 200, Stereo_Pan (P_Rec.X_Px, Best_DCX), 0);
                  Set_Status (S, "Door toggled", "Tür umgeschaltet");
               end if;
            end;
            S.Target_Door_Idx := Invalid_Idx_U16;
            P_Rec.Target_X := P_Rec.X_Px; P_Rec.Target_Y := P_Rec.Y_Px;
            S.Path_Len := 0; S.Path_Idx := 0;
            Set_Entity (Player_Ent, P_Rec, Ok);
            Touch_Hud (S);
            return C_Bool'(True);
         end if;
         for Slot in 0 .. Max_Entities - 1 loop
            if Slot_Is_Valid (U16 (Slot)) then
               H := Slot_Handle (U16 (Slot));
               Get_Entity (H, N_Rec, Ok);
               if Ok and then N_Rec.Kind = Kind_Npc and then N_Rec.Cnv_Id /= Invalid_Idx_U16 then
                  declare
                     DX : constant Integer_64 := Integer_64 (N_Rec.X_Px) - Integer_64 (P_Rec.X_Px);
                     DY : constant Integer_64 := Integer_64 (N_Rec.Y_Px) - Integer_64 (P_Rec.Y_Px);
                     D2 : Integer_64;
                  begin
                     if abs DX <= 500 and then abs DY <= 500 then
                        D2 := DX * DX + DY * DY;
                        if D2 <= 250_000 then
                           declare
                              Cone : constant Boolean := abs DX <= 96 and then abs DY <= 96
                                and then In_Forward_Cone (DX, DY, Aim_X, Aim_Y);
                           begin
                              if (Cone and then not Best_Npc_In_Cone) or else
                                (Cone = Best_Npc_In_Cone and then D2 < Best_D2) then
                                 Best_Npc_In_Cone := Cone;
                                 Best_D2 := D2;
                                 Best_Name_Id := N_Rec.Name_Str_Id;
                                 Best_Cnv := N_Rec.Cnv_Id;
                                 Best_Slot := U16 (Slot);
                              end if;
                           end;
                        end if;
                     end if;
                  end;
               end if;
            end if;
         end loop;
         if Best_Cnv /= Invalid_Idx_U16 and then Best_D2 <= 250_000 then
            Cnv_Speaker_Name_Id := Best_Name_Id;
         else
            Set_Status (S, "No one nearby to speak to", "Niemand in der Nähe");
            Touch_Hud (S);
            return C_Bool'(False);
         end if;
         Active_Cnv_Npc_Slot := Best_Slot;
         Open_Conversation_By_Id_With_Titles
           (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (Best_Cnv), Cnv_State,
            S.Campaign.Chapter_Id, 0, S.Title_Bits, Ok,
            Conditions => Build_Cnv_Conditions (S));
         Apply_Cnv_Effects (Ctx, S);
         if Ok and then Cnv_State.Active then
            Touch_Hud (S);
            return C_Bool'(True);
         end if;
         return C_Bool'(False);
      end;
   end C_Interact_Nearest;

   function C_Quick_Heal return C_Bool is
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address or else not Has_Pak_Cache then
         return C_Bool'(False);
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         Hero : Entity_Record;
         Ok : Boolean;
         Applied : I32;
         Rank_Bonus : constant I32 :=
           (if S.Campaign.Ruleset = ARPG_D2 then I32'Max (0, S.Combat.Spell_Ranks) * 3 else 0);
      begin
         if S.Screen_Mode /= 2 or else S.Paused then return C_Bool'(False); end if;
         Get_Entity (Player_Ent, Hero, Ok);
         if not Ok or else Hero.Hp <= 0 then return C_Bool'(False); end if;

         if not SoA.Spells.Is_Learned (S.Learned_Spells_Mask, 5) then
            Set_Status (S, "Quick-Heal: spell not learned", "Schnellheilung: Zauber nicht gelernt");
            Touch_Hud (S);
            return C_Bool'(False);
         end if;
         if Hero.Hp >= Hero.Max_Hp then
            Set_Status (S, "Already at full Health", "Bereits volle Lebenspunkte");
            Touch_Hud (S);
            return C_Bool'(False);
         end if;
         if S.Hero_Frozen then return C_Bool'(False); end if;
         if Hero.Mana < 5 then
            Set_Status (S, "Quick-Heal: not enough mana", "Schnellheilung: zu wenig Mana");
            Touch_Hud (S);
            return C_Bool'(False);
         end if;
         if S.Spell_Cd_30 (5) /= 0 or else Hero.Cast_Cooldown_Ticks /= 0 then
            Set_Status (S, "Quick-Heal cooling down", "Schnellheilung lädt noch auf");
            Touch_Hud (S);
            return C_Bool'(False);
         end if;
         if Hero.Recovery_Ticks > 0 or else Hero.CC_Ticks > 0 then
            Pending_Quick_Heal := True;
            return C_Bool'(True);
         end if;
         Applied := I32'Min (Hero.Max_Hp - Hero.Hp,
                            I32'Max (1, 12 + S.Combat.Mysticism * 2 + Rank_Bonus));
         Hero.Hp := Hero.Hp + Applied;
         Hero.Mana := Hero.Mana - 5;
         Hero.Cast_Cooldown_Ticks := I32'Max (4, S.Combat.Cast_Recovery);
         Set_Entity (Player_Ent, Hero, Ok);
         if not Ok then return C_Bool'(False); end if;
         S.Spell_Cd_30 (5) := 25;
         for I in S.Quick_Skills'Range loop
            if S.Quick_Skills (I) = 5 then S.Spell_Cd (I + 1) := 25; end if;
         end loop;
         Set_Status (S, "Quick-Heal cast", "Schnellheilung gewirkt");
         Push_Fx (S, Hero.X_Px, Hero.Y_Px, Applied, Kind => 3);
         Enqueue_Audio (Ctx, Sfx_Heal_Id, 200, 0, 0);
         Touch_Hud (S);
         return C_Bool'(True);
      end;
   end C_Quick_Heal;

   function C_Cnv_Choose (Idx : U8) return C_Bool is
      Ok : Boolean := False;
   begin
      if Save_Ptr = System.Null_Address or else Last_Ctx_Addr = System.Null_Address or else not Has_Pak_Cache then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
      begin
         Select_Choice_With_Titles
           (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Cnv_State, Idx,
            S.Campaign.Chapter_Id, 0, S.Title_Bits, Ok,
            Conditions => Build_Cnv_Conditions (S));
         Apply_Cnv_Effects (Ctx, S);
         if Cnv_State.Party_Joined then
            S.Party_Joined := True;
            Cnv_State.Party_Joined := False;
         end if;
         if Cnv_State.Party_Removed then
            S.Party_Joined := False;
            Cnv_State.Party_Removed := False;
         end if;
         Touch_Hud (S);
         return C_Bool (Ok);
      end;
   end C_Cnv_Choose;

   procedure C_Cnv_Close is
   begin
      Cnv_State.Active := False;
      Cnv_Speaker_Name_Id := 0;
      if Save_Ptr /= System.Null_Address then
         declare S : Save_World_Record with Address => Save_Ptr, Import => True; begin Touch_Hud (S); end;
      end if;
   end C_Cnv_Close;

   function Training_Stat_Slot (Stat_Idx : U8) return Stat_Index is
     (case Stat_Idx is
         when 0 => 0,
         when 1 => 1,
         when 2 => 2,
         when 3 => 9,
         when 4 => 10,
         when 5 => 3,
         when 6 => 4,
         when others => 5);

   function C_Spend_TP (Stat_Idx : U8) return C_Bool is
      Rec  : Entity_Record;
      Ok   : Boolean;
      Slot : constant Stat_Index := Training_Stat_Slot (Stat_Idx);
   begin
      if Save_Ptr = System.Null_Address or else Last_Ctx_Addr = System.Null_Address or else Stat_Idx > 7 then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
      begin
         if S.Campaign.Training_Pts = 0 then
            Set_Status (S, "Not enough Training Points", "Nicht genug Trainingspunkte");
            Touch_Hud (S);
            return C_Bool'(False);
         end if;
         Get_Entity (Player_Ent, Rec, Ok);
         if not Ok then return C_Bool'(False); end if;
         if Rec.Base_Stats (Slot) >= 999 then
            Set_Status (S, "Attribute at maximum", "Attribut am Maximum");
            Touch_Hud (S);
            return C_Bool'(False);
         end if;
         Rec.Base_Stats (Slot) := Rec.Base_Stats (Slot) + 1;
         S.Hero_Base := Rec.Base_Stats; S.Has_Hero_Base := True;
         S.Campaign.Training_Pts := S.Campaign.Training_Pts - 1;
         Set_Entity (Player_Ent, Rec, Ok);
         Refresh_Hero_Stats (Ctx, S);
         Set_Status (S, "Trained Attribute (+1 TP spent)", "Attribut gesteigert (-1 TP)");
         Touch_Hud (S);
         return C_Bool'(True);
      end;
   end C_Spend_TP;

   function C_Refund_TP (Stat_Idx : U8) return C_Bool is
      Rec : Entity_Record;
      Ok : Boolean;
      Slot : constant Stat_Index := Training_Stat_Slot (Stat_Idx);
      Class_Min : Stat_Mod_Array;
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address or else Stat_Idx > 7 then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
      begin
         Get_Entity (Player_Ent, Rec, Ok);
         if not Ok then return C_Bool'(False); end if;
         Apply_Class_Base_Stats (Class_Min, S.Campaign.Hero_Class);
         if Rec.Base_Stats (Slot) <= Class_Min (Slot) then
            Set_Status (S, "Minimum class attribute", "Klassenminimum erreicht");
            Touch_Hud (S);
            return C_Bool'(False);
         end if;
         Rec.Base_Stats (Slot) := Rec.Base_Stats (Slot) - 1;
         S.Hero_Base := Rec.Base_Stats; S.Has_Hero_Base := True;
         if S.Campaign.Training_Pts < U32'Last then
            S.Campaign.Training_Pts := S.Campaign.Training_Pts + 1;
         end if;
         Set_Entity (Player_Ent, Rec, Ok);
         Refresh_Hero_Stats (Ctx, S);
         Set_Status (S, "Refunded Attribute (+1 TP)", "Attribut zurückgesetzt (+1 TP)");
         Touch_Hud (S);
         return C_Bool'(True);
      end;
   end C_Refund_TP;

   procedure C_Weapon_Swap is
      Rec : Entity_Record;
      Ok  : Boolean;
   begin
      if Save_Ptr /= Null_Address and then Last_Ctx_Addr /= Null_Address then
         declare
            Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
            S   : Save_World_Record  with Address => Save_Ptr, Import => True;
         begin
            if S.Screen_Mode = 2 then
               Toggle_Weapon_Swap (S.Gear);
               Get_Entity (Player_Ent, Rec, Ok);
               if Ok then
                  Rec.Weapon_Swapped := S.Gear.Using_Alt_Set;
                  Set_Entity (Player_Ent, Rec, Ok);
               end if;
               Refresh_Hero_Stats (Ctx, S);
               S.Combat.Shadow_Active := S.Shadow_Ticks > 0 or else S.Combat.Grants_Shadow;
               Touch_Hud (S);
            end if;
         end;
      end if;
   end C_Weapon_Swap;

   function Has_Backpack_Space (Gear : Hero_Gear_State; W, H : U16) return Boolean;

   function C_Socket_Oathword (Which_Oath : U8) return C_Bool is
      Weap_Id, Arm_Id : U16;
      Dummy_D         : Dmg_Index;
      Dummy_R         : Res_Index;
      Ok              : Boolean;
      All_Ok          : Boolean;
      Old_W, Old_H    : U16 := 1;
      Chest           : Item_Instance;
      Armor           : Item_Record;
   begin
      if Save_Ptr = System.Null_Address or else Last_Ctx_Addr = System.Null_Address then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
      begin
         if (if Which_Oath = 2 then
                S.Gear.Runes_Count (2) < 1 or else S.Gear.Runes_Count (3) < 1
             else
                S.Gear.Runes_Count (16) < 1 or else S.Gear.Runes_Count (4) < 1
                  or else S.Gear.Runes_Count (6) < 1)
         then
            Set_Status (S, "Need Runes for Oathword", "Runen für Eidwort nötig");
            return C_Bool'(False);
         end if;
         if S.Gear.Equip_Present (Slot_Chest1) then
            Item_Box (Ctx, S.Gear.Equip (Slot_Chest1).Base_Id, Old_W, Old_H);
            if not Has_Backpack_Space (S.Gear, Old_W, Old_H) then
               Set_Status (S, "Backpack full for old armor", "Rucksack voll für alte Rüstung");
               return C_Bool'(False);
            end if;
         end if;
         Find_Test_Gear_Ids (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Weap_Id, Dummy_D, Arm_Id, Dummy_R, Ok);
         if not Ok then Arm_Id := 4; end if;
         Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (Arm_Id), Armor, Ok);
         if not Ok or else (Armor.Slots_Mask and 16#0001#) = 0 then
            Set_Status (S, "No compatible armor for Oathword", "Keine passende Rüstung für Eidwort");
            return C_Bool'(False);
         end if;
         if Which_Oath = 2 then
            Chest := Roll_Item (Arm_Id, S.Rng_Seed, ARPG_D2, Min_Rarity => Rarity_Normal, Force_Sockets => 2);
            Insert_Socket (Chest, 2, 2, Ok);
            All_Ok := Ok;
            Insert_Socket (Chest, 3, 2, Ok);
            All_Ok := All_Ok and Ok;
         else
            Chest := Roll_Item (Arm_Id, S.Rng_Seed, ARPG_D2, Min_Rarity => Rarity_Normal, Force_Sockets => 3);
            Insert_Socket (Chest, 16, 2, Ok);
            All_Ok := Ok;
            Insert_Socket (Chest, 4, 2, Ok);
            All_Ok := All_Ok and Ok;
            Insert_Socket (Chest, 6, 2, Ok);
            All_Ok := All_Ok and Ok;
         end if;
         if not All_Ok or else Get_Rarity (Chest) /= Rarity_Oathword
           or else Get_Oathword_Id (Chest) /= (if Which_Oath = 2 then 2 else 1)
         then
            Set_Status (S, "Oathword forging failed", "Eidwort schmieden fehlgeschlagen");
            return C_Bool'(False);
         end if;
         if S.Gear.Equip_Present (Slot_Chest1) then
            declare
               Old_Chest : constant Item_Instance := S.Gear.Equip (Slot_Chest1);
            begin
               Add_To_Backpack (S.Gear, Old_Chest, Old_W, Old_H, Ok);
               if not Ok then return C_Bool'(False); end if;
            end;
         end if;
         if Which_Oath = 2 then
            S.Gear.Runes_Count (2) := S.Gear.Runes_Count (2) - 1;
            S.Gear.Runes_Count (3) := S.Gear.Runes_Count (3) - 1;
            Set_Status (S, "Oathword Forged: Ral+Tir (Flame Thorns)", "Eidwort geschmiedet: Ral+Tir (Flammendornen)");
         else
            S.Gear.Runes_Count (16) := S.Gear.Runes_Count (16) - 1;
            S.Gear.Runes_Count (4) := S.Gear.Runes_Count (4) - 1;
            S.Gear.Runes_Count (6) := S.Gear.Runes_Count (6) - 1;
            Set_Status (S, "Oathword Forged: Jah+El+Sol (Shadow Cloak)", "Eidwort geschmiedet: Jah+El+Sol (Schattenmantel)");
         end if;
         S.Gear.Equip (Slot_Chest1) := Chest;
         S.Gear.Equip_Present (Slot_Chest1) := True;
         S.Oathword_Item := Chest;
         S.Has_Oathword := True;
         Refresh_Hero_Stats (Ctx, S);
         Touch_Hud (S);
         return C_Bool'(True);
      end;
   end C_Socket_Oathword;

   function Has_Backpack_Space (Gear : Hero_Gear_State; W, H : U16) return Boolean is
      IW       : constant Natural := (if W = 0 then 1 elsif W > Backpack_W then Backpack_W else Natural (W));
      IH       : constant Natural := (if H = 0 then 1 elsif H > Backpack_H then Backpack_H else Natural (H));
      Has_Slot : Boolean := False;
      Fits     : Boolean;
   begin
      for I in Gear.Backpack_Used'Range loop
         if not Gear.Backpack_Used (I) then
            Has_Slot := True;
            exit;
         end if;
      end loop;
      if not Has_Slot then
         return False;
      end if;
      for GY in 0 .. Backpack_H - IH loop
         for GX in 0 .. Backpack_W - IW loop
            Fits := True;
            for DY in 0 .. IH - 1 loop
               for DX in 0 .. IW - 1 loop
                  if Gear.Bp_Grid (GX + DX, GY + DY) /= Invalid_Idx_U16 then
                     Fits := False;
                  end if;
               end loop;
            end loop;
            if Fits then
               return True;
            end if;
         end loop;
      end loop;
      return False;
   end Has_Backpack_Space;

   function C_Crucible_Craft (Recipe_Id : U8) return C_Bool is
      Target : Item_Instance;
      Rec    : Crucible_Recipe := Recipe_Upgrade_3_Runes;
      Ok     : Boolean := False;
      IW, IH : U16;
      Upgrade_Id : U8 := 0;
      Magic_Slot : Integer := -1;
   begin
      if Save_Ptr = System.Null_Address or else Last_Ctx_Addr = System.Null_Address then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
      begin
         case Recipe_Id is
            when 1 =>
               Rec := Recipe_Punch_Socket_Rare;
               S.Rng_Seed := S.Rng_Seed * 25173 + 13849;
               Target := Roll_Item (4, S.Rng_Seed, ARPG_D2, Min_Rarity => Rarity_Rare);
            when 2 =>
               Rec := Recipe_Reroll_Magic;
               for I in S.Gear.Backpack_Used'Range loop
                  if S.Gear.Backpack_Used (I) and then not Is_Charm (S.Gear.Backpack (I))
                    and then Get_Rarity (S.Gear.Backpack (I)) = Rarity_Magic
                  then
                     Magic_Slot := I;
                     Target := S.Gear.Backpack (I);
                     exit;
                  end if;
               end loop;
               if Magic_Slot = -1 then
                  Set_Status (S, "Need a Magic item in backpack to reroll",
                              "Magischer Gegenstand im Rucksack nötig");
                  Touch_Hud (S);
                  return C_Bool'(False);
               end if;
            when 3 =>
               Rec := Recipe_Blood_Craft;
               S.Rng_Seed := S.Rng_Seed * 25173 + 13849;
               Target := Roll_Item (1, S.Rng_Seed, ARPG_D2, Min_Rarity => Rarity_Normal);
            when 4 =>
               Rec := Recipe_Mystic_Craft;
               S.Rng_Seed := S.Rng_Seed * 25173 + 13849;
               Target := Roll_Item (4, S.Rng_Seed, ARPG_D2, Min_Rarity => Rarity_Normal);
            when others =>
               Rec := Recipe_Upgrade_3_Runes;
               for I in S.Gear.Runes_Count'Range loop
                  if (I in 1 .. 15 or else I in 17 .. 23)
                    and then S.Gear.Runes_Count (I) >= 3
                    and then S.Gear.Runes_Count (I + 1) < U16'Last
                  then
                     Upgrade_Id := U8 (I);
                     exit;
                  end if;
               end loop;
         end case;
         if Rec /= Recipe_Upgrade_3_Runes and then Rec /= Recipe_Reroll_Magic then
            Item_Box (Ctx, Target.Base_Id, IW, IH);
            if not Has_Backpack_Space (S.Gear, IW, IH) then
               Set_Status (S, "Backpack Full - Craft Cancelled", "Rucksack voll - Schmieden abgebrochen");
               Touch_Hud (S);
               return C_Bool'(False);
            end if;
         end if;
         Crucible_Transmute (S.Gear, Rec, Target, Upgrade_Id, 1, Ok);
         if Ok and then Rec = Recipe_Reroll_Magic then
            S.Gear.Backpack (Magic_Slot) := Target;
         elsif Ok and then Rec /= Recipe_Upgrade_3_Runes then
            Add_To_Backpack (S.Gear, Target, IW, IH, Ok);
         end if;
         if Ok then
            Set_Status (S, "Elerath's Crucible Transmutation Succeeded!", "Eleraths Tiegel-Transmutation erfolgreich!");
         else
            Set_Status (S, "Crucible Needs Runes / Crowns / Trophies", "Tiegel benötigt Runen / Kronen / Trophäen");
         end if;
         Refresh_Hero_Stats (Ctx, S);
         Touch_Hud (S);
         return C_Bool (Ok);
      end;
   end C_Crucible_Craft;

   function C_Toggle_Reliquary_Charm (Charm_Idx : U8) return C_Bool is
      C_Item : Item_Instance;
      Ok     : Boolean := False;
      W      : constant U16 := 1;
      H      : U16 := 1;
      Mask   : constant U8 := (case Charm_Idx is when 1 => 2, when 2 => 4, when others => 1);
   begin
      if Save_Ptr = System.Null_Address or else Last_Ctx_Addr = System.Null_Address then
         return C_Bool'(False);
      end if;
      if Charm_Idx > 2 then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
      begin
         if Charm_Idx = 1 then H := 2; elsif Charm_Idx = 2 then H := 3; end if;
         C_Item := Roll_Item (0, U16 (Charm_Idx) * 4, ARPG_D2, Is_Charm_Item => True);
         if (S.Active_Charm_Mask and Mask) = 0 then
            Place_In_Reliquary (S.Gear, C_Item, W, H, Ok);
            if Ok then
               S.Active_Charm_Mask := S.Active_Charm_Mask or Mask;
               Set_Status (S, "Relic Activated in 6x4 Reliquary", "Relikt im 6x4-Reliquiar aktiviert");
            end if;
         else
            for Pass in 1 .. 2 loop
             for I in S.Gear.Reliquary_Used'Range loop
               if S.Gear.Reliquary_Used (I) and then Is_Charm (S.Gear.Reliquary (I))
                 and then S.Gear.Reliquary (I).Affix_Prefix =
                   (if Pass = 1 then C_Item.Affix_Prefix else U16 (Charm_Idx) + 6)
               then
                  S.Gear.Reliquary_Used (I) := False;
                  for X in S.Gear.Rel_Grid'Range (1) loop
                     for Y in S.Gear.Rel_Grid'Range (2) loop
                        if S.Gear.Rel_Grid (X, Y) = U8 (I) then
                           S.Gear.Rel_Grid (X, Y) := 255;
                        end if;
                     end loop;
                  end loop;
                  S.Active_Charm_Mask := S.Active_Charm_Mask and (not Mask);
                  Ok := True;
                  exit;
               end if;
            end loop;
             exit when Ok;
            end loop;
            if Ok then Set_Status (S, "Reliquary Updated", "Reliquiar aktualisiert"); end if;
         end if;
         Refresh_Hero_Stats (Ctx, S);
         Touch_Hud (S);
         return C_Bool (Ok);
      end;
   end C_Toggle_Reliquary_Charm;

   function C_Vault_Deposit_First return C_Bool is
      Ok  : Boolean := False;
      Dst : U16 := 0;
   begin
      if Save_Ptr = System.Null_Address then return C_Bool'(False); end if;
      declare S : Save_World_Record with Address => Save_Ptr, Import => True; begin
         for I in 0 .. Max_Vault_Items - 1 loop
            if not Vault_Slot_Used (U16 (I)) then Dst := U16 (I); Ok := True; exit; end if;
         end loop;
         if not Ok then return C_Bool'(False); end if;
         for B in 0 .. Max_Backpack_Items - 1 loop
            if S.Gear.Backpack_Used (B) then
               Vault_Deposit (Dst, S.Gear.Backpack (B), Ok);
               if Ok then
                  S.Gear.Backpack_Used (B) := False;
                  for GY in 0 .. Backpack_H - 1 loop
                     for GX in 0 .. Backpack_W - 1 loop
                        if S.Gear.Bp_Grid (GX, GY) = U16 (B) then
                           S.Gear.Bp_Grid (GX, GY) := Invalid_Idx_U16;
                        end if;
                     end loop;
                  end loop;
                  Set_Status (S, "Deposited Item into Citadel Vault", "Gegenstand im Zitadellen-Tresor gelagert");
                  Touch_Hud (S);
                  return C_Bool'(True);
               end if;
            end if;
         end loop;
         return C_Bool'(False);
      end;
   end C_Vault_Deposit_First;

   function C_Vault_Withdraw_Last return C_Bool is
      Item : Item_Instance;
      Ok   : Boolean := False;
      IW, IH : U16;
   begin
      if Save_Ptr = System.Null_Address or else Last_Ctx_Addr = System.Null_Address then
         return C_Bool'(False);
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
      begin
         for I in reverse 0 .. Max_Vault_Items - 1 loop
            if Vault_Slot_Used (U16 (I)) then
               Vault_Withdraw (U16 (I), Item, Ok);
               if Ok then
                  if Is_Charm (Item) then
                     if Item.Affix_Prefix <= SoA.Affixes.Max_Charms then
                        declare
                           Def : constant SoA.Affixes.Charm_Def :=
                             SoA.Affixes.Get_Charm (U8 (Item.Affix_Prefix));
                        begin
                           IW := U16'Max (1, U16 (Def.Width));
                           IH := U16'Max (1, U16 (Def.Height));
                        end;
                     else
                        IW := 1;
                        IH := 1;
                     end if;
                  else
                     Item_Box (Ctx, Item.Base_Id, IW, IH);
                  end if;
                  Add_To_Backpack (S.Gear, Item, IW, IH, Ok);
                  if Ok then
                     Set_Status (S, "Withdrew Item from Citadel Vault", "Gegenstand aus Zitadellen-Tresor entnommen");
                     Touch_Hud (S);
                     return C_Bool'(True);
                  else
                     Vault_Deposit (U16 (I), Item, Ok);
                     Set_Status (S,
                       (if Ok then "Backpack Full - Vault Item Preserved" else "Vault Withdraw Failed"),
                       (if Ok then "Rucksack voll - Gegenstand bleibt im Tresor" else "Entnahme fehlgeschlagen"));
                     Touch_Hud (S);
                     return C_Bool'(False);
                  end if;
               end if;
            end if;
         end loop;
         return C_Bool'(False);
      end;
   end C_Vault_Withdraw_Last;

   function C_Gamble_Once
     (Out_Base_Id : System.Address;
      Out_Rarity  : System.Address;
      Out_Tint    : System.Address) return C_Bool
   is
      It : Item_Instance;
      Ok : Boolean := False;
      R  : Rarity_Kind;
   begin
      if Save_Ptr = System.Null_Address or else Last_Ctx_Addr = System.Null_Address then
         return C_Bool'(False);
      end if;
      declare S : Save_World_Record with Address => Save_Ptr, Import => True; begin
         if not Has_Backpack_Space (S.Gear, 1, 1) then
            Set_Status (S, "Backpack Full - Need Room to Gamble", "Rucksack voll - Kein Platz für Beute");
            Touch_Hud (S);
            return C_Bool'(False);
         end if;
         S.Rng_Seed := S.Rng_Seed + 31;
         Quartermaster_Gamble (S.Rng_Seed, It, Ok);
         if not Ok then
            Set_Status (S, "Need 25 Crowns to Gamble", "25 Kronen für Glücksspiel nötig");
            return C_Bool'(False);
         end if;
         declare
            Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
            IW, IH : U16;
         begin
            Parity_Api.Fix_Gamble_Item (Ctx, S, It, IW, IH);
            Add_To_Backpack (S.Gear, It, IW, IH, Ok);
         end;
         if not Ok then
            S.Gear.Crowns := S.Gear.Crowns + 25;
            Set_Status (S, "Backpack Full - Roll Aborted", "Rucksack voll - Beute abgebrochen");
            Touch_Hud (S);
            return C_Bool'(False);
         end if;
         R := Get_Rarity (It);
         if Out_Base_Id /= System.Null_Address then
            declare V : U16 with Address => Out_Base_Id, Import => True; begin V := It.Base_Id; end;
         end if;
         if Out_Rarity /= System.Null_Address then
            declare V : U8 with Address => Out_Rarity, Import => True; begin V := U8 (Rarity_Kind'Pos (R)); end;
         end if;
         if Out_Tint /= System.Null_Address then
            declare V : U16 with Address => Out_Tint, Import => True; begin
               V := SoA.Affixes.Rarity_Tint_Rgb565 (R, Is_Ethereal (It), False, False);
            end;
         end if;
         Set_Status (S, "Quartermaster Spoils Rolled!", "Quartiermeister-Beute erwürfelt!");
         Touch_Hud (S);
         return C_Bool'(True);
      end;
   end C_Gamble_Once;

   function C_Trigger_Campaign_Action
     (Act_Id : U8;
      Arg    : U32) return C_Bool
   is
      Ok    : Boolean := True;
      Found : Boolean;
      M_Idx : U32 := 0;
      P_Rec : Entity_Record;
      E_Rec : Entity_Record;
      H     : Entity_Handle;
      FDmg  : I32;
      TCC   : I32;
      Tmp_S : Stat_Mod_Array;
   begin
      if Save_Ptr = System.Null_Address or else Last_Ctx_Addr = System.Null_Address then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
         Next_Rig : Rig_Kind := S.Campaign.Rig_Override;
      begin
         case Act_Id is
            when 0 =>
               if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address and then Arg < Pak_Header_Cache.Maps_Count then
                  Load_Map_Internal (Ctx, S, Arg);
                  Set_Status (S, "Warped to Map Sector", "Kartenbereich gewechselt");
               else
                  Ok := False;
                  Set_Status (S, "Invalid map destination", "Ungültiges Kartenziel");
               end if;
            when 1 =>
               if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address then
                  case Arg is
                     when 0 =>
                        Next_Rig := Rig_Human;
                        Find_Map_By_Hash (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Fnv1a64_CI ("6ikeep01"), M_Idx, Found);
                     when 1 =>
                        Next_Rig := Rig_Human;
                        Find_Map_By_Hash (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Fnv1a64_CI ("okeepl2"), M_Idx, Found);
                     when 2 =>
                        Next_Rig := Rig_Human;
                        Find_Map_By_Hash (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Fnv1a64_CI ("7ikeep01"), M_Idx, Found);
                     when 3 =>
                        Next_Rig := Rig_Human;
                        Find_Map_By_Hash (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Fnv1a64_CI ("ashes:southgate2"), M_Idx, Found);
                     when 4 =>
                        Next_Rig := Rig_Human;
                        Find_Map_By_Hash (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Fnv1a64_CI ("pillars:strafkolonie"), M_Idx, Found);
                     when 5 =>
                        Next_Rig := Rig_ShaAhoul;
                        Find_Map_By_Hash (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Fnv1a64_CI ("days:village08"), M_Idx, Found);
                     when 6 =>
                        Next_Rig := Rig_Human;
                        Find_Map_By_Hash (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Fnv1a64_CI ("kingdoms:catheahome"), M_Idx, Found);
                     when 7 =>
                        Next_Rig := Rig_Human;
                        Find_Map_By_Hash (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Fnv1a64_CI ("caves:start"), M_Idx, Found);
                     when 8 =>
                        Next_Rig := Rig_Dwarf;
                        Find_Map_By_Hash (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Fnv1a64_CI ("rise:cavecell"), M_Idx, Found);
                     when others =>
                        Find_Map_By_Hash32 (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Arg, M_Idx, Found);
                  end case;
                  if Found and then M_Idx < Pak_Header_Cache.Maps_Count then
                     S.Campaign.Rig_Override := Next_Rig;
                     Load_Map_Internal (Ctx, S, M_Idx);
                     Set_Status (S, "Loaded Mod/Campaign Map", "Mod-/Kampagnenkarte geladen");
                  else
                     Ok := False;
                     Set_Status (S, "Invalid map destination", "Ungültiges Kartenziel");
                  end if;
               else
                  Ok := False;
                  Set_Status (S, "Invalid map destination", "Ungültiges Kartenziel");
               end if;
            when 2 =>
               Switch_Class (S.Campaign, U8 (Arg mod 3));
               Apply_Class_Base_Stats (S.Hero_Base, S.Campaign.Hero_Class);
               S.Has_Hero_Base := True;
               Get_Entity (Player_Ent, P_Rec, Ok);
               if Ok then
                  P_Rec.Base_Stats := S.Hero_Base;
                  Set_Entity (Player_Ent, P_Rec, Ok);
               end if;
               Refresh_Hero_Stats (Ctx, S);
               Set_Status (S, "Class Switched via Trainer Mod", "Klasse über Mod gewechselt");
            when 3 =>
               Bridge_Imprisonment_Transition (S.Campaign, S.Gear);
               Refresh_Hero_Stats (Ctx, S);
               Set_Status (S, "Tier 2 Bridge: Gear Sealed in Imprisonment Vault", "Tier-2-Brücke: Ausrüstung im Kerker-Tresor");
            when 4 =>
               Recover_From_Imprisonment_Vault (S.Campaign, S.Gear);
               Refresh_Hero_Stats (Ctx, S);
               Set_Status (S, "Recovered Gear from Imprisonment Vault", "Ausrüstung aus Kerker-Tresor zurückerhalten");
            when 5 =>
               Get_Entity (Player_Ent, P_Rec, Ok);
               if not S.Campaign.In_Chronicle then
                  if Ok then
                     S.Hero_Base := P_Rec.Base_Stats;
                     S.Has_Hero_Base := True;
                  end if;
                  Enter_Library_Chronicle (S.Campaign, P_Rec.Base_Stats, Rig_Elf);
                  Refresh_Hero_Stats (Ctx, S);
                  Set_Status (S, "Tier 3 Chronicle: Descendant Elf Rig Active", "Tier-3-Chronik: Elfen-Erbe aktiv");
               else
                  Exit_Library_Chronicle (S.Campaign, Tmp_S);
                  S.Hero_Base := Tmp_S;
                  S.Has_Hero_Base := True;
                  if Ok then
                     P_Rec.Base_Stats := Tmp_S;
                     Set_Entity (Player_Ent, P_Rec, Ok);
                  end if;
                  Refresh_Hero_Stats (Ctx, S);
                  Set_Status (S, "Exited Library Chronicle to Parent Hero", "Bibliotheks-Chronik verlassen");
               end if;
            when 6 =>
               Rotate_Overrun_Sector (S.Campaign, S.Rng_Seed);
               Set_Status (S, "Overrun Sector Rotated", "Überrannten Sektor rotiert");
            when 7 =>
               if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address then
                  M_Idx := Map_Index_For_Id (Ctx, U32 (S.Campaign.Overrun_Sector_Map));
               else
                  M_Idx := Invalid_Asset_Id;
               end if;
               if Has_Pak_Cache and then M_Idx < Pak_Header_Cache.Maps_Count then
                  if M_Idx <= U32 (U16'Last) then
                     S.Campaign.Overrun_Sector_Map := U16 (M_Idx);
                  end if;
                  Load_Map_Internal (Ctx, S, M_Idx);
                  if not Is_Overrun_Map (S.Campaign, U16 (S.Cur_Map_Idx)) then
                     S.Campaign.Overrun_Sector_Map := U16 (S.Cur_Map_Idx);
                  end if;
                  Set_Status (S, "Entered Sha'ahoul Overrun Sector!", "Überrannten Sha'ahoul-Sektor betreten!");
               else
                  Ok := False;
                  Set_Status (S, "Invalid map destination", "Ungültiges Kartenziel");
               end if;
            when 8 =>
               Collect_Ward_Sigil (S.Campaign);
               if S.Campaign.Ward_Sigils >= 3 and then Arg > 0 then
                  Open_Uber_Raid (S.Campaign, (if Arg = 2 then Uber_Thance_Lich_Council else Uber_Astral_Mithras), Ok);
                  if Ok then
                     Get_Entity (Player_Ent, P_Rec, Found);
                     if Found then
                        declare
                           UX : I32 := P_Rec.X_Px + 96;
                           UY : I32 := P_Rec.Y_Px + 48;
                        begin
                           Snap_To_Walkable (Ctx, S, UX, UY);
                           Alloc_Entity (Kind_Enemy, H, Found);
                           if Found then
                              Get_Entity (H, E_Rec, Found);
                              if Found then
                                 E_Rec.X_Px := UX; E_Rec.Y_Px := UY;
                                 E_Rec.Target_X := UX; E_Rec.Target_Y := UY;
                                 E_Rec.Is_Unique_Boss := True; E_Rec.Is_Champion := True;
                                 E_Rec.Champ_Trait := (if Arg = 2 then Champ_Mana_Burn else Champ_Extra_Fast);
                                 E_Rec.Max_Hp := Dynamic_TP_Scaling (S.Campaign, (if Arg = 2 then 140 else 120));
                                 E_Rec.Hp := E_Rec.Max_Hp;
                                 E_Rec.Tint_Rgb565 := (if Arg = 2 then 16#791F# else 16#F81F#);
                                 E_Rec.Pox_Asset_Id := (if S.Player_Pox_Id /= Invalid_Asset_Id then S.Player_Pox_Id else 0);
                                 E_Rec.Facing := 5;
                                 E_Rec.Frame_Idx := Idle_Frame_For (Ctx, E_Rec.Pox_Asset_Id, E_Rec.Facing);
                                 Set_Entity (H, E_Rec, Found);
                                 if Found then
                                    Push_Fx (S, E_Rec.X_Px, E_Rec.Y_Px, E_Rec.Max_Hp, Kind => 1);
                                 else
                                    Free_Entity (H);
                                 end if;
                              else
                                 Free_Entity (H);
                              end if;
                           end if;
                        end;
                     end if;
                     if Found then
                        Set_Status (S, "3-Sigil Uber Raid Opened!", "3-Siegel-Über-Schlachtzug geöffnet!");
                     else
                        S.Campaign.Active_Uber := Uber_None;
                        S.Campaign.Ward_Sigils := 3;
                        Ok := False;
                        Set_Status (S, "Could not spawn Uber Boss", "Über-Boss konnte nicht erscheinen");
                     end if;
                  end if;
               else
                  Set_Status (S, "Ward Sigil Collected (3 opens Uber Raid)", "Wachtsiegel gesammelt (3 für Über-Raid)");
               end if;
            when 9 =>
               Advance_Difficulty (S.Campaign, Ok);
               if Ok then Pending_Closing_Movie := True; end if;
               if not Ok then
                  S.Campaign.Difficulty := Siege;
                  Ok := True;
               end if;
               Set_Status (S, "Difficulty Tier Changed", "Schwierigkeitsgrad gewechselt");
            when 10 =>
               Get_Entity (Player_Ent, P_Rec, Ok);
               if Ok then
                  if P_Rec.Recovery_Ticks > 0 or else P_Rec.CC_Ticks > 0 then
                     Buffer_Action_During_Stun (P_Rec, In_Skill_1);
                  end if;
                  for Slot in 0 .. Max_Entities - 1 loop
                     if Slot_Is_Valid (U16 (Slot)) then
                        H := Slot_Handle (U16 (Slot));
                        Get_Entity (H, E_Rec, Found);
                        if Found and then E_Rec.Kind = Kind_Enemy and then E_Rec.Hp > 0 then
                           Apply_Hit (S.Campaign.Ruleset, S.Combat, S.Rng_Seed, P_Rec, E_Rec, 18, 4, True, FDmg, TCC);
                           Push_Fx (S, E_Rec.X_Px, E_Rec.Y_Px, FDmg,
                             Kind => (if TCC /= 0 or else FDmg >= 18 then 1 else 0));
                           E_Rec.Tint_Rgb565 := 16#FA42#;
                           Set_Entity (H, E_Rec, Found);
                           if S.Gear.Crowns <= U32'Last - 15 then
                              S.Gear.Crowns := S.Gear.Crowns + 15;
                           else
                              S.Gear.Crowns := U32'Last;
                           end if;
                           if S.Gear.Monster_Trophies < U16'Last then
                              S.Gear.Monster_Trophies := S.Gear.Monster_Trophies + 1;
                           end if;
                           exit;
                        end if;
                     end if;
                  end loop;
                  Set_Entity (Player_Ent, P_Rec, Ok);
                  Set_Status (S, "Combat Strike!", "Kampfschlag!");
               end if;
            when others =>
               Ok := False;
         end case;
         Touch_Hud (S);
         return C_Bool (Ok);
      end;
   end C_Trigger_Campaign_Action;

   function C_Get_Status_Msg
     (Lang    : U8;
      Out_Buf : System.Address;
      Cap     : U32) return U32
   is
   begin
      if Save_Ptr = System.Null_Address then return 0; end if;
      declare S : Save_World_Record with Address => Save_Ptr, Import => True; begin
         if Lang = 1 then
            return Copy_Buf_To_C (S.Status_DE, S.Status_DE_Len, Out_Buf, Cap);
         else
            return Copy_Buf_To_C (S.Status_EN, S.Status_EN_Len, Out_Buf, Cap);
         end if;
      end;
   end C_Get_Status_Msg;

   function C_Get_Fog_Gen return U32
     with Export, Convention => C, External_Name => "soa_core_get_fog_gen";
   function C_Get_Fog_Gen return U32 is (Fog_Gen);

   procedure C_Get_Fog_Grid (Out_Ptr : System.Address; Out_W : System.Address; Out_H : System.Address) is
   begin
      Parity_Api.Get_Fog_Grid (Out_Ptr, Out_W, Out_H);
   end C_Get_Fog_Grid;

   function C_Get_Hero_Rig_Layers (Out_17 : System.Address) return U32 is
   begin
      return Parity_Api.Get_Hero_Rig_Layers (Out_17);
   end C_Get_Hero_Rig_Layers;

   function C_Get_Equip_Items (Out_17 : System.Address) return U32 is
   begin
      return Parity_Api.Get_Equip_Items (Out_17);
   end C_Get_Equip_Items;

   function C_Get_Backpack_Items (Out_Arr : System.Address; Cap : U32) return U32 is
   begin
      return Parity_Api.Get_Backpack_Items (Out_Arr, Cap);
   end C_Get_Backpack_Items;

   function C_Get_Ground_Items (Out_Arr : System.Address; Cap : U32) return U32 is
   begin
      return Parity_Api.Get_Ground_Items (Out_Arr, Cap);
   end C_Get_Ground_Items;

   function C_Get_Item_Effective_Stats
     (Zone, Idx : U8; Out_Min, Out_Max, Out_Def, Out_Res_Pct, Out_Charm : System.Address) return C_Bool is
   begin
      return Parity_Api.Get_Item_Effective_Stats (Zone, Idx, Out_Min, Out_Max, Out_Def, Out_Res_Pct, Out_Charm);
   end C_Get_Item_Effective_Stats;

   function C_Is_Container_Open return U8 is
   begin
      return Parity_Api.Is_Container_Open;
   end C_Is_Container_Open;

   procedure C_Close_Container is
   begin
      Parity_Api.Close_Container;
   end C_Close_Container;

   function C_Get_Container_Items (Out_Arr : System.Address; Cap : U32) return U32 is
   begin
      return Parity_Api.Get_Container_Items (Out_Arr, Cap);
   end C_Get_Container_Items;

   function C_Container_Take (Slot_Idx : U8) return C_Bool is
   begin
      return Parity_Api.Container_Take (Slot_Idx);
   end C_Container_Take;

   function C_Container_Take_All return C_Bool is
   begin
      return Parity_Api.Container_Take_All;
   end C_Container_Take_All;

   procedure C_Get_Container_Grid (Out_W, Out_H : System.Address) is
   begin
      Parity_Api.Get_Container_Grid (Out_W, Out_H);
   end C_Get_Container_Grid;

   function C_Container_Put_Backpack (Bp_Idx : U8) return C_Bool is
   begin
      return Parity_Api.Container_Put_Backpack (Bp_Idx);
   end C_Container_Put_Backpack;

   function C_Container_Put_All return C_Bool is
   begin
      return Parity_Api.Container_Put_All;
   end C_Container_Put_All;

   function C_Inv_Equip_Backpack (Bp_Idx : U8) return C_Bool is
   begin
      return Parity_Api.Inv_Equip_Backpack (Bp_Idx);
   end C_Inv_Equip_Backpack;

   function C_Inv_Unequip_Slot (Equip_Slot : U8) return C_Bool is
   begin
      return Parity_Api.Inv_Unequip_Slot (Equip_Slot);
   end C_Inv_Unequip_Slot;

   function C_Inv_Drop_Backpack (Bp_Idx : U8) return C_Bool is
   begin
      return Parity_Api.Inv_Drop_Backpack (Bp_Idx);
   end C_Inv_Drop_Backpack;

   function C_Inv_Move_Backpack (Bp_Idx, GX, GY : U8) return C_Bool is
   begin
      return Parity_Api.Inv_Move_Backpack (Bp_Idx, GX, GY);
   end C_Inv_Move_Backpack;

   function C_Pickup_Ground_Idx (Idx : U8) return C_Bool is
   begin
      return Parity_Api.Pickup_Ground_Idx (Idx);
   end C_Pickup_Ground_Idx;

   function C_Interact_At (World_X : I32; World_Y : I32) return C_Bool is
   begin
      if Save_Ptr = Null_Address then return C_Bool'(False); end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         Was_Direct : constant Boolean := S.Direct_Move_X /= 0 or else S.Direct_Move_Y /= 0;
         Result : constant C_Bool := Parity_Api.Interact_At (World_X, World_Y);
      begin
         if Was_Direct and then S.Direct_Move_X = 0 and then S.Direct_Move_Y = 0 then
            Direct_Move_Accum := 0;
            Pending_Quick_Heal := False;
         end if;
         return Result;
      end;
   end C_Interact_At;

   procedure C_Get_Vault_Span (Out_Ptr : System.Address; Out_Bytes : System.Address) is
   begin
      if Out_Ptr /= System.Null_Address then
         declare P : System.Address with Address => Out_Ptr, Import => True; begin P := SoA.Arenas.Vault_Addr; end;
      end if;
      if Out_Bytes /= System.Null_Address then
         declare B : U32 with Address => Out_Bytes, Import => True; begin B := SoA.Items.Vault_Byte_Size; end;
      end if;
   end C_Get_Vault_Span;

   procedure C_Get_Save_Span (Out_Ptr : System.Address; Out_Bytes : System.Address) is
   begin
      if Out_Ptr /= System.Null_Address then
         declare P : System.Address with Address => Out_Ptr, Import => True; begin P := Save_Ptr; end;
      end if;
      if Out_Bytes /= System.Null_Address then
         declare B : U32 with Address => Out_Bytes, Import => True; begin B := U32 (Save_World_Record'Size / 8); end;
      end if;
   end C_Get_Save_Span;

   function C_Validate_Save_Buffer (Buf : System.Address; Byte_Len : U32) return C_Bool is
   begin
      if Buf = System.Null_Address
        or else Byte_Len /= U32 (Save_World_Record'Size / 8)
        or else To_Integer (Buf) mod Integer_Address (Save_World_Record'Alignment) /= 0
      then
         return C_Bool'(False);
      end if;
      declare
         S : Save_World_Record with Address => Buf, Import => True;
         Pak_Base : System.Address := Null_Address;
         Pak_Size : U64 := 0;

         function Valid_Item (It : Item_Instance) return Boolean is
           (Valid_Item_With_Pak (Pak_Base, Pak_Size, Pak_Header_Cache, Has_Pak_Cache, It));

         function Valid_Equipped_Slot (It : Item_Instance; Slot : Equip_Slot) return Boolean is
            IR : Item_Record;
            Ok : Boolean;
         begin
            if Is_Charm (It) or else not Valid_Item (It) then
               return False;
            end if;
            if Has_Pak_Cache and then Pak_Base /= Null_Address then
               Read_Item_Record (Pak_Base, Pak_Size, Pak_Header_Cache, U32 (It.Base_Id), IR, Ok);
               if not Ok then
                  return False;
               elsif IR.Slots_Mask /= 0 then
                  return (IR.Slots_Mask and Shift_Left (U32'(1), Natural (Slot))) /= 0;
               else
                  return (case IR.Item_Type is
                             when 0 | 1 => Slot = Slot_Weapon,
                             when 6 => Slot = Slot_Shield,
                             when 2 => Slot = Slot_Chest1 or else Slot = Slot_Chest3,
                             when others => Slot = Slot_Chest1);
               end if;
            end if;
            return True;
         end Valid_Equipped_Slot;
      begin
         if not (S.Campaign.Chapter_Id in 1 .. Max_Chapters
            and then S.Campaign.Ruleset'Valid and then S.Campaign.Difficulty'Valid
            and then S.Campaign.Language'Valid and then S.Campaign.Rig_Override'Valid
            and then S.Campaign.Active_Uber'Valid and then S.Doctrine'Valid
            and then S.Campaign.Hero_Class <= 2 and then S.Screen_Mode <= 2
            and then S.Paused'Valid and then S.Combat_On'Valid and then S.Stealth_Sync'Valid
            and then S.Has_Oathword'Valid and then S.Has_Hero_Base'Valid and then S.Party_Joined'Valid
            and then S.Gear.Alt_Weapon_Present'Valid and then S.Gear.Alt_Shield_Present'Valid
            and then S.Gear.Using_Alt_Set'Valid
            and then S.Merchant_Open'Valid and then S.Auto_Pickup'Valid and then S.Arpg_Starter_Granted'Valid
            and then S.Active_Quest_Count <= S.Active_Quests'Length
            and then S.Adventure_Count <= S.Adventure_Log'Length
            and then S.Saved_Container_Count <= Max_Saved_Containers
            and then (S.Active_Container < Max_Containers or else S.Active_Container = 255)
            and then S.Campaign.Imprisonment_Trauma'Valid and then S.Campaign.In_Chronicle'Valid
            and then S.Campaign.Recovery_Count <= Max_Recovery_Items
            and then S.Campaign.Parent_Hero.Valid'Valid and then S.Campaign.Parent_Hero.Class_Id <= 2
            and then S.Campaign.Parent_Hero.Saved_Rig_Override'Valid
            and then S.Campaign.Ward_Sigils <= 3 and then S.Campaign.Title_Count <= 128
            and then S.Status_EN_Len'Valid and then S.Status_EN_Len <= S.Status_EN'Length
            and then S.Status_DE_Len'Valid and then S.Status_DE_Len <= S.Status_DE'Length
            and then S.Hero_Shirt_Color <= 5 and then S.Hero_Pants_Color <= 5
            and then S.Hero_Hair_Color <= 3 and then S.Hero_Hair_Style <= 3
            and then S.Hero_Beard <= 1 and then S.Hero_Name_Len <= S.Hero_Name'Length
            and then S.Death_Screen_Id <= 4 and then S.Max_Party_Size <= 4)
         then
            return C_Bool'(False);
         end if;

         if Last_Ctx_Addr /= System.Null_Address then
            declare
               Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
            begin
               Pak_Base := Ctx.Pak_Base;
               Pak_Size := Ctx.Pak_Size;
               if Ctx.Pak_Base /= System.Null_Address and then Has_Pak_Cache
                 and then Pak_Header_Cache.Maps_Count > 0
               then
                  declare
                     Candidate_1 : constant U32 := Map_Index_For_Id (Ctx, S.Cur_Map_Idx);
                     Candidate_2 : constant U32 :=
                       (if S.Cur_Map_Idx < Pak_Header_Cache.Maps_Count then S.Cur_Map_Idx else Invalid_Asset_Id);
                     function Check_Map (M : U32) return Boolean is
                        Cur_Cluster : Pak_Map_Cluster;
                        Cl_Ok : Boolean;
                        Tmp_Ent : Pak_Asset_Entry;
                        Tmp_Hdr : Lvl_Header;
                        Tmp_Ok : Boolean;
                     begin
                        if M = Invalid_Asset_Id then return False; end if;
                        Read_Map_Cluster (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, M, Cur_Cluster, Cl_Ok);
                        if not Cl_Ok then return False; end if;
                        if S.Cur_Lvl_Asset /= Invalid_Asset_Id and then S.Cur_Lvl_Asset /= 0 then
                           if Cur_Cluster.Asset_Id /= S.Cur_Lvl_Asset then return False; end if;
                           Read_Level_Header (Ctx, S.Cur_Lvl_Asset, Tmp_Ent, Tmp_Hdr, Tmp_Ok);
                           if not Tmp_Ok then return False; end if;
                        end if;
                        return True;
                     end Check_Map;
                     begin
                        if not Check_Map (Candidate_1)
                          and then (Candidate_2 = Candidate_1 or else not Check_Map (Candidate_2))
                        then
                           return C_Bool'(False);
                        end if;
                  end;
               elsif S.Cur_Lvl_Asset /= Invalid_Asset_Id and then S.Cur_Lvl_Asset /= 0
               then
                  return C_Bool'(False);
               end if;
            end;
         elsif S.Cur_Lvl_Asset /= Invalid_Asset_Id and then S.Cur_Lvl_Asset /= 0 then
            return C_Bool'(False);
         end if;

         if (S.Gear.Alt_Weapon_Present and then not Valid_Equipped_Slot (S.Gear.Alt_Weapon, Slot_Weapon))
           or else (S.Gear.Alt_Shield_Present and then not Valid_Equipped_Slot (S.Gear.Alt_Shield, Slot_Shield))
           or else (S.Has_Oathword and then not Valid_Item (S.Oathword_Item))
         then
            return C_Bool'(False);
         end if;

         for Slot in Equip_Slot loop
            if not S.Gear.Equip_Present (Slot)'Valid
              or else (S.Gear.Equip_Present (Slot)
                and then not Valid_Equipped_Slot (S.Gear.Equip (Slot), Slot))
            then
               return C_Bool'(False);
            end if;
         end loop;
         for I in S.Gear.Backpack_Used'Range loop
            if not S.Gear.Backpack_Used (I)'Valid
              or else (S.Gear.Backpack_Used (I)
                and then (not Valid_Item (S.Gear.Backpack (I))
                  or else S.Gear.Bp_X (I) >= U8 (SoA.Items.Backpack_W)
                  or else S.Gear.Bp_Y (I) >= U8 (SoA.Items.Backpack_H)))
            then
               return C_Bool'(False);
            end if;

            if S.Gear.Backpack_Used (I) then
               declare
                  Count : Natural := 0;
                  Min_X : Natural := Natural'Last;
                  Max_X : Natural := 0;
                  Min_Y : Natural := Natural'Last;
                  Max_Y : Natural := 0;
               begin
                  for X in S.Gear.Bp_Grid'Range (1) loop
                     for Y in S.Gear.Bp_Grid'Range (2) loop
                        if S.Gear.Bp_Grid (X, Y) = U16 (I) then
                           Count := Count + 1;
                           Min_X := Natural'Min (Min_X, X);
                           Max_X := Natural'Max (Max_X, X);
                           Min_Y := Natural'Min (Min_Y, Y);
                           Max_Y := Natural'Max (Max_Y, Y);
                        end if;
                     end loop;
                  end loop;
                  if Count = 0
                    or else Min_X /= Natural (S.Gear.Bp_X (I))
                    or else Min_Y /= Natural (S.Gear.Bp_Y (I))
                    or else Count /= (Max_X - Min_X + 1) * (Max_Y - Min_Y + 1)
                  then
                     return C_Bool'(False);
                  end if;
                  if Is_Charm (S.Gear.Backpack (I)) then
                     declare
                        Def : constant SoA.Affixes.Charm_Def := SoA.Affixes.Get_Charm (U8 (S.Gear.Backpack (I).Affix_Prefix));
                        Box_W : constant Natural := Max_X - Min_X + 1;
                        Box_H : constant Natural := Max_Y - Min_Y + 1;
                        Legacy_Match : Boolean := False;
                     begin
                        if Has_Pak_Cache and then Pak_Base /= Null_Address then
                           declare
                              Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
                              Leg_W, Leg_H : U16;
                           begin
                              Item_Box (Ctx, S.Gear.Backpack (I).Base_Id, Leg_W, Leg_H, Fallback => 0);
                              Legacy_Match := Leg_W > 0 and then Leg_H > 0
                                and then Box_W = Natural (Leg_W) and then Box_H = Natural (Leg_H);
                           end;
                        end if;
                        if not ((Box_W = 1 and then Box_H = 1)
                                or else (Box_W = Natural (Def.Width) and then Box_H = Natural (Def.Height))
                                or else Legacy_Match)
                        then
                           return C_Bool'(False);
                        end if;
                     end;
                  elsif Has_Pak_Cache and then Pak_Base /= Null_Address then
                     declare
                        Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
                        W, H : U16;
                     begin
                        Item_Box (Ctx, S.Gear.Backpack (I).Base_Id, W, H,
                                  Fallback => 0);
                        if Natural (W) /= Max_X - Min_X + 1 or else Natural (H) /= Max_Y - Min_Y + 1 then
                           return C_Bool'(False);
                        end if;
                     end;
                  end if;
               end;
            end if;
         end loop;
         for I in S.Gear.Reliquary_Used'Range loop
            if not S.Gear.Reliquary_Used (I)'Valid then
               return C_Bool'(False);
            end if;

            if S.Gear.Reliquary_Used (I) then
               if not Is_Charm (S.Gear.Reliquary (I)) or else not Valid_Item (S.Gear.Reliquary (I)) then
                  return C_Bool'(False);
               end if;
               declare
                  Def : constant SoA.Affixes.Charm_Def :=
                    SoA.Affixes.Get_Charm (U8 (S.Gear.Reliquary (I).Affix_Prefix));
                  Count : Natural := 0;
                  Min_X : Natural := Natural'Last;
                  Max_X : Natural := 0;
                  Min_Y : Natural := Natural'Last;
                  Max_Y : Natural := 0;
               begin
                  for X in S.Gear.Rel_Grid'Range (1) loop
                     for Y in S.Gear.Rel_Grid'Range (2) loop
                        if S.Gear.Rel_Grid (X, Y) = U8 (I) then
                           Count := Count + 1;
                           Min_X := Natural'Min (Min_X, X);
                           Max_X := Natural'Max (Max_X, X);
                           Min_Y := Natural'Min (Min_Y, Y);
                           Max_Y := Natural'Max (Max_Y, Y);
                        end if;
                     end loop;
                  end loop;
                  if Count = 0
                    or else Max_X - Min_X + 1 /= Natural (Def.Width)
                    or else Max_Y - Min_Y + 1 /= Natural (Def.Height)
                    or else Count /= (Max_X - Min_X + 1) * (Max_Y - Min_Y + 1)
                  then
                     return C_Bool'(False);
                  end if;
               end;
            end if;
         end loop;
         for X in S.Gear.Bp_Grid'Range (1) loop
            for Y in S.Gear.Bp_Grid'Range (2) loop
               declare
                  Cell : constant U16 := S.Gear.Bp_Grid (X, Y);
               begin
                  if Cell /= Invalid_Idx_U16
                    and then (Cell >= U16 (SoA.Items.Max_Backpack_Items)
                      or else not S.Gear.Backpack_Used (Natural (Cell)))
                  then
                     return C_Bool'(False);
                  end if;
               end;
            end loop;
         end loop;
         for X in S.Gear.Rel_Grid'Range (1) loop
            for Y in S.Gear.Rel_Grid'Range (2) loop
               declare
                  RCell : constant U8 := S.Gear.Rel_Grid (X, Y);
               begin
                  if RCell /= 255
                    and then (RCell >= U8 (SoA.Items.Max_Reliquary)
                      or else not S.Gear.Reliquary_Used (Natural (RCell)))
                  then
                     return C_Bool'(False);
                  end if;
               end;
            end loop;
         end loop;
         for I in 0 .. Natural (S.Campaign.Recovery_Count) - 1 loop
            if not Valid_Item (S.Campaign.Recovery_Vault (I)) then
               return C_Bool'(False);
            end if;
         end loop;

         for I in 0 .. Natural (S.Active_Quest_Count) - 1 loop
            if S.Active_Quests (I) = 0 then
               return C_Bool'(False);
            end if;
            for J in 0 .. I - 1 loop
               if S.Active_Quests (J) = S.Active_Quests (I) then
                  return C_Bool'(False);
               end if;
            end loop;
         end loop;
         for I in 0 .. Natural (S.Adventure_Count) - 1 loop
            if S.Adventure_Log (I) = 0 then
               return C_Bool'(False);
            end if;
            for J in 0 .. I - 1 loop
               if S.Adventure_Log (J) = S.Adventure_Log (I) then
                  return C_Bool'(False);
               end if;
            end loop;
         end loop;

         declare
            type Cand_Ok_Mat is array (0 .. Max_Saved_Containers - 1, 0 .. 1) of Boolean;
            type Cand_Map_Mat is array (0 .. Max_Saved_Containers - 1, 0 .. 1) of U32;
            Cand_Ok : Cand_Ok_Mat := (others => (others => False));
            Cand_Map : Cand_Map_Mat := (others => (others => Invalid_Asset_Id));
            Assigned : array (0 .. Max_Saved_Containers - 1) of Integer := (others => -1);
         begin
         for I in 0 .. Natural (S.Saved_Container_Count) - 1 loop
            declare
               Saved : Saved_Container renames S.Saved_Containers (I);
               Grid_W, Grid_H : Natural := 14;
               function Check_Items (GW, GH : Natural) return Boolean is
                  Occ : Cont_Occ_Grid := (others => (others => False));
                  Placed_Count : Natural := 0;
                  Overflow_Count : Natural := 0;
                  function Valid_Dimensions (J : Natural) return Boolean is
                  begin
                     if Is_Charm (Saved.Items (J)) then
                        declare
                           Def : constant SoA.Affixes.Charm_Def := SoA.Affixes.Get_Charm (U8 (Saved.Items (J).Affix_Prefix));
                           CW : constant Natural := Natural'Min (GW, Natural (Def.Width));
                           CH : constant Natural := Natural'Min (GH, Natural (Def.Height));
                           Legacy_Match : Boolean := False;
                        begin
                           if Has_Pak_Cache and then Pak_Base /= Null_Address then
                              declare
                                 IR : Item_Record;
                                 IR_Ok : Boolean;
                              begin
                                 Read_Item_Record (Pak_Base, Pak_Size, Pak_Header_Cache,
                                                   U32 (Saved.Items (J).Base_Id), IR, IR_Ok);
                                 Legacy_Match := IR_Ok and then
                                   ((Natural (Saved.Item_W (J)) = Natural'Max (1, Natural'Min (GW,
                                      Natural'Min (Natural (Backpack_W), Natural (IR.Inv_W))))
                                     and then Natural (Saved.Item_H (J)) = Natural'Max (1, Natural'Min (GH,
                                      Natural'Min (Natural (Backpack_H), Natural (IR.Inv_H)))))
                                    or else
                                    (Natural (Saved.Item_W (J)) = Natural'Max (1, Natural'Min (GW, Natural (IR.Inv_W)))
                                     and then Natural (Saved.Item_H (J)) = Natural'Max (1, Natural'Min (GH, Natural (IR.Inv_H)))));
                              end;
                           end if;
                           if not ((Saved.Item_W (J) = 1 and then Saved.Item_H (J) = 1)
                                   or else (Natural (Saved.Item_W (J)) = CW and then Natural (Saved.Item_H (J)) = CH)
                                   or else Legacy_Match)
                           then
                              return False;
                           end if;
                        end;
                     elsif Has_Pak_Cache and then Pak_Base /= Null_Address then
                        declare
                           IR : Item_Record;
                           IR_Ok : Boolean;
                        begin
                           Read_Item_Record (Pak_Base, Pak_Size, Pak_Header_Cache,
                                             U32 (Saved.Items (J).Base_Id), IR, IR_Ok);
                           if not IR_Ok then
                              return False;
                           end if;
                           declare
                              Bp_W : constant Natural := Natural'Max (1, Natural'Min (GW, Natural'Min (Natural (Backpack_W), Natural (IR.Inv_W))));
                              Bp_H : constant Natural := Natural'Max (1, Natural'Min (GH, Natural'Min (Natural (Backpack_H), Natural (IR.Inv_H))));
                              Leg_W : constant Natural := Natural'Max (1, Natural'Min (GW, Natural (IR.Inv_W)));
                              Leg_H : constant Natural := Natural'Max (1, Natural'Min (GH, Natural (IR.Inv_H)));
                           begin
                              return (Natural (Saved.Item_W (J)) = Bp_W and then Natural (Saved.Item_H (J)) = Bp_H)
                                or else (Natural (Saved.Item_W (J)) = Leg_W and then Natural (Saved.Item_H (J)) = Leg_H);
                           end;
                        end;
                     end if;
                     return True;
                  end Valid_Dimensions;
               begin
                  for J in 0 .. Natural (Saved.Item_Count) - 1 loop
                     if not Valid_Item (Saved.Items (J)) then
                        return False;
                     end if;
                     if Saved.Item_X (J) = 255 and then Saved.Item_Y (J) = 255 then
                        if Natural (Saved.Item_W (J)) not in 1 .. GW or else Natural (Saved.Item_H (J)) not in 1 .. GH
                          or else not Valid_Dimensions (J)
                        then
                           return False;
                        end if;
                        Overflow_Count := Overflow_Count + 1;
                     elsif Saved.Item_W (J) = 0 and then Saved.Item_H (J) = 0 then
                        if Natural (Saved.Item_X (J)) > GW or else Natural (Saved.Item_Y (J)) > GH then
                           return False;
                        end if;
                     else
                        if Natural (Saved.Item_W (J)) not in 1 .. GW or else Natural (Saved.Item_H (J)) not in 1 .. GH
                          or else not Valid_Dimensions (J)
                          or else Natural (Saved.Item_X (J)) + Natural (Saved.Item_W (J)) > GW
                          or else Natural (Saved.Item_Y (J)) + Natural (Saved.Item_H (J)) > GH
                        then
                           return False;
                        end if;
                        for X in Natural (Saved.Item_X (J)) .. Natural (Saved.Item_X (J)) + Natural (Saved.Item_W (J)) - 1 loop
                           for Y in Natural (Saved.Item_Y (J)) .. Natural (Saved.Item_Y (J)) + Natural (Saved.Item_H (J)) - 1 loop
                              if Occ (X, Y) then return False; end if;
                              Occ (X, Y) := True;
                           end loop;
                        end loop;
                        Placed_Count := Placed_Count + 1;
                     end if;
                  end loop;
                  if Overflow_Count > 0 then
                     -- (255, 255) is Rebuild_Container_Grid's off-grid overflow sentinel when Spawn_Ground_Item fails; valid only when no free WxH space remains in Occ.
                     if Placed_Count = 0 then return False; end if;
                     for J in 0 .. Natural (Saved.Item_Count) - 1 loop
                        if Saved.Item_X (J) = 255 and then Saved.Item_Y (J) = 255
                          and then Has_Free_Rect (Occ, GW, GH, Natural (Saved.Item_W (J)), Natural (Saved.Item_H (J)))
                        then
                           return False;
                        end if;
                     end loop;
                  end if;
                  return True;
               end Check_Items;
            begin
               for K in 0 .. I - 1 loop
                  if S.Saved_Containers (K).Spawn_Ordinal = Saved.Spawn_Ordinal
                    and then S.Saved_Containers (K).Map_Idx = Saved.Map_Idx
                  then
                     return C_Bool'(False);
                  end if;
               end loop;
               if Saved.Spawn_Ordinal >= 200
                 or else not Saved.Opened'Valid or else Saved.Item_Count > Max_Container_Items
               then
                  return C_Bool'(False);
               end if;
               if Has_Pak_Cache and then Pak_Base /= Null_Address and then Pak_Header_Cache.Maps_Count > 0 then
                  declare
                     Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
                     Candidate_1 : constant U32 := Map_Index_For_Id (Ctx, Saved.Map_Idx);
                     Candidate_2 : constant U32 :=
                       (if Saved.Map_Idx < Pak_Header_Cache.Maps_Count then Saved.Map_Idx else Invalid_Asset_Id);
                     procedure Lookup_Container_Grid
                       (Cand_Idx : U32; Found : out Boolean; GW, GH : out Natural) is
                        M_Rec : Pak_Map_Cluster;
                        L_Ent : Pak_Asset_Entry;
                        L_Hdr : Lvl_Header;
                        L_Ok : Boolean;
                     begin
                        Found := False;
                        GW := 0;
                        GH := 0;
                        if Cand_Idx = Invalid_Asset_Id then return; end if;
                        Read_Map_Cluster (Pak_Base, Pak_Size, Pak_Header_Cache, Cand_Idx, M_Rec, L_Ok);
                        if not L_Ok then return; end if;
                        Read_Level_Header (Ctx, M_Rec.Asset_Id, L_Ent, L_Hdr, L_Ok);
                        if not L_Ok
                          or else Saved.Spawn_Ordinal >= L_Hdr.Spawn_Count
                          or else not Span_In_Bounds (U64 (L_Hdr.Spawns_Off) + U64 (Saved.Spawn_Ordinal) * 80, 80, U64 (L_Ent.Size))
                        then return; end if;
                        declare
                           LS : Lvl_Spawn with Address => Ctx.Pak_Base + Storage_Offset
                             (L_Ent.Offset + U64 (L_Hdr.Spawns_Off) + U64 (Saved.Spawn_Ordinal) * 80), Import => True;
                        begin
                           if LS.Kind /= 4 then return; end if;
                           GW := Natural ((if (LS.Pad0 and 16#FF#) = 0 then 7 else U16'Min (LS.Pad0 and 16#FF#, 7)) * 2);
                           GH := Natural ((if (Shift_Right (LS.Pad0, 8) and 16#FF#) = 0 then 7 else U16'Min (Shift_Right (LS.Pad0, 8) and 16#FF#, 7)) * 2);
                        end;
                        Found := True;
                     end Lookup_Container_Grid;
                     Found : Boolean := False;
                  begin
                     Lookup_Container_Grid (Candidate_1, Found, Grid_W, Grid_H);
                     if Found and then Check_Items (Grid_W, Grid_H) then
                        Cand_Ok (I, 0) := True;
                        Cand_Map (I, 0) := Candidate_1;
                     end if;
                     if Candidate_2 /= Candidate_1 then
                        Lookup_Container_Grid (Candidate_2, Found, Grid_W, Grid_H);
                        if Found and then Check_Items (Grid_W, Grid_H) then
                           Cand_Ok (I, 1) := True;
                           Cand_Map (I, 1) := Candidate_2;
                        end if;
                     end if;
                  end;
               elsif Check_Items (14, 14) then
                  Cand_Ok (I, 0) := True;
                  Cand_Map (I, 0) := Saved.Map_Idx;
               end if;
               if not Cand_Ok (I, 0) and then not Cand_Ok (I, 1) then
                  return C_Bool'(False);
               end if;
            end;
         end loop;
         for Start in 0 .. Natural (S.Saved_Container_Count) - 1 loop
            declare
               Visited : array (0 .. Max_Saved_Containers - 1) of Boolean := (others => False);
               Parent : array (0 .. Max_Saved_Containers - 1) of Integer := (others => -1);
               Choice : array (0 .. Max_Saved_Containers - 1) of Natural := (others => 0);
               Queue : array (0 .. Max_Saved_Containers - 1) of Natural := (others => 0);
               Head : Natural := 0;
               Tail : Natural := 1;
               Found_End : Integer := -1;
               End_Choice : Natural := 0;
            begin
               Queue (0) := Start;
               Visited (Start) := True;
               while Head < Tail and then Found_End = -1 loop
                  declare
                     U : constant Natural := Queue (Head);
                  begin
                     Head := Head + 1;
                     for C in 0 .. 1 loop
                        if Cand_Ok (U, C) and then Assigned (U) /= C then
                           declare
                              Holder : Integer := -1;
                           begin
                              for K in 0 .. Start - 1 loop
                                 if Assigned (K) in 0 .. 1
                                   and then S.Saved_Containers (K).Spawn_Ordinal = S.Saved_Containers (U).Spawn_Ordinal
                                   and then Cand_Map (K, Natural (Assigned (K))) = Cand_Map (U, C)
                                 then
                                    Holder := Integer (K);
                                    exit;
                                 end if;
                              end loop;
                              if Holder = -1 then
                                 Found_End := Integer (U);
                                 End_Choice := C;
                                 exit;
                              elsif not Visited (Natural (Holder)) then
                                 Visited (Natural (Holder)) := True;
                                 Parent (Natural (Holder)) := Integer (U);
                                 Choice (Natural (Holder)) := C;
                                 Queue (Tail) := Natural (Holder);
                                 Tail := Tail + 1;
                              end if;
                           end;
                        end if;
                     end loop;
                     exit when Found_End /= -1;
                  end;
               end loop;
               if Found_End = -1 then
                  return C_Bool'(False);
               end if;
               declare
                  Cur : Integer := Found_End;
                  New_C : Natural := End_Choice;
               begin
                  while Cur /= -1 loop
                     declare
                        P : constant Integer := Parent (Natural (Cur));
                        Prev_C : constant Natural := Choice (Natural (Cur));
                     begin
                        Assigned (Natural (Cur)) := Integer (New_C);
                        New_C := Prev_C;
                        Cur := P;
                     end;
                  end loop;
               end;
            end;
         end loop;
         end;
         return C_Bool'(True);
      end;
   end C_Validate_Save_Buffer;

   function C_Validate_Vault_Buffer (Buf : System.Address; Byte_Len : U32) return C_Bool is
   begin
      if Last_Ctx_Addr /= Null_Address then
         declare
            Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         begin
            return C_Bool
              (Validate_Vault_Buffer (Buf, Byte_Len, Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Has_Pak_Cache));
         end;
      end if;
      return C_Bool
        (Validate_Vault_Buffer (Buf, Byte_Len, Null_Address, 0, Pak_Header_Cache, False));
   end C_Validate_Vault_Buffer;

   type Spell_Snap is record
      Id, Glyph, Mana, Tp, Myst, Kind, Learned, Buff_Slot : U8 := 0;
      Cooldown, Remaining, Buff_Remaining : U16 := 0;
      Power : I16 := 0;
      Name : String (1 .. 40) := (others => Character'Val (0));
      Info : String (1 .. 64) := (others => Character'Val (0));
   end record with Convention => C, Size => 960;
   pragma Compile_Time_Error (Spell_Snap'Size /= 960, "Spell_Snap must be 120 bytes");
   type Spell_Snap_Array is array (1 .. 30) of Spell_Snap with Convention => C;
   type Quick_Bytes is array (0 .. 3) of U8 with Convention => C;

   function C_Get_Spellbook
     (Lang : U8; Out_30, Out_Learned_Mask, Out_Quick_4, Out_Buff_Ticks_10 : System.Address) return U32
   is
   begin
      if Save_Ptr = Null_Address then return 0; end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         if Out_Learned_Mask /= Null_Address then
            declare Mask : U32 with Address => Out_Learned_Mask, Import => True; begin
               Mask := S.Learned_Spells_Mask;
            end;
         end if;
         if Out_Quick_4 /= Null_Address then
            declare Quick : Quick_Bytes with Address => Out_Quick_4, Import => True; begin
               for I in Quick'Range loop
                  Quick (I) := U8 (U16'Min (S.Quick_Skills (I), 255));
               end loop;
            end;
         end if;
         if Out_Buff_Ticks_10 /= Null_Address then
            declare Buff : Buff_Ticks_Array_10 with Address => Out_Buff_Ticks_10, Import => True; begin
               Buff := S.Buff_Ticks;
            end;
         end if;
         if Out_30 /= Null_Address then
            declare Snaps : Spell_Snap_Array with Address => Out_30, Import => True; begin
               for I in Snaps'Range loop
                  declare
                     Def : constant SoA.Spells.Spell_Def := SoA.Spells.Get_Spell (U8 (I));
                     Name : constant BStr := (if Lang = 1 then Def.Name_DE else Def.Name_EN);
                     Info : constant BStr := (if Lang = 1 then Def.Info_DE else Def.Info_EN);
                     Snap : Spell_Snap;
                     N : constant Natural := Natural'Min (Natural (Name.Len), 39);
                     K : constant Natural := Natural'Min (Natural (Info.Len), 63);
                  begin
                     Snap.Id := Def.Id; Snap.Glyph := Def.Glyph_Idx;
                     Snap.Mana := Def.Mana_Cost; Snap.Tp := Def.Tp_Learn_Cost;
                     Snap.Myst := Def.Min_Mysticism;
                     Snap.Kind := U8 (SoA.Spells.Spell_Kind'Pos (Def.Kind));
                     Snap.Learned := (if SoA.Spells.Is_Learned (S.Learned_Spells_Mask, Def.Id) then 1 else 0);
                     Snap.Buff_Slot := Def.Buff_Slot; Snap.Cooldown := Def.Cooldown_Ticks;
                     Snap.Remaining := S.Spell_Cd_30 (I);
                     if Def.Buff_Slot <= 9 then Snap.Buff_Remaining := S.Buff_Ticks (Natural (Def.Buff_Slot)); end if;
                     Snap.Power := Def.Base_Power;
                     Snap.Name (1 .. N) := Name.Data (1 .. N);
                     Snap.Info (1 .. K) := Info.Data (1 .. K);
                     Snaps (I) := Snap;
                  end;
               end loop;
            end;
         end if;
      end;
      return 30;
   end C_Get_Spellbook;

   procedure C_Get_Combat_Details (Out_Det : System.Address) is
      Hero : Entity_Record;
      Ok : Boolean;
   begin
      if Out_Det = Null_Address then return; end if;
      declare
         Bytes : Storage_Array (0 .. 211) with Address => Out_Det, Import => True;
      begin
         Bytes := (others => 0);
      end;
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address
        or else not Has_Pak_Cache
      then return; end if;
      Get_Entity (Player_Ent, Hero, Ok);
      if not Ok then return; end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         Det : Combat_Details_Record with Address => Out_Det, Import => True;
      begin
         Recalculate_Combat_Details
           (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Hero, S.Gear,
            S.Combat_On, S.Buff_Ticks, S.Combat, Det);
      end;
   end C_Get_Combat_Details;

   function C_Learn_Spell (Spell_Id : U8) return C_Bool is
   begin
      if Save_Ptr = Null_Address or else Spell_Id not in 1 .. 30 then return False; end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         Def : constant SoA.Spells.Spell_Def := SoA.Spells.Get_Spell (Spell_Id);
      begin
         if SoA.Spells.Is_Learned (S.Learned_Spells_Mask, Spell_Id)
           or else S.Campaign.Training_Pts < U32 (Def.Tp_Learn_Cost)
           or else S.Combat.Mysticism < I32 (Def.Min_Mysticism)
         then return False; end if;
         S.Campaign.Training_Pts := S.Campaign.Training_Pts - U32 (Def.Tp_Learn_Cost);
         S.Learned_Spells_Mask := SoA.Spells.Learn_Spell (S.Learned_Spells_Mask, Spell_Id);
         S.Hud_Dirty := S.Hud_Dirty + 1;
         return True;
      end;
   end C_Learn_Spell;

   function C_Bind_Quick_Spell (Slot_0_3, Spell_Id : U8) return C_Bool is
   begin
      if Save_Ptr = Null_Address or else Slot_0_3 > 3 or else Spell_Id not in 1 .. 30 then
         return False;
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         if not SoA.Spells.Is_Learned (S.Learned_Spells_Mask, Spell_Id) then return False; end if;
         S.Quick_Skills (Natural (Slot_0_3)) := U16 (Spell_Id);
         S.Hud_Dirty := S.Hud_Dirty + 1;
         return True;
      end;
   end C_Bind_Quick_Spell;

   function C_Respawn_Hero return C_Bool is
      Hero : Entity_Record;
      Ok : Boolean;
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then return False; end if;
      Get_Entity (Player_Ent, Hero, Ok);
      if not Ok or else Hero.Hp > 0 then return False; end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         S.Hero_Frozen := False;
         S.Death_Screen_Id := 0;
         Load_Map_Internal (Ctx, S, S.Cur_Map_Idx);
         Get_Entity (Player_Ent, Hero, Ok);
         if not Ok then return False; end if;
         Hero.Hp := Hero.Max_Hp;
         Hero.Mana := Hero.Max_Mana;
         Set_Entity (Player_Ent, Hero, Ok);
         return C_Bool (Ok);
      end;
   end C_Respawn_Hero;

   Legacy_Save_Bytes : constant U32 := 44_936;
   Legacy_Save_Bytes_V109 : constant U32 := 44_967;
   Legacy_Save_Bytes_V130 : constant U32 := 65_920;
   pragma Compile_Time_Error
     (Save_World_Record'Size > 524_288 * 8,
      "Save_World_Record exceeds 512 KB Save_Slab");

   function C_Get_Legacy_Save_Bytes return U32 is
   begin
      return Legacy_Save_Bytes;
   end C_Get_Legacy_Save_Bytes;

   type SoA_Script_Events_C is record
      Pending_Autosave, Pending_Closing_Movie, Death_Screen_Id, Fade_Ticks : U8;
      Max_Party_Size, Hero_Frozen, Trainer_Open, Reserved : U8;
   end record with Convention => C, Size => 64;

   procedure C_Peek_Script_Events (Out_Ev : System.Address) is
   begin
      if Out_Ev = Null_Address then return; end if;
      declare
         Ev : SoA_Script_Events_C with Address => Out_Ev, Import => True;
      begin
         Ev := (Boolean'Pos (Pending_Autosave), Boolean'Pos (Pending_Closing_Movie), 0, 0, 0, 0, Boolean'Pos (Trainer_Open), 0);
         if Save_Ptr /= Null_Address then
            declare
               S : Save_World_Record with Address => Save_Ptr, Import => True;
            begin
               Ev.Death_Screen_Id := S.Death_Screen_Id; Ev.Fade_Ticks := S.Fade_Ticks;
               Ev.Max_Party_Size := S.Max_Party_Size; Ev.Hero_Frozen := Boolean'Pos (S.Hero_Frozen);
            end;
         end if;
      end;
   end C_Peek_Script_Events;

   procedure C_Take_Script_Events (Out_Ev : System.Address) is
   begin
      if Out_Ev = Null_Address then return; end if;
      C_Peek_Script_Events (Out_Ev);
      Pending_Autosave := False; Pending_Closing_Movie := False;
   end C_Take_Script_Events;

   function C_Get_Legacy_Save_Bytes_V109 return U32 is (Legacy_Save_Bytes_V109);
   function C_Get_Legacy_Save_Bytes_V130 return U32 is (Legacy_Save_Bytes_V130);

   type Imported_Stats is array (0 .. 7) of I32 with Convention => C;
   type Imported_Titles is array (0 .. 127) of U16 with Convention => C;
   type Imported_Items is array (0 .. 63) of U16 with Convention => C;
   type Imported_Equip is array (0 .. 16) of U16 with Convention => C;
   type Imported_Container_Items is array (0 .. 23) of U16 with Convention => C;
   type Imported_Container is record
      Map_Idx : U32;
      X, Y : I32;
      Spawn_Ordinal, Container_Idx : U16;
      Opened, Has_Items, Has_Pos, Item_Count : U8;
      Item_Ids : Imported_Container_Items;
   end record with Convention => C, Size => 68 * 8;
   type Imported_Containers is array (0 .. 15) of Imported_Container with Convention => C;
   type Imported_Quests is array (0 .. 31) of U32 with Convention => C;
   type Imported_Adventures is array (0 .. 63) of U32 with Convention => C;
   type Imported_Sav is record
      Magic, Map_Idx : U32;
      Player_X, Player_Y : I32;
      Chapter_Id, Pad0 : U16;
      Hp, Max_Hp, Mana, Max_Mana : I32;
      Crowns, Training_Pts : U32;
      Base_Stats : Imported_Stats;
      Title_Count : U32;
      Title_Ids : Imported_Titles;
      Item_Count : U32;
      Item_Ids : Imported_Items;
      Equip_Count : U32;
      Equip_Ids : Imported_Equip;
      Hero_Name : String (1 .. 25);
      Map_Name : String (1 .. 64);
      Hero_Class, Has_Pos : U8;
      Party_Joined, Has_Party_Joined, Max_Party_Size, Doctrine, Has_Doctrine : U8;
      Stealth_Sync, Has_Stealth_Sync, Has_Companion_Pos, Has_Door_Mask : U8;
      Combat_Mode, Has_Combat_Mode : U8;
      Door_Open_Mask : U64;
      Companion_Hp, Companion_Max_Hp, Companion_X, Companion_Y : I32;
      Death_Screen_Id, Has_Death_Screen, Active_Spell, Has_Active_Spell : U8;
      Fog_Reveal_All, Pad_A, Pad_B, Pad_C : U8;
      Quest_Count : U32;
      Quest_Ids : Imported_Quests;
      Container_Count : U32;
      Containers_In : Imported_Containers;
      Adventure_Count, Adventure_Pad : U32;
      Adventure_Ids : Imported_Adventures;
   end record with Convention => C, Size => 2128 * 8;

   function C_Apply_Imported_Sav (Sav_Ptr : System.Address; Sav_Bytes : U32) return C_Bool is
   begin
      if Sav_Ptr = Null_Address or else Sav_Bytes /= 2128 or else Save_Ptr = Null_Address
        or else Last_Ctx_Addr = Null_Address then return False; end if;
      declare
         Sav : Imported_Sav with Address => Sav_Ptr, Import => True;
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         Lang : constant U8 := (if S.Campaign.Language = Lang_DE then 1 else 0);
         Hero : Entity_Record;
         Ok : Boolean;
         W, H : U16;
         Item : Item_Instance;
         IR : Item_Record;
         Mapping : constant array (0 .. 7) of Stat_Index := (0, 1, 2, 9, 10, 3, 4, 5);
         Title : Title_Record;
         Name : String (1 .. 256);
         N : Natural;
         Fog_Addr : constant System.Address :=
           SoA.Arenas.Arena_Subptr (SoA.Arenas.Level_Addr, SoA.Arenas.Level_Fog_Off);
         Container_Count : constant Natural := Natural (U32'Min (Sav.Container_Count, 16));
         Import_Map : U32 := 0;
         type Container_Match is record
            Map_Id : U32 := 0;
            Ordinal : U16 := Invalid_Idx_U16;
            Cont_Rank : Natural := Max_Containers;
            Loot_Item_Ids : U16_Array_8 := (others => Invalid_Idx_U16);
         end record;
         Matches : array (0 .. 15) of Container_Match;
         Distinct_Count : Natural := 0;
         Curr_Explicit_Opened : array (Containers'Range) of Boolean := (others => False);
         Saved_Explicit_Opened : array (0 .. Max_Saved_Containers - 1) of Boolean := (others => False);

         function Match_Container (IC : Imported_Container; Target_Map : U32) return Container_Match is
            T_Cluster : Pak_Map_Cluster;
            T_Asset : Pak_Asset_Entry;
            T_Hdr : Lvl_Header;
            Read_Ok : Boolean;
            Spawn_Index : Natural := 0;
            Nearest_Dist : Integer_64 := 97;
            Nearest, Indexed : Container_Match;
         begin
            if not Has_Pak_Cache or else Target_Map >= Pak_Header_Cache.Maps_Count then
               return (others => <>);
            end if;
            Read_Map_Cluster (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Target_Map, T_Cluster, Read_Ok);
            if not Read_Ok then return (others => <>); end if;
            Read_Level_Header (Ctx, T_Cluster.Asset_Id, T_Asset, T_Hdr, Read_Ok);
            if not Read_Ok or else T_Hdr.Spawns_Off < 64 then return (others => <>); end if;

            for K in 0 .. Natural'Min (Natural (T_Hdr.Spawn_Count), 200) - 1 loop
               declare
                  Off : constant U64 := U64 (T_Hdr.Spawns_Off) + U64 (K) * 80;
               begin
                  exit when not Span_In_Bounds (Off, 80, U64 (T_Asset.Size))
                    or else not Span_In_Bounds (T_Asset.Offset, Off + 80, Ctx.Pak_Size);
                  declare
                     LS : Lvl_Spawn
                       with Address => Ctx.Pak_Base + Storage_Offset (T_Asset.Offset + Off), Import => True;
                  begin
                     if LS.Kind = 4 then
                        exit when Target_Map = Import_Map and then Spawn_Index = Max_Containers;
                        declare
                           Candidate : constant Container_Match := (T_Cluster.Map_Id, U16 (K), Spawn_Index, LS.Loot_Item_Ids);
                        begin
                           if U16 (K) = IC.Spawn_Ordinal then return Candidate; end if;
                           if IC.Has_Pos /= 0 then
                              declare
                                 Dist : constant Integer_64 := abs (Integer_64 (LS.X) - Integer_64 (IC.X))
                                   + abs (Integer_64 (LS.Y) - Integer_64 (IC.Y));
                              begin
                                 if Dist < Nearest_Dist then
                                    Nearest_Dist := Dist;
                                    Nearest := Candidate;
                                 end if;
                              end;
                           end if;
                           if Spawn_Index = Natural (IC.Container_Idx) then Indexed := Candidate; end if;
                        end;
                        Spawn_Index := Spawn_Index + 1;
                     end if;
                  end;
               end;
            end loop;
            return (if Nearest.Ordinal /= Invalid_Idx_U16 then Nearest else Indexed);
         end Match_Container;

         procedure Rollback_Import is
         begin
            S := Import_Rollback_Save;
            C_Post_Load_Refresh;
         end Rollback_Import;
      begin
         if Sav.Magic /= 16#5341_5631# then return False; end if;
         if Has_Pak_Cache then
            if Sav.Map_Idx < Pak_Header_Cache.Maps_Count then
               Import_Map := Sav.Map_Idx;
            elsif Ctx.Pak_Base /= Null_Address then
               Find_Map_By_Hash (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Fnv1a64_CI ("okeepl2"), Import_Map, Ok);
               if not Ok then Import_Map := 0; end if;
            end if;
         end if;
         for I in 0 .. Container_Count - 1 loop
            declare
               IC : Imported_Container renames Sav.Containers_In (I);
               Target_Map : constant U32 := (if IC.Map_Idx = 16#FFFF_FFFF# then Import_Map else IC.Map_Idx);
            begin
               Matches (I) := Match_Container (IC, Target_Map);
               if Matches (I).Ordinal = Invalid_Idx_U16
                 or else (Target_Map = Import_Map and then Matches (I).Cont_Rank >= Max_Containers)
               then return C_Bool'(False); end if;
               if (for all J in 0 .. I =>
                     J = I or else Matches (J).Map_Id /= Matches (I).Map_Id
                     or else Matches (J).Ordinal /= Matches (I).Ordinal)
               then
                  Distinct_Count := Distinct_Count + 1;
                  if Distinct_Count > Max_Saved_Containers then return C_Bool'(False); end if;
               end if;
            end;
         end loop;
         Import_Rollback_Save := S;
         C_Start_New_Game (Sav.Hero_Class mod 3, 0, 0, Lang);
         if Has_Pak_Cache and then Sav.Map_Idx < Pak_Header_Cache.Maps_Count then
            Load_Map_Internal (Ctx, S, Sav.Map_Idx);
         end if;
         S.Hero_Name := (others => ' '); S.Hero_Name_Len := 0;
         for I in S.Hero_Name'Range loop
            exit when Sav.Hero_Name (I) = Character'Val (0);
            S.Hero_Name (I) := Sav.Hero_Name (I); S.Hero_Name_Len := U8 (I);
         end loop;
         S.Hero_Name_Len := Valid_Utf8_Prefix_Len (S.Hero_Name, Natural (S.Hero_Name_Len));
         S.Hero_Name (Natural (S.Hero_Name_Len) + 1 .. S.Hero_Name'Last) := (others => ' ');
         if S.Hero_Name_Len = 0 then
            S.Hero_Name := "Hero                    ";
            S.Hero_Name_Len := 4;
         end if;
         S.Gear.Crowns := Sav.Crowns; S.Campaign.Training_Pts := Sav.Training_Pts;
         S.Campaign.Chapter_Id := U16'Max (1, U16'Min (Max_Chapters, Sav.Chapter_Id));
         Get_Entity (Player_Ent, Hero, Ok);
         if not Ok then Rollback_Import; return False; end if;
         for I in Mapping'Range loop
            if Sav.Base_Stats (I) >= 0 then
               Hero.Base_Stats (Mapping (I)) := I16 (I32'Min (250, Sav.Base_Stats (I)));
            end if;
         end loop;
         S.Hero_Base := Hero.Base_Stats; S.Has_Hero_Base := True;
         if Sav.Has_Pos /= 0
           and then Sav.Player_X in 32 .. I32 (S.Cur_Map_W) * 64 - 32
           and then Sav.Player_Y in 32 .. I32 (S.Cur_Map_H) * 32 - 32
           and then Is_Walkable_Px (Ctx, S, Sav.Player_X, Sav.Player_Y)
         then
            Hero.X_Px := Sav.Player_X; Hero.Y_Px := Sav.Player_Y;
            Hero.Target_X := Hero.X_Px; Hero.Target_Y := Hero.Y_Px;
         end if;
         Set_Entity (Player_Ent, Hero, Ok);
         if not Ok then Rollback_Import; return False; end if;
         if Sav.Has_Door_Mask /= 0 then
            declare
               Valid_Mask : U64 := 0;
            begin
               for I in Door_Triggers'Range loop
                  if Door_Triggers (I) /= Invalid_Idx_U16 then
                     Valid_Mask := Valid_Mask or Shift_Left (U64'(1), I);
                  end if;
               end loop;
               S.Door_Open_Mask := Sav.Door_Open_Mask and Valid_Mask;
               Blockers_Dirty := True;
            end;
         end if;
         Refresh_Fog (Ctx, S);
         if Sav.Fog_Reveal_All /= 0 and then Last_Fog_Bytes > 0
           and then Fog_Addr /= Null_Address
         then
            declare
               Fog : Storage_Array (0 .. Storage_Offset (Last_Fog_Bytes - 1))
                 with Address => Fog_Addr, Import => True;
            begin
               for I in Fog'Range loop
                  if Fog (I) = 0 then Fog (I) := 1; end if;
               end loop;
            end;
         end if;
         if Sav.Has_Combat_Mode /= 0 then S.Combat_On := Sav.Combat_Mode /= 0; end if;
         if Sav.Has_Death_Screen /= 0 then S.Death_Screen_Id := U8'Min (4, Sav.Death_Screen_Id); end if;
         if Sav.Max_Party_Size in 1 .. 4 then S.Max_Party_Size := Sav.Max_Party_Size; end if;
         if Sav.Has_Party_Joined /= 0 then S.Party_Joined := Sav.Party_Joined /= 0; end if;
         if Sav.Has_Doctrine /= 0 then S.Doctrine := Companion_Doctrine'Val (Sav.Doctrine mod 4); end if;
         if Sav.Has_Stealth_Sync /= 0 then S.Stealth_Sync := Sav.Stealth_Sync /= 0; end if;
         declare
            Comp : Entity_Record;
         begin
            Get_Entity (Companion_Ent, Comp, Ok);
            if Ok then
               Comp.Doctrine := S.Doctrine; Comp.Stealth_Sync_Hold := S.Stealth_Sync;
               if Sav.Has_Companion_Pos /= 0
                 and then Sav.Companion_X in 32 .. I32 (S.Cur_Map_W) * 64 - 32
                 and then Sav.Companion_Y in 32 .. I32 (S.Cur_Map_H) * 32 - 32
                 and then Is_Walkable_Px (Ctx, S, Sav.Companion_X, Sav.Companion_Y)
               then
                  Comp.X_Px := Sav.Companion_X; Comp.Y_Px := Sav.Companion_Y;
               elsif Sav.Has_Pos /= 0 and then S.Party_Joined then
                  Comp.X_Px := Hero.X_Px - 36; Comp.Y_Px := Hero.Y_Px + 24;
                  Snap_To_Walkable (Ctx, S, Comp.X_Px, Comp.Y_Px);
               end if;
               Comp.Target_X := Comp.X_Px; Comp.Target_Y := Comp.Y_Px;
               if Sav.Companion_Max_Hp > 0 then
                  Comp.Max_Hp := Sav.Companion_Max_Hp;
                  if Comp.Hp > Comp.Max_Hp then Comp.Hp := Comp.Max_Hp; end if;
               end if;
               if Sav.Companion_Hp >= 0 then Comp.Hp := I32'Min (Comp.Max_Hp, Sav.Companion_Hp); end if;
               Set_Entity (Companion_Ent, Comp, Ok);
            end if;
         end;
         S.Active_Quests := (others => 0); S.Active_Quest_Count := 0;
         for I in 0 .. Natural (U32'Min (Sav.Quest_Count, 32)) - 1 loop
            if Sav.Quest_Ids (I) /= 0
              and then (for all J in S.Active_Quests'Range => S.Active_Quests (J) /= Sav.Quest_Ids (I))
            then
               S.Active_Quests (Natural (S.Active_Quest_Count)) := Sav.Quest_Ids (I);
               S.Active_Quest_Count := S.Active_Quest_Count + 1;
            end if;
         end loop;
         S.Adventure_Log := (others => 0); S.Adventure_Count := 0;
         for I in 0 .. Natural (U32'Min (Sav.Adventure_Count, 64)) - 1 loop
            if Sav.Adventure_Ids (I) /= 0
              and then (for all J in S.Adventure_Log'Range => S.Adventure_Log (J) /= Sav.Adventure_Ids (I))
            then
               S.Adventure_Log (Natural (S.Adventure_Count)) := Sav.Adventure_Ids (I);
               S.Adventure_Count := S.Adventure_Count + 1;
            end if;
         end loop;
         for I in 0 .. Natural (U32'Min (Sav.Title_Count, 128)) - 1 loop
            Grant_Title_Bit (S, U32 (Sav.Title_Ids (I)));
            if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address and then Pak_Header_Cache.Titles_Count > 0 then
               for J in 0 .. Pak_Header_Cache.Titles_Count - 1 loop
                  Read_Title_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, J, Title, Ok);
                  if Ok and then Title.Title_Id = Sav.Title_Ids (I) then
                     Read_String (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, Title.Name_Str_Id, Lang_EN, Name, N);
                     if N > 0 then
                        declare
                           Spell : constant U8 := SoA.Spells.Spell_Id_From_Title (Name (1 .. N));
                        begin
                           if Spell > 0 then S.Learned_Spells_Mask := SoA.Spells.Learn_Spell (S.Learned_Spells_Mask, Spell); end if;
                        end;
                     end if;
                     exit;
                  end if;
               end loop;
            end if;
         end loop;
         if Sav.Has_Active_Spell /= 0 and then Sav.Active_Spell in 1 .. 30 then
            S.Learned_Spells_Mask := SoA.Spells.Learn_Spell (S.Learned_Spells_Mask, Sav.Active_Spell);
            S.Active_Spell := Sav.Active_Spell;
         end if;
         for I in 0 .. Container_Count - 1 loop
            declare
               IC : Imported_Container renames Sav.Containers_In (I);
               Matched : Container_Match renames Matches (I);
               On_Current_Map : constant Boolean := IC.Map_Idx = 16#FFFF_FFFF# or else IC.Map_Idx = Import_Map;
               Saved_Idx : Natural := Find_Saved_Container (S, Matched.Map_Id, Matched.Ordinal);
               Is_New : constant Boolean := Saved_Idx = Max_Saved_Containers;
               Idx : Natural := Max_Containers;
            begin
               if Matched.Ordinal = Invalid_Idx_U16 then Rollback_Import; return False; end if;
               if On_Current_Map then
                  if S.Cur_Map_Idx /= Matched.Map_Id then Rollback_Import; return False; end if;
                  for CI in Containers'Range loop
                     if Containers (CI).Used and then Containers (CI).Spawn_Ordinal = Matched.Ordinal then
                        Idx := CI;
                        exit;
                     end if;
                  end loop;
                  if Idx = Max_Containers then Rollback_Import; return False; end if;
               end if;
               if Is_New then
                  if S.Saved_Container_Count >= Max_Saved_Containers then Rollback_Import; return False; end if;
                  Saved_Idx := Natural (S.Saved_Container_Count);
                  S.Saved_Containers (Saved_Idx) :=
                    (Map_Idx => Matched.Map_Id, Spawn_Ordinal => Matched.Ordinal, others => <>);
                  S.Saved_Container_Count := S.Saved_Container_Count + 1;
               end if;

               if On_Current_Map then
                  declare
                     C : Container_Slot_Rec renames Containers (Idx);
                     Ent : Entity_Record;
                     Ent_Ok : Boolean;
                  begin
                     if IC.Opened <= 1 then
                        C.Opened := IC.Opened /= 0;
                        Curr_Explicit_Opened (Idx) := True;
                     elsif IC.Opened = 3 and then not Curr_Explicit_Opened (Idx) then
                        C.Opened := True;
                     end if;
                     C.Modified := True;
                     if IC.Has_Items /= 0 then
                        C.Item_Count := 0; C.Items := (others => <>);
                        for J in 0 .. Natural (U8'Min (IC.Item_Count, Max_Container_Items)) - 1 loop
                           if IC.Item_Ids (J) /= 16#FFFF# and then U32 (IC.Item_Ids (J)) < Pak_Header_Cache.Items_Count then
                              C.Items (Natural (C.Item_Count)) := Roll_Item (IC.Item_Ids (J), S.Rng_Seed, S.Campaign.Ruleset);
                              C.Item_Count := C.Item_Count + 1;
                           end if;
                        end loop;
                        Rebuild_Container_Grid (Ctx, Idx);
                     end if;
                     Get_Entity (Slot_Handle (C.Ent_Slot), Ent, Ent_Ok);
                     if Ent_Ok then
                        Ent.Frame_Idx := (if C.Opened then C.Open_Frame else C.Closed_Frame);
                        Set_Entity (Slot_Handle (C.Ent_Slot), Ent, Ent_Ok);
                     end if;
                  end;
               else
                  declare
                     C : Saved_Container renames S.Saved_Containers (Saved_Idx);
                  begin
                     if IC.Opened <= 1 then
                        C.Opened := IC.Opened /= 0;
                        Saved_Explicit_Opened (Saved_Idx) := True;
                     elsif IC.Opened = 3 and then (Is_New or else not Saved_Explicit_Opened (Saved_Idx)) then
                        C.Opened := True;
                     elsif Is_New then
                        C.Opened := False;
                     end if;
                     if IC.Has_Items /= 0 then
                        C.Item_Count := 0; C.Items := (others => <>);
                        C.Item_X := (others => 0); C.Item_Y := (others => 0);
                        C.Item_W := (others => 0); C.Item_H := (others => 0);
                        for J in 0 .. Natural (U8'Min (IC.Item_Count, Max_Container_Items)) - 1 loop
                           if IC.Item_Ids (J) /= 16#FFFF# and then U32 (IC.Item_Ids (J)) < Pak_Header_Cache.Items_Count then
                              C.Items (Natural (C.Item_Count)) := Roll_Item (IC.Item_Ids (J), S.Rng_Seed, S.Campaign.Ruleset);
                              C.Item_Count := C.Item_Count + 1;
                           end if;
                        end loop;
                     elsif Is_New then
                        --  Omitting Items= preserves default chest contents.
                        for Item_Id of Matched.Loot_Item_Ids loop
                           if Item_Id /= 16#FFFF# and then U32 (Item_Id) < Pak_Header_Cache.Items_Count then
                              C.Items (Natural (C.Item_Count)) := Roll_Item (Item_Id, S.Rng_Seed, S.Campaign.Ruleset);
                              C.Item_Count := C.Item_Count + 1;
                           end if;
                        end loop;
                     end if;
                  end;
               end if;
            end;
         end loop;
         Snapshot_Containers (S);
         for I in 0 .. Natural (U32'Min (Sav.Item_Count, 64)) - 1 loop
            if Sav.Item_Ids (I) /= 16#FFFF# and then U32 (Sav.Item_Ids (I)) < Pak_Header_Cache.Items_Count then
               Item := Roll_Item (Sav.Item_Ids (I), S.Rng_Seed, S.Campaign.Ruleset);
               Item_Box (Ctx, Item.Base_Id, W, H); Add_To_Backpack (S.Gear, Item, W, H, Ok);
            end if;
         end loop;
         for I in 0 .. Natural (U32'Min (Sav.Equip_Count, 17)) - 1 loop
            if Sav.Equip_Ids (I) /= 16#FFFF# and then U32 (Sav.Equip_Ids (I)) < Pak_Header_Cache.Items_Count then
               Item := Roll_Item (Sav.Equip_Ids (I), S.Rng_Seed, S.Campaign.Ruleset);
               Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (Item.Base_Id), IR, Ok);
               if Ok and then not Is_Charm (Item) and then (IR.Slots_Mask and Shift_Left (U32'(1), I)) /= 0 then
                  S.Gear.Equip (Equip_Slot (I)) := Item;
                  S.Gear.Equip_Present (Equip_Slot (I)) := True;
               else
                  Item_Box (Ctx, Item.Base_Id, W, H); Add_To_Backpack (S.Gear, Item, W, H, Ok);
               end if;
            end if;
         end loop;
         Refresh_Hero_Stats (Ctx, S);
         Get_Entity (Player_Ent, Hero, Ok);
         if not Ok then Rollback_Import; return False; end if;
         if Sav.Max_Hp > 0 then
            Hero.Max_Hp := Sav.Max_Hp;
            if Hero.Hp > Hero.Max_Hp then Hero.Hp := Hero.Max_Hp; end if;
         end if;
         if Sav.Hp >= 0 then Hero.Hp := I32'Min (Hero.Max_Hp, Sav.Hp); end if;
         if Sav.Max_Mana > 0 then
            Hero.Max_Mana := Sav.Max_Mana;
            if Hero.Mana > Hero.Max_Mana then Hero.Mana := Hero.Max_Mana; end if;
         end if;
         if Sav.Mana >= 0 then Hero.Mana := I32'Min (Hero.Max_Mana, Sav.Mana); end if;
         Set_Entity (Player_Ent, Hero, Ok);
         if not Ok then Rollback_Import; return False; end if;
         S.Screen_Mode := 2; Touch_Hud (S);
         return True;
      end;
   end C_Apply_Imported_Sav;

   procedure C_Post_Load_Refresh is
   begin
      Hp_Regen_Acc := 0;
      Mana_Regen_Acc := 0;
      Forget_Ticks := (others => 0);
      if Save_Ptr /= System.Null_Address and then Last_Ctx_Addr /= System.Null_Address then
         declare
            Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
            S   : Save_World_Record  with Address => Save_Ptr, Import => True;
         begin
            Active_Cache_Idx := Max_Merchant_Caches;
            Merchant_Count := 0;
            Merchant_Stock := (others => <>);
            S.Merchant_Open := False;
            -- Map entities are rebuilt fresh from the .pak on load; summons are not restored.
            for I in Summon_Ticks'Range loop
               if Summon_Slots (I) /= Invalid_Idx_U16 then
                  Free_Entity ((Summon_Slots (I), Summon_Gens (I)));
               end if;
            end loop;
            Summon_Ticks := (others => 0);
            Summon_Slots := (others => Invalid_Idx_U16);
            Summon_Gens := (others => 0);
            Pending_Autosave := False;
            Pending_Closing_Movie := False;
            Trainer_Open := False;
            if S.Learned_Spells_Mask = 0 then
               S.Learned_Spells_Mask := SoA.Spells.Learn_Spell (SoA.Spells.Starter_Spells_Mask, 9);
               for I in S.Quick_Skills'Range loop
                  S.Quick_Skills (I) :=
                    (case S.Quick_Skills (I) is
                       when 1 => 2, when 2 => 1, when 3 => 5, when 4 => 9,
                       when others => S.Quick_Skills (I));
               end loop;
               S.Active_Spell :=
                 (case S.Active_Spell is
                    when 1 => 2, when 2 => 1, when 3 => 5, when 4 => 9,
                    when others => S.Active_Spell);
            end if;
            if S.Max_Party_Size = 0 then S.Max_Party_Size := 3; end if;
            if S.Active_Quest_Count > S.Active_Quests'Length then
               S.Active_Quest_Count := 0;
               S.Active_Quests := (others => 0);
            end if;
            if S.Adventure_Count > S.Adventure_Log'Length then
               S.Adventure_Count := 0;
               S.Adventure_Log := (others => 0);
            end if;
            if S.Saved_Container_Count > Max_Saved_Containers then
               S.Saved_Container_Count := Max_Saved_Containers;
            end if;
            if S.Active_Container >= Max_Containers and then S.Active_Container /= 255 then
               S.Active_Container := 255;
            end if;
            if not S.Status_EN_Len'Valid or else S.Status_EN_Len > S.Status_EN'Length then
               S.Status_EN_Len := 0;
            end if;
            if not S.Status_DE_Len'Valid or else S.Status_DE_Len > S.Status_DE'Length then
               S.Status_DE_Len := 0;
            end if;
            if not S.Campaign.Language'Valid then S.Campaign.Language := Lang_EN; end if;
            if not S.Campaign.Ruleset'Valid then S.Campaign.Ruleset := Classic_Purist; end if;
            if not S.Campaign.Difficulty'Valid then S.Campaign.Difficulty := Siege; end if;
            if not S.Campaign.Rig_Override'Valid then S.Campaign.Rig_Override := Rig_Human; end if;
            if not S.Campaign.Active_Uber'Valid then S.Campaign.Active_Uber := Uber_None; end if;
            if not S.Doctrine'Valid then S.Doctrine := Hold_And_Ambush; end if;
            if S.Campaign.Hero_Class > 2 then S.Campaign.Hero_Class := 0; end if;
            if S.Screen_Mode > 2 then S.Screen_Mode := 2; end if;
            S.Hero_Shirt_Color := U8'Min (S.Hero_Shirt_Color, 5);
            S.Hero_Pants_Color := U8'Min (S.Hero_Pants_Color, 5);
            S.Hero_Hair_Color := U8'Min (S.Hero_Hair_Color, 3);
            S.Hero_Hair_Style := U8'Min (S.Hero_Hair_Style, 3);
            S.Hero_Beard := U8'Min (S.Hero_Beard, 1);
            S.Active_Spell := Clamp_Active_Spell (S.Active_Spell);
            S.Hero_Name_Len := U8'Min (S.Hero_Name_Len, S.Hero_Name'Length);
            S.Hero_Name_Len := Valid_Utf8_Prefix_Len (S.Hero_Name, Natural (S.Hero_Name_Len));
            if S.Hero_Name_Len = 0 then
               S.Hero_Name := "Hero                    ";
            else
               S.Hero_Name (Natural (S.Hero_Name_Len) + 1 .. S.Hero_Name'Last) := (others => ' ');
            end if;
            S.Active_Charm_Mask := 0;
            for C in 0 .. 2 loop
               for I in S.Gear.Reliquary_Used'Range loop
                  if S.Gear.Reliquary_Used (I) and then Is_Charm (S.Gear.Reliquary (I))
                    and then (S.Gear.Reliquary (I).Affix_Prefix = U16 (C) * 4 + 1
                              or else S.Gear.Reliquary (I).Affix_Prefix = U16 (C) + 6)
                  then
                     S.Active_Charm_Mask := S.Active_Charm_Mask or U8 (2 ** C);
                     exit;
                  end if;
               end loop;
            end loop;
            S.Player_Pox_Id := Resolve_Hero_Pox (Ctx);
            Load_Map_Internal (Ctx, S, S.Cur_Map_Idx);
            Refresh_Hero_Stats (Ctx, S);
            Touch_Hud (S);
         end;
      end if;
   end C_Post_Load_Refresh;

end SoA.World;

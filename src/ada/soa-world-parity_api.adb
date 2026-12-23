separate (SoA.World)
package body Parity_Api is

   type SoA_Item_Snap_C is record
      Base_Id          : U16 := 0;
      Inv_W            : U16 := 1;
      Inv_H            : U16 := 1;
      Tint_Rgb565      : U16 := 16#FFFF#;
      Inv_Pox_Asset_Id : U32 := Invalid_Asset_Id;
      Name_Str_Id      : U32 := 0;
      Rarity           : U8  := 0;
      Slot_Or_X        : U8  := 0;
      Grid_Y           : U8  := 0;
      Flags            : U8  := 0;
   end record with Convention => C, Size => 160;
   pragma Compile_Time_Error (SoA_Item_Snap_C'Size /= 160, "SoA_Item_Snap_C must be 20B");

   procedure Fill_Item_Snap
     (Ctx : SoA_Shared_Context; It : Item_Instance; Slot_Or_X, Grid_Y, Base_Flags : U8; Out_Snap : out SoA_Item_Snap_C)
   is
      IR  : Item_Record;
      Ok  : Boolean;
      R   : constant Rarity_Kind := Get_Rarity (It);
      Eth : constant Boolean := Is_Ethereal (It);
      Charm : constant Boolean := Is_Charm (It);
   begin
      if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address then
         Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (It.Base_Id), IR, Ok);
      else
         Ok := False;
      end if;
      if Charm then
         declare
            W : U16 := 1;
            H : U16 := 1;
         begin
            if It.Affix_Prefix <= SoA.Affixes.Max_Charms then
               declare
                  Def : constant SoA.Affixes.Charm_Def := SoA.Affixes.Get_Charm (U8 (It.Affix_Prefix));
               begin
                  W := U16'Max (1, U16 (Def.Width));
                  H := U16'Max (1, U16 (Def.Height));
               end;
            end if;
            Out_Snap := (Base_Id => It.Base_Id, Inv_W => W, Inv_H => H,
                         Tint_Rgb565 => SoA.Affixes.Rarity_Tint_Rgb565 (R, Eth, False, False),
                         Inv_Pox_Asset_Id => (if Ok and then IR.Inv_Pox_Asset_Id /= Invalid_Asset_Id
                                              then IR.Inv_Pox_Asset_Id else Small_Sack_Id),
                         Name_Str_Id => U32 (It.Affix_Prefix),
                         Rarity => U8 (Rarity_Kind'Pos (R)), Slot_Or_X => Slot_Or_X,
                         Grid_Y => Grid_Y, Flags => Base_Flags or 8 or (if Eth then 2 else 0));
            return;
         end;
      end if;
      if Ok then
         Out_Snap := (Base_Id          => It.Base_Id,
                      Inv_W            => U16'Max (1, U16'Min (Backpack_W, IR.Inv_W)),
                      Inv_H            => U16'Max (1, U16'Min (Backpack_H, IR.Inv_H)),
                      Tint_Rgb565      => SoA.Affixes.Rarity_Tint_Rgb565 (R, Eth, False, False),
                      Inv_Pox_Asset_Id => (if IR.Inv_Pox_Asset_Id /= Invalid_Asset_Id then IR.Inv_Pox_Asset_Id else Small_Sack_Id),
                      Name_Str_Id      => IR.Name_Str_Id,
                      Rarity           => U8 (Rarity_Kind'Pos (R)),
                      Slot_Or_X        => Slot_Or_X,
                      Grid_Y           => Grid_Y,
                      Flags            => Base_Flags or (if Eth then 2 else 0));
      else
         Out_Snap := (Base_Id          => It.Base_Id,
                      Inv_W            => 1,
                      Inv_H            => 1,
                      Tint_Rgb565      => SoA.Affixes.Rarity_Tint_Rgb565 (R, Eth, False, False),
                      Inv_Pox_Asset_Id => Small_Sack_Id,
                      Name_Str_Id      => 0,
                      Rarity           => U8 (Rarity_Kind'Pos (R)),
                      Slot_Or_X        => Slot_Or_X,
                      Grid_Y           => Grid_Y,
                      Flags            => Base_Flags or (if Eth then 2 else 0));
      end if;
   end Fill_Item_Snap;

   procedure Item_Box_Resolved
     (Ctx : SoA_Shared_Context; It : Item_Instance; W, H : out U16) is
   begin
      if Is_Charm (It) then
         W := 1;
         H := 1;
         if It.Affix_Prefix <= SoA.Affixes.Max_Charms then
            declare
               Def : constant SoA.Affixes.Charm_Def := SoA.Affixes.Get_Charm (U8 (It.Affix_Prefix));
            begin
               W := U16'Max (1, U16 (Def.Width));
               H := U16'Max (1, U16 (Def.Height));
            end;
         end if;
      else
         Item_Box (Ctx, It.Base_Id, W, H);
      end if;
   end Item_Box_Resolved;

   procedure Backpack_Item_Box
     (Ctx : SoA_Shared_Context; S : Save_World_Record; Raw_Idx : Natural; W, H : out U16) is
      Found : Boolean := False;
      Min_X, Min_Y : Natural := Natural'Last;
      Max_X, Max_Y : Natural := 0;
   begin
      if Is_Charm (S.Gear.Backpack (Raw_Idx)) then
         for X in S.Gear.Bp_Grid'Range (1) loop
            for Y in S.Gear.Bp_Grid'Range (2) loop
               if S.Gear.Bp_Grid (X, Y) = U16 (Raw_Idx) then
                  Found := True;
                  Min_X := Natural'Min (Min_X, X);
                  Min_Y := Natural'Min (Min_Y, Y);
                  Max_X := Natural'Max (Max_X, X);
                  Max_Y := Natural'Max (Max_Y, Y);
               end if;
            end loop;
         end loop;
         if Found then
            W := U16 (Max_X - Min_X + 1);
            H := U16 (Max_Y - Min_Y + 1);
         else
            Item_Box_Resolved (Ctx, S.Gear.Backpack (Raw_Idx), W, H);
         end if;
      else
         Item_Box (Ctx, S.Gear.Backpack (Raw_Idx).Base_Id, W, H);
      end if;
   end Backpack_Item_Box;

   function Container_In_Range (S : Save_World_Record) return Boolean is
      Hero, Chest : Entity_Record;
      Ok : Boolean;
   begin
      if S.Active_Container >= U8 (Max_Containers) then
         return False;
      end if;
      declare
         C : Container_Slot_Rec renames Containers (Natural (S.Active_Container));
      begin
         if not C.Used or else not C.Opened or else not Slot_Is_Valid (C.Ent_Slot) then
            return False;
         end if;
         Get_Entity (Player_Ent, Hero, Ok);
         if not Ok then return False; end if;
         Get_Entity (Slot_Handle (C.Ent_Slot), Chest, Ok);
         return Ok and then Chest.Active and then Chest.Kind = Kind_Chest
           and then Near (Hero.X_Px, Hero.Y_Px, Chest.X_Px, Chest.Y_Px, 84);
      end;
   end Container_In_Range;

   function Try_Interact_Nearby
     (Ctx : in out SoA_Shared_Context; S : in out Save_World_Record; P_Rec : in out Entity_Record) return Boolean
   is
      Ok : Boolean;
      Tried : array (0 .. Max_Entities - 1) of Boolean := (others => False);
      N_Rec, Best_Rec : Entity_Record;
      H_Ent, Best_H : Entity_Handle;
      Best_Slot : U16 := Invalid_Idx_U16;
      Best_D2 : Integer_64 := Integer_64'Last;
      Best_Cone : Boolean := False;
      Aim_X : constant Integer_64 := (if S.Direct_Move_X /= 0 or else S.Direct_Move_Y /= 0
        then Integer_64 (S.Direct_Move_X) else Integer_64 (Facing_X (Natural (P_Rec.Facing mod 8))));
      Aim_Y : constant Integer_64 := (if S.Direct_Move_X /= 0 or else S.Direct_Move_Y /= 0
        then Integer_64 (S.Direct_Move_Y) else Integer_64 (Facing_Y (Natural (P_Rec.Facing mod 8))));
   begin
      loop
         Best_Slot := Invalid_Idx_U16; Best_D2 := Integer_64'Last; Best_Cone := False;
         for Slot in 0 .. Max_Entities - 1 loop
            if not Tried (Slot) and then Slot_Is_Valid (U16 (Slot)) then
               H_Ent := Slot_Handle (U16 (Slot));
               Get_Entity (H_Ent, N_Rec, Ok);
               if Ok and then (N_Rec.Kind = Kind_Item or else
                 (N_Rec.Kind = Kind_Chest and then N_Rec.Active)) then
                  declare
                     DX : constant Integer_64 := Integer_64 (N_Rec.X_Px) - Integer_64 (P_Rec.X_Px);
                     DY : constant Integer_64 := Integer_64 (N_Rec.Y_Px) - Integer_64 (P_Rec.Y_Px);
                  begin
                     if abs DX <= 96 and then abs DY <= 96 then
                        declare
                           D2 : constant Integer_64 := DX * DX + DY * DY;
                           Cone : constant Boolean := In_Forward_Cone (DX, DY, Aim_X, Aim_Y);
                           Radius : constant Integer_64 := (if N_Rec.Kind = Kind_Item then 72 else 80);
                        begin
                           if (Cone or else D2 <= Radius * Radius) and then
                             (Best_Slot = Invalid_Idx_U16 or else (Cone and then not Best_Cone)
                              or else (Cone = Best_Cone and then D2 < Best_D2)) then
                              Best_Slot := U16 (Slot); Best_H := H_Ent; Best_Rec := N_Rec;
                              Best_D2 := D2; Best_Cone := Cone;
                           end if;
                        end;
                     end if;
                  end;
               end if;
            end if;
         end loop;
         exit when Best_Slot = Invalid_Idx_U16;
         Tried (Natural (Best_Slot)) := True;
         if Best_Rec.Kind = Kind_Chest then
            for CI in Containers'Range loop
               if Containers (CI).Used and then Containers (CI).Ent_Slot = Best_Slot then
                  Step_Toward (Ctx, S, P_Rec, Best_Rec.X_Px, Best_Rec.Y_Px, 0);
                  S.Active_Container := U8 (CI);
                  Containers (CI).Opened := True;
                  P_Rec.Target_X := P_Rec.X_Px; P_Rec.Target_Y := P_Rec.Y_Px;
                  S.Path_Len := 0; S.Path_Idx := 0;
                  P_Rec.Sub_X := 0; P_Rec.Sub_Y := 0; P_Rec.Action := 0;
                  Set_Entity (Player_Ent, P_Rec, Ok);
                  Best_Rec.Frame_Idx := Containers (CI).Open_Frame;
                  Set_Entity (Best_H, Best_Rec, Ok);
                  Enqueue_Audio (Ctx, Sfx_Door_Id, 160, Stereo_Pan (P_Rec.X_Px, Best_Rec.X_Px), 0);
                  Set_Status (S, "Container opened", "Behälter geöffnet");
                  Touch_Hud (S);
                  return True;
               end if;
            end loop;
         end if;
         Collect_Loot (S, Best_H, Best_Rec, Ok);
         if Ok then
            Step_Toward (Ctx, S, P_Rec, Best_Rec.X_Px, Best_Rec.Y_Px, 0);
            Set_Entity (Player_Ent, P_Rec, Ok);
            Touch_Hud (S);
            return True;
         end if;
      end loop;
      return False;
   end Try_Interact_Nearby;

   procedure Fix_Gamble_Item (Ctx : SoA_Shared_Context; S : Save_World_Record; It : in out Item_Instance; Out_W, Out_H : out U16) is
      IR : Item_Record;
      Ok : Boolean;
   begin
      if not Is_Charm (It) and then Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address and then Pak_Header_Cache.Items_Count > 0 then
         declare
            Item_Span : constant U32 := U32'Min (Pak_Header_Cache.Items_Count, 65_536);
            Max_Probe : constant Natural := Natural (U32'Min (Item_Span, 256));
         begin
            for I in 0 .. Max_Probe - 1 loop
               declare
                  Candidate_Id : constant U16 := U16 ((U32 (S.Rng_Seed) + U32 (I)) mod Item_Span);
               begin
                  Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (Candidate_Id), IR, Ok);
                  if Ok and then IR.Inv_Pox_Asset_Id /= Invalid_Asset_Id then
                     It.Base_Id := Candidate_Id;
                     Item_Box (Ctx, It.Base_Id, Out_W, Out_H);
                     return;
                  end if;
               end;
            end loop;
         end;
      end if;
      Out_W := 1;
      Out_H := 1;
   end Fix_Gamble_Item;

   procedure Get_Fog_Grid (Out_Ptr, Out_W, Out_H : System.Address) is
      Fog_P : System.Address := Null_Address;
      W_Val, H_Val : U16 := 0;
   begin
      if Save_Ptr /= Null_Address then
         declare
            S : Save_World_Record with Address => Save_Ptr, Import => True;
         begin
            W_Val := S.Cur_Map_W * 2;
            H_Val := S.Cur_Map_H * 2;
         end;
      end if;
      if SoA.Arenas.Level_Addr /= Null_Address then
         Fog_P := SoA.Arenas.Arena_Subptr (SoA.Arenas.Level_Addr, SoA.Arenas.Level_Fog_Off);
      end if;
      if Out_Ptr /= Null_Address then
         declare
            Dst : System.Address with Address => Out_Ptr, Import => True;
         begin
            Dst := Fog_P;
         end;
      end if;
      if Out_W /= Null_Address then
         declare
            Dst : U16 with Address => Out_W, Import => True;
         begin
            Dst := W_Val;
         end;
      end if;
      if Out_H /= Null_Address then
         declare
            Dst : U16 with Address => Out_H, Import => True;
         begin
            Dst := H_Val;
         end;
      end if;
   end Get_Fog_Grid;

   function Get_Hero_Rig_Layers (Out_17 : System.Address) return U32 is
      type Layer_Arr is array (0 .. 16) of U32 with Convention => C;
      Count : U32 := 0;
   begin
      if Out_17 = Null_Address then return 0; end if;
      declare
         Dst : Layer_Arr with Address => Out_17, Import => True;
      begin
         Dst := (others => Invalid_Asset_Id);
      end;
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address or else not Has_Pak_Cache then
         return 0;
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record with Address => Save_Ptr, Import => True;
         Equip_To_Layer : constant array (Equip_Slot) of Natural := (3, 4, 7, 14, 15, 16, 0, 2, 1, 5, 6, 8, 9, 10, 11, 12, 13);
         Rig_Idx : constant Natural := Natural'Min (7, Rig_Kind'Pos (S.Campaign.Rig_Override));
      begin
         if Ctx.Pak_Base = Null_Address then return 0; end if;
         for Slot in Equip_Slot loop
            declare
               Present : Boolean;
               It      : Item_Instance;
            begin
               if Slot = Slot_Weapon and then S.Gear.Using_Alt_Set then
                  Present := S.Gear.Alt_Weapon_Present;
                  It := S.Gear.Alt_Weapon;
               elsif Slot = Slot_Shield and then S.Gear.Using_Alt_Set then
                  Present := S.Gear.Alt_Shield_Present;
                  It := S.Gear.Alt_Shield;
               else
                  Present := S.Gear.Equip_Present (Slot);
                  It := S.Gear.Equip (Slot);
               end if;
               if Present then
                  declare
                     IR : Item_Record;
                     IR_Ok : Boolean;
                  begin
                     Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (It.Base_Id), IR, IR_Ok);
                     if IR_Ok and then IR.Part_Xref_Id /= 16#FFFF# and then U32 (IR.Part_Xref_Id) < Pak_Header_Cache.Xref_Count then
                        declare
                           X_Off : constant U64 := Pak_Header_Cache.Xref_Off + U64 (IR.Part_Xref_Id) * 48;
                        begin
                           if Span_In_Bounds (X_Off, 48, Ctx.Pak_Size) then
                              declare
                                 type Rig_Arr is array (0 .. 7) of U32 with Convention => C;
                                 Rigs : Rig_Arr with Address => Ctx.Pak_Base + Storage_Offset (X_Off + 16), Import => True;
                                 Aid : U32 := Rigs (Rig_Idx);
                              begin
                                 if Aid = Invalid_Asset_Id then Aid := Rigs (0); end if;
                                 if Aid /= Invalid_Asset_Id then
                                    declare
                                       Dst : Layer_Arr with Address => Out_17, Import => True;
                                    begin
                                       Dst (Equip_To_Layer (Slot)) := Aid;
                                       Count := Count + 1;
                                    end;
                                 end if;
                              end;
                           end if;
                        end;
                     end if;
                  end;
               end if;
            end;
         end loop;
      end;
      return Count;
   end Get_Hero_Rig_Layers;

   function Get_Equip_Items (Out_17 : System.Address) return U32 is
      Count : U32 := 0;
   begin
      if Out_17 = Null_Address or else Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then return 0; end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         type Equip_Snap_Arr is array (0 .. 16) of SoA_Item_Snap_C with Convention => C;
         Dst : Equip_Snap_Arr with Address => Out_17, Import => True;
      begin
         for Slot in Equip_Slot loop
            declare
               Present : Boolean;
               It      : Item_Instance;
            begin
               if Slot = Slot_Weapon and then S.Gear.Using_Alt_Set then
                  Present := S.Gear.Alt_Weapon_Present;
                  It := S.Gear.Alt_Weapon;
               elsif Slot = Slot_Shield and then S.Gear.Using_Alt_Set then
                  Present := S.Gear.Alt_Shield_Present;
                  It := S.Gear.Alt_Shield;
               else
                  Present := S.Gear.Equip_Present (Slot);
                  It := S.Gear.Equip (Slot);
               end if;
               if Present then
                  Fill_Item_Snap (Ctx, It, U8 (Slot), 0, 5, Dst (Natural (Slot)));
                  Count := Count + 1;
               else
                  Dst (Natural (Slot)) := (others => <>);
               end if;
            end;
         end loop;
      end;
      return Count;
   end Get_Equip_Items;

   function Get_Backpack_Items (Out_Arr : System.Address; Cap : U32) return U32 is
      Count : U32 := 0;
   begin
      if Out_Arr = Null_Address or else Cap = 0 or else Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then return 0; end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S : Save_World_Record with Address => Save_Ptr, Import => True;
         type Snap_Arr is array (0 .. 127) of SoA_Item_Snap_C with Convention => C;
         Dst : Snap_Arr with Address => Out_Arr, Import => True;
      begin
         for I in 0 .. Max_Backpack_Items - 1 loop
            exit when Count >= Cap or else Count >= 128;
            if S.Gear.Backpack_Used (I) then
               Fill_Item_Snap (Ctx, S.Gear.Backpack (I), S.Gear.Bp_X (I), S.Gear.Bp_Y (I), 1, Dst (Natural (Count)));
               if Is_Charm (S.Gear.Backpack (I)) then
                  declare
                     Found : Boolean := False;
                     Min_X : Natural := Natural'Last;
                     Min_Y : Natural := Natural'Last;
                     Max_X : Natural := 0;
                     Max_Y : Natural := 0;
                  begin
                     for X in S.Gear.Bp_Grid'Range (1) loop
                        for Y in S.Gear.Bp_Grid'Range (2) loop
                           if S.Gear.Bp_Grid (X, Y) = U16 (I) then
                              Found := True;
                              Min_X := Natural'Min (Min_X, X);
                              Min_Y := Natural'Min (Min_Y, Y);
                              Max_X := Natural'Max (Max_X, X);
                              Max_Y := Natural'Max (Max_Y, Y);
                           end if;
                        end loop;
                     end loop;
                     if Found then
                        Dst (Natural (Count)).Inv_W := U16 (Max_X - Min_X + 1);
                        Dst (Natural (Count)).Inv_H := U16 (Max_Y - Min_Y + 1);
                     end if;
                  end;
               end if;
               Count := Count + 1;
            end if;
         end loop;
      end;
      return Count;
   end Get_Backpack_Items;

   function Get_Ground_Items (Out_Arr : System.Address; Cap : U32) return U32 is
      Count : U32 := 0;
   begin
      if Out_Arr = Null_Address or else Cap = 0 or else Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then return 0; end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         type Snap_Arr is array (0 .. 127) of SoA_Item_Snap_C with Convention => C;
         Dst : Snap_Arr with Address => Out_Arr, Import => True;
         P_Rec : Entity_Record;
         P_Ok : Boolean;
      begin
         Get_Entity (Player_Ent, P_Rec, P_Ok);
         if not P_Ok then return 0; end if;
         for Slot in 0 .. Max_Entities - 1 loop
            exit when Count >= Cap or else Count >= 64;
            if Slot_Is_Valid (U16 (Slot)) then
               declare
                  Rec : Entity_Record;
                  Ok : Boolean;
               begin
                  Get_Entity (Slot_Handle (U16 (Slot)), Rec, Ok);
                  if Ok and then Rec.Active and then Rec.Kind = Kind_Item and then Near (P_Rec.X_Px, P_Rec.Y_Px, Rec.X_Px, Rec.Y_Px, 96) then
                     declare
                        It : Item_Instance;
                        It_Ok : Boolean;
                     begin
                        Get_Level_Item (Rec.Equip_Items (Slot_Weapon), It, It_Ok);
                        if not It_Ok then It := (Base_Id => 0, others => <>); end if;
                        Fill_Item_Snap (Ctx, It, U8 (Count), 0, 1, Dst (Natural (Count)));
                        Count := Count + 1;
                     end;
                  end if;
               end;
            end if;
         end loop;
      end;
      return Count;
   end Get_Ground_Items;

procedure Select_Equip_Slot
  (S : Save_World_Record; IR : Item_Record; Target_Slot : out Equip_Slot; Ok : out Boolean)
is
   Supported_Mask : constant U32 :=
     Shift_Left (U32'(1), Natural (Equip_Slot'Last) + 1) - 1;
begin
   Ok := True;
   if IR.Slots_Mask = 0 then
      case IR.Item_Type is
         when 0 | 1 => Target_Slot := Slot_Weapon;
         when 6 => Target_Slot := Slot_Shield;
         when 2 => Target_Slot := Slot_Chest3;
         when others => Target_Slot := Slot_Chest1;
      end case;
   elsif (IR.Slots_Mask and Supported_Mask) = 0 then
      Target_Slot := Equip_Slot'First;
      Ok := False;
   else
      Target_Slot := Equip_Slot'First;
      while (IR.Slots_Mask and Shift_Left (U32'(1), Natural (Target_Slot))) = 0 loop
         Target_Slot := Equip_Slot'Succ (Target_Slot);
      end loop;
      for Slot in Equip_Slot loop
         if (IR.Slots_Mask and Shift_Left (U32'(1), Natural (Slot))) /= 0
           and then (if S.Gear.Using_Alt_Set and then Slot = Slot_Weapon
                     then not S.Gear.Alt_Weapon_Present
                     elsif S.Gear.Using_Alt_Set and then Slot = Slot_Shield
                     then not S.Gear.Alt_Shield_Present
                     else not S.Gear.Equip_Present (Slot))
         then
            Target_Slot := Slot;
            exit;
         end if;
      end loop;
   end if;
end Select_Equip_Slot;

function Get_Item_Effective_Stats
  (Zone, Idx : U8; Out_Min, Out_Max, Out_Def, Out_Res_Pct, Out_Charm : System.Address) return C_Bool
is
   It : Item_Instance := (Base_Id => 0, others => <>);
   Found : Boolean := False;
   Has_Slot : Boolean := False;
   Eq_Slot : Equip_Slot := Slot_Misc1;
   Count : Natural := 0;
   Header : Pak_Header;
   Ok : Boolean;
   Lo, Hi : Dmg_Array;
   Def, Res_Pct : Res_Array;
   Stat_Idx : U8;
   Stat_Delta, Mastery : I16;
   type Dmg_C is array (Dmg_Index) of I32 with Convention => C;
   type Res_C is array (Res_Index) of I32 with Convention => C;
begin
   if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address
     or else Out_Min = Null_Address or else Out_Max = Null_Address or else Out_Def = Null_Address or else Out_Res_Pct = Null_Address
   then return C_Bool'(False); end if;
   declare
      Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
      S : Save_World_Record with Address => Save_Ptr, Import => True;
      Min_C : Dmg_C with Address => Out_Min, Import => True;
      Max_C : Dmg_C with Address => Out_Max, Import => True;
      Def_C : Res_C with Address => Out_Def, Import => True;
      Res_C_Out : Res_C with Address => Out_Res_Pct, Import => True;
   begin
      if Ctx.Pak_Base = Null_Address then return C_Bool'(False); end if;
      Read_Pak_Header (Ctx.Pak_Base, Ctx.Pak_Size, Header, Ok);
      if not Ok then return C_Bool'(False); end if;
      if Zone = 0 then
         for I in 0 .. Max_Backpack_Items - 1 loop
            if S.Gear.Backpack_Used (I) then
               if Count = Natural (Idx) then It := S.Gear.Backpack (I); Found := True; exit; end if;
               Count := Count + 1;
            end if;
         end loop;
      elsif Zone = 1 and then Idx < 17 then
         Has_Slot := True;
         Eq_Slot := Equip_Slot (Idx);
         declare
            Slot : constant Equip_Slot := Eq_Slot;
         begin
            if Slot = Slot_Weapon and then S.Gear.Using_Alt_Set then
               Found := S.Gear.Alt_Weapon_Present; It := S.Gear.Alt_Weapon;
            elsif Slot = Slot_Shield and then S.Gear.Using_Alt_Set then
               Found := S.Gear.Alt_Shield_Present; It := S.Gear.Alt_Shield;
            else
               Found := S.Gear.Equip_Present (Slot); It := S.Gear.Equip (Slot);
            end if;
         end;
      elsif Zone = 2 then
         declare
            P : Entity_Record;
            P_Ok : Boolean;
         begin
            Get_Entity (Player_Ent, P, P_Ok);
            if not P_Ok then return C_Bool'(False); end if;
            for Slot in 0 .. Max_Entities - 1 loop
               exit when Count >= 64;
               if Slot_Is_Valid (U16 (Slot)) then
                  declare
                     Rec : Entity_Record;
                     Rec_Ok : Boolean;
                  begin
                     Get_Entity (Slot_Handle (U16 (Slot)), Rec, Rec_Ok);
                     if Rec_Ok and then Rec.Active and then Rec.Kind = Kind_Item
                       and then Near (P.X_Px, P.Y_Px, Rec.X_Px, Rec.Y_Px, 96)
                     then
                        if Count = Natural (Idx) then
                           Get_Level_Item (Rec.Equip_Items (Slot_Weapon), It, Found);
                           exit;
                        end if;
                        Count := Count + 1;
                     end if;
                  end;
               end if;
            end loop;
         end;
      end if;
      if not Found then return C_Bool'(False); end if;
      if Zone /= 1 and then not Is_Charm (It) then
         declare
            IR : Item_Record;
         begin
            Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Header, U32 (It.Base_Id), IR, Ok);
            if Ok then
               Select_Equip_Slot (S, IR, Eq_Slot, Has_Slot);
            end if;
            if not Ok or else not Has_Slot then
               return C_Bool'(False);
            end if;
         end;
      end if;
      Compute_Single_Item_Stats (Ctx.Pak_Base, Ctx.Pak_Size, Header, It, Has_Slot, Eq_Slot, Lo, Hi, Def, Res_Pct, Stat_Idx, Stat_Delta, Mastery, Ok);
      if not Ok then return C_Bool'(False); end if;
      for D in Dmg_Index loop Min_C (D) := I32 (Lo (D)); Max_C (D) := I32 (Hi (D)); end loop;
      for R in Res_Index loop Def_C (R) := I32 (Def (R)); Res_C_Out (R) := I32 (Res_Pct (R)); end loop;
      if Out_Charm /= Null_Address then
         declare
            type Charm_C is array (0 .. 2) of I32 with Convention => C;
            Values : Charm_C with Address => Out_Charm, Import => True;
         begin
            Values := (I32 (Stat_Idx), I32 (Stat_Delta), I32 (Mastery));
         end;
      end if;
      return C_Bool'(True);
   end;
end Get_Item_Effective_Stats;

   function Is_Container_Open return U8 is
   begin
      if Save_Ptr = Null_Address then return 0; end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         if S.Active_Container < U8 (Max_Containers) and then Containers (Natural (S.Active_Container)).Used then
            return 1;
         end if;
      end;
      return 0;
   end Is_Container_Open;

   procedure Close_Container is
   begin
      if Save_Ptr = Null_Address then return; end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         S.Active_Container := 255;
         Touch_Hud (S);
      end;
   end Close_Container;

   function Get_Container_Items (Out_Arr : System.Address; Cap : U32) return U32 is
      Count : U32 := 0;
   begin
      if Out_Arr = Null_Address or else Cap = 0 or else Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return 0;
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
         type Snap_Arr is array (0 .. Max_Container_Items - 1) of SoA_Item_Snap_C with Convention => C;
         Dst : Snap_Arr with Address => Out_Arr, Import => True;
      begin
         if S.Active_Container < U8 (Max_Containers) then
            declare
               CI : constant Natural := Natural (S.Active_Container);
            begin
               if Containers (CI).Used and then Containers (CI).Item_Count > 0 then
                  for I in 0 .. Natural'Min (Max_Container_Items, Natural (Containers (CI).Item_Count)) - 1 loop
                     exit when Count >= Cap or else Count >= U32 (Max_Container_Items);
                     if Containers (CI).Item_W (I) > 0 and then Containers (CI).Item_H (I) > 0 then
                        Fill_Item_Snap (Ctx, Containers (CI).Items (I), Containers (CI).Item_X (I), Containers (CI).Item_Y (I), 1, Dst (Natural (Count)));
                        Dst (Natural (Count)).Inv_W := U16 (Containers (CI).Item_W (I));
                        Dst (Natural (Count)).Inv_H := U16 (Containers (CI).Item_H (I));
                        Count := Count + 1;
                     end if;
                  end loop;
               end if;
            end;
         end if;
      end;
      return Count;
   end Get_Container_Items;

   function Container_Take (Slot_Idx : U8) return C_Bool is
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
      begin
         if not Container_In_Range (S) then
            return C_Bool'(False);
         end if;
         declare
            CI      : constant Natural := Natural (S.Active_Container);
            Count   : constant Natural := Natural (Containers (CI).Item_Count);
            Idx     : Natural := Count;
            Visible : Natural := 0;
            IW, IH  : U16;
            Added   : Boolean;
            Leg_W, Leg_H : U16 := 0;
            Match_Exact_Leg, Match_Clip_Leg, Match_Clip_Def : Boolean := False;
         begin
            if not Containers (CI).Used or else Natural (Slot_Idx) >= Count then
               return C_Bool'(False);
            end if;
            for K in 0 .. Count - 1 loop
               if Containers (CI).Item_W (K) > 0 and then Containers (CI).Item_H (K) > 0 then
                  if Visible = Natural (Slot_Idx) then
                     Idx := K;
                     exit;
                  end if;
                  Visible := Visible + 1;
               end if;
            end loop;
            if Idx = Count then
               return C_Bool'(False);
            end if;
            if Is_Charm (Containers (CI).Items (Idx)) then
               if Containers (CI).Item_W (Idx) = 1 and then Containers (CI).Item_H (Idx) = 1 then
                  IW := 1;
                  IH := 1;
               else
                  declare
                     Def_W, Def_H : U16;
                     GW : constant U16 := U16 (Containers (CI).Grid_W);
                     GH : constant U16 := U16 (Containers (CI).Grid_H);
                  begin
                     Item_Box_Resolved (Ctx, Containers (CI).Items (Idx), Def_W, Def_H);
                     Match_Clip_Def := U16 (Containers (CI).Item_W (Idx)) = U16'Min (GW, Def_W)
                       and then U16 (Containers (CI).Item_H (Idx)) = U16'Min (GH, Def_H);
                     if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address then
                        Item_Box (Ctx, Containers (CI).Items (Idx).Base_Id, Leg_W, Leg_H, Fallback => 0);
                        Match_Exact_Leg := Leg_W > 0 and then Leg_H > 0
                          and then U16 (Containers (CI).Item_W (Idx)) = Leg_W
                          and then U16 (Containers (CI).Item_H (Idx)) = Leg_H;
                        Match_Clip_Leg := Leg_W > 0 and then Leg_H > 0
                          and then U16 (Containers (CI).Item_W (Idx)) = U16'Min (GW, Leg_W)
                          and then U16 (Containers (CI).Item_H (Idx)) = U16'Min (GH, Leg_H);
                     end if;
                     if not Match_Clip_Def and then (Match_Exact_Leg or else Match_Clip_Leg)
                     then
                        IW := Leg_W;
                        IH := Leg_H;
                     else
                        IW := Def_W;
                        IH := Def_H;
                     end if;
                  end;
               end if;
            else
               Item_Box_Resolved (Ctx, Containers (CI).Items (Idx), IW, IH);
            end if;
            Add_To_Backpack (S.Gear, Containers (CI).Items (Idx), IW, IH, Added);
            if not Added and then Is_Charm (Containers (CI).Items (Idx))
              and then (Match_Exact_Leg or else Match_Clip_Leg) and then Match_Clip_Def
              and then (IW /= Leg_W or else IH /= Leg_H)
            then
               Add_To_Backpack (S.Gear, Containers (CI).Items (Idx), Leg_W, Leg_H, Added);
            end if;
            if not Added then
               Set_Status (S, "Backpack full", "Rucksack voll");
               Touch_Hud (S);
               return C_Bool'(False);
            end if;
            for K in Idx .. Count - 2 loop
               Containers (CI).Items (K) := Containers (CI).Items (K + 1);
               Containers (CI).Item_X (K) := Containers (CI).Item_X (K + 1);
               Containers (CI).Item_Y (K) := Containers (CI).Item_Y (K + 1);
               Containers (CI).Item_W (K) := Containers (CI).Item_W (K + 1);
               Containers (CI).Item_H (K) := Containers (CI).Item_H (K + 1);
            end loop;
            Containers (CI).Item_Count := Containers (CI).Item_Count - 1;
            Containers (CI).Modified := True;
            Containers (CI).Items (Natural (Containers (CI).Item_Count)) := (Base_Id => 0, others => <>);
            Containers (CI).Item_X (Count - 1) := 0;
            Containers (CI).Item_Y (Count - 1) := 0;
            Containers (CI).Item_W (Count - 1) := 0;
            Containers (CI).Item_H (Count - 1) := 0;
            Containers (CI).Grid_Cells := (others => (others => 255));
            for K in 0 .. Natural (Containers (CI).Item_Count) - 1 loop
               if Containers (CI).Item_X (K) /= 255 then
                  Mark_Container_Item (Containers (CI), K);
               end if;
            end loop;
            for K in 0 .. Natural (Containers (CI).Item_Count) - 1 loop
               if Containers (CI).Item_X (K) = 255 and then Containers (CI).Item_Y (K) = 255 then
                  declare
                     GX, GY : U8;
                     Promoted : Boolean;
                  begin
                     Find_Container_Space (CI, Containers (CI).Item_W (K), Containers (CI).Item_H (K), GX, GY, Promoted);
                     if Promoted then
                        Containers (CI).Item_X (K) := GX;
                        Containers (CI).Item_Y (K) := GY;
                        Mark_Container_Item (Containers (CI), K);
                     end if;
                  end;
               end if;
            end loop;
            declare
               New_Count : constant Natural := Natural (Containers (CI).Item_Count);
               Current_Placed : Natural := 0;
               Remaining_Overflow : Natural := 0;
            begin
               for K in 0 .. New_Count - 1 loop
                  if Containers (CI).Item_X (K) /= 255 then
                     Current_Placed := Current_Placed + 1;
                  elsif Containers (CI).Item_Y (K) = 255 then
                     Remaining_Overflow := Remaining_Overflow + 1;
                  end if;
               end loop;
               if New_Count > 0 and then Remaining_Overflow > 0 then
                  declare
                     GW : constant Natural := Natural (Containers (CI).Grid_W);
                     GH : constant Natural := Natural (Containers (CI).Grid_H);
                     Occ : Cont_Occ_Grid := (others => (others => False));
                     Order : array (0 .. Max_Container_Items - 1) of Natural := (others => 0);
                     New_X, New_Y : array (0 .. Max_Container_Items - 1) of U8 := (others => 255);
                     Repack_Placed : Natural := 0;
                     All_Old_Kept : Boolean := True;
                  begin
                     for K in 0 .. New_Count - 1 loop
                        Order (K) := K;
                     end loop;
                     for A in 0 .. New_Count - 1 loop
                        for B in A + 1 .. New_Count - 1 loop
                           declare
                              KA : constant Natural := Order (A);
                              KB : constant Natural := Order (B);
                              Area_A : constant Natural := Natural (Containers (CI).Item_W (KA))
                                * Natural (Containers (CI).Item_H (KA));
                              Area_B : constant Natural := Natural (Containers (CI).Item_W (KB))
                                * Natural (Containers (CI).Item_H (KB));
                           begin
                              if (Containers (CI).Item_X (KB) /= 255
                                  and then Containers (CI).Item_X (KA) = 255)
                                or else ((Containers (CI).Item_X (KB) /= 255) =
                                         (Containers (CI).Item_X (KA) /= 255)
                                  and then (Area_B > Area_A
                                or else (Area_B = Area_A and then
                                  (Containers (CI).Item_H (KB) > Containers (CI).Item_H (KA)
                                   or else (Containers (CI).Item_H (KB) = Containers (CI).Item_H (KA)
                                            and then KB < KA)))))
                              then
                                 Order (A) := KB;
                                 Order (B) := KA;
                              end if;
                           end;
                        end loop;
                     end loop;
                     for P in 0 .. New_Count - 1 loop
                        declare
                           K : constant Natural := Order (P);
                           W : constant Natural := Natural (Containers (CI).Item_W (K));
                           H : constant Natural := Natural (Containers (CI).Item_H (K));
                           Placed : Boolean := False;
                        begin
                           if W in 1 .. GW and then H in 1 .. GH then
                              for GY in 0 .. GH - H loop
                                 for GX in 0 .. GW - W loop
                                    declare
                                       Free : Boolean := True;
                                    begin
                                       for Y in GY .. GY + H - 1 loop
                                          for X in GX .. GX + W - 1 loop
                                             if Occ (X, Y) then
                                                Free := False;
                                                exit;
                                             end if;
                                          end loop;
                                          exit when not Free;
                                       end loop;
                                       if Free then
                                          for Y in GY .. GY + H - 1 loop
                                             for X in GX .. GX + W - 1 loop
                                                Occ (X, Y) := True;
                                             end loop;
                                          end loop;
                                          New_X (K) := U8 (GX);
                                          New_Y (K) := U8 (GY);
                                          Repack_Placed := Repack_Placed + 1;
                                          Placed := True;
                                          exit;
                                       end if;
                                    end;
                                 end loop;
                                 exit when Placed;
                              end loop;
                           end if;
                        end;
                     end loop;
                     for K in 0 .. New_Count - 1 loop
                        if Containers (CI).Item_X (K) /= 255 and then New_X (K) = 255 then
                           All_Old_Kept := False;
                           exit;
                        end if;
                     end loop;
                     if All_Old_Kept and then Repack_Placed > Current_Placed then
                        for K in 0 .. New_Count - 1 loop
                           Containers (CI).Item_X (K) := New_X (K);
                           Containers (CI).Item_Y (K) := New_Y (K);
                        end loop;
                        Containers (CI).Grid_Cells := (others => (others => 255));
                        for K in 0 .. New_Count - 1 loop
                           if Containers (CI).Item_W (K) > 0 and then Containers (CI).Item_X (K) /= 255 then
                              Mark_Container_Item (Containers (CI), K);
                           end if;
                        end loop;
                     end if;
                  end;
               end if;
            end;
            Set_Status (S, "Item taken", "Gegenstand genommen");
            Touch_Hud (S);
            return C_Bool'(True);
         end;
      end;
   end Container_Take;

   function Container_Take_All return C_Bool is
      Took : Boolean := False;
      Idx  : U8 := 0;
   begin
      if Save_Ptr = Null_Address then
         return C_Bool'(False);
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         if not Container_In_Range (S) then
            return C_Bool'(False);
         end if;
         declare
            CI : constant Natural := Natural (S.Active_Container);
         begin
            while Containers (CI).Used and then Idx < Containers (CI).Item_Count loop
               if Boolean (Container_Take (Idx)) then
                  Took := True;
               else
                  Idx := Idx + 1;
               end if;
            end loop;
            if Containers (CI).Item_Count = 0 then
               S.Active_Container := 255;
            end if;
            if Took then
               Touch_Hud (S);
            end if;
            return C_Bool (Took);
         end;
      end;
   end Container_Take_All;

   procedure Get_Container_Grid (Out_W, Out_H : System.Address) is
      W : U8 := 14;
      H : U8 := 14;
   begin
      if Save_Ptr /= Null_Address then
         declare
            S : Save_World_Record with Address => Save_Ptr, Import => True;
         begin
            if S.Active_Container < U8 (Max_Containers)
              and then Containers (Natural (S.Active_Container)).Used
            then
               W := Containers (Natural (S.Active_Container)).Grid_W;
               H := Containers (Natural (S.Active_Container)).Grid_H;
            end if;
         end;
      end if;
      if Out_W /= Null_Address then
         declare
            Dst : U8 with Address => Out_W, Import => True;
         begin
            Dst := W;
         end;
      end if;
      if Out_H /= Null_Address then
         declare
            Dst : U8 with Address => Out_H, Import => True;
         begin
            Dst := H;
         end;
      end if;
   end Get_Container_Grid;

   function Container_Put_Backpack (Bp_Idx : U8) return C_Bool is
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
      begin
         if not Container_In_Range (S) then
            return C_Bool'(False);
         end if;
         declare
            CI        : constant Natural := Natural (S.Active_Container);
            Raw_Idx   : Natural := 0;
            Found_Bp  : Boolean := False;
            Count     : Natural := 0;
            IW, IH    : U16;
            GX, GY    : U8;
            Found_Pos : Boolean := False;
         begin
            if not Containers (CI).Used or else Natural (Containers (CI).Item_Count) >= Max_Container_Items then
               return C_Bool'(False);
            end if;
            for I in 0 .. Max_Backpack_Items - 1 loop
               if S.Gear.Backpack_Used (I) then
                  if Count = Natural (Bp_Idx) then
                     Raw_Idx := I;
                     Found_Bp := True;
                     exit;
                  end if;
                  Count := Count + 1;
               end if;
            end loop;
            if not Found_Bp then
               return C_Bool'(False);
            end if;
            Backpack_Item_Box (Ctx, S, Raw_Idx, IW, IH);
            if IW > U16 (Containers (CI).Grid_W) or else IH > U16 (Containers (CI).Grid_H) then
               Set_Status (S, "No room in container", "Kein Platz im Behälter");
               Touch_Hud (S);
               return C_Bool'(False);
            end if;
            Find_Container_Space (CI, U8 (IW), U8 (IH), GX, GY, Found_Pos);
            if not Found_Pos then
               Set_Status (S, "No room in container", "Kein Platz im Behälter");
               Touch_Hud (S);
               return C_Bool'(False);
            end if;
            declare
               New_Idx : constant Natural := Natural (Containers (CI).Item_Count);
            begin
               Containers (CI).Items (New_Idx) := S.Gear.Backpack (Raw_Idx);
               Containers (CI).Item_X (New_Idx) := GX;
               Containers (CI).Item_Y (New_Idx) := GY;
               Containers (CI).Item_W (New_Idx) := U8 (IW);
               Containers (CI).Item_H (New_Idx) := U8 (IH);
               Containers (CI).Item_Count := Containers (CI).Item_Count + 1;
               Containers (CI).Modified := True;
               Mark_Container_Item (Containers (CI), New_Idx);
               Remove_From_Backpack (S.Gear, Raw_Idx);
            end;
            Set_Status (S, "Item stored", "Gegenstand verstaut");
            Touch_Hud (S);
            return C_Bool'(True);
         end;
      end;
   end Container_Put_Backpack;

   function Container_Put_All return C_Bool is
      Moved : Boolean := False;
      Skip  : Natural := 0;
   begin
      if Save_Ptr = Null_Address then
         return C_Bool'(False);
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         while Skip < Max_Backpack_Items loop
            declare
               Active_Cnt : Natural := 0;
            begin
               for I in 0 .. Max_Backpack_Items - 1 loop
                  if S.Gear.Backpack_Used (I) then
                     Active_Cnt := Active_Cnt + 1;
                  end if;
               end loop;
               exit when Skip >= Active_Cnt;
            end;
            if Boolean (Container_Put_Backpack (U8 (Skip))) then
               Moved := True;
            else
               Skip := Skip + 1;
            end if;
         end loop;
         if Moved then
            Touch_Hud (S);
         end if;
         return C_Bool (Moved);
      end;
   end Container_Put_All;

   function Inv_Equip_Backpack (Bp_Idx : U8) return C_Bool is
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
         Raw_Idx : Natural := 0;
         Found   : Boolean := False;
         Count   : Natural := 0;
      begin
         for I in 0 .. Max_Backpack_Items - 1 loop
            if S.Gear.Backpack_Used (I) then
               if Count = Natural (Bp_Idx) then
                  Raw_Idx := I;
                  Found := True;
                  exit;
               end if;
               Count := Count + 1;
            end if;
         end loop;
         if not Found then return C_Bool'(False); end if;
         declare
            It          : constant Item_Instance := S.Gear.Backpack (Raw_Idx);
            IR          : Item_Record;
            IR_Ok       : Boolean := False;
            Target_Slot : Equip_Slot;
         begin
            if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address and then Pak_Header_Cache.Items_Count > 0 then
               Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (It.Base_Id), IR, IR_Ok);
            end if;
            if not IR_Ok then return C_Bool'(False); end if;
            Select_Equip_Slot (S, IR, Target_Slot, IR_Ok);
            if not IR_Ok then return C_Bool'(False); end if;
            declare
               Old_Pres : Boolean;
               Old_It : Item_Instance;
               Readd_Ok : Boolean;
               Dummy : Boolean;
               NW, NH, OW, OH : U16;
            begin
               if Target_Slot = Slot_Weapon and then S.Gear.Using_Alt_Set then
                  Old_Pres := S.Gear.Alt_Weapon_Present;
                  Old_It := S.Gear.Alt_Weapon;
               elsif Target_Slot = Slot_Shield and then S.Gear.Using_Alt_Set then
                  Old_Pres := S.Gear.Alt_Shield_Present;
                  Old_It := S.Gear.Alt_Shield;
               else
                  Old_Pres := S.Gear.Equip_Present (Target_Slot);
                  Old_It := S.Gear.Equip (Target_Slot);
               end if;

               Remove_From_Backpack (S.Gear, Raw_Idx);
               if Old_Pres then
                  Item_Box_Resolved (Ctx, Old_It, OW, OH);
                  Add_To_Backpack (S.Gear, Old_It, OW, OH, Readd_Ok);
                  if not Readd_Ok then
                     Item_Box_Resolved (Ctx, It, NW, NH);
                     Add_To_Backpack (S.Gear, It, NW, NH, Dummy);
                     Set_Status (S, "No space to swap item", "Kein Platz zum Tauschen");
                     Touch_Hud (S);
                     return C_Bool'(False);
                  end if;
               end if;

               if Target_Slot = Slot_Weapon and then S.Gear.Using_Alt_Set then
                  S.Gear.Alt_Weapon := It;
                  S.Gear.Alt_Weapon_Present := True;
                  S.Combat_On := True;
               elsif Target_Slot = Slot_Shield and then S.Gear.Using_Alt_Set then
                  S.Gear.Alt_Shield := It;
                  S.Gear.Alt_Shield_Present := True;
                  S.Combat_On := True;
               else
                  S.Gear.Equip (Target_Slot) := It;
                  S.Gear.Equip_Present (Target_Slot) := True;
                  if Target_Slot = Slot_Weapon or else Target_Slot = Slot_Shield then
                     S.Combat_On := True;
                  end if;
               end if;
               Refresh_Hero_Stats (Ctx, S);
               Touch_Hud (S);
               return C_Bool'(True);
            end;
         end;
      end;
   end Inv_Equip_Backpack;

   function Inv_Unequip_Slot (Equip_Slot_U8 : U8) return C_Bool is
   begin
      if Equip_Slot_U8 > 16 or else Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
         Slot : constant Equip_Slot := Equip_Slot (Equip_Slot_U8);
         Pres : Boolean;
         It   : Item_Instance;
         IW, IH : U16;
         Added : Boolean;
      begin
         if Slot = Slot_Weapon and then S.Gear.Using_Alt_Set then
            Pres := S.Gear.Alt_Weapon_Present;
            It   := S.Gear.Alt_Weapon;
         elsif Slot = Slot_Shield and then S.Gear.Using_Alt_Set then
            Pres := S.Gear.Alt_Shield_Present;
            It   := S.Gear.Alt_Shield;
         else
            Pres := S.Gear.Equip_Present (Slot);
            It   := S.Gear.Equip (Slot);
         end if;
         if not Pres then return C_Bool'(False); end if;
         Item_Box_Resolved (Ctx, It, IW, IH);
         Add_To_Backpack (S.Gear, It, IW, IH, Added);
         if not Added then
            Set_Status (S, "Backpack full", "Rucksack voll");
            Touch_Hud (S);
            return C_Bool'(False);
         end if;

         if Slot = Slot_Weapon and then S.Gear.Using_Alt_Set then
            S.Gear.Alt_Weapon_Present := False;
         elsif Slot = Slot_Shield and then S.Gear.Using_Alt_Set then
            S.Gear.Alt_Shield_Present := False;
         else
            S.Gear.Equip_Present (Slot) := False;
         end if;
         Refresh_Hero_Stats (Ctx, S);
         Touch_Hud (S);
         return C_Bool'(True);
      end;
   end Inv_Unequip_Slot;

   function Inv_Drop_Backpack (Bp_Idx : U8) return C_Bool is
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return C_Bool'(False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
         Raw_Idx : Natural := 0;
         Found   : Boolean := False;
         Count   : Natural := 0;
      begin
         for I in 0 .. Max_Backpack_Items - 1 loop
            if S.Gear.Backpack_Used (I) then
               if Count = Natural (Bp_Idx) then
                  Raw_Idx := I;
                  Found := True;
                  exit;
               end if;
               Count := Count + 1;
            end if;
         end loop;
         if not Found then return C_Bool'(False); end if;
         declare
            It     : constant Item_Instance := S.Gear.Backpack (Raw_Idx);
            P_Rec  : Entity_Record;
            Ok     : Boolean;
            DX, DY : I32;
            IR_Ok  : Boolean := False;
            IR     : Item_Record;
         begin
            Get_Entity (Player_Ent, P_Rec, Ok);
            if not Ok then return C_Bool'(False); end if;
            DX := P_Rec.X_Px + 12;
            DY := P_Rec.Y_Px + 8;
            Snap_To_Walkable (Ctx, S, DX, DY);
            if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address and then Pak_Header_Cache.Items_Count > 0 then
               Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (It.Base_Id), IR, IR_Ok);
            end if;
            Spawn_Ground_Item
              (It, (X_Px => DX, Y_Px => DY, Target_X => DX, Target_Y => DY,
                    Pox_Asset_Id => (if IR_Ok and then IR.Inv_Pox_Asset_Id /= Invalid_Asset_Id
                                     then IR.Inv_Pox_Asset_Id else Small_Sack_Id),
                    Name_Str_Id => (if IR_Ok then IR.Name_Str_Id else 0),
                    Tint_Rgb565 => SoA.Affixes.Rarity_Tint_Rgb565
                      (Get_Rarity (It), Is_Ethereal (It), False, False),
                    others => <>), Ok);
            if not Ok then return C_Bool'(False); end if;
            Remove_From_Backpack (S.Gear, Raw_Idx);
            Touch_Hud (S);
            return C_Bool'(True);
         end;
      end;
   end Inv_Drop_Backpack;

   function Inv_Move_Backpack (Bp_Idx, GX, GY : U8) return C_Bool is
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return C_Bool'(False);
      end if;
      declare
         Ctx     : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S       : Save_World_Record  with Address => Save_Ptr, Import => True;
         Raw_Idx : Natural := 0;
         Found   : Boolean := False;
         Count   : Natural := 0;
         IW, IH  : U16;
         Moved   : Boolean := False;
      begin
         for I in 0 .. Max_Backpack_Items - 1 loop
            if S.Gear.Backpack_Used (I) then
               if Count = Natural (Bp_Idx) then
                  Raw_Idx := I;
                  Found := True;
                  exit;
               end if;
               Count := Count + 1;
            end if;
         end loop;
         if not Found then
            return C_Bool'(False);
         end if;
         Backpack_Item_Box (Ctx, S, Raw_Idx, IW, IH);
         Move_Backpack_Item (S.Gear, Bp_Idx, U16 (GX), U16 (GY), IW, IH, Moved);
         if Moved then
            Touch_Hud (S);
         end if;
         return C_Bool (Moved);
      end;
   end Inv_Move_Backpack;

   function Pickup_Ground_Idx (Idx : U8) return C_Bool is
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return C_Bool'(False);
      end if;
      declare
         S            : Save_World_Record with Address => Save_Ptr, Import => True;
         P_Rec, Rec   : Entity_Record;
         P_Ok, Ok     : Boolean := False;
         H            : Entity_Handle;
         Target_Count : constant Natural := Natural (Idx);
         Found_Count  : Natural := 0;
      begin
         Get_Entity (Player_Ent, P_Rec, P_Ok);
         if not P_Ok then return C_Bool'(False); end if;
         for Slot in 0 .. Max_Entities - 1 loop
            if Slot_Is_Valid (U16 (Slot)) then
               H := Slot_Handle (U16 (Slot));
               Get_Entity (H, Rec, Ok);
               if Ok and then Rec.Active and then Rec.Kind = Kind_Item
                 and then Near (P_Rec.X_Px, P_Rec.Y_Px, Rec.X_Px, Rec.Y_Px, 96)
               then
                  if Found_Count = Target_Count then
                     Collect_Loot (S, H, Rec, Ok);
                     if Ok then Touch_Hud (S); end if;
                     return C_Bool (Ok);
                  end if;
                  Found_Count := Found_Count + 1;
               end if;
            end if;
         end loop;
         return C_Bool'(False);
      end;
   end Pickup_Ground_Idx;

   function Interact_At (World_X, World_Y : I32) return C_Bool is
      function Click_Distance_Squared (X, Y : I32) return Integer_64 is
         DX : constant Integer_64 := Integer_64 (X) - Integer_64 (World_X);
         DY : constant Integer_64 := Integer_64 (Y) - Integer_64 (World_Y);
      begin
         return DX * DX + DY * DY;
      end Click_Distance_Squared;
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address or else not Has_Pak_Cache then
         return C_Bool'(False);
      end if;
      declare
         Ctx      : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S        : Save_World_Record  with Address => Save_Ptr, Import => True;
         P_Rec    : Entity_Record;
         Rec      : Entity_Record;
         Ok       : Boolean;
         Trig     : Lvl_Trigger;
         DCX, DCY : I32;
         H        : Entity_Handle;
         Best_D2  : Integer_64 := Integer_64'Last;
         Best_H   : Entity_Handle;
         Best_Rec : Entity_Record;
         Best_Found : Boolean := False;
         Best_Door : Integer := -1;
         Door_Trig : Lvl_Trigger;
         Door_X    : I32 := 0;
      begin
         Get_Entity (Player_Ent, P_Rec, Ok);
         if not Ok then return C_Bool'(False); end if;
         for Slot in 0 .. Max_Entities - 1 loop
            if Slot_Is_Valid (U16 (Slot)) then
               H := Slot_Handle (U16 (Slot));
               Get_Entity (H, Rec, Ok);
               if Ok and then Rec.Active then
                  declare
                     Eligible : constant Boolean :=
                       (case Rec.Kind is
                          when Kind_Chest =>
                            Near (World_X, World_Y, Rec.X_Px, Rec.Y_Px, 48)
                            and then Near (P_Rec.X_Px, P_Rec.Y_Px, Rec.X_Px, Rec.Y_Px, 84),
                          when Kind_Item =>
                            Near (World_X, World_Y, Rec.X_Px, Rec.Y_Px, 42)
                            and then Near (P_Rec.X_Px, P_Rec.Y_Px, Rec.X_Px, Rec.Y_Px, 72),
                          when Kind_Npc =>
                            Near (World_X, World_Y, Rec.X_Px, Rec.Y_Px, 48)
                            and then Near (P_Rec.X_Px, P_Rec.Y_Px, Rec.X_Px, Rec.Y_Px, 96),
                          when Kind_Enemy =>
                            Rec.Hp > 0 and then Near (World_X, World_Y, Rec.X_Px, Rec.Y_Px, 42),
                          when others => False);
                  begin
                     if Eligible then
                        declare
                           D2 : constant Integer_64 := Click_Distance_Squared (Rec.X_Px, Rec.Y_Px);
                        begin
                           if D2 < Best_D2 then
                              Best_D2 := D2;
                              Best_H := H;
                              Best_Rec := Rec;
                              Best_Found := True;
                           end if;
                        end;
                     end if;
                  end;
               end if;
            end if;
         end loop;
         for I in Door_Triggers'Range loop
            exit when not Read_Trigger (Ctx, S, U16 (I), Trig);
            if Trig.Kind = 2 then
               Door_Center_Px (Trig, DCX, DCY);
               if Near (World_X, World_Y, DCX, DCY, 56) and then Near (P_Rec.X_Px, P_Rec.Y_Px, DCX, DCY, 80) then
                  declare
                     D2 : constant Integer_64 := Click_Distance_Squared (DCX, DCY);
                  begin
                     if D2 < Best_D2 then
                        Best_D2 := D2;
                        Best_Door := I;
                        Door_Trig := Trig;
                        Door_X := DCX;
                     end if;
                  end;
               end if;
            end if;
         end loop;
         if Best_Door >= 0 then
            if Door_Trig.Req_Title_Id /= 0 and then not Has_Title_Bit (S, U32 (Door_Trig.Req_Title_Id)) then
               Set_Status (S, "Locked: missing required title", "Verschlossen: benötigter Titel fehlt");
            else
               if Door_Trig.Set_Title_Id /= 0 then Grant_Title_Bit (S, U32 (Door_Trig.Set_Title_Id)); end if;
               declare
                  Door_Idx : constant Natural := Natural (Best_Door);
                  Door_Bit : constant U64 := Shift_Left (U64'(1), Door_Idx);
               begin
                  S.Door_Open_Mask := S.Door_Open_Mask xor Door_Bit;
                  if (S.Door_Open_Mask and Door_Bit) = 0 then Door_Auto_Cd (Door_Idx) := 50; end if;
               end;
               Refresh_Fog (Ctx, S);
               Enqueue_Audio (Ctx, Sfx_Door_Id, 200, Stereo_Pan (P_Rec.X_Px, Door_X), 0);
               Set_Status (S, "Door toggled", "Tür umgeschaltet");
               S.Target_Door_Idx := Invalid_Idx_U16;
               P_Rec.Target_X := P_Rec.X_Px; P_Rec.Target_Y := P_Rec.Y_Px;
               S.Path_Len := 0; S.Path_Idx := 0;
               Set_Entity (Player_Ent, P_Rec, Ok);
            end if;
         else
            if not Best_Found then
               return C_Bool'(False);
            end if;
            case Best_Rec.Kind is
               when Kind_Chest | Kind_Item =>
                  if Best_Rec.Kind = Kind_Chest then
                     for CI in Containers'Range loop
                        if Containers (CI).Used and then Containers (CI).Ent_Slot = Best_H.Idx then
                           S.Active_Container := U8 (CI);
                           Containers (CI).Opened := True;
                           Best_Rec.Frame_Idx := Containers (CI).Open_Frame;
                           Set_Entity (Best_H, Best_Rec, Ok);
                           Enqueue_Audio (Ctx, Sfx_Door_Id, 160, Stereo_Pan (P_Rec.X_Px, Best_Rec.X_Px), 0);
                           Set_Status (S, "Container opened", "Behälter geöffnet");
                           S.Target_Chest_Slot := Invalid_Idx_U16;
                           P_Rec.Target_X := P_Rec.X_Px; P_Rec.Target_Y := P_Rec.Y_Px;
                           S.Path_Len := 0; S.Path_Idx := 0;
                           P_Rec.Sub_X := 0; P_Rec.Sub_Y := 0; P_Rec.Action := 0;
                           Set_Entity (Player_Ent, P_Rec, Ok);
                           Ctx.World_Idle_Can_Sleep := C_Bool'(False);
                           Touch_Hud (S);
                           return C_Bool'(True);
                        end if;
                     end loop;
                  end if;
                  Collect_Loot (S, Best_H, Best_Rec, Ok);
                  if not Ok then return C_Bool'(False); end if;
               when Kind_Npc =>
                  if Best_Rec.Cnv_Id /= Invalid_Idx_U16 then
                     Open_Conversation_By_Id_With_Titles
                       (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (Best_Rec.Cnv_Id), Cnv_State,
                        S.Campaign.Chapter_Id, 0, S.Title_Bits, Ok);
                  else
                     Open_Conversation_With_Titles
                       (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, "corvus1.cnv", Cnv_State,
                        S.Campaign.Chapter_Id, 0, S.Title_Bits, Ok);
                  end if;
                  if not Ok then return C_Bool'(False); end if;
                  Cnv_Speaker_Name_Id := Best_Rec.Name_Str_Id;
                  Apply_Cnv_Effects (Ctx, S);
               when Kind_Enemy =>
                  S.Direct_Move_X := 0; S.Direct_Move_Y := 0;
                  S.Target_Enemy_Slot := Best_H.Idx;
                  S.Target_Door_Idx := Invalid_Idx_U16;
                  S.Target_Npc_Slot := Invalid_Idx_U16;
                  S.Target_Chest_Slot := Invalid_Idx_U16;
                  Plan_Path (Ctx, S, P_Rec, Best_Rec.X_Px, Best_Rec.Y_Px);
                  Set_Entity (Player_Ent, P_Rec, Ok);
                  if not Ok then return C_Bool'(False); end if;
               when others =>
                  return C_Bool'(False);
            end case;
         end if;
         Ctx.World_Idle_Can_Sleep := C_Bool'(False);
         Touch_Hud (S);
         return C_Bool'(True);
      end;
   end Interact_At;

end Parity_Api;

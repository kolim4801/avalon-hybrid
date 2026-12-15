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

   procedure Get_Item_Box (Ctx : SoA_Shared_Context; Base_Id : U16; Out_W, Out_H : out U16) is
      IR : Item_Record;
      Ok : Boolean;
   begin
      if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address and then Pak_Header_Cache.Items_Count > 0 then
         Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (Base_Id), IR, Ok);
         if Ok then
            Out_W := U16'Max (1, U16'Min (6, IR.Inv_W));
            Out_H := U16'Max (1, U16'Min (8, IR.Inv_H));
            return;
         end if;
      end if;
      Out_W := 1;
      Out_H := 1;
   end Get_Item_Box;

   procedure Fill_Item_Snap
     (Ctx : SoA_Shared_Context; It : Item_Instance; Slot_Or_X, Grid_Y, Base_Flags : U8; Out_Snap : out SoA_Item_Snap_C)
   is
      IR  : Item_Record;
      Ok  : Boolean;
      R   : constant Rarity_Kind := Get_Rarity (It);
      Eth : constant Boolean := Is_Ethereal (It);
   begin
      Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (It.Base_Id), IR, Ok);

      if Ok then
         Out_Snap := (Base_Id          => It.Base_Id,
                      Inv_W            => U16'Max (1, U16'Min (6, IR.Inv_W)),
                      Inv_H            => U16'Max (1, U16'Min (8, IR.Inv_H)),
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

   function Try_Interact_Nearby
     (Ctx : in out SoA_Shared_Context; S : in out Save_World_Record; P_Rec : in out Entity_Record) return Boolean
   is
      Ok    : Boolean;
      N_Rec : Entity_Record;
      H_Ent : Entity_Handle;
   begin
      for Slot in 0 .. Max_Entities - 1 loop
         if Slot_Is_Valid (U16 (Slot)) then
            H_Ent := Slot_Handle (U16 (Slot));
            Get_Entity (H_Ent, N_Rec, Ok);
            if Ok then
               if N_Rec.Kind = Kind_Item and then Near (P_Rec.X_Px, P_Rec.Y_Px, N_Rec.X_Px, N_Rec.Y_Px, 72) then
                  Collect_Loot (S, H_Ent, N_Rec, Ok);
                  if Ok then
                     Touch_Hud (S);
                     return True;
                  end if;
               elsif N_Rec.Kind = Kind_Chest and then Near (P_Rec.X_Px, P_Rec.Y_Px, N_Rec.X_Px, N_Rec.Y_Px, 80) then
                  for CI in Containers'Range loop
                     if Containers (CI).Used and then Containers (CI).Ent_Slot = U16 (Slot) then
                        S.Active_Container := U8 (CI);
                        Containers (CI).Opened := True;
                        N_Rec.Frame_Idx := Containers (CI).Open_Frame;
                        Set_Entity (H_Ent, N_Rec, Ok);
                        Enqueue_Audio (Ctx, Sfx_Door_Id, 160, Stereo_Pan (P_Rec.X_Px, N_Rec.X_Px), 0);
                        Set_Status (S, "Container opened", "Behälter geöffnet");
                        Touch_Hud (S);
                        return True;
                     end if;
                  end loop;
                  Collect_Loot (S, H_Ent, N_Rec, Ok);
                  if Ok then return True; end if;
               end if;
            end if;
         end if;
      end loop;
      return False;
   end Try_Interact_Nearby;

   procedure Fix_Gamble_Item (Ctx : SoA_Shared_Context; S : Save_World_Record; It : in out Item_Instance; Out_W, Out_H : out U16) is
      IR : Item_Record;
      Ok : Boolean;
   begin
      if Has_Pak_Cache and then Ctx.Pak_Base /= Null_Address and then Pak_Header_Cache.Items_Count > 0 then
         for I in 0 .. 31 loop
            declare
               Candidate_Id : constant U16 := U16 ((U32 (S.Rng_Seed) + U32 (I)) mod Pak_Header_Cache.Items_Count);
            begin
               Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (Candidate_Id), IR, Ok);
               if Ok then
                  It.Base_Id := Candidate_Id;
                  Get_Item_Box (Ctx, It.Base_Id, Out_W, Out_H);
                  return;
               end if;
            end;
         end loop;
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
         type Snap_Arr is array (0 .. 11) of SoA_Item_Snap_C with Convention => C;
         Dst : Snap_Arr with Address => Out_Arr, Import => True;
      begin
         if S.Active_Container < U8 (Max_Containers) then
            declare
               CI : constant Natural := Natural (S.Active_Container);
            begin
               if Containers (CI).Used and then Containers (CI).Item_Count > 0 then
                  for I in 0 .. Natural (Containers (CI).Item_Count) - 1 loop
                     exit when Count >= Cap or else Count >= 12;
                     Fill_Item_Snap (Ctx, Containers (CI).Items (I), U8 (I), 0, 1, Dst (Natural (Count)));
                     Count := Count + 1;
                  end loop;
               end if;
            end;
         end if;
      end;
      return Count;
   end Get_Container_Items;

   function Container_Take (Slot_Idx : U8) return Interfaces.C.Extensions.bool is
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return Interfaces.C.Extensions.bool (False);
      end if;
      declare
         Ctx : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S   : Save_World_Record  with Address => Save_Ptr, Import => True;
      begin
         if S.Active_Container >= U8 (Max_Containers) then
            return Interfaces.C.Extensions.bool (False);
         end if;
         declare
            CI    : constant Natural := Natural (S.Active_Container);
            Idx   : constant Natural := Natural (Slot_Idx);
            IW, IH : U16;
            Added : Boolean;
         begin
            if not Containers (CI).Used or else Idx >= Natural (Containers (CI).Item_Count) then
               return Interfaces.C.Extensions.bool (False);
            end if;
            Get_Item_Box (Ctx, Containers (CI).Items (Idx).Base_Id, IW, IH);
            Add_To_Backpack (S.Gear, Containers (CI).Items (Idx), IW, IH, Added);
            if not Added then
               Set_Status (S, "Backpack full", "Rucksack voll");
               Touch_Hud (S);
               return Interfaces.C.Extensions.bool (False);
            end if;
            for K in Idx .. Natural (Containers (CI).Item_Count) - 2 loop
               Containers (CI).Items (K) := Containers (CI).Items (K + 1);
            end loop;
            Containers (CI).Item_Count := Containers (CI).Item_Count - 1;
            Containers (CI).Items (Natural (Containers (CI).Item_Count)) := (Base_Id => 0, others => <>);
            Set_Status (S, "Item taken", "Gegenstand genommen");
            Touch_Hud (S);
            return Interfaces.C.Extensions.bool (True);
         end;
      end;
   end Container_Take;

   function Container_Take_All return Interfaces.C.Extensions.bool is
      Took : Boolean := False;
   begin
      if Save_Ptr = Null_Address then
         return Interfaces.C.Extensions.bool (False);
      end if;
      declare
         S : Save_World_Record with Address => Save_Ptr, Import => True;
      begin
         if S.Active_Container >= U8 (Max_Containers) then
            return Interfaces.C.Extensions.bool (False);
         end if;
         declare
            CI : constant Natural := Natural (S.Active_Container);
         begin
            while Containers (CI).Used and then Containers (CI).Item_Count > 0 loop
               exit when not Boolean (Container_Take (0));
               Took := True;
            end loop;
            if Containers (CI).Item_Count = 0 then
               S.Active_Container := 255;
            end if;
            if Took then
               Touch_Hud (S);
            end if;
            return Interfaces.C.Extensions.bool (Took);
         end;
      end;
   end Container_Take_All;

   function Inv_Equip_Backpack (Bp_Idx : U8) return Interfaces.C.Extensions.bool is
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return Interfaces.C.Extensions.bool (False);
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
         if not Found then return Interfaces.C.Extensions.bool (False); end if;
         declare
            It          : constant Item_Instance := S.Gear.Backpack (Raw_Idx);
            IR          : Item_Record;
            IR_Ok       : Boolean := False;
            Target_Slot : Equip_Slot := Slot_Weapon;
         begin
            if Has_Pak_Cache and then Pak_Header_Cache.Items_Count > 0 then
               Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (It.Base_Id), IR, IR_Ok);
            end if;
            if IR_Ok then
               for Bit in 0 .. 16 loop
                  if (IR.Slots_Mask and Shift_Left (U32'(1), Bit)) /= 0 then
                     Target_Slot := Equip_Slot (Bit);
                     exit;
                  end if;
               end loop;
            end if;
            if not IR_Ok or else IR.Slots_Mask = 0 then
               if IR_Ok and then (IR.Item_Type = 0 or else IR.Item_Type = 1) then
                  Target_Slot := Slot_Weapon;
               elsif IR_Ok and then IR.Item_Type = 6 then
                  Target_Slot := Slot_Shield;
               elsif IR_Ok and then IR.Item_Type = 2 then
                  Target_Slot := Slot_Chest3;
               else
                  Target_Slot := Slot_Chest1;
               end if;
            end if;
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
                  Get_Item_Box (Ctx, Old_It.Base_Id, OW, OH);
                  Add_To_Backpack (S.Gear, Old_It, OW, OH, Readd_Ok);
                  if not Readd_Ok then
                     Get_Item_Box (Ctx, It.Base_Id, NW, NH);
                     Add_To_Backpack (S.Gear, It, NW, NH, Dummy);
                     Set_Status (S, "No space to swap item", "Kein Platz zum Tauschen");
                     Touch_Hud (S);
                     return Interfaces.C.Extensions.bool (False);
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
               return Interfaces.C.Extensions.bool (True);
            end;
         end;
      end;
   end Inv_Equip_Backpack;

   function Inv_Unequip_Slot (Equip_Slot_U8 : U8) return Interfaces.C.Extensions.bool is
   begin
      if Equip_Slot_U8 > 16 or else Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return Interfaces.C.Extensions.bool (False);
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
         if not Pres then return Interfaces.C.Extensions.bool (False); end if;
         Get_Item_Box (Ctx, It.Base_Id, IW, IH);
         Add_To_Backpack (S.Gear, It, IW, IH, Added);
         if not Added then
            Set_Status (S, "Backpack full", "Rucksack voll");
            Touch_Hud (S);
            return Interfaces.C.Extensions.bool (False);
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
         return Interfaces.C.Extensions.bool (True);
      end;
   end Inv_Unequip_Slot;

   function Inv_Drop_Backpack (Bp_Idx : U8) return Interfaces.C.Extensions.bool is
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return Interfaces.C.Extensions.bool (False);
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
         if not Found then return Interfaces.C.Extensions.bool (False); end if;
         declare
            It     : constant Item_Instance := S.Gear.Backpack (Raw_Idx);
            P_Rec  : Entity_Record;
            P_Ok   : Boolean := False;
            Lv_Idx : U16;
            Sp_Ok  : Boolean := False;
            DX, DY : I32;
            H_Drop : Entity_Handle;
            Ent_Ok : Boolean := False;
            IR_Ok  : Boolean := False;
            IR     : Item_Record;
            Rec    : Entity_Record;
         begin
            Get_Entity (Player_Ent, P_Rec, P_Ok);
            if not P_Ok then return Interfaces.C.Extensions.bool (False); end if;
            Remove_From_Backpack (S.Gear, Raw_Idx);
            Spawn_Level_Item (It, Lv_Idx, Sp_Ok);
            DX := P_Rec.X_Px + 12;
            DY := P_Rec.Y_Px + 8;
            Snap_To_Walkable (Ctx, S, DX, DY);
            if Has_Pak_Cache and then Pak_Header_Cache.Items_Count > 0 then
               Read_Item_Record (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (It.Base_Id), IR, IR_Ok);
            end if;
            Alloc_Entity (Kind_Item, H_Drop, Ent_Ok);
            if Ent_Ok then
               Get_Entity (H_Drop, Rec, Ent_Ok);
               Rec.X_Px := DX; Rec.Y_Px := DY; Rec.Target_X := DX; Rec.Target_Y := DY;
               Rec.Pox_Asset_Id := (if IR_Ok and then IR.Inv_Pox_Asset_Id /= Invalid_Asset_Id then IR.Inv_Pox_Asset_Id else Small_Sack_Id);
               Rec.Name_Str_Id := (if IR_Ok then IR.Name_Str_Id else 0);
               Rec.Cnv_Id := Invalid_Idx_U16;
               Rec.Tint_Rgb565 := SoA.Affixes.Rarity_Tint_Rgb565 (Get_Rarity (It), Is_Ethereal (It), False, False);
               Rec.Hp := 1; Rec.Max_Hp := 1;
               Rec.Equip_Items (Slot_Weapon) := (if Sp_Ok then Lv_Idx else Invalid_Idx_U16);
               Set_Entity (H_Drop, Rec, Ent_Ok);
            end if;
            Touch_Hud (S);
            return Interfaces.C.Extensions.bool (True);
         end;
      end;
   end Inv_Drop_Backpack;

   function Pickup_Ground_Idx (Idx : U8) return Interfaces.C.Extensions.bool is
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address then
         return Interfaces.C.Extensions.bool (False);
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
         if not P_Ok then return Interfaces.C.Extensions.bool (False); end if;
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
                     return Interfaces.C.Extensions.bool (Ok);
                  end if;
                  Found_Count := Found_Count + 1;
               end if;
            end if;
         end loop;
         return Interfaces.C.Extensions.bool (False);
      end;
   end Pickup_Ground_Idx;

   function Interact_At (World_X, World_Y : I32) return Interfaces.C.Extensions.bool is
   begin
      if Save_Ptr = Null_Address or else Last_Ctx_Addr = Null_Address or else not Has_Pak_Cache then
         return Interfaces.C.Extensions.bool (False);
      end if;
      declare
         Ctx      : SoA_Shared_Context with Address => Last_Ctx_Addr, Import => True;
         S        : Save_World_Record  with Address => Save_Ptr, Import => True;
         P_Rec    : Entity_Record;
         Rec      : Entity_Record;
         P_Ok, Ok : Boolean := False;
         Trig     : Lvl_Trigger;
         DCX, DCY : I32;
         H        : Entity_Handle;
      begin
         Get_Entity (Player_Ent, P_Rec, P_Ok);
         if not P_Ok then return Interfaces.C.Extensions.bool (False); end if;
         for I in 0 .. 63 loop
            exit when not Read_Trigger (Ctx, S, U16 (I), Trig);
            if Trig.Kind = 2 then
               Door_Center_Px (Trig, DCX, DCY);
               if Near (World_X, World_Y, DCX, DCY, 56) and then Near (P_Rec.X_Px, P_Rec.Y_Px, DCX, DCY, 80) then
                  if Trig.Req_Title_Id /= 0 and then not Has_Title_Bit (S, U32 (Trig.Req_Title_Id)) then
                     Set_Status (S, "Locked: missing required title", "Verschlossen: benötigter Titel fehlt");
                  else
                     if Trig.Set_Title_Id /= 0 then Grant_Title_Bit (S, U32 (Trig.Set_Title_Id)); end if;
                     S.Door_Open_Mask := S.Door_Open_Mask xor Shift_Left (U64'(1), I);
                     Refresh_Fog (Ctx, S);
                     Enqueue_Audio (Ctx, Sfx_Door_Id, 200, Stereo_Pan (P_Rec.X_Px, DCX), 0);
                     Set_Status (S, "Door toggled", "Tür umgeschaltet");
                     S.Target_Door_Idx := Invalid_Idx_U16;
                     P_Rec.Target_X := P_Rec.X_Px; P_Rec.Target_Y := P_Rec.Y_Px;
                     S.Path_Len := 0; S.Path_Idx := 0;
                     Set_Entity (Player_Ent, P_Rec, Ok);
                  end if;
                  Ctx.World_Idle_Can_Sleep := Interfaces.C.Extensions.bool (False);
                  Touch_Hud (S);
                  return Interfaces.C.Extensions.bool (True);
               end if;
            end if;
         end loop;
         for Slot in 0 .. Max_Entities - 1 loop
            if Slot_Is_Valid (U16 (Slot)) then
               H := Slot_Handle (U16 (Slot));
               Get_Entity (H, Rec, Ok);
               if Ok and then Rec.Active then
                  if Rec.Kind = Kind_Chest and then Near (World_X, World_Y, Rec.X_Px, Rec.Y_Px, 48)
                    and then Near (P_Rec.X_Px, P_Rec.Y_Px, Rec.X_Px, Rec.Y_Px, 84)
                  then
                     for CI in Containers'Range loop
                        if Containers (CI).Used and then Containers (CI).Ent_Slot = U16 (Slot) then
                           S.Active_Container := U8 (CI);
                           Containers (CI).Opened := True;
                           Rec.Frame_Idx := Containers (CI).Open_Frame;
                           Set_Entity (H, Rec, Ok);
                           Enqueue_Audio (Ctx, Sfx_Door_Id, 160, Stereo_Pan (P_Rec.X_Px, Rec.X_Px), 0);
                           Set_Status (S, "Container opened", "Behälter geöffnet");
                           S.Target_Chest_Slot := Invalid_Idx_U16; P_Rec.Target_X := P_Rec.X_Px; P_Rec.Target_Y := P_Rec.Y_Px; S.Path_Len := 0; S.Path_Idx := 0; Set_Entity (Player_Ent, P_Rec, Ok);
                           Ctx.World_Idle_Can_Sleep := Interfaces.C.Extensions.bool (False);
                           Touch_Hud (S);
                           return Interfaces.C.Extensions.bool (True);
                        end if;
                     end loop;
                     Collect_Loot (S, H, Rec, Ok);
                     if Ok then
                        Ctx.World_Idle_Can_Sleep := Interfaces.C.Extensions.bool (False);
                        Touch_Hud (S);
                     end if;
                     return Interfaces.C.Extensions.bool (Ok);
                  elsif Rec.Kind = Kind_Item and then Near (World_X, World_Y, Rec.X_Px, Rec.Y_Px, 42)
                    and then Near (P_Rec.X_Px, P_Rec.Y_Px, Rec.X_Px, Rec.Y_Px, 72)
                  then
                     Collect_Loot (S, H, Rec, Ok);
                     if Ok then
                        Ctx.World_Idle_Can_Sleep := Interfaces.C.Extensions.bool (False);
                        Touch_Hud (S);
                     end if;
                     return Interfaces.C.Extensions.bool (Ok);
                  elsif Rec.Kind = Kind_Npc and then Near (World_X, World_Y, Rec.X_Px, Rec.Y_Px, 48)
                    and then Near (P_Rec.X_Px, P_Rec.Y_Px, Rec.X_Px, Rec.Y_Px, 96)
                  then
                     Cnv_Speaker_Name_Id := Rec.Name_Str_Id;
                     if Rec.Cnv_Id /= Invalid_Idx_U16 then
                        Open_Conversation_By_Id_With_Titles
                          (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, U32 (Rec.Cnv_Id), Cnv_State,
                           S.Campaign.Chapter_Id, 0, S.Title_Bits, Ok);
                     else
                        Open_Conversation_With_Titles
                          (Ctx.Pak_Base, Ctx.Pak_Size, Pak_Header_Cache, "corvus1.cnv", Cnv_State,
                           S.Campaign.Chapter_Id, 0, S.Title_Bits, Ok);
                     end if;
                     Apply_Cnv_Effects (Ctx, S);
                     Ctx.World_Idle_Can_Sleep := Interfaces.C.Extensions.bool (False);
                     Touch_Hud (S);
                     return Interfaces.C.Extensions.bool (True);
                  end if;
               end if;
            end if;
         end loop;
         return Interfaces.C.Extensions.bool (False);
      end;
   end Interact_At;

end Parity_Api;

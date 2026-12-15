with Interfaces; use Interfaces;
with SoA.Arenas;
with SoA.Affixes;

package body SoA.Items is
   use type System.Address;

   type Level_Items_Arr is array (0 .. Max_Level_Items - 1) of Item_Instance;
   type Vault_Used_Arr  is array (0 .. Max_Vault_Items - 1) of U8;
   type Vault_Items_Arr is array (0 .. Max_Vault_Items - 1) of Item_Instance;

   type Level_Pool_Block is record
      Used_Count : U16 := 0;
      Pad        : U16 := 0;
      Pad2       : U32 := 0;
      Items      : Level_Items_Arr;
   end record;

   type Vault_Pool_Block is record
      Used_Flags : Vault_Used_Arr := (others => 0);
      Items      : Vault_Items_Arr;
   end record;

   function Get_Level_Addr return System.Address is
   begin
      return SoA.Arenas.Arena_Subptr
        (SoA.Arenas.Level_Addr, SoA.Arenas.Level_Items_Off);
   end Get_Level_Addr;

   function Get_Vault_Addr return System.Address is
   begin
      return SoA.Arenas.Vault_Addr;
   end Get_Vault_Addr;

   function Get_Rarity (Item : Item_Instance) return Rarity_Kind is
      R : constant U16 := Item.Rarity_Flags and 7;
   begin
      if R <= 6 then
         return Rarity_Kind'Val (Natural (R));
      end if;
      return Rarity_Normal;
   end Get_Rarity;

   function Is_Ethereal (Item : Item_Instance) return Boolean is
   begin
      return (Item.Rarity_Flags and Flag_Ethereal) /= 0;
   end Is_Ethereal;

   function Is_Identified (Item : Item_Instance) return Boolean is
   begin
      return (Item.Rarity_Flags and Flag_Identified) /= 0;
   end Is_Identified;

   function Is_Charm (Item : Item_Instance) return Boolean is
   begin
      return (Item.Rarity_Flags and Flag_Is_Charm) /= 0;
   end Is_Charm;

   function Get_Socket_Count (Item : Item_Instance) return U8 is
      Raw : constant U16 := (Item.Rarity_Flags / 64) and 7;
   begin
      return U8 (if Raw > 4 then 4 else Raw);
   end Get_Socket_Count;

   function Get_Oathword_Id (Item : Item_Instance) return U8 is
   begin
      return U8 ((Item.Rarity_Flags / 512) and 15);
   end Get_Oathword_Id;

   function Pack_Rarity_Flags
     (Rarity     : Rarity_Kind;
      Identified : Boolean;
      Ethereal   : Boolean;
      Charm      : Boolean;
      Sockets    : U8;
      Oathword   : U8) return U16
   is
      F : U16 := U16 (Rarity_Kind'Pos (Rarity)) and 7;
      S : constant U16 := (if Sockets > 4 then 4 else U16 (Sockets));
      O : constant U16 := U16 (Oathword) and 15;
   begin
      if Identified then
         F := F or Flag_Identified;
      end if;
      if Ethereal then
         F := F or Flag_Ethereal;
      end if;
      if Charm then
         F := F or Flag_Is_Charm;
      end if;
      F := F or (S * 64) or (O * 512);
      return F;
   end Pack_Rarity_Flags;

   function Roll_Item
     (Base_Id        : U16;
      Seed           : U16;
      Ruleset        : Ruleset_Mode;
      Min_Rarity     : Rarity_Kind := Rarity_Normal;
      Force_Ethereal : Boolean := False;
      Force_Sockets  : U8 := 0;
      Is_Charm_Item  : Boolean := False) return Item_Instance
   is
      Item   : Item_Instance;
      Rarity : Rarity_Kind := Rarity_Normal;
      Eth    : Boolean := False;
      Socks  : U8 := 0;
      Roll_V : U16;
   begin
      Item.Base_Id := Base_Id;
      Item.Roll_Seed := Seed;
      Item.Durability := 100;

      if Ruleset = Classic_Purist then
         Item.Rarity_Flags := Pack_Rarity_Flags
           (Rarity_Normal, True, False, False, 0, 0);
         return Item;
      end if;

      Roll_V := Seed mod 100;
      if Is_Charm_Item then
         Rarity := Rarity_Magic;
         Item.Affix_Prefix := U16 ((Seed mod SoA.Affixes.Max_Charms) + 1);
      else
         Rarity := Min_Rarity;
         if Rarity = Rarity_Normal and then Force_Sockets = 0 then
            if Roll_V < 35 then
               Rarity := Rarity_Magic;
            elsif Roll_V < 55 then
               Rarity := Rarity_Rare;
            elsif Roll_V < 63 then
               Rarity := Rarity_Set;
            elsif Roll_V < 70 then
               Rarity := Rarity_Unique;
            elsif Roll_V < 82 then
               Rarity := Rarity_Normal;
               Socks := U8 ((Seed mod 3) + 2);
            end if;
         end if;
         if Force_Sockets > 0 then
            Socks := (if Force_Sockets > 4 then 4 else Force_Sockets);
         end if;
         Eth := Force_Ethereal or else ((Seed / 7) mod 15 = 0 and then Rarity /= Rarity_Oathword);
         if Rarity >= Rarity_Magic then
            Item.Affix_Prefix := U16 ((Seed mod SoA.Affixes.Max_Prefixes) + 1);
         end if;
         if Rarity >= Rarity_Magic and then ((Seed / 3) mod 2 = 0 or else Rarity >= Rarity_Rare) then
            Item.Affix_Suffix := U16 (((Seed / 3) mod SoA.Affixes.Max_Suffixes) + 1);
         end if;
         if Rarity >= Rarity_Rare then
            Item.Affix_Extra1 := U16 (((Seed / 5) mod SoA.Affixes.Max_Prefixes) + 1);
         end if;
         if Rarity >= Rarity_Unique then
            Item.Affix_Extra2 := U16 (((Seed / 11) mod SoA.Affixes.Max_Suffixes) + 1);
         end if;
      end if;

      Item.Rarity_Flags := Pack_Rarity_Flags
        (Rarity, True, Eth, Is_Charm_Item, Socks, 0);
      return Item;
   end Roll_Item;

   procedure Repair_Item (Item : in out Item_Instance; Ok : out Boolean) is
   begin
      if Is_Ethereal (Item) then
         Ok := False;
         return;
      end if;
      Item.Durability := 100;
      Ok := True;
   end Repair_Item;

   procedure Insert_Socket
     (Item        : in out Item_Instance;
      Socket_Id   : U8;
      Target_Mask : U8;
      Ok          : out Boolean)
   is
      Socks : constant U8 := Get_Socket_Count (Item);
      Oath  : U8;
   begin
      Ok := False;
      if Socket_Id = 0 or else Socket_Id > SoA.Affixes.Max_Sockets or else Socks = 0 or else Socks > 4 then
         return;
      end if;
      for I in 0 .. Integer (Socks) - 1 loop
         if Item.Sockets (I) = 0 then
            Item.Sockets (I) := Socket_Id;
            if I = Integer (Socks) - 1 and then Get_Rarity (Item) = Rarity_Normal then
               Oath := SoA.Affixes.Match_Oathword
                 (Item.Sockets (0), Item.Sockets (1), Item.Sockets (2), Item.Sockets (3),
                  Socks, Target_Mask);
               if Oath > 0 then
                  Item.Rarity_Flags := Pack_Rarity_Flags
                    (Rarity_Oathword, True, Is_Ethereal (Item), False, Socks, Oath);
               end if;
            end if;
            Ok := True;
            return;
         end if;
      end loop;
   end Insert_Socket;

   procedure Init_Hero_Gear (Gear : out Hero_Gear_State) is
   begin
      Gear.Equip_Present      := (others => False);
      Gear.Alt_Weapon_Present := False;
      Gear.Alt_Shield_Present := False;
      Gear.Using_Alt_Set      := False;
      Gear.Backpack_Used      := (others => False);
      Gear.Bp_Grid            := (others => (others => Invalid_Idx_U16));
      Gear.Bp_X               := (others => 0);
      Gear.Bp_Y               := (others => 0);
      Gear.Reliquary_Used     := (others => False);
      Gear.Rel_Grid           := (others => (others => 255));
      Gear.Runes_Count        := (others => 0);
      Gear.Monster_Trophies   := 0;
      Gear.Crowns             := 0;
   end Init_Hero_Gear;

   procedure Toggle_Weapon_Swap (Gear : in out Hero_Gear_State) is
      Tmp_W  : constant Item_Instance := Gear.Equip (Slot_Weapon);
      Tmp_S  : constant Item_Instance := Gear.Equip (Slot_Shield);
      Pres_W : constant Boolean := Gear.Equip_Present (Slot_Weapon);
      Pres_S : constant Boolean := Gear.Equip_Present (Slot_Shield);
   begin
      Gear.Equip (Slot_Weapon)         := Gear.Alt_Weapon;
      Gear.Equip (Slot_Shield)         := Gear.Alt_Shield;
      Gear.Equip_Present (Slot_Weapon) := Gear.Alt_Weapon_Present;
      Gear.Equip_Present (Slot_Shield) := Gear.Alt_Shield_Present;
      Gear.Alt_Weapon                  := Tmp_W;
      Gear.Alt_Shield                  := Tmp_S;
      Gear.Alt_Weapon_Present          := Pres_W;
      Gear.Alt_Shield_Present          := Pres_S;
      Gear.Using_Alt_Set               := not Gear.Using_Alt_Set;
   end Toggle_Weapon_Swap;

   procedure Add_To_Backpack
     (Gear    : in out Hero_Gear_State;
      Item    : Item_Instance;
      W, H    : U16;
      Ok      : out Boolean)
   is
      IW   : constant Natural := (if W = 0 then 1 elsif W > Backpack_W then Backpack_W else Natural (W));
      IH   : constant Natural := (if H = 0 then 1 elsif H > Backpack_H then Backpack_H else Natural (H));
      Slot : Natural := Max_Backpack_Items;
      Fits : Boolean;
   begin
      Ok := False;
      for I in Gear.Backpack_Used'Range loop
         if not Gear.Backpack_Used (I) then
            Slot := I;
            exit;
         end if;
      end loop;
      if Slot >= Max_Backpack_Items then
         return;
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
               Gear.Backpack (Slot) := Item;
               Gear.Backpack_Used (Slot) := True;
               Gear.Bp_X (Slot) := U8 (GX);
               Gear.Bp_Y (Slot) := U8 (GY);
               for DY in 0 .. IH - 1 loop
                  for DX in 0 .. IW - 1 loop
                     Gear.Bp_Grid (GX + DX, GY + DY) := U16 (Slot);
                  end loop;
               end loop;
               Ok := True;
               return;
            end if;
         end loop;
      end loop;
   end Add_To_Backpack;

   procedure Remove_From_Backpack
     (Gear    : in out Hero_Gear_State;
      Slot    : Natural) is
   begin
      if Slot >= Max_Backpack_Items then
         return;
      end if;
      Gear.Backpack_Used (Slot) := False;
      Gear.Bp_X (Slot) := 0;
      Gear.Bp_Y (Slot) := 0;
      for GY in 0 .. Backpack_H - 1 loop
         for GX in 0 .. Backpack_W - 1 loop
            if Gear.Bp_Grid (GX, GY) = U16 (Slot) then
               Gear.Bp_Grid (GX, GY) := Invalid_Idx_U16;
            end if;
         end loop;
      end loop;
   end Remove_From_Backpack;

   procedure Place_In_Reliquary
     (Gear     : in out Hero_Gear_State;
      Item     : Item_Instance;
      W, H     : U16;
      Ok       : out Boolean)
   is
      CW   : constant Natural := (if W = 0 then 1 elsif W > Reliquary_W then Reliquary_W else Natural (W));
      CH   : constant Natural := (if H = 0 then 1 elsif H > Reliquary_H then Reliquary_H else Natural (H));
      Slot : Natural := Max_Reliquary;
      Fits : Boolean;
   begin
      Ok := False;
      if not Is_Charm (Item) then
         return;
      end if;
      for I in Gear.Reliquary_Used'Range loop
         if not Gear.Reliquary_Used (I) then
            Slot := I;
            exit;
         end if;
      end loop;
      if Slot >= Max_Reliquary then
         return;
      end if;

      for GY in 0 .. Reliquary_H - CH loop
         for GX in 0 .. Reliquary_W - CW loop
            Fits := True;
            for DY in 0 .. CH - 1 loop
               for DX in 0 .. CW - 1 loop
                  if Gear.Rel_Grid (GX + DX, GY + DY) /= 255 then
                     Fits := False;
                  end if;
               end loop;
            end loop;
            if Fits then
               Gear.Reliquary (Slot) := Item;
               Gear.Reliquary_Used (Slot) := True;
               for DY in 0 .. CH - 1 loop
                  for DX in 0 .. CW - 1 loop
                     Gear.Rel_Grid (GX + DX, GY + DY) := U8 (Slot);
                  end loop;
               end loop;
               Ok := True;
               return;
            end if;
         end loop;
      end loop;
   end Place_In_Reliquary;

   procedure Crucible_Transmute
     (Gear           : in out Hero_Gear_State;
      Recipe         : Crucible_Recipe;
      Target         : in out Item_Instance;
      Rune_Or_Gem_Id : U8;
      Target_Mask    : U8;
      Ok             : out Boolean)
   is
      Socks : U8;
   begin
      Ok := False;
      case Recipe is
         when Recipe_Upgrade_3_Runes =>
            if ((Rune_Or_Gem_Id >= 1 and then Rune_Or_Gem_Id <= 15)
                or else (Rune_Or_Gem_Id >= 17 and then Rune_Or_Gem_Id <= 23)) and then
               Integer (Rune_Or_Gem_Id) in Gear.Runes_Count'Range and then
               Gear.Runes_Count (Integer (Rune_Or_Gem_Id)) >= 3
            then
               Gear.Runes_Count (Integer (Rune_Or_Gem_Id)) :=
                 Gear.Runes_Count (Integer (Rune_Or_Gem_Id)) - 3;
               Gear.Runes_Count (Integer (Rune_Or_Gem_Id) + 1) :=
                 Gear.Runes_Count (Integer (Rune_Or_Gem_Id) + 1) + 1;
               Ok := True;
            end if;
         when Recipe_Punch_Socket_Rare =>
            Socks := Get_Socket_Count (Target);
            if not Is_Charm (Target) and then Get_Rarity (Target) = Rarity_Rare and then Socks < 4 and then Gear.Crowns >= 500 then
               Gear.Crowns := Gear.Crowns - 500;
               Target.Rarity_Flags := Pack_Rarity_Flags
                 (Rarity_Rare, True, Is_Ethereal (Target), False, Socks + 1, 0);
               Ok := True;
            end if;
         when Recipe_Reroll_Magic =>
            if not Is_Charm (Target) and then Get_Rarity (Target) = Rarity_Magic then
               Target.Roll_Seed := Target.Roll_Seed + 17 + U16 (Rune_Or_Gem_Id) + U16 (Target_Mask);
               Target.Affix_Prefix := U16 ((Target.Roll_Seed mod SoA.Affixes.Max_Prefixes) + 1);
               Target.Affix_Suffix := U16 (((Target.Roll_Seed / 3) mod SoA.Affixes.Max_Suffixes) + 1);
               Target.Affix_Extra1 := 0;
               Target.Affix_Extra2 := 0;
               Ok := True;
            end if;
         when Recipe_Blood_Craft =>
            if not Is_Charm (Target) and then Gear.Monster_Trophies >= 1 and then Gear.Crowns >= 250 then
               Gear.Monster_Trophies := Gear.Monster_Trophies - 1;
               Gear.Crowns := Gear.Crowns - 250;
               Target.Affix_Prefix := 11;
               Target.Affix_Suffix := 9;
               Target.Affix_Extra1 := 14;
               Target.Affix_Extra2 := 0;
               Target.Rarity_Flags := Pack_Rarity_Flags
                 (Rarity_Crafted, True, False, False, Get_Socket_Count (Target), 0);
               Ok := True;
            end if;
         when Recipe_Mystic_Craft =>
            if not Is_Charm (Target) and then Gear.Monster_Trophies >= 1 and then Gear.Crowns >= 250 then
               Gear.Monster_Trophies := Gear.Monster_Trophies - 1;
               Gear.Crowns := Gear.Crowns - 250;
               Target.Affix_Prefix := 15;
               Target.Affix_Suffix := 12;
               Target.Affix_Extra1 := 5;
               Target.Affix_Extra2 := 0;
               Target.Rarity_Flags := Pack_Rarity_Flags
                 (Rarity_Crafted, True, False, False, Get_Socket_Count (Target), 0);
               Ok := True;
            end if;
      end case;
   end Crucible_Transmute;

   procedure Apply_Affix (Tot : in out Gear_Totals; E : SoA.Affixes.Affix_Effect) is
   begin
      Tot.Stat_Mods (E.Stat_Idx) := Tot.Stat_Mods (E.Stat_Idx) + E.Stat_Delta;
      Tot.Dmg_Min (4) := Tot.Dmg_Min (4) + E.Dmg_Elem_Cold;
      Tot.Dmg_Max (4) := Tot.Dmg_Max (4) + E.Dmg_Elem_Cold;
      Tot.Dmg_Min (3) := Tot.Dmg_Min (3) + E.Dmg_Elem_Heat;
      Tot.Dmg_Max (3) := Tot.Dmg_Max (3) + E.Dmg_Elem_Heat;
      if E.All_Res_Pct /= 0 then
         for R in Res_Index loop
            Tot.Res_Pct (R) := Tot.Res_Pct (R) + E.All_Res_Pct;
         end loop;
      end if;
      Tot.Life_Leech_Pct := Tot.Life_Leech_Pct + E.Life_Leech_Pct;
      Tot.Mana_Leech_Pct := Tot.Mana_Leech_Pct + E.Mana_Leech_Pct;
      Tot.Crushing_Blow_Pct := Tot.Crushing_Blow_Pct + E.Crushing_Blow_Pct;
      Tot.Spell_Ranks := Tot.Spell_Ranks + E.Spell_Ranks;
      if E.CTC_Frost_Pct > 0 then
         Tot.CTC_Frost_Pct := U8'Min (100, Tot.CTC_Frost_Pct + E.CTC_Frost_Pct);
      end if;
      if E.CTC_Flame_Pct > 0 then
         Tot.CTC_Flame_Pct := U8'Min (100, Tot.CTC_Flame_Pct + E.CTC_Flame_Pct);
      end if;
   end Apply_Affix;

   procedure Compute_Gear_Totals
     (Pak_Base  : System.Address;
      Pak_Size  : U64;
      Header    : Pak_Header;
      Gear      : Hero_Gear_State;
      Combat_On : Boolean;
      Out_Tot   : out Gear_Totals)
   is
      Rec        : Item_Record;
      Rec_Ok     : Boolean;
      Eth_Scale  : I16;
      Rarity     : Rarity_Kind;
      Max_Rarity : Rarity_Kind := Rarity_Normal;
      Any_Eth    : Boolean := False;
      Oath       : SoA.Affixes.Oathword_Def;
      CDef       : SoA.Affixes.Charm_Def;
   begin
      Out_Tot := (others => <>);

      for Slot in Equip_Slot loop
         if Gear.Equip_Present (Slot) then
            declare
               It : constant Item_Instance := Gear.Equip (Slot);
            begin
               Read_Item_Record (Pak_Base, Pak_Size, Header, U32 (It.Base_Id), Rec, Rec_Ok);
               if Rec_Ok then
                  if (Slot /= Slot_Weapon and then Slot /= Slot_Shield)
                    or else Combat_On
                    or else (Slot = Slot_Shield and then Rec.Item_Type = 6)
                  then
                     Eth_Scale := (if Is_Ethereal (It) then 135 else 100);
                     if Is_Ethereal (It) then
                        Any_Eth := True;
                     end if;
                     Rarity := Get_Rarity (It);
                     if Rarity_Kind'Pos (Rarity) > Rarity_Kind'Pos (Max_Rarity) then
                        Max_Rarity := Rarity;
                     end if;

                     if Rec.Item_Type = 1 or else Rec.Item_Type = 4 then
                        Out_Tot.Has_Weapon := True;
                        if Rec.Item_Type = 4 then
                           Out_Tot.Has_Bow := True;
                        end if;
                        if I32 (Rec.Range_Px) > Out_Tot.Weapon_Range_Px then
                           Out_Tot.Weapon_Range_Px := I32 (Rec.Range_Px);
                        end if;
                     elsif Rec.Item_Type = 5 then
                        Out_Tot.Has_Quiver := True;
                     end if;

                     for D in Dmg_Index loop
                        Out_Tot.Dmg_Min (D) := Out_Tot.Dmg_Min (D) +
                          I16 ((I32 (Rec.Dmg_Min (Integer (D))) * I32 (Eth_Scale)) / 100);
                        Out_Tot.Dmg_Max (D) := Out_Tot.Dmg_Max (D) +
                          I16 ((I32 (Rec.Dmg_Max (Integer (D))) * I32 (Eth_Scale)) / 100);
                     end loop;
                     for R in Res_Index loop
                        Out_Tot.Res_Inv (R) := Out_Tot.Res_Inv (R) +
                          I16 ((I32 (Rec.Res_Inv (Integer (R))) * I32 (Eth_Scale)) / 100);
                        Out_Tot.Res_Pct (R) := Out_Tot.Res_Pct (R) + Rec.Res_Pct (Integer (R));
                     end loop;
                     for S in Stat_Index loop
                        Out_Tot.Stat_Mods (S) := Out_Tot.Stat_Mods (S) + Rec.Stat_Mods (Integer (S));
                     end loop;

                     if It.Affix_Prefix > 0 then
                        Apply_Affix (Out_Tot, SoA.Affixes.Get_Prefix (It.Affix_Prefix));
                     end if;
                     if It.Affix_Suffix > 0 then
                        Apply_Affix (Out_Tot, SoA.Affixes.Get_Suffix (It.Affix_Suffix));
                     end if;
                     if It.Affix_Extra1 > 0 then
                        Apply_Affix (Out_Tot, SoA.Affixes.Get_Prefix (It.Affix_Extra1));
                     end if;
                     if It.Affix_Extra2 > 0 then
                        Apply_Affix (Out_Tot, SoA.Affixes.Get_Suffix (It.Affix_Extra2));
                     end if;

                     for K in 0 .. 3 loop
                        if It.Sockets (K) > 0 then
                           Apply_Affix
                             (Out_Tot,
                              SoA.Affixes.Get_Socket_Bonus (It.Sockets (K), Slot = Slot_Weapon));
                        end if;
                     end loop;

                     if Get_Oathword_Id (It) > 0 then
                        Oath := SoA.Affixes.Get_Oathword (Get_Oathword_Id (It));
                        Out_Tot.Stat_Mods (7) := Out_Tot.Stat_Mods (7) + Oath.Attack_Rec_Delta;
                        Out_Tot.Stat_Mods (8) := Out_Tot.Stat_Mods (8) + Oath.Hit_Rec_Delta;
                        Out_Tot.Stat_Mods (12) := Out_Tot.Stat_Mods (12) + Oath.Recharge_Delta;
                        Out_Tot.Stat_Mods (5) := Out_Tot.Stat_Mods (5) + Oath.Stealth_Delta;
                        Out_Tot.Stat_Mods (6) := Out_Tot.Stat_Mods (6) - Oath.Min_Level_Restr;
                        Out_Tot.Crushing_Blow_Pct := Out_Tot.Crushing_Blow_Pct + Oath.Crushing_Blow_Pct;
                        Out_Tot.Life_Leech_Pct := Out_Tot.Life_Leech_Pct + Oath.Life_Leech_Pct;
                        Out_Tot.Mana_Leech_Pct := Out_Tot.Mana_Leech_Pct + Oath.Mana_Leech_Pct;
                        Out_Tot.Spell_Ranks := Out_Tot.Spell_Ranks + Oath.Spell_Ranks;
                        if Oath.CTC_Frost_Pct > 0 then
                           Out_Tot.CTC_Frost_Pct := U8'Min (100, Out_Tot.CTC_Frost_Pct + Oath.CTC_Frost_Pct);
                        end if;
                        if Oath.Grants_Shadow then
                           Out_Tot.Grants_Shadow := True;
                        end if;
                        if Oath.Grants_Flame_Thorns then
                           Out_Tot.Grants_Flame_Thorns := True;
                        end if;
                        for R in Res_Index loop
                           Out_Tot.Res_Pct (R) := Out_Tot.Res_Pct (R) + Oath.All_Res_Pct;
                        end loop;
                     end if;
                  end if;
               end if;
            end;
         end if;
      end loop;

      for I in Gear.Reliquary_Used'Range loop
         if Gear.Reliquary_Used (I) and then Is_Charm (Gear.Reliquary (I))
           and then Gear.Reliquary (I).Affix_Prefix <= U16 (U8'Last)
         then
            CDef := SoA.Affixes.Get_Charm (U8 (Gear.Reliquary (I).Affix_Prefix));
            if CDef.Charm_Id > 0 then
               Out_Tot.Stat_Mods (CDef.Stat_Idx) :=
                 Out_Tot.Stat_Mods (CDef.Stat_Idx) + CDef.Stat_Delta;
               Out_Tot.Stat_Mods (4) := Out_Tot.Stat_Mods (4) + CDef.Combat_Mastery;
               if CDef.All_Res_Pct /= 0 then
                  for R in Res_Index loop
                     Out_Tot.Res_Pct (R) := Out_Tot.Res_Pct (R) + CDef.All_Res_Pct;
                  end loop;
               end if;
            end if;
         end if;
      end loop;

      Out_Tot.Visual_Tint_Rgb565 := SoA.Affixes.Rarity_Tint_Rgb565
        (Max_Rarity,
         Out_Tot.CTC_Frost_Pct > 0,
         Out_Tot.CTC_Flame_Pct > 0 or else Out_Tot.Grants_Flame_Thorns,
         Any_Eth);
   end Compute_Gear_Totals;

   procedure Reset_Level_Items is
      Base : constant System.Address := Get_Level_Addr;
   begin
      if Base /= System.Null_Address then
         declare
            Pool : Level_Pool_Block with Address => Base, Import => True;
         begin
            Pool.Used_Count := 0;
         end;
      end if;
   end Reset_Level_Items;

   procedure Spawn_Level_Item (Item : Item_Instance; Out_Idx : out U16; Ok : out Boolean) is
      Base : constant System.Address := Get_Level_Addr;
   begin
      Out_Idx := Invalid_Idx_U16;
      Ok := False;
      if Base = System.Null_Address then
         return;
      end if;
      declare
         Pool : Level_Pool_Block with Address => Base, Import => True;
      begin
         if Pool.Used_Count < Max_Level_Items then
            Out_Idx := Pool.Used_Count;
            Pool.Items (Integer (Pool.Used_Count)) := Item;
            Pool.Used_Count := Pool.Used_Count + 1;
            Ok := True;
         end if;
      end;
   end Spawn_Level_Item;

   procedure Get_Level_Item (Idx : U16; Out_Item : out Item_Instance; Ok : out Boolean) is
      Base : constant System.Address := Get_Level_Addr;
   begin
      Out_Item := (others => <>);
      Ok := False;
      if Base = System.Null_Address then
         return;
      end if;
      declare
         Pool : Level_Pool_Block with Address => Base, Import => True;
      begin
         if Idx < Pool.Used_Count then
            Out_Item := Pool.Items (Integer (Idx));
            Ok := True;
         end if;
      end;
   end Get_Level_Item;

   function Level_Item_Count return U16 is
      Base : constant System.Address := Get_Level_Addr;
   begin
      if Base = System.Null_Address then
         return 0;
      end if;
      declare
         Pool : Level_Pool_Block with Address => Base, Import => True;
      begin
         return Pool.Used_Count;
      end;
   end Level_Item_Count;

   procedure Init_Shared_Vault is
      Base : constant System.Address := Get_Vault_Addr;
   begin
      if Base /= System.Null_Address then
         declare
            Vault : Vault_Pool_Block with Address => Base, Import => True;
         begin
            Vault.Used_Flags := (others => 0);
         end;
      end if;
   end Init_Shared_Vault;

   procedure Vault_Deposit (Slot : U16; Item : Item_Instance; Ok : out Boolean) is
      Base : constant System.Address := Get_Vault_Addr;
   begin
      Ok := False;
      if Base = System.Null_Address or else Slot >= Max_Vault_Items then
         return;
      end if;
      declare
         Vault : Vault_Pool_Block with Address => Base, Import => True;
      begin
         Vault.Items (Integer (Slot)) := Item;
         Vault.Used_Flags (Integer (Slot)) := 1;
         Ok := True;
      end;
   end Vault_Deposit;

   procedure Vault_Withdraw (Slot : U16; Out_Item : out Item_Instance; Ok : out Boolean) is
      Base : constant System.Address := Get_Vault_Addr;
   begin
      Out_Item := (others => <>);
      Ok := False;
      if Base = System.Null_Address or else Slot >= Max_Vault_Items then
         return;
      end if;
      declare
         Vault : Vault_Pool_Block with Address => Base, Import => True;
      begin
         if Vault.Used_Flags (Integer (Slot)) /= 0 then
            Out_Item := Vault.Items (Integer (Slot));
            Vault.Used_Flags (Integer (Slot)) := 0;
            Ok := True;
         end if;
      end;
   end Vault_Withdraw;

   function Vault_Slot_Used (Slot : U16) return Boolean is
      Base : constant System.Address := Get_Vault_Addr;
   begin
      if Base = System.Null_Address or else Slot >= Max_Vault_Items then
         return False;
      end if;
      declare
         Vault : Vault_Pool_Block with Address => Base, Import => True;
      begin
         return Vault.Used_Flags (Integer (Slot)) /= 0;
      end;
   end Vault_Slot_Used;

end SoA.Items;

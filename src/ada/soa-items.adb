with Interfaces; use Interfaces;
with System.Storage_Elements; use System.Storage_Elements;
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
   pragma Compile_Time_Error
     (Vault_Pool_Block'Size /= Max_Vault_Items * 21 * 8,
      "Vault pool must have no padding");
   pragma Compile_Time_Error
     (Vault_Pool_Block'Size / 8 >
        Natural (SoA.Arenas.World_Static_Off - SoA.Arenas.Vault_Static_Off),
      "Vault pool exceeds static arena space");

   function Vault_Byte_Size return U32 is
     (U32 (Vault_Pool_Block'Size / 8));

   function Valid_Item_Instance (It : Item_Instance) return Boolean is
      R     : constant U16 := It.Rarity_Flags and 7;
      Socks : constant U16 := (It.Rarity_Flags / 64) and 7;
      Oath  : constant U8 := Get_Oathword_Id (It);
   begin
      if R > 6 or else Socks > 4 or else Oath > SoA.Affixes.Max_Oathwords
        or else ((R = U16 (Rarity_Kind'Pos (Rarity_Oathword))) /= (Oath /= 0))
      then
         return False;
      end if;
      if (It.Rarity_Flags and Flag_Is_Charm) /= 0 then
         if It.Affix_Prefix not in 1 .. SoA.Affixes.Max_Charms
           or else It.Affix_Suffix /= 0 or else It.Affix_Extra1 /= 0 or else It.Affix_Extra2 /= 0
           or else Socks /= 0 or else Oath /= 0
         then
            return False;
         end if;
         for K in It.Sockets'Range loop
            if It.Sockets (K) /= 0 then
               return False;
            end if;
         end loop;
      else
         if It.Affix_Prefix > U16 (SoA.Affixes.Max_Prefixes)
           or else It.Affix_Suffix > U16 (SoA.Affixes.Max_Suffixes)
           or else It.Affix_Extra1 > U16 (SoA.Affixes.Max_Prefixes)
           or else It.Affix_Extra2 > U16 (SoA.Affixes.Max_Suffixes)
         then
            return False;
         end if;
         for K in It.Sockets'Range loop
            if (U16 (K) >= Socks and then It.Sockets (K) /= 0)
              or else (U16 (K) < Socks and then It.Sockets (K) > U8 (SoA.Affixes.Max_Sockets))
            then
               return False;
            end if;
         end loop;
         if Oath /= 0 and then SoA.Affixes.Match_Oathword
           (It.Sockets (0), It.Sockets (1), It.Sockets (2), It.Sockets (3),
            U8 (Socks), SoA.Affixes.Get_Oathword (Oath).Target_Mask) /= Oath
         then
            return False;
         end if;
      end if;
      return True;
   end Valid_Item_Instance;

   function Valid_Item_With_Pak
     (Pak_Base : System.Address; Pak_Size : U64; Header : Pak_Header;
      Has_Pak : Boolean; It : Item_Instance) return Boolean
   is
      Rec : Item_Record;
      Ok  : Boolean;
   begin
      if not Valid_Item_Instance (It) then
         return False;
      elsif Is_Charm (It) then
         return True;
      elsif Has_Pak and then Pak_Base /= System.Null_Address then
         Read_Item_Record (Pak_Base, Pak_Size, Header, U32 (It.Base_Id), Rec, Ok);
         return Ok;
      end if;
      return False;
   end Valid_Item_With_Pak;

   function Validate_Vault_Buffer
     (Buf : System.Address; Byte_Len : U32; Pak_Base : System.Address;
      Pak_Size : U64; Header : Pak_Header; Has_Pak : Boolean) return Boolean
   is
   begin
      if Buf = System.Null_Address
        or else Byte_Len /= Vault_Byte_Size
        or else To_Integer (Buf) mod Integer_Address (Vault_Pool_Block'Alignment) /= 0
      then
         return False;
      end if;
      declare
         Vault : Vault_Pool_Block with Address => Buf, Import => True;
      begin
         for I in Vault.Used_Flags'Range loop
            if Vault.Used_Flags (I) not in 0 | 1
              or else (Vault.Used_Flags (I) = 1
                and then not Valid_Item_With_Pak (Pak_Base, Pak_Size, Header, Has_Pak, Vault.Items (I)))
            then
               return False;
            end if;
         end loop;
         return True;
      end;
   end Validate_Vault_Buffer;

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
         Rarity := (if Min_Rarity = Rarity_Oathword then Rarity_Unique else Min_Rarity);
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
      if Socket_Id not in 1 .. SoA.Affixes.Max_Sockets or else Socks = 0
        or else not Valid_Item_Instance (Item)
      then
         return;
      end if;
      for I in 0 .. Integer (Socks) - 1 loop
         if Item.Sockets (I) = 0 then
            Item.Sockets (I) := Socket_Id;
            if Get_Rarity (Item) = Rarity_Normal then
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
      IW   : constant Natural := Natural (W);
      IH   : constant Natural := Natural (H);
      Slot : Natural := Max_Backpack_Items;
      Fits : Boolean;
   begin
      Ok := False;
      if W = 0 or else H = 0 or else W > Backpack_W or else H > Backpack_H then
         return;
      end if;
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

   procedure Place_In_Backpack_At
     (Gear       : in out Hero_Gear_State;
      Item       : Item_Instance;
      GX, GY, W, H : U16;
      Ok         : out Boolean)
   is
      IW   : constant Natural := Natural (W);
      IH   : constant Natural := Natural (H);
      Slot : Natural := Max_Backpack_Items;
   begin
      Ok := False;
      if W = 0 or else H = 0 or else W > Backpack_W or else H > Backpack_H
        or else Natural (GX) + IW > Backpack_W or else Natural (GY) + IH > Backpack_H
      then
         return;
      end if;
      for I in Gear.Backpack_Used'Range loop
         if not Gear.Backpack_Used (I) then
            Slot := I;
            exit;
         end if;
      end loop;
      if Slot >= Max_Backpack_Items then
         return;
      end if;

      for DY in 0 .. IH - 1 loop
         for DX in 0 .. IW - 1 loop
            if Gear.Bp_Grid (Natural (GX) + DX, Natural (GY) + DY) /= Invalid_Idx_U16 then
               return;
            end if;
         end loop;
      end loop;

      Gear.Backpack (Slot) := Item;
      Gear.Backpack_Used (Slot) := True;
      Gear.Bp_X (Slot) := U8 (GX);
      Gear.Bp_Y (Slot) := U8 (GY);
      for DY in 0 .. IH - 1 loop
         for DX in 0 .. IW - 1 loop
            Gear.Bp_Grid (Natural (GX) + DX, Natural (GY) + DY) := U16 (Slot);
         end loop;
      end loop;
      Ok := True;
   end Place_In_Backpack_At;

   procedure Move_Backpack_Item
     (Gear          : in out Hero_Gear_State;
      Active_Idx    : U8;
      New_X, New_Y, W, H : U16;
      Ok            : out Boolean)
   is
      pragma Unreferenced (W, H);
      IW      : Natural := 0;
      IH      : Natural := 0;
      Old_X   : Natural;
      Old_Y   : Natural;
      Raw_Idx : Natural := Max_Backpack_Items;
      Seen    : Natural := 0;
      Cell    : U16;
   begin
      Ok := False;
      for I in 0 .. Max_Backpack_Items - 1 loop
         if Gear.Backpack_Used (I) then
            if Seen = Natural (Active_Idx) then
               Raw_Idx := I;
               exit;
            end if;
            Seen := Seen + 1;
         end if;
      end loop;
      if Raw_Idx >= Max_Backpack_Items then
         return;
      end if;

      --  The saved grid stores each item's footprint.
      Old_X := Natural (Gear.Bp_X (Raw_Idx));
      Old_Y := Natural (Gear.Bp_Y (Raw_Idx));
      if Old_X >= Backpack_W or else Old_Y >= Backpack_H then
         return;
      end if;
      while Old_X + IW < Backpack_W
        and then Gear.Bp_Grid (Old_X + IW, Old_Y) = U16 (Raw_Idx)
      loop
         IW := IW + 1;
      end loop;
      while Old_Y + IH < Backpack_H
        and then Gear.Bp_Grid (Old_X, Old_Y + IH) = U16 (Raw_Idx)
      loop
         IH := IH + 1;
      end loop;
      if IW = 0 or else IH = 0
        or else Natural (New_X) + IW > Backpack_W or else Natural (New_Y) + IH > Backpack_H
      then
         return;
      end if;

      for DY in 0 .. IH - 1 loop
         for DX in 0 .. IW - 1 loop
            Cell := Gear.Bp_Grid (Natural (New_X) + DX, Natural (New_Y) + DY);
            if Cell /= Invalid_Idx_U16 and then Cell /= U16 (Raw_Idx) then
               return;
            end if;
         end loop;
      end loop;

      for GY in 0 .. Backpack_H - 1 loop
         for GX in 0 .. Backpack_W - 1 loop
            if (Gear.Bp_Grid (GX, GY) = U16 (Raw_Idx)) /=
              (GX in Old_X .. Old_X + IW - 1 and then GY in Old_Y .. Old_Y + IH - 1)
            then
               return;
            end if;
         end loop;
      end loop;

      for DY in 0 .. IH - 1 loop
         for DX in 0 .. IW - 1 loop
            Gear.Bp_Grid (Old_X + DX, Old_Y + DY) := Invalid_Idx_U16;
         end loop;
      end loop;

      Gear.Bp_X (Raw_Idx) := U8 (New_X);
      Gear.Bp_Y (Raw_Idx) := U8 (New_Y);
      for DY in 0 .. IH - 1 loop
         for DX in 0 .. IW - 1 loop
            Gear.Bp_Grid (Natural (New_X) + DX, Natural (New_Y) + DY) := U16 (Raw_Idx);
         end loop;
      end loop;
      Ok := True;
   end Move_Backpack_Item;

   procedure Place_In_Reliquary
     (Gear     : in out Hero_Gear_State;
      Item     : Item_Instance;
      W, H     : U16;
      Ok       : out Boolean)
   is
      pragma Unreferenced (W, H);
      Def  : SoA.Affixes.Charm_Def;
      CW   : Natural;
      CH   : Natural;
      Slot : Natural := Max_Reliquary;
      Fits : Boolean;
   begin
      Ok := False;
      if not Is_Charm (Item) or else Item.Affix_Prefix > SoA.Affixes.Max_Charms then
         return;
      end if;
      Def := SoA.Affixes.Get_Charm (U8 (Item.Affix_Prefix));
      CW := Natural (Def.Width);
      CH := Natural (Def.Height);
      if Def.Charm_Id = 0 or else CW not in 1 .. Reliquary_W or else CH not in 1 .. Reliquary_H then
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
               Gear.Runes_Count (Integer (Rune_Or_Gem_Id)) >= 3 and then
               Gear.Runes_Count (Integer (Rune_Or_Gem_Id) + 1) < U16'Last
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
                 (Rarity_Crafted, True, Is_Ethereal (Target), False, Get_Socket_Count (Target), 0);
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
                 (Rarity_Crafted, True, Is_Ethereal (Target), False, Get_Socket_Count (Target), 0);
               Ok := True;
            end if;
      end case;
   end Crucible_Transmute;

   type Stat_Accumulator is array (Stat_Index) of I32;
   type Dmg_Accumulator is array (Dmg_Index) of I32;
   type Res_Accumulator is array (Res_Index) of I32;

   type Gear_Accumulator is record
      Stat_Mods          : Stat_Accumulator := (others => 0);
      Dmg_Min            : Dmg_Accumulator := (others => 0);
      Dmg_Max            : Dmg_Accumulator := (others => 0);
      Res_Inv            : Res_Accumulator := (others => 0);
      Res_Pct            : Res_Accumulator := (others => 0);
      Life_Leech_Pct     : I32 := 0;
      Mana_Leech_Pct     : I32 := 0;
      Crushing_Blow_Pct  : I32 := 0;
      Spell_Ranks        : I32 := 0;
      CTC_Frost_Pct      : I32 := 0;
      CTC_Flame_Pct      : I32 := 0;
   end record;

   function Clamp_I16 (Value : I32) return I16 is
     (I16 (I32'Max (I32 (I16'First), I32'Min (I32 (I16'Last), Value))));

   procedure Apply_Affix (Tot : in out Gear_Accumulator; E : SoA.Affixes.Affix_Effect) is
   begin
      Tot.Stat_Mods (E.Stat_Idx) := Tot.Stat_Mods (E.Stat_Idx) + I32 (E.Stat_Delta);
      Tot.Dmg_Min (4) := Tot.Dmg_Min (4) + I32 (E.Dmg_Elem_Cold);
      Tot.Dmg_Max (4) := Tot.Dmg_Max (4) + I32 (E.Dmg_Elem_Cold);
      Tot.Dmg_Min (3) := Tot.Dmg_Min (3) + I32 (E.Dmg_Elem_Heat);
      Tot.Dmg_Max (3) := Tot.Dmg_Max (3) + I32 (E.Dmg_Elem_Heat);
      if E.All_Res_Pct /= 0 then
         for R in Res_Index loop
            Tot.Res_Pct (R) := Tot.Res_Pct (R) + I32 (E.All_Res_Pct);
         end loop;
      end if;
      Tot.Life_Leech_Pct := Tot.Life_Leech_Pct + I32 (E.Life_Leech_Pct);
      Tot.Mana_Leech_Pct := Tot.Mana_Leech_Pct + I32 (E.Mana_Leech_Pct);
      Tot.Crushing_Blow_Pct := Tot.Crushing_Blow_Pct + I32 (E.Crushing_Blow_Pct);
      Tot.Spell_Ranks := Tot.Spell_Ranks + I32 (E.Spell_Ranks);
      Tot.CTC_Frost_Pct := Tot.CTC_Frost_Pct + I32 (E.CTC_Frost_Pct);
      Tot.CTC_Flame_Pct := Tot.CTC_Flame_Pct + I32 (E.CTC_Flame_Pct);
   end Apply_Affix;

   procedure Accumulate_Item
     (Tot : in out Gear_Accumulator; Out_Tot : in out Gear_Totals;
      Rec : Item_Record; It : Item_Instance; Slot : Equip_Slot)
   is
      Eth_Scale : constant I32 := (if Is_Ethereal (It) then 135 else 100);
      Oath : SoA.Affixes.Oathword_Def;
   begin
      for D in Dmg_Index loop
         Tot.Dmg_Min (D) := Tot.Dmg_Min (D) +
           (I32 (Rec.Dmg_Min (Integer (D))) * Eth_Scale) / 100;
         Tot.Dmg_Max (D) := Tot.Dmg_Max (D) +
           (I32 (Rec.Dmg_Max (Integer (D))) * Eth_Scale) / 100;
      end loop;
      for R in Res_Index loop
         Tot.Res_Inv (R) := Tot.Res_Inv (R) +
           (I32 (Rec.Res_Inv (Integer (R))) * Eth_Scale) / 100;
         Tot.Res_Pct (R) := Tot.Res_Pct (R) + I32 (Rec.Res_Pct (Integer (R)));
      end loop;
      for S in Stat_Index loop
         Tot.Stat_Mods (S) := Tot.Stat_Mods (S) + I32 (Rec.Stat_Mods (Integer (S)));
      end loop;

      if It.Affix_Prefix > 0 then
         Apply_Affix (Tot, SoA.Affixes.Get_Prefix (It.Affix_Prefix));
      end if;
      if It.Affix_Suffix > 0 then
         Apply_Affix (Tot, SoA.Affixes.Get_Suffix (It.Affix_Suffix));
      end if;
      if It.Affix_Extra1 > 0 then
         Apply_Affix (Tot, SoA.Affixes.Get_Prefix (It.Affix_Extra1));
      end if;
      if It.Affix_Extra2 > 0 then
         Apply_Affix (Tot, SoA.Affixes.Get_Suffix (It.Affix_Extra2));
      end if;

      for K in 0 .. Integer (Get_Socket_Count (It)) - 1 loop
         if It.Sockets (K) > 0 then
            Apply_Affix
              (Tot,
               SoA.Affixes.Get_Socket_Bonus (It.Sockets (K), Slot = Slot_Weapon));
         end if;
      end loop;

      if Get_Rarity (It) = Rarity_Oathword
        and then Get_Oathword_Id (It) > 0
        and then SoA.Affixes.Match_Oathword
          (It.Sockets (0), It.Sockets (1), It.Sockets (2), It.Sockets (3),
           Get_Socket_Count (It),
           (if Slot = Slot_Weapon then 1
            elsif Slot = Slot_Shield then 4
            elsif Slot in Slot_Chest1 .. Slot_Chest3 then 2
            else 0)) = Get_Oathword_Id (It)
      then
         Oath := SoA.Affixes.Get_Oathword (Get_Oathword_Id (It));
         Tot.Stat_Mods (7) := Tot.Stat_Mods (7) + I32 (Oath.Attack_Rec_Delta);
         Tot.Stat_Mods (8) := Tot.Stat_Mods (8) + I32 (Oath.Hit_Rec_Delta);
         Tot.Stat_Mods (12) := Tot.Stat_Mods (12) + I32 (Oath.Recharge_Delta);
         Tot.Stat_Mods (5) := Tot.Stat_Mods (5) + I32 (Oath.Stealth_Delta);
         Tot.Stat_Mods (6) := Tot.Stat_Mods (6) - I32 (Oath.Min_Level_Restr);
         Tot.Crushing_Blow_Pct := Tot.Crushing_Blow_Pct + I32 (Oath.Crushing_Blow_Pct);
         Tot.Life_Leech_Pct := Tot.Life_Leech_Pct + I32 (Oath.Life_Leech_Pct);
         Tot.Mana_Leech_Pct := Tot.Mana_Leech_Pct + I32 (Oath.Mana_Leech_Pct);
         Tot.Spell_Ranks := Tot.Spell_Ranks + I32 (Oath.Spell_Ranks);
         Tot.CTC_Frost_Pct := Tot.CTC_Frost_Pct + I32 (Oath.CTC_Frost_Pct);
         if Oath.Grants_Shadow then
            Out_Tot.Grants_Shadow := True;
         end if;
         if Oath.Grants_Flame_Thorns then
            Out_Tot.Grants_Flame_Thorns := True;
         end if;
         for R in Res_Index loop
            Tot.Res_Pct (R) := Tot.Res_Pct (R) + I32 (Oath.All_Res_Pct);
         end loop;
      end if;
   end Accumulate_Item;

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
      Tot        : Gear_Accumulator;
      Rarity     : Rarity_Kind;
      Max_Rarity : Rarity_Kind := Rarity_Normal;
      Any_Eth    : Boolean := False;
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

                     Accumulate_Item (Tot, Out_Tot, Rec, It, Slot);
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
               Tot.Stat_Mods (CDef.Stat_Idx) :=
                 Tot.Stat_Mods (CDef.Stat_Idx) + I32 (CDef.Stat_Delta);
               Tot.Stat_Mods (4) := Tot.Stat_Mods (4) + I32 (CDef.Combat_Mastery);
               if CDef.All_Res_Pct /= 0 then
                  for R in Res_Index loop
                     Tot.Res_Pct (R) := Tot.Res_Pct (R) + I32 (CDef.All_Res_Pct);
                  end loop;
               end if;
            end if;
         end if;
      end loop;

      for S in Stat_Index loop
         Out_Tot.Stat_Mods (S) := Clamp_I16 (Tot.Stat_Mods (S));
      end loop;
      for D in Dmg_Index loop
         Out_Tot.Dmg_Min (D) := Clamp_I16 (Tot.Dmg_Min (D));
         Out_Tot.Dmg_Max (D) := Clamp_I16 (Tot.Dmg_Max (D));
      end loop;
      for R in Res_Index loop
         Out_Tot.Res_Inv (R) := Clamp_I16 (Tot.Res_Inv (R));
         Out_Tot.Res_Pct (R) := Clamp_I16 (Tot.Res_Pct (R));
      end loop;
      Out_Tot.Life_Leech_Pct := Clamp_I16 (Tot.Life_Leech_Pct);
      Out_Tot.Mana_Leech_Pct := Clamp_I16 (Tot.Mana_Leech_Pct);
      Out_Tot.Crushing_Blow_Pct := Clamp_I16 (Tot.Crushing_Blow_Pct);
      Out_Tot.Spell_Ranks := Clamp_I16 (Tot.Spell_Ranks);
      Out_Tot.CTC_Frost_Pct := U8 (I32'Min (100, Tot.CTC_Frost_Pct));
      Out_Tot.CTC_Flame_Pct := U8 (I32'Min (100, Tot.CTC_Flame_Pct));

      Out_Tot.Visual_Tint_Rgb565 := SoA.Affixes.Rarity_Tint_Rgb565
        (Max_Rarity,
         Out_Tot.CTC_Frost_Pct > 0,
         Out_Tot.CTC_Flame_Pct > 0 or else Out_Tot.Grants_Flame_Thorns,
         Any_Eth);
   end Compute_Gear_Totals;

   procedure Compute_Single_Item_Stats
     (Pak_Base : System.Address; Pak_Size : U64; Header : Pak_Header;
      It : Item_Instance; Has_Slot : Boolean; Known_Slot : Equip_Slot;
      Out_Dmg_Min, Out_Dmg_Max : out Dmg_Array;
      Out_Def, Out_Res_Pct : out Res_Array;
      Out_Stat_Idx : out U8; Out_Stat_Delta, Out_Mastery : out I16;
      Ok : out Boolean)
   is
      Rec : Item_Record;
      Tot : Gear_Accumulator;
      Flags : Gear_Totals := (others => <>);
      Slot : Equip_Slot;
   begin
      Out_Dmg_Min := (others => 0);
      Out_Dmg_Max := (others => 0);
      Out_Def := (others => 0);
      Out_Res_Pct := (others => 0);
      Out_Stat_Idx := 0; Out_Stat_Delta := 0; Out_Mastery := 0; Ok := False;
      if Is_Charm (It) then
         if It.Affix_Prefix > SoA.Affixes.Max_Charms then return; end if;
         declare
            CDef : constant SoA.Affixes.Charm_Def := SoA.Affixes.Get_Charm (U8 (It.Affix_Prefix));
         begin
            if CDef.Charm_Id = 0 then return; end if;
            Out_Stat_Idx := U8 (CDef.Stat_Idx);
            Out_Stat_Delta := CDef.Stat_Delta; Out_Mastery := CDef.Combat_Mastery;
            for R in Res_Index loop Out_Res_Pct (R) := CDef.All_Res_Pct; end loop;
            Ok := True; return;
         end;
      end if;
      Read_Item_Record (Pak_Base, Pak_Size, Header, U32 (It.Base_Id), Rec, Ok);
      if not Ok then return; end if;
      if Has_Slot then
         Slot := Known_Slot;
      else
         case Rec.Item_Type is
            when 1 | 4 => Slot := Slot_Weapon;
            when 6 => Slot := Slot_Shield;
            when 2 => Slot := Slot_Chest1;
            when others => Slot := Slot_Misc1;
         end case;
         for Candidate in Equip_Slot loop
            if (Rec.Slots_Mask and Shift_Left (U32'(1), Natural (Candidate))) /= 0 then
               Slot := Candidate;
               exit;
            end if;
         end loop;
      end if;
      Accumulate_Item (Tot, Flags, Rec, It, Slot);
      for D in Dmg_Index loop
         Out_Dmg_Min (D) := Clamp_I16 (Tot.Dmg_Min (D));
         Out_Dmg_Max (D) := Clamp_I16 (Tot.Dmg_Max (D));
      end loop;
      for R in Res_Index loop
         Out_Def (R) := Clamp_I16 (Tot.Res_Inv (R));
         Out_Res_Pct (R) := Clamp_I16 (Tot.Res_Pct (R));
      end loop;
   end Compute_Single_Item_Stats;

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

   procedure Reset_Shared_Vault is
      Base : constant System.Address := Get_Vault_Addr;
   begin
      if Base /= System.Null_Address then
         declare
            Vault : Vault_Pool_Block with Address => Base, Import => True;
         begin
            Vault.Used_Flags := (others => 0);
         end;
      end if;
   end Reset_Shared_Vault;

   procedure Init_Shared_Vault is
      Base : constant System.Address := Get_Vault_Addr;
   begin
      if Base /= System.Null_Address then
         declare
            Vault : Vault_Pool_Block with Address => Base, Import => True;
         begin
            for I in Vault.Used_Flags'Range loop
               if Vault.Used_Flags (I) not in 0 | 1 then
                  Vault.Used_Flags (I) := 0;
               end if;
            end loop;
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
         if Vault.Used_Flags (Integer (Slot)) = 0 then
            Vault.Items (Integer (Slot)) := Item;
            Vault.Used_Flags (Integer (Slot)) := 1;
            Ok := True;
         end if;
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

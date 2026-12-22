with System;
with SoA.Types; use SoA.Types;
with SoA.ABI;   use SoA.ABI;

package SoA.Items is
   pragma Preelaborate;

   Max_Level_Items   : constant := 2_048; -- 40 KB in Level_Arena
   Max_Vault_Items   : constant := 1_000; -- 20 KB in Static_Arena
   Backpack_W        : constant := 12;
   Backpack_H        : constant := 14;
   Max_Backpack_Items: constant := 120;
   Reliquary_W       : constant := 6;
   Reliquary_H       : constant := 4;
   Max_Reliquary     : constant := 24;

   --  Rarity_Flags bit allocation:
   --  bits 0..2: Rarity_Kind (0..6)
   --  bit 3:     Identified (8)
   --  bit 4:     Ethereal / Battle-Worn +35% unrepairable (16)
   --  bit 5:     Is_Charm (32)
   --  bits 6..8: Socket_Count (0..4) * 64
   --  bits 9..12: Oathword_Id (0..15) * 512
   --  bits 13..15: Reserved / Set_Id
   Flag_Identified : constant U16 := 8;
   Flag_Ethereal   : constant U16 := 16;
   Flag_Is_Charm   : constant U16 := 32;

   type Socket_Ids_4 is array (0 .. 3) of U8
     with Pack, Size => 32;

   type Item_Instance is record
      Base_Id      : U16 := 0;
      Affix_Prefix : U16 := 0;
      Affix_Suffix : U16 := 0;
      Affix_Extra1 : U16 := 0;
      Affix_Extra2 : U16 := 0;
      Roll_Seed    : U16 := 0;
      Sockets      : Socket_Ids_4 := (others => 0);
      Durability   : U16 := 100;
      Rarity_Flags : U16 := 0;
   end record
     with Convention => C, Size => 160;
   pragma Compile_Time_Error
     (Item_Instance'Size /= 160, "Item_Instance must be exact 20 bytes");

   function Valid_Item_Instance (It : Item_Instance) return Boolean;
   function Valid_Item_With_Pak
     (Pak_Base : System.Address; Pak_Size : U64; Header : Pak_Header;
      Has_Pak : Boolean; It : Item_Instance) return Boolean;

   type Backpack_Grid is array (0 .. Backpack_W - 1, 0 .. Backpack_H - 1) of U16;
   type Backpack_Items_Arr is array (0 .. Max_Backpack_Items - 1) of Item_Instance;
   type Reliquary_Grid is array (0 .. Reliquary_W - 1, 0 .. Reliquary_H - 1) of U8;
   type Reliquary_Items_Arr is array (0 .. Max_Reliquary - 1) of Item_Instance;
   type Equip_Items_Arr is array (Equip_Slot) of Item_Instance;
   type Equip_Present_Arr is array (Equip_Slot) of Boolean;
   type Backpack_Used_Arr is array (0 .. Max_Backpack_Items - 1) of Boolean;
   type Bp_Coord_Arr is array (0 .. Max_Backpack_Items - 1) of U8;
   type Reliquary_Used_Arr is array (0 .. Max_Reliquary - 1) of Boolean;
   type Runes_Count_Arr is array (1 .. 24) of U16;

   type Hero_Gear_State is record
      Equip              : Equip_Items_Arr;
      Equip_Present      : Equip_Present_Arr := (others => False);
      Alt_Weapon         : Item_Instance;
      Alt_Weapon_Present : Boolean := False;
      Alt_Shield         : Item_Instance;
      Alt_Shield_Present : Boolean := False;
      Using_Alt_Set      : Boolean := False;
      Backpack           : Backpack_Items_Arr;
      Backpack_Used      : Backpack_Used_Arr := (others => False);
      Bp_Grid            : Backpack_Grid := (others => (others => Invalid_Idx_U16));
      Bp_X               : Bp_Coord_Arr := (others => 0);
      Bp_Y               : Bp_Coord_Arr := (others => 0);
      Reliquary          : Reliquary_Items_Arr;
      Reliquary_Used     : Reliquary_Used_Arr := (others => False);
      Rel_Grid           : Reliquary_Grid := (others => (others => 255));
      Runes_Count        : Runes_Count_Arr := (others => 0);
      Monster_Trophies   : U16 := 0;
      Crowns             : U32 := 0;
   end record;

   type Gear_Totals is record
      Stat_Mods          : Stat_Mod_Array := (others => 0);
      Dmg_Min            : Dmg_Array := (others => 0);
      Dmg_Max            : Dmg_Array := (others => 0);
      Res_Inv            : Res_Array := (others => 0);
      Res_Pct            : Res_Array := (others => 0);
      Life_Leech_Pct     : I16 := 0;
      Mana_Leech_Pct     : I16 := 0;
      Crushing_Blow_Pct  : I16 := 0;
      Spell_Ranks        : I16 := 0;
      CTC_Frost_Pct      : U8  := 0;
      CTC_Flame_Pct      : U8  := 0;
      Grants_Shadow      : Boolean := False;
      Grants_Flame_Thorns: Boolean := False;
      Visual_Tint_Rgb565 : U16 := 16#FFFF#;
      Weapon_Range_Px    : I32 := 24;
      Has_Weapon         : Boolean := False;
      Has_Bow            : Boolean := False;
      Has_Quiver         : Boolean := False;
   end record;

   type Crucible_Recipe is
     (Recipe_Upgrade_3_Runes,
      Recipe_Punch_Socket_Rare,
      Recipe_Reroll_Magic,
      Recipe_Blood_Craft,
      Recipe_Mystic_Craft);

   function Get_Rarity (Item : Item_Instance) return Rarity_Kind;
   function Is_Ethereal (Item : Item_Instance) return Boolean;
   function Is_Identified (Item : Item_Instance) return Boolean;
   function Is_Charm (Item : Item_Instance) return Boolean;
   function Get_Socket_Count (Item : Item_Instance) return U8;
   function Get_Oathword_Id (Item : Item_Instance) return U8;
   function Pack_Rarity_Flags
     (Rarity     : Rarity_Kind;
      Identified : Boolean;
      Ethereal   : Boolean;
      Charm      : Boolean;
      Sockets    : U8;
      Oathword   : U8) return U16;

   function Roll_Item
     (Base_Id        : U16;
      Seed           : U16;
      Ruleset        : Ruleset_Mode;
      Min_Rarity     : Rarity_Kind := Rarity_Normal;
      Force_Ethereal : Boolean := False;
      Force_Sockets  : U8 := 0;
      Is_Charm_Item  : Boolean := False) return Item_Instance;

   procedure Repair_Item (Item : in out Item_Instance; Ok : out Boolean);
   -- Fails (Ok := False) if Is_Ethereal (Item)!

   procedure Insert_Socket
     (Item        : in out Item_Instance;
      Socket_Id   : U8;
      Target_Mask : U8;
      Ok          : out Boolean);

   procedure Init_Hero_Gear (Gear : out Hero_Gear_State);
   procedure Toggle_Weapon_Swap (Gear : in out Hero_Gear_State);

   procedure Add_To_Backpack
     (Gear    : in out Hero_Gear_State;
      Item    : Item_Instance;
      W, H    : U16;
      Ok      : out Boolean);

   procedure Remove_From_Backpack
     (Gear    : in out Hero_Gear_State;
      Slot    : Natural);

   procedure Place_In_Backpack_At
     (Gear       : in out Hero_Gear_State;
      Item       : Item_Instance;
      GX, GY, W, H : U16;
      Ok         : out Boolean);

   procedure Move_Backpack_Item
     (Gear          : in out Hero_Gear_State;
      Active_Idx    : U8;
      New_X, New_Y, W, H : U16;
      Ok            : out Boolean);

   procedure Place_In_Reliquary
     (Gear     : in out Hero_Gear_State;
      Item     : Item_Instance;
      W, H     : U16;
      Ok       : out Boolean);

   procedure Crucible_Transmute
     (Gear      : in out Hero_Gear_State;
      Recipe    : Crucible_Recipe;
      Target    : in out Item_Instance;
      Rune_Or_Gem_Id : U8;
      Target_Mask    : U8;
      Ok        : out Boolean);

   procedure Compute_Single_Item_Stats
     (Pak_Base : System.Address; Pak_Size : U64; Header : Pak_Header;
      It : Item_Instance; Has_Slot : Boolean; Known_Slot : Equip_Slot;
      Out_Dmg_Min, Out_Dmg_Max : out Dmg_Array;
      Out_Def, Out_Res_Pct : out Res_Array;
      Out_Stat_Idx : out U8; Out_Stat_Delta, Out_Mastery : out I16;
      Ok : out Boolean);

   procedure Compute_Gear_Totals
     (Pak_Base  : System.Address;
      Pak_Size  : U64;
      Header    : Pak_Header;
      Gear      : Hero_Gear_State;
      Combat_On : Boolean;
      Out_Tot   : out Gear_Totals);

   --  2,048-slot Level Arena Item Pool (40 KB)
   procedure Reset_Level_Items;
   procedure Spawn_Level_Item (Item : Item_Instance; Out_Idx : out U16; Ok : out Boolean);
   procedure Get_Level_Item (Idx : U16; Out_Item : out Item_Instance; Ok : out Boolean);
   function Level_Item_Count return U16;

   --  1,000-slot Shared Citadel Vault (20 KB in Static Arena, persists across characters)
   function Vault_Byte_Size return U32;
   function Validate_Vault_Buffer
     (Buf : System.Address; Byte_Len : U32; Pak_Base : System.Address;
      Pak_Size : U64; Header : Pak_Header; Has_Pak : Boolean) return Boolean;
   procedure Reset_Shared_Vault;
   procedure Init_Shared_Vault;
   procedure Vault_Deposit (Slot : U16; Item : Item_Instance; Ok : out Boolean);
   procedure Vault_Withdraw (Slot : U16; Out_Item : out Item_Instance; Ok : out Boolean);
   function Vault_Slot_Used (Slot : U16) return Boolean;

end SoA.Items;

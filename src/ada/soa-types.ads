with Interfaces; use Interfaces;

package SoA.Types is
   pragma Pure;

   type C_Bool is new Boolean;
   pragma Convention (C, C_Bool);

   subtype U8  is Unsigned_8;
   subtype U16 is Unsigned_16;
   subtype U32 is Unsigned_32;
   subtype U64 is Unsigned_64;
   subtype I8  is Integer_8;
   subtype I16 is Integer_16;
   subtype I32 is Integer_32;

   Invalid_Asset_Id : constant U32 := 16#FFFF_FFFF#;
   Invalid_Idx_U16  : constant U16 := 16#FFFF#;

   type Lang_Kind is (Lang_EN, Lang_DE) with Size => 8;
   for Lang_Kind use (Lang_EN => 0, Lang_DE => 1);

   type Ruleset_Mode is (Classic_Purist, ARPG_D2) with Size => 8;
   for Ruleset_Mode use (Classic_Purist => 0, ARPG_D2 => 1);

   type Difficulty_Tier is (Siege, Blood_Siege, Doom_Of_Avalon) with Size => 8;
   for Difficulty_Tier use (Siege => 0, Blood_Siege => 1, Doom_Of_Avalon => 2);

   type Companion_Doctrine is
     (Hold_And_Ambush, Kite_Max_Range, Peel_For_Player, Cast_Threshold)
     with Size => 8;

   type Rarity_Kind is
     (Rarity_Normal, Rarity_Magic, Rarity_Rare, Rarity_Set,
      Rarity_Unique, Rarity_Crafted, Rarity_Oathword)
     with Size => 8;

   --  Stat_Mods indices 0..16
   type Stat_Index is range 0 .. 16;
   type Stat_Mod_Array is array (Stat_Index) of I16;

   --  Damage/Resist channels
   type Dmg_Index is range 0 .. 10;
   type Dmg_Array is array (Dmg_Index) of I16;

   type Res_Index is range 0 .. 9;
   type Res_Array is array (Res_Index) of I16;

   --  Equipment slots 0..16
   type Equip_Slot is range 0 .. 16;
   Slot_Chest1   : constant Equip_Slot := 0;
   Slot_Chest2   : constant Equip_Slot := 1;
   Slot_Chest3   : constant Equip_Slot := 2;
   Slot_Misc1    : constant Equip_Slot := 3;
   Slot_Misc2    : constant Equip_Slot := 4;
   Slot_Misc3    : constant Equip_Slot := 5;
   Slot_Leg1     : constant Equip_Slot := 6;
   Slot_Leg2     : constant Equip_Slot := 7;
   Slot_Boot     : constant Equip_Slot := 8;
   Slot_Arm      : constant Equip_Slot := 9;
   Slot_Belt     : constant Equip_Slot := 10;
   Slot_Gauntlet : constant Equip_Slot := 11;
   Slot_Outer    : constant Equip_Slot := 12;
   Slot_Head     : constant Equip_Slot := 13;
   Slot_Helmet   : constant Equip_Slot := 14;
   Slot_Weapon   : constant Equip_Slot := 15;
   Slot_Shield   : constant Equip_Slot := 16;

   type Entity_Handle is record
      Idx : U16 := 0;
      Gen : U16 := 0;
   end record
     with Convention => C, Size => 32;

   type BStr is record
      Len  : U16 := 0;
      Data : String (1 .. 64) := (others => ' ');
   end record;

   function Make_BStr (S : String) return BStr;

   type Breakpoint_Summary is record
      Attack_Recovery_Ticks : I32 := 12;
      Hit_Recovery_Ticks    : I32 := 15;
      Cast_Recovery_Ticks   : I32 := 10;
      Restriction_Total     : I32 := 0;
      Attack_Speed_Next     : I32 := 0;
      Hit_Recovery_Next     : I32 := 0;
      Cast_Speed_Next       : I32 := 0;
      IAS_Tier              : U8  := 0;
      FHR_Tier              : U8  := 0;
      FCR_Tier              : U8  := 0;
      Pad                   : U8  := 0;
   end record
     with Convention => C;

end SoA.Types;

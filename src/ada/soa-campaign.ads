with SoA.Types;    use SoA.Types;
with SoA.Items;    use SoA.Items;


package SoA.Campaign is
   pragma Preelaborate;

   Max_Recovery_Items : constant := 64;
   Max_Chapters       : constant := 28;

   type Rig_Kind is (Rig_Human, Rig_Elf, Rig_ShaAhoul, Rig_Dwarf);

   type Parent_Hero_Snapshot is record
      Valid              : Boolean := False;
      Training_Pts       : U32 := 0;
      Base_Stats         : Stat_Mod_Array := [others => 0];
      Class_Id           : U8 := 0; -- 0=Fighter, 1=Scout, 2=Battlemage
      Saved_Rig_Override : Rig_Kind := Rig_Human;
   end record;

   type Uber_Kind is (Uber_None, Uber_Astral_Mithras, Uber_Thance_Lich_Council);

   type Recovery_Vault_Arr is array (0 .. Max_Recovery_Items - 1) of Item_Instance;
   type Active_Titles_Arr  is array (0 .. 127) of U16;

   type Campaign_State is record
      Chapter_Id          : U16 := 1;
      Ruleset             : Ruleset_Mode := Classic_Purist;
      Difficulty          : Difficulty_Tier := Siege;
      Language            : Lang_Kind := Lang_EN;
      Hero_Class          : U8 := 0; -- 0=Fighter, 1=Scout, 2=Battlemage
      Rig_Override        : Rig_Kind := Rig_Human;
      Training_Pts        : U32 := 25;
      Imprisonment_Trauma : Boolean := False;
      In_Chronicle        : Boolean := False;
      Recovery_Count      : U16 := 0;
      Recovery_Vault      : Recovery_Vault_Arr;
      Parent_Hero         : Parent_Hero_Snapshot;
      Overrun_Sector_Map  : U16 := 0;
      Overrun_Rotation    : U16 := 0;
      Ward_Sigils         : U8 := 0; -- 0..3 sigils for Uber Raid
      Active_Uber         : Uber_Kind := Uber_None;
      Active_Titles       : Active_Titles_Arr := [others => Invalid_Idx_U16];
      Title_Count         : U16 := 0;
   end record;

   procedure Init_Campaign
     (C          : out Campaign_State;
      Lang       : Lang_Kind;
      Chapter    : U16;
      Ruleset    : Ruleset_Mode;
      Difficulty : Difficulty_Tier);

   procedure Switch_Class
     (C         : in out Campaign_State;
      New_Class : U8);

   function Dynamic_TP_Scaling (C : Campaign_State; Base_Enemy_Hp : I32) return I32;

   --  Tier 2: Shattered Prison / Imprisonment of Avalon bridge
   procedure Bridge_Imprisonment_Transition
     (C    : in out Campaign_State;
      Gear : in out Hero_Gear_State);

   procedure Recover_From_Imprisonment_Vault
     (C    : in out Campaign_State;
      Gear : in out Hero_Gear_State);

   --  Tier 3: Tales of Avalon / Chronicle descendant inheritance
   procedure Enter_Library_Chronicle
     (C          : in out Campaign_State;
      Hero_Stats : Stat_Mod_Array;
      Child_Rig  : Rig_Kind);

   procedure Exit_Library_Chronicle
     (C          : in out Campaign_State;
      Hero_Stats : in out Stat_Mod_Array);

   --  v1.2 Endgame: Overrun Sectors (D2R Terror Zones) & 3-Sigil Uber Raids & Difficulty Tiers
   procedure Rotate_Overrun_Sector (C : in out Campaign_State; Seed : U16);
   function Is_Overrun_Map (C : Campaign_State; Map_Id : U16) return Boolean;
   procedure Collect_Ward_Sigil (C : in out Campaign_State);
   procedure Open_Uber_Raid (C : in out Campaign_State; Which : Uber_Kind; Ok : out Boolean);
   procedure Advance_Difficulty (C : in out Campaign_State; Ok : out Boolean);

   procedure Get_Difficulty_Name (D : Difficulty_Tier; Lang : Lang_Kind; Out_Name : out BStr);
   procedure Get_Overrun_Label (C : Campaign_State; Lang : Lang_Kind; Out_Name : out BStr);
   procedure Get_Uber_Name (U : Uber_Kind; Lang : Lang_Kind; Out_Name : out BStr);
   procedure Get_Rig_Name (R : Rig_Kind; Lang : Lang_Kind; Out_Name : out BStr);

end SoA.Campaign;

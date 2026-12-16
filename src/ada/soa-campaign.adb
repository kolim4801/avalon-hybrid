with Interfaces; use Interfaces;
package body SoA.Campaign is

   procedure Init_Campaign
     (C          : out Campaign_State;
      Lang       : Lang_Kind;
      Chapter    : U16;
      Ruleset    : Ruleset_Mode;
      Difficulty : Difficulty_Tier)
   is
   begin
      C.Chapter_Id          := U16'Max (1, U16'Min (Chapter, Max_Chapters));
      C.Ruleset             := Ruleset;
      C.Difficulty          := Difficulty;
      C.Language            := Lang;
      C.Hero_Class          := 0;
      C.Rig_Override        := Rig_Human;
      C.Training_Pts        := 25;
      C.Imprisonment_Trauma := False;
      C.In_Chronicle        := False;
      C.Recovery_Count      := 0;
      C.Parent_Hero         := (others => <>);
      C.Overrun_Sector_Map  := 3;
      C.Overrun_Rotation    := 0;
      C.Ward_Sigils         := 0;
      C.Active_Uber         := Uber_None;
      C.Active_Titles       := [others => Invalid_Idx_U16];
      C.Title_Count         := 0;
   end Init_Campaign;

   procedure Switch_Class
     (C         : in out Campaign_State;
      New_Class : U8)
   is
   begin
      if New_Class <= 2 then
         C.Hero_Class := New_Class;
      end if;
   end Switch_Class;

   function Dynamic_TP_Scaling (C : Campaign_State; Base_Enemy_Hp : I32) return I32 is
      Diff_Mul : constant Integer_64 := (case C.Difficulty is
                                          when Siege => 100,
                                          when Blood_Siege => 175,
                                          when Doom_Of_Avalon => 280);
      TP_Mul   : constant Integer_64 := 100 + Integer_64 (U32'Min (200, C.Training_Pts / 2));
      Scaled   : constant Integer_64 := (Integer_64 (Base_Enemy_Hp) * Diff_Mul / 100) * TP_Mul / 100;
   begin
      return I32 (Integer_64'Max (1, Integer_64'Min (Scaled, Integer_64 (I32'Last))));
   end Dynamic_TP_Scaling;

   procedure Bridge_Imprisonment_Transition
     (C    : in out Campaign_State;
      Gear : in out Hero_Gear_State)
   is
      Needed : Natural := 0;
   begin
      for Slot in Equip_Slot loop
         if Gear.Equip_Present (Slot) then
            Needed := Needed + 1;
         end if;
      end loop;
      if Natural (C.Recovery_Count) + Needed > Max_Recovery_Items then
         return;
      end if;
      for Slot in Equip_Slot loop
         if Gear.Equip_Present (Slot) then
            C.Recovery_Vault (Natural (C.Recovery_Count)) := Gear.Equip (Slot);
            C.Recovery_Count := C.Recovery_Count + 1;
            Gear.Equip_Present (Slot) := False;
         end if;
      end loop;
      C.Imprisonment_Trauma := True;
      if C.Chapter_Id < 7 then
         C.Chapter_Id := 7;
      end if;
   end Bridge_Imprisonment_Transition;

   procedure Recover_From_Imprisonment_Vault
     (C    : in out Campaign_State;
      Gear : in out Hero_Gear_State)
   is
      Ok          : Boolean;
      Total       : constant Natural := Natural'Min (Max_Recovery_Items, Natural (C.Recovery_Count));
      Transferred : Natural := 0;
      Remaining   : Natural;
   begin
      if Total > 0 then
         for I in 0 .. Total - 1 loop
            Add_To_Backpack (Gear, C.Recovery_Vault (I), 1, 1, Ok);
            exit when not Ok;
            Transferred := Transferred + 1;
         end loop;
         Remaining := Total - Transferred;
         if Remaining > 0 and then Transferred > 0 then
            for I in 0 .. Remaining - 1 loop
               C.Recovery_Vault (I) := C.Recovery_Vault (Transferred + I);
            end loop;
         end if;
         C.Recovery_Count := U16 (Remaining);
      end if;
      C.Imprisonment_Trauma := (C.Recovery_Count > 0);
   end Recover_From_Imprisonment_Vault;

   procedure Enter_Library_Chronicle
     (C          : in out Campaign_State;
      Hero_Stats : Stat_Mod_Array;
      Child_Rig  : Rig_Kind)
   is
   begin
      if C.In_Chronicle then
         return;
      end if;
      C.Parent_Hero.Valid := True;
      C.Parent_Hero.Training_Pts := C.Training_Pts;
      C.Parent_Hero.Base_Stats := Hero_Stats;
      C.Parent_Hero.Class_Id := C.Hero_Class;
      C.Parent_Hero.Saved_Rig_Override := C.Rig_Override;
      C.Rig_Override := Child_Rig;
      C.In_Chronicle := True;
   end Enter_Library_Chronicle;

   procedure Exit_Library_Chronicle
     (C          : in out Campaign_State;
      Hero_Stats : in out Stat_Mod_Array)
   is
   begin
      if C.In_Chronicle and then C.Parent_Hero.Valid then
         Hero_Stats := C.Parent_Hero.Base_Stats;
         C.Training_Pts := C.Parent_Hero.Training_Pts;
         C.Hero_Class := C.Parent_Hero.Class_Id;
         C.Rig_Override := C.Parent_Hero.Saved_Rig_Override;
         C.Parent_Hero.Valid := False;
         C.In_Chronicle := False;
      end if;
   end Exit_Library_Chronicle;

   procedure Rotate_Overrun_Sector (C : in out Campaign_State; Seed : U16) is
      Outer_Maps : constant array (0 .. 5) of U16 := [3, 7, 11, 15, 19, 23];
      Rotation   : constant U32 := U32 (C.Overrun_Rotation);
      Idx        : constant Natural := Natural ((U32 (Seed) + Rotation) mod Outer_Maps'Length);
   begin
      C.Overrun_Sector_Map := Outer_Maps (Idx);
      C.Overrun_Rotation   := U16 ((Rotation + 1) mod Outer_Maps'Length);
   end Rotate_Overrun_Sector;

   function Is_Overrun_Map (C : Campaign_State; Map_Id : U16) return Boolean is
   begin
      return C.Ruleset = ARPG_D2 and then Map_Id = C.Overrun_Sector_Map;
   end Is_Overrun_Map;

   procedure Collect_Ward_Sigil (C : in out Campaign_State) is
   begin
      if C.Ward_Sigils < 3 then
         C.Ward_Sigils := C.Ward_Sigils + 1;
      end if;
   end Collect_Ward_Sigil;

   procedure Open_Uber_Raid (C : in out Campaign_State; Which : Uber_Kind; Ok : out Boolean) is
   begin
      Ok := False;
      if Which /= Uber_None and then C.Ward_Sigils >= 3 then
         C.Ward_Sigils := C.Ward_Sigils - 3;
         C.Active_Uber := Which;
         Ok := True;
      end if;
   end Open_Uber_Raid;

   procedure Advance_Difficulty (C : in out Campaign_State; Ok : out Boolean) is
   begin
      case C.Difficulty is
         when Siege =>
            C.Difficulty := Blood_Siege;
            Ok := True;
         when Blood_Siege =>
            C.Difficulty := Doom_Of_Avalon;
            Ok := True;
         when Doom_Of_Avalon =>
            Ok := False;
      end case;
   end Advance_Difficulty;

   procedure Get_Difficulty_Name (D : Difficulty_Tier; Lang : Lang_Kind; Out_Name : out BStr) is
   begin
      case Lang is
         when Lang_EN =>
            case D is
               when Siege          => Out_Name := Make_BStr ("Siege (Normal)");
               when Blood_Siege    => Out_Name := Make_BStr ("Blood Siege");
               when Doom_Of_Avalon => Out_Name := Make_BStr ("Doom of Avalon");
            end case;
         when Lang_DE =>
            case D is
               when Siege          => Out_Name := Make_BStr ("Belagerung (Normal)");
               when Blood_Siege    => Out_Name := Make_BStr ("Blutbelagerung");
               when Doom_Of_Avalon => Out_Name := Make_BStr ("Untergang Avalons");
            end case;
      end case;
   end Get_Difficulty_Name;

   procedure Get_Overrun_Label (C : Campaign_State; Lang : Lang_Kind; Out_Name : out BStr) is
      pragma Unreferenced (C);
   begin
      if Lang = Lang_DE then
         Out_Name := Make_BStr ("Überranntes Gebiet (Terror-Zone)");
      else
         Out_Name := Make_BStr ("Sha'ahoul Overrun Sector");
      end if;
   end Get_Overrun_Label;

   procedure Get_Uber_Name (U : Uber_Kind; Lang : Lang_Kind; Out_Name : out BStr) is
   begin
      case Lang is
         when Lang_EN =>
            case U is
               when Uber_None                => Out_Name := Make_BStr ("None");
               when Uber_Astral_Mithras      => Out_Name := Make_BStr ("Astral Mithras");
               when Uber_Thance_Lich_Council => Out_Name := Make_BStr ("Thance Lich Council");
            end case;
         when Lang_DE =>
            case U is
               when Uber_None                => Out_Name := Make_BStr ("Keiner");
               when Uber_Astral_Mithras      => Out_Name := Make_BStr ("Astraler Mithras");
               when Uber_Thance_Lich_Council => Out_Name := Make_BStr ("Rat der Thance-Lichs");
            end case;
      end case;
   end Get_Uber_Name;

   procedure Get_Rig_Name (R : Rig_Kind; Lang : Lang_Kind; Out_Name : out BStr) is
   begin
      case Lang is
         when Lang_EN =>
            case R is
               when Rig_Human    => Out_Name := Make_BStr ("Human");
               when Rig_Elf      => Out_Name := Make_BStr ("Elf");
               when Rig_ShaAhoul => Out_Name := Make_BStr ("Sha'ahoul");
               when Rig_Dwarf    => Out_Name := Make_BStr ("Dwarf");
            end case;
         when Lang_DE =>
            case R is
               when Rig_Human    => Out_Name := Make_BStr ("Mensch");
               when Rig_Elf      => Out_Name := Make_BStr ("Elf");
               when Rig_ShaAhoul => Out_Name := Make_BStr ("Sha'ahoul");
               when Rig_Dwarf    => Out_Name := Make_BStr ("Zwerg");
            end case;
      end case;
   end Get_Rig_Name;

end SoA.Campaign;

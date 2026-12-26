with System;
with SoA.Types;    use SoA.Types;
with SoA.ABI;      use SoA.ABI;
with SoA.Items;    use SoA.Items;
with SoA.Entities; use SoA.Entities;

package SoA.Combat is
   pragma Preelaborate;

   type Combat_State is record
      Strength          : I32 := 7;
      Coordination      : I32 := 7;
      Constitution      : I32 := 7;
      Mysticism         : I32 := 5;
      Combat            : I32 := 5;
      Stealth           : I32 := 5;
      Perception        : I32 := 10;
      Charm             : I32 := 10;
      Healing_Rate      : I32 := 10;
      Recharge_Rate     : I32 := 10;
      Restriction       : I32 := 0;
      Attack_Recovery   : I32 := 12;
      Hit_Recovery      : I32 := 15;
      Cast_Recovery     : I32 := 10;
      Attack_Bonus      : I32 := 0;
      Bow_Bonus         : I32 := 0;
      Defense           : I32 := 10;
      Max_Hp            : I32 := 20;
      Max_Mana          : I32 := 10;
      Threshold_Of_Pain : I32 := 4;
      Life_Leech_Pct    : I32 := 0;
      Mana_Leech_Pct    : I32 := 0;
      Crushing_Blow_Pct : I32 := 0;
      Spell_Ranks       : I32 := 0;
      CTC_Frost_Pct     : U8  := 0;
      CTC_Flame_Pct     : U8  := 0;
      Grants_Shadow     : Boolean := False;
      Grants_Flame_Thorns : Boolean := False;
      Shadow_Active     : Boolean := False;
      Breakpoints       : Breakpoint_Summary;
   end record;

   type I32_Array_8 is array (0 .. 7) of I32 with Convention => C;
   type Dmg_I32_Array_11 is array (0 .. 10) of I32 with Convention => C;
   type Res_I32_Array_10 is array (0 .. 9) of I32 with Convention => C;

   --  Fire, Cold, Lightning, Poison, Magic, All, Iron, Steel, Deflect, Reserved.
   type Buff_Ticks_Array_10 is array (0 .. 9) of U16;

   type Combat_Details_Record is record
      Base_Primary  : I32_Array_8 := (others => 0);
      Healing_Rate  : I32 := 10;
      Recharge_Rate : I32 := 10;
      Movement_Rate : I32 := 5;
      Dmg_Min       : Dmg_I32_Array_11 := (others => 0);
      Dmg_Max       : Dmg_I32_Array_11 := (others => 0);
      Res_Inv       : Res_I32_Array_10 := (others => 0);
      Res_Pct       : Res_I32_Array_10 := (others => 0);
   end record with Convention => C, Size => 1696, Object_Size => 1696;
   pragma Compile_Time_Error
     (Combat_Details_Record'Size /= 1696 or else
      Combat_Details_Record'Object_Size /= 1696,
      "Combat_Details_Record must be 212 bytes");

   procedure Recalculate_Stats
     (Pak_Base  : System.Address;
      Pak_Size  : U64;
      Header    : Pak_Header;
      Base      : Entity_Record;
      Gear      : Hero_Gear_State;
      Combat_On : Boolean;
      Out_Stat  : out Combat_State;
      Timed_Shadow : Boolean := False);

   procedure Recalculate_Combat_Details
     (Pak_Base   : System.Address;
      Pak_Size   : U64;
      Header     : Pak_Header;
      Base       : Entity_Record;
      Gear       : Hero_Gear_State;
      Combat_On  : Boolean;
      Buff_Ticks : Buff_Ticks_Array_10;
      Stat       : Combat_State;
      Out_Det    : out Combat_Details_Record);

   function Compute_Breakpoints (C : Combat_State) return Breakpoint_Summary;

   procedure Apply_Hit
     (Ruleset       : Ruleset_Mode;
      Attacker_Stat : Combat_State;
      Attacker_Seed : U16;
      Attacker      : in out Entity_Record;
      Defender      : in out Entity_Record;
      Base_Dmg      : I32;
      Stun_Ticks    : I32;
      Is_Melee      : Boolean;
      Final_Dmg     : out I32;
      Triggered_CC  : out I32);

   procedure Apply_Typed_Hit
     (Ruleset       : Ruleset_Mode;
      Attacker_Stat : Combat_State;
      Attacker_Seed : U16;
      Attacker      : in out Entity_Record;
      Defender      : in out Entity_Record;
      Dmg_Min_Arr   : Dmg_I32_Array_11;
      Dmg_Max_Arr   : Dmg_I32_Array_11;
      Def_Res_Inv   : Res_I32_Array_10;
      Def_Res_Pct   : Res_I32_Array_10;
      Def_Pain_Thr  : I32;
      Stun_Ticks    : I32;
      Is_Melee      : Boolean;
      Final_Dmg     : out I32;
      Triggered_CC  : out I32);

   procedure Buffer_Action_During_Stun
     (E         : in out Entity_Record;
      Input_Bit : U32);

   function Consume_Buffered_Action (E : in out Entity_Record) return U32;

end SoA.Combat;

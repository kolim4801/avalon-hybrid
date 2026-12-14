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

   procedure Recalculate_Stats
     (Pak_Base  : System.Address;
      Pak_Size  : U64;
      Header    : Pak_Header;
      Base      : Entity_Record;
      Gear      : Hero_Gear_State;
      Combat_On : Boolean;
      Out_Stat  : out Combat_State);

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

   procedure Buffer_Action_During_Stun
     (E         : in out Entity_Record;
      Input_Bit : U32);

   function Consume_Buffered_Action (E : in out Entity_Record) return U32;

end SoA.Combat;

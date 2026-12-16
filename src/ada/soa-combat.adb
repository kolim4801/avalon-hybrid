with Interfaces; use Interfaces;
package body SoA.Combat is
   subtype I64 is Integer_64;

   Min_Attack_Recovery : constant := 4;
   Max_Attack_Recovery : constant := 63;
   Min_Cast_Recovery   : constant := 4;
   Attack_Step        : constant := 10;
   Hit_Step           : constant := 4;
   Cast_Step          : constant := 5;

   function Floor_Div (Value, Step : I64) return I64 is
     ((Value - Value mod Step) / Step);

   function Compute_Breakpoints (C : Combat_State) return Breakpoint_Summary is
      B : Breakpoint_Summary;
      Sum_CS : constant I64 := I64 (C.Coordination) + I64 (C.Strength);
      Recharge : constant I64 := I64 (C.Recharge_Rate) - 10;
      function Tier (Base, Recovery : I32) return U8 is
        (U8 (I64'Min (I64 (U8'Last), I64'Max (0, I64 (Base) - I64 (Recovery)))));
   begin
      B.Attack_Recovery_Ticks := C.Attack_Recovery;
      B.Hit_Recovery_Ticks    := C.Hit_Recovery;
      B.Cast_Recovery_Ticks   := C.Cast_Recovery;
      B.Restriction_Total     := C.Restriction;
      B.Attack_Speed_Next :=
        (if C.Attack_Recovery <= Min_Attack_Recovery then 0
         elsif C.Attack_Recovery = Max_Attack_Recovery
           and then C.Breakpoints.Attack_Recovery_Ticks = Max_Attack_Recovery
         then C.Breakpoints.Attack_Speed_Next
         else I32 (Attack_Step - (Sum_CS mod Attack_Step)));
      B.Hit_Recovery_Next :=
        (if C.Hit_Recovery <= 2 then 0
         elsif C.Hit_Recovery = 63 and then C.Breakpoints.Hit_Recovery_Ticks = 63
         then C.Breakpoints.Hit_Recovery_Next
         else I32 (Hit_Step - (I64 (C.Constitution) mod Hit_Step)));
      B.Cast_Speed_Next :=
        (if C.Cast_Recovery <= Min_Cast_Recovery then 0
         else I32 (Cast_Step - (Recharge mod Cast_Step)));
      B.IAS_Tier := Tier (12, C.Attack_Recovery);
      B.FHR_Tier := Tier (15, C.Hit_Recovery);
      B.FCR_Tier := Tier (10, C.Cast_Recovery);
      return B;
   end Compute_Breakpoints;

   procedure Recalculate_Stats
     (Pak_Base  : System.Address;
      Pak_Size  : U64;
      Header    : Pak_Header;
      Base      : Entity_Record;
      Gear      : Hero_Gear_State;
      Combat_On : Boolean;
      Out_Stat  : out Combat_State)
   is
      Tot : Gear_Totals;
      S   : Combat_State;
      Attack_Rating : I64;
      Raw_Attack_Recovery, Raw_Hit_Recovery : I64;
   begin
      Compute_Gear_Totals (Pak_Base, Pak_Size, Header, Gear, Combat_On, Tot);

      S.Strength      := I32 (Base.Base_Stats (0))  + I32 (Tot.Stat_Mods (0))  + 7;
      S.Coordination  := I32 (Base.Base_Stats (1))  + I32 (Tot.Stat_Mods (1))  + 7;
      S.Constitution  := I32 (Base.Base_Stats (2))  + I32 (Tot.Stat_Mods (2))  + 7;
      S.Mysticism     := I32 (Base.Base_Stats (3))  + I32 (Tot.Stat_Mods (3))  + 5;
      S.Combat        := I32 (Base.Base_Stats (4))  + I32 (Tot.Stat_Mods (4))  + 5;
      S.Stealth       := I32 (Base.Base_Stats (5))  + I32 (Tot.Stat_Mods (5))  + 5;
      S.Restriction   := I32'Max (0, I32 (Base.Base_Stats (6)) + I32 (Tot.Stat_Mods (6)));
      S.Perception    := I32 (Base.Base_Stats (9))  + I32 (Tot.Stat_Mods (9))  + 10;
      S.Charm         := I32 (Base.Base_Stats (10)) + I32 (Tot.Stat_Mods (10)) + 10;
      S.Healing_Rate  := I32 (Base.Base_Stats (11)) + I32 (Tot.Stat_Mods (11)) + 10;
      S.Recharge_Rate := I32 (Base.Base_Stats (12)) + I32 (Tot.Stat_Mods (12)) + 10;

      --  Authentic Character.pas formulas
      S.Max_Hp := I32'Max (1, I32 (Base.Base_Stats (13)) + I32 (Tot.Stat_Mods (13)) + 20 + (S.Constitution / 2));
      S.Max_Mana := I32'Max (1, I32 (Base.Base_Stats (14)) + I32 (Tot.Stat_Mods (14)) + 10 +
                    (S.Mysticism / 2) + (S.Constitution / 4));
      S.Attack_Bonus := I32 (Base.Base_Stats (15)) + I32 (Tot.Stat_Mods (15)) +
                        (S.Strength / 5) + (S.Coordination / 2) + S.Combat - (S.Restriction / 10);
      S.Defense := I32 (Base.Base_Stats (16)) + I32 (Tot.Stat_Mods (16)) + 10 +
                   (S.Coordination / 2) + S.Combat - (S.Restriction / 10);
      S.Bow_Bonus := S.Attack_Bonus + S.Coordination + (S.Perception / 2) +
                     (S.Combat / 4) - (S.Restriction / 5);

      Attack_Rating := I64 (S.Coordination) + I64 (S.Strength);
      Raw_Attack_Recovery := 12 + I64 (Tot.Stat_Mods (7)) -
        Floor_Div (Attack_Rating, Attack_Step) + I64 (S.Restriction / 10);
      S.Attack_Recovery := I32 (I64'Max
        (Min_Attack_Recovery, I64'Min (Max_Attack_Recovery, Raw_Attack_Recovery)));

      Raw_Hit_Recovery := 15 + I64 (Tot.Stat_Mods (8)) -
        Floor_Div (I64 (S.Constitution), Hit_Step);
      S.Hit_Recovery := I32 (I64'Max (2, I64'Min (63, Raw_Hit_Recovery)));

      S.Cast_Recovery := I32'Max
        (Min_Cast_Recovery,
         10 - I32 (Floor_Div (I64 (S.Recharge_Rate) - 10, Cast_Step)) + (S.Restriction / 25));
      S.Threshold_Of_Pain := I32'Max (1, S.Max_Hp / 5);

      S.Life_Leech_Pct := I32 (Tot.Life_Leech_Pct);
      S.Mana_Leech_Pct := I32 (Tot.Mana_Leech_Pct);
      S.Crushing_Blow_Pct := I32 (Tot.Crushing_Blow_Pct);
      S.Spell_Ranks := I32 (Tot.Spell_Ranks);
      S.CTC_Frost_Pct := Tot.CTC_Frost_Pct;
      S.CTC_Flame_Pct := Tot.CTC_Flame_Pct;
      S.Grants_Shadow := Tot.Grants_Shadow;
      S.Grants_Flame_Thorns := Tot.Grants_Flame_Thorns;
      S.Breakpoints := Compute_Breakpoints (S);
      if Raw_Attack_Recovery > Max_Attack_Recovery then
         --  Include the steps hidden by the cap while the raw recovery is available.
         S.Breakpoints.Attack_Speed_Next := I32 (I64'Min (I64 (I32'Last),
           I64 (S.Breakpoints.Attack_Speed_Next) +
           (Raw_Attack_Recovery - Max_Attack_Recovery) * Attack_Step));
      end if;
      if Raw_Hit_Recovery > 63 then
         S.Breakpoints.Hit_Recovery_Next := I32 (I64'Min (I64 (I32'Last),
           I64 (S.Breakpoints.Hit_Recovery_Next) + (Raw_Hit_Recovery - 63) * Hit_Step));
      end if;

      Out_Stat := S;
   end Recalculate_Stats;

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
      Triggered_CC  : out I32)
   is
      Dmg     : I64 := I64 (I32'Max (0, Base_Dmg));
      Old_Target_Hp : constant I32 := I32'Max (0, Defender.Hp);
      Actual_Dmg : I32;
      CC      : I32 := I32'Max (0, Stun_Ticks);
      Roll_V  : constant U16 := Attacker_Seed mod 100;
      DR_Shift: Natural;
   begin
      if Ruleset = ARPG_D2 then
         if Attacker_Stat.Crushing_Blow_Pct > 0 and then
            I32 (Roll_V) < Attacker_Stat.Crushing_Blow_Pct and then
            Defender.Hp > 0
         then
            Dmg := Dmg + I64'Max (1, I64 (Old_Target_Hp) / (if Defender.Is_Unique_Boss then 8 else 4));
         end if;
         if Attacker_Stat.CTC_Frost_Pct > 0 and then Roll_V < U16 (Attacker_Stat.CTC_Frost_Pct) then
            Dmg := Dmg + 12 + I64 (Attacker_Stat.Spell_Ranks) * 4;
         end if;
         if Attacker_Stat.CTC_Flame_Pct > 0 and then
            ((Roll_V + 37) mod 100) < U16 (Attacker_Stat.CTC_Flame_Pct)
         then
            Dmg := Dmg + 15 + I64 (Attacker_Stat.Spell_Ranks) * 5;
         end if;
      end if;

      Final_Dmg := I32 (I64'Max (0, I64'Min (I64 (I32'Last), Dmg)));
      Actual_Dmg := I32'Min (Final_Dmg, Old_Target_Hp);
      Defender.Hp := Old_Target_Hp - Actual_Dmg;

      if Ruleset = ARPG_D2 and then Actual_Dmg > 0 then
         if Attacker.Hp > 0 and then Attacker.Hp < Attacker.Max_Hp
           and then Attacker_Stat.Life_Leech_Pct > 0
         then
            Attacker.Hp := I32 (I64'Min
              (I64 (Attacker.Max_Hp), I64 (Attacker.Hp) +
               I64'Max (1, I64 (Actual_Dmg) * I64 (Attacker_Stat.Life_Leech_Pct) / 100)));
         end if;
         if Attacker.Hp > 0 and then Attacker.Mana < Attacker.Max_Mana
           and then Attacker_Stat.Mana_Leech_Pct > 0
         then
            Attacker.Mana := I32 (I64'Min
              (I64 (Attacker.Max_Mana), I64 (Attacker.Mana) +
               I64'Max (1, I64 (Actual_Dmg) * I64 (Attacker_Stat.Mana_Leech_Pct) / 100)));
         end if;
      end if;

      --  v1.2 Anti-cheese: close-range melee strike shifts non-dead defender into active search cone
      if Is_Melee and then Defender.Hp > 0 then
         Defender.Alert_Cone_Ticks := 75;
      end if;

      --  v1.2 Anti-cheese: diminishing CC returns on Champions / Unique Bosses (100% -> 50% -> 25% -> immune)
      if Defender.Hp = 0 then
         CC := 0;
      elsif CC > 0 and then (Defender.Is_Champion or else Defender.Is_Unique_Boss) then
         if Defender.CC_Count >= 3 then
            CC := 0;
         else
            DR_Shift := Natural (Defender.CC_Count);
            CC := CC / (2 ** DR_Shift);
            Defender.CC_Count := Defender.CC_Count + 1;
         end if;
      end if;

      CC := I32'Min (I32 (U16'Last), CC);
      if CC > 0 then
         Defender.CC_Ticks := U16'Max (Defender.CC_Ticks, U16 (CC));
         Defender.Recovery_Ticks := I32'Max (Defender.Recovery_Ticks, I32 (Defender.CC_Ticks));
      end if;
      Triggered_CC := CC;
   end Apply_Hit;

   procedure Buffer_Action_During_Stun
     (E         : in out Entity_Record;
      Input_Bit : U32)
   is
   begin
      if (E.Recovery_Ticks > 0 or else E.CC_Ticks > 0) and then Input_Bit /= 0 then
         E.Buffered_Input := Input_Bit;
      end if;
   end Buffer_Action_During_Stun;

   function Consume_Buffered_Action (E : in out Entity_Record) return U32 is
      V : constant U32 := E.Buffered_Input;
   begin
      if E.Recovery_Ticks <= 0 and then E.CC_Ticks = 0 and then V /= 0 then
         E.Buffered_Input := 0;
         return V;
      end if;
      return 0;
   end Consume_Buffered_Action;

end SoA.Combat;

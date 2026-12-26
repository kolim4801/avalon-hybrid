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
      Out_Stat  : out Combat_State;
      Timed_Shadow : Boolean := False)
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
      S.Shadow_Active := S.Grants_Shadow or else Timed_Shadow;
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

   procedure Recalculate_Combat_Details
     (Pak_Base   : System.Address;
      Pak_Size   : U64;
      Header     : Pak_Header;
      Base       : Entity_Record;
      Gear       : Hero_Gear_State;
      Combat_On  : Boolean;
      Buff_Ticks : Buff_Ticks_Array_10;
      Stat       : Combat_State;
      Out_Det    : out Combat_Details_Record)
   is
      Tot : Gear_Totals;
      All_Bonus : constant I32 := (if Buff_Ticks (5) > 0 then 25 else 0);
      Physical_Bonus : constant I32 :=
        (if Buff_Ticks (6) > 0 then 20 else 0) +
        (if Buff_Ticks (7) > 0 then 40 else 0);
   begin
      Compute_Gear_Totals (Pak_Base, Pak_Size, Header, Gear, Combat_On, Tot);

      Out_Det.Base_Primary :=
        (I32 (Base.Base_Stats (0)) + 7,
         I32 (Base.Base_Stats (1)) + 7,
         I32 (Base.Base_Stats (2)) + 7,
         I32 (Base.Base_Stats (9)) + 10,
         I32 (Base.Base_Stats (10)) + 10,
         I32 (Base.Base_Stats (3)) + 5,
         I32 (Base.Base_Stats (4)) + 5,
         I32 (Base.Base_Stats (5)) + 5);
      Out_Det.Healing_Rate := Stat.Healing_Rate;
      Out_Det.Recharge_Rate := Stat.Recharge_Rate;
      Out_Det.Movement_Rate := I32 (I64'Max (1, I64'Min
        (10, 5 + (I64 (Stat.Coordination) - 10) / 8 - I64 (Stat.Restriction) / 35)));

      for C in Dmg_I32_Array_11'Range loop
         Out_Det.Dmg_Min (C) := I32 (Tot.Dmg_Min (Dmg_Index (C)));
         Out_Det.Dmg_Max (C) := I32 (Tot.Dmg_Max (Dmg_Index (C)));
      end loop;
      if not Tot.Has_Weapon and then (for all Max_Dmg of Out_Det.Dmg_Max => Max_Dmg = 0) then
         Out_Det.Dmg_Min (1) := 1;
         Out_Det.Dmg_Max (1) := I32'Max (2, 2 + Stat.Strength / 6);
      end if;

      for C in Res_I32_Array_10'Range loop
         Out_Det.Res_Inv (C) := I32 (Tot.Res_Inv (Res_Index (C)));
         Out_Det.Res_Pct (C) := I32'Max (-100, I32'Min
           (95, I32 (Tot.Res_Pct (Res_Index (C))) + All_Bonus +
              (if C <= 2 then Physical_Bonus
               elsif C <= 7 and then Buff_Ticks (C - 3) > 0 then 40
               else 0)));
      end loop;
   end Recalculate_Combat_Details;

   function Proc_Damage
     (Ruleset : Ruleset_Mode; Stat : Combat_State; Seed : U16;
      Frost : Boolean) return I64
   is
      Roll : constant U16 := Seed mod 100;
   begin
      if Ruleset = ARPG_D2 then
         if Frost and then Roll < U16 (Stat.CTC_Frost_Pct) then
            return I64'Max (0, 12 + I64 (Stat.Spell_Ranks) * 4);
         elsif not Frost and then (Roll + 37) mod 100 < U16 (Stat.CTC_Flame_Pct) then
            return I64'Max (0, 15 + I64 (Stat.Spell_Ranks) * 5);
         end if;
      end if;
      return 0;
   end Proc_Damage;

   procedure Resolve_Hit
     (Ruleset       : Ruleset_Mode;
      Attacker_Stat : Combat_State;
      Attacker_Seed : U16;
      Attacker      : in out Entity_Record;
      Defender      : in out Entity_Record;
      Base_Dmg      : I64;
      Stun_Ticks    : I32;
      Is_Melee      : Boolean;
      Final_Dmg     : out I32;
      Triggered_CC  : out I32)
   is
      Dmg     : I64 := I64'Max (0, Base_Dmg);
      Old_Target_Hp : constant I32 := I32'Max (0, Defender.Hp);
      Actual_Dmg : I32;
      CC      : I32 := I32'Max (0, Stun_Ticks);
      Roll_V  : constant U16 := Attacker_Seed mod 100;
      DR_Shift: Natural;
   begin
      if Ruleset = ARPG_D2 and then Dmg > 0 and then Old_Target_Hp > 0
        and then I32 (Roll_V) < Attacker_Stat.Crushing_Blow_Pct
      then
         Dmg := Dmg + I64'Max (1, I64 (Old_Target_Hp) / (if Defender.Is_Unique_Boss then 8 else 4));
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
   end Resolve_Hit;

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
      Frost, Flame : I64 := 0;
   begin
      if Base_Dmg > 0 then
         Frost := Proc_Damage (Ruleset, Attacker_Stat, Attacker_Seed, Frost => True);
         Flame := Proc_Damage (Ruleset, Attacker_Stat, Attacker_Seed, Frost => False);
      end if;
      Resolve_Hit (Ruleset, Attacker_Stat, Attacker_Seed, Attacker, Defender,
        I64 (Base_Dmg) + Frost + Flame,
        (if Frost > 0 then I32'Max (Stun_Ticks, 15) else Stun_Ticks),
        Is_Melee, Final_Dmg, Triggered_CC);
   end Apply_Hit;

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
      Triggered_CC  : out I32)
   is
      Old_Alert : constant U16 := Defender.Alert_Cone_Ticks;
      Old_CC_Count : constant U8 := Defender.CC_Count;
      Has_Damage : constant Boolean :=
        (for some C in Dmg_I32_Array_11'Range => Dmg_Min_Arr (C) > 0 or else Dmg_Max_Arr (C) > 0);
      Frost : constant I64 :=
        (if Has_Damage then Proc_Damage (Ruleset, Attacker_Stat, Attacker_Seed, Frost => True) else 0);
      Flame : constant I64 :=
        (if Has_Damage then Proc_Damage (Ruleset, Attacker_Stat, Attacker_Seed, Frost => False) else 0);
      Total_Dmg : I64 := 0;
      Stun_Ch_Dmg : I64 := 0;
      Frost_Landed : Boolean := False;
      Hit_Stun_Ticks : I32;
   begin
      for C in Dmg_I32_Array_11'Range loop
         declare
            Lo : constant I32 := I32'Max (0, Dmg_Min_Arr (C));
            Hi : constant I32 := I32'Max (Lo, Dmg_Max_Arr (C));
            Proc : constant I64 := (case C is when 3 => Flame, when 4 => Frost, when others => 0);
         begin
            if Hi > 0 or else Proc > 0 then
               declare
                  --  The numerator wraps at 32 bits. The span can reach 2**31.
                  Span : constant U32 := U32 (I64 (Hi) - I64 (Lo) + 1);
                  Roll : constant U32 := U32 (Attacker_Seed) * 1103515245 + U32 (C) * 12345;
                  Rolled : constant I64 := I64 (Lo) + I64 (Roll mod Span) + Proc;
                  Ch_Dmg : I64 := Rolled;
               begin
                  if C in Res_I32_Array_10'Range then
                     declare
                        After_Inv : constant I64 := I64'Max (0, Rolled - I64 (Def_Res_Inv (C)));
                        Eff_Pct : constant I64 := I64'Max (-100, I64'Min (95, I64 (Def_Res_Pct (C))));
                     begin
                        Ch_Dmg := After_Inv * (100 - Eff_Pct) / 100;
                     end;
                  end if;
                  Total_Dmg := Total_Dmg + Ch_Dmg;
                  if C = 9 then
                     Stun_Ch_Dmg := Ch_Dmg;
                  elsif C = 4 then
                     Frost_Landed := Frost > 0 and then Ch_Dmg > 0;
                  end if;
               end;
            end if;
         end;
      end loop;

      Hit_Stun_Ticks := I32 (I64'Min
        (I64 (I32'Last),
         I64 (if Frost_Landed then I32'Max (Stun_Ticks, 15) else Stun_Ticks)
           + (if Stun_Ch_Dmg >= I64'Max (1, I64 (Def_Pain_Thr)) then 12 else 0)));
      Resolve_Hit
        (Ruleset, Attacker_Stat, Attacker_Seed, Attacker, Defender,
         Base_Dmg     => Total_Dmg,
         Stun_Ticks   => Hit_Stun_Ticks,
         Is_Melee     => Is_Melee,
         Final_Dmg    => Final_Dmg,
         Triggered_CC => Triggered_CC);

      if Ruleset = Classic_Purist then
         Defender.Alert_Cone_Ticks := Old_Alert;
         Defender.CC_Count := Old_CC_Count;
         if Hit_Stun_Ticks > 0 and then Defender.Hp > 0 then
            Triggered_CC := I32'Min (I32 (U16'Last), Hit_Stun_Ticks);
            Defender.CC_Ticks := U16'Max (Defender.CC_Ticks, U16 (Triggered_CC));
            Defender.Recovery_Ticks := I32'Max (Defender.Recovery_Ticks, I32 (Defender.CC_Ticks));
         end if;
      end if;
   end Apply_Typed_Hit;

   procedure Buffer_Action_During_Stun
     (E         : in out Entity_Record;
      Input_Bit : U32)
   is
   begin
      if (E.Recovery_Ticks > 0 or else E.CC_Ticks > 0) and then Input_Bit /= 0 then
         --  Keep one action even when several edges arrive on the same tick.
         E.Buffered_Input := Input_Bit and (0 - Input_Bit);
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

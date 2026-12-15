with Interfaces; use Interfaces;
package body SoA.Combat is

   function Compute_Breakpoints (C : Combat_State) return Breakpoint_Summary is
      B : Breakpoint_Summary;
      --  25 Hz breakpoints: shaving Attack_Recovery down cleanly shows distance to next tick
      Sum_CS : constant I32 := C.Coordination + C.Strength;
   begin
      B.Attack_Recovery_Ticks := C.Attack_Recovery;
      B.Hit_Recovery_Ticks    := C.Hit_Recovery;
      B.Cast_Recovery_Ticks   := C.Cast_Recovery;
      B.Restriction_Total     := C.Restriction;
      B.Attack_Speed_Next :=
        (if C.Attack_Recovery <= 4 then 0 else 10 - (Sum_CS mod 10));
      B.Hit_Recovery_Next :=
        (if C.Hit_Recovery <= 2 then 0 else 4 - (C.Constitution mod 4));
      B.Cast_Speed_Next :=
        (if C.Cast_Recovery <= 4 then 0
         elsif C.Recharge_Rate < 10 then 10 - C.Recharge_Rate
         else 5 - ((C.Recharge_Rate - 10) mod 5));
      B.IAS_Tier := U8 (I32'Max (0, 12 - C.Attack_Recovery));
      B.FHR_Tier := U8 (I32'Max (0, 15 - C.Hit_Recovery));
      B.FCR_Tier := U8 (I32'Max (0, 10 - C.Cast_Recovery));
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
      S.Max_Hp := I32 (Base.Base_Stats (13)) + I32 (Tot.Stat_Mods (13)) + 20 + (S.Constitution / 2);
      S.Max_Mana := I32 (Base.Base_Stats (14)) + I32 (Tot.Stat_Mods (14)) + 10 +
                    (S.Mysticism / 2) + (S.Constitution / 4);
      S.Attack_Bonus := I32 (Base.Base_Stats (15)) + I32 (Tot.Stat_Mods (15)) +
                        (S.Strength / 5) + (S.Coordination / 2) + S.Combat - (S.Restriction / 10);
      S.Defense := I32 (Base.Base_Stats (16)) + I32 (Tot.Stat_Mods (16)) + 10 +
                   (S.Coordination / 2) + S.Combat - (S.Restriction / 10);
      S.Bow_Bonus := S.Attack_Bonus + S.Coordination + (S.Perception / 2) +
                     (S.Combat / 4) - (S.Restriction / 5);

      S.Attack_Recovery := 12 + I32 (Tot.Stat_Mods (7)) -
                           ((S.Coordination + S.Strength) / 10) + (S.Restriction / 10);
      if S.Attack_Recovery < 4 then
         S.Attack_Recovery := 4;
      elsif S.Attack_Recovery > 63 then
         S.Attack_Recovery := 63;
      end if;

      S.Hit_Recovery := 15 + I32 (Tot.Stat_Mods (8)) - (S.Constitution / 4);
      if S.Hit_Recovery < 2 then
         S.Hit_Recovery := 2;
      elsif S.Hit_Recovery > 63 then
         S.Hit_Recovery := 63;
      end if;

      S.Cast_Recovery := I32'Max (4, 10 - ((S.Recharge_Rate - 10) / 5) + (S.Restriction / 25));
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
      Dmg     : I32 := I32'Max (0, Base_Dmg);
      CC      : I32 := I32'Max (0, Stun_Ticks);
      Roll_V  : constant U16 := Attacker_Seed mod 100;
      DR_Shift: Natural;
   begin
      if Ruleset = ARPG_D2 then
         if Attacker_Stat.Crushing_Blow_Pct > 0 and then
            I32 (Roll_V) < Attacker_Stat.Crushing_Blow_Pct and then
            Defender.Hp > 0
         then
            Dmg := Dmg + I32'Max (1, Defender.Hp / (if Defender.Is_Unique_Boss then 8 else 4));
         end if;
         if Attacker_Stat.CTC_Frost_Pct > 0 and then Roll_V < U16 (Attacker_Stat.CTC_Frost_Pct) then
            Dmg := Dmg + 12 + Attacker_Stat.Spell_Ranks * 4;
         end if;
         if Attacker_Stat.CTC_Flame_Pct > 0 and then
            ((Roll_V + 37) mod 100) < U16 (Attacker_Stat.CTC_Flame_Pct)
         then
            Dmg := Dmg + 15 + Attacker_Stat.Spell_Ranks * 5;
         end if;
      end if;

      Defender.Hp := I32'Max (0, Defender.Hp - Dmg);
      Final_Dmg := Dmg;

      if Ruleset = ARPG_D2 and then Dmg > 0 then
         if Attacker.Hp > 0 and then Attacker_Stat.Life_Leech_Pct > 0 then
            Attacker.Hp := I32'Min
              (Attacker.Max_Hp, Attacker.Hp + I32'Max (1, (Dmg * Attacker_Stat.Life_Leech_Pct) / 100));
         end if;
         if Attacker.Hp > 0 and then Attacker_Stat.Mana_Leech_Pct > 0 then
            Attacker.Mana := I32'Min
              (Attacker.Max_Mana, Attacker.Mana + I32'Max (1, (Dmg * Attacker_Stat.Mana_Leech_Pct) / 100));
         end if;
      end if;

      --  v1.2 Anti-cheese: close-range melee strike shifts non-dead defender into active search cone
      if Is_Melee and then Defender.Hp > 0 then
         Defender.Alert_Cone_Ticks := 75;
      end if;

      --  v1.2 Anti-cheese: diminishing CC returns on Champions / Unique Bosses (100% -> 50% -> 25% -> immune)
      if CC > 0 and then Defender.Hp > 0 then
         if Defender.Is_Champion or else Defender.Is_Unique_Boss then
            if Defender.CC_Count >= 3 then
               CC := 0;
            else
               DR_Shift := Natural (Defender.CC_Count);
               CC := CC / (2 ** DR_Shift);
               Defender.CC_Count := Defender.CC_Count + 1;
            end if;
         end if;
      end if;

      if CC > 0 then
         Defender.CC_Ticks := U16 (I32'Min (65_000, CC));
         if I32 (Defender.CC_Ticks) > Defender.Recovery_Ticks then
            Defender.Recovery_Ticks := I32 (Defender.CC_Ticks);
         end if;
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

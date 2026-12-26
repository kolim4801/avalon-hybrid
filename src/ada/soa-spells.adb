with Interfaces; use Interfaces;

package body SoA.Spells is
   function To_Lower_Latin1 (C : Character) return Character is
      P : constant Natural := Character'Pos (C);
   begin
      return (if C in 'A' .. 'Z' or else P in 16#C0# .. 16#D6# | 16#D8# .. 16#DE#
              then Character'Val (P + 32) else C);
   end To_Lower_Latin1;

   subtype Valid_Id is U8 range 1 .. Max_Spells;

   Piercing : constant U8 := 0;
   Crushing : constant U8 := 1;
   Cutting  : constant U8 := 2;
   Heat     : constant U8 := 3;
   Cold     : constant U8 := 4;
   Electric : constant U8 := 5;
   Poison   : constant U8 := 6;
   Magic    : constant U8 := 7;
   Mental   : constant U8 := 8;
   Stun     : constant U8 := 9;
   Special  : constant U8 := 10;
   None     : constant U8 := U8'Last;

   function Get_Spell (Id : U8) return Spell_Def is
      Spell_Id : constant Valid_Id := (if Id in Valid_Id then Id else 1);

      function Define
        (Name_EN, Name_DE, Info_EN, Info_DE : String;
         Kind : Spell_Kind; Glyph, Mana : U8; Cooldown : U16;
         TP, Mysticism : U8; Power : I16; Damage : U8 := Magic;
         Secondary : U8 := None; Duration : U16 := 0;
         Slot : U8 := None; Count : U8 := 0) return Spell_Def
      is
        (Id               => Spell_Id,
         Glyph_Idx        => Glyph,
         Mana_Cost        => Mana,
         Cooldown_Ticks   => Cooldown,
         Tp_Learn_Cost    => TP,
         Min_Mysticism    => Mysticism,
         Kind             => Kind,
         Dmg_Ch           => Damage,
         Sec_Dmg_Ch       => Secondary,
         Base_Power       => Power,
         Duration_Ticks   => Duration,
         Buff_Slot        => Slot,
         Projectile_Count => (if Kind = Spell_Projectile then 1 else Count),
         Name_EN          => Make_BStr (Name_EN),
         Name_DE          => Make_BStr (Name_DE),
         Info_EN          => Make_BStr (Info_EN),
         Info_DE          => Make_BStr (Info_DE));
   begin
      case Spell_Id is
         when 1 =>
            return Define ("Flame", "Feuerball", "Heat and crushing damage",
                           "Hitze- und Quetschschaden",
                           Spell_Projectile, 8, 4, 25, 1, 0, 12, Heat, Crushing);
         when 2 =>
            return Define ("Frost", "Frost", "Cold damage", "Kälteschaden",
                           Spell_Projectile, 10, 3, 25, 1, 0, 10, Cold);
         when 3 =>
            return Define ("Shock", "Schock", "Electric and heat damage",
                           "Blitz- und Hitzeschaden",
                           Spell_Projectile, 12, 4, 25, 1, 0, 12, Electric, Heat);
         when 4 =>
            return Define ("Push", "Stoß", "Pushes back and stuns the target",
                           "Stößt das Ziel zurück und betäubt es",
                           Spell_Knockback, 13, 4, 25, 2, 0, 10, Stun);
         when 5 =>
            return Define ("Heal", "Heilen", "Restores your hit points",
                           "Heilt deine Trefferpunkte",
                           Spell_Self_Heal, 31, 5, 25, 1, 0, 12);
         when 6 =>
            return Define ("Charge", "Stromstoß", "Electric and heat damage",
                           "Blitz- und Hitzeschaden",
                           Spell_Projectile, 35, 6, 25, 2, 0, 16, Electric, Heat);
         when 7 =>
            return Define ("Summon Rat", "Ratte herbeirufen",
                           "Summons a rat for spying", "Ruft eine Ratte zum Spähen herbei",
                           Spell_Summon, 44, 8, 75, 3, 10, 0, Duration => 375);
         when 8 =>
            return Define ("Summon Wolf", "Wolf herbeirufen", "Summons a wolf",
                           "Ruft einen Wolf herbei",
                           Spell_Summon, 45, 12, 100, 4, 15, 24, Duration => 500);
         when 9 =>
            return Define ("Shadow", "Schatten", "Increases stealth",
                           "Erhöht Verstohlenheit",
                           Spell_Buff_Stealth, 48, 4, 50, 3, 10, 20, Duration => 150);
         when 10 =>
            return Define ("Hold", "Lähmen", "Immobilizes the target", "Lähmt das Ziel",
                           Spell_CC_Hold, 41, 8, 75, 4, 15, 0, Stun, Duration => 75);
         when 11 =>
            return Define ("Death Spell", "Todesspruch", "Instant death", "Sofortiger Tod",
                           Spell_Death, 47, 30, 250, 10, 50, 0, Special);
         when 12 =>
            return Define ("Protection from Fire", "Schutz vor Feuer",
                           "+40% fire resistance", "+40% Feuerresistenz",
                           Spell_Buff_Resist, 0, 8, 50, 3, 10, 40, Heat,
                           Duration => 375, Slot => 0);
         when 13 =>
            return Define ("Protection from Cold", "Schutz vor Kälte",
                           "+40% cold resistance", "+40% Kälteresistenz",
                           Spell_Buff_Resist, 25, 8, 50, 3, 10, 40, Cold,
                           Duration => 375, Slot => 1);
         when 14 =>
            return Define ("Protection from Lightning", "Schutz vor Blitzen",
                           "+40% lightning resistance", "+40% Blitzresistenz",
                           Spell_Buff_Resist, 1, 8, 50, 3, 10, 40, Electric,
                           Duration => 375, Slot => 2);
         when 15 =>
            return Define ("Protection from Poison", "Schutz vor Gift",
                           "+40% poison resistance", "+40% Giftresistenz",
                           Spell_Buff_Resist, 27, 8, 50, 3, 10, 40, Poison,
                           Duration => 375, Slot => 3);
         when 16 =>
            return Define ("Protection from Magic", "Schutz vor Magie",
                           "+40% magic resistance", "+40% Magieresistenz",
                           Spell_Buff_Resist, 26, 10, 50, 4, 15, 40, Magic,
                           Duration => 375, Slot => 4);
         when 17 =>
            return Define ("Protection from All", "Schutz vor Allem",
                           "+25% to all resistances", "+25% auf alle Resistenzen",
                           Spell_Buff_Resist, 2, 16, 75, 6, 25, 25,
                           Duration => 375, Slot => 5);
         when 18 =>
            return Define ("Shrapnel", "Schrapnel", "Fires four piercing projectiles",
                           "Feuert vier Geschosse mit Stechschaden",
                           Spell_Multi_Projectile, 7, 10, 50, 4, 15, 8, Piercing,
                           Count => 4);
         when 19 =>
            return Define ("Forget", "Vergessen", "Makes the target forget you",
                           "Lässt das Ziel dich vergessen",
                           Spell_CC_Forget, 28, 10, 100, 4, 20, 0, Mental,
                           Duration => 100);
         when 20 =>
            return Define ("Mana Thief", "Mana Dieb", "Steals mana from nearby characters",
                           "Stiehlt Mana von Charakteren in der Nähe",
                           Spell_Drain_Mana, 39, 6, 75, 5, 20, 12);
         when 21 =>
            return Define ("Great Hand", "Große Hand", "Crushing damage", "Quetschschaden",
                           Spell_Projectile, 22, 12, 50, 5, 20, 24, Crushing);
         when 22 =>
            return Define ("Great Wolf", "Großer Wolf", "Summons a great wolf",
                           "Ruft einen großen Wolf herbei",
                           Spell_Summon, 46, 20, 150, 7, 30, 48, Duration => 625);
         when 23 =>
            return Define ("Aura of Iron", "Aura von Eisen", "+20% physical resistance",
                           "+20% gegen Stechen, Schneiden und Quetschen",
                           Spell_Buff_Resist, 15, 10, 50, 4, 15, 20,
                           Duration => 375, Slot => 6);
         when 24 =>
            return Define ("Aura of Steel", "Aura von Stahl", "+40% physical resistance",
                           "+40% gegen Stechen, Schneiden und Quetschen",
                           Spell_Buff_Resist, 16, 16, 75, 6, 25, 40,
                           Duration => 375, Slot => 7);
         when 25 =>
            return Define ("Flame Strike", "Flammenschlag", "Heat damage in an area",
                           "Hitzeschaden im Zielbereich",
                           Spell_AoE, 9, 14, 75, 5, 20, 24, Heat);
         when 26 =>
            return Define ("Blizzard", "Blizzard", "Fires five cold projectiles",
                           "Feuert fünf Geschosse mit Kälteschaden",
                           Spell_Multi_Projectile, 11, 16, 75, 6, 25, 10, Cold,
                           Count => 5);
         when 27 =>
            return Define ("Deflect", "Ablenken", "Deflects spell projectiles",
                           "Lenkt Projektilsprüche ab",
                           Spell_Buff_Deflect, 23, 12, 75, 5, 20, 0,
                           Duration => 250, Slot => 8);
         when 28 =>
            return Define ("Mirror Image", "Spiegelbild", "Summons three mirror images",
                           "Beschwört drei Spiegelbilder",
                           Spell_Summon, 49, 18, 125, 6, 25, 0, Duration => 250);
         when 29 =>
            return Define ("Heal All", "Alle heilen", "Restores the party's hit points",
                           "Heilt alle Gruppenmitglieder",
                           Spell_Party_Heal, 32, 16, 75, 6, 25, 24);
         when 30 =>
            return Define ("Blades", "Klingen", "Cutting damage in an area",
                           "Schnittschaden im Zielbereich",
                           Spell_AoE, 14, 16, 75, 6, 25, 26, Cutting);
      end case;
   end Get_Spell;

   function Spell_Bit (Id : U8) return U32 is
     (if Id in Valid_Id then Shift_Left (U32'(1), Natural (Id) - 1) else 0);

   function Is_Learned (Mask : U32; Id : U8) return Boolean is
     ((Mask and Spell_Bit (Id)) /= 0);

   function Learn_Spell (Mask : U32; Id : U8) return U32 is
     (Mask or Spell_Bit (Id));

   --  The German spell names use UTF-8 Latin-1 letters. Also accept
   --  single-byte letters from the original localized title data.
   function Next_Lower (Value : String; Offset : in out Natural) return Character is
      Letter : Character := Value (Value'First + Offset);
   begin
      Offset := Offset + 1;
      if Letter = Character'Val (16#C3#) and then Offset < Value'Length then
         declare
            Tail : constant Natural := Character'Pos (Value (Value'First + Offset));
         begin
            if Tail in 16#80# .. 16#BF# then
               Letter := Character'Val (Tail + 16#40#);
               Offset := Offset + 1;
            end if;
         end;
      end if;
      return To_Lower_Latin1 (Letter);
   end Next_Lower;

   function Spell_Id_From_Title (Title_Text : String) return U8 is
      Best_Id : U8 := 0;
      Best_Length : Natural := 0;

      function Is_Ascii_Alphanumeric (C : Character) return Boolean is
        (C in 'A' .. 'Z' or else C in 'a' .. 'z' or else C in '0' .. '9');

      procedure Consider (Name : String; Id : Valid_Id) is
      begin
         if Name'Length <= Best_Length then
            return;
         end if;
         for Start in Title_Text'Range loop
            if Start = Title_Text'First or else not Is_Ascii_Alphanumeric (Title_Text (Start - 1)) then
               declare
                  Title_Offset : Natural := Start - Title_Text'First;
                  Name_Offset : Natural := 0;
               begin
                  while Name_Offset < Name'Length loop
                     exit when Title_Offset = Title_Text'Length;
                     declare
                        Expected : constant Character := Next_Lower (Name, Name_Offset);
                     begin
                        exit when Next_Lower (Title_Text, Title_Offset) /= Expected;
                     end;
                     if Name_Offset = Name'Length
                       and then (Title_Offset = Title_Text'Length
                                 or else not Is_Ascii_Alphanumeric (Title_Text (Title_Text'First + Title_Offset)))
                     then
                        Best_Id := Id;
                        Best_Length := Name'Length;
                        return;
                     end if;
                  end loop;
               end;
            end if;
         end loop;
      end Consider;
   begin
      Consider ("Fireball", 1);  --  English display name in the original UI
      for Id in Valid_Id loop
         declare
            Spell : constant Spell_Def := Get_Spell (Id);
         begin
            Consider (Spell.Name_EN.Data (1 .. Natural (Spell.Name_EN.Len)), Id);
            Consider (Spell.Name_DE.Data (1 .. Natural (Spell.Name_DE.Len)), Id);
         end;
      end loop;
      return Best_Id;
   end Spell_Id_From_Title;
end SoA.Spells;

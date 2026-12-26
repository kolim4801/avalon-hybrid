with Interfaces; use Interfaces;

package body SoA.Affixes is

   Empty_Affix    : constant Affix_Effect := (others => <>);
   Empty_Oathword : constant Oathword_Def := (others => <>);
   Empty_Charm    : constant Charm_Def    := (others => <>);

   Prefixes : constant array (1 .. Max_Prefixes) of Affix_Effect := (
      1  => (Stat_Idx => 7,  Stat_Delta => -2,  Tint_Rgb565 => 16#6B5F#, others => <>), -- -Attack Recovery (IAS)
      2  => (Stat_Idx => 7,  Stat_Delta => -3,  Tint_Rgb565 => 16#6B5F#, others => <>),
      3  => (Stat_Idx => 8,  Stat_Delta => -3,  Tint_Rgb565 => 16#6B5F#, others => <>), -- -Hit Recovery (FHR)
      4  => (Stat_Idx => 6,  Stat_Delta => -5,  Tint_Rgb565 => 16#7FFF#, others => <>), -- -Restriction
      5  => (Stat_Idx => 6,  Stat_Delta => -10, Tint_Rgb565 => 16#7FFF#, others => <>),
      6  => (Dmg_Elem_Cold => 14, CTC_Frost_Pct => 12, Tint_Rgb565 => 16#5E5F#, others => <>),
      7  => (Dmg_Elem_Heat => 16, CTC_Flame_Pct => 12, Tint_Rgb565 => 16#FA42#, others => <>),
      8  => (All_Res_Pct => 15, Tint_Rgb565 => 16#FFE4#, others => <>),
      9  => (Stat_Idx => 0,  Stat_Delta => 8,   Crushing_Blow_Pct => 10, others => <>),
      10 => (Stat_Idx => 1,  Stat_Delta => 8,   others => <>),
      11 => (Stat_Idx => 2,  Stat_Delta => 8,   Life_Leech_Pct => 6, Tint_Rgb565 => 16#D084#, others => <>),
      12 => (Stat_Idx => 3,  Stat_Delta => 8,   Mana_Leech_Pct => 5, Tint_Rgb565 => 16#5E5F#, others => <>),
      13 => (Stat_Idx => 4,  Stat_Delta => 6,   others => <>),
      14 => (Stat_Idx => 13, Stat_Delta => 25,  Life_Leech_Pct => 4, others => <>),
      15 => (Stat_Idx => 3,  Stat_Delta => 5,   Spell_Ranks => 1, Tint_Rgb565 => 16#FD20#, others => <>),
      16 => (Stat_Idx => 5,  Stat_Delta => 10,  Tint_Rgb565 => 16#791F#, others => <>));

   Suffixes : constant array (1 .. Max_Suffixes) of Affix_Effect := (
      1  => (Stat_Idx => 7,  Stat_Delta => -2, Tint_Rgb565 => 16#6B5F#, others => <>),
      2  => (Stat_Idx => 8,  Stat_Delta => -2, others => <>),
      3  => (Stat_Idx => 6,  Stat_Delta => -6, others => <>),
      4  => (Stat_Idx => 16, Stat_Delta => 15, others => <>),
      5  => (Dmg_Elem_Cold => 10, CTC_Frost_Pct => 10, Tint_Rgb565 => 16#5E5F#, others => <>),
      6  => (Dmg_Elem_Heat => 12, CTC_Flame_Pct => 10, Tint_Rgb565 => 16#FA42#, others => <>),
      7  => (All_Res_Pct => 12, others => <>),
      8  => (Life_Leech_Pct => 5, Tint_Rgb565 => 16#D084#, others => <>),
      9  => (Crushing_Blow_Pct => 12, Tint_Rgb565 => 16#FA42#, others => <>),
      10 => (Mana_Leech_Pct => 4, others => <>),
      11 => (Spell_Ranks => 1, Stat_Idx => 14, Stat_Delta => 15, others => <>),
      12 => (Stat_Idx => 12, Stat_Delta => 15, others => <>), -- +Recharge Rate (FCR)
      13 => (Stat_Idx => 11, Stat_Delta => 15, others => <>),
      14 => (Stat_Idx => 15, Stat_Delta => 12, others => <>),
      15 => (Stat_Idx => 5,  Stat_Delta => 8,  others => <>),
      16 => (Stat_Idx => 9,  Stat_Delta => 8,  others => <>));

   Sockets : constant array (1 .. Max_Sockets) of Affix_Effect := (
      1  => (Stat_Idx => 7,  Stat_Delta => -1, Crushing_Blow_Pct => 4, others => <>), -- Thal
      2  => (Dmg_Elem_Heat => 8, All_Res_Pct => 8, others => <>),                      -- Ral
      3  => (Stat_Idx => 12, Stat_Delta => 8, Mana_Leech_Pct => 2, others => <>),     -- Tir
      4  => (Stat_Idx => 6,  Stat_Delta => -2, others => <>),                          -- El
      5  => (Stat_Idx => 8,  Stat_Delta => -2, others => <>),                          -- Nef
      6  => (Stat_Idx => 0,  Stat_Delta => 4, others => <>),                           -- Sol
      7  => (All_Res_Pct => 10, others => <>),                                         -- Ort
      8  => (Mana_Leech_Pct => 3, others => <>),                                       -- Eth
      9  => (Stat_Idx => 7,  Stat_Delta => -2, others => <>),                          -- Shael
      10 => (Life_Leech_Pct => 4, others => <>),                                       -- Dol
      11 => (Stat_Idx => 6,  Stat_Delta => -4, others => <>),                          -- Hel
      12 => (Stat_Idx => 2,  Stat_Delta => 6, others => <>),                           -- Io
      13 => (Stat_Idx => 3,  Stat_Delta => 6, Spell_Ranks => 1, others => <>),         -- Lum
      14 => (Stat_Idx => 1,  Stat_Delta => 6, others => <>),                           -- Ko
      15 => (Stat_Idx => 0,  Stat_Delta => 8, Crushing_Blow_Pct => 8, others => <>),   -- Fal
      16 => (Stat_Idx => 13, Stat_Delta => 25, others => <>),                          -- Jah
      17 => (Stat_Idx => 13, Stat_Delta => 10, others => <>),                          -- Eurale Gem 1
      18 => (Dmg_Elem_Heat => 6, others => <>),
      19 => (Dmg_Elem_Cold => 6, others => <>),
      20 => (Stat_Idx => 1, Stat_Delta => 4, others => <>),
      21 => (All_Res_Pct => 6, others => <>),
      22 => (Stat_Idx => 12, Stat_Delta => 5, others => <>),
      23 => (Stat_Idx => 0, Stat_Delta => 4, others => <>),
      24 => (All_Res_Pct => 12, Stat_Idx => 6, Stat_Delta => -3, others => <>));

   Oathwords : constant array (1 .. Max_Oathwords) of Oathword_Def := (
      1 => (Oath_Id => 1, Target_Mask => 2, Req_Len => 3, Rune1 => 16, Rune2 => 4, Rune3 => 6,
            Min_Level_Restr => 4, Stealth_Delta => 18, Spell_Ranks => 1, Grants_Shadow => True,
            Tint_Rgb565 => 16#791F#, others => <>), -- Jah+El+Sol -> Shadow Cloak
      2 => (Oath_Id => 2, Target_Mask => 2, Req_Len => 2, Rune1 => 2, Rune2 => 3,
            Hit_Rec_Delta => -1, All_Res_Pct => 15, Grants_Flame_Thorns => True,
            Tint_Rgb565 => 16#FA42#, others => <>), -- Ral+Tir -> Flame Thorns
      3 => (Oath_Id => 3, Target_Mask => 1, Req_Len => 3, Rune1 => 1, Rune2 => 7, Rune3 => 10,
            Life_Leech_Pct => 6, CTC_Frost_Pct => 18, Tint_Rgb565 => 16#5E5F#, others => <>),
      4 => (Oath_Id => 4, Target_Mask => 4, Req_Len => 2, Rune1 => 9, Rune2 => 8,
            Hit_Rec_Delta => -2, All_Res_Pct => 25, Tint_Rgb565 => 16#BDF7#, others => <>),
      5 => (Oath_Id => 5, Target_Mask => 1, Req_Len => 3, Rune1 => 15, Rune2 => 6, Rune3 => 10,
            Attack_Rec_Delta => -2, Crushing_Blow_Pct => 15, Life_Leech_Pct => 7,
            Tint_Rgb565 => 16#D084#, others => <>),
      6 => (Oath_Id => 6, Target_Mask => 1, Req_Len => 3, Rune1 => 13, Rune2 => 14, Rune3 => 11,
            Min_Level_Restr => 4, Recharge_Delta => 10, Spell_Ranks => 2,
            Tint_Rgb565 => 16#BDF7#, others => <>),
      7 => (Oath_Id => 7, Target_Mask => 2, Req_Len => 4, Rune1 => 4, Rune2 => 5, Rune3 => 12, Rune4 => 11,
            Min_Level_Restr => 5, Hit_Rec_Delta => -2, All_Res_Pct => 20,
            Tint_Rgb565 => 16#FE86#, others => <>),
      8 => (Oath_Id => 8, Target_Mask => 1, Req_Len => 3, Rune1 => 8, Rune2 => 3, Rune3 => 9,
            Attack_Rec_Delta => -2, Mana_Leech_Pct => 4, Tint_Rgb565 => 16#791F#, others => <>));

   Charms : constant array (1 .. Max_Charms) of Charm_Def := (
      1  => (Charm_Id => 1,  Width => 1, Height => 1, Stat_Idx => 7,  Stat_Delta => -1, others => <>),
      2  => (Charm_Id => 2,  Width => 1, Height => 1, Stat_Idx => 5,  Stat_Delta => 4,  others => <>),
      3  => (Charm_Id => 3,  Width => 1, Height => 1, Stat_Idx => 0,  All_Res_Pct => 6, others => <>),
      4  => (Charm_Id => 4,  Width => 1, Height => 1, Stat_Idx => 6,  Stat_Delta => -2, others => <>),
      5  => (Charm_Id => 5,  Width => 1, Height => 2, Stat_Idx => 8,  Stat_Delta => -2, others => <>),
      6  => (Charm_Id => 6,  Width => 1, Height => 2, Stat_Idx => 4,  Stat_Delta => 4,  others => <>),
      7  => (Charm_Id => 7,  Width => 1, Height => 2, Stat_Idx => 14, Stat_Delta => 12, others => <>),
      8  => (Charm_Id => 8,  Width => 1, Height => 2, Stat_Idx => 0,  All_Res_Pct => 10, others => <>),
      9  => (Charm_Id => 9,  Width => 1, Height => 3, Stat_Idx => 0,  Combat_Mastery => 2, All_Res_Pct => 8, Tint_Rgb565 => 16#FD20#, others => <>),
      10 => (Charm_Id => 10, Width => 1, Height => 3, Stat_Idx => 5,  Stat_Delta => 6, Combat_Mastery => 2, Tint_Rgb565 => 16#3F88#, others => <>),
      11 => (Charm_Id => 11, Width => 1, Height => 3, Stat_Idx => 3,  Stat_Delta => 6, Combat_Mastery => 2, Tint_Rgb565 => 16#5E5F#, others => <>),
      12 => (Charm_Id => 12, Width => 1, Height => 3, Stat_Idx => 13, Stat_Delta => 20, All_Res_Pct => 12, Tint_Rgb565 => 16#FFE4#, others => <>));

   function Get_Prefix (Id : U16) return Affix_Effect is
   begin
      if Id = 0 or else Id > Max_Prefixes then
         return Empty_Affix;
      end if;
      return Prefixes (Natural (Id));
   end Get_Prefix;

   function Get_Suffix (Id : U16) return Affix_Effect is
   begin
      if Id = 0 or else Id > Max_Suffixes then
         return Empty_Affix;
      end if;
      return Suffixes (Natural (Id));
   end Get_Suffix;

   function Get_Socket_Bonus (Socket_Id : U8; Is_Weapon : Boolean) return Affix_Effect is
      Res : Affix_Effect;
   begin
      if Socket_Id = 0 or else Socket_Id > Max_Sockets then
         return Empty_Affix;
      end if;
      Res := Sockets (Natural (Socket_Id));
      if Is_Weapon and then Socket_Id = 1 then
         Res.Crushing_Blow_Pct := 6;
      end if;
      return Res;
   end Get_Socket_Bonus;

   function Match_Oathword
     (S1, S2, S3, S4 : U8;
      Socket_Count   : U8;
      Target_Mask    : U8) return U8
   is
   begin
      if Socket_Count not in 2 .. 4 or else S1 = 0 or else S2 = 0
        or else (Socket_Count >= 3 and then S3 = 0)
        or else (Socket_Count = 4 and then S4 = 0)
      then
         return 0;
      end if;
      for I in Oathwords'Range loop
         declare
            O : constant Oathword_Def := Oathwords (I);
         begin
            if (O.Target_Mask and Target_Mask) /= 0 and then O.Req_Len = Socket_Count
              and then O.Rune1 = S1 and then O.Rune2 = S2
              and then (Socket_Count < 3 or else O.Rune3 = S3)
              and then (Socket_Count < 4 or else O.Rune4 = S4)
            then
               return O.Oath_Id;
            end if;
         end;
      end loop;
      return 0;
   end Match_Oathword;

   function Get_Oathword (Oath_Id : U8) return Oathword_Def is
   begin
      if Oath_Id = 0 or else Oath_Id > Max_Oathwords then
         return Empty_Oathword;
      end if;
      return Oathwords (Natural (Oath_Id));
   end Get_Oathword;

   function Get_Charm (Charm_Id : U8) return Charm_Def is
   begin
      if Charm_Id = 0 or else Charm_Id > Max_Charms then
         return Empty_Charm;
      end if;
      return Charms (Natural (Charm_Id));
   end Get_Charm;

   function Rarity_Tint_Rgb565
     (Rarity     : Rarity_Kind;
      Has_Cold   : Boolean;
      Has_Flame  : Boolean;
      Ethereal   : Boolean) return U16
   is
   begin
      if Has_Cold and then not Has_Flame then
         return 16#5E5F#;
      elsif Has_Flame and then not Has_Cold then
         return 16#FA42#;
      elsif Ethereal then
         return 16#BDF7#;
      end if;
      case Rarity is
         when Rarity_Normal   => return 16#FFFF#;
         when Rarity_Magic    => return 16#6B5F#;
         when Rarity_Rare     => return 16#FFE4#;
         when Rarity_Set      => return 16#3F88#;
         when Rarity_Unique   => return 16#FD20#;
         when Rarity_Crafted  => return 16#FBE0#;
         when Rarity_Oathword => return 16#791F#;
      end case;
   end Rarity_Tint_Rgb565;

   procedure Get_Prefix_Name (Id : U16; Lang : Lang_Kind; Out_Name : out BStr) is
   begin
      case Lang is
         when Lang_EN =>
            case Id is
               when 1     => Out_Name := Make_BStr ("Quickened");
               when 2     => Out_Name := Make_BStr ("Fleet");
               when 3     => Out_Name := Make_BStr ("Steadfast");
               when 4     => Out_Name := Make_BStr ("Featherlight");
               when 5     => Out_Name := Make_BStr ("Weightless");
               when 6     => Out_Name := Make_BStr ("Glacial");
               when 7     => Out_Name := Make_BStr ("Emberforged");
               when 8     => Out_Name := Make_BStr ("Chromatic");
               when 9     => Out_Name := Make_BStr ("Crushing");
               when 10    => Out_Name := Make_BStr ("Deft");
               when 11    => Out_Name := Make_BStr ("Bloodthirsty");
               when 12    => Out_Name := Make_BStr ("Mana-Drinking");
               when 13    => Out_Name := Make_BStr ("Duelist's");
               when 14    => Out_Name := Make_BStr ("Vampiric");
               when 15    => Out_Name := Make_BStr ("Archmage's");
               when 16    => Out_Name := Make_BStr ("Shadowstep");
               when others => Out_Name := Make_BStr ("Veteran's");
            end case;
         when Lang_DE =>
            case Id is
               when 1     => Out_Name := Make_BStr ("Flinker");
               when 2     => Out_Name := Make_BStr ("Rascher");
               when 3     => Out_Name := Make_BStr ("Standhafter");
               when 4     => Out_Name := Make_BStr ("Federleichter");
               when 5     => Out_Name := Make_BStr ("Schwereloser");
               when 6     => Out_Name := Make_BStr ("Eisiger");
               when 7     => Out_Name := Make_BStr ("Glutgeschmiedeter");
               when 8     => Out_Name := Make_BStr ("Prismatischer");
               when 9     => Out_Name := Make_BStr ("Zerschmetternder");
               when 10    => Out_Name := Make_BStr ("Geschickter");
               when 11    => Out_Name := Make_BStr ("Blutdürstiger");
               when 12    => Out_Name := Make_BStr ("Manazehrender");
               when 13    => Out_Name := Make_BStr ("Duellanten-");
               when 14    => Out_Name := Make_BStr ("Vampirischer");
               when 15    => Out_Name := Make_BStr ("Erzmagier-");
               when 16    => Out_Name := Make_BStr ("Schattenschritt-");
               when others => Out_Name := Make_BStr ("Veteranen-");
            end case;
      end case;
   end Get_Prefix_Name;

   procedure Get_Suffix_Name (Id : U16; Lang : Lang_Kind; Out_Name : out BStr) is
   begin
      case Lang is
         when Lang_EN =>
            case Id is
               when 1      => Out_Name := Make_BStr ("of Alacrity");
               when 2      => Out_Name := Make_BStr ("of Balance");
               when 3      => Out_Name := Make_BStr ("of Ease");
               when 4      => Out_Name := Make_BStr ("of Warding");
               when 5      => Out_Name := Make_BStr ("of Frost");
               when 6      => Out_Name := Make_BStr ("of Embers");
               when 7      => Out_Name := Make_BStr ("of the Prism");
               when 8      => Out_Name := Make_BStr ("of the Leech");
               when 9      => Out_Name := Make_BStr ("of Sundering");
               when 10     => Out_Name := Make_BStr ("of Mana Siphoning");
               when 11     => Out_Name := Make_BStr ("of Casting");
               when 12     => Out_Name := Make_BStr ("of Quickcasting");
               when 13     => Out_Name := Make_BStr ("of Mending");
               when 14     => Out_Name := Make_BStr ("of Precision");
               when 15     => Out_Name := Make_BStr ("of Shadows");
               when 16     => Out_Name := Make_BStr ("of Vigilance");
               when others => Out_Name := Make_BStr ("of Avalon");
            end case;
         when Lang_DE =>
            case Id is
               when 1      => Out_Name := Make_BStr ("der Schnelligkeit");
               when 2      => Out_Name := Make_BStr ("des Gleichgewichts");
               when 3      => Out_Name := Make_BStr ("der Leichtigkeit");
               when 4      => Out_Name := Make_BStr ("der Wehr");
               when 5      => Out_Name := Make_BStr ("des Frostes");
               when 6      => Out_Name := Make_BStr ("der Glut");
               when 7      => Out_Name := Make_BStr ("des Prismas");
               when 8      => Out_Name := Make_BStr ("des Lebensraubs");
               when 9      => Out_Name := Make_BStr ("der Verwüstung");
               when 10     => Out_Name := Make_BStr ("des Manaraubs");
               when 11     => Out_Name := Make_BStr ("der Zauberkunst");
               when 12     => Out_Name := Make_BStr ("des Schnellzaubers");
               when 13     => Out_Name := Make_BStr ("der Genesung");
               when 14     => Out_Name := Make_BStr ("der Präzision");
               when 15     => Out_Name := Make_BStr ("der Schatten");
               when 16     => Out_Name := Make_BStr ("der Wachsamkeit");
               when others => Out_Name := Make_BStr ("von Avalon");
            end case;
      end case;
   end Get_Suffix_Name;

   procedure Get_Socket_Name (Socket_Id : U8; Lang : Lang_Kind; Out_Name : out BStr) is
   begin
      case Socket_Id is
         when 1  => Out_Name := Make_BStr (if Lang = Lang_DE then "Thal-Rune" else "Thal Rune");
         when 2  => Out_Name := Make_BStr (if Lang = Lang_DE then "Ral-Rune" else "Ral Rune");
         when 3  => Out_Name := Make_BStr (if Lang = Lang_DE then "Tir-Rune" else "Tir Rune");
         when 4  => Out_Name := Make_BStr (if Lang = Lang_DE then "El-Rune" else "El Rune");
         when 5  => Out_Name := Make_BStr (if Lang = Lang_DE then "Nef-Rune" else "Nef Rune");
         when 6  => Out_Name := Make_BStr (if Lang = Lang_DE then "Sol-Rune" else "Sol Rune");
         when 7  => Out_Name := Make_BStr (if Lang = Lang_DE then "Ort-Rune" else "Ort Rune");
         when 8  => Out_Name := Make_BStr (if Lang = Lang_DE then "Eth-Rune" else "Eth Rune");
         when 9  => Out_Name := Make_BStr (if Lang = Lang_DE then "Shael-Rune" else "Shael Rune");
         when 10 => Out_Name := Make_BStr (if Lang = Lang_DE then "Dol-Rune" else "Dol Rune");
         when 11 => Out_Name := Make_BStr (if Lang = Lang_DE then "Hel-Rune" else "Hel Rune");
         when 12 => Out_Name := Make_BStr (if Lang = Lang_DE then "Io-Rune" else "Io Rune");
         when 13 => Out_Name := Make_BStr (if Lang = Lang_DE then "Lum-Rune" else "Lum Rune");
         when 14 => Out_Name := Make_BStr (if Lang = Lang_DE then "Ko-Rune" else "Ko Rune");
         when 15 => Out_Name := Make_BStr (if Lang = Lang_DE then "Fal-Rune" else "Fal Rune");
         when 16 => Out_Name := Make_BStr (if Lang = Lang_DE then "Jah-Rune" else "Jah Rune");
         when 17 => Out_Name := Make_BStr (if Lang = Lang_DE then "Rubin" else "Ruby");
         when 18 => Out_Name := Make_BStr (if Lang = Lang_DE then "Glutstein" else "Ember");
         when 19 => Out_Name := Make_BStr (if Lang = Lang_DE then "Saphir" else "Sapphire");
         when 20 => Out_Name := Make_BStr (if Lang = Lang_DE then "Smaragd" else "Emerald");
         when 21 => Out_Name := Make_BStr (if Lang = Lang_DE then "Topas" else "Topaz");
         when 22 => Out_Name := Make_BStr ("Amethyst");
         when 23 => Out_Name := Make_BStr ("Onyx");
         when 24 => Out_Name := Make_BStr (if Lang = Lang_DE then "Diamant" else "Diamond");
         when 25 .. U8'Last =>
            Out_Name := Make_BStr (if Lang = Lang_DE then "Eurale-Edelstein" else "Eurale Gem");
         when others => Out_Name := Make_BStr (if Lang = Lang_DE then "Thance-Rune" else "Thance Rune");
      end case;
   end Get_Socket_Name;

   procedure Get_Oathword_Name (Oath_Id : U8; Lang : Lang_Kind; Out_Name : out BStr) is
   begin
      case Lang is
         when Lang_EN =>
            case Oath_Id is
               when 1 => Out_Name := Make_BStr ("Shroud of Mithras-Bane");
               when 2 => Out_Name := Make_BStr ("Emberwall");
               when 3 => Out_Name := Make_BStr ("Voice of Frost");
               when 4 => Out_Name := Make_BStr ("Keeper's Rhyme Ward");
               when 5 => Out_Name := Make_BStr ("Bloodsteel");
               when 6 => Out_Name := Make_BStr ("Starlight Edge");
               when 7 => Out_Name := Make_BStr ("Citadel Bastion");
               when 8 => Out_Name := Make_BStr ("Voidpiercer");
               when others => Out_Name := Make_BStr ("Unknown Oathword");
            end case;
         when Lang_DE =>
            case Oath_Id is
               when 1 => Out_Name := Make_BStr ("Schattenmantel (Eidwort)");
               when 2 => Out_Name := Make_BStr ("Flammendorn");
               when 3 => Out_Name := Make_BStr ("Stimme des Frostes");
               when 4 => Out_Name := Make_BStr ("Reim des Wächters");
               when 5 => Out_Name := Make_BStr ("Blutstahl");
               when 6 => Out_Name := Make_BStr ("Sternenlicht-Klinge");
               when 7 => Out_Name := Make_BStr ("Zitadellen-Wall");
               when 8 => Out_Name := Make_BStr ("Leerensucher");
               when others => Out_Name := Make_BStr ("Unbekanntes Eidwort");
            end case;
      end case;
   end Get_Oathword_Name;

   procedure Get_Charm_Name (Charm_Id : U8; Lang : Lang_Kind; Out_Name : out BStr) is
   begin
      if Charm_Id <= 4 then
         Out_Name := Make_BStr (if Lang = Lang_DE then "Siegelring (1x1)" else "Signet (1x1)");
      elsif Charm_Id <= 8 then
         Out_Name := Make_BStr (if Lang = Lang_DE then "Reliquie (1x2)" else "Relic (1x2)");
      else
         Out_Name := Make_BStr (if Lang = Lang_DE then "Kriegsstandarte (1x3)" else "War-Standard (1x3)");
      end if;
   end Get_Charm_Name;

   procedure Get_Rarity_Label
     (Rarity   : Rarity_Kind;
      Ethereal : Boolean;
      Lang     : Lang_Kind;
      Out_Name : out BStr)
   is
   begin
      if Ethereal then
         Out_Name := Make_BStr (if Lang = Lang_DE then "Schlachterprobt (Ätherisch)" else "Battle-Worn (Ethereal)");
         return;
      end if;
      case Lang is
         when Lang_EN =>
            case Rarity is
               when Rarity_Normal   => Out_Name := Make_BStr ("Normal");
               when Rarity_Magic    => Out_Name := Make_BStr ("Magic");
               when Rarity_Rare     => Out_Name := Make_BStr ("Rare");
               when Rarity_Set      => Out_Name := Make_BStr ("Set Item");
               when Rarity_Unique   => Out_Name := Make_BStr ("Unique");
               when Rarity_Crafted  => Out_Name := Make_BStr ("Alchemical Crafted");
               when Rarity_Oathword => Out_Name := Make_BStr ("Thance Oathword");
            end case;
         when Lang_DE =>
            case Rarity is
               when Rarity_Normal   => Out_Name := Make_BStr ("Normal");
               when Rarity_Magic    => Out_Name := Make_BStr ("Magisch");
               when Rarity_Rare     => Out_Name := Make_BStr ("Selten");
               when Rarity_Set      => Out_Name := Make_BStr ("Set-Gegenstand");
               when Rarity_Unique   => Out_Name := Make_BStr ("Einzigartig");
               when Rarity_Crafted  => Out_Name := Make_BStr ("Alchemisch Geschmiedet");
               when Rarity_Oathword => Out_Name := Make_BStr ("Thance-Eidwort");
            end case;
      end case;
   end Get_Rarity_Label;

end SoA.Affixes;

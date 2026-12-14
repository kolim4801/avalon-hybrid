with SoA.Types; use SoA.Types;

package SoA.Affixes is
   pragma Pure;

   Max_Prefixes  : constant := 16;
   Max_Suffixes  : constant := 16;
   Max_Sockets   : constant := 24; -- 1..16 Ancient Thance Runes, 17..24 Eurale Gems
   Max_Oathwords : constant := 8;
   Max_Charms    : constant := 12;

   type Affix_Effect is record
      Stat_Idx          : Stat_Index := 0;
      Stat_Delta        : I16 := 0;
      Dmg_Elem_Cold     : I16 := 0;
      Dmg_Elem_Heat     : I16 := 0;
      All_Res_Pct       : I16 := 0;
      Life_Leech_Pct    : I16 := 0;
      Mana_Leech_Pct    : I16 := 0;
      Crushing_Blow_Pct : I16 := 0;
      Spell_Ranks       : I16 := 0;
      CTC_Frost_Pct     : U8  := 0;
      CTC_Flame_Pct     : U8  := 0;
      Tint_Rgb565       : U16 := 16#FFFF#;
   end record;

   type Oathword_Def is record
      Oath_Id            : U8 := 0;
      Target_Mask        : U8 := 0; -- 1=Weapon, 2=Armor, 4=Shield
      Req_Len            : U8 := 0;
      Rune1              : U8 := 0;
      Rune2              : U8 := 0;
      Rune3              : U8 := 0;
      Rune4              : U8 := 0;
      Min_Level_Restr    : I16 := 0;
      Attack_Rec_Delta   : I16 := 0;
      Hit_Rec_Delta      : I16 := 0;
      Recharge_Delta     : I16 := 0;
      Stealth_Delta      : I16 := 0;
      All_Res_Pct        : I16 := 0;
      Crushing_Blow_Pct  : I16 := 0;
      Life_Leech_Pct     : I16 := 0;
      Mana_Leech_Pct     : I16 := 0;
      Spell_Ranks        : I16 := 0;
      CTC_Frost_Pct      : U8  := 0;
      Grants_Shadow      : Boolean := False;
      Grants_Flame_Thorns: Boolean := False;
      Tint_Rgb565        : U16 := 16#FFFF#;
   end record;

   type Charm_Def is record
      Charm_Id       : U8 := 0;
      Width          : U8 := 1;
      Height         : U8 := 1;
      Stat_Idx       : Stat_Index := 0;
      Stat_Delta     : I16 := 0;
      All_Res_Pct    : I16 := 0;
      Combat_Mastery : I16 := 0;
      Tint_Rgb565    : U16 := 16#FFFF#;
   end record;

   function Get_Prefix (Id : U16) return Affix_Effect;
   function Get_Suffix (Id : U16) return Affix_Effect;
   function Get_Socket_Bonus (Socket_Id : U8; Is_Weapon : Boolean) return Affix_Effect;
   function Match_Oathword
     (S1, S2, S3, S4 : U8;
      Socket_Count   : U8;
      Target_Mask    : U8) return U8;
   function Get_Oathword (Oath_Id : U8) return Oathword_Def;
   function Get_Charm (Charm_Id : U8) return Charm_Def;
   function Rarity_Tint_Rgb565
     (Rarity     : Rarity_Kind;
      Has_Cold   : Boolean;
      Has_Flame  : Boolean;
      Ethereal   : Boolean) return U16;

   procedure Get_Prefix_Name (Id : U16; Lang : Lang_Kind; Out_Name : out BStr);
   procedure Get_Suffix_Name (Id : U16; Lang : Lang_Kind; Out_Name : out BStr);
   procedure Get_Socket_Name (Socket_Id : U8; Lang : Lang_Kind; Out_Name : out BStr);
   procedure Get_Oathword_Name (Oath_Id : U8; Lang : Lang_Kind; Out_Name : out BStr);
   procedure Get_Charm_Name (Charm_Id : U8; Lang : Lang_Kind; Out_Name : out BStr);
   procedure Get_Rarity_Label (Rarity : Rarity_Kind; Ethereal : Boolean; Lang : Lang_Kind; Out_Name : out BStr);

end SoA.Affixes;

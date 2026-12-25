with SoA.Types; use SoA.Types;

package SoA.Spells is
   pragma Preelaborate;

   Max_Spells : constant := 30;

   type Spell_Kind is
     (Spell_Projectile, Spell_Multi_Projectile, Spell_AoE,
      Spell_Self_Heal, Spell_Party_Heal, Spell_Buff_Resist,
      Spell_Buff_Stealth, Spell_Buff_Deflect, Spell_CC_Hold, Spell_CC_Forget,
      Spell_Drain_Mana, Spell_Summon, Spell_Knockback, Spell_Death);

   --  All classic heroes use this mask. Bit N corresponds to spell N + 1.
   Starter_Spells_Mask : constant U32 := 16#0000_0037#;

   type Spell_Def is record
      Id               : U8;
      Glyph_Idx        : U8;
      Mana_Cost        : U8;
      Cooldown_Ticks   : U16;
      Tp_Learn_Cost    : U8;
      Min_Mysticism    : U8;
      Kind             : Spell_Kind;
      Dmg_Ch           : U8;
      Sec_Dmg_Ch       : U8;
      Base_Power       : I16;
      Duration_Ticks   : U16;
      Buff_Slot        : U8;
      Projectile_Count : U8;
      Name_EN, Name_DE : BStr;
      Info_EN, Info_DE : BStr;
   end record;

   function Get_Spell (Id : U8) return Spell_Def;
   function Is_Learned (Mask : U32; Id : U8) return Boolean;
   function Learn_Spell (Mask : U32; Id : U8) return U32;
   function Spell_Id_From_Title (Title_Text : String) return U8;
end SoA.Spells;

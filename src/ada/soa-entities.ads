with SoA.Types; use SoA.Types;

package SoA.Entities is
   pragma Preelaborate;

   Max_Entities : constant := 512;

   type Entity_Kind is
     (Kind_None, Kind_Player, Kind_Companion, Kind_Enemy,
      Kind_Npc, Kind_Chest, Kind_Item, Kind_Projectile);

   type Champion_Mod is
     (Champ_None, Champ_Extra_Fast, Champ_Mana_Burn,
      Champ_Cursed_Hex, Champ_Totem_Shielded, Champ_Sniper);

   type Entity_Equip_Arr is array (Equip_Slot) of U16;

   type Entity_Record is record
      Active              : Boolean := False;
      Kind                : Entity_Kind := Kind_None;
      Gen                 : U16 := 1;
      X_Px                : I32 := 0;
      Y_Px                : I32 := 0;
      Target_X            : I32 := 0;
      Target_Y            : I32 := 0;
      Facing              : U8 := 5;
      Action              : U8 := 0;
      Pox_Asset_Id        : U32 := Invalid_Asset_Id;
      Frame_Idx           : U16 := 0;
      Anim_Tick           : U16 := 0;
      Hp                  : I32 := 20;
      Max_Hp              : I32 := 20;
      Mana                : I32 := 10;
      Max_Mana            : I32 := 10;
      Recovery_Ticks      : I32 := 0;
      Cast_Cooldown_Ticks : I32 := 0;
      Alert_Cone_Ticks    : U16 := 0;
      CC_Count            : U8 := 0;
      CC_Ticks            : U16 := 0;
      Alliance            : U16 := 0;
      Cnv_Id              : U16 := Invalid_Idx_U16;
      Name_Str_Id         : U32 := 0;
      Doctrine            : Companion_Doctrine := Hold_And_Ambush;
      Stealth_Sync_Hold   : Boolean := False;
      Is_Champion         : Boolean := False;
      Is_Unique_Boss      : Boolean := False;
      Champ_Trait         : Champion_Mod := Champ_None;
      Tint_Rgb565         : U16 := 16#FFFF#;
      Base_Stats          : Stat_Mod_Array := (others => 0);
      Equip_Items         : Entity_Equip_Arr := (others => Invalid_Idx_U16);
      Queued_Order_Valid  : Boolean := False;
      Queued_Order_X      : I32 := 0;
      Queued_Order_Y      : I32 := 0;
      Buffered_Input      : U32 := 0;
      Weapon_Swapped      : Boolean := False;
      Sub_X               : I16 := 0;
      Sub_Y               : I16 := 0;
   end record;
   pragma Compile_Time_Error
     (Entity_Record'Size > 256 * 8, "Entity_Record exceeds 256 bytes");

   procedure Reset_Entities;
   procedure Alloc_Entity (Kind : Entity_Kind; Out_Handle : out Entity_Handle; Ok : out Boolean);
   procedure Free_Entity (H : Entity_Handle);
   function Is_Valid (H : Entity_Handle) return Boolean;
   procedure Get_Entity (H : Entity_Handle; Out_Rec : out Entity_Record; Ok : out Boolean);
   procedure Set_Entity (H : Entity_Handle; Rec : Entity_Record; Ok : out Boolean);
   function Active_Count return U16;
   function Slot_Is_Valid (Slot : U16) return Boolean;
   function Slot_Handle (Slot : U16) return Entity_Handle;

end SoA.Entities;

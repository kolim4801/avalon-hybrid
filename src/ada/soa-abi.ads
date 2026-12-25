with System;
with Interfaces; use Interfaces;
with SoA.Types; use SoA.Types;

package SoA.ABI is
   pragma Preelaborate;

   Boot_Config_Magic : constant U32 := 16#534F_4142#; -- "SOAB"
   Pak_Version_1     : constant U32 := 1;
   Pox_Magic         : constant U32 := 16#3158_4F50#; -- "POX1"
   Lvl_Magic         : constant U32 := 16#314C_564C#; -- "LVL1"
   Pak_Flag_Bilingual : constant U32 := 1;
   Pak_Flag_Mega      : constant U32 := 2;
   Lvl_Flag_Has_Diag_Tiles : constant U16 := 1;
   Lvl_Flag_Mask16         : constant U16 := 2;
   Pox_Flag_Xrayable       : constant U32 := 2;
   Prop_Flag_Xrayable      : constant U16 := 1;
   Prop_Flag_Door          : constant U16 := 2;
   Prop_Flag_Door_Open     : constant U16 := 4;

   --  SoaInputFlags bits
   In_Mouse_L      : constant U32 := 2 ** 0;
   In_Mouse_R      : constant U32 := 2 ** 1;
   In_Pause        : constant U32 := 2 ** 2;
   In_Combat       : constant U32 := 2 ** 3;
   In_Inventory    : constant U32 := 2 ** 4;
   In_Lang_Toggle  : constant U32 := 2 ** 5;
   In_Char_Sheet   : constant U32 := 2 ** 6;
   In_Journal      : constant U32 := 2 ** 7;
   In_Save         : constant U32 := 2 ** 8;
   In_Load         : constant U32 := 2 ** 9;
   In_Interact     : constant U32 := 2 ** 10;
   In_Cast         : constant U32 := 2 ** 11;
   In_Class_Switch : constant U32 := 2 ** 12;
   In_Choice_1     : constant U32 := 2 ** 13;
   In_Choice_2     : constant U32 := 2 ** 14;
   In_Choice_3     : constant U32 := 2 ** 15;
   In_Choice_4     : constant U32 := 2 ** 16;
   In_Weapon_Swap  : constant U32 := 2 ** 17;
   In_Reliquary    : constant U32 := 2 ** 18;
   In_Crucible     : constant U32 := 2 ** 19;
   In_Vault        : constant U32 := 2 ** 20;
   In_Doctrine     : constant U32 := 2 ** 21;
   In_Stealth_Sync : constant U32 := 2 ** 22;
   In_Skill_1      : constant U32 := 2 ** 23;
   In_Skill_2      : constant U32 := 2 ** 24;
   In_Skill_3      : constant U32 := 2 ** 25;
   In_Skill_4      : constant U32 := 2 ** 26;
   In_Gamble       : constant U32 := 2 ** 27;
   In_Mods_Menu    : constant U32 := 2 ** 28;
   In_Endgame      : constant U32 := 2 ** 29;
   In_Confirm      : constant U32 := 2 ** 30;
   In_Escape       : constant U32 := 2 ** 31;

   --  SoaBlendMode values
   Blend_Opaque   : constant U8 := 0;
   Blend_Shadow50 : constant U8 := 1;
   Blend_Additive : constant U8 := 2;
   Blend_UI_Rect  : constant U8 := 3;
   Blend_UI_Glyph : constant U8 := 4;

   --  SoaBootConfig flags
   Boot_Ruleset_ARPG_D2  : constant U16 := 1;
   Boot_Difficulty_Shift : constant Natural := 1;
   Boot_Difficulty_Mask  : constant U16 := 6;

   type Byte_Array_3840 is array (1 .. 3840) of U8 with Convention => C;
   type Byte_Array_8    is array (1 .. 8)    of U8 with Convention => C;
   type Byte_Array_32   is array (1 .. 32)   of U8 with Convention => C;
   type Byte_Array_128  is array (1 .. 128)  of U8 with Convention => C;
   type U32_Array_17    is array (0 .. 16)   of U32 with Convention => C;
   type U16_Array_8     is array (0 .. 7)    of U16 with Convention => C;
   type I16_Array_11    is array (0 .. 10)   of I16 with Convention => C;
   type I16_Array_17    is array (0 .. 16)   of I16 with Convention => C;

   type SoA_Input_State is record
      Mouse_X           : I32;
      Mouse_Y           : I32;
      Buttons_Mask      : U32;
      Pressed_Edge_Mask : U32;
      Tick_Dt_Ms        : U32;
   end record with Convention => C, Size => 160;
   pragma Compile_Time_Error (SoA_Input_State'Size /= 160, "SoA_Input_State must be 20B");

   type SoA_Draw_Cmd is record
      Pox_Asset_Id : U32;
      Frame_Idx    : U16;
      Light_Rgb565 : U16;
      Screen_X     : I16;
      Screen_Y     : I16;
      Blend_Mode   : U8;
      Layer_Z      : U8;
      Reserved     : U16;
   end record with Convention => C, Size => 128;
   pragma Compile_Time_Error (SoA_Draw_Cmd'Size /= 128, "SoA_Draw_Cmd must be 16B");

   type SoA_Audio_Cmd is record
      Sfx_Asset_Id : U32;
      Volume       : U8;
      Pan          : I8;
      Flags        : U8;
      Reserved     : U8;
   end record with Convention => C, Size => 64;
   pragma Compile_Time_Error (SoA_Audio_Cmd'Size /= 64, "SoA_Audio_Cmd must be 8B");

   type SoA_Boot_Config is record
      Magic           : U32;
      Initial_Lang    : U8;
      Initial_Chapter : U8;
      Flags           : U16;
      Start_Map_Hash  : U32;
      Reserved        : U32;
   end record with Convention => C, Size => 128;
   pragma Compile_Time_Error (SoA_Boot_Config'Size /= 128, "SoA_Boot_Config must be 16B");

   type SoA_Shared_Context is record
      Pak_Base              : System.Address;
      Pak_Size              : U64;
      Static_Arena          : System.Address;
      Static_Cap            : U64;
      Save_Slab             : System.Address;
      Save_Cap              : U64;
      Level_Arena           : System.Address;
      Level_Cap             : U64;
      World_Draw_Queue      : System.Address;
      World_Draw_Cap        : U32;
      World_Draw_Count      : U32;
      Hud_Draw_Queue        : System.Address;
      Hud_Draw_Cap          : U32;
      Hud_Draw_Count        : U32;
      Audio_Queue           : System.Address;
      Audio_Cap             : U32;
      Audio_Count           : U32;
      Cursor_Pox_Asset_Id   : U32;
      Cursor_Frame_Idx      : U16;
      Hud_Dirty_Gen         : U16;
      Prefetch_Map_Asset_Id : U32;
      World_Idle_Can_Sleep  : C_Bool;
   end record with Convention => C, Size => 1024, Object_Size => 1024;
   pragma Compile_Time_Error
     (Standard'Address_Size /= 64 or else SoA_Shared_Context'Object_Size /= 1024,
      "SoA_Shared_Context requires 64-bit addresses and a 128B layout");

   type Pak_Header is record
      Magic              : Byte_Array_8;
      Version            : U32;
      Flags              : U32;
      Total_Size         : U64;
      Payload_Sha256     : Byte_Array_32;
      Chapter_Count      : U32;
      Mod_Count          : U32;
      Asset_Dir_Off      : U64;
      Asset_Dir_Count    : U32;
      Pad0               : U32;
      String_Table_Off   : U64;
      String_Table_Count : U32;
      Pad1               : U32;
      String_Pool_Off    : U64;
      String_Pool_Size   : U64;
      Items_Off          : U64;
      Items_Count        : U32;
      Pad2               : U32;
      Titles_Off         : U64;
      Titles_Count       : U32;
      Pad3               : U32;
      Xref_Off           : U64;
      Xref_Count         : U32;
      Pad4               : U32;
      Maps_Off           : U64;
      Maps_Count         : U32;
      Pad5               : U32;
      Cnv_Index_Off      : U64;
      Cnv_Index_Count    : U32;
      Pad6               : U32;
      Quests_Off         : U64;
      Quests_Count       : U32;
      Pad7               : U32;
      Symbols_Off        : U64;
      Symbols_Count      : U32;
      Pad8               : U32;
      Mods_Off           : U64;
      Mod_Count_Tbl      : U32;
      Pad9               : U32;
      Bridges_Off        : U64;
      Bridges_Count      : U32;
      Pad10              : U32;
      Reserved           : Byte_Array_3840;
   end record with Convention => C, Size => 4096 * 8;
   pragma Compile_Time_Error (Pak_Header'Size /= 4096 * 8, "Pak_Header must be 4096B");

   type Pak_Asset_Entry is record
      Asset_Id    : U32;
      Name_Str_Id : U32;
      Name_Hash   : U64;
      Offset      : U64;
      Size        : U32;
      Kind        : U16;
      Flags       : U16;
      Cluster_Id  : U32;
      Reserved    : U32;
   end record with Convention => C, Size => 320;
   pragma Compile_Time_Error (Pak_Asset_Entry'Size /= 320, "Pak_Asset_Entry must be 40B");

   type Pak_String_Entry is record
      En_Off : U32;
      En_Len : U32;
      De_Off : U32;
      De_Len : U32;
   end record with Convention => C, Size => 128;
   pragma Compile_Time_Error (Pak_String_Entry'Size /= 128, "Pak_String_Entry must be 16B");

   type Pox_Header is record
      Magic            : U32;
      Kind             : U8;
      Blend_Mode       : U8;
      Alpha            : U8;
      Shadow_Mode      : U8;
      Flags            : U32;
      Frame_Count      : U16;
      Image_Width      : U16;
      Image_Height     : U16;
      Collision_Radius : U16;
      Collision_Offset : U16;
      Collision_Height : U16;
      Frame_Multiplier : U16;
      Trigger_Attack   : U16;
      Trigger_Bow      : U16;
      Trigger_Cast     : U16;
      Game_Image_Frame : U16;
      Reserved16       : U16;
      Speed_Q8         : U32;
      Run_Speed_Q8     : U32;
      Action_Lut_Off   : U32;
      Frames_Off       : U32;
      Naked_Asset_Id   : U32;
      Head_Asset_Id    : U32;
      Layer_Equip_Ids  : U32_Array_17;
      Back_Layer_Mask  : Byte_Array_128;
   end record with Convention => C, Size => 2048;
   pragma Compile_Time_Error (Pox_Header'Size /= 2048, "Pox_Header must be 256B");

   type Pox_Anim_Seq is record
      Start_Idx   : U16;
      Frame_Count : U16;
      Tag         : U8;
      Multiplier  : U8;
      Reserved    : U16;
   end record with Convention => C, Size => 64;
   pragma Compile_Time_Error (Pox_Anim_Seq'Size /= 64, "Pox_Anim_Seq must be 8B");

   type Item_Record is record
      Item_Id           : U16;
      Origin_Mod_Id     : U16;
      Orig_Item_Id      : U16;
      Item_Type         : U16;
      Inv_W             : U16;
      Inv_H             : U16;
      Value             : U16;
      Weight            : U16;
      Two_Handed        : U16;
      Range_Px          : U16;
      Min_Str           : U16;
      Min_Coord         : U16;
      Max_Restr         : U16;
      Part_Xref_Id      : U16;
      Name_Str_Id       : U32;
      Desc_Str_Id       : U32;
      Inv_Pox_Asset_Id  : U32;
      Slots_Mask        : U32;
      Snd_Attack_Id     : U32;
      Snd_Other_Id      : U32;
      Snd_Metal_Id      : U32;
      Dmg_Min           : I16_Array_11;
      Dmg_Max           : I16_Array_11;
      Res_Inv           : I16_Array_11;
      Res_Pct           : I16_Array_11;
      Stat_Mods         : I16_Array_17;
      Flags             : U16;
      Pad0              : U16;
      Pad1              : U16;
      Key_Hash          : U64;
   end record with Convention => C, Size => 192 * 8;
   pragma Compile_Time_Error (Item_Record'Size /= 192 * 8, "Item_Record must be 192B");

   type Title_Record is record
      Title_Id      : U16;
      Visible       : U16;
      Origin_Mod_Id : U16;
      Orig_Title_Id : U16;
      Name_Str_Id   : U32;
      Flags         : U32;
      Stat_Mods     : I16_Array_17;
      Pad0          : U16;
      Pad1          : U16;
      Pad2          : U16;
      Key_Hash      : U64;
   end record with Convention => C, Size => 64 * 8;
   pragma Compile_Time_Error (Title_Record'Size /= 64 * 8, "Title_Record must be 64B");

   Op_Set_Prop         : constant U8 := 39;
   Op_Set_Pos          : constant U8 := 40;
   Op_Make_Enemy       : constant U8 := 41;
   Op_Save_Game        : constant U8 := 42;
   Op_Do_Action        : constant U8 := 43;
   Op_Set_Max_Party    : constant U8 := 44;
   Op_Set_Death_Screen : constant U8 := 45;
   Op_Fade_Black       : constant U8 := 46;
   Op_Spawn            : constant U8 := 47;

   type Cnv_Instr is record
      Op       : U8;
      Arg_Type : U8;
      Arg_Val  : U16;
   end record with Convention => C, Size => 32;
   pragma Compile_Time_Error (Cnv_Instr'Size /= 32, "Cnv_Instr must be 4B");

   type Pak_Cnv_Node is record
      Name_Hash           : U32;
      Say_Str_Id          : U32;
      Rsp_Default_Str_Id  : U32;
      Instr_Start         : U32;
      Instr_Count         : U32;
   end record with Convention => C, Size => 160;
   pragma Compile_Time_Error (Pak_Cnv_Node'Size /= 160, "Pak_Cnv_Node must be 20B");

   type Pak_Cnv_Entry is record
      Cnv_Id         : U32;
      Name_Str_Id    : U32;
      Name_Hash      : U64;
      Bytecode_Off   : U32;
      Bytecode_Count : U32;
      Node_Table_Off : U32;
      Node_Count     : U32;
   end record with Convention => C, Size => 256;
   pragma Compile_Time_Error (Pak_Cnv_Entry'Size /= 256, "Pak_Cnv_Entry must be 32B");

   type Pak_Map_Cluster is record
      Map_Id              : U32;
      Asset_Id            : U32;
      Name_Str_Id         : U32;
      Cluster_Page_Offset : U32;
      Cluster_Byte_Length : U32;
      Lvl_Rel_Off         : U32;
      Lvl_Size            : U32;
      Cnv_Start           : U32;
      Cnv_Count           : U16;
      Chapter_Id          : U16;
      Rig_Override        : U16;
      Mod_Id              : U16;
      Key_Hash            : U64;
   end record with Convention => C, Size => 384;
   pragma Compile_Time_Error (Pak_Map_Cluster'Size /= 384, "Pak_Map_Cluster must be 48B");

   type Lvl_Header is record
      Magic               : U32;
      Width               : U16;
      Height              : U16;
      Tile_Size           : U16;
      Ambient_Rgb565      : U16;
      Ambient_Intensity   : U16;
      Rect_Tile_Count     : U16;
      Prop_Count          : U16;
      Spawn_Count         : U16;
      Trigger_Count       : U16;
      Light_Count         : U16;
      Theme_Audio_Id      : U16;
      Map_Flags           : U16;
      Tile_Assets_Off     : U32;
      Layer0_Off          : U32;
      Layer1_Off          : U32;
      Collision_Off       : U32;
      Los_Off             : U32;
      Props_Off           : U32;
      Spawns_Off          : U32;
      Triggers_Off        : U32;
      Lights_Off          : U32;
   end record with Convention => C, Size => 512;
   pragma Compile_Time_Error (Lvl_Header'Size /= 512, "Lvl_Header must be 64B");

   type Lvl_Spawn is record
      Kind           : U8;
      Mod_Tag        : U8;
      Flags          : U8;
      Facing         : U8;
      X              : I32;
      Y              : I32;
      Z              : I32;
      Asset_Id       : U32;
      Name_Str_Id    : U32;
      Cnv_Id         : U16;
      Hp             : U16;
      Mana           : U16;
      Str            : U16;
      Coord          : U16;
      Const_Val      : U16;
      Myst           : U16;
      Combat         : U16;
      Stealth        : U16;
      Alliance       : U16;
      Equip_Item_Ids : U16_Array_8;
      Loot_Item_Ids  : U16_Array_8;
      Pad0           : U16;
      Pad1           : U16;
   end record with Convention => C, Size => 640;
   pragma Compile_Time_Error (Lvl_Spawn'Size /= 640, "Lvl_Spawn must be 80B");

   type Lvl_Trigger is record
      Tile_X0       : I16;
      Tile_Y0       : I16;
      Tile_X1       : I16;
      Tile_Y1       : I16;
      Kind          : U16;
      Target_Map_Id : U16;
      Dest_Tile_X   : I16;
      Dest_Tile_Y   : I16;
      Req_Title_Id  : U16;
      Set_Title_Id  : U16;
      Script_Off    : U32;
      Script_Count  : U16;
      Flags         : U16;
      Pad           : U32;
   end record with Convention => C, Size => 256;
   pragma Compile_Time_Error (Lvl_Trigger'Size /= 256, "Lvl_Trigger must be 32B");

   type Lvl_Light is record
      X            : I32;
      Y            : I32;
      Z            : I32;
      Color_Rgb565 : U16;
      Radius       : U16;
      Intensity    : U16;
      Pad          : U16;
   end record with Convention => C, Size => 160;
   pragma Compile_Time_Error (Lvl_Light'Size /= 160, "Lvl_Light must be 20B");

   type Pak_Mod_Entry is record
      Mod_Id      : U32;
      Name_Str_Id : U32;
      Mod_Hash    : U64;
      Version     : U32;
      Flags       : U32;
   end record with Convention => C, Size => 192;
   pragma Compile_Time_Error (Pak_Mod_Entry'Size /= 192, "Pak_Mod_Entry must be 24B");

   type Pak_Bridge_Entry is record
      Bridge_Id     : U32;
      Source_Map_Id : U32;
      Target_Map_Id : U32;
      Flags         : U32;
      Key_Hash      : U64;
   end record with Convention => C, Size => 192;
   pragma Compile_Time_Error (Pak_Bridge_Entry'Size /= 192, "Pak_Bridge_Entry must be 24B");

   function Span_In_Bounds (Off, Len, Total : U64) return Boolean;
   function Fnv1a64_CI (S : String) return U64;

   procedure Read_Pak_Header
     (Base   : System.Address;
      Size   : U64;
      Header : out Pak_Header;
      Ok     : out Boolean);

   procedure Read_Item_Record
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Idx     : U32;
      Out_Rec : out Item_Record;
      Ok      : out Boolean);

   procedure Read_Title_Record
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Idx     : U32;
      Out_Rec : out Title_Record;
      Ok      : out Boolean);

   procedure Read_Asset_Entry
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Idx     : U32;
      Out_Ent : out Pak_Asset_Entry;
      Ok      : out Boolean);

   procedure Read_String
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Str_Id  : U32;
      Lang    : Lang_Kind;
      Out_Buf : out String;
      Out_Len : out Natural);

   procedure Read_Map_Cluster
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Idx     : U32;
      Out_Map : out Pak_Map_Cluster;
      Ok      : out Boolean);

   procedure Find_Map_By_Hash
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Hash    : U64;
      Out_Idx : out U32;
      Found   : out Boolean);

   procedure Find_Map_By_Hash32
     (Base    : System.Address;
      Size    : U64;
      Header  : Pak_Header;
      Hash32  : U32;
      Out_Idx : out U32;
      Found   : out Boolean);

   procedure Read_Cnv_Entry
     (Base      : System.Address;
      Size      : U64;
      Header    : Pak_Header;
      Idx       : U32;
      Out_Entry : out Pak_Cnv_Entry;
      Ok        : out Boolean);

   procedure Find_Cnv_By_Name
     (Base      : System.Address;
      Size      : U64;
      Header    : Pak_Header;
      Name      : String;
      Out_Entry : out Pak_Cnv_Entry;
      Found     : out Boolean);

   procedure Read_Cnv_Node
     (Base     : System.Address;
      Size     : U64;
      Entry_R  : Pak_Cnv_Entry;
      Node_Idx : U32;
      Out_Node : out Pak_Cnv_Node;
      Ok       : out Boolean);

   procedure Read_Cnv_Instr
     (Base      : System.Address;
      Size      : U64;
      Entry_R   : Pak_Cnv_Entry;
      Instr_Idx : U32;
      Out_Instr : out Cnv_Instr;
      Ok        : out Boolean);

   procedure Read_Pox_Header
     (Base     : System.Address;
      Size     : U64;
      Header   : Pak_Header;
      Asset_Id : U32;
      Out_Pox  : out Pox_Header;
      Ok       : out Boolean);

   procedure Read_Pox_Anim_Seq
     (Base     : System.Address;
      Size     : U64;
      Header   : Pak_Header;
      Asset_Id : U32;
      Action   : U32;
      Dir      : U32;
      Out_Seq  : out Pox_Anim_Seq;
      Ok       : out Boolean);

   procedure Read_Boot_Config
     (Static_Ptr : System.Address;
      Static_Cap : U64;
      Out_Cfg    : out SoA_Boot_Config;
      Has_Boot   : out Boolean);

end SoA.ABI;

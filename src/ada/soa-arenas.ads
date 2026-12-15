with System;
with SoA.Types; use SoA.Types;

package SoA.Arenas is
   pragma Preelaborate;

   Static_Cap_Min : constant U64 := 2_097_152;
   Save_Cap_Min   : constant U64 := 524_288;
   Level_Cap_Min  : constant U64 := 12_582_912;

   --  Sub-slice offsets inside Static Arena (2.0 MB)
   Vault_Static_Off    : constant U64 := 64;
   World_Static_Off    : constant U64 := 32_768;
   Campaign_Static_Off : constant U64 := 65_536;

   --  Sub-slice offsets inside Level Arena (12.0 MB)
   Level_Entities_Off  : constant U64 := 0;
   Level_Items_Off     : constant U64 := 131_072;
   Level_Map_Off       : constant U64 := 262_144;
   Level_Path_Off      : constant U64 := 2_359_296;
   Level_Fog_Off       : constant U64 := 3_145_728;
   Level_Fog_Cap       : constant U64 := 1_048_576;

   procedure Configure_Arenas
     (Static_Ptr : System.Address;
      Static_Sz  : U64;
      Save_Ptr   : System.Address;
      Save_Sz    : U64;
      Level_Ptr  : System.Address;
      Level_Sz   : U64;
      Ok         : out Boolean);

   procedure Zero_Memory (Dst : System.Address; Bytes : U64);

   procedure Reset_Level_Arena;

   function Static_Addr return System.Address;
   function Save_Addr return System.Address;
   function Level_Addr return System.Address;
   function Vault_Addr return System.Address;
   function Current_Level_Gen return U16;
   function Reset_Count return U32;

   function Arena_Subptr
     (Base        : System.Address;
      Byte_Offset : U64) return System.Address;

end SoA.Arenas;

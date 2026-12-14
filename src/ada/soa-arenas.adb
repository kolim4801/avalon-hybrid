with Interfaces; use Interfaces;
with System.Storage_Elements;

package body SoA.Arenas is
   use System;
   use System.Storage_Elements;

   Arenas_Ready     : Boolean := False;
   Static_Base      : System.Address;
   Save_Base        : System.Address;
   Level_Base       : System.Address;
   Level_Size       : U64 := 0;
   Level_Generation : U16 := 1;
   Reset_Counter    : U32 := 0;

   procedure Configure_Arenas
     (Static_Ptr : System.Address;
      Static_Sz  : U64;
      Save_Ptr   : System.Address;
      Save_Sz    : U64;
      Level_Ptr  : System.Address;
      Level_Sz   : U64;
      Ok         : out Boolean)
   is
   begin
      if Static_Ptr = System.Null_Address
        or else Save_Ptr = System.Null_Address
        or else Level_Ptr = System.Null_Address
        or else Static_Sz < Static_Cap_Min
        or else Save_Sz < Save_Cap_Min
        or else Level_Sz < Level_Cap_Min
      then
         Arenas_Ready := False;
         Ok := False;
         return;
      end if;

      Static_Base      := Static_Ptr;
      Save_Base        := Save_Ptr;
      Level_Base       := Level_Ptr;
      Level_Size       := Level_Sz;
      Level_Generation := 1;
      Reset_Counter    := 0;
      Arenas_Ready     := True;
      Ok := True;
   end Configure_Arenas;

   procedure Zero_Memory (Dst : System.Address; Bytes : U64) is
   begin
      if Dst = System.Null_Address or else Bytes = 0 then
         return;
      end if;
      declare
         Arr : Storage_Array (1 .. Storage_Offset (Bytes))
           with Address => Dst, Import => True;
      begin
         Arr := (others => 0);
      end;
   end Zero_Memory;

   procedure Reset_Level_Arena is
   begin
      if Arenas_Ready and then Level_Base /= System.Null_Address then
         Zero_Memory (Level_Base, U64'Min (Level_Size, 327_680));
         if Level_Generation = U16'Last then
            Level_Generation := 1;
         else
            Level_Generation := Level_Generation + 1;
         end if;
         Reset_Counter := Reset_Counter + 1;
      end if;
   end Reset_Level_Arena;

   function Static_Addr return System.Address is
   begin
      return (if Arenas_Ready then Static_Base else System.Null_Address);
   end Static_Addr;

   function Save_Addr return System.Address is
   begin
      return (if Arenas_Ready then Save_Base else System.Null_Address);
   end Save_Addr;

   function Level_Addr return System.Address is
   begin
      return (if Arenas_Ready then Level_Base else System.Null_Address);
   end Level_Addr;

   function Vault_Addr return System.Address is
   begin
      return (if Arenas_Ready then Arena_Subptr (Static_Base, Vault_Static_Off) else System.Null_Address);
   end Vault_Addr;

   function Current_Level_Gen return U16 is
   begin
      return Level_Generation;
   end Current_Level_Gen;

   function Reset_Count return U32 is
   begin
      return Reset_Counter;
   end Reset_Count;

   function Arena_Subptr
     (Base        : System.Address;
      Byte_Offset : U64) return System.Address
   is
   begin
      if Base = System.Null_Address then
         return System.Null_Address;
      end if;
      return Base + Storage_Offset (Byte_Offset);
   end Arena_Subptr;

end SoA.Arenas;

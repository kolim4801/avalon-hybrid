with Interfaces; use Interfaces;
with System.Storage_Elements;

package body SoA.Arenas is
   use System;
   use System.Storage_Elements;

   Arenas_Ready     : Boolean := False;
   Static_Base      : System.Address;
   Save_Base        : System.Address;
   Level_Base       : System.Address;
   Static_Size      : U64 := 0;
   Save_Size        : U64 := 0;
   Level_Size       : U64 := 0;
   Level_Generation : U16 := 1;
   Reset_Counter    : U32 := 0;

   function Valid_Range
     (Base : Address; Size : U64; Alignment : Integer_Address) return Boolean is
     (Base /= Null_Address
      and then To_Integer (Base) mod Alignment = 0
      and then Size <= U64 (Storage_Offset'Last)
      and then Size <= U64 (Integer_Address'Last - To_Integer (Base)));

   function Overlap (A, B : Address; A_Size, B_Size : U64) return Boolean is
      Left  : constant Integer_Address := To_Integer (A);
      Right : constant Integer_Address := To_Integer (B);
   begin
      return (if Left <= Right then U64 (Right - Left) < A_Size
              else U64 (Left - Right) < B_Size);
   end Overlap;

   function Remaining (Base : Address; Size : U64; Pos : Integer_Address) return U64 is
      Start : constant Integer_Address := To_Integer (Base);
   begin
      return (if Pos >= Start and then U64 (Pos - Start) < Size
              then Size - U64 (Pos - Start) else 0);
   end Remaining;

   function Arena_Available (Ptr : Address) return U64 is
      Pos : constant Integer_Address := To_Integer (Ptr);
   begin
      if not Arenas_Ready or else Ptr = Null_Address then
         return 0;
      end if;
      return U64'Max (Remaining (Static_Base, Static_Size, Pos),
                      U64'Max (Remaining (Save_Base, Save_Size, Pos),
                               Remaining (Level_Base, Level_Size, Pos)));
   end Arena_Available;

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
      if Static_Sz < Static_Cap_Min
        or else Save_Sz < Save_Cap_Min
        or else Level_Sz < Level_Cap_Min
        or else not Valid_Range (Static_Ptr, Static_Sz, U32'Alignment)
        or else not Valid_Range (Save_Ptr, Save_Sz, U64'Alignment)
        or else not Valid_Range (Level_Ptr, Level_Sz, U32'Alignment)
        or else Overlap (Static_Ptr, Save_Ptr, Static_Sz, Save_Sz)
        or else Overlap (Static_Ptr, Level_Ptr, Static_Sz, Level_Sz)
        or else Overlap (Save_Ptr, Level_Ptr, Save_Sz, Level_Sz)
      then
         Arenas_Ready := False;
         Static_Base := Null_Address;
         Save_Base := Null_Address;
         Level_Base := Null_Address;
         Static_Size := 0;
         Save_Size := 0;
         Level_Size := 0;
         Level_Generation := 1;
         Reset_Counter := 0;
         Ok := False;
         return;
      end if;

      Static_Base      := Static_Ptr;
      Save_Base        := Save_Ptr;
      Level_Base       := Level_Ptr;
      Static_Size      := Static_Sz;
      Save_Size        := Save_Sz;
      Level_Size       := Level_Sz;
      Level_Generation := 1;
      Reset_Counter    := 0;
      Arenas_Ready     := True;
      Ok := True;
   end Configure_Arenas;

   procedure Zero_Memory (Dst : System.Address; Bytes : U64) is
   begin
      if Bytes = 0 or else Bytes > Arena_Available (Dst) then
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
         --  Level_Arena is a demand-paged anonymous mmap slab under the
         --  < 24 MB RSS gate (test_phase3_ch1_gate.c). Find_Path/Find_Path_Px
         --  initialize Level_Path_Off; Load_Map_Internal clears active fog at
         --  Level_Fog_Off. Bytes 4..12 MB are unused.
         Zero_Memory (Level_Base, U64'Min (Level_Size, Level_Map_Off + 65_536));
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
      if Byte_Offset >= Arena_Available (Base) then
         return System.Null_Address;
      end if;
      return Base + Storage_Offset (Byte_Offset);
   end Arena_Subptr;

end SoA.Arenas;

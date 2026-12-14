with System;
with Interfaces; use Interfaces;
with SoA.Arenas;

package body SoA.Entities is
   use type System.Address;
   type Entity_Pool_Array is array (0 .. Max_Entities - 1) of Entity_Record;
   type Entity_Meta is record
      Gen_Seed : U16 := 1;
      Count    : U16 := 0;
   end record;

   Meta : Entity_Meta;

   function Pool_Base return System.Address is
   begin
      return SoA.Arenas.Arena_Subptr
        (SoA.Arenas.Level_Addr, SoA.Arenas.Level_Entities_Off);
   end Pool_Base;

   procedure Reset_Entities is
      Base : constant System.Address := Pool_Base;
      Default_Rec : Entity_Record;
   begin
      Meta.Count := 0;
      if Meta.Gen_Seed >= 65_000 then
         Meta.Gen_Seed := 1;
      else
         Meta.Gen_Seed := Meta.Gen_Seed + 1;
      end if;
      if Base /= System.Null_Address then
         declare
            Pool : Entity_Pool_Array with Address => Base, Import => True;
         begin
            for I in Pool'Range loop
               Pool (I) := Default_Rec;
               Pool (I).Gen := Meta.Gen_Seed;
            end loop;
         end;
      end if;
   end Reset_Entities;

   procedure Alloc_Entity (Kind : Entity_Kind; Out_Handle : out Entity_Handle; Ok : out Boolean) is
      Base : constant System.Address := Pool_Base;
   begin
      Out_Handle := (Idx => 0, Gen => 0);
      Ok := False;
      if Base = System.Null_Address or else Kind = Kind_None then
         return;
      end if;
      declare
         Pool : Entity_Pool_Array with Address => Base, Import => True;
         Fresh : Entity_Record;
      begin
         for I in Pool'Range loop
            if not Pool (I).Active then
               Fresh.Active := True;
               Fresh.Kind := Kind;
               Fresh.Gen := Pool (I).Gen;
               if Fresh.Gen = 0 then
                  Fresh.Gen := 1;
               end if;
               Pool (I) := Fresh;
               Meta.Count := Meta.Count + 1;
               Out_Handle := (Idx => U16 (I), Gen => Fresh.Gen);
               Ok := True;
               return;
            end if;
         end loop;
      end;
   end Alloc_Entity;

   procedure Free_Entity (H : Entity_Handle) is
      Base : constant System.Address := Pool_Base;
   begin
      if Base = System.Null_Address or else H.Idx >= Max_Entities or else H.Gen = 0 then
         return;
      end if;
      declare
         Pool : Entity_Pool_Array with Address => Base, Import => True;
      begin
         if Pool (Integer (H.Idx)).Active and then Pool (Integer (H.Idx)).Gen = H.Gen then
            Pool (Integer (H.Idx)).Active := False;
            Pool (Integer (H.Idx)).Kind := Kind_None;
            if Pool (Integer (H.Idx)).Gen = U16'Last then
               Pool (Integer (H.Idx)).Gen := 1;
            else
               Pool (Integer (H.Idx)).Gen := Pool (Integer (H.Idx)).Gen + 1;
            end if;
            if Meta.Count > 0 then
               Meta.Count := Meta.Count - 1;
            end if;
         end if;
      end;
   end Free_Entity;

   function Is_Valid (H : Entity_Handle) return Boolean is
      Base : constant System.Address := Pool_Base;
   begin
      if Base = System.Null_Address or else H.Idx >= Max_Entities or else H.Gen = 0 then
         return False;
      end if;
      declare
         Pool : Entity_Pool_Array with Address => Base, Import => True;
      begin
         return Pool (Integer (H.Idx)).Active and then Pool (Integer (H.Idx)).Gen = H.Gen;
      end;
   end Is_Valid;

   procedure Get_Entity (H : Entity_Handle; Out_Rec : out Entity_Record; Ok : out Boolean) is
      Base : constant System.Address := Pool_Base;
   begin
      Out_Rec := (others => <>);
      Ok := False;
      if Base = System.Null_Address or else H.Idx >= Max_Entities or else H.Gen = 0 then
         return;
      end if;
      declare
         Pool : Entity_Pool_Array with Address => Base, Import => True;
      begin
         if Pool (Integer (H.Idx)).Active and then Pool (Integer (H.Idx)).Gen = H.Gen then
            Out_Rec := Pool (Integer (H.Idx));
            Ok := True;
         end if;
      end;
   end Get_Entity;

   procedure Set_Entity (H : Entity_Handle; Rec : Entity_Record; Ok : out Boolean) is
      Base : constant System.Address := Pool_Base;
   begin
      Ok := False;
      if Base = System.Null_Address or else H.Idx >= Max_Entities or else H.Gen = 0 then
         return;
      end if;
      declare
         Pool : Entity_Pool_Array with Address => Base, Import => True;
      begin
         if Pool (Integer (H.Idx)).Active and then Pool (Integer (H.Idx)).Gen = H.Gen then
            Pool (Integer (H.Idx)) := Rec;
            Pool (Integer (H.Idx)).Active := True;
            Pool (Integer (H.Idx)).Gen := H.Gen;
            Ok := True;
         end if;
      end;
   end Set_Entity;

   function Active_Count return U16 is
   begin
      return Meta.Count;
   end Active_Count;

   function Slot_Is_Valid (Slot : U16) return Boolean is
      Base : constant System.Address := Pool_Base;
   begin
      if Base = System.Null_Address or else Slot >= Max_Entities then
         return False;
      end if;
      declare
         Pool : Entity_Pool_Array with Address => Base, Import => True;
      begin
         return Pool (Integer (Slot)).Active;
      end;
   end Slot_Is_Valid;

   function Slot_Handle (Slot : U16) return Entity_Handle is
      Base : constant System.Address := Pool_Base;
   begin
      if Base = System.Null_Address or else Slot >= Max_Entities then
         return (Idx => 0, Gen => 0);
      end if;
      declare
         Pool : Entity_Pool_Array with Address => Base, Import => True;
      begin
         if Pool (Integer (Slot)).Active then
            return (Idx => Slot, Gen => Pool (Integer (Slot)).Gen);
         else
            return (Idx => 0, Gen => 0);
         end if;
      end;
   end Slot_Handle;

end SoA.Entities;
